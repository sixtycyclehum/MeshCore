#include "Pins.h"
#include "Mqtt.h"

Pins pins;

#define DEBOUNCE_MS  50
#define VOLT_READ_MS 1000
#define VOLT_SET_MS  5000
#define VOLT_RATIO   (122.0f / 22.0f)     // 100k over 22k

static uint32_t last_on = 0;     // bit per entity, for "same as before the restart"

bool Pins::allowed(int pin) {
  static const uint8_t OK[] = PIN_CHOICES;
  for (uint8_t p : OK) if (p == pin) return true;
  return false;
}

float Pins::readMv(int pin, int samples) {
  uint32_t sum = 0;
  for (int k = 0; k < samples; k++) sum += analogReadMilliVolts(pin);
  return (float)sum / samples;
}

void Pins::begin() {
  memset(_p, 0, sizeof(_p));
  nvsOverlay("pins", &last_on, sizeof(last_on));
  Entity e;
  for (int i = 0; i < GW_ENTITIES; i++) if (entities.get(i, e)) configure(i, e);
}

void Pins::saveLast() {
  uint32_t m = 0;
  for (int i = 0; i < GW_ENTITIES; i++) if (_p[i].active && _p[i].type == ENT_SWITCH && _p[i].boot == 2 && _p[i].on) m |= 1UL << i;
  if (m == last_on) return;
  last_on = m;
  nvsSave("pins", &last_on, sizeof(last_on));
}

void Pins::drive(int i, bool on) {     // lock held
  Slot& s = _p[i];
  digitalWrite(s.pin, on != (bool)s.low ? HIGH : LOW);
  s.on = on;
  s.on_at = millis();
  if (s.type == ENT_SWITCH) entities.setLocal(i, on ? "on" : "off");
}

void Pins::configure(int i, const Entity& e) {
  GwLock l;
  Slot& s = _p[i];
  bool want = e.used && e.source == SRC_PIN && allowed(e.gpio);
  bool same = want && s.active && s.pin == e.gpio && s.type == e.type && s.low == e.pin_low && s.analog == (bool)e.analog;
  if (s.active && !same) pinMode(s.pin, INPUT);        // let go of the old one
  if (!want) { s.active = false; return; }
  bool was_on = s.on;
  s.active = true;
  s.type = e.type;
  s.pin = e.gpio;
  s.low = e.pin_low;
  s.boot = e.pin_boot;
  s.auto_off_s = e.auto_off_s;
  s.pulse_ms = e.pulse_ms;
  s.analog = e.analog;
  if (s.analog) {
    s.ratio = e.ratio > 0 ? e.ratio : VOLT_RATIO;
    if (!same) pinMode(s.pin, INPUT);
    readMv(s.pin, 1);                       // the first one switches the pin over; let the capacitor settle
    if (!same) delay(10);
    s.mv = readMv(s.pin, 16);
    s.on = false;
    s.read_at = s.set_at = s.shared_at = millis();
    s.shared = s.mv * s.ratio / 1000;
    entities.setVolts(i, s.shared, s.mv > PIN_MAX_MV, true);
    return;
  }
  if (e.type == ENT_SENSOR) {
    if (!same) pinMode(s.pin, s.low ? INPUT_PULLUP : INPUT_PULLDOWN);
    if (!same) delay(1);
    s.on = s.raw = (digitalRead(s.pin) == HIGH) != (bool)s.low;
    entities.setLocal(i, s.on ? "on" : "off");
    return;
  }
  bool on = same ? was_on : e.type == ENT_SWITCH && (s.boot == 1 || (s.boot == 2 && (last_on & (1UL << i))));
  if (!same) {
    digitalWrite(s.pin, on != (bool)s.low ? HIGH : LOW);   // level first, then output: no blip
    pinMode(s.pin, OUTPUT);
    drive(i, on);
  } else if (e.type == ENT_SWITCH) entities.setLocal(i, on ? "on" : "off");
}

bool Pins::write(int i, const char* word) {
  GwLock l;
  if (i < 0 || i >= GW_ENTITIES || !_p[i].active) return false;
  Slot& s = _p[i];
  bool on = strcasecmp(word, "on") == 0;
  if (s.type == ENT_BUTTON && strcasecmp(word, "press") == 0) { drive(i, true); return true; }
  if (s.type != ENT_SWITCH || (!on && strcasecmp(word, "off") != 0)) return false;
  drive(i, on);
  saveLast();
  return true;
}

void Pins::fromMqtt(int i, const char* payload) { write(i, payload); }

void Pins::loop() {
  uint32_t now = millis();
  GwLock l;
  for (int i = 0; i < GW_ENTITIES; i++) {
    Slot& s = _p[i];
    if (!s.active) continue;
    if (s.analog) {
      if (now - s.read_at < VOLT_READ_MS) continue;
      s.read_at = now;
      s.mv += (readMv(s.pin, 16) - s.mv) / 4;               // smooth: a pump starting shouldn't read as a dead battery
      if (now - s.set_at < VOLT_SET_MS) continue;
      s.set_at = now;
      float v = s.mv * s.ratio / 1000;
      bool share = fabsf(v - s.shared) >= 0.05f || now - s.shared_at >= 300000UL;
      if (share) { s.shared = v; s.shared_at = now; }
      entities.setVolts(i, v, s.mv > PIN_MAX_MV, share);
      continue;
    }
    if (s.type == ENT_SENSOR) {
      bool r = (digitalRead(s.pin) == HIGH) != (bool)s.low;
      if (r != s.raw) { s.raw = r; s.raw_at = now; }
      else if (r != s.on && now - s.raw_at >= DEBOUNCE_MS) { s.on = r; entities.setLocal(i, r ? "on" : "off"); }
    } else if (s.on) {
      if (s.type == ENT_BUTTON ? now - s.on_at >= s.pulse_ms : s.auto_off_s && now - s.on_at >= s.auto_off_s * 1000UL) { drive(i, false); saveLast(); }
    }
  }
}
