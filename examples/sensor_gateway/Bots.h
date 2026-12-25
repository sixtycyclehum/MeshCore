#pragma once
//
// Channel bots: which channels the node listens on, what each one offers, and status templates.
// The radio side (keys, sending) is in main.cpp.
//

#include "Config.h"
#include "AccessLog.h"

struct Bot {
  uint8_t  enabled;
  uint8_t  scope_mode;         // 0 = same region as the request, 1 = node default, 2 = region, 3 = none
  uint8_t  region_only;        // ignore requests that weren't sent in a region
  uint8_t  can_control;        // may send commands, not just read
  uint16_t cooldown_s;         // between status / list replies
  uint16_t _pad;
  uint32_t entities;           // which ones this channel can see (bit per slot)
  char     channel[32];        // "#hashtag", "Public", or any name when a key is given
  char     key_hex[33];        // 32 hex chars for a private channel
  char     trigger[16];        // word that gets the status template; blank = none
  char     region[32];
  char     tmpl[GW_TEMPLATE_LEN];
  char     note[80];           // since 0.4.0: the owner's own reminder, web page only
  uint8_t  ping;               // answers "ping" and "path"
  // ---- append new fields below ----
};

void   botsBegin();
bool   botGet(int i, Bot& b);                    // copy; false if not enabled
String botsJson();
bool   botApply(const char* body, size_t len, String& err);
void   botsForgetEntity(int ent);
bool   botIsPublic(const Bot& b);                // by name or by key
bool   botsOnPublic();                           // is any enabled bot there?
bool   botEnable(int i, bool on);                // "bot 1 off" from the Command Line
uint32_t botsVersion();                          // changes when channel keys need re-deriving

// "Shop {shoplights}, door {door}" -> text. Entities outside `allowed`, or not readable by anyone, show as "-".
void   renderTemplate(const char* tmpl, uint32_t allowed, char* out, size_t sz);
