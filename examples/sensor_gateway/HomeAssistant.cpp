#include "HomeAssistant.h"
#include "Commands.h"
#include "Entities.h"

#include <WiFi.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define RETRY_MS        10000UL
#define RETRY_TOKEN_MS  900000UL    // Home Assistant shows a warning for every refused login, so don't nag
#define PING_MS         25000UL
#define SILENT_MS       60000UL
#define READ_TIMEOUT_MS 5000UL
#define READ_BODY_MS    15000UL     // a big Home Assistant takes a few seconds to start answering
#define MAX_FOUND       40

HaClient ha;

static WiFiClient sock;

/* ------------------------------------------------------------------ reading */

// Bytes of one WebSocket message, handed straight to the JSON parser: messages can be bigger than our RAM
class WsMessage {
public:
  uint8_t opcode = 0;
  bool    broken = false;

  bool begin() { return header(true); }
  int read() {
    while (_left == 0) {
      if (_fin || broken) return -1;
      if (!header(false)) { broken = true; return -1; }
    }
    int c = raw();
    if (c < 0) { broken = true; return -1; }
    _left--;
    return c;
  }
  size_t readBytes(char* b, size_t n) {
    size_t i = 0;
    for (int c; i < n && (c = read()) >= 0; i++) b[i] = (char)c;
    return i;
  }
  void drain() { while (read() >= 0) { } }

private:
  uint64_t _left = 0;
  bool     _fin = false;
  static int raw() {
    static uint32_t rested = 0;
    uint32_t t = millis();
    if (t - rested > 50) { delay(2); rested = millis(); }   // a long message mustn't starve the watchdog
    while (!sock.available()) {
      if (!sock.connected() || millis() - t > READ_TIMEOUT_MS) return -1;
      delay(1);
    }
    return sock.read();
  }
  bool header(bool first) {
    int a = raw(), b = raw();
    if (a < 0 || b < 0) return false;
    _fin = a & 0x80;
    if (first) opcode = a & 0x0F;
    _left = b & 0x7F;
    int ext = _left == 126 ? 2 : _left == 127 ? 8 : 0;
    if (ext) { _left = 0; while (ext--) { int c = raw(); if (c < 0) return false; _left = (_left << 8) | (uint8_t)c; } }
    return !(b & 0x80);                      // servers never mask
  }
};

/* ------------------------------------------------------------------ writing */

bool HaClient::sendFrame(uint8_t opcode, const char* data, size_t len) {
  uint8_t h[8];
  int n = 0;
  h[n++] = 0x80 | opcode;
  if (len < 126) h[n++] = 0x80 | len;
  else { h[n++] = 0x80 | 126; h[n++] = len >> 8; h[n++] = len & 0xFF; }
  if (len > 65535) return false;
  uint32_t r = esp_random();
  uint8_t mask[4];
  memcpy(mask, &r, 4);
  uint8_t buf[256];
  size_t o = 0;
  memcpy(buf, h, n); o = n;
  memcpy(buf + o, mask, 4); o += 4;
  for (size_t i = 0; i < len; i++) {
    buf[o++] = data[i] ^ mask[i & 3];
    if (o == sizeof(buf)) { if (sock.write(buf, o) != o) return false; o = 0; }
  }
  return o == 0 || sock.write(buf, o) == o;
}
bool HaClient::send(const String& s) { return sendFrame(1, s.c_str(), s.length()); }

/* ------------------------------------------------------------------ connection */

void HaClient::close(const char* why, uint32_t retry) {
  if (sock.connected()) sock.stop();
  _up = false;
  copyStr(_status, sizeof(_status), why);
  _next_try = millis() + retry;
}

static bool readLine(char* out, size_t sz) {     // one HTTP header line
  size_t n = 0;
  uint32_t t = millis();
  for (;;) {
    if (!sock.available()) {
      if (!sock.connected() || millis() - t > READ_TIMEOUT_MS) return false;
      delay(1);
      continue;
    }
    int c = sock.read();
    if (c == '\n') break;
    if (c != '\r' && n < sz - 1) out[n++] = c;
  }
  out[n] = 0;
  return true;
}

bool HaClient::open() {
  sock.setTimeout(3);
  if (!sock.connect(gw_cfg.ha_host, gw_cfg.ha_port)) { close("can't reach it, check the address", RETRY_MS); return false; }
  sock.setNoDelay(true);
  uint8_t k[16];
  for (int i = 0; i < 16; i += 4) { uint32_t r = esp_random(); memcpy(k + i, &r, 4); }
  static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char key[25];
  int o = 0;
  for (int i = 0; i < 15; i += 3) {
    uint32_t v = k[i] << 16 | k[i + 1] << 8 | k[i + 2];
    for (int s = 18; s >= 0; s -= 6) key[o++] = B64[(v >> s) & 63];
  }
  key[o++] = B64[k[15] >> 2]; key[o++] = B64[(k[15] & 3) << 4]; key[o++] = '='; key[o++] = '='; key[o] = 0;
  char req[320];
  int n = snprintf(req, sizeof(req), "GET /api/websocket HTTP/1.1\r\nHost: %s:%u\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                   "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", gw_cfg.ha_host, gw_cfg.ha_port, key);
  sock.write((const uint8_t*)req, n);
  char line[128];
  if (!readLine(line, sizeof(line)) || !strstr(line, " 101")) { close("that address isn't Home Assistant", RETRY_MS); return false; }
  while (readLine(line, sizeof(line)) && line[0]) { }

  // auth_required -> auth -> auth_ok
  for (int step = 0; step < 2; step++) {
    WsMessage m;
    JsonDocument d;
    if (!m.begin() || deserializeJson(d, m)) { close("no answer", RETRY_MS); return false; }
    m.drain();
    const char* type = d["type"] | "";
    if (step == 0) {
      if (strcmp(type, "auth_required") != 0) { close("unexpected answer", RETRY_MS); return false; }
      JsonDocument a;
      a["type"] = "auth";
      a["access_token"] = gw_cfg.ha_token;
      String s;
      serializeJson(a, s);
      if (!send(s)) { close("connection lost", RETRY_MS); return false; }
    } else if (strcmp(type, "auth_ok") != 0) {
      close("token refused", RETRY_TOKEN_MS);
      return false;
    }
  }
  _msg_id = 0;
  _sub_id = 0;
  _last_rx = _last_ping = millis();
  if (!subscribe()) { close("connection lost", RETRY_MS); return false; }
  copyStr(_status, sizeof(_status), "connected");
  _up = true;
  return true;
}

bool HaClient::subscribe() {
  if (_sub_id) {
    char u[96];
    snprintf(u, sizeof(u), "{\"id\":%u,\"type\":\"unsubscribe_events\",\"subscription\":%u}", (unsigned)++_msg_id, (unsigned)_sub_id);
    if (!sendFrame(1, u, strlen(u))) return false;
    _sub_id = 0;
  }
  JsonDocument d;
  JsonArray ids = d["entity_ids"].to<JsonArray>();
  Entity e;
  for (int i = 0; i < GW_ENTITIES; i++) {
    if (!entities.get(i, e) || e.source != SRC_HA) continue;
    bool dup = false;
    for (JsonVariant v : ids) if (strcmp(v.as<const char*>(), e.state_topic) == 0) dup = true;
    if (!dup) ids.add(String(e.state_topic));
  }
  if (!ids.size()) return true;                  // an empty list would mean everything
  d["id"] = _sub_id = ++_msg_id;
  d["type"] = "subscribe_entities";
  String s;
  serializeJson(d, s);
  return send(s);
}

/* ------------------------------------------------------------------ messages in */

void HaClient::receive() {
  WsMessage m;
  if (!m.begin()) { close("connection lost", 1000); return; }
  _last_rx = millis();
  if (m.opcode == 8) { close("Home Assistant closed it", 3000); return; }
  if (m.opcode == 9) {                            // ping -> pong with the same bytes
    char b[126];
    size_t n = m.readBytes(b, sizeof(b));
    m.drain();
    sendFrame(10, b, n);
    return;
  }
  if (m.opcode != 1) { m.drain(); return; }

  // keep only what we use: states, and the attributes some entity asks for
  JsonDocument f;
  f["type"] = true;
  f["id"] = true;
  f["success"] = true;
  f["error"]["message"] = true;
  JsonObject fa = f["event"]["a"]["*"].to<JsonObject>();
  JsonObject fc = f["event"]["c"]["*"]["+"].to<JsonObject>();
  fa["s"] = fc["s"] = true;
  Entity e;
  for (int i = 0; i < GW_ENTITIES; i++)
    if (entities.get(i, e) && e.source == SRC_HA && e.json_key[0]) { fa["a"][String(e.json_key)] = true; fc["a"][String(e.json_key)] = true; }

  JsonDocument d;
  DeserializationError err = deserializeJson(d, m, DeserializationOption::Filter(f), DeserializationOption::NestingLimit(24));
  m.drain();
  if (m.broken) { close("connection lost", 1000); return; }
  if (err) return;
  const char* type = d["type"] | "";
  uint32_t id = d["id"] | 0u;

  if (strcmp(type, "event") == 0 && id == _sub_id) {
    for (JsonPairConst p : d["event"]["a"].as<JsonObjectConst>()) entities.onHaState(p.key().c_str(), p.value().as<JsonObjectConst>());
    for (JsonPairConst p : d["event"]["c"].as<JsonObjectConst>()) entities.onHaState(p.key().c_str(), p.value()["+"].as<JsonObjectConst>());
  } else if (strcmp(type, "result") == 0) {
    bool ok = d["success"] | true;
    for (Call& c : _calls) if (c.msg_id == id) {
      if (ok) commands.accepted(c.job, c.ticket); else commands.refused(c.job, c.ticket, d["error"]["message"] | "refused");
      c.msg_id = 0;
    }
  }
}

/* ------------------------------------------------------------------ actions out */

bool HaClient::validId(const char* s) {
  const char* dot = strchr(s, '.');
  if (!dot || dot == s || !dot[1] || strchr(dot + 1, '.')) return false;
  for (; *s; s++) if (!islower((unsigned char)*s) && !isdigit((unsigned char)*s) && *s != '_' && *s != '.') return false;
  return true;
}
bool HaClient::validAction(const char* a) {
  char t[48];
  copyStr(t, sizeof(t), a);
  char* c = strchr(t, ':');
  if (c) { *c++ = 0; char* eq = strchr(c, '='); if (!eq || eq == c || !eq[1]) return false; }
  return validId(t);
}

bool HaClient::callService(int job, const char* id, const char* action) {
  char t[80];
  copyStr(t, sizeof(t), action);
  char* arg = strchr(t, ':');
  if (arg) *arg++ = 0;
  char* svc = strchr(t, '.');
  if (!svc) return false;
  *svc++ = 0;
  JsonDocument d;
  d["id"] = ++_msg_id;
  d["type"] = "call_service";
  d["domain"] = t;
  d["service"] = svc;
  d["target"]["entity_id"] = id;
  char* val = arg ? strchr(arg, '=') : nullptr;
  if (val) {
    *val++ = 0;
    float n;
    if (parseNumber(val, n)) d["service_data"][arg] = serialized(String(val)); else d["service_data"][arg] = val;
  }
  String s;
  serializeJson(d, s);
  if (!send(s)) return false;
  Call& c = _calls[_call_next];
  _call_next = (_call_next + 1) % 8;
  c.msg_id = _msg_id;
  c.job = job;
  c.ticket = commands.ticket(job);
  return true;
}

/* ------------------------------------------------------------------ task */

static void haTask(void*) {
  for (;;) { ha.taskLoop(); vTaskDelay(pdMS_TO_TICKS(10)); }
}

void HaClient::begin() {
  if (gw_cfg.ha_enabled) xTaskCreatePinnedToCore(haTask, "ha", 8192, NULL, 1, NULL, 0);
}

void HaClient::taskLoop() {
  if (!gw_cfg.ha_host[0] || !gw_cfg.ha_token[0]) { copyStr(_status, sizeof(_status), "needs an address and a token"); return; }
  if (WiFi.status() != WL_CONNECTED) { if (_up) close("waiting for Wi-Fi", 1000); return; }
  if (!_up) {
    if (_next_try && (int32_t)(millis() - _next_try) < 0) return;
    open();
    return;
  }
  for (int i = 0; i < 10 && _up && sock.available(); i++) receive();
  if (!_up) return;
  if (!sock.connected()) { close("connection lost", 1000); return; }
  if (_resub) { _resub = false; if (!subscribe()) { close("connection lost", 1000); return; } }

  int job;
  char id[96], action[80];
  while (commands.takePublish(SRC_HA, job, id, sizeof(id), action, sizeof(action))) {
    bool ok = callService(job, id, action);
    commands.published(job, ok);
    if (!ok) { close("connection lost", 1000); return; }
  }

  uint32_t now = millis();
  if (now - _last_rx > SILENT_MS) { close("no answer", 1000); return; }
  if (now - _last_ping > PING_MS) {
    _last_ping = now;
    char p[48];
    snprintf(p, sizeof(p), "{\"id\":%u,\"type\":\"ping\"}", (unsigned)++_msg_id);
    if (!sendFrame(1, p, strlen(p))) close("connection lost", 1000);
  }
}

/* ------------------------------------------------------------------ search */

static bool isControl(const char* id) {
  static const char* C[] = { "light.", "switch.", "input_boolean.", "lock.", "cover.", "valve.", "fan.", "climate.", "siren.", "humidifier.",
                             "button.", "input_button.", "scene.", "script.", "automation.", "number.", "input_number." };
  for (const char* c : C) if (strncmp(id, c, strlen(c)) == 0) return true;
  return false;
}
static bool isUseful(const char* id) {
  static const char* X[] = { "update.", "conversation.", "zone.", "camera.", "image.", "image_processing.", "tts.", "stt.", "event.", "todo.", "calendar.", "wake_word.", "assist_satellite.", "ai_task.", "notify." };
  for (const char* x : X) if (strncmp(id, x, strlen(x)) == 0) return false;
  return true;
}

static bool containsAll(const char* words, const char* a, const char* b) {   // every word is in a or b
  char w[40];
  copyStr(w, sizeof(w), words);
  char* save;
  for (char* t = strtok_r(w, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
    size_t n = strlen(t);
    bool hit = false;
    for (const char* s : { a, b }) for (; *s && !hit; s++) if (strncasecmp(s, t, n) == 0) hit = true;
    if (!hit) return false;
  }
  return true;
}

// Reading a whole answer. WiFiClient waits by spinning, and a long list keeps arriving without a gap; either
// way nothing else on this core gets a turn, and after 5 s of that the watchdog resets the board. So rest often.
class Body : public Stream {
public:
  Body(WiFiClient& c) : _c(c) { setTimeout(READ_BODY_MS); }
  int read() override {
    if (_pos == _len) {
      if (millis() - _rested > 50 || !_c.available()) { vTaskDelay(pdMS_TO_TICKS(2)); _rested = millis(); }
      int n = _c.available() ? _c.read(_buf, sizeof(_buf)) : 0;
      if (n <= 0) return -1;
      _pos = 0;
      _len = n;
    }
    return _buf[_pos++];
  }
  int available() override { return _len - _pos + _c.available(); }
  int peek() override { return _pos < _len ? _buf[_pos] : _c.peek(); }
  size_t write(uint8_t) override { return 0; }
  bool ended() { return !available() && !_c.connected(); }
private:
  WiFiClient& _c;
  uint8_t  _buf[512];
  int      _pos = 0, _len = 0;
  uint32_t _rested = millis();
};

// One GET, body left ready to read. HTTP/1.0 so the answer comes in one piece, not chunked.
static bool httpGet(WiFiClient& c, Body& in, const char* path, int& code) {
  code = 0;
  if (!c.connect(gw_cfg.ha_host, gw_cfg.ha_port)) return false;
  c.print(String("GET ") + path + " HTTP/1.0\r\nHost: " + gw_cfg.ha_host + "\r\nAuthorization: Bearer " + gw_cfg.ha_token + "\r\n\r\n");
  String l = in.readStringUntil('\n');
  int sp = l.indexOf(' ');
  code = sp > 0 ? l.substring(sp + 1).toInt() : 0;
  while (!in.ended()) { l = in.readStringUntil('\n'); if (l.length() <= 1) break; }
  return code == 200;
}

void HaClient::runSearch() {
  JsonDocument out;
  JsonArray items = out["items"].to<JsonArray>();
  const char* err = nullptr;
  int seen = 0, matched = 0, code;
  {
    WiFiClient c;
    Body in(c);
    if (httpGet(c, in, "/api/config", code)) {
      JsonDocument f, d;
      f["unit_system"]["temperature"] = true;
      if (!deserializeJson(d, in, DeserializationOption::Filter(f))) out["temp_unit"] = d["unit_system"]["temperature"].as<String>();
    }
  }
  WiFiClient c;
  Body in(c);
  if (!httpGet(c, in, "/api/states", code))
    err = code == 401 ? "Home Assistant refused the token" : code ? "Home Assistant answered with an error" : "Can't reach Home Assistant";
  else {
    JsonDocument f;
    f["entity_id"] = true;
    f["state"] = true;
    for (const char* a : { "friendly_name", "device_class", "unit_of_measurement", "min", "max", "min_temp", "max_temp", "hvac_modes", "temperature", "current_temperature" })
      f["attributes"][a] = true;
    in.find('[');
    do {                                      // one entity at a time: the whole list can be over 1 MB
      JsonDocument d;
      DeserializationError e = deserializeJson(d, in, DeserializationOption::Filter(f), DeserializationOption::NestingLimit(24));
      if (e) { if (seen || e != DeserializationError::InvalidInput) err = "The list was cut short, try again"; break; }
      seen++;
      const char* id = d["entity_id"] | "";
      JsonObjectConst a = d["attributes"];
      const char* name = a["friendly_name"] | id;
      if (!isUseful(id) || strlen(id) > 95) continue;
      bool ctl = isControl(id);
      if (strcmp(_kind, "control") == 0 ? !ctl : strcmp(_kind, "read") == 0 ? ctl && strncmp(id, "climate.", 8) != 0 : false) continue;
      if (!containsAll(_q, id, name)) continue;
      if (++matched > MAX_FOUND) continue;
      JsonObject o = items.add<JsonObject>();
      o["id"] = String(id);
      o["name"] = String(name);
      o["state"] = d["state"].as<String>().substring(0, 40);
      JsonObject oa = o["a"].to<JsonObject>();
      for (JsonPairConst p : a) if (strcmp(p.key().c_str(), "friendly_name") != 0 && !p.value().isNull()) oa[String(p.key().c_str())] = p.value();
    } while (in.findUntil(",", "]"));
  }
  c.stop();
  if (err && matched == 0) out["error"] = err; else if (err) out["note"] = err;
  out["seen"] = seen;
  out["matched"] = matched;
  String s;
  serializeJson(out, s);
  GwLock l;
  _found = s;
  _searching = false;
}

static void searchTask(void*) { ha.runSearch(); vTaskDelete(NULL); }

bool HaClient::search(const char* text, const char* kind, String& err) {
  if (!gw_cfg.ha_host[0] || !gw_cfg.ha_token[0]) { err = "Add Home Assistant's address and token under Settings first"; return false; }
  if (WiFi.status() != WL_CONNECTED) { err = "Wi-Fi isn't connected"; return false; }
  GwLock l;
  if (_searching) { err = "Still searching"; return false; }
  _searching = true;
  _found = "";
  cleanText(_q, sizeof(_q), text);
  copyStr(_kind, sizeof(_kind), kind);
  if (xTaskCreatePinnedToCore(searchTask, "ha_search", 10240, NULL, 1, NULL, 0) != pdPASS) { _searching = false; err = "Not enough memory"; return false; }
  return true;
}

String HaClient::searchJson() {
  GwLock l;
  if (_searching) return "{\"busy\":true}";
  return _found.length() ? _found : String("{\"items\":[]}");
}
