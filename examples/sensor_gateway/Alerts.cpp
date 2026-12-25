#include "Alerts.h"
#include "AccessLog.h"
#include "Bots.h"
#include "Entities.h"
#include <SPIFFS.h>

#define ALERT_FILE  "/gwalerts"
#define ALERT_NEW   "/gwalerts.new"
#define FL_BACK     0x80
#define FL_TEST     0x40

Alerts alerts;

/* ------------------------------------------------------------------ storage */

// file: record size, then the records, so a later version can add fields
static bool loadFile(const char* path, Alert* a) {
  File f = SPIFFS.exists(path) ? SPIFFS.open(path, "r") : File();
  if (!f) return false;
  uint16_t rec = 0;
  bool ok = f.read((uint8_t*)&rec, 2) == 2 && rec >= 16 && rec <= 1024 && f.size() == 2 + (size_t)rec * GW_ALERTS;
  for (int i = 0; ok && i < GW_ALERTS; i++) {
    size_t n = rec < sizeof(Alert) ? rec : sizeof(Alert);
    ok = f.read((uint8_t*)&a[i], n) == n;
    for (size_t k = n; ok && k < rec; k++) f.read();      // a newer version's extra fields
  }
  f.close();
  if (!ok) memset(a, 0, sizeof(Alert) * GW_ALERTS);
  return ok;
}

void Alerts::begin() {
  memset(_a, 0, sizeof(_a));
  memset(_l, 0, sizeof(_l));
  if (!loadFile(ALERT_FILE, _a) && loadFile(ALERT_NEW, _a)) save();
  // what was already sent: a restart mustn't start the messages over, least of all when a dying battery causes it
  Saved s;
  memset(&s, 0, sizeof(s));
  nvsOverlay("alerts", &s, sizeof(s));
  uint32_t now = millis();
  for (int i = 0; i < GW_ALERTS; i++) if (_a[i].used && (s.on & (1UL << i))) { _l[i].on = true; _l[i].sent = s.sent[i]; _l[i].last = now; }
}

bool Alerts::save() {                 // without the lock: the mesh loop mustn't wait for flash
  Alert* c = (Alert*)malloc(sizeof(_a));
  if (!c) return false;
  { GwLock l; memcpy(c, _a, sizeof(_a)); }
  bool ok = saveCopy(c);
  free(c);
  return ok;
}

bool Alerts::saveCopy(const Alert* c) {
  File f = SPIFFS.open(ALERT_NEW, "w");
  if (!f) return false;
  uint16_t rec = sizeof(Alert);
  bool ok = f.write((const uint8_t*)&rec, 2) == 2 && f.write((const uint8_t*)c, sizeof(_a)) == sizeof(_a);
  f.close();
  if (!ok) { SPIFFS.remove(ALERT_NEW); return false; }
  if (SPIFFS.exists(ALERT_FILE)) SPIFFS.remove(ALERT_FILE);
  return SPIFFS.rename(ALERT_NEW, ALERT_FILE);
}

void Alerts::saveLive() {
  Saved s;
  memset(&s, 0, sizeof(s));
  { GwLock l; for (int i = 0; i < GW_ALERTS; i++) if (_a[i].used && _l[i].on) { s.on |= 1UL << i; s.sent[i] = _l[i].sent; } }
  nvsSave("alerts", &s, sizeof(s));
}

/* ------------------------------------------------------------------ watching */

void Alerts::queue(int slot, uint8_t flags) {      // lock held
  uint8_t v = slot | flags;
  for (int i = 0; i < _out_n; i++) if (_out[i] == v) return;
  if (_out_n < (int)sizeof(_out)) _out[_out_n++] = v;
}

void Alerts::loop() {
  uint32_t now = millis();
  if ((int32_t)(now - _next) < 0) return;
  _next = now + 1000;
  if (check(now)) saveLive();
}

bool Alerts::check(uint32_t now) {
  GwLock l;
  bool changed = false;
  for (int i = 0; i < GW_ALERTS; i++) {
    const Alert& a = _a[i];
    Live& s = _l[i];
    float v;
    // no fresh number, no opinion: a dropped connection is not a low battery
    if (!a.used || !entities.number(a.ent, v)) { s.since = 0; continue; }
    bool past = a.above ? v > a.limit : v < a.limit;
    bool back = a.above ? v <= a.limit - a.margin : v >= a.limit + a.margin;
    if (s.on ? back : past) {
      if (!s.since) s.since = now ? now : 1;
      if (now - s.since >= a.hold_s * 1000UL) {
        s.on = !s.on;
        s.since = 0;
        changed = true;
        if (s.on) { s.sent = 1; s.last = now; queue(i, 0); }
        else {
          for (int k = 0; k < _out_n; k++) if (_out[k] == i) { memmove(_out + k, _out + k + 1, _out_n - k - 1); _out_n--; k--; }   // too late to say so
          if (a.tell_back) queue(i, FL_BACK);
        }
      }
      continue;
    }
    s.since = 0;
    if (s.on && s.sent <= a.repeats && now - s.last >= a.every_min * 60000UL) {
      s.sent++;
      s.last = now;
      queue(i, 0);
      changed = true;
    }
  }
  return changed;
}

/* ------------------------------------------------------------------ sending */

static void number(float v, char* out, size_t sz) {     // 12.1, 40, 12.55
  snprintf(out, sz, "%.2f", v);
  char* e = out + strlen(out) - 1;
  while (*e == '0') *e-- = 0;
  if (*e == '.') *e = 0;
}

void Alerts::compose(const Alert& a, uint8_t flags, char* out, size_t sz) {
  char name[24], state[64], limit[16];
  entities.nameOf(a.ent, name, sizeof(name));
  entities.stateText(a.ent, state, sizeof(state));
  number(a.limit, limit, sizeof(limit));
  size_t o = 0;
  auto put = [&](const char* s) { while (*s && o + 1 < sz) out[o++] = *s++; out[o] = 0; };
  out[0] = 0;
  if (flags & FL_TEST) put("TEST: ");
  if (flags & FL_BACK) { put(name); put(" is back to normal: "); put(state); }
  else if (!a.text[0]) { put(name); put(": "); put(state); put(a.above ? " (above " : " (below "); put(limit); put(")"); }
  else for (const char* p = a.text; *p; ) {
    if (!strncmp(p, "{state}", 7)) { put(state); p += 7; }
    else if (!strncmp(p, "{name}", 6)) { put(name); p += 6; }
    else if (!strncmp(p, "{limit}", 7)) { put(limit); p += 7; }
    else { char c[2] = { *p++, 0 }; put(c); }
  }
  utf8Trim(out, sz - 1);
}

bool Alerts::next(AlertMessage& m) {
  GwLock l;
  while (_out_n) {
    uint8_t v = _out[0];
    memmove(_out, _out + 1, --_out_n);
    const Alert& a = _a[v & 0x3F];
    if (!a.used || a.to == 255) continue;
    memset(&m, 0, sizeof(m));
    m.person = a.person;
    m.to = a.to;
    Requester r;
    memset(&r, 0, sizeof(r));
    r.src = SRC_ALERT;
    if (a.person) { if (!accessLog.person(a.to, m.key, r.name, sizeof(r.name))) continue; }
    else {
      Bot b;
      if (!botGet(a.to, b)) continue;
      copyStr(r.name, sizeof(r.name), b.channel);
    }
    compose(a, v & (FL_BACK | FL_TEST), m.text, sizeof(m.text));
    m.log_id = accessLog.add(r, m.text, LOG_SENT);
    return true;
  }
  return false;
}

/* ------------------------------------------------------------------ web page */

void Alerts::toJson(int ent, JsonArray out) {
  GwLock l;
  for (int i = 0; i < GW_ALERTS; i++) {
    const Alert& a = _a[i];
    if (!a.used || a.ent != ent) continue;
    JsonObject o = out.add<JsonObject>();
    o["above"] = (bool)a.above;
    o["limit"] = serialized(String(a.limit, 2));
    o["margin"] = serialized(String(a.margin, 2));
    o["hold_s"] = a.hold_s;
    o["to"] = a.to == 255 ? String("") : String(a.person ? "p" : "b") + a.to;
    o["text"] = a.text;
    o["repeats"] = a.repeats;
    o["every_min"] = a.every_min;
    o["tell_back"] = (bool)a.tell_back;
    o["on"] = _l[i].on;
  }
}

bool Alerts::parse(int ent, JsonArrayConst in, Alert* list, int& n, String& err) {
  n = 0;
  for (JsonObjectConst o : in) {
    if (n >= ALERTS_PER_ENTITY) { err = "Up to 6 alerts for one entity"; return false; }
    Alert& a = list[n];
    memset(&a, 0, sizeof(a));
    a.used = 1;
    a.ent = ent;
    a.above = o["above"] | false;
    if (!o["limit"].is<float>()) { err = String("Alert ") + (n + 1) + " needs a limit"; return false; }
    a.limit = o["limit"];
    a.margin = o["margin"] | 0.0f;
    if (!(a.margin >= 0)) a.margin = 0;
    a.hold_s = constrain((int)(o["hold_s"] | 30), 0, 3600);
    a.repeats = constrain((int)(o["repeats"] | 0), 0, 100);
    a.every_min = constrain((int)(o["every_min"] | 60), 1, 10080);
    a.tell_back = o["tell_back"] | false;
    const char* to = o["to"] | "";
    int k = to[0] ? atoi(to + 1) : -1;
    a.person = to[0] == 'p';
    a.to = k;
    Bot b;
    uint8_t key[32];
    char name[24];
    if (a.person ? !accessLog.person(k, key, name, sizeof(name)) : to[0] != 'b' || k < 0 || k >= GW_BOTS || !botGet(k, b)) { err = String("Alert ") + (n + 1) + ": pick who gets it"; return false; }
    if (!a.person && botIsPublic(b)) { err = "Alerts can't go to the Public channel"; return false; }
    if (strlen(o["text"] | "") >= sizeof(a.text)) { err = "An alert's message can be up to 79 characters"; return false; }
    cleanText(a.text, sizeof(a.text), o["text"] | "");
    n++;
  }
  GwLock l;
  int others = 0;
  for (const Alert& a : _a) others += a.used && a.ent != ent;
  if (others + n > GW_ALERTS) { err = "All 24 alerts are in use"; return false; }
  return true;
}

bool Alerts::store(int ent, const Alert* list, int n) {
  if (!replace(ent, list, n)) return true;
  saveLive();
  return save();
}

bool Alerts::replace(int ent, const Alert* list, int n) {     // false = there was nothing to do
  GwLock l;
  Live keep[ALERTS_PER_ENTITY];
  memset(keep, 0, sizeof(keep));
  bool had = false;
  for (int i = 0; i < GW_ALERTS; i++) {
    if (!_a[i].used || _a[i].ent != ent) continue;
    had = true;
    for (int k = 0; k < n; k++) if (memcmp(&_a[i], &list[k], sizeof(Alert)) == 0) keep[k] = _l[i];    // unchanged: don't start over
    _a[i].used = 0;
    memset(&_l[i], 0, sizeof(_l[i]));
    for (int k = 0; k < _out_n; k++) if ((_out[k] & 0x3F) == i) { memmove(_out + k, _out + k + 1, _out_n - k - 1); _out_n--; k--; }
  }
  if (!had && !n) return false;
  for (int k = 0, i = 0; k < n; k++) {
    while (i < GW_ALERTS && _a[i].used) i++;
    if (i >= GW_ALERTS) break;
    _a[i] = list[k];
    _l[i] = keep[k];
  }
  return true;
}

bool Alerts::test(int ent, int n, String& err) {
  GwLock l;
  for (int i = 0; i < GW_ALERTS; i++) if (_a[i].used && _a[i].ent == ent && n-- == 0) {
    if (_a[i].to == 255) { err = "Pick who gets it first"; return false; }
    queue(i, FL_TEST);
    return true;
  }
  err = "Save it first";
  return false;
}

// a people slot was emptied or given to someone else: never message the wrong person
void Alerts::personGone(int slot) {
  bool any = false;
  { GwLock l; for (Alert& a : _a) if (a.used && a.person && a.to == slot) { a.to = 255; any = true; } }
  if (any) save();
}
