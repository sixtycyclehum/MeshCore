#pragma once
//
// Home Assistant entities: what a mesh keyword maps to on MQTT, and its last known state.
// Each one is its own small file in SPIFFS ("/gwent00"...): 32 of them would not fit in NVS.
//

#include "Config.h"
#include "AccessLog.h"
#include <CayenneLPP.h>
#include <ArduinoJson.h>

#define ENT_VALUES  6

enum EntityType : uint8_t { ENT_SWITCH = 0, ENT_LOCK, ENT_SENSOR, ENT_NUMBER, ENT_COVER, ENT_BUTTON, ENT_TYPE_COUNT };
enum EntitySource : uint8_t { SRC_MQTT = 0, SRC_PIN, SRC_HA, SRC_COMBO };
enum GuardMode  : uint8_t { GUARD_NONE = 0, GUARD_PIN, GUARD_CONFIRM };

// LPP types an entity can be reported as in telemetry
enum LppMap : uint8_t {
  MAP_NONE = 0, MAP_TEMPERATURE, MAP_HUMIDITY, MAP_PRESSURE, MAP_VOLTAGE, MAP_CURRENT, MAP_POWER, MAP_ENERGY,
  MAP_PERCENTAGE, MAP_LUMINOSITY, MAP_ANALOG, MAP_GENERIC, MAP_DISTANCE, MAP_DIRECTION, MAP_CONCENTRATION, MAP_SWITCH,
  MAP_TYPE_COUNT
};

struct EntityValue {
  char    word[12];      // what people send: "on", "unlock"
  char    payload[48];   // what goes to the command topic: "ON", {"state":"ON"}
  char    state[24];     // what the state topic says when it worked; "*" = any update; blank = word or payload
  uint8_t guarded;       // needs the PIN / confirm step
};

enum BatteryType : uint8_t { BATT_NONE = 0, BATT_LEAD, BATT_LFP };

// Combined entities (SRC_COMBO) have no wiring: each word runs commands of other entities, and the state is
// another entity's. In EntityValue, `payload` is then the reply (blank = the state) and `state` what "done" looks like.
#define COMBO_STEPS  2
struct ComboStep {
  uint8_t ent1;          // entity slot + 1, 0 = none
  char    word[12];
};

struct Entity {
  uint8_t  used;
  uint8_t  type;          // EntityType
  uint8_t  writable;
  uint8_t  read_level;    // AccessLevel
  uint8_t  write_level;   // AccessLevel
  uint8_t  guard;         // GuardMode
  uint8_t  lpp_type;      // LppMap
  uint8_t  lpp_channel;
  uint8_t  decimals;      // 255 = as received
  uint8_t  oled;          // show on the screen
  uint8_t  timeout_s;     // wait this long for the state topic to confirm
  uint8_t  _pad;
  uint16_t people;        // which allow-listed people LEVEL_LISTED covers (bit per slot)
  uint16_t stale_min;     // flag the state as old after this long (0 = never)
  float    num_min, num_max;
  char     keyword[16];
  char     name[24];
  char     state_topic[96];
  char     json_key[48];  // dotted path; blank = the whole payload
  char     cmd_topic[96];
  char     num_payload[48];   // number commands: "{value}" is replaced; blank = just the number
  char     units[8];
  char     pin[9];
  EntityValue values[ENT_VALUES];
  // since 0.2.0: entities on a pin (see Pins.h)
  uint8_t  source;        // EntitySource
  uint8_t  gpio;
  uint8_t  pin_low;       // on = low: active-low relay boards, contacts wired to ground
  uint8_t  pin_boot;      // output at start-up: 0 off, 1 on, 2 as before
  uint8_t  pin_share;     // also on MQTT, with Home Assistant discovery
  uint8_t  _pad2;
  uint16_t auto_off_s;    // switch: turns itself off again (0 = never)
  uint16_t pulse_ms;      // button
  // since 0.3.0: combined entities. Zero has to mean "none": older files are shorter
  uint8_t   state_from;   // entity slot + 1 whose state this shows
  uint8_t   no_wait;      // bit per value: answer straight away instead of waiting for the state
  ComboStep steps[ENT_VALUES][COMBO_STEPS];
  // since 0.4.0. A pin that measures volts is a sensor with `analog` set
  uint8_t  analog;
  uint8_t  battery;       // BatteryType
  float    ratio;         // real volts per volt on the pin; 0 = the resistors in the guide (100k / 22k)
  float    v_vlow, v_low, v_chg;   // battery: "very low" under, "low" under, "charging" from (0 = usual for the type)
  char     note[80];      // the owner's own reminder: web page only, never sent
  // ---- append new fields below ----
};

struct EntityState {
  bool     valid;
  bool     is_num;
  float    num;
  uint32_t last_ms;
  uint32_t updates;
  char     text[32];
};

struct OledPage {
  char label[22];   // small, top line
  char big[22];     // large value
  char sub[22];     // small, bottom line
  uint8_t ent;      // which entity
};

class Entities {
public:
  void begin();

  // all of these take the lock themselves
  bool get(int i, Entity& e, EntityState* s = nullptr) const;
  bool number(int i, float& v) const;                         // false = no number, or not one to trust right now
  void nameOf(int i, char* out, size_t sz) const;
  // the owner's order, for the web page, the screen and "list". Slots never move: bots, alerts and combined
  // entities refer to them
  int  slotAt(int pos) const { return _order[pos]; }
  int  rankOf(int slot) const;
  bool setOrder(JsonArrayConst slots, String& err);
  int  find(const char* keyword) const;                       // -1 = none
  bool stateText(int i, char* out, size_t sz, bool with_age = false) const;
  void telemetry(const Requester* who, CayenneLPP& lpp) const;  // who == NULL: only what any guest may see
  int  oledPages(OledPage* pages, int max, bool with_buttons) const;
  // what holding PRG on this entity does: fills in the word ("off", "unlock", "press")
  enum Hold : uint8_t { HOLD_NOTHING, HOLD_OK, HOLD_CONFIRM, HOLD_PIN, HOLD_UNSURE };
  Hold holdAction(int i, char* word, size_t sz) const;
  String listJson() const;                                    // short: for the table and live state
  String entityJson(int i) const;                             // one, in full
  bool apply(const char* body, size_t len, String& err);      // add / change / delete one; takes effect at once
  void topics(int i, char* topic, size_t sz) const;         // what to subscribe to

  // Home Assistant sent a state: {"s": state, "a": {attributes}}, either may be missing
  void onHaState(const char* id, JsonObjectConst st);

  // a pin changed (or was set)
  void setLocal(int i, const char* text);
  void setVolts(int i, float v, bool over, bool share);

  // network task: an MQTT message arrived
  void onMessage(const char* topic, const char* payload, size_t len);

  // does entity i's current state match this value / number?
  static bool matches(const Entity& e, const EntityState& s, const EntityValue* v, bool is_number, float number);
  static const EntityValue* findValue(const Entity& e, const char* word);
  static const char* typeName(uint8_t t);
  static bool hasState(const Entity& e) {
    return e.source == SRC_MQTT ? e.state_topic[0] != 0 : e.source == SRC_COMBO ? e.state_from != 0 : e.type != ENT_BUTTON;
  }
  // combined entity i: does the state it shows say value v is done?
  bool comboDone(int i, const EntityValue& v, bool no_wait) const;
  bool stateLinkUp(int i) const;
  uint32_t stateUpdates(int i) const;
  // one command of entity i, without copying the whole entity (1 KB) onto the mesh loop's stack
  bool command(int i, const char* word, uint8_t& source, EntityValue& v, char* keyword, size_t sz) const;

private:
  Entity*     _e = nullptr;     // heap, so it isn't in every build's static RAM
  EntityState _s[GW_ENTITIES];
  void format(int i, char* out, size_t sz, bool with_age) const;
  bool applyHa(Entity& e, String& err);
  bool applyCombo(int i, Entity& e, JsonDocument& d, String& err);
  bool stillFits(int i, const Entity& e, String& err) const;   // combined entities that use i can still do so
  uint8_t _order[GW_ENTITIES];
  void loadOrder();
  bool toEnd(int slot);
  int  stateSlot(int i) const { return _e[i].source == SRC_COMBO && _e[i].state_from ? _e[i].state_from - 1 : i; }
  void setState(int i, const char* text);
  char        _ha_attr[GW_ENTITIES][16];     // last attribute value, for when only the state changes
  uint32_t    _ha_special = 0;               // entities showing "off" / "unavailable" instead of their attribute
  bool applyPin(int i, Entity& e, JsonDocument& d, String& err);
};

extern Entities entities;

bool topicMatches(const char* filter, const char* topic);
bool parseNumber(const char* s, float& out);        // the whole string must be a number
