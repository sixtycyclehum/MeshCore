#include "Bots.h"
#include "Entities.h"
#include "Gateway.h"
#include "HomeAssistant.h"
#include "Mqtt.h"

#include <ArduinoJson.h>
#include <time.h>

static Bot bots[GW_BOTS];
static volatile uint32_t bots_version = 1;

static void botKey(int i, char* k, size_t sz) { snprintf(k, sz, "bot%d", i); }

static void botDefaults(Bot& b) {
  memset(&b, 0, sizeof(b));
  b.cooldown_s = 10;
}

// A hashtag channel's key is made from its name, and the apps only use lower case: "#Home" would be a
// different channel that nobody else can join.
static void fixHashtag(Bot& b) {
  if (b.channel[0] == '#' && !b.key_hex[0]) for (char* p = b.channel; *p; p++) *p = tolower((unsigned char)*p);
}

bool botEnable(int i, bool on) {
  Bot b;
  { GwLock l; b = bots[i]; }
  if (!b.channel[0]) return false;
  b.enabled = on;
  char k[8];
  botKey(i, k, sizeof(k));
  if (!nvsSave(k, &b, sizeof(b))) return false;
  GwLock l;
  bots[i] = b;
  bots_version++;
  return true;
}

void botsBegin() {
  for (int i = 0; i < GW_BOTS; i++) {
    char k[8];
    botKey(i, k, sizeof(k));
    botDefaults(bots[i]);
    nvsOverlay(k, &bots[i], sizeof(Bot));
    fixHashtag(bots[i]);
  }
}

bool botGet(int i, Bot& b) {
  if (i < 0 || i >= GW_BOTS) return false;
  GwLock l;
  if (!bots[i].enabled) return false;
  b = bots[i];
  return true;
}

uint32_t botsVersion() { return bots_version; }

void botsForgetEntity(int ent) {
  for (int i = 0; i < GW_BOTS; i++) {
    Bot b;
    {
      GwLock l;
      if (!(bots[i].entities & (1UL << ent))) continue;
      bots[i].entities &= ~(1UL << ent);
      b = bots[i];
    }
    char k[8];
    botKey(i, k, sizeof(k));
    nvsSave(k, &b, sizeof(b));
  }
}

String botsJson() {
  JsonDocument d;
  JsonArray a = d["bots"].to<JsonArray>();
  for (int i = 0; i < GW_BOTS; i++) {
    Bot b;
    { GwLock l; b = bots[i]; }
    JsonObject o = a.add<JsonObject>();
    o["enabled"] = (bool)b.enabled;
    o["channel"] = String(b.channel);
    o["key_hex"] = String(b.key_hex);
    o["trigger"] = String(b.trigger);
    o["tmpl"] = String(b.tmpl);
    o["note"] = String(b.note);
    o["ping"] = (bool)b.ping;
    o["scope_mode"] = b.scope_mode;
    o["region"] = String(b.region);
    o["region_only"] = (bool)b.region_only;
    o["can_control"] = (bool)b.can_control;
    o["cooldown_s"] = b.cooldown_s;
    o["entities"] = b.entities;
  }
  String out;
  serializeJson(d, out);
  return out;
}

bool botIsPublic(const Bot& b) {     // 8b33... is the Public key: pasting it under another name is still Public
  return b.key_hex[0] ? strcasecmp(b.key_hex, "8b3387e9c5cdea6ac9e5edbaa115cd72") == 0 : strcasecmp(b.channel, "public") == 0;
}

bool botsOnPublic() {
  GwLock l;
  for (const Bot& b : bots) if (b.enabled && botIsPublic(b)) return true;
  return false;
}

bool botApply(const char* body, size_t len, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }
  int i = d["i"] | -1;
  if (i < 0 || i >= GW_BOTS) { err = "no such bot"; return false; }
  Bot b;
  botDefaults(b);
  b.enabled = d["enabled"] | false;
  cleanText(b.channel, sizeof(b.channel), d["channel"] | "");
  const char* k = d["key_hex"] | "";
  if (k[0] && !isHex(k, 32)) { err = "Channel key must be 32 hex characters (or blank)"; return false; }
  copyStr(b.key_hex, sizeof(b.key_hex), k);
  fixHashtag(b);
  b.ping = d["ping"] | false;
  cleanText(b.trigger, sizeof(b.trigger), d["trigger"] | "");
  if (strchr(b.trigger, ' ')) { err = "The status word must be a single word"; return false; }
  if (b.trigger[0] && entities.find(b.trigger) >= 0) { err = String("\"") + b.trigger + "\" is already an entity keyword"; return false; }
  if (b.ping && (!strcasecmp(b.trigger, "ping") || !strcasecmp(b.trigger, "path"))) { err = String("\"") + b.trigger + "\" is already answered by ping and path"; return false; }
  if (strlen(d["tmpl"] | "") >= sizeof(b.tmpl)) { err = "The template can be up to 159 characters"; return false; }
  copyStr(b.tmpl, sizeof(b.tmpl), d["tmpl"] | "");
  cleanText(b.note, sizeof(b.note), d["note"] | "");
  utf8Trim(b.note, sizeof(b.note) - 1);
  b.scope_mode = constrain((int)(d["scope_mode"] | 0), 0, 3);
  cleanText(b.region, sizeof(b.region), d["region"] | "");
  b.region_only = d["region_only"] | false;
  b.can_control = d["can_control"] | false;
  b.cooldown_s = constrain((int)(d["cooldown_s"] | 10), 0, 3600);
  b.entities = d["entities"] | 0u;
  if (b.enabled) {
    bool is_public = strcasecmp(b.channel, "public") == 0;
    if (!b.channel[0]) { err = "The bot needs a channel"; return false; }
    if (!b.key_hex[0] && b.channel[0] != '#' && !is_public) { err = "Use a #hashtag, or paste the channel's private key"; return false; }
    if (botIsPublic(b) && !(d["public_ok"] | false)) { err = "This is the Public channel. Please use a private or #hashtag channel instead"; return false; }
    if (b.can_control && botIsPublic(b)) {
      err = "Control can't be turned on for the Public channel: everyone has its key"; return false;
    }
    if (b.scope_mode == 2 && !b.region[0]) { err = "Pick a region name"; return false; }
    if (b.trigger[0] && !b.tmpl[0]) { err = "The status word needs a reply template"; return false; }
  }
  char key[8];
  botKey(i, key, sizeof(key));
  if (!nvsSave(key, &b, sizeof(b))) { err = "Couldn't save to flash"; return false; }
  GwLock l;
  bots[i] = b;
  bots_version++;
  return true;
}

void renderTemplate(const char* tmpl, uint32_t allowed, char* out, size_t sz) {
  size_t o = 0;
  out[0] = 0;
  auto put = [&](const char* s) { while (*s && o + 1 < sz) out[o++] = *s++; out[o] = 0; };

  for (const char* p = tmpl; *p && o + 1 < sz; ) {
    const char* e = *p == '{' ? strchr(p, '}') : nullptr;
    if (!e || e - p > 16) { out[o++] = *p++; out[o] = 0; continue; }
    char tok[17], v[64];
    size_t tl = e - p - 1;
    memcpy(tok, p + 1, tl);
    tok[tl] = 0;
    p = e + 1;

    int idx;
    if (!strcmp(tok, "node")) put(gateway.nodeName());
    else if (!strcmp(tok, "time")) {
      time_t now = clockNow();
      if (now) { struct tm t; localtime_r(&now, &t); strftime(v, sizeof(v), "%l:%M %p", &t); put(v[0] == ' ' ? v + 1 : v); }
      else put("--:--");
    }
    else if (!strcmp(tok, "ha")) put(ha.connected() ? "up" : "down");
    else if (!strcmp(tok, "mqtt")) put(mqttc.connected() ? "up" : "down");
    else if ((idx = entities.find(tok)) >= 0) {
      Entity ent;
      if (!(allowed & (1UL << idx)) || !entities.get(idx, ent) || ent.read_level != LEVEL_ANYONE) put("-");
      else { entities.stateText(idx, v, sizeof(v), true); put(v); }
    }
    else { put("{"); put(tok); put("}"); }
  }
  utf8Trim(out, sz - 1);
}
