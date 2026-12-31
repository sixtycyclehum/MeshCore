#include "Gateway.h"

#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <AsyncElegantOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <helpers/SensorManager.h>   // TELEM_PERM_*, TELEM_CHANNEL_SELF
#include <helpers/CommonCLI.h>       // NodePrefs
#include "SensorMesh.h"               // FIRMWARE_VERSION, FIRMWARE_BUILD_DATE

#include "WebPage.h"
#include "SetupPage.h"
#include "Observer.h"

#define TEMPEST_UDP_PORT      50222
#define AP_FALLBACK_MS        30000UL    // start the set-up access point after this long without Wi-Fi
#define AP_LINGER_MS          120000UL   // keep the AP up this long after Wi-Fi connects
#define MQTT_RETRY_MS         15000UL
#define NTP_PUSH_INTERVAL_MS  600000UL

Gateway gateway;

#define DEFAULT_TEMPLATE "{loc}: {temp}, {rh} RH, {pres} {trend}. {wind}. Rain {rain}. UV {uv}. {lightning}."

static WiFiUDP        udp;
static WiFiClient     mqtt_net;
static PubSubClient   mqtt(mqtt_net);
static AsyncWebServer* web = nullptr;
static AsyncWebServer* upload_web = nullptr;   // upload-only port: no settings, no login page
static bool           udp_started = false;
static bool           ntp_started = false;
static uint32_t       next_ntp_push = 0;

// Rain total survives soft reboots (config saves, OTA), but not a power cycle
RTC_NOINIT_ATTR static uint32_t rtc_rain_magic;
RTC_NOINIT_ATTR static float    rtc_rain_mm;
RTC_NOINIT_ATTR static int      rtc_rain_day;
#define RAIN_MAGIC 0x7E57A1A1

// Pressure history for the 3-hour tendency: one sea-level reading every 10 min, 3 h + 1 slots.
// Also kept in RTC memory, so a settings-save reboot doesn't restart the trend.
#define P_SLOTS        19
#define P_INTERVAL_S   600
#define P_MAGIC        0x50A3E5D1
RTC_NOINIT_ATTR static uint32_t rtc_p_magic;
RTC_NOINIT_ATTR static uint32_t rtc_p_epoch[P_SLOTS];
RTC_NOINIT_ATTR static float    rtc_p_hpa[P_SLOTS];
RTC_NOINIT_ATTR static uint8_t  rtc_p_head;   // next slot to write

/* ------------------------------------------------------------------ helpers */

static void macTail(uint8_t& a, uint8_t& b) {   // last two MAC bytes; works before Wi-Fi starts
  uint64_t m = ESP.getEfuseMac();
  a = (m >> 32) & 0xFF;
  b = (m >> 40) & 0xFF;
}

static void copyStr(char* dest, size_t sz, const char* src) {
  if (!src) src = "";
  strncpy(dest, src, sz - 1);
  dest[sz - 1] = 0;
}

static const char* mapTypeNames[MAP_TYPE_COUNT] = {
  "temperature", "humidity", "pressure", "voltage", "current", "power", "energy",
  "percentage", "luminosity", "analog", "generic", "distance", "direction", "concentration", "switch"
};

static int mapTypeFromName(const char* n) {
  for (int i = 0; i < MAP_TYPE_COUNT; i++) if (strcasecmp(n, mapTypeNames[i]) == 0) return i;
  return -1;
}

// MQTT topic filter match, with + and # wildcards
static bool topicMatches(const char* filter, const char* topic) {
  while (*filter) {
    if (*filter == '#') return true;
    if (*filter == '+') {
      while (*topic && *topic != '/') topic++;
      filter++;
      continue;
    }
    if (*filter != *topic) return false;
    filter++; topic++;
  }
  return *topic == 0;
}

// parse "21.5", "ON", "off", "true", "open" ... into a float
static bool parseScalar(const char* s, float& out) {
  while (*s == ' ' || *s == '"') s++;
  if (strncasecmp(s, "on", 2) == 0 && (s[2] == 0 || s[2] == '"')) { out = 1; return true; }
  if (strncasecmp(s, "off", 3) == 0) { out = 0; return true; }
  if (strncasecmp(s, "true", 4) == 0) { out = 1; return true; }
  if (strncasecmp(s, "false", 5) == 0) { out = 0; return true; }
  if (strncasecmp(s, "open", 4) == 0) { out = 1; return true; }
  if (strncasecmp(s, "closed", 6) == 0) { out = 0; return true; }
  char* end;
  float v = strtof(s, &end);
  if (end == s || isnan(v)) return false;
  out = v;
  return true;
}

static bool variantToFloat(JsonVariantConst v, float& out) {
  if (v.isNull()) return false;
  if (v.is<bool>()) { out = v.as<bool>() ? 1 : 0; return true; }
  if (v.is<float>()) { out = v.as<float>(); return true; }
  if (v.is<const char*>()) return parseScalar(v.as<const char*>(), out);
  return false;
}

static bool getObs(JsonArrayConst a, int i, float& out) {
  if (i >= (int)a.size()) return false;
  JsonVariantConst v = a[i];
  if (v.isNull() || !v.is<float>()) return false;
  out = v.as<float>();
  return true;
}

/* ------------------------------------------------------------------ public */

void Gateway::lock()   { xSemaphoreTake((SemaphoreHandle_t)_mutex, portMAX_DELAY); }
void Gateway::unlock() { xSemaphoreGive((SemaphoreHandle_t)_mutex); }

static void gatewayTask(void* arg) {
  for (;;) {
    ((Gateway*)arg)->taskLoop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

const char* Gateway::nodeName() const { return _prefs ? _prefs->node_name : ""; }
const char* Gateway::adminPassword() const { return _prefs ? _prefs->password : ""; }

void Gateway::begin(NodePrefs* prefs) {
  _prefs = prefs;
  memset(_cli, 0, sizeof(_cli));
  _cli_next_id = 1;
  _udp_packets = 0;
  _udp_last_from[0] = 0;
  _udp_last_type[0] = 0;
  _mutex = xSemaphoreCreateMutex();
  memset(&_tempest, 0, sizeof(_tempest));
  memset(_mqtt_vals, 0, sizeof(_mqtt_vals));
  memset(_strike_bins, 0, sizeof(_strike_bins));
  memset(_strike_bin_minute, 0, sizeof(_strike_bin_minute));
  _tempest.rain_day = -1;
  if (rtc_p_magic != P_MAGIC || rtc_p_head >= P_SLOTS) {   // cold boot: no pressure history
    memset(rtc_p_epoch, 0, sizeof(rtc_p_epoch));
    rtc_p_head = 0;
    rtc_p_magic = P_MAGIC;
  }
  if (rtc_rain_magic == RAIN_MAGIC) {
    _tempest.rain_today_mm = rtc_rain_mm;
    _tempest.rain_day = rtc_rain_day;
  } else {   // power loss or reflash: fall back to the copy saved in flash (checked against the date on the next obs)
    Preferences p;
    if (p.begin("tgwrain", true)) {
      _tempest.rain_today_mm = p.getFloat("mm", 0);
      _tempest.rain_day = p.getInt("day", -1);
      p.end();
    }
  }
  _ntp_time = 0;
  _ntp_reported = false;
  _restart_at = 0;
  _ap_active = false;
  _wifi_down_since = millis();
  _next_mqtt_attempt = 0;
  _ap_started_at = 0;

  uint8_t m4, m5;
  macTail(m4, m5);
  snprintf(_ap_name, sizeof(_ap_name), "Tempest-GW-%02X%02X", m4, m5);
  snprintf(_host_name, sizeof(_host_name), "tempest-gw-%02x%02x", m4, m5);

  loadConfig();
  setenv("TZ", _cfg.tz, 1);
  tzset();

  startWifi();
  startWeb();

  // network work lives on core 0, away from the mesh loop on core 1
  xTaskCreatePinnedToCore(gatewayTask, "gateway", 8192, this, 1, NULL, 0);
}

bool Gateway::fresh(uint32_t last_millis) const {
  return (millis() - last_millis) < (uint32_t)_cfg.stale_minutes * 60000UL;
}

float Gateway::windToUnits(float ms) const {
  switch (_cfg.wind_units) {
    case WIND_MS:    return ms;
    case WIND_KPH:   return ms * 3.6f;
    case WIND_KNOTS: return ms * 1.943844f;
    default:         return ms * 2.236936f;
  }
}
const char* Gateway::windUnitName() const {
  switch (_cfg.wind_units) {
    case WIND_MS: return "m/s"; case WIND_KPH: return "km/h"; case WIND_KNOTS: return "kt"; default: return "mph";
  }
}
float Gateway::rainToUnits(float mm) const { return _cfg.rain_units == RAIN_MM ? mm : mm / 25.4f; }
const char* Gateway::rainUnitName() const { return _cfg.rain_units == RAIN_MM ? "mm" : "in"; }

float Gateway::seaLevelPressure(float p, float t) const {
  float h = _cfg.elevation_m;
  if (h == 0) return p;
  return p * powf(1.0f - (0.0065f * h) / (t + 0.0065f * h + 273.15f), -5.257f);
}

void Gateway::addMapped(CayenneLPP& lpp, uint8_t type, uint8_t ch, float v) {
  switch (type) {
    case MAP_TEMPERATURE:   lpp.addTemperature(ch, v); break;
    case MAP_HUMIDITY:      lpp.addRelativeHumidity(ch, constrain(v, 0.0f, 100.0f)); break;
    case MAP_PRESSURE:      lpp.addBarometricPressure(ch, v); break;
    case MAP_VOLTAGE:       lpp.addVoltage(ch, v); break;
    case MAP_CURRENT:       lpp.addCurrent(ch, v); break;
    case MAP_POWER:         lpp.addPower(ch, v); break;
    case MAP_ENERGY:        lpp.addEnergy(ch, v); break;
    case MAP_PERCENTAGE:    lpp.addPercentage(ch, (uint32_t)constrain(v, 0.0f, 100.0f)); break;
    case MAP_LUMINOSITY:    lpp.addLuminosity(ch, (uint32_t)constrain(v, 0.0f, 65535.0f)); break;
    case MAP_ANALOG:        lpp.addAnalogInput(ch, constrain(v, -327.0f, 327.0f)); break;
    case MAP_GENERIC:       lpp.addGenericSensor(ch, v < 0 ? 0 : v); break;
    case MAP_DISTANCE:      lpp.addDistance(ch, v < 0 ? 0 : v); break;
    case MAP_DIRECTION:     lpp.addDirection(ch, v); break;
    case MAP_CONCENTRATION: lpp.addConcentration(ch, (uint32_t)(v < 0 ? 0 : v)); break;
    case MAP_SWITCH:        lpp.addSwitch(ch, v != 0 ? 1 : 0); break;
  }
}

void Gateway::addTelemetry(uint8_t perms, CayenneLPP& lpp) {
  // snapshot under the lock, then build the LPP outside it
  lock();
  bool allowed = (perms & TELEM_PERM_ENVIRONMENT) || _cfg.guest_access;
  TempestData t = _tempest;
  bool t_ok = wxEnabled() && t.valid && fresh(t.last_obs_millis);
  uint8_t T = _cfg.tempest_channel;
  MqttMap maps[GW_MAX_MQTT_MAPS];
  MqttValue vals[GW_MAX_MQTT_MAPS];
  bool mqtt_on = _cfg.mqtt_enabled;
  memcpy(maps, _cfg.maps, sizeof(maps));
  memcpy(vals, _mqtt_vals, sizeof(vals));
  unlock();

  if (!allowed) return;

  if (t_ok) {
    // one "thing" per channel, so the lone unlabeled value in each is obvious
    lpp.addTemperature(T, t.temp_c);                                                     // air
    lpp.addRelativeHumidity(T, t.humidity);
    lpp.addBarometricPressure(T, seaLevelPressure(t.station_pressure_mb, t.temp_c));
    float p3; const char* pw;
    if (pressureTrend(p3, pw)) lpp.addAnalogInput(T, p3);                               // 3-h pressure change, hPa
    lpp.addDirection(T + 1, t.wind_dir_deg);                                             // wind
    lpp.addAnalogInput(T + 1, windToUnits(t.wind_avg_ms));
    lpp.addAnalogInput(T + 2, windToUnits(t.wind_gust_ms));                              // gust
    lpp.addAnalogInput(T + 3, rainToUnits(t.rain_today_mm));                             // rain today
    lpp.addAnalogInput(T + 4, t.uv);                                                     // sun: UV + lux
    lpp.addGenericSensor(T + 4, t.lux);
    if (t.has_lightning) {                                                               // lightning
      lpp.addGenericSensor(T + 5, t.strikes_last_hour);
      if (t.strikes_last_hour > 0) lpp.addAnalogInput(T + 5, t.last_strike_km);
    }
    if (t.battery_v > 0) lpp.addVoltage(T + 6, t.battery_v);                             // sensor battery
  }

  if (mqtt_on) {
    for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
      if (!maps[i].enabled || !vals[i].valid) continue;
      if ((millis() - vals[i].last_millis) >= (uint32_t)_cfg.stale_minutes * 60000UL) continue;
      addMapped(lpp, maps[i].type, maps[i].channel, vals[i].value);
    }
  }
}

bool Gateway::getTempest(TempestData& out) {
  lock();
  out = _tempest;
  bool ok = wxEnabled() && _tempest.valid && fresh(_tempest.last_obs_millis);
  unlock();
  return ok;
}

uint32_t Gateway::takeNtpTime() {
  uint32_t t = _ntp_time;
  _ntp_time = 0;
  return t;
}

/* ------------------------------------------------------------------ config */

void Gateway::setDefaults() {
  memset(&_cfg, 0, sizeof(_cfg));
  _cfg.version = GW_CONFIG_VERSION;
  copyStr(_cfg.tz, sizeof(_cfg.tz), "EST5EDT,M3.2.0,M11.1.0");
  copyStr(_cfg.location, sizeof(_cfg.location), "mytown");   // placeholder: starts every reply until changed
  _cfg.tempest_enabled = 1;
  _cfg.station_enabled = 1;   // harmless when unused: only requests carrying weather fields count
  _cfg.station_port = 8888;
  _cfg.tempest_channel = 10;
  _cfg.wind_units = WIND_MPH;
  _cfg.rain_units = RAIN_IN;
  _cfg.elevation_m = 0;
  _cfg.stale_minutes = 10;
  _cfg.mqtt_enabled = 0;
  _cfg.guest_access = 1;
  _cfg.mqtt_port = 1883;
  uint8_t m4, m5;
  macTail(m4, m5);
  snprintf(_cfg.mqtt_client_id, sizeof(_cfg.mqtt_client_id), "meshcore-tempest-%02x%02x", m4, m5);
  _cfg.temp_units = 0;
  _cfg.pressure_units = 0;
  _cfg.dm_enabled = 1;
  // out of the box: answer "wx" on #wx, the shared weather channel (works across linked meshes)
  _cfg.bot_enabled = 1;
  copyStr(_cfg.bot_channel, sizeof(_cfg.bot_channel), "#wx");
  copyStr(_cfg.bot_trigger, sizeof(_cfg.bot_trigger), "wx");
  _cfg.bot_cooldown_s = 30;
  _cfg.oled_info_s = 10;
  _cfg.oled_page_s = 4;
  _cfg.oled_scroll_min = 3;
  _cfg.oled_dim = 40;
  copyStr(_cfg.ntp1, sizeof(_cfg.ntp1), "pool.ntp.org");
  copyStr(_cfg.ntp2, sizeof(_cfg.ntp2), "time.nist.gov");
  _cfg.bot_scope_mode = 0;
  _cfg.bot_region_only = 0;
  for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
    _cfg.maps[i].channel = 20 + i;
    _cfg.maps[i].type = MAP_ANALOG;
    _cfg.maps[i].scale = 1.0f;
  }
}

void Gateway::loadConfig() {
  // Start from defaults, then lay the saved bytes over them. Newer fields are
  // appended to the struct, so settings saved by older firmware still load.
  setDefaults();
  Preferences p;
  p.begin("tempestgw", true);
  size_t n = p.getBytesLength("cfg");
  if (n >= sizeof(uint16_t) && n <= sizeof(_cfg)) {
    uint8_t* buf = (uint8_t*) malloc(n);
    if (buf) {
      p.getBytes("cfg", buf, n);
      uint16_t ver;
      memcpy(&ver, buf, sizeof(ver));
      if (ver == GW_CONFIG_VERSION) memcpy(&_cfg, buf, n);
      free(buf);
    }
  }
  p.end();
  loadBots();
}

void Gateway::loadBots() {
  memset(_bots, 0, sizeof(_bots));
  for (int i = 0; i < GW_BOTS; i++) {
    _bots[i].cooldown_s = 30;
    copyStr(_bots[i].trigger, sizeof(_bots[i].trigger), "wx");
  }
  Preferences p;
  p.begin("tempestgw", true);
  bool any = false;
  for (int i = 0; i < GW_BOTS; i++) {
    char key[6] = { 'b', 'o', 't', (char)('0' + i), 0 };
    if (p.getBytesLength(key) == sizeof(ChannelBot)) { p.getBytes(key, &_bots[i], sizeof(ChannelBot)); any = true; }
  }
  p.end();
  if (!any) {   // first boot on this version: move the old single channel bot into slot 1
    ChannelBot& b = _bots[0];
    b.enabled = _cfg.bot_enabled;
    copyStr(b.channel, sizeof(b.channel), _cfg.bot_channel[0] ? _cfg.bot_channel : "#wx");
    copyStr(b.key_hex, sizeof(b.key_hex), _cfg.bot_key_hex);
    copyStr(b.trigger, sizeof(b.trigger), _cfg.bot_trigger[0] ? _cfg.bot_trigger : "wx");
    b.cooldown_s = _cfg.bot_cooldown_s;
    b.scope_mode = _cfg.bot_scope_mode;
    b.region_only = _cfg.bot_region_only;
    copyStr(b.region, sizeof(b.region), _cfg.bot_region);
  }
}

void Gateway::saveBots() {
  Preferences p;
  p.begin("tempestgw", false);
  for (int i = 0; i < GW_BOTS; i++) {
    char key[6] = { 'b', 'o', 't', (char)('0' + i), 0 };
    p.putBytes(key, &_bots[i], sizeof(ChannelBot));
  }
  p.end();
}

int Gateway::dayKey(uint32_t epoch) {
  time_t et = epoch;
  struct tm lt;
  localtime_r(&et, &lt);
  return (lt.tm_year + 1900) * 1000 + lt.tm_yday;
}

// keep today's rain in flash too, so a power cut or firmware update doesn't zero it
void Gateway::saveRain() {
  lock();
  float mm = _tempest.rain_today_mm; int day = _tempest.rain_day;
  _rain_dirty = false;
  unlock();
  Preferences p;
  if (p.begin("tgwrain", false)) { p.putFloat("mm", mm); p.putInt("day", day); p.end(); }
  _rain_saved_at = millis();
}

void Gateway::eraseSettings() {
  Preferences p;
  p.begin("tempestgw", false); p.clear(); p.end();
  p.begin("observer", false);  p.clear(); p.end();
}

void Gateway::saveConfig() {
  Preferences p;
  p.begin("tempestgw", false);
  p.putBytes("cfg", &_cfg, sizeof(_cfg));
  p.end();
}

String Gateway::configJson() {
  JsonDocument d;
  lock();
  d["wifi_ssid"] = _cfg.wifi_ssid;
  d["wifi_pass_set"] = _cfg.wifi_pass[0] != 0;
  d["tz"] = _cfg.tz;
  d["tempest_enabled"] = (bool)_cfg.tempest_enabled;
  d["station_enabled"] = (bool)_cfg.station_enabled;
  d["station_port"] = _cfg.station_port;
  d["tempest_channel"] = _cfg.tempest_channel;
  d["wind_units"] = _cfg.wind_units;
  d["rain_units"] = _cfg.rain_units;
  d["elevation_m"] = _cfg.elevation_m;
  d["stale_minutes"] = _cfg.stale_minutes;
  d["guest_access"] = (bool)_cfg.guest_access;
  d["mqtt_enabled"] = (bool)_cfg.mqtt_enabled;
  d["mqtt_host"] = _cfg.mqtt_host;
  d["mqtt_port"] = _cfg.mqtt_port;
  d["mqtt_user"] = _cfg.mqtt_user;
  d["mqtt_pass_set"] = _cfg.mqtt_pass[0] != 0;
  d["mqtt_client_id"] = _cfg.mqtt_client_id;
  d["location"] = _cfg.location;
  d["temp_units"] = _cfg.temp_units;
  d["pressure_units"] = _cfg.pressure_units;
  d["dm_enabled"] = (bool)_cfg.dm_enabled;
  d["bot_enabled"] = (bool)_cfg.bot_enabled;
  d["bot_channel"] = _cfg.bot_channel;
  d["bot_key_hex"] = _cfg.bot_key_hex;
  d["bot_trigger"] = _cfg.bot_trigger;
  d["bot_cooldown_s"] = _cfg.bot_cooldown_s;
  d["oled_info_s"] = _cfg.oled_info_s;
  d["oled_page_s"] = _cfg.oled_page_s;
  d["oled_scroll_min"] = _cfg.oled_scroll_min;
  d["oled_dim"] = _cfg.oled_dim;
  d["ntp1"] = _cfg.ntp1;
  d["ntp2"] = _cfg.ntp2;
  d["bot_scope_mode"] = _cfg.bot_scope_mode;
  d["bot_region_only"] = (bool)_cfg.bot_region_only;
  d["bot_region"] = _cfg.bot_region;
  d["dm_template"] = _cfg.dm_template;
  d["default_template"] = DEFAULT_TEMPLATE;
  JsonArray ba = d["bots"].to<JsonArray>();
  for (int i = 0; i < GW_BOTS; i++) {
    const ChannelBot& b = _bots[i];
    JsonObject o = ba.add<JsonObject>();
    o["enabled"] = (bool)b.enabled;
    o["channel"] = b.channel;
    o["key_hex"] = b.key_hex;
    o["trigger"] = b.trigger;
    o["tmpl"] = b.tmpl;
    o["scope_mode"] = b.scope_mode;
    o["region"] = b.region;
    o["region_only"] = (bool)b.region_only;
    o["cooldown_s"] = b.cooldown_s;
  }
  JsonArray a = d["maps"].to<JsonArray>();
  for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
    const MqttMap& m = _cfg.maps[i];
    JsonObject o = a.add<JsonObject>();
    o["enabled"] = (bool)m.enabled;
    o["topic"] = m.topic;
    o["json_key"] = m.json_key;
    o["type"] = mapTypeNames[m.type < MAP_TYPE_COUNT ? m.type : MAP_ANALOG];
    o["channel"] = m.channel;
    o["scale"] = m.scale;
    o["offset"] = m.offset;
  }
  unlock();
  JsonArray types = d["types"].to<JsonArray>();
  for (int i = 0; i < MAP_TYPE_COUNT; i++) types.add(mapTypeNames[i]);
  String out;
  serializeJson(d, out);
  return out;
}

bool Gateway::applyConfigJson(const char* body, size_t len, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }

  GatewayConfig c;
  lock();
  c = _cfg;
  unlock();

  if (d["wifi_ssid"].is<const char*>()) copyStr(c.wifi_ssid, sizeof(c.wifi_ssid), d["wifi_ssid"]);
  if (d["wifi_pass"].is<const char*>() && strlen(d["wifi_pass"].as<const char*>()) > 0)
    copyStr(c.wifi_pass, sizeof(c.wifi_pass), d["wifi_pass"]);
  if (d["wifi_pass_clear"] | false) c.wifi_pass[0] = 0;
  if (d["tz"].is<const char*>()) copyStr(c.tz, sizeof(c.tz), d["tz"]);
  if (!d["tempest_enabled"].isNull()) c.tempest_enabled = d["tempest_enabled"].as<bool>();
  if (!d["station_enabled"].isNull()) c.station_enabled = d["station_enabled"].as<bool>();
  if (!d["station_port"].isNull()) { int sp = d["station_port"].as<int>(); c.station_port = (sp == 80 || sp < 0 || sp > 65535) ? 0 : sp; }
  if (!d["tempest_channel"].isNull()) {
    int ch = d["tempest_channel"].as<int>();
    if (ch < 2 || ch > 248) { err = "Tempest channel must be 2-248 (it uses 7 channels)"; return false; }
    c.tempest_channel = ch;
  }
  if (!d["wind_units"].isNull()) c.wind_units = constrain(d["wind_units"].as<int>(), 0, 3);
  if (!d["rain_units"].isNull()) c.rain_units = constrain(d["rain_units"].as<int>(), 0, 1);
  if (!d["elevation_m"].isNull()) c.elevation_m = d["elevation_m"].as<float>();
  if (!d["stale_minutes"].isNull()) c.stale_minutes = constrain(d["stale_minutes"].as<int>(), 1, 1440);
  if (!d["guest_access"].isNull()) c.guest_access = d["guest_access"].as<bool>();
  if (!d["mqtt_enabled"].isNull()) c.mqtt_enabled = d["mqtt_enabled"].as<bool>();
  if (d["mqtt_host"].is<const char*>()) copyStr(c.mqtt_host, sizeof(c.mqtt_host), d["mqtt_host"]);
  if (!d["mqtt_port"].isNull()) c.mqtt_port = d["mqtt_port"].as<int>();
  if (d["mqtt_user"].is<const char*>()) copyStr(c.mqtt_user, sizeof(c.mqtt_user), d["mqtt_user"]);
  if (d["mqtt_pass"].is<const char*>() && strlen(d["mqtt_pass"].as<const char*>()) > 0)
    copyStr(c.mqtt_pass, sizeof(c.mqtt_pass), d["mqtt_pass"]);
  if (d["mqtt_pass_clear"] | false) c.mqtt_pass[0] = 0;
  if (d["mqtt_client_id"].is<const char*>() && strlen(d["mqtt_client_id"].as<const char*>()) > 0)
    copyStr(c.mqtt_client_id, sizeof(c.mqtt_client_id), d["mqtt_client_id"]);

  if (d["location"].is<const char*>()) copyStr(c.location, sizeof(c.location), d["location"]);
  if (!d["temp_units"].isNull()) c.temp_units = constrain(d["temp_units"].as<int>(), 0, 1);
  if (!d["pressure_units"].isNull()) c.pressure_units = constrain(d["pressure_units"].as<int>(), 0, 1);
  if (!d["dm_enabled"].isNull()) c.dm_enabled = d["dm_enabled"].as<bool>();
  if (!d["bot_enabled"].isNull()) c.bot_enabled = d["bot_enabled"].as<bool>();
  if (d["bot_channel"].is<const char*>()) copyStr(c.bot_channel, sizeof(c.bot_channel), d["bot_channel"]);
  if (d["bot_key_hex"].is<const char*>()) {
    const char* k = d["bot_key_hex"];
    size_t kl = strlen(k);
    bool hex = kl == 32;
    for (size_t i = 0; hex && i < kl; i++) hex = isxdigit((unsigned char)k[i]);
    if (kl != 0 && !hex) { err = "Channel key must be 32 hex characters (or blank)"; return false; }
    copyStr(c.bot_key_hex, sizeof(c.bot_key_hex), k);
  }
  if (c.bot_enabled && c.bot_key_hex[0] == 0 && c.bot_channel[0] != '#' && strcasecmp(c.bot_channel, "public") != 0) {
    err = "Channel must be a #hashtag, Public, or have a key"; return false;
  }
  if (d["bot_trigger"].is<const char*>()) {
    copyStr(c.bot_trigger, sizeof(c.bot_trigger), d["bot_trigger"]);
    if (c.bot_trigger[0] == 0) copyStr(c.bot_trigger, sizeof(c.bot_trigger), "wx");
  }
  if (!d["bot_cooldown_s"].isNull()) c.bot_cooldown_s = constrain(d["bot_cooldown_s"].as<int>(), 0, 3600);
  if (!d["oled_info_s"].isNull()) c.oled_info_s = constrain(d["oled_info_s"].as<int>(), 1, 255);
  if (!d["oled_page_s"].isNull()) c.oled_page_s = constrain(d["oled_page_s"].as<int>(), 1, 60);
  if (!d["oled_scroll_min"].isNull()) c.oled_scroll_min = constrain(d["oled_scroll_min"].as<int>(), 0, 240);
  if (!d["oled_dim"].isNull()) c.oled_dim = constrain(d["oled_dim"].as<int>(), 1, 255);
  if (d["ntp1"].is<const char*>()) copyStr(c.ntp1, sizeof(c.ntp1), d["ntp1"]);
  if (d["ntp2"].is<const char*>()) copyStr(c.ntp2, sizeof(c.ntp2), d["ntp2"]);
  for (char* p = c.ntp1; *p; p++) if (*p == ' ') *p = 0;
  for (char* p = c.ntp2; *p; p++) if (*p == ' ') *p = 0;
  if (!d["bot_scope_mode"].isNull()) c.bot_scope_mode = constrain(d["bot_scope_mode"].as<int>(), 0, 3);
  if (!d["bot_region_only"].isNull()) c.bot_region_only = d["bot_region_only"].as<bool>();
  if (d["bot_region"].is<const char*>()) copyStr(c.bot_region, sizeof(c.bot_region), d["bot_region"]);
  if (d["dm_template"].is<const char*>()) copyStr(c.dm_template, sizeof(c.dm_template), d["dm_template"]);

  static ChannelBot nb[GW_BOTS];
  memcpy(nb, _bots, sizeof(nb));
  if (d["bots"].is<JsonArrayConst>()) {
    JsonArrayConst ba = d["bots"];
    for (int i = 0; i < GW_BOTS && i < (int)ba.size(); i++) {
      JsonObjectConst o = ba[i];
      ChannelBot& b = nb[i];
      b.enabled = o["enabled"] | false;
      copyStr(b.channel, sizeof(b.channel), o["channel"] | "");
      const char* k = o["key_hex"] | "";
      size_t kl = strlen(k);
      bool hex = kl == 32;
      for (size_t j = 0; hex && j < kl; j++) hex = isxdigit((unsigned char)k[j]);
      if (kl != 0 && !hex) { err = "Bot " + String(i + 1) + ": channel key must be 32 hex characters (or blank)"; return false; }
      copyStr(b.key_hex, sizeof(b.key_hex), k);
      copyStr(b.trigger, sizeof(b.trigger), o["trigger"] | "wx");
      for (char* p = b.trigger; *p; p++) if (*p == ' ') { *p = 0; break; }   // one word
      if (!b.trigger[0]) copyStr(b.trigger, sizeof(b.trigger), "wx");
      copyStr(b.tmpl, sizeof(b.tmpl), o["tmpl"] | "");
      b.scope_mode = constrain((int)(o["scope_mode"] | 0), 0, 3);
      copyStr(b.region, sizeof(b.region), o["region"] | "");
      b.region_only = o["region_only"] | false;
      b.cooldown_s = constrain((int)(o["cooldown_s"] | 30), 0, 3600);
      if (b.enabled) {
        if (!b.channel[0]) { err = "Bot " + String(i + 1) + " needs a channel"; return false; }
        if (!b.key_hex[0] && b.channel[0] != '#' && strcasecmp(b.channel, "public") != 0) {
          err = "Bot " + String(i + 1) + ": channel must be a #hashtag, Public, or have a key"; return false;
        }
        if (b.scope_mode == 2 && !b.region[0]) { err = "Bot " + String(i + 1) + ": pick a region name"; return false; }
      }
    }
  }

  if (d["maps"].is<JsonArrayConst>()) {
    JsonArrayConst a = d["maps"];
    for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
      MqttMap& m = c.maps[i];
      if (i >= (int)a.size()) { m.enabled = 0; m.topic[0] = 0; continue; }
      JsonObjectConst o = a[i];
      m.enabled = o["enabled"] | false;
      copyStr(m.topic, sizeof(m.topic), o["topic"] | "");
      copyStr(m.json_key, sizeof(m.json_key), o["json_key"] | "");
      int t = mapTypeFromName(o["type"] | "analog");
      m.type = t < 0 ? MAP_ANALOG : t;
      int ch = o["channel"] | (20 + i);
      if (m.enabled && (ch < 2 || ch > 255)) { err = "MQTT channel must be 2-255"; return false; }
      if (m.enabled && (c.tempest_enabled || c.station_enabled) && ch >= c.tempest_channel && ch <= c.tempest_channel + 6) {
        err = "MQTT channel " + String(ch) + " overlaps the Tempest channels"; return false;
      }
      if (m.enabled && m.topic[0] == 0) { err = "MQTT row " + String(i + 1) + " needs a topic"; return false; }
      m.channel = ch;
      m.scale = o["scale"] | 1.0f;
      m.offset = o["offset"] | 0.0f;
    }
  }

  lock();
  _cfg = c;
  memcpy(_bots, nb, sizeof(_bots));
  saveConfig();
  saveBots();
  memset(_mqtt_vals, 0, sizeof(_mqtt_vals));
  unlock();
  requestRestart(1500);   // apply by rebooting
  return true;
}

/* ------------------------------------------------------------------ Wi-Fi */

void Gateway::startWifi() {
  WiFi.persistent(false);
  WiFi.setHostname(_ap_name);
  if (_cfg.wifi_ssid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(_cfg.wifi_ssid, _cfg.wifi_pass);
  } else {
    WiFi.mode(WIFI_AP);   // nothing configured yet: go straight to set-up mode
  }
}

void Gateway::wifiLoop() {
  bool up = WiFi.status() == WL_CONNECTED;
  uint32_t now = millis();

  if (up) {
    _wifi_down_since = 0;
    if (!udp_started) { udp.begin(TEMPEST_UDP_PORT); udp_started = true; }
    if (!ntp_started) {
      // the SNTP client keeps these pointers; _cfg lives for the whole run
      configTzTime(_cfg.tz, _cfg.ntp1[0] ? _cfg.ntp1 : "pool.ntp.org", _cfg.ntp2[0] ? _cfg.ntp2 : nullptr);
      ntp_started = true;
    }
    if (_ap_started_at == 0) _ap_started_at = now;     // "connected since"
    if (_ap_active && now - _ap_started_at > AP_LINGER_MS) stopAp();   // let set-up AP linger a bit, then drop it
    if (!_mdns_on && MDNS.begin(_host_name)) { MDNS.addService("http", "tcp", 80); _mdns_on = true; }   // http://tempest-gw-xxxx.local
  } else {
    _ap_started_at = 0;
    if (_wifi_down_since == 0) _wifi_down_since = now;
    bool want_ap = _cfg.wifi_ssid[0] == 0 || (now - _wifi_down_since > AP_FALLBACK_MS);
    if (want_ap && !_ap_active) startAp();
  }
  setupLoop();

  // NTP: hand the time to the mesh clock periodically
  if (ntp_started && (int32_t)(now - next_ntp_push) >= 0) {
    time_t t = time(nullptr);
    if (t > 1700000000) {
      _ntp_time = (uint32_t)t;
      next_ntp_push = now + NTP_PUSH_INTERVAL_MS;
    } else {
      next_ntp_push = now + 5000;
    }
  }
}

/* ------------------------------------------------------------------ Tempest */

void Gateway::udpLoop() {
  if (!udp_started) return;
  static char buf[1024];
  for (int i = 0; i < 4; i++) {    // drain a few packets per pass
    int n = udp.parsePacket();
    if (n <= 0) return;
    int r = udp.read(buf, sizeof(buf) - 1);
    if (r <= 0) continue;
    buf[r] = 0;
    lock();
    _udp_packets++;
    copyStr(_udp_last_from, sizeof(_udp_last_from), udp.remoteIP().toString().c_str());
    unlock();
    if (_cfg.tempest_enabled) handleTempestPacket(buf, r);
  }
}

void Gateway::handleTempestPacket(const char* buf, size_t len) {
  JsonDocument d;
  if (deserializeJson(d, buf, len)) return;
  const char* type = d["type"] | "";
  lock();
  copyStr(_udp_last_type, sizeof(_udp_last_type), type);
  unlock();

  if (strcmp(type, "obs_st") == 0) {
    JsonArrayConst obs = d["obs"][0];
    if (obs.isNull()) return;
    float v, epoch_f;
    if (!getObs(obs, 0, epoch_f)) return;
    uint32_t epoch = (uint32_t)epoch_f;

    lock();
    TempestData& t = _tempest;
    copyStr(t.serial, sizeof(t.serial), d["serial_number"] | "");
    t.obs_epoch = epoch;
    if (getObs(obs, 1, v))  t.wind_lull_ms = v;
    if (getObs(obs, 2, v))  t.wind_avg_ms = v;
    if (getObs(obs, 3, v))  t.wind_gust_ms = v;
    if (getObs(obs, 4, v))  t.wind_dir_deg = v;
    if (getObs(obs, 6, v))  t.station_pressure_mb = v;
    if (getObs(obs, 7, v))  t.temp_c = v;
    if (getObs(obs, 8, v))  t.humidity = v;
    if (getObs(obs, 9, v))  t.lux = v;
    if (getObs(obs, 10, v)) t.uv = v;
    if (getObs(obs, 11, v)) t.solar_wm2 = v;
    if (getObs(obs, 16, v)) t.battery_v = v;

    // rain: obs_st only carries the last minute, so keep a running total since local midnight
    int day = dayKey(epoch);
    if (t.rain_day != day) { t.rain_today_mm = 0; t.rain_day = day; _rain_dirty = true; }
    if (getObs(obs, 12, v) && v > 0) { t.rain_today_mm += v; _rain_dirty = true; }
    rtc_rain_mm = t.rain_today_mm; rtc_rain_day = t.rain_day; rtc_rain_magic = RAIN_MAGIC;

    // lightning: per-minute bins over the last hour
    float cnt = 0;
    getObs(obs, 15, cnt);
    if (cnt > 0 && getObs(obs, 14, v) && v > 0) { t.last_strike_km = v; t.last_strike_epoch = epoch; }
    binStrikes(epoch, cnt > 0 ? (uint16_t)cnt : 0);

    recordPressure(epoch);   // every 10 min, by the Tempest's own clock
    t.source = WX_SRC_TEMPEST;
    t.has_lightning = true;
    t.batt_low = -1;
    t.valid = true;
    t.last_obs_millis = millis();
    unlock();

  } else if (strcmp(type, "rapid_wind") == 0) {
    JsonArrayConst ob = d["ob"];
    float s, dir;
    if (getObs(ob, 1, s) && getObs(ob, 2, dir)) {
      lock();
      _tempest.rapid_wind_ms = s;
      _tempest.rapid_wind_dir = dir;
      unlock();
    }

  } else if (strcmp(type, "evt_strike") == 0) {
    JsonArrayConst evt = d["evt"];
    float ep, km;
    if (getObs(evt, 0, ep) && getObs(evt, 1, km)) {
      lock();
      _tempest.last_strike_km = km;
      _tempest.last_strike_epoch = (uint32_t)ep;
      unlock();
    }

  } else if (strcmp(type, "hub_status") == 0) {
    lock();
    _tempest.rssi_hub = d["rssi"] | 0;
    unlock();
  }
}

// caller holds the lock
void Gateway::binStrikes(uint32_t epoch, uint16_t count) {
  uint32_t minute = epoch / 60;
  int bin = minute % 60;
  if (_strike_bin_minute[bin] != minute) { _strike_bin_minute[bin] = minute; _strike_bins[bin] = 0; }
  _strike_bins[bin] += count;
  uint32_t total = 0;
  for (int i = 0; i < 60; i++) if (_strike_bin_minute[i] + 60 > minute) total += _strike_bins[i];
  _tempest.strikes_last_hour = total > 65535 ? 65535 : total;
}

// caller holds the lock
void Gateway::recordPressure(uint32_t epoch) {
  const TempestData& t = _tempest;
  uint8_t last = (rtc_p_head + P_SLOTS - 1) % P_SLOTS;
  if (t.station_pressure_mb > 0 && epoch > 0 &&
      (rtc_p_epoch[last] == 0 || epoch >= rtc_p_epoch[last] + P_INTERVAL_S || epoch < rtc_p_epoch[last])) {
    rtc_p_epoch[rtc_p_head] = epoch;
    rtc_p_hpa[rtc_p_head] = seaLevelPressure(t.station_pressure_mb, t.temp_c);
    rtc_p_head = (rtc_p_head + 1) % P_SLOTS;
  }
}

/* ------------------------------------------------------------------ station uploads */

// "2026-12-31 22:15:03" (UTC) -> epoch; 0 if it doesn't parse
static uint32_t parseDateUtc(const char* s) {
  int Y, M, D, h, m, sec;
  if (!s || sscanf(s, "%d-%d-%d%*[ +T]%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6 || Y < 2020) return 0;
  // days since 1970-01-01 (Howard Hinnant's days_from_civil)
  Y -= M <= 2;
  int era = Y / 400, yoe = Y - era * 400;
  int doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = (long)era * 146097 + doe - 719468;
  return (uint32_t)(days * 86400L + h * 3600L + m * 60L + sec);
}

// Ecowitt, Ambient and Weather Underground all send US units under mostly the same field names:
// tempf, humidity, winddir, windspeedmph, windgustmph, dailyrainin, solarradiation, uv, barom*in.
bool Gateway::handleStationUpload(StationField get, void* ctx, const char* from_ip) {
  if (!_cfg.station_enabled) return false;
  auto num = [&](const char* name, float& v) -> bool {
    const char* s = get(ctx, name);
    if (!s || !*s) return false;
    char* end; v = strtof(s, &end);
    return end != s && v > -9990;              // WU uses -9999 for "no value"
  };
  float tf, v;
  if (!num("tempf", tf)) return false;         // every protocol sends this; without it, not ours

  const char* passkey = get(ctx, "PASSKEY");
  const char* stype = get(ctx, "stationtype");
  const char* model = get(ctx, "model");
  const char* kind = "Weather Underground";
  if (passkey) kind = (stype && !strncasecmp(stype, "AMBWeather", 10)) ? "Ambient" : "Ecowitt";

  // time: ours if NTP has set it, else the console's own UTC timestamp
  uint32_t epoch = (uint32_t)time(nullptr);
  if (epoch < 1700000000UL) epoch = parseDateUtc(get(ctx, "dateutc"));

  lock();
  TempestData& t = _tempest;
  _st_uploads++;
  copyStr(_st_last_from, sizeof(_st_last_from), from_ip);
  snprintf(_st_last_kind, sizeof(_st_last_kind), "%s %s", kind, model ? model : stype ? stype : "");
  snprintf(t.serial, sizeof(t.serial), "%s", model ? model : stype ? stype : kind);
  t.obs_epoch = epoch;
  t.temp_c = (tf - 32.0f) * 5.0f / 9.0f;
  if (num("humidity", v)) t.humidity = v;
  if (num("winddir", v)) t.wind_dir_deg = v;
  if (num("windspeedmph", v)) { t.wind_avg_ms = v * 0.44704f; t.wind_lull_ms = t.wind_avg_ms; }
  if (num("windgustmph", v)) t.wind_gust_ms = v * 0.44704f;
  t.rapid_wind_ms = t.wind_avg_ms;             // no 3-second wind from a console
  t.rapid_wind_dir = t.wind_dir_deg;
  if (num("solarradiation", v)) { t.solar_wm2 = v; t.lux = v * 126.7f; }   // consoles give W/m², lux is estimated
  if (num("uv", v) || num("UV", v)) t.uv = v;

  // pressure: absolute (station) if sent; otherwise back the console's sea-level value out
  if (num("baromabsin", v)) t.station_pressure_mb = v * 33.8639f;
  else if (num("baromrelin", v) || num("baromin", v)) {
    float ratio = seaLevelPressure(1000.0f, t.temp_c) / 1000.0f;
    t.station_pressure_mb = v * 33.8639f / ratio;
  }

  // rain: the console keeps the day's total itself
  if (num("dailyrainin", v) || num("drain_piezo", v)) {
    t.rain_today_mm = v * 25.4f;
    t.rain_day = epoch ? dayKey(epoch) : t.rain_day;
    rtc_rain_mm = t.rain_today_mm; rtc_rain_day = t.rain_day; rtc_rain_magic = RAIN_MAGIC;
    _rain_dirty = true;
  }

  // lightning sensor (Ecowitt WH57 / Ambient WH31L): a daily counter, distance in km, time of last strike
  float cnt;
  if (num("lightning_num", cnt) || num("lightning_day", cnt)) {
    t.has_lightning = true;
    int32_t c = (int32_t)cnt;
    uint16_t add = 0;
    if (_st_light_prev >= 0) add = c >= _st_light_prev ? c - _st_light_prev : c;   // counter resets at midnight
    _st_light_prev = c;
    if (num("lightning", v) || num("lightning_distance", v)) t.last_strike_km = v;
    if (num("lightning_time", v)) t.last_strike_epoch = v > 1e11f ? (uint32_t)(v / 1000) : (uint32_t)v;
    if (epoch) binStrikes(epoch, add);
  } else {
    t.has_lightning = false;
  }

  // battery: Ambient "battout" 1 = OK; Ecowitt "wh65batt" 0 = OK; some arrays report volts
  t.battery_v = 0;
  t.batt_low = -1;
  if (num("battout", v)) t.batt_low = v < 0.5f;
  else if (num("wh65batt", v)) t.batt_low = v > 0.5f;
  if (num("wh90batt", v) || num("wh80batt", v)) t.battery_v = v;

  recordPressure(epoch);
  t.source = WX_SRC_STATION;
  t.valid = true;
  t.last_obs_millis = millis();
  unlock();
  return true;
}

/* ------------------------------------------------------------------ MQTT */

void Gateway::handleMqttMessage(const char* topic, const uint8_t* payload, unsigned int len) {
  // copy payload into a terminated buffer
  static char buf[1024];
  unsigned int n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
  memcpy(buf, payload, n);
  buf[n] = 0;

  JsonDocument d;
  bool parsed = false, is_json = false;

  for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
    const MqttMap& m = _cfg.maps[i];
    if (!m.enabled || !topicMatches(m.topic, topic)) continue;

    float v;
    bool ok;
    if (m.json_key[0] == 0) {
      ok = parseScalar(buf, v);
    } else {
      if (!parsed) { is_json = !deserializeJson(d, buf, n); parsed = true; }
      if (!is_json) continue;
      JsonVariantConst cur = d.as<JsonVariantConst>();
      char path[48];
      copyStr(path, sizeof(path), m.json_key);
      char* save;
      for (char* tok = strtok_r(path, ".", &save); tok && !cur.isNull(); tok = strtok_r(NULL, ".", &save)) {
        if (cur.is<JsonArrayConst>() && isdigit((unsigned char)tok[0])) cur = cur[atoi(tok)];
        else cur = cur[(const char*)tok];
      }
      ok = variantToFloat(cur, v);
    }
    if (!ok) continue;

    lock();
    _mqtt_vals[i].value = v * m.scale + m.offset;
    _mqtt_vals[i].valid = true;
    _mqtt_vals[i].last_millis = millis();
    unlock();
  }
}

void Gateway::mqttLoop() {
  if (!_cfg.mqtt_enabled || _cfg.mqtt_host[0] == 0) return;
  if (WiFi.status() != WL_CONNECTED) return;

  if (mqtt.connected()) { mqtt.loop(); return; }

  uint32_t now = millis();
  if ((int32_t)(now - _next_mqtt_attempt) < 0) return;
  _next_mqtt_attempt = now + MQTT_RETRY_MS;

  static bool configured = false;
  if (!configured) {
    mqtt.setServer(_cfg.mqtt_host, _cfg.mqtt_port);
    mqtt.setBufferSize(1024);
    mqtt.setSocketTimeout(5);
    mqtt.setKeepAlive(30);
    mqtt.setCallback([this](char* topic, uint8_t* payload, unsigned int len) {
      handleMqttMessage(topic, payload, len);
    });
    configured = true;
  }
  bool ok = _cfg.mqtt_user[0]
    ? mqtt.connect(_cfg.mqtt_client_id, _cfg.mqtt_user, _cfg.mqtt_pass)
    : mqtt.connect(_cfg.mqtt_client_id);
  if (ok) {
    for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
      if (_cfg.maps[i].enabled && _cfg.maps[i].topic[0]) mqtt.subscribe(_cfg.maps[i].topic);
    }
  }
}

/* ------------------------------------------------------------------ task */

void Gateway::taskLoop() {
  wifiLoop();
  udpLoop();
  mqttLoop();
  observer.loop();
  bool restarting = _restart_at && (int32_t)(millis() - _restart_at) >= 0;
  if (_rain_dirty && (restarting || millis() - _rain_saved_at > 10 * 60000UL)) saveRain();   // at most every 10 min
  if (restarting) ESP.restart();
}

/* ------------------------------------------------------------------ status */

String Gateway::statusJson() {
  JsonDocument d;
  d["node"] = nodeName();
  d["version"] = GATEWAY_VERSION;
  d["meshcore_version"] = FIRMWARE_VERSION;
  d["location"] = locationName();
  d["uptime_s"] = millis() / 1000;
  d["heap"] = ESP.getFreeHeap();
  JsonObject w = d["wifi"].to<JsonObject>();
  w["connected"] = WiFi.status() == WL_CONNECTED;
  w["ssid"] = _cfg.wifi_ssid;
  w["ip"] = WiFi.localIP().toString();
  w["rssi"] = WiFi.RSSI();
  w["ap"] = _ap_active ? _ap_name : "";
  time_t now = time(nullptr);
  d["time"] = now > 1700000000 ? (uint32_t)now : 0;
  if (now > 1700000000) {
    char lt[40];
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(lt, sizeof(lt), "%a %b %e %l:%M %p %Z", &tmv);
    d["local_time"] = lt;
  }
  d["ntp"] = _cfg.ntp1;

  float p_trend = 0; const char* p_words = nullptr;
  bool have_trend = pressureTrend(p_trend, p_words);   // takes the lock itself, so do it first
  lock();
  TempestData t = _tempest;
  bool t_fresh = t.valid && fresh(t.last_obs_millis);
  d["wind_units"] = windUnitName();
  d["rain_units"] = rainUnitName();
  JsonObject tj = d["tempest"].to<JsonObject>();
  tj["enabled"] = (bool)_cfg.tempest_enabled;
  tj["channel"] = _cfg.tempest_channel;
  tj["fresh"] = t_fresh;
  tj["udp_packets"] = _udp_packets;
  tj["udp_last_from"] = _udp_last_from;
  tj["udp_last_type"] = _udp_last_type;
  tj["station_enabled"] = (bool)_cfg.station_enabled;
  tj["station_port"] = _cfg.station_port;
  tj["station_uploads"] = _st_uploads;
  tj["station_from"] = _st_last_from;
  tj["station_kind"] = _st_last_kind;
  tj["source"] = t.source == WX_SRC_STATION ? "station" : t.source == WX_SRC_TEMPEST ? "tempest" : "";
  if (t.valid) {
    tj["serial"] = t.serial;
    tj["age_s"] = (millis() - t.last_obs_millis) / 1000;
    tj["temp_c"] = t.temp_c;
    tj["humidity"] = t.humidity;
    tj["pressure_hpa"] = seaLevelPressure(t.station_pressure_mb, t.temp_c);
    tj["station_pressure_hpa"] = t.station_pressure_mb;
    if (have_trend) { tj["pressure_trend"] = p_words; tj["pressure_change_3h"] = p_trend; }
    tj["wind_avg"] = windToUnits(t.wind_avg_ms);
    tj["wind_gust"] = windToUnits(t.wind_gust_ms);
    tj["wind_lull"] = windToUnits(t.wind_lull_ms);
    tj["wind_dir"] = t.wind_dir_deg;
    tj["wind_now"] = windToUnits(t.rapid_wind_ms);
    tj["wind_now_dir"] = t.rapid_wind_dir;
    tj["rain_today"] = rainToUnits(t.rain_today_mm);
    tj["uv"] = t.uv;
    tj["lux"] = t.lux;
    tj["solar_wm2"] = t.solar_wm2;
    tj["battery_v"] = t.battery_v;
    tj["batt_low"] = t.batt_low;
    tj["has_lightning"] = t.has_lightning;
    tj["strikes_hour"] = t.strikes_last_hour;
    tj["last_strike_km"] = t.last_strike_km;
    tj["last_strike_epoch"] = t.last_strike_epoch;
  }
  JsonObject mj = d["mqtt"].to<JsonObject>();
  mj["enabled"] = (bool)_cfg.mqtt_enabled;
  mj["connected"] = mqtt.connected();
  mj["host"] = _cfg.mqtt_host;
  JsonArray va = mj["values"].to<JsonArray>();
  for (int i = 0; i < GW_MAX_MQTT_MAPS; i++) {
    const MqttMap& m = _cfg.maps[i];
    if (!m.enabled) continue;
    JsonObject o = va.add<JsonObject>();
    o["topic"] = m.topic;
    o["key"] = m.json_key;
    o["type"] = mapTypeNames[m.type < MAP_TYPE_COUNT ? m.type : MAP_ANALOG];
    o["channel"] = m.channel;
    if (_mqtt_vals[i].valid) {
      o["value"] = _mqtt_vals[i].value;
      o["age_s"] = (millis() - _mqtt_vals[i].last_millis) / 1000;
      o["fresh"] = fresh(_mqtt_vals[i].last_millis);
    }
  }
  unlock();

  String out;
  serializeJson(d, out);
  return out;
}

/* ------------------------------------------------------------------ CLI */

static const char* compass(float deg) {
  static const char* pts[] = {"N","NNE","NE","ENE","E","ESE","SE","SSE","S","SSW","SW","WSW","W","WNW","NW","NNW"};
  int i = (int)((deg + 11.25f) / 22.5f) & 15;
  return pts[i];
}

const char* Gateway::locationName() const {
  return _cfg.location[0] ? _cfg.location : nodeName();
}

bool Gateway::weatherText(char* out, size_t sz) {
  return renderTemplate(DEFAULT_TEMPLATE, out, sz);
}

// ---- reply templates ----
// Tokens (any unknown {thing} is left as typed):
//   {loc} {node} {temp} {tempf} {tempc} {rh} {dew} {pres} {wind} {speed} {gust} {dir} {deg}
//   {rain} {uv} {lux} {solar} {lightning} {strikes} {batt} {time} {age} {mqtt1}..{mqtt8}
bool Gateway::renderTemplate(const char* tmpl, char* out, size_t sz) {
  if (!tmpl || !tmpl[0]) tmpl = DEFAULT_TEMPLATE;
  TempestData t;
  bool have = getTempest(t);
  static const char* NEEDS_TEMPEST[] = { "temp", "tempf", "tempc", "rh", "dew", "pres", "trend", "pchange", "wind", "speed", "gust", "dir",
                                         "deg", "rain", "uv", "lux", "solar", "lightning", "strikes", "batt", "age" };
  size_t o = 0;
  out[0] = 0;
  auto put = [&](const char* s) { while (*s && o + 1 < sz) out[o++] = *s++; out[o] = 0; };
  char v[48];

  for (const char* p = tmpl; *p && o + 1 < sz; ) {
    if (*p != '{') { out[o++] = *p++; out[o] = 0; continue; }
    const char* e = strchr(p, '}');
    if (!e || e - p > 12) { out[o++] = *p++; out[o] = 0; continue; }
    char tok[16];
    size_t tl = e - p - 1;
    memcpy(tok, p + 1, tl);
    tok[tl] = 0;
    p = e + 1;

    bool needs = false;
    for (const char* n : NEEDS_TEMPEST) if (strcmp(tok, n) == 0) { needs = true; break; }
    if (needs && !have) {
      snprintf(out, sz, "%s: no recent weather data", locationName());
      return false;
    }
    v[0] = 0;
    float tf = t.temp_c * 9.0f / 5.0f + 32.0f;
    if (!strcmp(tok, "loc")) put(locationName());
    else if (!strcmp(tok, "node")) put(nodeName());
    else if (!strcmp(tok, "temp")) { if (_cfg.temp_units == 1) snprintf(v, sizeof(v), "%.1f\xC2\xB0" "C", t.temp_c); else snprintf(v, sizeof(v), "%.0f\xC2\xB0" "F", tf); put(v); }
    else if (!strcmp(tok, "tempf")) { snprintf(v, sizeof(v), "%.0f\xC2\xB0" "F", tf); put(v); }
    else if (!strcmp(tok, "tempc")) { snprintf(v, sizeof(v), "%.1f\xC2\xB0" "C", t.temp_c); put(v); }
    else if (!strcmp(tok, "rh")) { snprintf(v, sizeof(v), "%.0f%%", t.humidity); put(v); }
    else if (!strcmp(tok, "dew")) {
      float g = logf(fmaxf(t.humidity, 1.0f) / 100.0f) + 17.62f * t.temp_c / (243.12f + t.temp_c);
      float dp = 243.12f * g / (17.62f - g);
      if (_cfg.temp_units == 1) snprintf(v, sizeof(v), "%.0f\xC2\xB0" "C", dp); else snprintf(v, sizeof(v), "%.0f\xC2\xB0" "F", dp * 9.0f / 5.0f + 32.0f);
      put(v);
    }
    else if (!strcmp(tok, "pres")) {
      float pr = seaLevelPressure(t.station_pressure_mb, t.temp_c);
      if (_cfg.pressure_units == 1) snprintf(v, sizeof(v), "%.0f hPa", pr); else snprintf(v, sizeof(v), "%.2f inHg", pr * 0.02953f);
      put(v);
    }
    else if (!strcmp(tok, "trend") || !strcmp(tok, "pchange")) {
      float ch; const char* w;
      if (pressureTrend(ch, w)) {
        if (tok[0] == 't') put(w);
        else if (_cfg.pressure_units == 1) { snprintf(v, sizeof(v), "%+.1f hPa/3h", ch); put(v); }
        else { snprintf(v, sizeof(v), "%+.2f inHg/3h", ch * 0.02953f); put(v); }
      } else if (o > 0 && out[o - 1] == ' ') {
        out[--o] = 0;   // no trend yet: render nothing, and drop the space before it
      }
    }
    else if (!strcmp(tok, "wind")) {
      float avg = windToUnits(t.wind_avg_ms), gust = windToUnits(t.wind_gust_ms);
      if (avg < 0.5f && gust < 0.5f) snprintf(v, sizeof(v), "Wind calm");
      else snprintf(v, sizeof(v), "Wind %s %.0f %s, gust %.0f", compass(t.wind_dir_deg), avg, windUnitName(), gust);
      put(v);
    }
    else if (!strcmp(tok, "speed")) { snprintf(v, sizeof(v), "%.0f %s", windToUnits(t.wind_avg_ms), windUnitName()); put(v); }
    else if (!strcmp(tok, "gust")) { snprintf(v, sizeof(v), "%.0f %s", windToUnits(t.wind_gust_ms), windUnitName()); put(v); }
    else if (!strcmp(tok, "dir")) put(compass(t.wind_dir_deg));
    else if (!strcmp(tok, "deg")) { snprintf(v, sizeof(v), "%.0f\xC2\xB0", t.wind_dir_deg); put(v); }
    else if (!strcmp(tok, "rain")) {
      if (_cfg.rain_units == RAIN_MM) snprintf(v, sizeof(v), "%.1f mm", t.rain_today_mm);
      else snprintf(v, sizeof(v), "%.2f in", rainToUnits(t.rain_today_mm));
      put(v);
    }
    else if (!strcmp(tok, "uv")) { snprintf(v, sizeof(v), "%.1f", t.uv); put(v); }
    else if (!strcmp(tok, "lux")) { snprintf(v, sizeof(v), "%.0f lux", t.lux); put(v); }
    else if (!strcmp(tok, "solar")) { snprintf(v, sizeof(v), "%.0f W/m2", t.solar_wm2); put(v); }
    else if (!strcmp(tok, "lightning")) {
      if (!t.has_lightning) v[0] = 0;          // no sensor: say nothing (the tidy-up drops the stray ".")
      else if (t.strikes_last_hour == 0) snprintf(v, sizeof(v), "No lightning");
      else snprintf(v, sizeof(v), "Lightning %u/hr, %.0f km", t.strikes_last_hour, t.last_strike_km);
      put(v);
    }
    else if (!strcmp(tok, "strikes")) { snprintf(v, sizeof(v), "%u", t.strikes_last_hour); put(v); }
    else if (!strcmp(tok, "batt")) {
      if (t.battery_v > 0) snprintf(v, sizeof(v), "%.2f V", t.battery_v);
      else snprintf(v, sizeof(v), "%s", t.batt_low < 0 ? "" : t.batt_low ? "Low" : "OK");
      put(v);
    }
    else if (!strcmp(tok, "age")) {
      uint32_t a = (millis() - t.last_obs_millis) / 1000;
      if (a < 90) snprintf(v, sizeof(v), "%us ago", (unsigned)a); else snprintf(v, sizeof(v), "%um ago", (unsigned)(a / 60));
      put(v);
    }
    else if (!strcmp(tok, "time")) {
      time_t now = time(nullptr);
      if (now > 1700000000) { struct tm tmv; localtime_r(&now, &tmv); strftime(v, sizeof(v), "%l:%M %p", &tmv); put(v[0] == ' ' ? v + 1 : v); }
      else put("--:--");
    }
    else if (!strncmp(tok, "mqtt", 4) && tok[4] >= '1' && tok[4] <= '8' && tok[5] == 0) {
      int i = tok[4] - '1';
      lock();
      MqttValue mv = _mqtt_vals[i];
      bool fresh_v = mv.valid && fresh(mv.last_millis);
      unlock();
      if (fresh_v) {
        snprintf(v, sizeof(v), "%.2f", mv.value);
        char* d = strchr(v, '.');     // trim trailing zeros: 21.50 -> 21.5, 3.00 -> 3
        if (d) { char* z = v + strlen(v) - 1; while (z > d && *z == '0') *z-- = 0; if (z == d) *z = 0; }
      } else {
        strcpy(v, "?");
      }
      put(v);
    }
    else { put("{"); put(tok); put("}"); }
  }
  // Tidy up after tokens that had nothing to say (e.g. {lightning} with no sensor):
  // "UV 2. ." -> "UV 2.", "a ,b" -> "a,b", double spaces -> one, no trailing space.
  size_t w = 0;
  for (size_t r = 0; out[r]; r++) {
    char c = out[r];
    if (c == ' ' && (w == 0 || out[w - 1] == ' ')) continue;                       // leading / double space
    if ((c == '.' || c == ',') && w > 0 && out[w - 1] == ' ') w--;               // space before punctuation
    if ((c == '.' || c == ',') && w > 0 && (out[w - 1] == '.' || out[w - 1] == ',')) {   // ". ." / ", ." -> "."
      if (c == '.') out[w - 1] = '.';
      continue;
    }
    out[w++] = c;
  }
  while (w > 0 && out[w - 1] == ' ') w--;
  out[w] = 0;
  return true;
}

bool Gateway::pressureTrend(float& change, const char*& words) {
  TempestData t;
  if (!getTempest(t)) return false;
  uint32_t now = t.obs_epoch;
  float p_now = seaLevelPressure(t.station_pressure_mb, t.temp_c);
  // oldest sample within the last 3 h (+5 min slack)
  uint32_t best_epoch = 0;
  float best_p = 0;
  for (int i = 0; i < P_SLOTS; i++) {
    uint32_t e = rtc_p_epoch[i];
    if (e == 0 || e > now || now - e > 3 * 3600 + 300) continue;
    if (best_epoch == 0 || e < best_epoch) { best_epoch = e; best_p = rtc_p_hpa[i]; }
  }
  if (best_epoch == 0 || now - best_epoch < 3600) return false;   // need an hour of history
  change = (p_now - best_p) * (3.0f * 3600.0f) / (float)(now - best_epoch);   // scale to 3 h
  float a = fabsf(change);
  if (a < 0.7f)      words = "steady";
  else if (a < 2.0f) words = change > 0 ? "rising slowly" : "falling slowly";
  else               words = change > 0 ? "rising rapidly" : "falling rapidly";
  return true;
}

#define DEG "\xF8"   // degree sign in the OLED's CP437 font

int Gateway::weatherPages(OledPage* pg, int max) {
  TempestData t;
  if (!getTempest(t) || max < 7) return 0;
  int n = 0;
  auto add = [&](const char* label, const char* big, const char* sub) {
    copyStr(pg[n].label, sizeof(pg[n].label), label);
    copyStr(pg[n].big, sizeof(pg[n].big), big);
    copyStr(pg[n].sub, sizeof(pg[n].sub), sub);
    n++;
  };
  char big[16], sub[32];
  float tf = t.temp_c * 9.0f / 5.0f + 32.0f;

  // temperature
  if (_cfg.temp_units == 1) { snprintf(big, sizeof(big), "%.1f" DEG "C", t.temp_c); snprintf(sub, sizeof(sub), "%.0f" DEG "F", tf); }
  else                      { snprintf(big, sizeof(big), "%.0f" DEG "F", tf);       snprintf(sub, sizeof(sub), "%.1f" DEG "C", t.temp_c); }
  add("TEMPERATURE", big, sub);

  // humidity + dew point (Magnus formula)
  float g = logf(fmaxf(t.humidity, 1.0f) / 100.0f) + 17.62f * t.temp_c / (243.12f + t.temp_c);
  float dp = 243.12f * g / (17.62f - g);
  snprintf(big, sizeof(big), "%.0f%%", t.humidity);
  if (_cfg.temp_units == 1) snprintf(sub, sizeof(sub), "Dew point %.0f" DEG "C", dp);
  else                      snprintf(sub, sizeof(sub), "Dew point %.0f" DEG "F", dp * 9.0f / 5.0f + 32.0f);
  add("HUMIDITY", big, sub);

  // pressure
  float p = seaLevelPressure(t.station_pressure_mb, t.temp_c);
  if (_cfg.pressure_units == 1) { snprintf(big, sizeof(big), "%.0f", p);            snprintf(sub, sizeof(sub), "hPa  (%.2f inHg)", p * 0.02953f); }
  else                          { snprintf(big, sizeof(big), "%.2f", p * 0.02953f); snprintf(sub, sizeof(sub), "inHg  (%.0f hPa)", p); }
  {
    float ch; const char* w;
    if (pressureTrend(ch, w)) snprintf(sub, sizeof(sub), "%s, %s", _cfg.pressure_units == 1 ? "hPa" : "inHg", w);   // "inHg, falling slowly"
  }
  add("PRESSURE", big, sub);

  // wind
  float avg = windToUnits(t.wind_avg_ms), gust = windToUnits(t.wind_gust_ms);
  if (avg < 0.5f && gust < 0.5f) { snprintf(big, sizeof(big), "Calm"); snprintf(sub, sizeof(sub), " "); }
  else {
    snprintf(big, sizeof(big), "%s %.0f", compass(t.wind_dir_deg), avg);
    snprintf(sub, sizeof(sub), "%s, gust %.0f  %.0f" DEG, windUnitName(), gust, t.wind_dir_deg);
  }
  add("WIND", big, sub);

  // rain
  if (_cfg.rain_units == RAIN_MM) { snprintf(big, sizeof(big), "%.1f", t.rain_today_mm);            snprintf(sub, sizeof(sub), "mm since midnight"); }
  else                            { snprintf(big, sizeof(big), "%.2f", rainToUnits(t.rain_today_mm)); snprintf(sub, sizeof(sub), "in since midnight"); }
  add("RAIN TODAY", big, sub);

  // sun
  snprintf(big, sizeof(big), "%.1f", t.uv);
  snprintf(sub, sizeof(sub), "%.0f W/m2  %.0fk lux", t.solar_wm2, t.lux / 1000.0f);
  add("UV INDEX", big, sub);

  // lightning (only with a sensor)
  if (t.has_lightning) {
    snprintf(big, sizeof(big), "%u", t.strikes_last_hour);
    if (t.strikes_last_hour) snprintf(sub, sizeof(sub), "/hr, last %.0f km", t.last_strike_km);
    else                     snprintf(sub, sizeof(sub), "strikes last hour");
    add("LIGHTNING", big, sub);
  }

  return n;
}

bool Gateway::handleCommand(char* cmd, char* reply) {
  if (strcmp(cmd, "ver") == 0) {   // answer before MeshCore's own 'ver' so both versions show
    snprintf(reply, 160, "Tempest GW v%s (MeshCore %s, %s)", GATEWAY_VERSION, FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
    return true;
  }
  if (strcmp(cmd, "wx") == 0) {
    weatherText(reply, 160);
    return true;
  }
  if (strcmp(cmd, "rain") == 0 || strncmp(cmd, "rain set ", 9) == 0) {
    lock();
    if (cmd[4]) {   // rain set <amount in the page's rain units>: correct today's total
      float v = atof(&cmd[9]);
      uint32_t now = _tempest.obs_epoch ? _tempest.obs_epoch : (uint32_t)time(nullptr);
      if (v < 0 || now < 1700000000UL) { unlock(); strcpy(reply, "Need a valid amount and the time (NTP or a Tempest report)"); return true; }
      _tempest.rain_today_mm = _cfg.rain_units == RAIN_MM ? v : v * 25.4f;
      _tempest.rain_day = dayKey(now);
      rtc_rain_mm = _tempest.rain_today_mm; rtc_rain_day = _tempest.rain_day; rtc_rain_magic = RAIN_MAGIC;
      _rain_dirty = true; _rain_saved_at = millis() - 10 * 60000UL;   // save on the next pass
    }
    snprintf(reply, 160, "Rain today %.2f %s", rainToUnits(_tempest.rain_today_mm), rainUnitName());
    unlock();
    return true;
  }
  if (strcmp(cmd, "wifi") == 0 || strcmp(cmd, "wifi status") == 0) {
    if (WiFi.status() == WL_CONNECTED) {
      snprintf(reply, 160, "Wi-Fi %s %s %ddBm%s", _cfg.wifi_ssid, WiFi.localIP().toString().c_str(), WiFi.RSSI(),
               _ap_active ? " (setup AP on)" : "");
    } else if (_ap_active) {
      snprintf(reply, 160, "Not connected. Setup AP %s at %s", _ap_name, WiFi.softAPIP().toString().c_str());
    } else {
      snprintf(reply, 160, "Not connected (ssid '%s')", _cfg.wifi_ssid);
    }
    return true;
  }
  if (strncmp(cmd, "wifi ssid ", 10) == 0) {
    lock(); copyStr(_cfg.wifi_ssid, sizeof(_cfg.wifi_ssid), &cmd[10]); saveConfig(); unlock();
    strcpy(reply, "OK - 'wifi apply' to reconnect");
    return true;
  }
  if (strncmp(cmd, "wifi pass ", 10) == 0) {
    lock(); copyStr(_cfg.wifi_pass, sizeof(_cfg.wifi_pass), &cmd[10]); saveConfig(); unlock();
    strcpy(reply, "OK - 'wifi apply' to reconnect");
    return true;
  }
  if (strcmp(cmd, "wifi apply") == 0) {
    requestRestart(2000);
    strcpy(reply, "OK - rebooting to apply Wi-Fi");
    return true;
  }
  if (strcmp(cmd, "start ota") == 0) {   // the stock OTA would clash with our web server
    if (WiFi.status() == WL_CONNECTED)
      snprintf(reply, 160, "OTA: http://%s/update", WiFi.localIP().toString().c_str());
    else
      snprintf(reply, 160, "OTA: join %s, then http://%s/update", _ap_name, WiFi.softAPIP().toString().c_str());
    return true;
  }
  return false;
}

/* ------------------------------------------------------------------ web console queue */

static void sanitize(char* dst, size_t sz, const char* src) {
  size_t j = 0;
  for (size_t i = 0; src && src[i] && j < sz - 1; i++) {
    unsigned char c = src[i];
    if (c >= 0x20 && c != 0x7F) dst[j++] = c;
  }
  dst[j] = 0;
  while (j > 0 && dst[j - 1] == ' ') dst[--j] = 0;   // trim trailing spaces
}

uint32_t Gateway::enqueueCli(const char* cmd) {
  lock();
  // reuse a free slot, else the oldest finished one
  int pick = -1;
  for (int i = 0; i < GW_CLI_SLOTS; i++) if (_cli[i].state == 0) { pick = i; break; }
  if (pick < 0) {
    uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < GW_CLI_SLOTS; i++)
      if (_cli[i].state == 2 && _cli[i].id < oldest) { oldest = _cli[i].id; pick = i; }
  }
  uint32_t id = 0;
  if (pick >= 0) {
    CliSlot& c = _cli[pick];
    sanitize(c.cmd, sizeof(c.cmd), cmd);
    c.reply[0] = 0;
    c.id = id = _cli_next_id++;
    c.state = c.cmd[0] ? 1 : 2;   // blank command: nothing to run
  }
  unlock();
  return id;
}

bool Gateway::nextCli(uint32_t& id, char* cmd) {
  bool found = false;
  lock();
  uint32_t lowest = 0xFFFFFFFF;
  int pick = -1;
  for (int i = 0; i < GW_CLI_SLOTS; i++)
    if (_cli[i].state == 1 && _cli[i].id < lowest) { lowest = _cli[i].id; pick = i; }   // run in order
  if (pick >= 0) {
    id = _cli[pick].id;
    strcpy(cmd, _cli[pick].cmd);
    found = true;
  }
  unlock();
  return found;
}

void Gateway::cliDone(uint32_t id, const char* reply) {
  lock();
  for (int i = 0; i < GW_CLI_SLOTS; i++) {
    if (_cli[i].id == id) {
      copyStr(_cli[i].reply, sizeof(_cli[i].reply), reply[0] ? reply : "(no reply)");
      _cli[i].state = 2;
    }
  }
  unlock();
}

bool Gateway::cliResult(uint32_t id, bool& done, String& reply) {
  bool found = false;
  lock();
  for (int i = 0; i < GW_CLI_SLOTS; i++) {
    if (_cli[i].id == id && _cli[i].state != 0) {
      done = _cli[i].state == 2;
      reply = _cli[i].reply;
      found = true;
    }
  }
  unlock();
  return found;
}

/* ------------------------------------------------------------------ mesh settings */

String Gateway::meshJson() {
  JsonDocument d;
  NodePrefs* p = _prefs;
  d["name"] = p->node_name;
  d["freq"] = p->freq;
  d["bw"] = p->bw;
  d["sf"] = p->sf;
  d["cr"] = p->cr;
  d["tx"] = p->tx_power_dbm;
  d["lat"] = p->node_lat;
  d["lon"] = p->node_lon;
  d["advert_interval"] = p->advert_interval * 2;        // minutes
  d["flood_advert_interval"] = p->flood_advert_interval; // hours
  d["guest_password"] = p->guest_password;
  d["path_hash_mode"] = p->path_hash_mode;
  String out;
  serializeJson(d, out);
  return out;
}

bool Gateway::applyMeshJson(const char* body, size_t len, String& ids_json, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }
  NodePrefs* p = _prefs;
  char cmd[160], v[120];
  uint32_t ids[12];
  int n = 0;
  auto push = [&](const char* c) { if (n < 12) { uint32_t id = enqueueCli(c); if (id) ids[n++] = id; } };

  if (d["name"].is<const char*>()) {
    sanitize(v, sizeof(v), d["name"]);
    if (v[0] && strcmp(v, p->node_name) != 0) { snprintf(cmd, sizeof(cmd), "set name %s", v); push(cmd); }
  }
  bool radio = false;
  float freq = d["freq"] | p->freq, bw = d["bw"] | p->bw;
  int sf = d["sf"] | (int)p->sf, cr = d["cr"] | (int)p->cr;
  if (fabsf(freq - p->freq) > 0.0005f || fabsf(bw - p->bw) > 0.01f || sf != p->sf || cr != p->cr) {
    snprintf(cmd, sizeof(cmd), "set radio %.3f,%g,%d,%d", freq, bw, sf, cr);
    push(cmd);
    radio = true;
  }
  int phm = d["path_hash_mode"] | (int)p->path_hash_mode;
  if (phm >= 0 && phm <= 2 && phm != p->path_hash_mode) { snprintf(cmd, sizeof(cmd), "set path.hash.mode %d", phm); push(cmd); }
  int tx = d["tx"] | (int)p->tx_power_dbm;
  if (tx != p->tx_power_dbm) { snprintf(cmd, sizeof(cmd), "set tx %d", tx); push(cmd); }
  double lat = d["lat"] | p->node_lat, lon = d["lon"] | p->node_lon;
  if (fabs(lat - p->node_lat) > 1e-6) { snprintf(cmd, sizeof(cmd), "set lat %.6f", lat); push(cmd); }
  if (fabs(lon - p->node_lon) > 1e-6) { snprintf(cmd, sizeof(cmd), "set lon %.6f", lon); push(cmd); }
  int ai = d["advert_interval"] | (int)(p->advert_interval * 2);
  if (ai / 2 != p->advert_interval) { snprintf(cmd, sizeof(cmd), "set advert.interval %d", ai); push(cmd); }
  int fai = d["flood_advert_interval"] | (int)p->flood_advert_interval;
  if (fai != p->flood_advert_interval) { snprintf(cmd, sizeof(cmd), "set flood.advert.interval %d", fai); push(cmd); }
  if (d["guest_password"].is<const char*>()) {
    sanitize(v, sizeof(v), d["guest_password"]);
    if (strcmp(v, p->guest_password) != 0) { snprintf(cmd, sizeof(cmd), "set guest.password %s", v); push(cmd); }
  }
  if (d["admin_password"].is<const char*>()) {
    sanitize(v, sizeof(v), d["admin_password"]);
    if (v[0] && strcmp(v, p->password) != 0) { snprintf(cmd, sizeof(cmd), "password %s", v); push(cmd); }
  }

  JsonDocument r;
  r["ok"] = true;
  r["reboot_needed"] = radio;
  JsonArray a = r["ids"].to<JsonArray>();
  for (int i = 0; i < n; i++) a.add(ids[i]);
  serializeJson(r, ids_json);
  return true;
}

/* ------------------------------------------------------------------ set-up mode */

static DNSServer dns;

void Gateway::startAp() {
  // AP+STA from the start: a scan needs the STA side, and switching modes later kicks phones off
  WiFi.mode(WIFI_AP_STA);
  if (_scan_n < 0 && WiFi.status() != WL_CONNECTED) {
    // first network list now, before the hotspot exists, so nobody gets bumped by it (about 2 s)
    collectScan(WiFi.scanNetworks(false, false, false, 150));
  }
  WiFi.softAP(_ap_name, apOpen() ? NULL : adminPassword());   // 192.168.4.1
  _ap_active = true;
  // captive portal: every name resolves to us, so phones pop up the set-up page by themselves
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  _dns_on = dns.start(53, "*", WiFi.softAPIP());
}

void Gateway::collectScan(int n) {
  if (n < 0) return;   // failed: keep what we had (or nothing, so the next request scans again)
  lock();
  _scan_n = 0;
  for (int i = 0; i < n && _scan_n < 16; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0 || s.length() > 32 || s == _ap_name) continue;
    int dup = -1;   // keep the strongest of each name (mesh/extenders repeat names)
    for (int j = 0; j < _scan_n; j++) if (s == _scan[j].ssid) { dup = j; break; }
    if (dup >= 0) { if (WiFi.RSSI(i) > _scan[dup].rssi) _scan[dup].rssi = WiFi.RSSI(i); continue; }
    ScanEntry& e = _scan[_scan_n++];
    strlcpy(e.ssid, s.c_str(), sizeof(e.ssid));
    e.rssi = WiFi.RSSI(i);
    e.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  unlock();
  WiFi.scanDelete();
}

void Gateway::stopAp() {
  if (_dns_on) { dns.stop(); _dns_on = false; }
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  _ap_active = false;
}

bool Gateway::wifiConnected() const { return WiFi.status() == WL_CONNECTED; }
bool Gateway::inSetup() const { return _ap_active && WiFi.status() != WL_CONNECTED; }
bool Gateway::apOpen() const { return strlen(adminPassword()) < 8; }
bool Gateway::adminIsDefault() const { return strcmp(adminPassword(), "password") == 0; }
int  Gateway::apClients() const { return _ap_active ? WiFi.softAPgetStationNum() : 0; }

// network task: captive DNS, Wi-Fi scans and portal connect attempts
void Gateway::setupLoop() {
  uint32_t now = millis();
  if (_dns_on) dns.processNextRequest();

  // refresh scan: async with short hops per channel (~2 s), so phones on the hotspot barely notice
  if (_scan_req && !_scanning && _su_state != SU_CONNECTING && (int32_t)(now - _scan_retry_at) >= 0) {
    if ((WiFi.getMode() & WIFI_MODE_STA) == 0) WiFi.mode(_ap_active ? WIFI_AP_STA : WIFI_STA);
    int16_t r = WiFi.scanNetworks(true, false, false, 150);
    if (r == WIFI_SCAN_RUNNING) { _scan_req = false; _scanning = true; _scan_fails = 0; }
    else if (++_scan_fails >= 4) { _scan_req = false; _scan_fails = 0; }      // give up; the page offers Refresh
    else _scan_retry_at = now + 1000;                                         // radio busy: try again shortly
  }
  if (_scanning) {
    int n = WiFi.scanComplete();
    if (n != WIFI_SCAN_RUNNING) {
      _scanning = false;
      if (n >= 0) collectScan(n);   // a failed scan keeps the old list
    }
  }

  // Retrying a missing network makes the radio hop channels and knocks phones off the hotspot.
  // While someone is on it, stop retrying; pick it back up a minute after they leave.
  if (_ap_active && _cfg.wifi_ssid[0] && WiFi.status() != WL_CONNECTED && _su_state != SU_CONNECTING && !_su_pending) {
    int clients = WiFi.softAPgetStationNum();
    if (clients > 0) {
      _no_clients_since = 0;
      if (!_sta_paused) { WiFi.setAutoReconnect(false); WiFi.disconnect(false, false); _sta_paused = true; }
    } else if (_sta_paused) {
      if (_no_clients_since == 0) _no_clients_since = now;
      if (now - _no_clients_since > 60000UL) {
        _sta_paused = false;
        WiFi.setAutoReconnect(true);
        WiFi.begin(_cfg.wifi_ssid, _cfg.wifi_pass);
      }
    }
  }

  // portal connect: try the new network alongside the hotspot; keep it only if it works
  if (_su_pending && !_scanning) {
    _su_pending = false;
    WiFi.mode(_ap_active ? WIFI_AP_STA : WIFI_STA);
    WiFi.disconnect(false, false);
    WiFi.begin(_su_ssid, _su_pass);
    _sta_paused = false;
    _su_started = now;
    _su_state = SU_CONNECTING;
  }
  if (_su_state == SU_CONNECTING && !_su_pending) {
    wl_status_t st = WiFi.status();
    bool gave_up = now - _su_started > 25000UL ||
                   ((st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL) && now - _su_started > 6000UL);
    if (st == WL_CONNECTED) {
      lock();
      copyStr(_cfg.wifi_ssid, sizeof(_cfg.wifi_ssid), _su_ssid);
      copyStr(_cfg.wifi_pass, sizeof(_cfg.wifi_pass), _su_pass);
      saveConfig();
      unlock();
      WiFi.setAutoReconnect(true);
      _su_ok_at = now ? now : 1;
      _su_state = SU_OK;
    } else if (gave_up) {
      WiFi.disconnect(false, false);
      if (_cfg.wifi_ssid[0]) {         // back to the old network: now, or once the phone leaves the hotspot
        if (_ap_active && WiFi.softAPgetStationNum() > 0) { _sta_paused = true; _no_clients_since = 0; }
        else WiFi.begin(_cfg.wifi_ssid, _cfg.wifi_pass);
      }
      _su_state = SU_FAIL;
    }
  }
}

String Gateway::setupInfoJson() {
  JsonDocument d;
  d["node"] = nodeName();
  d["version"] = GATEWAY_VERSION;
  d["ap"] = _ap_name;
  d["host"] = _host_name;
  d["ssid"] = _cfg.wifi_ssid;
  d["connected"] = WiFi.status() == WL_CONNECTED;
  d["need_admin"] = !adminIsDefault() && adminPassword()[0];   // stock password: no need to ask for it
  d["admin_default"] = adminIsDefault();
  d["tz"] = _cfg.tz;
  String out; serializeJson(d, out); return out;
}

String Gateway::setupScanJson(bool refresh) {
  JsonDocument d;
  lock();
  if ((refresh || _scan_n < 0) && !_scanning) _scan_req = true;   // the old list shows meanwhile
  d["scanning"] = _scanning || _scan_req;
  JsonArray a = d["nets"].to<JsonArray>();
  for (int i = 0; i < (_scan_n < 0 ? 0 : _scan_n); i++) {
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = _scan[i].ssid; o["rssi"] = _scan[i].rssi; o["open"] = _scan[i].open;
  }
  unlock();
  String out; serializeJson(d, out); return out;
}

bool Gateway::setupConnect(const char* body, String& err) {
  JsonDocument d;
  if (!body || deserializeJson(d, body)) { err = "Bad request"; return false; }
  if (_su_state == SU_CONNECTING || _su_pending) { err = "Already connecting"; return false; }
  // a changed admin password protects the portal too
  if (!adminIsDefault() && adminPassword()[0] && strcmp(d["admin"] | "", adminPassword()) != 0) {
    err = "Wrong admin password"; return false;
  }
  const char* ssid = d["ssid"] | "";
  const char* pass = d["pass"] | "";
  if (!ssid[0] || strlen(ssid) > 32) { err = "Pick a network"; return false; }
  if (strlen(pass) > 63 || (pass[0] && strlen(pass) < 8)) { err = "Wi-Fi passwords are 8 to 63 characters"; return false; }
  const char* na = d["new_admin"] | "";
  if (na[0]) {
    if (strlen(na) < 8 || strlen(na) > 15 || strchr(na, ' ')) { err = "Admin password: 8 to 15 characters, no spaces"; return false; }
    char cmd[40]; snprintf(cmd, sizeof(cmd), "password %s", na);
    enqueueCli(cmd);   // mesh loop applies and saves it
  }
  const char* tz = d["tz"] | "";
  lock();
  if (tz[0] && strlen(tz) < sizeof(_cfg.tz)) { copyStr(_cfg.tz, sizeof(_cfg.tz), tz); setenv("TZ", _cfg.tz, 1); tzset(); }
  copyStr(_su_ssid, sizeof(_su_ssid), ssid);
  copyStr(_su_pass, sizeof(_su_pass), pass);
  unlock();
  _su_state = SU_CONNECTING;   // report "connecting" right away; the network task starts it
  _su_started = millis();
  _su_pending = true;
  return true;
}

String Gateway::setupStatusJson() {
  JsonDocument d;
  static const char* NAMES[] = { "idle", "connecting", "ok", "fail" };
  d["state"] = NAMES[_su_state];
  d["ssid"] = _su_ssid;
  if (_su_state == SU_OK) { d["ip"] = WiFi.localIP().toString(); d["host"] = String(_host_name) + ".local"; }
  String out; serializeJson(d, out); return out;
}

/* ------------------------------------------------------------------ OLED */

void Gateway::displayLines(char* wifi, char* ip, char* wx, size_t sz) {
  if (WiFi.status() == WL_CONNECTED) {
    snprintf(wifi, sz, "WiFi %s", _cfg.wifi_ssid);
    snprintf(ip, sz, "%s", WiFi.localIP().toString().c_str());
  } else if (_ap_active) {
    snprintf(wifi, sz, "AP %s", _ap_name);
    snprintf(ip, sz, "%s", WiFi.softAPIP().toString().c_str());
  } else {
    snprintf(wifi, sz, "WiFi connecting...");
    snprintf(ip, sz, "%s", _cfg.wifi_ssid);
  }
  TempestData t;
  if (!wxEnabled()) {
    snprintf(wx, sz, "Weather off");
  } else if (getTempest(t)) {
    snprintf(wx, sz, "%.1fF %.0f%% %.0fG%.0f%s", t.temp_c * 9.0f / 5.0f + 32.0f, t.humidity,
             windToUnits(t.wind_avg_ms), windToUnits(t.wind_gust_ms), windUnitName());
  } else {
    snprintf(wx, sz, "Weather: waiting");
  }
}

/* ------------------------------------------------------------------ web */

static void collectBody(AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
  if (total > 16384) return;
  if (index == 0) {
    req->_tempObject = malloc(total + 1);   // freed by the request destructor
    if (!req->_tempObject) return;
    ((char*)req->_tempObject)[total] = 0;
  }
  if (req->_tempObject) memcpy((char*)req->_tempObject + index, data, len);
}

// ---- weather console uploads ("Customized server": Ecowitt, Ambient, Weather Underground)
// Fields come from the query string (GET) or a form body (POST). Some consoles glue the fields onto
// a path with no "?" ("/data/report&PASSKEY=..."); those are found in the raw URL instead.
struct UploadCtx { AsyncWebServerRequest* req; String raw; String tmp; };

static const char* uploadField(void* p, const char* name) {
  UploadCtx* c = (UploadCtx*)p;
  if (c->req->hasParam(name, true)) return c->req->getParam(name, true)->value().c_str();
  if (c->req->hasParam(name)) return c->req->getParam(name)->value().c_str();
  // fallback: scan the raw URL for "name=value"
  int n = strlen(name), at = 0;
  while ((at = c->raw.indexOf(name, at)) >= 0) {
    char before = at ? c->raw[at - 1] : '&';
    if ((before == '&' || before == '?' || before == '/') && c->raw.length() > (unsigned)(at + n) && c->raw[at + n] == '=') {
      int end = c->raw.indexOf('&', at + n + 1);
      c->tmp = c->raw.substring(at + n + 1, end < 0 ? c->raw.length() : end);
      c->tmp.replace("+", " ");
      c->tmp.replace("%20", " ");
      c->tmp.replace("%3A", ":");
      return c->tmp.c_str();
    }
    at += n;
  }
  return NULL;
}

// true if this request was a weather upload (and has been answered)
static bool stationUpload(AsyncWebServerRequest* req) {
  if (!gateway.stationEnabled()) return false;
  UploadCtx ctx{ req, req->url(), String() };
  if (!gateway.handleStationUpload(uploadField, &ctx, req->client()->remoteIP().toString().c_str())) return false;
  req->send(200, "text/plain", "OK");
  return true;
}

static bool checkAuth(AsyncWebServerRequest* req) {
  const char* pw = gateway.adminPassword();
  if (!pw || !pw[0]) return true;
  if (req->authenticate("admin", pw)) return true;
  req->requestAuthentication();
  return false;
}

void Gateway::startWeb() {
  web = new AsyncWebServer(80);

  // ---- set-up portal (no browser login: captive sheets on phones can't show one)
  web->on("/setup", HTTP_GET, [](AsyncWebServerRequest* req) {
    AsyncWebServerResponse* r = req->beginResponse(200, "text/html", (const uint8_t*)SETUP_PAGE_HTML, strlen_P(SETUP_PAGE_HTML));
    r->addHeader("Cache-Control", "no-store");
    req->send(r);
  });
  web->on("/api/setup/info", HTTP_GET, [](AsyncWebServerRequest* req) { req->send(200, "application/json", gateway.setupInfoJson()); });
  web->on("/api/setup/scan", HTTP_GET, [](AsyncWebServerRequest* req) { req->send(200, "application/json", gateway.setupScanJson(req->hasParam("refresh"))); });
  web->on("/api/setup/status", HTTP_GET, [](AsyncWebServerRequest* req) { req->send(200, "application/json", gateway.setupStatusJson()); });
  web->on("/api/setup/connect", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      String err;
      if (gateway.setupConnect((const char*)req->_tempObject, err)) req->send(200, "application/json", "{\"ok\":true}");
      else { JsonDocument d; d["ok"] = false; d["error"] = err; String o; serializeJson(d, o); req->send(400, "application/json", o); }
    },
    nullptr, collectBody);

  // weather consoles: point their "Customized" server here (any path works; this is the usual one)
  web->on("/data/report", HTTP_ANY, [](AsyncWebServerRequest* req) {
    if (!stationUpload(req)) req->send(400, "text/plain", "No weather data (or station uploads are off)");
  });

  web->on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (stationUpload(req)) return;   // a console with a blank path sends to "/?tempf=..."
    // brand-new unit on its hotspot: start with the friendly set-up page ("/?full" skips it)
    if (!gateway.wifiConfigured() && !req->hasParam("full")) { req->redirect("/setup"); return; }
    if (!checkAuth(req)) return;
    // stream straight from flash: send(const char*) would copy the whole ~30 KB page into
    // one RAM block, which fails once TLS sessions have fragmented the heap
    req->send(200, "text/html", (const uint8_t*)WEB_PAGE_HTML, sizeof(WEB_PAGE_HTML) - 1);
  });
  web->on("/api/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", gateway.statusJson());
  });
  web->on("/api/config", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", gateway.configJson());
  });
  web->on("/api/config", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      if (!req->_tempObject) { req->send(400, "application/json", "{\"ok\":false,\"error\":\"empty body\"}"); return; }
      String err;
      const char* body = (const char*)req->_tempObject;
      if (gateway.applyConfigJson(body, strlen(body), err)) {
        req->send(200, "application/json", "{\"ok\":true}");
      } else {
        JsonDocument r;
        r["ok"] = false;
        r["error"] = err;
        String s; serializeJson(r, s);
        req->send(400, "application/json", s);
      }
    },
    nullptr, collectBody);

  web->on("/api/mesh", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", gateway.meshJson());
  });
  web->on("/api/mesh", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      if (!req->_tempObject) { req->send(400, "application/json", "{\"ok\":false,\"error\":\"empty body\"}"); return; }
      const char* body = (const char*)req->_tempObject;
      String ids, err;
      if (gateway.applyMeshJson(body, strlen(body), ids, err)) {
        req->send(200, "application/json", ids);
      } else {
        JsonDocument r; r["ok"] = false; r["error"] = err;
        String s; serializeJson(r, s);
        req->send(400, "application/json", s);
      }
    },
    nullptr, collectBody);

  // packet observer
  // (register /status first: "/api/observer" would also match "/api/observer/status")
  web->on("/api/observer/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", observer.statusJson());
  });
  web->on("/api/observer", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", observer.configJson());
  });
  web->on("/api/observer", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      if (!req->_tempObject) { req->send(400, "application/json", "{\"ok\":false,\"error\":\"empty body\"}"); return; }
      const char* body = (const char*)req->_tempObject;
      String err;
      if (observer.applyConfigJson(body, strlen(body), err)) {
        req->send(200, "application/json", "{\"ok\":true}");
      } else {
        JsonDocument r; r["ok"] = false; r["error"] = err;
        String s; serializeJson(r, s);
        req->send(400, "application/json", s);
      }
    },
    nullptr, collectBody);

  // web console: POST {"cmd":"..."} -> {"id":n}; GET /api/cli?id=n -> {"done":bool,"reply":"..."}
  web->on("/api/cli", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      JsonDocument d;
      const char* body = (const char*)req->_tempObject;
      if (!body || deserializeJson(d, body) || !d["cmd"].is<const char*>()) {
        req->send(400, "application/json", "{\"ok\":false,\"error\":\"need cmd\"}"); return;
      }
      uint32_t id = gateway.enqueueCli(d["cmd"]);
      if (!id) { req->send(503, "application/json", "{\"ok\":false,\"error\":\"busy, try again\"}"); return; }
      req->send(200, "application/json", String("{\"ok\":true,\"id\":") + String((int)id) + "}");
    },
    nullptr, collectBody);
  web->on("/api/cli", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    if (!req->hasParam("id")) { req->send(400, "application/json", "{}"); return; }
    uint32_t id = (uint32_t)req->getParam("id")->value().toInt();
    bool done; String reply;
    if (!gateway.cliResult(id, done, reply)) { req->send(404, "application/json", "{\"done\":true,\"reply\":\"(expired)\"}"); return; }
    JsonDocument r; r["done"] = done; r["reply"] = reply;
    String s; serializeJson(r, s);
    req->send(200, "application/json", s);
  });
  // template preview: POST {"tmpl":"..."} -> {"text":"...","len":n,"max":n}
  web->on("/api/preview", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      JsonDocument d;
      const char* body = (const char*)req->_tempObject;
      const char* tmpl = "";
      if (body && !deserializeJson(d, body)) tmpl = d["tmpl"] | "";
      char out[GW_TEMPLATE_LEN + 64];
      bool ok = gateway.renderTemplate(tmpl, out, sizeof(out));
      JsonDocument r;
      r["text"] = out;
      r["len"] = strlen(out);
      r["max"] = 150 - (int)strlen(gateway.nodeName()) - 2;   // channel messages carry "<node name>: "
      r["have_data"] = ok;
      String s; serializeJson(r, s);
      req->send(200, "application/json", s);
    },
    nullptr, collectBody);

  // factory reset: POST {"scope":"gateway"|"all","confirm":"RESET"}
  web->on("/api/factory-reset", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkAuth(req)) return;
      JsonDocument d;
      const char* body = (const char*)req->_tempObject;
      if (!body || deserializeJson(d, body) || strcmp(d["confirm"] | "", "RESET") != 0) {
        req->send(400, "application/json", "{\"ok\":false,\"error\":\"type RESET to confirm\"}"); return;
      }
      bool all = strcmp(d["scope"] | "", "all") == 0;
      req->send(200, "application/json", "{\"ok\":true}");
      gateway.requestFactoryReset(all);
    },
    nullptr, collectBody);

  web->on("/api/restart", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    req->send(200, "application/json", "{\"ok\":true}");
    gateway.requestRestart(1000);
  });

  AsyncElegantOTA.setID(nodeName());
  AsyncElegantOTA.begin(web, "admin", adminPassword());

  web->onNotFound([](AsyncWebServerRequest* req) {
    if (stationUpload(req)) return;   // any other path a console was given
    // captive portal: phones probe some outside address; on the hotspot, send them to the set-up page
    if (WiFi.getMode() & WIFI_MODE_AP) {
      String host = req->host();
      if (host.length() && host != WiFi.softAPIP().toString() && host != WiFi.localIP().toString() &&
          !host.startsWith(gateway.hostName())) {
        req->redirect("http://192.168.4.1/setup");
        return;
      }
    }
    req->send(404, "text/plain", "Not found");
  });
  web->begin();

  // Upload-only port: answers weather uploads and nothing else, so it can be forwarded from the
  // internet without exposing the settings page. Changing the port takes a reboot.
  if (_cfg.station_port) {
    upload_web = new AsyncWebServer(_cfg.station_port);
    upload_web->onNotFound([](AsyncWebServerRequest* req) {
      if (!stationUpload(req)) req->send(404, "text/plain", "Not found");
    });
    upload_web->begin();
  }
}
