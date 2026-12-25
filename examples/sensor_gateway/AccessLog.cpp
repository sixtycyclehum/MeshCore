#include "AccessLog.h"
#include "Alerts.h"
#include "Mqtt.h"

#include <ArduinoJson.h>
#include <Preferences.h>

AccessLog accessLog;

#define FRESH_WINDOW_S   600      // a command's timestamp may be this far from our clock
#define PIN_TRIES        3
#define LOCKOUT_MS       300000UL // 5 min, doubling each time up to 16x

// The log lives in RTC memory: it survives reboots and crashes, not a power cut
#define LOG_SLOTS  44
#define LOG_MAGIC  0x4D515402
struct LogStore { uint32_t magic, next_id; LogEntry e[LOG_SLOTS]; };
RTC_NOINIT_ATTR static LogStore rtc_log;

/* ------------------------------------------------------------------ levels */

bool accessAllowed(uint8_t level, uint16_t people, const Requester& r) {
  if (isLocal(r.src)) return true;
  if (level == LEVEL_ANYONE) return true;
  if (r.src == SRC_CHANNEL) return false;                        // can't tell who it is
  if (r.admin || level == LEVEL_GUEST) return true;
  if (level != LEVEL_LISTED || !r.has_key) return false;
  int p = accessLog.personIndex(r.key);
  return p >= 0 && (people & (1u << p));
}

bool mayRead(int idx, uint8_t level, uint16_t people, const Requester& r) {
  if (r.src == SRC_CHANNEL && !(r.exposed & (1UL << idx))) return false;
  return accessAllowed(level, people, r);
}
bool mayWrite(int idx, uint8_t level, uint16_t people, const Requester& r) {
  if (r.src == SRC_CHANNEL && (!r.can_control || !(r.exposed & (1UL << idx)))) return false;
  return accessAllowed(level, people, r);
}

/* ------------------------------------------------------------------ start */

void AccessLog::begin() {
  memset(_lim, 0, sizeof(_lim));
  memset(_seen, 0, sizeof(_seen));
  _seen_next = 0;
  _high = 0;
  nvsOverlay("high", &_high, sizeof(_high));
  _floor = _high;
  memset(_people, 0, sizeof(_people));
  nvsOverlay("people", _people, sizeof(_people));
  if (rtc_log.magic != LOG_MAGIC) {
    memset(&rtc_log, 0, sizeof(rtc_log));
    rtc_log.magic = LOG_MAGIC;
    rtc_log.next_id = 1;
  }
}

/* ------------------------------------------------------------------ allow list */

int AccessLog::personIndex(const uint8_t* key) const {
  GwLock l;
  for (int i = 0; i < GW_PEOPLE; i++) if (_people[i].used && memcmp(_people[i].key, key, 32) == 0) return i;
  return -1;
}

bool AccessLog::person(int i, uint8_t* key, char* name, size_t sz) const {
  GwLock l;
  if (i < 0 || i >= GW_PEOPLE || !_people[i].used) return false;
  memcpy(key, _people[i].key, 32);
  copyStr(name, sz, _people[i].name);
  return true;
}

static void toHex(char* out, const uint8_t* b, size_t n) {
  for (size_t i = 0; i < n; i++) sprintf(out + i * 2, "%02x", b[i]);
}

String AccessLog::peopleJson() const {
  JsonDocument d;
  JsonArray a = d["people"].to<JsonArray>();
  GwLock l;
  for (int i = 0; i < GW_PEOPLE; i++) {
    if (!_people[i].used) continue;
    char hex[65];
    toHex(hex, _people[i].key, 32);
    JsonObject o = a.add<JsonObject>();
    o["i"] = i;                 // slot number: entities refer to people by it
    o["name"] = _people[i].name;
    o["key"] = hex;
  }
  String out;
  serializeJson(d, out);
  return out;
}

bool AccessLog::peopleApply(const char* body, size_t len, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len) || !d["people"].is<JsonArrayConst>()) { err = "bad JSON"; return false; }
  Person np[GW_PEOPLE];
  memset(np, 0, sizeof(np));
  for (JsonObjectConst o : d["people"].as<JsonArrayConst>()) {
    int i = o["i"] | -1;
    if (i < 0) for (int k = 0; k < GW_PEOPLE && i < 0; k++) {   // new: a slot no entry in this list claims
      bool taken = false;
      for (JsonObjectConst q : d["people"].as<JsonArrayConst>()) if ((q["i"] | -1) == k) taken = true;
      if (!taken && !np[k].used) i = k;
    }
    if (i < 0 || i >= GW_PEOPLE) { err = "Up to 16 people"; return false; }
    const char* hex = o["key"] | "";
    cleanText(np[i].name, sizeof(np[i].name), o["name"] | "");
    if (!isHex(hex, 64)) { err = String("\"") + np[i].name + "\": the public key is 64 hex characters"; return false; }
    for (int b = 0; b < 32; b++) { char t[3] = { hex[b * 2], hex[b * 2 + 1], 0 }; np[i].key[b] = strtoul(t, NULL, 16); }
    if (!np[i].name[0]) copyStr(np[i].name, 9, hex);
    np[i].used = 1;
  }
  for (int i = 0; i < GW_PEOPLE; i++) for (int k = 0; k < i; k++)
    if (np[i].used && np[k].used && memcmp(np[i].key, np[k].key, 32) == 0) { err = String(np[i].name) + " and " + np[k].name + " have the same key"; return false; }
  if (!nvsSave("people", np, sizeof(np))) { err = "Couldn't save to flash"; return false; }
  uint32_t gone = 0;
  {
    GwLock l;
    for (int i = 0; i < GW_PEOPLE; i++) if (_people[i].used && (!np[i].used || memcmp(_people[i].key, np[i].key, 32) != 0)) gone |= 1UL << i;
    memcpy(_people, np, sizeof(_people));
  }
  for (int i = 0; i < GW_PEOPLE; i++) if (gone & (1UL << i)) alerts.personGone(i);
  return true;
}

/* ------------------------------------------------------------------ limits */

uint32_t AccessLog::senderKey(const Requester& r) {
  if (r.src == SRC_CHANNEL) return 0x100 + r.bot;
  if (r.has_key) return fnv1a(r.key, 32);
  return r.src;
}

AccessLog::Limit& AccessLog::limit(const Requester& r) {   // lock held
  uint32_t k = senderKey(r), now = millis();
  const int n = sizeof(_lim) / sizeof(_lim[0]);
  for (int i = 0; i < n; i++) if (_lim[i].used && _lim[i].key == k) return _lim[i];
  int pick = -1;
  for (int i = 0; i < n && pick < 0; i++) if (!_lim[i].used) pick = i;
  if (pick < 0) {   // reuse the longest idle one, but never let someone shake off a lockout
    uint32_t oldest = 0;
    for (int i = 0; i < n; i++) if (!_lim[i].locked_until && !_lim[i].bad && now - _lim[i].window_ms >= oldest) { oldest = now - _lim[i].window_ms; pick = i; }
    if (pick < 0) pick = 0;
  }
  memset(&_lim[pick], 0, sizeof(Limit));
  _lim[pick].used = true;
  _lim[pick].key = k;
  _lim[pick].window_ms = now;
  return _lim[pick];
}

bool AccessLog::rateOk(const Requester& r, bool& first) {
  first = false;
  if (isLocal(r.src)) return true;
  GwLock l;
  Limit& m = limit(r);
  uint32_t now = millis();
  if (now - m.window_ms >= 60000UL) { m.window_ms = now; m.count = 0; }
  if (m.count < gw_cfg.rate_per_min) { m.count++; return true; }
  first = m.count == gw_cfg.rate_per_min;
  if (first) m.count++;
  return false;
}

uint32_t AccessLog::lockedFor(const Requester& r) {
  GwLock l;
  Limit& m = limit(r);
  if (!m.locked_until) return 0;
  uint32_t gone = millis() - m.locked_at;
  if (gone >= m.locked_until) { m.locked_until = 0; return 0; }
  return (m.locked_until - gone) / 1000 + 1;
}

void AccessLog::pinResult(const Requester& r, bool ok) {
  GwLock l;
  Limit& m = limit(r);
  if (ok) { m.bad = 0; m.lockouts = 0; return; }
  if (++m.bad < PIN_TRIES) return;
  m.bad = 0;
  m.locked_at = millis();
  m.locked_until = LOCKOUT_MS << (m.lockouts < 4 ? m.lockouts : 4);   // a duration, from locked_at
  if (m.lockouts < 4) m.lockouts++;
}

/* ------------------------------------------------------------------ replay guard */

AccessLog::Fresh AccessLog::checkFresh(const Requester& r, const char* text) {
  if (isLocal(r.src)) return FRESH_OK;
  uint32_t now = clockNow(), high;
  {
    GwLock l;
    if (now) {
      if (r.timestamp + FRESH_WINDOW_S < now || r.timestamp > now + FRESH_WINDOW_S) return FRESH_BAD_CLOCK;
      if (_floor > now + FRESH_WINDOW_S) _floor = _high = now - FRESH_WINDOW_S;   // was set while our clock was wrong
    }
    if (r.timestamp <= _floor) return FRESH_REPLAY;
    uint32_t h = fnv1a(text, strlen(text), senderKey(r));
    h = fnv1a(r.name, strlen(r.name), h);
    h = fnv1a(&r.timestamp, 4, h);
    for (int i = 0; i < 64; i++) if (_seen[i].ts == r.timestamp && _seen[i].hash == h) return FRESH_REPLAY;
    Seen& s = _seen[_seen_next];
    if (s.ts > _floor) _floor = s.ts;      // forgetting this one, so refuse anything that old from now on
    s.hash = h;
    s.ts = r.timestamp;
    _seen_next = (_seen_next + 1) % 64;
    if (r.timestamp <= _high) return FRESH_OK;
    high = _high = r.timestamp;
  }
  nvsSave("high", &high, sizeof(high));    // at most one small write per accepted command
  return FRESH_OK;
}

/* ------------------------------------------------------------------ log */

const char* AccessLog::resultName(uint8_t r) {
  static const char* N[] = { "sent", "confirmed", "not confirmed", "not sent", "denied", "wrong PIN", "locked out", "asked to confirm", "refused (old or repeated)", "rate limited", "done", "refused by HA" };
  return r < sizeof(N) / sizeof(N[0]) ? N[r] : "?";
}

uint32_t AccessLog::add(const Requester& r, const char* what, LogResult res) {
  LogEntry e;
  memset(&e, 0, sizeof(e));
  e.epoch = clockNow();
  e.src = r.src;
  e.result = res;
  cleanText(e.what, sizeof(e.what), what);
  GwLock l;
  if (r.src == SRC_WEB) copyStr(e.who, sizeof(e.who), "web page");
  else if (r.src == SRC_SERIAL) copyStr(e.who, sizeof(e.who), "serial console");
  else if (r.src == SRC_BUTTON) copyStr(e.who, sizeof(e.who), "button on the board");
  else if (r.src == SRC_ALERT) snprintf(e.who, sizeof(e.who), "alert to %.24s", r.name);
  else if (r.src == SRC_CHANNEL) snprintf(e.who, sizeof(e.who), "%.18s on %.14s", r.name[0] ? r.name : "?", r.channel);
  else {
    int p = personIndex(r.key);
    char hex[9];
    toHex(hex, r.key, 4);
    if (p >= 0) snprintf(e.who, sizeof(e.who), "%s", _people[p].name);
    else snprintf(e.who, sizeof(e.who), "%s %s", r.admin ? "admin" : "guest", hex);
  }
  utf8Trim(e.who, sizeof(e.who) - 1);
  e.id = rtc_log.next_id++;
  rtc_log.e[e.id % LOG_SLOTS] = e;
  if (res != LOG_SENT) mqttc.announceLog(e);
  return e.id;
}

void AccessLog::update(uint32_t id, LogResult res) {
  GwLock l;
  LogEntry& e = rtc_log.e[id % LOG_SLOTS];
  if (!id || e.id != id) return;
  e.result = res;
  mqttc.announceLog(e);
}

bool AccessLog::last(LogEntry& e) const {
  GwLock l;
  if (rtc_log.next_id <= 1) return false;
  e = rtc_log.e[(rtc_log.next_id - 1) % LOG_SLOTS];
  return e.id != 0;
}

String AccessLog::logJson() const {
  JsonDocument d;
  JsonArray a = d["log"].to<JsonArray>();
  static const char* SRC[] = { "channel", "DM", "command line", "web", "serial", "button", "alert" };
  {
    GwLock l;
    for (uint32_t k = 0; k < LOG_SLOTS; k++) {
      if (rtc_log.next_id <= k + 1) break;
      const LogEntry& e = rtc_log.e[(rtc_log.next_id - 1 - k) % LOG_SLOTS];
      if (!e.id) break;
      JsonObject o = a.add<JsonObject>();
      o["id"] = e.id;
      o["time"] = e.epoch;
      o["src"] = SRC[e.src < 7 ? e.src : 0];
      o["who"] = String(e.who);     // copied: the document is serialized after the lock is gone
      o["what"] = String(e.what);
      o["result"] = resultName(e.result);
      o["ok"] = e.result == LOG_CONFIRMED || e.result == LOG_SENT || e.result == LOG_ASKED || e.result == LOG_DONE;
    }
  }
  String out;
  serializeJson(d, out);
  return out;
}
