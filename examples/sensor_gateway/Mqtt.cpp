#include "Mqtt.h"
#include "Commands.h"
#include "Entities.h"
#include "Gateway.h"

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <vector>

#define MQTT_RETRY_MS    10000UL
#define MQTT_BUFFER      2048        // longest message we can take in, topic included
#define STATE_EVERY_MS   60000UL

Mqtt mqttc;

static WiFiClient   net_client;
static PubSubClient client(net_client);
static std::vector<String> subscribed;
static char in_buf[MQTT_BUFFER + 1];

void Mqtt::setMeshStats(uint16_t mv, uint32_t rx, uint32_t tx, int16_t noise) {
  if (rx != _rx) _rx_at = millis();
  _batt = mv; _rx = rx; _tx = tx; _noise = noise;
}

void Mqtt::announceLog(const LogEntry& e) {
  GwLock l;
  if (_logn == 8) { memmove(&_logq[0], &_logq[1], sizeof(LogEntry) * 7); _logn = 7; }
  _logq[_logn++] = e;
}

bool Mqtt::sub(const char* suffix, const char* payload, bool retain) {
  char t[80];
  snprintf(t, sizeof(t), "%s/%s", gw_cfg.base_topic, suffix);
  return client.publish(t, payload, retain);
}

/* ------------------------------------------------------------------ subscriptions */

void Mqtt::subscribeAll() {
  std::vector<String> want;
  char t[96];
  for (int i = 0; i < GW_ENTITIES; i++) {
    entities.topics(i, t, sizeof(t));
    if (!t[0]) continue;
    bool dup = false;
    for (auto& w : want) if (w == t) dup = true;
    if (!dup) want.push_back(t);
  }
  for (auto& s : subscribed) {
    bool keep = false;
    for (auto& w : want) if (w == s) keep = true;
    if (!keep) client.unsubscribe(s.c_str());
  }
  // subscribing again makes the broker resend retained states, which is what a changed entity needs
  for (auto& w : want) client.subscribe(w.c_str());
  subscribed = want;
  _sub_at = millis();
}

/* ------------------------------------------------------------------ Home Assistant discovery */

static String nodeId() {
  uint8_t a, b;
  macTail(a, b);
  char s[16];
  snprintf(s, sizeof(s), "sensorgw_%02x%02x", a, b);
  return s;
}

void Mqtt::discovery(bool on) {
  struct Item { const char* comp; const char* id; const char* name; const char* tmpl; const char* unit; const char* cls; const char* topic; const char* icon; };
  static const Item ITEMS[] = {
    { "binary_sensor", "online",       "Status",         nullptr,                      nullptr, "connectivity",    "status",       nullptr },
    { "sensor",        "battery",      "Battery",        "{{ value_json.battery_v }}", "V",     "voltage",         "state",        nullptr },
    { "sensor",        "wifi",         "Wi-Fi signal",   "{{ value_json.wifi_dbm }}",  "dBm",   "signal_strength", "state",        nullptr },
    { "sensor",        "last_heard",   "Mesh last heard","{{ value_json.heard_min }}", "min",   nullptr,           "state",        "mdi:radio-tower" },
    { "sensor",        "packets_rx",   "Mesh packets received", "{{ value_json.rx }}", nullptr, nullptr,           "state",        "mdi:download-network" },
    { "sensor",        "packets_tx",   "Mesh packets sent",     "{{ value_json.tx }}", nullptr, nullptr,           "state",        "mdi:upload-network" },
    { "sensor",        "last_command", "Last command",   "{{ value_json.what }}",      nullptr, nullptr,           "last_command", "mdi:console" },
  };
  String id = nodeId(), base = gw_cfg.base_topic;
  for (const Item& it : ITEMS) {
    String topic = String(gw_cfg.disc_prefix) + "/" + it.comp + "/" + id + "/" + it.id + "/config";
    if (!on) { client.publish(topic.c_str(), "", true); continue; }   // empty = forget it
    JsonDocument d;
    d["name"] = it.name;
    d["unique_id"] = id + "_" + it.id;
    d["state_topic"] = base + "/" + it.topic;
    if (it.tmpl) d["value_template"] = it.tmpl;
    if (it.unit) d["unit_of_measurement"] = it.unit;
    if (it.cls) d["device_class"] = it.cls;
    if (it.icon) d["icon"] = it.icon;
    if (!strcmp(it.id, "online")) { d["payload_on"] = "online"; d["payload_off"] = "offline"; }
    else if (strcmp(it.id, "last_command") != 0) d["availability_topic"] = base + "/status";
    else d["json_attributes_topic"] = base + "/last_command";
    if (it.unit) d["state_class"] = "measurement";
    if (strcmp(it.id, "last_command") != 0) d["entity_category"] = "diagnostic";
    JsonObject dev = d["device"].to<JsonObject>();
    dev["identifiers"][0] = id;
    dev["name"] = gateway.nodeName();
    dev["manufacturer"] = "MeshCore";
    dev["model"] = "Sensor gateway";
    dev["sw_version"] = GATEWAY_VERSION;
    String s;
    serializeJson(d, s);
    client.publish(topic.c_str(), s.c_str(), true);
  }
}

/* ------------------------------------------------------------------ pins shared with Home Assistant */

void Mqtt::forgetPin(int ent, const char* kw) {
  GwLock l;
  _pin_forget |= 1UL << ent;
  _pin_clear += String("pin/") + kw + "/state\n";
}

static const char* pinComponent(const Entity& e) { return e.type == ENT_SWITCH ? "switch" : e.type == ENT_BUTTON ? "button" : e.analog ? "sensor" : "binary_sensor"; }

void Mqtt::pinDiscovery() {
  String id = nodeId(), base = gw_cfg.base_topic, clear;
  uint32_t forget;
  { GwLock l; forget = _pin_forget; _pin_forget = 0; clear = _pin_clear; _pin_clear = ""; }
  for (int from = 0, nl; (nl = clear.indexOf('\n', from)) >= 0; from = nl + 1) sub(clear.substring(from, nl).c_str(), "", true);
  Entity e;
  for (int i = 0; i < GW_ENTITIES; i++) {
    bool have = entities.get(i, e) && e.source == SRC_PIN && e.pin_share && gw_cfg.discovery;
    static const char* COMPS[] = { "switch", "button", "binary_sensor", "sensor" };
    for (const char* c : COMPS) {
      String topic = String(gw_cfg.disc_prefix) + "/" + c + "/" + id + "/pin" + i + "/config";
      if (!have || strcmp(c, pinComponent(e)) != 0) { if (forget & (1UL << i)) client.publish(topic.c_str(), "", true); continue; }
      JsonDocument d;
      d["name"] = e.name;
      d["unique_id"] = id + "_pin" + i;
      String t = base + "/pin/" + e.keyword;
      if (e.type != ENT_BUTTON) d["state_topic"] = t + "/state";
      if (e.type != ENT_SENSOR) d["command_topic"] = t + "/set";
      if (e.type == ENT_BUTTON) d["payload_press"] = "press";
      else if (e.analog) {
        d["device_class"] = "voltage";
        d["unit_of_measurement"] = "V";
        d["state_class"] = "measurement";
        d["suggested_display_precision"] = 1;
      } else { d["payload_on"] = "on"; d["payload_off"] = "off"; }
      d["availability_topic"] = base + "/status";
      JsonObject dev = d["device"].to<JsonObject>();
      dev["identifiers"][0] = id;
      dev["name"] = gateway.nodeName();
      String s;
      serializeJson(d, s);
      client.publish(topic.c_str(), s.c_str(), true);
    }
    if (have || (entities.get(i, e) && e.source == SRC_PIN && e.pin_share)) { GwLock l; _pin_dirty |= 1UL << i; }
  }
}

void Mqtt::publishPins() {
  uint32_t m;
  { GwLock l; m = _pin_dirty; _pin_dirty = 0; }
  Entity e;
  EntityState s;
  for (int i = 0; m && i < GW_ENTITIES; i++) {
    if (!(m & (1UL << i)) || !entities.get(i, e, &s) || e.source != SRC_PIN || !e.pin_share || !s.valid || !Entities::hasState(e) || (e.analog && !s.is_num)) continue;
    char suffix[40];
    snprintf(suffix, sizeof(suffix), "pin/%s/state", e.keyword);
    if (!sub(suffix, s.text, true)) { GwLock l; _pin_dirty |= 1UL << i; }
  }
}

void Mqtt::publishState() {
  JsonDocument d;
  d["battery_v"] = serialized(String(_batt / 1000.0f, 2));
  d["wifi_dbm"] = WiFi.RSSI();
  d["uptime_s"] = millis() / 1000;
  d["rx"] = _rx;
  d["tx"] = _tx;
  d["noise_dbm"] = _noise;
  if (_rx) d["heard_min"] = (millis() - _rx_at) / 60000UL; else d["heard_min"] = nullptr;
  d["heap"] = ESP.getFreeHeap();
  String s;
  serializeJson(d, s);
  sub("state", s.c_str(), false);
}

/* ------------------------------------------------------------------ loop */

void Mqtt::onConnect() {
  sub("status", "online", true);
  discovery(gw_cfg.discovery);
  subscribed.clear();
  subscribeAll();
  pinDiscovery();
  _next_state = millis();
}

void Mqtt::stop() {
  if (!client.connected()) return;
  sub("status", "offline", true);
  client.disconnect();
  _up = false;
}

void Mqtt::loop() {
  if (!gw_cfg.mqtt_enabled || !gw_cfg.mqtt_host[0]) return;
  uint32_t now = millis();

  if (WiFi.status() != WL_CONNECTED || !client.connected()) {
    if (_up) { _up = false; _err = client.state(); _next_try = now + 1000; }
    if (WiFi.status() != WL_CONNECTED || (int32_t)(now - _next_try) < 0) return;
    static bool configured = false;
    if (!configured) {
      client.setServer(gw_cfg.mqtt_host, gw_cfg.mqtt_port);
      client.setBufferSize(MQTT_BUFFER);
      client.setSocketTimeout(3);       // it waits by spinning: must stay under the 5 s watchdog
      client.setKeepAlive(15);          // a dead broker is noticed within ~25 s
      client.setCallback([](char* topic, uint8_t* payload, unsigned int len) {
        if (len > MQTT_BUFFER) return;
        char t[128];
        copyStr(t, sizeof(t), topic);   // the client reuses its buffer
        memcpy(in_buf, payload, len);
        in_buf[len] = 0;
        entities.onMessage(t, in_buf, len);
      });
      configured = true;
    }
    char will[80];
    snprintf(will, sizeof(will), "%s/status", gw_cfg.base_topic);
    const char* user = gw_cfg.mqtt_user[0] ? gw_cfg.mqtt_user : nullptr;
    const char* pass = gw_cfg.mqtt_user[0] ? gw_cfg.mqtt_pass : nullptr;
    bool ok = client.connect(gw_cfg.mqtt_client_id, user, pass, will, 1, true, "offline");
    _err = client.state();
    if (!ok) { _next_try = millis() + MQTT_RETRY_MS; return; }
    onConnect();
    _resub = false;
    _up = true;
  }

  if (_resub) { _resub = false; subscribeAll(); pinDiscovery(); }
  if (_pin_dirty) publishPins();

  // incoming: a few per pass, so 32 retained states arrive quickly
  for (int i = 0; i < 8; i++) {
    if (!client.loop()) return;
    if (!net_client.available()) break;
  }

  int job;
  char topic[96], payload[80];
  while (commands.takePublish(SRC_MQTT, job, topic, sizeof(topic), payload, sizeof(payload)))
    commands.published(job, client.publish(topic, payload, false));    // never retained

  LogEntry e;
  bool have = false;
  { GwLock l; if (_logn) { e = _logq[0]; memmove(&_logq[0], &_logq[1], sizeof(LogEntry) * --_logn); have = true; } }
  if (have) {
    JsonDocument d;
    d["what"] = e.what;
    d["who"] = e.who;
    d["result"] = AccessLog::resultName(e.result);
    if (e.epoch) d["time"] = e.epoch;
    String s;
    serializeJson(d, s);
    sub("last_command", s.c_str(), true);
  }

  if ((int32_t)(now - _next_state) >= 0) { _next_state = now + STATE_EVERY_MS; publishState(); }
}
