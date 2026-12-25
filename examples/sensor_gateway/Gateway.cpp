#include "Gateway.h"
#include "Battery.h"
#include "AccessLog.h"
#include "Bots.h"
#include "Commands.h"
#include "Entities.h"
#include "HomeAssistant.h"
#include "Mqtt.h"
#include "Net.h"
#include "Pins.h"
#include "Web.h"

#include <WiFi.h>
#include "Alerts.h"
#include <esp_system.h>
#include <ArduinoJson.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <helpers/CommonCLI.h>       // NodePrefs
#include "SensorMesh.h"              // FIRMWARE_VERSION, FIRMWARE_BUILD_DATE

Gateway gateway;

// why the board last restarted, if it wasn't on purpose
static const char* badRestart() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "crash (stuck)";
    case ESP_RST_BROWNOUT: return "power dipped, check the cable and supply";
    default:               return "";
  }
}

static void gatewayTask(void* arg) {
  for (;;) {
    ((Gateway*)arg)->taskLoop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

const char* Gateway::nodeName() const { return _prefs ? _prefs->node_name : ""; }
const char* Gateway::adminPassword() const { return _prefs ? _prefs->password : ""; }
bool Gateway::defaultPassword() const { return !adminPassword()[0] || strcmp(adminPassword(), "password") == 0; }

void Gateway::begin(NodePrefs* prefs) {
  _prefs = prefs;
  memset(_cli, 0, sizeof(_cli));
  gwLockInit();
  configLoad();
  accessLog.begin();
  entities.begin();
  pins.begin();
  botsBegin();
  alerts.begin();
  net.begin();
  webBegin();
  ha.begin();

  // network work lives on core 0, away from the mesh loop on core 1
  xTaskCreatePinnedToCore(gatewayTask, "gateway", 8192, this, 1, NULL, 0);
}

void Gateway::taskLoop() {
  net.loop();
  mqttc.loop();
  if (_restart_at && (int32_t)(millis() - _restart_at) >= 0) {
    mqttc.stop();
    delay(100);
    ESP.restart();
  }
}

/* ------------------------------------------------------------------ status */

String Gateway::statusJson() {
  JsonDocument d;
  d["node"] = nodeName();
  d["version"] = GATEWAY_VERSION;
  d["meshcore_version"] = FIRMWARE_VERSION;
  d["uptime_s"] = millis() / 1000;
  d["bad_restart"] = badRestart();
  d["heap"] = ESP.getFreeHeap();
  d["battery_mv"] = batteryMv();
  d["battery_pct"] = batteryPercent();   // -1 = no battery
  d["heap_block"] = ESP.getMaxAllocHeap();
  d["default_password"] = defaultPassword();
  d["on_public"] = botsOnPublic();
  JsonObject w = d["wifi"].to<JsonObject>();
  w["connected"] = net.up();
  w["ssid"] = gw_cfg.wifi_ssid;
  w["ip"] = WiFi.localIP().toString();
  w["rssi"] = WiFi.RSSI();
  w["ap"] = net.apActive() ? net.apName() : "";
  time_t now = clockNow();
  d["time"] = (uint32_t)now;
  if (now) {
    char lt[40];
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(lt, sizeof(lt), "%a %b %e %l:%M %p %Z", &tmv);
    d["local_time"] = lt;
  }
  JsonObject h = d["ha"].to<JsonObject>();
  h["enabled"] = (bool)gw_cfg.ha_enabled;
  h["connected"] = ha.connected();
  h["status"] = ha.status();
  JsonObject m = d["mqtt"].to<JsonObject>();
  m["enabled"] = (bool)gw_cfg.mqtt_enabled;
  m["connected"] = mqttc.connected();
  m["host"] = gw_cfg.mqtt_host;
  m["error"] = mqttc.lastError();
  String out;
  serializeJson(d, out);
  return out;
}

/* ------------------------------------------------------------------ CLI */

static const char* mqttErrorText(int e) {
  switch (e) {
    case -4: return "timed out";
    case -3: return "connection lost";
    case -2: return "can't reach the broker";
    case 4:  return "wrong username or password";
    case 5:  return "not authorized";
    case 2:  return "client ID rejected";
    default: return "disconnected";
  }
}

bool Gateway::handleCommand(char* cmd, char* reply) {
  if (strcmp(cmd, "ver") == 0) {   // answer before MeshCore's own 'ver' so both versions show
    snprintf(reply, 160, "Sensor gateway v%s (MeshCore %s, %s)", GATEWAY_VERSION, FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
    return true;
  }
  if (strcmp(cmd, "ha") == 0) {
    if (!gw_cfg.ha_enabled) strcpy(reply, "Home Assistant link is off");
    else snprintf(reply, 160, "Home Assistant %s:%u - %s", gw_cfg.ha_host, gw_cfg.ha_port, ha.status());
    return true;
  }
  if (strcmp(cmd, "mqtt") == 0) {
    if (!gw_cfg.mqtt_enabled) strcpy(reply, "MQTT is off");
    else if (mqttc.connected()) snprintf(reply, 160, "MQTT connected to %s:%u", gw_cfg.mqtt_host, gw_cfg.mqtt_port);
    else snprintf(reply, 160, "MQTT %s:%u - %s", gw_cfg.mqtt_host, gw_cfg.mqtt_port, mqttErrorText(mqttc.lastError()));
    return true;
  }
  // enough to get MQTT going from the app's Command Line, without the web page
  if (strncmp(cmd, "mqtt ", 5) == 0) {
    const char* a = &cmd[5];
    GwLock l;
    GatewayConfig old = gw_cfg;
    if (strcmp(a, "apply") == 0) { requestRestart(2000); strcpy(reply, "OK - rebooting to apply MQTT"); return true; }
    if (strcmp(a, "off") == 0) gw_cfg.mqtt_enabled = 0;
    else if (strcmp(a, "on") == 0) {
      if (!gw_cfg.mqtt_host[0]) { strcpy(reply, "Err - set 'mqtt host' first"); return true; }
      gw_cfg.mqtt_enabled = 1;
    }
    else if (strncmp(a, "host ", 5) == 0) {
      copyStr(gw_cfg.mqtt_host, sizeof(gw_cfg.mqtt_host), a + 5);
      char* c = strchr(gw_cfg.mqtt_host, ':');
      if (c) { int p = atoi(c + 1); *c = 0; if (p > 0 && p < 65536) gw_cfg.mqtt_port = p; }
    }
    else if (strncmp(a, "user ", 5) == 0) copyStr(gw_cfg.mqtt_user, sizeof(gw_cfg.mqtt_user), a + 5);
    else if (strncmp(a, "pass ", 5) == 0) copyStr(gw_cfg.mqtt_pass, sizeof(gw_cfg.mqtt_pass), a + 5);
    else { strcpy(reply, "Use: mqtt host <ip[:port]> | user | pass | on | off | apply"); return true; }
    if (!configSave()) { gw_cfg = old; strcpy(reply, "Err - couldn't save"); }
    else strcpy(reply, "OK - 'mqtt apply' to restart with it");
    return true;
  }
  if (strcmp(cmd, "bot") == 0 || strncmp(cmd, "bot ", 4) == 0) {
    int n = atoi(cmd + 3);
    const char* a = strrchr(cmd, ' ');
    bool on = a && strcmp(a, " on") == 0, off = a && strcmp(a, " off") == 0;
    if (n < 1 || n > GW_BOTS || (!on && !off)) strcpy(reply, "Use: bot <1-8> on | off");
    else {
      Bot b;
      bool ok = botEnable(n - 1, on);
      strcpy(reply, !ok ? "Err - set that bot up on the web page first"
                  : on && botGet(n - 1, b) && botIsPublic(b) ? "OK, but WARNING: it's on the Public channel. Please don't leave it there" : "OK");
    }
    return true;
  }
  if (strcmp(cmd, "wifi") == 0 || strcmp(cmd, "wifi status") == 0) {
    net.statusText(reply, 160);
    return true;
  }
  if (strncmp(cmd, "wifi ssid ", 10) == 0) {
    GwLock l; copyStr(gw_cfg.wifi_ssid, sizeof(gw_cfg.wifi_ssid), &cmd[10]);
    strcpy(reply, configSave() ? "OK - 'wifi apply' to reconnect" : "Err - couldn't save");
    return true;
  }
  if (strncmp(cmd, "wifi pass ", 10) == 0) {
    GwLock l; copyStr(gw_cfg.wifi_pass, sizeof(gw_cfg.wifi_pass), &cmd[10]);
    strcpy(reply, configSave() ? "OK - 'wifi apply' to reconnect" : "Err - couldn't save");
    return true;
  }
  if (strcmp(cmd, "wifi apply") == 0) {
    requestRestart(2000);
    strcpy(reply, "OK - rebooting to apply Wi-Fi");
    return true;
  }
  if (strcmp(cmd, "start ota") == 0) {   // the stock OTA would clash with our web server
    if (net.up()) snprintf(reply, 160, "OTA: http://%s/update", WiFi.localIP().toString().c_str());
    else snprintf(reply, 160, "OTA: join %s, then http://%s/update", net.apName(), WiFi.softAPIP().toString().c_str());
    return true;
  }
  return false;
}

/* ------------------------------------------------------------------ web console queue */

uint32_t Gateway::enqueueCli(const char* cmd) {
  GwLock l;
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
    cleanText(c.cmd, sizeof(c.cmd), cmd);
    c.reply[0] = 0;
    c.id = id = _cli_next_id++;
    c.state = c.cmd[0] ? 1 : 2;   // blank command: nothing to run
  }
  return id;
}

bool Gateway::nextCli(uint32_t& id, char* cmd) {
  bool found = false;
  GwLock l;
  uint32_t lowest = 0xFFFFFFFF;
  int pick = -1;
  for (int i = 0; i < GW_CLI_SLOTS; i++)
    if (_cli[i].state == 1 && _cli[i].id < lowest) { lowest = _cli[i].id; pick = i; }   // run in order
  if (pick >= 0) {
    id = _cli[pick].id;
    strcpy(cmd, _cli[pick].cmd);
    _cli[pick].state = 3;
    found = true;
  }
  return found;
}

void Gateway::cliDone(uint32_t id, const char* reply) {
  GwLock l;
  for (int i = 0; i < GW_CLI_SLOTS; i++) {
    if (_cli[i].id == id) {
      copyStr(_cli[i].reply, sizeof(_cli[i].reply), reply[0] ? reply : "(no reply)");
      _cli[i].state = 2;
    }
  }
}

bool Gateway::cliResult(uint32_t id, bool& done, String& reply) {
  bool found = false;
  GwLock l;
  for (int i = 0; i < GW_CLI_SLOTS; i++) {
    if (_cli[i].id == id && _cli[i].state != 0) {
      done = _cli[i].state == 2;
      reply = _cli[i].reply;
      found = true;
    }
  }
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
  d["path_hash"] = p->path_hash_mode + 1;               // bytes
  d["lat"] = p->node_lat;
  d["lon"] = p->node_lon;
  d["advert_interval"] = p->advert_interval * 2;        // minutes
  d["flood_advert_interval"] = p->flood_advert_interval; // hours
  d["guest_password"] = p->guest_password;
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
    cleanText(v, sizeof(v), d["name"]);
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
  int tx = d["tx"] | (int)p->tx_power_dbm;
  if (tx != p->tx_power_dbm) { snprintf(cmd, sizeof(cmd), "set tx %d", tx); push(cmd); }
  int ph = d["path_hash"] | p->path_hash_mode + 1;
  if (ph < 1 || ph > 3) { err = "Path hash size is 1, 2 or 3 bytes"; return false; }
  if (ph != p->path_hash_mode + 1) { snprintf(cmd, sizeof(cmd), "set path.hash.mode %d", ph - 1); push(cmd); }
  double lat = d["lat"] | p->node_lat, lon = d["lon"] | p->node_lon;
  if (fabs(lat - p->node_lat) > 1e-6) { snprintf(cmd, sizeof(cmd), "set lat %.6f", lat); push(cmd); }
  if (fabs(lon - p->node_lon) > 1e-6) { snprintf(cmd, sizeof(cmd), "set lon %.6f", lon); push(cmd); }
  int ai = d["advert_interval"] | (int)(p->advert_interval * 2);
  if (ai / 2 != p->advert_interval) { snprintf(cmd, sizeof(cmd), "set advert.interval %d", ai); push(cmd); }
  int fai = d["flood_advert_interval"] | (int)p->flood_advert_interval;
  if (fai != p->flood_advert_interval) { snprintf(cmd, sizeof(cmd), "set flood.advert.interval %d", fai); push(cmd); }
  if (d["guest_password"].is<const char*>()) {
    cleanText(v, sizeof(v), d["guest_password"]);
    if (strcmp(v, p->guest_password) != 0) { snprintf(cmd, sizeof(cmd), "set guest.password %s", v); push(cmd); }
  }
  if (d["admin_password"].is<const char*>()) {
    cleanText(v, sizeof(v), d["admin_password"]);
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
