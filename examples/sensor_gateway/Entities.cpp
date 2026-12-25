#include "Entities.h"
#include "Alerts.h"
#include "Bots.h"
#include "Commands.h"
#include "HomeAssistant.h"
#include "Mqtt.h"
#include "Pins.h"

#include <ArduinoJson.h>
#include <SPIFFS.h>

Entities entities;

static const char* TYPE_NAMES[ENT_TYPE_COUNT] = { "switch", "lock", "sensor", "number", "cover", "button" };
static const char* LPP_NAMES[MAP_TYPE_COUNT] = {
  "none", "temperature", "humidity", "pressure", "voltage", "current", "power", "energy",
  "percentage", "luminosity", "analog", "generic", "distance", "direction", "concentration", "switch"
};

static int indexOf(const char* const* names, int n, const char* s) {
  for (int i = 0; i < n; i++) if (strcasecmp(names[i], s) == 0) return i;
  return -1;
}
const char* Entities::typeName(uint8_t t) { return t < ENT_TYPE_COUNT ? TYPE_NAMES[t] : "?"; }

// Words the console or the command parser already use
static const char* RESERVED[] = {
  "list", "help", "yes", "node", "time", "ver", "wifi", "mqtt", "reboot", "clkreboot", "poweroff", "shutdown", "advert", "clock",
  "bot", "start", "neighbors", "tempradio", "password", "clear", "get", "set", "erase", "board", "power", "sensor", "region",
  "gps", "powersaving", "log", "setperm", "io", "ha"
};

/* ------------------------------------------------------------------ parsing helpers */

bool topicMatches(const char* f, const char* t) {
  while (*f) {
    if (*f == '#') return true;
    if (*f == '+') { while (*t && *t != '/') t++; f++; continue; }
    if (*f != *t) return false;
    f++; t++;
  }
  return *t == 0;
}

bool parseNumber(const char* s, float& out) {
  while (*s == ' ') s++;
  if (!*s) return false;
  for (const char* p = s; *p; p++) if (!strchr("0123456789+-.eE ", *p)) return false;   // no "nan", "inf", hex
  char* end;
  float v = strtof(s, &end);
  if (end == s) return false;
  while (*end == ' ') end++;
  if (*end || isnan(v) || isinf(v)) return false;
  out = v;
  return true;
}

// 1 / 0 for on-off style states, so they can go out as an LPP switch
static bool wordToBool(const char* s, float& out) {
  static const char* YES[] = { "on", "true", "open", "opening", "unlocked", "home", "detected" };
  static const char* NO[]  = { "off", "false", "closed", "closing", "locked", "not_home", "clear" };
  if (indexOf(YES, 7, s) >= 0) { out = 1; return true; }
  if (indexOf(NO, 7, s) >= 0)  { out = 0; return true; }
  return false;
}

const EntityValue* Entities::findValue(const Entity& e, const char* word) {
  for (int i = 0; i < ENT_VALUES; i++) if (e.values[i].word[0] && strcasecmp(e.values[i].word, word) == 0) return &e.values[i];
  return nullptr;
}

static bool sameState(const EntityState& s, const char* want) {
  if (strcasecmp(s.text, want) == 0) return true;
  float w;
  return s.is_num && parseNumber(want, w) && fabsf(w - s.num) < 0.001f;
}

static bool valueIsCurrent(const EntityState& s, const EntityValue& v) {
  if (v.state[0]) return sameState(s, v.state);
  return sameState(s, v.word) || (v.payload[0] && sameState(s, v.payload));
}

bool Entities::matches(const Entity& e, const EntityState& s, const EntityValue* v, bool is_number, float number) {
  if (!s.valid) return false;
  if (is_number) return s.is_num && fabsf(s.num - number) < 0.051f;
  return v && strcmp(v->state, "*") != 0 && valueIsCurrent(s, *v);
}

/* ------------------------------------------------------------------ storage */

static void entPath(int i, char* out, size_t sz, bool tmp = false) { snprintf(out, sz, "/gwent%02d%s", i, tmp ? ".new" : ""); }

static void entDefaults(Entity& e) {
  memset(&e, 0, sizeof(e));
  e.read_level = LEVEL_ANYONE;
  e.write_level = LEVEL_LISTED;
  e.decimals = 255;
  e.oled = 1;
  e.timeout_s = 8;
  e.people = 0xFFFF;
  e.num_max = 100;
  e.pulse_ms = 500;
}

static bool loadFile(const char* path, Entity& e) {
  if (!SPIFFS.exists(path)) return false;
  File f = SPIFFS.open(path, "r");
  if (!f) return false;
  size_t n = f.size();
  if (n > sizeof(Entity)) n = sizeof(Entity);   // newer firmware's file: ignore what we don't know
  Entity t;
  entDefaults(t);
  bool ok = n > offsetof(Entity, values) && f.read((uint8_t*)&t, n) == n;
  f.close();
  if (ok) e = t;
  return ok;
}

static bool saveFile(int i, const Entity& e) {
  char path[24], tmp[24];
  entPath(i, path, sizeof(path));
  entPath(i, tmp, sizeof(tmp), true);
  if (!e.used) { SPIFFS.remove(tmp); return !SPIFFS.exists(path) || SPIFFS.remove(path); }
  // write a new file, then swap: a power cut leaves the old one or the new one, never half of one
  File f = SPIFFS.open(tmp, "w");
  if (!f) return false;
  bool ok = f.write((const uint8_t*)&e, sizeof(e)) == sizeof(e);
  f.close();
  if (!ok) { SPIFFS.remove(tmp); return false; }
  if (SPIFFS.exists(path)) SPIFFS.remove(path);
  return SPIFFS.rename(tmp, path);
}

// every slot exactly once, whatever was stored: listed ones first, the rest after them
static void tidyOrder(uint8_t* o, const uint8_t* want, int n) {
  uint8_t out[GW_ENTITIES];
  uint32_t seen = 0;
  int k = 0;
  auto add = [&](int s) { if (s < GW_ENTITIES && !(seen & (1UL << s))) { seen |= 1UL << s; out[k++] = s; } };
  for (int i = 0; i < n; i++) add(want[i]);
  for (int i = 0; i < GW_ENTITIES; i++) add(o[i]);
  for (int i = 0; i < GW_ENTITIES; i++) add(i);
  memcpy(o, out, GW_ENTITIES);
}

void Entities::loadOrder() {
  for (int i = 0; i < GW_ENTITIES; i++) _order[i] = i;
  uint8_t saved[GW_ENTITIES];
  memcpy(saved, _order, sizeof(saved));
  nvsOverlay("entorder", saved, sizeof(saved));
  tidyOrder(_order, saved, GW_ENTITIES);
}

int Entities::rankOf(int slot) const {
  GwLock l;
  for (int i = 0; i < GW_ENTITIES; i++) if (_order[i] == slot) return i;
  return -1;
}

bool Entities::setOrder(JsonArrayConst slots, String& err) {
  uint8_t want[GW_ENTITIES], copy[GW_ENTITIES];
  int n = 0;
  for (JsonVariantConst v : slots) {
    int s = v | -1;
    if (s < 0 || s >= GW_ENTITIES || n >= GW_ENTITIES) { err = "bad order"; return false; }
    want[n++] = s;
  }
  if (!n) { err = "bad order"; return false; }
  { GwLock l; tidyOrder(_order, want, n); memcpy(copy, _order, sizeof(copy)); }
  if (!nvsSave("entorder", copy, sizeof(copy))) { err = "Couldn't save the order"; return false; }
  return true;
}

bool Entities::toEnd(int slot) {           // a new entity goes last, whichever slot it got
  uint8_t copy[GW_ENTITIES];
  {
    GwLock l;
    int r = rankOf(slot);
    memmove(_order + r, _order + r + 1, GW_ENTITIES - 1 - r);
    _order[GW_ENTITIES - 1] = slot;
    memcpy(copy, _order, sizeof(copy));
  }
  return nvsSave("entorder", copy, sizeof(copy));
}

void Entities::begin() {
  loadOrder();
  _e = (Entity*)calloc(GW_ENTITIES, sizeof(Entity));
  memset(_s, 0, sizeof(_s));
  memset(_ha_attr, 0, sizeof(_ha_attr));
  if (!_e) return;
  for (int i = 0; i < GW_ENTITIES; i++) {
    char path[24];
    entDefaults(_e[i]);
    entPath(i, path, sizeof(path));
    if (loadFile(path, _e[i])) continue;
    entPath(i, path, sizeof(path), true);       // power was cut between remove and rename
    if (loadFile(path, _e[i])) saveFile(i, _e[i]);
  }
}

/* ------------------------------------------------------------------ reading */

bool Entities::get(int i, Entity& e, EntityState* s) const {
  if (!_e || i < 0 || i >= GW_ENTITIES) return false;
  GwLock l;
  if (!_e[i].used) return false;
  e = _e[i];
  if (s) *s = _s[stateSlot(i)];
  return true;
}

int Entities::find(const char* kw) const {
  if (!_e || !kw[0]) return -1;
  GwLock l;
  for (int i = 0; i < GW_ENTITIES; i++) if (_e[i].used && strcasecmp(_e[i].keyword, kw) == 0) return i;
  return -1;
}

void Entities::topics(int i, char* st, size_t sz) const {
  st[0] = 0;
  if (!_e) return;
  GwLock l;
  if (!_e[i].used) return;
  if (_e[i].source == SRC_PIN) { if (_e[i].pin_share && _e[i].writable) snprintf(st, sz, "%s/pin/%s/set", gw_cfg.base_topic, _e[i].keyword); }
  else if (_e[i].source == SRC_MQTT) copyStr(st, sz, _e[i].state_topic);
}

static void upperAscii(char* s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

static const char* linkDown(const Entity& e) {    // null = fine
  if (e.source == SRC_HA) return ha.connected() ? nullptr : "HA down";
  if (e.source == SRC_MQTT) return mqttc.connected() ? nullptr : "MQTT down";
  return nullptr;
}

// What a resting 12 V battery's voltage says. Low is about half charge for lead-acid (deeper wears it out) and
// about a fifth for LiFePO4; above the charging line only a charger can hold it. The owner can change all three.
static const float BATT_LIMITS[][3] = { { 0, 0, 0 }, { 11.6f, 12.1f, 13.1f }, { 12.0f, 12.8f, 13.7f } };

static const char* batteryWord(const Entity& e, float v) {
  if (e.battery != BATT_LEAD && e.battery != BATT_LFP) return "";
  if (v < 5) return ", NO BATTERY";
  if (v < e.v_vlow) return ", VERY LOW";
  if (v < e.v_low) return ", LOW";
  if (v >= e.v_chg) return ", CHARGING";
  return ", OK";
}

bool Entities::number(int i, float& v) const {
  if (!_e || i < 0 || i >= GW_ENTITIES) return false;
  GwLock l;
  const Entity& e = _e[i];
  const EntityState& s = _s[i];
  if (!e.used || e.source == SRC_COMBO || !s.valid || !(s.is_num || e.analog) || linkDown(e)) return false;
  if (e.stale_min && millis() - s.last_ms > (uint32_t)e.stale_min * 60000UL) return false;
  v = s.num;
  return true;
}

void Entities::nameOf(int i, char* out, size_t sz) const {
  GwLock l;
  copyStr(out, sz, _e && i >= 0 && i < GW_ENTITIES ? _e[i].name : "");
}

bool Entities::comboDone(int i, const EntityValue& v, bool no_wait) const {
  if (!_e) return false;
  GwLock l;
  const int k = stateSlot(i);
  if (!hasState(_e[i]) || !_s[k].valid || (no_wait && !v.state[0])) return false;
  const char* want = v.state[0] ? v.state : v.word;
  if (sameState(_s[k], want)) return true;
  char shown[64];                                 // or as people see it: a contact's "on" may be shown as OPEN
  format(k, shown, sizeof(shown), false);
  return strcasecmp(shown, want) == 0;
}

uint32_t Entities::stateUpdates(int i) const {
  GwLock l;
  return _e ? _s[stateSlot(i)].updates : 0;
}

bool Entities::command(int i, const char* word, uint8_t& source, EntityValue& v, char* keyword, size_t sz) const {
  if (!_e || i < 0 || i >= GW_ENTITIES) return false;
  GwLock l;
  const EntityValue* f = _e[i].used && _e[i].writable ? findValue(_e[i], word) : nullptr;
  if (!f) return false;
  source = _e[i].source;
  v = *f;
  copyStr(keyword, sz, _e[i].keyword);
  return true;
}

bool Entities::stateLinkUp(int i) const {
  GwLock l;
  return _e && !linkDown(_e[stateSlot(i)]);
}

void Entities::format(int i, char* out, size_t sz, bool with_age) const {   // lock held
  if (hasState(_e[i])) i = stateSlot(i);
  const Entity& e = _e[i];
  const EntityState& s = _s[i];
  if (!s.valid || !hasState(e)) { copyStr(out, sz, hasState(e) ? "no state yet" : "no state"); return; }

  const EntityValue* shown = nullptr;
  bool bare = e.type != ENT_NUMBER && (s.is_num || !strcasecmp(s.text, "true") || !strcasecmp(s.text, "false"));
  if (e.type == ENT_SENSOR || bare)   // the value table renames states: "on" -> OPEN, "1" -> ON
    for (int k = 0; k < ENT_VALUES && !shown; k++) if (e.values[k].word[0] && valueIsCurrent(s, e.values[k])) shown = &e.values[k];

  char v[48];
  if (shown) { copyStr(v, sizeof(v), shown->word); upperAscii(v); }
  else if (s.is_num) {
    if (e.decimals <= 6) snprintf(v, sizeof(v), "%.*f", e.decimals, s.num); else copyStr(v, sizeof(v), s.text);
    if (e.units[0]) {
      bool tight = e.units[0] == '%' || (uint8_t)e.units[0] == 0xC2;   // "68°F", "40%", but "5 kWh"
      size_t n = strlen(v);
      snprintf(v + n, sizeof(v) - n, "%s%s", tight ? "" : " ", e.units);
    }
    if (e.analog) { size_t n = strlen(v); snprintf(v + n, sizeof(v) - n, "%s", batteryWord(e, s.num)); }
  } else { copyStr(v, sizeof(v), s.text); upperAscii(v); }

  char note[24] = "";
  uint32_t age = (millis() - s.last_ms) / 1000;
  if (with_age && (e.stale_min && age > (uint32_t)e.stale_min * 60)) {
    char a[8];
    ageText(age, a, sizeof(a));
    snprintf(note, sizeof(note), " (%s old)", a);
  } else if (with_age && linkDown(e)) {
    snprintf(note, sizeof(note), " (%s)", linkDown(e));
  }
  snprintf(out, sz, "%s%s", v, note);
}

bool Entities::stateText(int i, char* out, size_t sz, bool with_age) const {
  out[0] = 0;
  if (!_e || i < 0 || i >= GW_ENTITIES) return false;
  GwLock l;
  if (!_e[i].used) return false;
  format(i, out, sz, with_age);
  return _s[stateSlot(i)].valid;
}

/* ------------------------------------------------------------------ states in */

void Entities::setLocal(int i, const char* text) {
  if (!_e) return;
  GwLock l;
  EntityState& s = _s[i];
  copyStr(s.text, sizeof(s.text), text);
  s.is_num = false;
  s.valid = true;
  s.last_ms = millis();
  s.updates++;
  if (_e[i].pin_share) mqttc.pinChanged(i);
}

void Entities::onMessage(const char* topic, const char* payload, size_t len) {
  if (!_e) return;
  JsonDocument d;
  bool parsed = false, is_json = false;

  for (int i = 0; i < GW_ENTITIES; i++) {
    char key[48];
    {
      GwLock l;
      if (_e[i].used && _e[i].source == SRC_PIN) {
        char t[96];
        topics(i, t, sizeof(t));
        // a retained command would run again at every reconnect ("press" on a garage door): ignore those
        if (t[0] && strcmp(t, topic) == 0 && !mqttc.justSubscribed()) pins.fromMqtt(i, payload);
        continue;
      }
      if (!_e[i].used || _e[i].source != SRC_MQTT || !_e[i].state_topic[0] || !topicMatches(_e[i].state_topic, topic)) continue;
      copyStr(key, sizeof(key), _e[i].json_key);
    }
    char text[32];
    if (!key[0]) {
      cleanText(text, sizeof(text), payload);
    } else {
      if (!parsed) { is_json = !deserializeJson(d, payload, len); parsed = true; }
      if (!is_json) continue;
      JsonVariantConst cur = d.as<JsonVariantConst>();
      char* save;
      for (char* tok = strtok_r(key, ".", &save); tok && !cur.isNull(); tok = strtok_r(NULL, ".", &save)) {
        if (cur.is<JsonArrayConst>() && isdigit((unsigned char)tok[0])) cur = cur[atoi(tok)];
        else cur = cur[(const char*)tok];
      }
      if (cur.isNull() || cur.is<JsonObjectConst>() || cur.is<JsonArrayConst>()) continue;   // key not in this message
      cleanText(text, sizeof(text), cur.as<String>().c_str());
    }
    if (!text[0]) continue;

    setState(i, text);
  }
}

void Entities::setVolts(int i, float v, bool over, bool share) {
  if (!_e) return;
  GwLock l;
  EntityState& s = _s[i];
  if (over) copyStr(s.text, sizeof(s.text), "too high"); else snprintf(s.text, sizeof(s.text), "%.2f", v);
  s.is_num = !over;
  s.num = v;
  s.valid = true;
  s.last_ms = millis();
  s.updates++;
  if (share && _e[i].pin_share) mqttc.pinChanged(i);
}

void Entities::setState(int i, const char* text) {
  GwLock l;
  EntityState& s = _s[i];
  copyStr(s.text, sizeof(s.text), text);
  s.is_num = parseNumber(text, s.num);
  s.valid = true;
  s.last_ms = millis();
  s.updates++;
  commands.onState(i, _e[i], s);
}

void Entities::onHaState(const char* id, JsonObjectConst st) {
  if (!_e) return;
  bool has_state = st["s"].is<const char*>();
  char text[32];
  cleanText(text, sizeof(text), st["s"] | "");
  GwLock l;
  for (int i = 0; i < GW_ENTITIES; i++) {
    const Entity& e = _e[i];
    if (!e.used || e.source != SRC_HA || strcmp(e.state_topic, id) != 0) continue;
    if (!e.json_key[0]) { if (has_state && text[0]) setState(i, text); continue; }
    // an attribute, like a thermostat's target temperature, unless the thing is off or gone
    JsonVariantConst a = st["a"][(const char*)e.json_key];
    bool changed = false;
    if (!a.isNull() && !a.is<JsonObjectConst>() && !a.is<JsonArrayConst>()) { cleanText(_ha_attr[i], sizeof(_ha_attr[i]), a.as<String>().c_str()); changed = true; }
    uint32_t bit = 1UL << i;
    if (has_state) {
      bool special = !strcmp(text, "unavailable") || !strcmp(text, "unknown") || (!strcmp(text, "off") && !strcmp(e.json_key, "temperature"));
      if (special) { _ha_special |= bit; setState(i, text); continue; }
      changed = true;
      _ha_special &= ~bit;
    }
    if (changed && !(_ha_special & bit) && _ha_attr[i][0]) setState(i, _ha_attr[i]);
  }
}

/* ------------------------------------------------------------------ telemetry */

static void addLpp(CayenneLPP& lpp, uint8_t type, uint8_t ch, float v) {
  switch (type) {
    case MAP_TEMPERATURE:   lpp.addTemperature(ch, constrain(v, -3276.0f, 3276.0f)); break;
    case MAP_HUMIDITY:      lpp.addRelativeHumidity(ch, constrain(v, 0.0f, 100.0f)); break;
    case MAP_PRESSURE:      lpp.addBarometricPressure(ch, constrain(v, 0.0f, 6553.0f)); break;
    case MAP_VOLTAGE:       lpp.addVoltage(ch, constrain(v, 0.0f, 655.0f)); break;
    case MAP_CURRENT:       lpp.addCurrent(ch, constrain(v, 0.0f, 65.0f)); break;
    case MAP_POWER:         lpp.addPower(ch, constrain(v, 0.0f, 65535.0f)); break;
    case MAP_ENERGY:        lpp.addEnergy(ch, v < 0 ? 0 : v); break;
    case MAP_PERCENTAGE:    lpp.addPercentage(ch, (uint32_t)constrain(v, 0.0f, 100.0f)); break;
    case MAP_LUMINOSITY:    lpp.addLuminosity(ch, (uint32_t)constrain(v, 0.0f, 65535.0f)); break;
    case MAP_ANALOG:        lpp.addAnalogInput(ch, constrain(v, -327.0f, 327.0f)); break;
    case MAP_GENERIC:       lpp.addGenericSensor(ch, v < 0 ? 0 : v); break;
    case MAP_DISTANCE:      lpp.addDistance(ch, v < 0 ? 0 : v); break;
    case MAP_DIRECTION:     lpp.addDirection(ch, constrain(v, 0.0f, 360.0f)); break;
    case MAP_CONCENTRATION: lpp.addConcentration(ch, (uint32_t)constrain(v, 0.0f, 65535.0f)); break;
    case MAP_SWITCH:        lpp.addSwitch(ch, v != 0 ? 1 : 0); break;
  }
}

void Entities::telemetry(const Requester* who, CayenneLPP& lpp) const {
  if (!_e) return;
  GwLock l;
  for (int i = 0; i < GW_ENTITIES; i++) {
    const Entity& e = _e[i];
    const EntityState& s = _s[i];
    if (!e.used || e.lpp_type == MAP_NONE || !s.valid) continue;
    if (e.stale_min && millis() - s.last_ms > (uint32_t)e.stale_min * 60000UL) continue;
    if (who ? !accessAllowed(e.read_level, e.people, *who) : e.read_level > LEVEL_GUEST) continue;
    float v = s.num;
    if (!s.is_num && !wordToBool(s.text, v)) continue;
    addLpp(lpp, e.lpp_type, e.lpp_channel, v);
  }
}

/* ------------------------------------------------------------------ OLED */

static void toOledText(char* s) {   // UTF-8 degree sign -> the screen font's
  char* o = s;
  for (char* p = s; *p; p++) {
    if ((uint8_t)*p == 0xC2 && (uint8_t)p[1] == 0xB0) { *o++ = (char)0xF8; p++; }
    else if ((uint8_t)*p >= 0x80) { if (((uint8_t)*p & 0xC0) != 0x80) *o++ = '?'; }
    else *o++ = *p;
  }
  *o = 0;
}

Entities::Hold Entities::holdAction(int i, char* word, size_t sz) const {
  word[0] = 0;
  Entity e;
  EntityState s;
  if (!get(i, e, &s) || !e.writable || e.type == ENT_NUMBER || e.type == ENT_SENSOR) return HOLD_NOTHING;
  const EntityValue* pick = nullptr;
  if (e.type == ENT_BUTTON) {
    for (int k = 0; k < ENT_VALUES && !pick; k++) if (e.values[k].word[0]) pick = &e.values[k];
  } else {
    if (!s.valid) return HOLD_UNSURE;
    const EntityValue* stop = findValue(e, "stop");
    if (stop && (!strcasecmp(s.text, "opening") || !strcasecmp(s.text, "closing"))) pick = stop;
    else {
      const EntityValue* now = nullptr;
      for (int k = 0; k < ENT_VALUES && !now; k++) {
        const EntityValue& v = e.values[k];
        if (v.word[0] && (e.source == SRC_COMBO ? comboDone(i, v, e.no_wait & (1 << k)) : matches(e, s, &v, false, 0))) now = &v;
      }
      if (!now) return HOLD_UNSURE;             // jammed, unavailable...: don't guess
      for (int k = 1; k < ENT_VALUES && !pick; k++) {      // the next one along, so more than two can be stepped through
        const EntityValue* v = &e.values[(now - e.values + k) % ENT_VALUES];
        if (v->word[0] && v != stop && strcmp(v->state, "*") != 0) pick = v;
      }
    }
  }
  if (!pick) return HOLD_NOTHING;
  copyStr(word, sz, pick->word);
  if (!pick->guarded || e.guard == GUARD_NONE) return HOLD_OK;
  return e.guard == GUARD_PIN ? HOLD_PIN : HOLD_CONFIRM;
}

int Entities::oledPages(OledPage* pg, int max, bool with_buttons) const {
  if (!_e) return 0;
  GwLock l;
  int n = 0;
  for (int pos = 0; pos < GW_ENTITIES && n < max; pos++) {
    const int i = _order[pos];
    const Entity& e = _e[i];
    bool button = e.type == ENT_BUTTON && e.writable;
    if (!e.used || !e.oled || !(hasState(e) || (button && with_buttons))) continue;
    pg[n].ent = i;
    const EntityState& s = _s[stateSlot(i)];
    const Entity& from = _e[stateSlot(i)];           // a combined entity shows another one's state
    char t[64];
    copyStr(t, sizeof(t), e.name); toOledText(t); upperAscii(t); copyStr(pg[n].label, 16, t);   // leaves room for "12/32"
    format(i, t, sizeof(t), false); toOledText(t);
    char* word = from.analog ? strstr(t, ", ") : nullptr;    // "12.6 V" big, "LOW" under it
    if (word) { *word = 0; word += 2; }
    copyStr(pg[n].big, sizeof(pg[n].big), s.valid ? t : "--");
    if (!hasState(e)) { copyStr(pg[n].big, sizeof(pg[n].big), "READY"); pg[n].sub[0] = 0; }
    else if (s.valid && from.analog) copyStr(pg[n].sub, sizeof(pg[n].sub), word ? word : "");
    else if (s.valid) {
      char a[8];
      ageText((millis() - s.last_ms) / 1000, a, sizeof(a));
      if (linkDown(from)) snprintf(pg[n].sub, sizeof(pg[n].sub), "%s, %s old", linkDown(from), a);
      else snprintf(pg[n].sub, sizeof(pg[n].sub), from.source == SRC_PIN ? "for %s" : "updated %s ago", a);
    } else copyStr(pg[n].sub, sizeof(pg[n].sub), from.source == SRC_HA ? "waiting for HA" : "waiting for MQTT");
    n++;
  }
  return n;
}

/* ------------------------------------------------------------------ web */

String Entities::listJson() const {
  JsonDocument d;
  JsonArray a = d["entities"].to<JsonArray>();
  Entity e;
  EntityState s;
  uint8_t order[GW_ENTITIES];
  { GwLock l; memcpy(order, _order, sizeof(order)); }      // one order for the whole list
  for (int i : order) {
    if (!get(i, e, &s)) continue;     // one at a time: the mesh loop never waits for the whole table
    char st[64];
    stateText(i, st, sizeof(st));
    JsonObject o = a.add<JsonObject>();
    o["i"] = i;
    o["keyword"] = e.keyword;
    o["name"] = e.name;
    o["type"] = e.analog ? "voltage" : typeName(e.type);
    if (e.note[0]) o["note"] = e.note;
    if (e.source == SRC_PIN) o["gpio"] = e.gpio;
    if (e.source == SRC_HA) { o["ha"] = e.state_topic; if (e.json_key[0]) o["attr"] = e.json_key; }
    o["has_state"] = hasState(e);
    if (e.source == SRC_COMBO) {
      JsonArray p = o["parts"].to<JsonArray>();     // what it can run
      for (auto& v : e.steps) for (auto& st1 : v) if (st1.ent1) p.add(st1.ent1 - 1);
    } else if (e.type == ENT_SENSOR || e.source == SRC_PIN) {
      JsonArray p = o["states"].to<JsonArray>();
      for (auto& v : e.values) if (v.word[0]) p.add(v.word);
    } else {
      JsonArray p = o["states"].to<JsonArray>();
      for (auto& v : e.values) if (v.word[0] && strcmp(v.state, "*") != 0) p.add(v.state[0] ? v.state : v.word);
    }
    o["writable"] = (bool)e.writable;
    o["read"] = e.read_level;
    o["write"] = e.write_level;
    o["guard"] = e.guard;
    o["valid"] = s.valid;
    o["state"] = st;
    if (s.valid) o["age_s"] = (millis() - s.last_ms) / 1000;
    if (e.writable) {
      JsonArray w = o["words"].to<JsonArray>();
      for (int k = 0; k < ENT_VALUES; k++) if (e.values[k].word[0]) w.add(e.values[k].word);
      if (e.type == ENT_NUMBER) { o["min"] = e.num_min; o["max"] = e.num_max; }
    }
  }
  String out;
  serializeJson(d, out);
  return out;
}

String Entities::entityJson(int i) const {
  Entity e;
  if (!get(i, e)) { entDefaults(e); }
  JsonDocument d;
  d["i"] = i;
  d["used"] = (bool)e.used;
  d["type"] = e.analog ? "voltage" : typeName(e.type);
  d["note"] = e.note;
  d["battery"] = e.battery;
  d["calibrated"] = e.ratio > 0;
  if (e.battery) {
    d["v_vlow"] = serialized(String(e.v_vlow, 2));
    d["v_low"] = serialized(String(e.v_low, 2));
    d["v_chg"] = serialized(String(e.v_chg, 2));
  }
  alerts.toJson(i, d["alerts"].to<JsonArray>());
  d["keyword"] = e.keyword;
  d["name"] = e.name;
  d["source"] = e.source == SRC_PIN ? "pin" : e.source == SRC_HA ? "ha" : e.source == SRC_COMBO ? "combo" : "mqtt";
  d["state_from"] = e.state_from - 1;
  d["gpio"] = e.gpio;
  d["pin_low"] = e.pin_low;
  d["pin_boot"] = e.pin_boot;
  d["pin_share"] = (bool)e.pin_share;
  d["auto_off_s"] = e.auto_off_s;
  d["pulse_ms"] = e.pulse_ms;
  d["state_topic"] = e.state_topic;
  d["json_key"] = e.json_key;
  d["cmd_topic"] = e.cmd_topic;
  d["num_payload"] = e.num_payload;
  d["num_min"] = e.num_min;
  d["num_max"] = e.num_max;
  d["units"] = e.units;
  d["decimals"] = e.decimals == 255 ? -1 : (int)e.decimals;
  d["writable"] = (bool)e.writable;
  d["read_level"] = e.read_level;
  d["write_level"] = e.write_level;
  d["people"] = e.people;
  d["guard"] = e.guard;
  d["pin_set"] = e.pin[0] != 0;
  d["timeout_s"] = e.timeout_s;
  d["stale_min"] = e.stale_min;
  d["oled"] = (bool)e.oled;
  d["lpp_type"] = LPP_NAMES[e.lpp_type < MAP_TYPE_COUNT ? e.lpp_type : 0];
  d["lpp_channel"] = e.lpp_channel;
  JsonArray a = d["values"].to<JsonArray>();
  for (int k = 0; k < ENT_VALUES; k++) {
    if (!e.values[k].word[0]) continue;
    JsonObject o = a.add<JsonObject>();
    o["word"] = e.values[k].word;
    o["payload"] = e.values[k].payload;
    o["state"] = e.values[k].state;
    o["guarded"] = (bool)e.values[k].guarded;
    if (e.source != SRC_COMBO) continue;
    o["wait"] = !(e.no_wait & (1 << k));
    JsonArray runs = o["run"].to<JsonArray>();
    for (auto& s : e.steps[k]) {
      Entity part;
      if (s.ent1 && get(s.ent1 - 1, part)) runs.add(String(part.keyword) + "." + s.word);
    }
  }
  String out;
  serializeJson(d, out);
  return out;
}

static bool wordOk(const char* s) {   // letters, digits, _ and -
  if (!*s) return false;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-') return false;
  return true;
}

// A pin has fixed values, so nobody has to fill in payloads
static bool applyPinValues(Entity& e) {
  static const char* SW[] = { "on", "off" };
  EntityValue old[ENT_VALUES];
  memcpy(old, e.values, sizeof(old));
  memset(e.values, 0, sizeof(e.values));
  int n = e.type == ENT_SWITCH ? 2 : 1;
  for (int k = 0; k < n; k++) {
    const char* w = e.type == ENT_SWITCH ? SW[k] : "press";
    copyStr(e.values[k].word, sizeof(e.values[k].word), w);
    copyStr(e.values[k].state, sizeof(e.values[k].state), w);
    for (int j = 0; j < ENT_VALUES; j++) if (strcmp(old[j].word, w) == 0) e.values[k].guarded = old[j].guarded;
  }
  return true;
}

bool Entities::applyHa(Entity& e, String& err) {
  e.source = SRC_HA;
  if (!HaClient::validId(e.state_topic)) { err = "The Home Assistant entity looks like switch.tree"; return false; }
  copyStr(e.cmd_topic, sizeof(e.cmd_topic), e.state_topic);
  if (e.type == ENT_BUTTON) e.json_key[0] = 0;
  if (!e.writable) return true;
  int n = 0;
  for (int k = 0; k < ENT_VALUES; k++) {
    if (!e.values[k].word[0]) continue;
    n++;
    if (!HaClient::validAction(e.values[k].payload)) { err = String("\"") + e.values[k].word + "\" needs an action like switch.turn_on"; return false; }
  }
  if (e.type == ENT_NUMBER) {
    if (!(e.num_min < e.num_max)) { err = "Minimum must be below maximum"; return false; }
    if (!strstr(e.num_payload, "{value}") || !HaClient::validAction(e.num_payload)) { err = "The number action looks like number.set_value:value={value}"; return false; }
  } else if (!n) { err = "Control needs at least one value"; return false; }
  return true;
}

bool Entities::applyCombo(int i, Entity& e, JsonDocument& d, String& err) {
  e.source = SRC_COMBO;
  e.writable = 1;
  e.state_topic[0] = e.cmd_topic[0] = e.json_key[0] = e.num_payload[0] = e.units[0] = 0;
  e.lpp_type = MAP_NONE;                         // the entity the state comes from can be in telemetry itself
  e.stale_min = 0;
  GwLock l;
  int from = d["state_from"] | -1;
  if (from >= 0) {
    if (from >= GW_ENTITIES || from == i || !_e[from].used || _e[from].source == SRC_COMBO || !hasState(_e[from])) { err = "Pick where the state comes from"; return false; }
    e.state_from = from + 1;
  }
  e.type = e.state_from ? ENT_COVER : ENT_BUTTON;
  int k = 0;
  for (JsonObjectConst o : d["values"].as<JsonArrayConst>()) {
    if (k >= ENT_VALUES) break;
    if (!(o["word"] | "")[0]) continue;
    const char* w = e.values[k].word;
    if (!e.state_from || !(o["wait"] | true)) e.no_wait |= 1 << k;
    int n = 0;
    for (JsonVariantConst r : o["run"].as<JsonArrayConst>()) {
      char t[32];
      copyStr(t, sizeof(t), r | "");
      if (!t[0]) continue;
      char* dot = strchr(t, '.');
      if (dot) *dot++ = 0;
      int p = find(t);
      if (n >= COMBO_STEPS || !dot || p < 0 || p == i || _e[p].source == SRC_COMBO || !_e[p].writable || !findValue(_e[p], dot)) {
        err = String("\"") + w + "\": can't run " + (r | ""); return false;
      }
      e.steps[k][n].ent1 = p + 1;
      copyStr(e.steps[k][n].word, sizeof(e.steps[k][n].word), dot);
      n++;
    }
    if (!n) { err = String("Pick what \"") + w + "\" runs"; return false; }
    k++;
  }
  if (!k) { err = "Add at least one command"; return false; }
  return true;
}

bool Entities::stillFits(int i, const Entity& e, String& err) const {
  GwLock l;
  for (int c = 0; c < GW_ENTITIES; c++) {
    const Entity& u = _e[c];
    if (c == i || !u.used || u.source != SRC_COMBO) continue;
    bool ok = e.used && e.source != SRC_COMBO;
    if (u.state_from == i + 1 && !(ok && hasState(e))) { err = String(u.name) + " shows this one's state. Change it there first"; return false; }
    for (auto& v : u.steps) for (auto& s : v)
      if (s.ent1 == i + 1 && !(ok && e.writable && findValue(e, s.word))) { err = String(u.name) + " uses its \"" + s.word + "\" command. Change it there first"; return false; }
  }
  return true;
}

bool Entities::applyPin(int i, Entity& e, JsonDocument& d, String& err) {
  if (e.type != ENT_SWITCH && e.type != ENT_BUTTON && e.type != ENT_SENSOR) { err = "A pin can be a switch, a button, a sensor or a voltage"; return false; }
  int p = d["gpio"] | 0;
  if (!Pins::allowed(p)) { err = "Pick one of the listed pins"; return false; }
  {
    GwLock l;
    for (int k = 0; k < GW_ENTITIES; k++) if (k != i && _e[k].used && _e[k].source == SRC_PIN && _e[k].gpio == p) {
      err = String("GPIO ") + p + " is already used by " + _e[k].name; return false;
    }
  }
  e.source = SRC_PIN;
  e.gpio = p;
  e.pin_low = (d["pin_low"] | 0) ? 1 : 0;
  e.pin_boot = constrain((int)(d["pin_boot"] | 0), 0, 2);
  e.pin_share = d["pin_share"] | false;
  e.auto_off_s = e.type == ENT_SWITCH ? constrain((int)(d["auto_off_s"] | 0), 0, 43200) : 0;
  e.pulse_ms = constrain((int)(d["pulse_ms"] | 500), 50, 10000);
  e.state_topic[0] = e.cmd_topic[0] = e.json_key[0] = e.num_payload[0] = e.units[0] = 0;
  e.stale_min = 0;
  if (e.type != ENT_SENSOR) { e.writable = 1; applyPinValues(e); }
  if (!e.analog) return true;

  e.pin_low = 0;
  e.decimals = 1;
  copyStr(e.units, sizeof(e.units), "V");
  memset(e.values, 0, sizeof(e.values));
  e.battery = constrain((int)(d["battery"] | 0), 0, 2);
  if (e.battery) {
    auto pick = [&](const char* k, int n) { float v = d[k] | 0.0f; return v > 0 ? v : BATT_LIMITS[e.battery][n]; };
    e.v_vlow = pick("v_vlow", 0);
    e.v_low = pick("v_low", 1);
    e.v_chg = pick("v_chg", 2);
    if (!(e.v_vlow <= e.v_low && e.v_low < e.v_chg)) { err = "Battery limits: very low, low and charging must go upwards"; return false; }
  }
  {
    GwLock l;
    if (_e[i].used && _e[i].analog && _e[i].gpio == p) e.ratio = _e[i].ratio;    // same wiring: keep what was learned
  }
  float meter = d["meter_v"] | 0.0f;
  if (meter > 0) {          // "my multimeter says 12.63": learn the divider from that
    float pin_v = Pins::readMv(p, 64) / 1000.0f;
    if (pin_v < 0.1f) { err = "There's no voltage on that pin. Check the wiring"; return false; }
    if (pin_v * 1000 > PIN_MAX_MV) { err = "The pin sees more than it can measure. Use a larger top resistor"; return false; }
    if (meter / pin_v < 0.95f || meter / pin_v > 40) { err = String("That doesn't fit: the pin sees ") + String(pin_v, 2) + " V. Check the wiring"; return false; }
    e.ratio = meter / pin_v;
  }
  return true;
}

bool Entities::apply(const char* body, size_t len, String& err) {
  if (!_e) { err = "out of memory"; return false; }
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }
  int i = d["i"] | -1;
  if (i == -1) {    // new: first free slot
    GwLock l;
    for (int k = 0; k < GW_ENTITIES; k++) if (!_e[k].used) { i = k; break; }
    if (i < 0) { err = "All 32 entities are in use"; return false; }
  }
  if (i < 0 || i >= GW_ENTITIES) { err = "no such entity"; return false; }

  Entity e;
  entDefaults(e);
  if (d["used"] | true) {
    char old_pin[9] = "";
    { GwLock l; if (_e[i].used) copyStr(old_pin, sizeof(old_pin), _e[i].pin); }
    e.used = 1;
    const char* type = d["type"] | "switch";
    if (!strcmp(type, "voltage")) {
      if (strcmp(d["source"] | "", "pin") != 0) { err = "Voltage is for a pin on this board"; return false; }
      e.analog = 1;
      type = "sensor";
    }
    int t = indexOf(TYPE_NAMES, ENT_TYPE_COUNT, type);
    if (t < 0) { err = "unknown type"; return false; }
    e.type = t;
    cleanText(e.keyword, sizeof(e.keyword), d["keyword"] | "");
    for (char* p = e.keyword; *p; p++) *p = tolower((unsigned char)*p);
    if (!wordOk(e.keyword)) { err = "Keyword: use letters, digits, - and _ (no spaces or dots)"; return false; }
    for (const char* r : RESERVED) if (strcmp(r, e.keyword) == 0) { err = String("\"") + e.keyword + "\" is already a console command"; return false; }
    int dup = find(e.keyword);
    if (dup >= 0 && dup != i) { err = String("Keyword \"") + e.keyword + "\" is already used"; return false; }
    cleanText(e.name, sizeof(e.name), d["name"] | "");
    if (!e.name[0]) copyStr(e.name, sizeof(e.name), e.keyword);
    cleanText(e.note, sizeof(e.note), d["note"] | "");
    utf8Trim(e.note, sizeof(e.note) - 1);
    cleanText(e.state_topic, sizeof(e.state_topic), d["state_topic"] | "");
    cleanText(e.json_key, sizeof(e.json_key), d["json_key"] | "");
    cleanText(e.cmd_topic, sizeof(e.cmd_topic), d["cmd_topic"] | "");
    if (strlen(d["state_topic"] | "") >= sizeof(e.state_topic) || strlen(d["cmd_topic"] | "") >= sizeof(e.cmd_topic)) { err = "Topics can be up to 95 characters"; return false; }
    cleanText(e.num_payload, sizeof(e.num_payload), d["num_payload"] | "");
    cleanText(e.units, sizeof(e.units), d["units"] | "");
    e.writable = (d["writable"] | false) && e.type != ENT_SENSOR;
    e.read_level = constrain((int)(d["read_level"] | (int)LEVEL_ANYONE), 0, LEVEL_COUNT - 1);
    e.write_level = constrain((int)(d["write_level"] | (int)LEVEL_LISTED), 0, LEVEL_COUNT - 1);
    e.people = d["people"] | 0xFFFF;
    e.guard = constrain((int)(d["guard"] | 0), 0, 2);
    int dec = d["decimals"] | -1;
    e.decimals = dec < 0 ? 255 : (dec > 6 ? 6 : dec);
    e.oled = d["oled"] | true;
    e.timeout_s = constrain((int)(d["timeout_s"] | 8), 2, 60);
    e.stale_min = constrain((int)(d["stale_min"] | 0), 0, 10080);
    e.num_min = d["num_min"] | 0.0f;
    e.num_max = d["num_max"] | 100.0f;
    int lt = indexOf(LPP_NAMES, MAP_TYPE_COUNT, d["lpp_type"] | "none");
    e.lpp_type = lt < 0 ? 0 : lt;
    int ch = d["lpp_channel"] | 0;
    if (e.lpp_type != MAP_NONE) {
      if (ch < 2 || ch > 255) { err = "Telemetry channel must be 2-255 (1 is the node itself)"; return false; }
      GwLock l;
      for (int k = 0; k < GW_ENTITIES; k++)
        if (k != i && _e[k].used && _e[k].lpp_type == e.lpp_type && _e[k].lpp_channel == ch) {
          err = String("Telemetry channel ") + ch + " already has a " + LPP_NAMES[e.lpp_type] + " (" + _e[k].keyword + ")"; return false;
        }
    }
    e.lpp_channel = constrain(ch, 0, 255);

    int n = 0;
    for (JsonObjectConst o : d["values"].as<JsonArrayConst>()) {
      if (n >= ENT_VALUES) break;
      EntityValue& v = e.values[n];
      cleanText(v.word, sizeof(v.word), o["word"] | "");
      if (!v.word[0]) continue;
      for (char* p = v.word; *p; p++) *p = tolower((unsigned char)*p);
      if (!wordOk(v.word)) { err = String("Value \"") + v.word + "\": use letters, digits, - and _"; return false; }
      for (int k = 0; k < n; k++) if (strcmp(e.values[k].word, v.word) == 0) { err = String("Value \"") + v.word + "\" is listed twice"; return false; }
      if (strlen(o["payload"] | "") >= sizeof(v.payload)) { err = "Payloads and replies can be up to 47 characters"; return false; }
      cleanText(v.payload, sizeof(v.payload), o["payload"] | "");
      cleanText(v.state, sizeof(v.state), o["state"] | "");
      v.guarded = o["guarded"] | false;
      const char* from = d["source"] | "mqtt";
      if (e.writable && !v.payload[0] && strcmp(from, "pin") != 0 && strcmp(from, "combo") != 0) { err = String("Value \"") + v.word + "\" needs a payload"; return false; }
      n++;
    }

    if (strcmp(d["source"] | "mqtt", "pin") == 0) {
      if (!applyPin(i, e, d, err)) return false;
      n = 0;
      for (int k = 0; k < ENT_VALUES; k++) if (e.values[k].word[0]) n++;
    } else if (strcmp(d["source"] | "mqtt", "ha") == 0) {
      if (!applyHa(e, err)) return false;
    } else if (strcmp(d["source"] | "mqtt", "combo") == 0) {
      if (!applyCombo(i, e, d, err)) return false;
    } else {
    if (!e.state_topic[0] && e.type == ENT_SENSOR) { err = "A sensor needs a state topic"; return false; }
    if (!e.writable && !e.state_topic[0]) { err = "Add a state topic, or allow control and add a command topic"; return false; }
    if (e.writable) {
      if (!e.cmd_topic[0]) { err = "Control needs a command topic"; return false; }
      if (strpbrk(e.cmd_topic, "+#")) { err = "The command topic can't contain + or #"; return false; }
      if (e.state_topic[0] && topicMatches(e.state_topic, e.cmd_topic)) {
        err = "Command and state topics must differ, or a command would confirm itself"; return false;
      }
      if (n == 0 && e.type != ENT_NUMBER) { err = "Control needs at least one value"; return false; }
      if (e.type == ENT_NUMBER && !(e.num_min < e.num_max)) { err = "Minimum must be below maximum"; return false; }
      if (e.num_payload[0] && !strstr(e.num_payload, "{value}")) { err = "The number payload needs {value} in it"; return false; }
    }
    }
    if (e.guard != GUARD_NONE && e.writable && n > 0 && e.type != ENT_NUMBER) {
      bool some = false;
      for (int k = 0; k < ENT_VALUES; k++) some |= e.values[k].word[0] && e.values[k].guarded;
      if (!some) { err = "Tick which values need the PIN or confirm step"; return false; }
    }
    if (e.guard == GUARD_PIN) {
      const char* p = d["pin"] | "";
      if (!p[0]) p = old_pin;    // blank = keep
      size_t pl = strlen(p);
      for (size_t k = 0; k < pl; k++) if (!isdigit((unsigned char)p[k])) pl = 0;
      if (pl < 4 || pl > 8) { err = "PIN must be 4 to 8 digits"; return false; }
      copyStr(e.pin, sizeof(e.pin), p);
    }
  }

  if (!stillFits(i, e, err)) return false;

  static Alert al[ALERTS_PER_ENTITY];              // only the web server gets here, one request at a time
  int al_n = 0;
  bool al_new = !e.used || d["alerts"].is<JsonArrayConst>();
  if (e.used && al_new && !alerts.parse(i, d["alerts"].as<JsonArrayConst>(), al, al_n, err)) return false;

  const bool is_new = e.used && !_e[i].used;       // only this task changes it
  // flash first, without the lock: the mesh loop must not wait for it
  if (!saveFile(i, e)) { err = "Couldn't save to flash"; return false; }
  {
    GwLock l;
    if (_e[i].used && _e[i].source == SRC_PIN && _e[i].pin_share) mqttc.forgetPin(i, _e[i].keyword);
    bool same_source = _e[i].used && e.used && _e[i].source == e.source && strcmp(_e[i].state_topic, e.state_topic) == 0 && strcmp(_e[i].json_key, e.json_key) == 0;
    _e[i] = e;
    if (!same_source) { memset(&_s[i], 0, sizeof(_s[i])); _ha_attr[i][0] = 0; _ha_special &= ~(1UL << i); }
    commands.cancelEntity(i);
    pins.configure(i, e);
  }
  if (al_new && !alerts.store(i, al, al_n)) { err = "Saved, but the alerts couldn't be"; return false; }
  if (is_new) toEnd(i);
  if (!e.used) botsForgetEntity(i);   // the slot may be reused: don't leave it exposed on a channel
  mqttc.resubscribe();
  ha.entitiesChanged();
  return true;
}
