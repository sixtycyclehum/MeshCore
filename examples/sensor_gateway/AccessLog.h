#pragma once
//
// Who may do what, and a record of who did.
//
// Channel messages carry no proof of who sent them: the name is just text, and anyone with the
// channel key can write anything. So on a channel only LEVEL_ANYONE applies. Guests, listed keys and
// admins are recognised by DM / Command Line, where MeshCore has verified the sender's key.
//

#include "Config.h"

enum AccessLevel : uint8_t {
  LEVEL_ANYONE = 0,   // anyone on a bot channel that exposes the entity, or logged in
  LEVEL_GUEST,        // logged in with the guest or admin password
  LEVEL_LISTED,       // allow-listed public keys, and admins
  LEVEL_ADMIN,
  LEVEL_COUNT
};

enum Source : uint8_t { SRC_CHANNEL = 0, SRC_DM, SRC_CLI, SRC_WEB, SRC_SERIAL, SRC_BUTTON, SRC_ALERT };
inline bool isLocal(Source s) { return s >= SRC_WEB; }   // past the admin password, or holding the board

struct Requester {
  Source   src;
  bool     admin;
  bool     has_key;
  uint8_t  key[32];
  int8_t   bot;             // which bot heard it (channel only)
  char     channel[32];
  char     name[32];        // as claimed (channel), else blank
  uint32_t timestamp;       // the sender's clock
  uint32_t exposed;         // channel: entities this bot offers
  bool     is_public;       // channel: the Public one, never controls anything
  bool     ping;            // channel: also answers ping and path
  bool     can_control;     // channel: bot may send commands
  uint16_t max_len;         // longest reply that fits
};

struct Person {
  uint8_t used;
  char    name[24];
  uint8_t key[32];
};

enum LogResult : uint8_t {
  LOG_SENT = 0, LOG_CONFIRMED, LOG_UNCONFIRMED, LOG_NOT_SENT, LOG_DENIED, LOG_BAD_PIN, LOG_LOCKED_OUT, LOG_ASKED, LOG_REPLAY, LOG_LIMITED, LOG_DONE, LOG_REFUSED
};

struct LogEntry {
  uint32_t id;
  uint32_t epoch;           // 0 = clock wasn't set
  uint8_t  src;
  uint8_t  result;
  char     who[38];
  char     what[32];        // never contains the PIN
};

bool accessAllowed(uint8_t level, uint16_t people_mask, const Requester& r);
bool mayRead(int idx, uint8_t level, uint16_t people, const Requester& r);
bool mayWrite(int idx, uint8_t level, uint16_t people, const Requester& r);

class AccessLog {
public:
  void begin();

  // ---- allow list ----
  int    personIndex(const uint8_t* key) const;     // -1 = not listed
  bool   person(int slot, uint8_t* key, char* name, size_t sz) const;   // false = empty slot
  String peopleJson() const;
  bool   peopleApply(const char* body, size_t len, String& err);

  // ---- limits (all keyed by sender key, or by bot for channels) ----
  bool   rateOk(const Requester& r, bool& first_refusal);
  uint32_t lockedFor(const Requester& r);           // seconds left after too many wrong PINs
  void   pinResult(const Requester& r, bool ok);

  // ---- replay guard: each signed-off command message works once, and only while it's fresh ----
  enum Fresh { FRESH_OK, FRESH_REPLAY, FRESH_BAD_CLOCK };
  Fresh  checkFresh(const Requester& r, const char* text);

  // ---- log ----
  uint32_t add(const Requester& r, const char* what, LogResult res);   // returns an id
  void   update(uint32_t id, LogResult res);
  String logJson() const;
  bool   last(LogEntry& e) const;
  static const char* resultName(uint8_t r);

private:
  static uint32_t senderKey(const Requester& r);
  struct Limit { uint32_t key; uint32_t window_ms; uint32_t locked_until; uint32_t locked_at; uint8_t count; uint8_t bad; uint8_t lockouts; bool used; };
  Limit  _lim[GW_BOTS + 34];
  Limit& limit(const Requester& r);
  struct Seen { uint32_t hash; uint32_t ts; };
  Seen     _seen[64];
  uint8_t  _seen_next;
  uint32_t _floor;          // nothing at or before this sender time is accepted
  uint32_t _high;           // newest accepted, kept in NVS so a reboot doesn't reopen old messages
  Person   _people[GW_PEOPLE];
};

extern AccessLog accessLog;
