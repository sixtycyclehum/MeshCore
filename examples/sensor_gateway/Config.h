#pragma once
//
// Settings and shared helpers for the sensor gateway.
//
// Three tasks touch this data: the mesh loop (core 1), the network task (core 0) and the
// web server's task. Everything shared is guarded by one recursive lock: use `GwLock l;`
// for a scope, keep that scope short, and never do network or flash I/O the mesh loop
// could end up waiting on for long.
//

#include <Arduino.h>

// The gateway's own version (MeshCore's is FIRMWARE_VERSION). Bump for every release.
#define GATEWAY_VERSION    "0.2.0-dev"

#define GW_NVS             "mqttgw"   // NVS namespace
#define GW_CONFIG_VERSION  1
#define GW_ENTITIES        32
#define GW_BOTS            8
#define GW_PEOPLE          16         // allow-listed public keys
#define GW_TEMPLATE_LEN    160
#define GW_CLOCK_VALID     1766000000UL   // later than MeshCore's power-on default, so the clock has really been set

struct GatewayConfig {
  uint16_t version;
  // Wi-Fi + time
  char     wifi_ssid[33];
  char     wifi_pass[65];
  char     tz[48];             // POSIX TZ string
  char     ntp1[64];
  char     ntp2[64];
  // MQTT
  uint8_t  mqtt_enabled;
  uint8_t  discovery;          // announce this node to Home Assistant
  uint16_t mqtt_port;
  char     mqtt_host[64];
  char     mqtt_user[33];
  char     mqtt_pass[65];
  char     mqtt_client_id[33];
  char     base_topic[48];     // this node's own topics live under here
  char     disc_prefix[24];
  // mesh commands
  uint8_t  dm_enabled;         // answer DMs from logged-in people
  uint8_t  rate_per_min;       // commands per sender (or channel) per minute
  // OLED
  uint8_t  oled_info_s;        // seconds on the Wi-Fi / IP / radio page after waking
  uint8_t  oled_page_s;        // seconds per entity page
  uint8_t  oled_scroll_min;    // minutes of cycling before blanking (0 = never blank)
  uint8_t  oled_dim;           // contrast while cycling, 1-255 (full brightness is 207)
  // since 0.2.0: Home Assistant without MQTT
  uint8_t  ha_enabled;
  uint8_t  _pad;
  uint16_t ha_port;
  char     ha_host[64];
  char     ha_token[256];
  uint8_t  oled_control;       // holding PRG on an entity's page switches it
  // ---- append new fields below; saved settings are laid over the defaults ----
};

extern GatewayConfig gw_cfg;

void gwLockInit();
class GwLock {
public:
  GwLock();
  ~GwLock();
private:
  GwLock(const GwLock&);
  GwLock& operator=(const GwLock&);
};

void   configLoad();
bool   configSave();
String configJson();
bool   configApply(const char* body, size_t len, String& err);   // validates + saves; caller restarts

bool   haAddress(const char* s, GatewayConfig& c, String& err);

// load `sz` bytes saved under `key`, over whatever defaults are already in `dest`
bool   nvsOverlay(const char* key, void* dest, size_t sz);
bool   nvsSave(const char* key, const void* src, size_t sz);

void     macTail(uint8_t& a, uint8_t& b);
void     copyStr(char* dest, size_t sz, const char* src);         // cuts on a UTF-8 boundary
void     utf8Trim(char* s, size_t max_bytes);
bool     isHex(const char* s, size_t len);
void     cleanText(char* dst, size_t sz, const char* src);        // drops control characters, trims the end
uint32_t fnv1a(const void* data, size_t len, uint32_t h = 2166136261u);
uint32_t clockNow();                                              // epoch seconds, 0 if the clock was never set
void     ageText(uint32_t secs, char* out, size_t sz);            // "45s", "12m", "3h", "2d"
