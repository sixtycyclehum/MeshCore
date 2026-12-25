#pragma once
//
// Messages the gateway sends by itself when a number goes above or below a limit: to a channel bot's
// channel, or to someone on the People list by DM. Several per entity, each with its own text and repeats.
//

#include "Config.h"
#include <ArduinoJson.h>

#define GW_ALERTS         24     // in total
#define ALERTS_PER_ENTITY 6

struct Alert {
  uint8_t  used;
  uint8_t  ent;            // entity slot
  uint8_t  above;          // 0 = below the limit, 1 = above it
  uint8_t  person;         // 0 = to a bot's channel, 1 = to a person
  uint8_t  to;             // bot or people slot; 255 = whoever it was is gone
  uint8_t  tell_back;      // also say when it's back to normal
  uint16_t hold_s;         // must last this long first
  uint16_t every_min;      // between repeats
  uint16_t repeats;        // after the first message
  float    limit;
  float    margin;         // has to come back this far past the limit before it counts as normal
  char     text[80];       // blank = "Battery: 11.9 V, LOW (below 12.1)"
  // ---- append new fields below, and keep zero meaning "as before" ----
};

struct AlertMessage {
  uint8_t person, to;
  uint8_t key[32];         // person
  char    text[160];
  uint32_t log_id;
};

class Alerts {
public:
  void begin();
  void loop();                                              // mesh loop
  bool next(AlertMessage& m);                               // one to send, oldest first

  // from the web page
  void toJson(int ent, JsonArray out);
  bool parse(int ent, JsonArrayConst in, Alert* list, int& n, String& err);   // checks only
  bool store(int ent, const Alert* list, int n);            // replaces that entity's alerts
  bool test(int ent, int n, String& err);
  void personGone(int slot);

private:
  struct Live { bool on; uint16_t sent; uint32_t since, last; };   // since: the limit was crossed / it came back
  struct Saved { uint32_t on; uint16_t sent[GW_ALERTS]; };
  Alert _a[GW_ALERTS];
  Live  _l[GW_ALERTS];
  uint8_t  _out[12];       // queue of alert slots; bit 7 = "back to normal", bit 6 = test
  uint8_t  _out_n = 0;
  uint32_t _next = 0;
  bool save();
  bool saveCopy(const Alert* c);
  bool check(uint32_t now);
  bool replace(int ent, const Alert* list, int n);
  void saveLive();
  void queue(int slot, uint8_t flags);
  void compose(const Alert& a, uint8_t flags, char* out, size_t sz);
};

extern Alerts alerts;
