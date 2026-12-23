#include "Config.h"

#include <Preferences.h>
#include <ArduinoJson.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

GatewayConfig gw_cfg;

static SemaphoreHandle_t gw_mutex = NULL;

void gwLockInit() { if (!gw_mutex) gw_mutex = xSemaphoreCreateRecursiveMutex(); }
GwLock::GwLock()  { xSemaphoreTakeRecursive(gw_mutex, portMAX_DELAY); }
GwLock::~GwLock() { xSemaphoreGiveRecursive(gw_mutex); }

/* ------------------------------------------------------------------ helpers */

void macTail(uint8_t& a, uint8_t& b) {   // last two MAC bytes; works before Wi-Fi starts
  uint64_t m = ESP.getEfuseMac();
  a = (m >> 32) & 0xFF;
  b = (m >> 40) & 0xFF;
}

void utf8Trim(char* s, size_t max_bytes) {
  size_t n = strlen(s);
  if (n <= max_bytes) return;
  while (max_bytes > 0 && ((uint8_t)s[max_bytes] & 0xC0) == 0x80) max_bytes--;   // don't split a character
  s[max_bytes] = 0;
}

void copyStr(char* dest, size_t sz, const char* src) {
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= sz) {
    n = sz - 1;
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) n--;
  }
  memmove(dest, src, n);
  dest[n] = 0;
}

bool isHex(const char* s, size_t len) {
  if (strlen(s) != len) return false;
  for (size_t i = 0; i < len; i++) if (!isxdigit((unsigned char)s[i])) return false;
  return true;
}

void cleanText(char* dst, size_t sz, const char* src) {
  size_t j = 0;
  for (size_t i = 0; src && src[i] && j < sz - 1; i++) {
    unsigned char c = src[i];
    if (c >= 0x20 && c != 0x7F) dst[j++] = c;
  }
  dst[j] = 0;
  while (j > 0 && dst[j - 1] == ' ') dst[--j] = 0;
}

uint32_t fnv1a(const void* data, size_t len, uint32_t h) {
  const uint8_t* p = (const uint8_t*)data;
  for (size_t i = 0; i < len; i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

uint32_t clockNow() {
  time_t t = time(nullptr);
  return t > (time_t)GW_CLOCK_VALID ? (uint32_t)t : 0;
}

void ageText(uint32_t s, char* out, size_t sz) {
  if (s < 90) snprintf(out, sz, "%us", (unsigned)s);
  else if (s < 5400) snprintf(out, sz, "%um", (unsigned)((s + 30) / 60));
  else if (s < 172800) snprintf(out, sz, "%uh", (unsigned)((s + 1800) / 3600));
  else snprintf(out, sz, "%ud", (unsigned)(s / 86400));
}

/* ------------------------------------------------------------------ NVS */

bool nvsOverlay(const char* key, void* dest, size_t sz) {
  Preferences p;
  if (!p.begin(GW_NVS, true)) return false;
  size_t n = p.getBytesLength(key);
  bool ok = false;
  if (n > 0) {
    uint8_t* buf = (uint8_t*)malloc(n);
    if (buf) {
      p.getBytes(key, buf, n);
      memcpy(dest, buf, n < sz ? n : sz);
      free(buf);
      ok = true;
    }
  }
  p.end();
  return ok;
}

bool nvsSave(const char* key, const void* src, size_t sz) {
  Preferences p;
  if (!p.begin(GW_NVS, false)) return false;
  bool ok = p.putBytes(key, src, sz) == sz;
  p.end();
  return ok;
}

/* ------------------------------------------------------------------ config */

static void setDefaults(GatewayConfig& c) {
  memset(&c, 0, sizeof(c));
  c.version = GW_CONFIG_VERSION;
  uint8_t a, b;
  macTail(a, b);
  copyStr(c.tz, sizeof(c.tz), "EST5EDT,M3.2.0,M11.1.0");
  copyStr(c.ntp1, sizeof(c.ntp1), "pool.ntp.org");
  copyStr(c.ntp2, sizeof(c.ntp2), "time.nist.gov");
  c.mqtt_port = 1883;
  c.discovery = 1;
  snprintf(c.mqtt_client_id, sizeof(c.mqtt_client_id), "sensorgw-%02x%02x", a, b);
  snprintf(c.base_topic, sizeof(c.base_topic), "sensorgw/%02x%02x", a, b);
  copyStr(c.disc_prefix, sizeof(c.disc_prefix), "homeassistant");
  c.dm_enabled = 1;
  c.rate_per_min = 10;
  c.oled_info_s = 10;
  c.oled_page_s = 4;
  c.oled_scroll_min = 3;
  c.oled_dim = 40;
  c.ha_port = 8123;
  c.oled_control = 1;
}

void configLoad() {
  GatewayConfig c;
  setDefaults(c);
  nvsOverlay("cfg", &c, sizeof(c));
  if (c.version != GW_CONFIG_VERSION) setDefaults(c);
  gw_cfg = c;
}

bool configSave() { return nvsSave("cfg", &gw_cfg, sizeof(gw_cfg)); }

String configJson() {
  JsonDocument d;
  GatewayConfig c;
  { GwLock l; c = gw_cfg; }
  d["wifi_ssid"] = c.wifi_ssid;
  d["wifi_pass_set"] = c.wifi_pass[0] != 0;
  d["tz"] = c.tz;
  d["ntp1"] = c.ntp1;
  d["ntp2"] = c.ntp2;
  d["mqtt_enabled"] = (bool)c.mqtt_enabled;
  d["discovery"] = (bool)c.discovery;
  d["mqtt_host"] = c.mqtt_host;
  d["mqtt_port"] = c.mqtt_port;
  d["mqtt_user"] = c.mqtt_user;
  d["mqtt_pass_set"] = c.mqtt_pass[0] != 0;
  d["mqtt_client_id"] = c.mqtt_client_id;
  d["base_topic"] = c.base_topic;
  d["disc_prefix"] = c.disc_prefix;
  d["ha_enabled"] = (bool)c.ha_enabled;
  d["ha_token_set"] = c.ha_token[0] != 0;
  d["ha_host"] = c.ha_host[0] ? String(c.ha_host) + ":" + c.ha_port : String("");
  d["dm_enabled"] = (bool)c.dm_enabled;
  d["rate_per_min"] = c.rate_per_min;
  d["oled_info_s"] = c.oled_info_s;
  d["oled_page_s"] = c.oled_page_s;
  d["oled_scroll_min"] = c.oled_scroll_min;
  d["oled_dim"] = c.oled_dim;
  d["oled_control"] = (bool)c.oled_control;
  String out;
  serializeJson(d, out);
  return out;
}

static void takeStr(JsonDocument& d, const char* key, char* dest, size_t sz) {
  if (d[key].is<const char*>()) cleanText(dest, sz, d[key].as<const char*>());
}
static void takeSecret(JsonDocument& d, const char* key, const char* clear_key, char* dest, size_t sz) {
  const char* s = d[key] | "";
  if (s[0]) copyStr(dest, sz, s);          // blank = keep
  if (d[clear_key] | false) dest[0] = 0;
}
static int takeInt(JsonDocument& d, const char* key, int cur, int lo, int hi) {
  if (d[key].isNull()) return cur;
  return constrain(d[key].as<int>(), lo, hi);
}

// "192.168.1.5", "192.168.1.5:8123" or the address copied from the browser
bool haAddress(const char* s, GatewayConfig& c, String& err) {
  while (*s == ' ') s++;
  if (strncasecmp(s, "https://", 8) == 0) { err = "Use Home Assistant's local http:// address, like 192.168.1.5:8123"; return false; }
  if (strncasecmp(s, "http://", 7) == 0) s += 7;
  char t[80];
  cleanText(t, sizeof(t), s);
  t[strcspn(t, "/ ")] = 0;
  char* p = strchr(t, ':');
  int port = 8123;
  if (p) { *p++ = 0; port = atoi(p); }
  if (port < 1 || port > 65535 || strlen(t) >= sizeof(c.ha_host)) { err = "That address doesn't look right"; return false; }
  copyStr(c.ha_host, sizeof(c.ha_host), t);
  c.ha_port = port;
  return true;
}

bool configApply(const char* body, size_t len, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }
  GatewayConfig c;
  { GwLock l; c = gw_cfg; }

  if (d["wifi_ssid"].is<const char*>()) copyStr(c.wifi_ssid, sizeof(c.wifi_ssid), d["wifi_ssid"]);
  takeSecret(d, "wifi_pass", "wifi_pass_clear", c.wifi_pass, sizeof(c.wifi_pass));
  takeStr(d, "tz", c.tz, sizeof(c.tz));
  takeStr(d, "ntp1", c.ntp1, sizeof(c.ntp1));
  takeStr(d, "ntp2", c.ntp2, sizeof(c.ntp2));
  c.mqtt_enabled = takeInt(d, "mqtt_enabled", c.mqtt_enabled, 0, 1);
  c.discovery = takeInt(d, "discovery", c.discovery, 0, 1);
  takeStr(d, "mqtt_host", c.mqtt_host, sizeof(c.mqtt_host));
  c.mqtt_port = takeInt(d, "mqtt_port", c.mqtt_port, 1, 65535);
  takeStr(d, "mqtt_user", c.mqtt_user, sizeof(c.mqtt_user));
  takeSecret(d, "mqtt_pass", "mqtt_pass_clear", c.mqtt_pass, sizeof(c.mqtt_pass));
  takeStr(d, "mqtt_client_id", c.mqtt_client_id, sizeof(c.mqtt_client_id));
  takeStr(d, "base_topic", c.base_topic, sizeof(c.base_topic));
  takeStr(d, "disc_prefix", c.disc_prefix, sizeof(c.disc_prefix));
  c.dm_enabled = takeInt(d, "dm_enabled", c.dm_enabled, 0, 1);
  c.rate_per_min = takeInt(d, "rate_per_min", c.rate_per_min, 1, 60);
  c.oled_info_s = takeInt(d, "oled_info_s", c.oled_info_s, 1, 255);
  c.oled_page_s = takeInt(d, "oled_page_s", c.oled_page_s, 1, 60);
  c.oled_scroll_min = takeInt(d, "oled_scroll_min", c.oled_scroll_min, 0, 240);
  c.oled_control = takeInt(d, "oled_control", c.oled_control, 0, 1);
  c.oled_dim = takeInt(d, "oled_dim", c.oled_dim, 1, 255);

  c.ha_enabled = takeInt(d, "ha_enabled", c.ha_enabled, 0, 1);
  if (strlen(d["ha_token"] | "") >= sizeof(c.ha_token)) { err = "That token is too long to be a Home Assistant token"; return false; }
  char tok[sizeof(c.ha_token)];
  cleanText(tok, sizeof(tok), d["ha_token"] | "");
  if (tok[0]) copyStr(c.ha_token, sizeof(c.ha_token), tok);
  if (d["ha_host"].is<const char*>() && !haAddress(d["ha_host"], c, err)) return false;
  if (c.ha_enabled && (!c.ha_host[0] || !c.ha_token[0])) { err = "Home Assistant needs an address and a token"; return false; }

  size_t bl = strlen(c.base_topic);
  while (bl > 0 && c.base_topic[bl - 1] == '/') c.base_topic[--bl] = 0;
  if (strpbrk(c.base_topic, "+#") || strpbrk(c.disc_prefix, "+#")) { err = "Base topics can't contain + or #"; return false; }
  if (c.mqtt_enabled) {
    if (!c.mqtt_host[0]) { err = "MQTT needs a host"; return false; }
    if (!c.mqtt_client_id[0]) { err = "MQTT needs a client ID"; return false; }
    if (!c.base_topic[0]) { err = "MQTT needs a base topic"; return false; }
  }

  GwLock l;
  GatewayConfig old = gw_cfg;
  gw_cfg = c;
  if (!configSave()) { gw_cfg = old; err = "Couldn't write settings to flash"; return false; }
  return true;
}
