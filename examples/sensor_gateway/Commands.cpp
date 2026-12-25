#include "Commands.h"
#include "Gateway.h"
#include "HomeAssistant.h"
#include "Mqtt.h"
#include "Pins.h"

#include <esp_random.h>

Commands commands;

#define CONFIRM_WINDOW_MS   60000UL
#define ALREADY_WAIT_MS     1500UL    // it was in that state already: give it this long to object
#define QUEUE_LIMIT_MS      3000UL    // not handed to the broker by then: give up, never send late
#define CHILD_WAIT_MS       5000UL    // Home Assistant took a part of a combined command but hasn't said "done"
#define BUTTON_TYPE(e)      ((e).type == ENT_BUTTON)

static bool linkUp(uint8_t source) { return source == SRC_HA ? ha.connected() : mqttc.connected(); }
static const char* notSent(uint8_t source) { return source == SRC_HA ? "NOT sent, Home Assistant is down" : "NOT sent, MQTT is down"; }

static uint32_t requesterId(const Requester& r) {
  if (r.src == SRC_CHANNEL) return 0x100 + r.bot;
  return r.has_key ? fnv1a(r.key, 32) : (uint32_t)r.src;
}

static void numText(float v, char* out, size_t sz) {   // 68, 68.5
  snprintf(out, sz, "%.2f", v);
  char* z = out + strlen(out) - 1;
  while (*z == '0') *z-- = 0;
  if (*z == '.') *z = 0;
  if (!strcmp(out, "-0")) copyStr(out, sz, "0");
}

static void valueWords(const Entity& e, char* out, size_t sz, const char* sep) {   // "on/off/60-80"
  out[0] = 0;
  size_t n = 0;
  for (int k = 0; k < ENT_VALUES && n < sz; k++)
    if (e.values[k].word[0]) n += snprintf(out + n, sz - n, "%s%s", n ? sep : "", e.values[k].word);
  if (e.type == ENT_NUMBER && n < sz) {
    char a[16], b[16];
    numText(e.num_min, a, sizeof(a));
    numText(e.num_max, b, sizeof(b));
    snprintf(out + n, sz - n, "%s%s-%s", n ? sep : "", a, b);
  }
}

/* ------------------------------------------------------------------ list */

void Commands::help(const Requester& r, int page, char* out, size_t sz) {
  size_t max = r.max_len < sz ? r.max_len : sz - 1;
  if (page < 1) page = 1;
  const size_t room = max > 24 ? max - 12 : max;     // keep space for " (list 2)"
  int pg = 1;
  size_t n = 0;
  bool any = false, more = false;
  out[0] = 0;
  Entity e;
  for (int pos = 0; pos < GW_ENTITIES + (r.ping ? 2 : 0); pos++) {
    const int i = pos < GW_ENTITIES ? entities.slotAt(pos) : pos;
    const char* extra = i == GW_ENTITIES ? "ping" : i > GW_ENTITIES ? "path" : nullptr;
    if (!extra && !entities.get(i, e)) continue;
    bool rd = extra || Entities::hasState(e) && mayRead(i, e.read_level, e.people, r);
    bool wr = !extra && e.writable && mayWrite(i, e.write_level, e.people, r);
    if (!rd && !wr) continue;
    any = true;
    char item[100], words[70];
    if (wr) { valueWords(e, words, sizeof(words), "/"); snprintf(item, sizeof(item), "%s.%s", e.keyword, words); }
    else copyStr(item, sizeof(item), extra ? extra : e.keyword);
    size_t il = strlen(item) + (n ? 2 : 6);
    if (n && n + il > room) {           // page full
      if (pg == page) { more = true; break; }
      pg++; n = 0; out[0] = 0; il = strlen(item) + 6;
    }
    n += snprintf(out + n, sz - n, "%s%s", n ? ", " : "Send: ", item);
    if (n >= sz) n = sz - 1;
  }
  if (!any) { copyStr(out, sz, "Nothing is available to you here"); return; }
  if (more) snprintf(out + n, sz - n, " (list %d)", page + 1);
  utf8Trim(out, max);
}

/* ------------------------------------------------------------------ requests */

CmdResult Commands::submit(const Requester& r, const ReplyTo& to, const char* text, char* reply, size_t sz) {
  reply[0] = 0;
  while (*text == ' ') text++;
  if (*text == '!' || *text == '/') text++;

  char buf[64];
  if (strlen(text) >= sizeof(buf)) return CMD_NOT_MINE;
  cleanText(buf, sizeof(buf), text);
  for (char* p = buf; *p; p++) *p = tolower((unsigned char)*p);

  char* arg = strchr(buf, ' ');
  if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = buf + strlen(buf);
  char* word = buf;

  bool is_list = !strcmp(word, "list") || !strcmp(word, "help");
  bool is_yes = !strcmp(word, "yes");
  bool digits = *arg != 0;
  for (char* p = arg; *p; p++) if (!isdigit((unsigned char)*p)) digits = false;
  if (*arg && !digits) return CMD_NOT_MINE;                       // "door is stuck" is just conversation
  if (is_yes && !*arg) return CMD_NOT_MINE;

  char* value = nullptr;
  int idx = -1;
  if (!is_list && !is_yes) {
    size_t wl = strlen(word);
    value = strchr(word, '.');
    if (value) *value++ = 0;                                      // first dot only: "thermostat.68.5"
    else if (wl && word[wl - 1] == '?') word[wl - 1] = 0;
    idx = entities.find(word);
    if (idx < 0) return CMD_NOT_MINE;
    if (!value && *arg) return CMD_NOT_MINE;
    if (value && !*value) return CMD_NOT_MINE;                    // "door." ends a sentence
  }

  bool first;
  if (!accessLog.rateOk(r, first)) {
    if (first) { accessLog.add(r, value ? text : word, LOG_LIMITED); copyStr(reply, sz, "Too many requests, wait a minute"); return CMD_REPLY; }
    return CMD_SILENT;
  }

  if (is_list) { help(r, *arg ? atoi(arg) : 1, reply, sz); return CMD_REPLY; }

  if (is_yes) {
    Pending p;
    bool found = false;
    {
      GwLock l;
      for (int i = 0; i < 4; i++) {
        Pending& q = _pend[i];
        if (q.used && millis() - q.at > CONFIRM_WINDOW_MS) q.used = false;
        if (q.used && q.key == requesterId(r) && q.code == atoi(arg)) { p = q; q.used = false; found = true; break; }
      }
    }
    if (!found) { copyStr(reply, sz, "Nothing to confirm (codes last 60 s)"); return r.src == SRC_CHANNEL ? CMD_SILENT : CMD_REPLY; }
    return set(r, to, p.ent, p.value, "", true, reply, sz);
  }

  if (value) return set(r, to, idx, value, arg, false, reply, sz);

  // read
  Entity e;
  if (!entities.get(idx, e)) return CMD_NOT_MINE;
  if (!mayRead(idx, e.read_level, e.people, r)) {
    if (r.src == SRC_CHANNEL) return CMD_SILENT;                  // not offered here: don't even say it exists
    snprintf(reply, sz, "%s: not allowed", e.name);
    return CMD_REPLY;
  }
  if (!Entities::hasState(e)) {
    char w[70];
    valueWords(e, w, sizeof(w), "/");
    snprintf(reply, sz, "%s has no state. Send %s.%s", e.name, e.keyword, w);
    return CMD_REPLY;
  }
  char st[64];
  entities.stateText(idx, st, sizeof(st), true);
  snprintf(reply, sz, "%s: %s", e.name, st);
  return CMD_REPLY;
}

CmdResult Commands::set(const Requester& r, const ReplyTo& to, int idx, const char* value, const char* pin, bool confirmed, char* reply, size_t sz) {
  Entity e;
  EntityState s;
  if (!entities.get(idx, e, &s)) { copyStr(reply, sz, "That's gone"); return CMD_REPLY; }
  char what[32];
  snprintf(what, sizeof(what), "%s.%s", e.keyword, value);        // the PIN never gets into the log

  if (!e.writable) {
    if (!mayRead(idx, e.read_level, e.people, r)) return CMD_SILENT;
    snprintf(reply, sz, "%s is read-only", e.name);
    return CMD_REPLY;
  }
  if (!mayWrite(idx, e.write_level, e.people, r)) {
    accessLog.add(r, what, LOG_DENIED);
    if (r.src == SRC_CHANNEL && !(r.exposed & (1UL << idx))) return CMD_SILENT;
    // say which setting is in the way, so it can be fixed
    const char* why = e.write_level == LEVEL_ADMIN ? ", admins only" : ", you're not on its People list";
    if (r.src == SRC_CHANNEL) {
      bool level = e.write_level != LEVEL_ANYONE;
      if (r.is_public) why = " on Public";
      else if (!r.can_control && level) why = " here. Needs \"Allow control\" on the bot and \"Anyone\" on the entity";
      else if (!r.can_control) why = " here. Needs \"Allow control\" on the bot";
      else why = " here. Needs \"Who can control it\" set to Anyone";
    }
    snprintf(reply, sz, "%s: not allowed%s", e.name, why);
    return CMD_REPLY;
  }
  bool over_mesh = !isLocal(r.src);
  if (over_mesh && gateway.defaultPassword()) {
    accessLog.add(r, what, LOG_DENIED);
    copyStr(reply, sz, "Control is off until the default admin password is changed");
    return CMD_REPLY;
  }

  const EntityValue* v = Entities::findValue(e, value);
  float num = 0;
  bool is_number = !v && e.type == ENT_NUMBER && parseNumber(value, num);
  if (!v && !(is_number && num >= e.num_min && num <= e.num_max)) {
    char w[90];
    valueWords(e, w, sizeof(w), ", ");
    snprintf(reply, sz, "%s: use %s", e.name, w);
    return CMD_REPLY;
  }

  AccessLog::Fresh fr = accessLog.checkFresh(r, what);
  if (fr != AccessLog::FRESH_OK) {
    accessLog.add(r, what, LOG_REPLAY);
    if (fr == AccessLog::FRESH_REPLAY) return CMD_SILENT;         // likely a recording played back: say nothing
    snprintf(reply, sz, "%s: refused, your device's clock and mine differ by over 10 min", e.name);
    return CMD_REPLY;
  }

  // PIN / confirm. The web page already asked, behind the admin password.
  bool guarded = e.guard != GUARD_NONE && (v ? v->guarded : true) && !isLocal(r.src);
  if (guarded && e.guard == GUARD_PIN) {
    uint32_t wait = accessLog.lockedFor(r);
    if (wait) {
      accessLog.add(r, what, LOG_LOCKED_OUT);
      char a[8];
      ageText(wait, a, sizeof(a));
      snprintf(reply, sz, "%s: too many wrong PINs, try in %s", e.name, a);
      return CMD_REPLY;
    }
    if (!pin[0]) { snprintf(reply, sz, "%s needs a PIN: %s.%s <PIN>", e.name, e.keyword, value); return CMD_REPLY; }
    bool ok = strcmp(pin, e.pin) == 0;
    accessLog.pinResult(r, ok);
    if (!ok) {
      accessLog.add(r, what, LOG_BAD_PIN);
      snprintf(reply, sz, "%s: wrong PIN", e.name);
      return CMD_REPLY;
    }
  } else if (guarded && !confirmed) {
    GwLock l;
    int slot = 0;
    for (int i = 0; i < 4; i++) {
      if (!_pend[i].used || millis() - _pend[i].at > CONFIRM_WINDOW_MS || _pend[i].key == requesterId(r)) { slot = i; break; }
      if (millis() - _pend[i].at > millis() - _pend[slot].at) slot = i;
    }
    Pending& p = _pend[slot];
    p.used = true;
    p.key = requesterId(r);
    p.ent = idx;
    copyStr(p.value, sizeof(p.value), value);
    p.code = 10 + esp_random() % 90;
    p.at = millis();
    accessLog.add(r, what, LOG_ASKED);
    snprintf(reply, sz, "%s: send \"yes %d\" within 60 s to %s", e.name, p.code, value);
    return CMD_REPLY;
  }

  if (e.source == SRC_COMBO) return startCombo(r, to, idx, e, *v, what, reply, sz) ? CMD_PENDING : CMD_REPLY;

  if (e.source == SRC_PIN) {       // right here, no network involved
    bool ok = pins.write(idx, value);
    accessLog.add(r, what, ok ? LOG_DONE : LOG_NOT_SENT);
    if (!ok) snprintf(reply, sz, "%s: didn't work, check its settings", e.name);
    else if (BUTTON_TYPE(e)) snprintf(reply, sz, "%s: pressed", e.name);
    else { char st[64]; entities.stateText(idx, st, sizeof(st)); snprintf(reply, sz, "%s: %s", e.name, st); }
    return CMD_REPLY;
  }

  if (!linkUp(e.source)) {
    accessLog.add(r, what, LOG_NOT_SENT);
    snprintf(reply, sz, "%s: %s", e.name, notSent(e.source));
    return CMD_REPLY;
  }

  GwLock l;
  int slot = -1;
  for (int i = 0; i < JOBS; i++) {
    if (_jobs[i].state == JOB_FREE) { if (slot < 0) slot = i; }
    else if (_jobs[i].state != JOB_DONE && _jobs[i].ent == idx) { snprintf(reply, sz, "%s: still busy with the last command", e.name); return CMD_REPLY; }
  }
  if (slot < 0) { copyStr(reply, sz, "Busy, try again"); return CMD_REPLY; }
  Job& j = _jobs[slot];
  memset(&j, 0, sizeof(j));
  j.ent = idx;
  j.timeout_s = e.timeout_s;
  j.source = e.source;
  j.has_state = Entities::hasState(e) && !BUTTON_TYPE(e);
  j.is_number = is_number;
  j.number = num;
  if (v) { j.value = *v; j.any_update = strcmp(v->state, "*") == 0; }
  copyStr(j.keyword, sizeof(j.keyword), e.keyword);
  if (is_number) {
    char n[20];
    numText(num, n, sizeof(n));
    const char* t = e.num_payload[0] ? strstr(e.num_payload, "{value}") : nullptr;
    if (t) snprintf(j.payload, sizeof(j.payload), "%.*s%s%s", (int)(t - e.num_payload), e.num_payload, n, t + 7);
    else copyStr(j.payload, sizeof(j.payload), n);
  } else copyStr(j.payload, sizeof(j.payload), v->payload);
  j.who = r;
  j.to = to;
  j.since = millis();
  j.log_id = accessLog.add(r, what, LOG_SENT);
  j.ticket = _next_ticket++;
  j.state = JOB_QUEUED;
  return CMD_PENDING;
}

/* ------------------------------------------------------------------ jobs */

void Commands::finish(Job& j, LogResult res, const char* text) {   // lock held
  if (j.state == JOB_DONE || j.state == JOB_FREE) return;
  copyStr(j.reply, sizeof(j.reply), text);
  j.state = JOB_DONE;
  j.result = res;
  if (!j.parent1) accessLog.update(j.log_id, res);
}

/* ------------------------------------------------------------------ combined entities */

Commands::Job* Commands::parentOf(const Job& j) {      // null = gone or replaced meanwhile
  Job& p = _jobs[j.parent1 - 1];
  return p.state == JOB_STEPS && p.ticket == j.parent_ticket ? &p : nullptr;
}

Commands::Job* Commands::freeJob() {
  for (Job& j : _jobs) if (j.state == JOB_FREE) { memset(&j, 0, sizeof(j)); j.ticket = _next_ticket++; return &j; }
  return nullptr;
}

// false = refused, reply says why
bool Commands::startCombo(const Requester& r, const ReplyTo& to, int idx, const Entity& e, const EntityValue& v, const char* what, char* reply, size_t sz) {
  const int k = &v - e.values;
  GwLock l;
  // everything it needs has to be reachable before the first part moves
  for (const ComboStep& s : e.steps[k]) {
    uint8_t source;
    EntityValue pv;
    char kw[16];
    if (!s.ent1) continue;
    if (!entities.command(s.ent1 - 1, s.word, source, pv, kw, sizeof(kw))) {
      accessLog.add(r, what, LOG_NOT_SENT);
      snprintf(reply, sz, "%s: NOT sent, check its settings", e.name);
      return false;
    }
    if (source != SRC_PIN && !linkUp(source)) {
      accessLog.add(r, what, LOG_NOT_SENT);
      snprintf(reply, sz, "%s: %s", e.name, notSent(source));
      return false;
    }
  }
  int free = 0;
  for (Job& j : _jobs) free += j.state == JOB_FREE;
  if (free < 2) { copyStr(reply, sz, "Busy, try again"); return false; }    // itself and one part at a time
  for (Job& j : _jobs) {
    if (j.ent != idx || !j.combo || j.state == JOB_FREE || j.state == JOB_DONE) continue;
    if (j.state == JOB_STEPS) { snprintf(reply, sz, "%s: still busy with the last command", e.name); return false; }
    char m[80];                             // only waiting to see it happen: the new command counts, so "stop" always works
    snprintf(m, sizeof(m), "\"%s\" replaced by \"%s\"", j.value.word, v.word);
    finish(j, LOG_UNCONFIRMED, m);
  }
  Job& j = *freeJob();
  j.combo = true;
  j.ent = idx;
  j.timeout_s = e.timeout_s;
  j.source = SRC_COMBO;
  j.value = v;
  j.no_wait = (e.no_wait & (1 << k)) || !Entities::hasState(e);
  j.any_update = !strcmp(v.state, "*");
  j.already = !j.no_wait && !j.any_update && entities.comboDone(idx, v, false);
  memcpy(j.steps, e.steps[k], sizeof(j.steps));
  copyStr(j.keyword, sizeof(j.keyword), e.keyword);
  j.updates = entities.stateUpdates(idx);
  j.who = r;
  j.to = to;
  j.since = millis();
  j.log_id = accessLog.add(r, what, LOG_SENT);
  j.state = JOB_STEPS;
  return true;
}

void Commands::comboOk(Job& j, LogResult res) {       // it worked: their words, or the state
  char st[64];
  bool known = entities.stateText(j.ent, st, sizeof(st));
  const char* t = j.value.payload;
  if (!t[0]) { finish(j, res, j.no_wait || !known ? "sent" : st); return; }
  char m[80];
  const char* p = strstr(t, "{state}");
  if (p) snprintf(m, sizeof(m), "%.*s%s%s", (int)(p - t), t, known ? st : "?", p + 7); else copyStr(m, sizeof(m), t);
  j.whole = true;
  finish(j, res, m);
}

void Commands::runCombo(Job& j) {      // called every loop while it's active, lock held
  if (j.state == JOB_STEPS) {
    for (Job& c : _jobs) if (c.state != JOB_FREE && c.parent1 && parentOf(c) == &j) {
      if (c.state != JOB_DONE) return;                 // this part is still on its way
      bool ok = c.result == LOG_SENT || c.result == LOG_CONFIRMED;
      if (!ok) {
        char m[80];
        snprintf(m, sizeof(m), j.step ? "only partly done, then: %s" : "%s", c.reply);
        finish(j, j.step ? LOG_UNCONFIRMED : (LogResult)c.result, m);
      }
      c.state = JOB_FREE;
      j.step++;
      if (!ok) return;
    }
    while (j.step < COMBO_STEPS && !j.steps[j.step].ent1) j.step++;
    if (j.step < COMBO_STEPS) {
      const ComboStep& s = j.steps[j.step];
      uint8_t source = SRC_PIN;
      EntityValue v;
      char kw[16];
      bool ok = entities.command(s.ent1 - 1, s.word, source, v, kw, sizeof(kw));
      if (ok && source == SRC_PIN && pins.write(s.ent1 - 1, s.word)) { j.step++; return; }
      if (!ok || source == SRC_PIN) { finish(j, j.step ? LOG_UNCONFIRMED : LOG_NOT_SENT, j.step ? "only partly done, check it" : "NOT sent, check its settings"); return; }
      Job* c = freeJob();
      if (!c) { if (millis() - j.since > QUEUE_LIMIT_MS) finish(j, j.step ? LOG_UNCONFIRMED : LOG_NOT_SENT, j.step ? "only partly done, check it" : "NOT sent, busy"); return; }
      c->ent = s.ent1 - 1;
      c->source = source;
      c->value = v;
      copyStr(c->keyword, sizeof(c->keyword), kw);
      copyStr(c->payload, sizeof(c->payload), v.payload);
      c->parent1 = &j - _jobs + 1;
      c->parent_ticket = j.ticket;
      c->since = millis();
      c->state = JOB_QUEUED;
      return;
    }
    // every part is sent
    if (j.no_wait) { comboOk(j, LOG_SENT); return; }
    j.since = millis();
    j.state = JOB_SENT;
  }
  if (j.state != JOB_SENT) return;
  bool fresh = entities.stateUpdates(j.ent) != j.updates, done = j.any_update ? fresh : entities.comboDone(j.ent, j.value, false);
  if (!done) j.already = false;                        // it moved away from the state we wanted
  uint32_t t = millis() - j.since;
  char st[64], m[80];
  if (done && (!j.already || fresh)) { comboOk(j, LOG_CONFIRMED); return; }
  bool down = !entities.stateLinkUp(j.ent);
  if (j.already && !down) {
    if (t <= ALREADY_WAIT_MS) return;
    entities.stateText(j.ent, st, sizeof(st));
    snprintf(m, sizeof(m), "sent, it already said %s", st);
    finish(j, LOG_SENT, m);
  } else if (down || t > (uint32_t)j.timeout_s * 1000UL) {      // no point waiting for a state that can't arrive
    bool known = entities.stateText(j.ent, st, sizeof(st), true);
    snprintf(m, sizeof(m), known ? "sent but NOT confirmed, still says %s" : "sent but NOT confirmed", st);
    finish(j, LOG_UNCONFIRMED, m);
  }
}

bool Commands::takePublish(uint8_t source, int& job, char* topic, size_t tsz, char* payload, size_t psz) {
  GwLock l;
  for (int i = 0; i < JOBS; i++) {
    Job& j = _jobs[i];
    if (j.state != JOB_QUEUED || j.source != source) continue;
    if (j.parent1 && !parentOf(j)) { j.state = JOB_FREE; continue; }
    Entity e;
    EntityState s;
    if (!entities.get(j.ent, e, &s) || strcmp(e.keyword, j.keyword) != 0) { finish(j, LOG_NOT_SENT, "not sent"); continue; }
    copyStr(topic, tsz, e.cmd_topic);
    copyStr(payload, psz, j.payload);
    j.already = j.has_state && !j.any_update && Entities::matches(e, s, j.is_number ? nullptr : &j.value, j.is_number, j.number);
    j.updates = s.updates;
    j.state = JOB_PUBLISHING;
    job = i;
    return true;
  }
  return false;
}

void Commands::published(int job, bool ok) {
  GwLock l;
  Job& j = _jobs[job];
  if (j.state != JOB_PUBLISHING) return;
  j.since = millis();
  if (!ok) finish(j, LOG_NOT_SENT, notSent(j.source));
  else if (j.parent1 && j.source == SRC_HA) j.state = JOB_SENT;      // accepted() or refused() follows
  else if (!j.has_state) finish(j, LOG_SENT, "sent");
  else j.state = JOB_SENT;
}

uint32_t Commands::ticket(int job) { GwLock l; return _jobs[job].ticket; }

void Commands::accepted(int job, uint32_t t) {
  GwLock l;
  Job& j = _jobs[job];
  if (j.parent1 && j.ticket == t && (j.state == JOB_SENT || j.state == JOB_PUBLISHING)) finish(j, LOG_SENT, "sent");
}

void Commands::refused(int job, uint32_t t, const char* why) {
  GwLock l;
  Job& j = _jobs[job];
  if (j.ticket != t || (j.state != JOB_SENT && j.state != JOB_PUBLISHING)) return;
  char m[80];
  snprintf(m, sizeof(m), "Home Assistant refused: %s", why);
  utf8Trim(m, sizeof(m) - 1);
  finish(j, LOG_REFUSED, m);
}

void Commands::onState(int ent, const Entity& e, const EntityState& s) {
  for (int i = 0; i < JOBS; i++) {
    Job& j = _jobs[i];
    if (j.state != JOB_SENT || j.ent != ent || j.combo || j.parent1) continue;
    if (j.any_update || Entities::matches(e, s, j.is_number ? nullptr : &j.value, j.is_number, j.number)) {
      char st[64];
      entities.stateText(ent, st, sizeof(st));
      finish(j, LOG_CONFIRMED, st);
    } else j.already = false;       // it moved away from the state we wanted
  }
}

void Commands::cancelEntity(int ent) {
  GwLock l;
  for (int i = 0; i < JOBS; i++) if (_jobs[i].ent == ent && _jobs[i].state != JOB_FREE)
    finish(_jobs[i], _jobs[i].state == JOB_SENT || _jobs[i].state == JOB_STEPS ? LOG_UNCONFIRMED : LOG_NOT_SENT, "settings changed, check it");
  for (int i = 0; i < 4; i++) if (_pend[i].ent == ent) _pend[i].used = false;
}

bool Commands::poll(Requester& r, ReplyTo& to, char* reply, size_t sz) {
  GwLock l;
  for (int i = 0; i < JOBS; i++) {
    Job& j = _jobs[i];
    if (j.state == JOB_FREE) continue;
    uint32_t t = millis() - j.since;
    if (j.state == JOB_QUEUED && t > QUEUE_LIMIT_MS) finish(j, LOG_NOT_SENT, notSent(j.source));
    if (j.combo) runCombo(j);
    if (j.parent1) {
      if (j.state == JOB_SENT && t > CHILD_WAIT_MS) finish(j, LOG_SENT, "sent");
      if (j.state == JOB_DONE && !parentOf(j)) j.state = JOB_FREE;
      continue;                                       // its parent does the talking
    }
    if (j.state == JOB_SENT && !j.combo) {
      char st[64];
      if (j.already && t > ALREADY_WAIT_MS) {
        entities.stateText(j.ent, st, sizeof(st));
        char m[80];
        snprintf(m, sizeof(m), "sent, it already said %s", st);   // nothing new came back, so don't claim it did
        finish(j, LOG_SENT, m);
      } else if (t > (uint32_t)j.timeout_s * 1000UL) {
        bool known = entities.stateText(j.ent, st, sizeof(st));
        char m[80];
        snprintf(m, sizeof(m), known ? "sent but NOT confirmed, still says %s" : "sent but NOT confirmed", st);
        finish(j, LOG_UNCONFIRMED, m);
      }
    }
    if (j.state != JOB_DONE) continue;
    Entity e;
    const char* name = entities.get(j.ent, e) ? e.name : j.keyword;
    if (j.whole) copyStr(reply, sz, j.reply); else snprintf(reply, sz, "%s: %s", name, j.reply);
    r = j.who;
    to = j.to;
    j.state = JOB_FREE;
    return true;
  }
  return false;
}
