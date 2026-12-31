#pragma once
//
// Tempest + MQTT -> MeshCore telemetry gateway
//
// Runs Wi-Fi, the Tempest UDP listener, the MQTT client and the web UI in a
// FreeRTOS task on core 0, so the mesh loop on core 1 is never blocked by
// network I/O. The latest readings are cached under a mutex and copied into
// the Cayenne LPP telemetry reply whenever someone on the mesh asks.
//

#include <Arduino.h>
#include <CayenneLPP.h>

// Tempest gateway's own version (MeshCore's is FIRMWARE_VERSION). Bump for every release.
#define GATEWAY_VERSION    "1.5.0"

#define GW_MAX_MQTT_MAPS   8
#define GW_BOTS            4    // channel bots
#define GW_TEMPLATE_LEN    160
#define GW_CLI_SLOTS       12   // queued CLI commands from the web page

class NodePrefs;
#define GW_CONFIG_VERSION  1

// how wind speed / rain are reported over LPP (as 0.01-resolution analog values)
enum WindUnits : uint8_t { WIND_MPH = 0, WIND_MS = 1, WIND_KPH = 2, WIND_KNOTS = 3 };
enum RainUnits : uint8_t { RAIN_IN = 0, RAIN_MM = 1 };

// LPP types an MQTT value can be published as
enum MapType : uint8_t {
  MAP_TEMPERATURE = 0,  // degC, 0.1
  MAP_HUMIDITY,         // %RH, 0.5
  MAP_PRESSURE,         // hPa, 0.1
  MAP_VOLTAGE,          // V, 0.01
  MAP_CURRENT,          // A, 0.001
  MAP_POWER,            // W, 1
  MAP_ENERGY,           // kWh, 0.001
  MAP_PERCENTAGE,       // %, 1
  MAP_LUMINOSITY,       // lux, 1
  MAP_ANALOG,           // any number, 0.01, +/-327
  MAP_GENERIC,          // unsigned whole number
  MAP_DISTANCE,         // m, 0.001
  MAP_DIRECTION,        // deg, 1
  MAP_CONCENTRATION,    // ppm, 1
  MAP_SWITCH,           // 0/1 (accepts ON/OFF, true/false)
  MAP_TYPE_COUNT
};

struct MqttMap {
  uint8_t enabled;
  uint8_t type;          // MapType
  uint8_t channel;       // LPP channel
  uint8_t _pad;
  char    topic[96];
  char    json_key[48];  // empty = whole payload is the number; else dotted path, e.g. "sensor.temp" or "values.0"
  float   scale;         // value = raw * scale + offset
  float   offset;
};

struct GatewayConfig {
  uint16_t version;
  // Wi-Fi
  char wifi_ssid[33];
  char wifi_pass[65];
  char tz[48];             // POSIX TZ string, used for NTP time and the midnight rain reset
  // Tempest
  uint8_t tempest_enabled;
  uint8_t tempest_channel; // base LPP channel; uses this channel and the next 6
  uint8_t wind_units;      // WindUnits
  uint8_t rain_units;      // RainUnits
  float   elevation_m;     // station elevation, for sea-level pressure (0 = report station pressure)
  uint16_t stale_minutes;  // drop readings older than this from telemetry
  // MQTT
  uint8_t  mqtt_enabled;
  uint8_t  guest_access;   // 1 = guests (no environment permission) still get the weather/MQTT values
  char     mqtt_host[64];
  uint16_t mqtt_port;
  char     mqtt_user[33];
  char     mqtt_pass[65];
  char     mqtt_client_id[33];
  MqttMap  maps[GW_MAX_MQTT_MAPS];
  // ---- added in v2 of the layout; appended so older saved settings still load ----
  char     location[32];       // shown in weather replies; blank = node name
  uint8_t  temp_units;         // 0 = F, 1 = C
  uint8_t  pressure_units;     // 0 = inHg, 1 = hPa
  uint8_t  dm_enabled;         // reply to "wx" sent as a direct message
  uint8_t  bot_enabled;        // reply to the trigger word on a group channel
  char     bot_channel[32];    // "#wx", "Public", or any name when a key is given
  char     bot_key_hex[33];    // 32 hex chars for a private channel; blank = derive (#hashtag / Public)
  char     bot_trigger[16];    // default "wx"
  uint16_t bot_cooldown_s;     // min seconds between channel replies
  // ---- v3 additions: OLED ----
  uint8_t  oled_info_s;        // seconds on the Wi-Fi / IP / radio page after waking
  uint8_t  oled_page_s;        // seconds per weather page
  uint8_t  oled_scroll_min;    // minutes of weather scrolling before blanking (0 = never blank)
  uint8_t  oled_dim;           // contrast while scrolling, 1-255 (full brightness is 207)
  // ---- v4 additions: time ----
  char     ntp1[64];           // NTP servers (blank = pool.ntp.org)
  char     ntp2[64];
  // ---- v5 additions: channel bot region ----
  uint8_t  bot_scope_mode;     // 0 = same region as the request, 1 = node default, 2 = bot_region, 3 = none
  uint8_t  bot_region_only;    // 1 = ignore requests that weren't sent in a region
  char     bot_region[32];
  // ---- v6 additions ----
  char     dm_template[GW_TEMPLATE_LEN];   // reply to a "wx" DM; blank = default template
  // ---- v7 additions ----
  uint8_t  station_enabled;    // accept uploads from Ecowitt / Ambient / Weather Underground consoles
  uint16_t station_port;       // extra port that takes uploads and serves nothing else (0 = off); safe to port-forward
};

// One channel bot. Stored separately from GatewayConfig (NVS keys "bot0".."bot3").
struct ChannelBot {
  uint8_t  enabled;
  uint8_t  scope_mode;         // 0 = same region as the request, 1 = node default, 2 = region, 3 = none
  uint8_t  region_only;        // ignore requests that weren't sent in a region
  uint8_t  _pad;
  uint16_t cooldown_s;
  char     channel[32];        // "#wx", "Public", or any name when a key is given
  char     key_hex[33];        // 32 hex chars for a private channel
  char     trigger[16];
  char     region[32];
  char     tmpl[GW_TEMPLATE_LEN];   // reply template with {tokens}; blank = default
};

struct OledPage {
  char label[22];   // small, top line
  char big[12];     // large value
  char sub[22];     // small, bottom line
};

struct TempestData {
  bool     valid;
  uint32_t last_obs_millis;    // millis() when the last obs_st arrived
  uint32_t obs_epoch;
  char     serial[24];
  float    temp_c;
  float    humidity;
  float    station_pressure_mb;
  float    lux;
  float    uv;
  float    solar_wm2;
  float    wind_lull_ms, wind_avg_ms, wind_gust_ms;
  float    wind_dir_deg;
  float    battery_v;
  float    rain_today_mm;
  int      rain_day;           // local day-of-year the rain total belongs to (-1 = unknown)
  float    last_strike_km;
  uint32_t last_strike_epoch;
  uint16_t strikes_last_hour;
  // rapid_wind (every ~3 s), shown on the web page only
  float    rapid_wind_ms;
  float    rapid_wind_dir;
  int      rssi_hub;
  // which source filled this in, and what it can measure
  uint8_t  source;             // WX_SRC_*
  bool     has_lightning;      // Tempest always; stations only with a lightning sensor
  int8_t   batt_low;           // stations: 1 = low, 0 = OK, -1 = unknown (Tempest reports volts instead)
};

enum { WX_SRC_NONE = 0, WX_SRC_TEMPEST = 1, WX_SRC_STATION = 2 };

// Readings a weather console sent us over HTTP ("Customized server" upload: Ecowitt, Ambient or
// Weather Underground protocol). `get` returns a field's value, or NULL if it wasn't sent.
typedef const char* (*StationField)(void* ctx, const char* name);

struct MqttValue {
  bool     valid;
  float    value;
  uint32_t last_millis;
};

class Gateway {
public:
  void begin(NodePrefs* prefs);

  // called from the mesh loop (core 1)
  void addTelemetry(uint8_t perms, CayenneLPP& lpp);
  bool getTempest(TempestData& out);       // returns false if no fresh data
  uint32_t takeNtpTime();                  // non-zero once, after the first NTP sync
  bool handleCommand(char* command, char* reply);   // "wifi ...", "wx" CLI

  // Web console: commands queued by the web task, run by the mesh loop (core 1)
  uint32_t enqueueCli(const char* cmd);            // returns id (0 = queue full)
  bool     nextCli(uint32_t& id, char* cmd);       // mesh loop: fetch next pending command
  void     cliDone(uint32_t id, const char* reply);
  bool     cliResult(uint32_t id, bool& done, String& reply);

  // short lines for the OLED
  void displayLines(char* wifi, char* ip, char* wx, size_t sz);
  uint8_t tempestChannel() const { return _cfg.tempest_channel; }
  const GatewayConfig& config() const { return _cfg; }   // read-only; changes go through save + reboot
  const ChannelBot& bot(int i) const { return _bots[i]; }
  // Fill a reply template ("{loc}: {temp}, {wind}" ...). Returns false if it needed Tempest data and had none.
  bool renderTemplate(const char* tmpl, char* out, size_t sz);
  bool weatherText(char* out, size_t sz);                // default template (false if no data)
  int  weatherPages(OledPage* pages, int max);           // pages for the OLED (CP437 text); 0 = no data
  // 3-hour pressure tendency. false until there's at least an hour of history.
  bool pressureTrend(float& change_3h_hpa, const char*& words);
  const char* locationName() const;

  // helpers shared with the web UI
  float windToUnits(float ms) const;
  float rainToUnits(float mm) const;
  float seaLevelPressure(float station_mb, float temp_c) const;
  const char* windUnitName() const;
  const char* rainUnitName() const;

  // used internally by the network task / web handlers
  void taskLoop();
  String statusJson();
  String configJson();
  String meshJson();
  bool   applyMeshJson(const char* body, size_t len, String& ids_json, String& err);
  bool   applyConfigJson(const char* body, size_t len, String& err);

  const char* nodeName() const;
  const char* adminPassword() const;
  void requestRestart(uint32_t delay_ms) { _restart_at = millis() + delay_ms; }
  // Factory reset: 1 = gateway settings only, 2 = also the mesh side (identity, radio, passwords).
  // Requested from the web task; carried out by the mesh loop, which owns the file system.
  void requestFactoryReset(bool mesh_too) { _reset_req = mesh_too ? 2 : 1; }
  uint8_t takeFactoryReset() { uint8_t r = _reset_req; _reset_req = 0; return r; }
  void eraseSettings();   // clear gateway + observer settings (NVS)

  // ---- first-time set-up: hotspot + captive portal + OLED set-up screens
  enum SetupState : uint8_t { SU_IDLE, SU_CONNECTING, SU_OK, SU_FAIL };
  bool inSetup() const;                          // hotspot up and not on Wi-Fi
  bool wifiConfigured() const { return _cfg.wifi_ssid[0] != 0; }
  bool wifiConnected() const;
  bool wxEnabled() const { return _cfg.tempest_enabled || _cfg.station_enabled; }
  bool stationEnabled() const { return _cfg.station_enabled; }
  bool handleStationUpload(StationField get, void* ctx, const char* from_ip);   // false = not weather data
  bool apActive() const { return _ap_active; }
  const char* apName() const { return _ap_name; }
  const char* hostName() const { return _host_name; }   // mDNS name, without ".local"
  bool apOpen() const;                           // hotspot has no password (admin password under 8 chars)
  bool adminIsDefault() const;                   // admin password is still the stock "password"
  int  apClients() const;                        // phones joined to the hotspot
  const char* wifiSsid() const { return _cfg.wifi_ssid; }
  uint8_t setupState() const { return _su_state; }
  const char* setupTrySsid() const { return _su_ssid; }
  uint32_t setupOkAt() const { return _su_ok_at; }     // millis() of the last portal connect (0 = never)
  String setupInfoJson();
  String setupScanJson(bool refresh);
  bool   setupConnect(const char* body, String& err);   // from the portal: try new Wi-Fi without a reboot
  String setupStatusJson();

private:
  void loadConfig();
  void saveConfig();
  void setDefaults();
  void startWifi();
  void wifiLoop();
  void udpLoop();
  void mqttLoop();
  void handleTempestPacket(const char* buf, size_t len);
  void binStrikes(uint32_t epoch, uint16_t count);   // lightning: add to the per-minute bins, refresh the hourly total
  void recordPressure(uint32_t epoch);               // pressure history for the 3-h trend
  int32_t       _st_light_prev = -1;   // station's daily lightning counter at the last upload
  uint32_t      _st_uploads = 0;
  char          _st_last_from[16] = "";
  char          _st_last_kind[40] = "";   // "Ecowitt GW3000A_V1.0.6"
  void handleMqttMessage(const char* topic, const uint8_t* payload, unsigned int len);
  void startWeb();
  void lock();
  void unlock();
  bool fresh(uint32_t last_millis) const;
  static void addMapped(CayenneLPP& lpp, uint8_t type, uint8_t channel, float v);

  GatewayConfig _cfg;
  ChannelBot    _bots[GW_BOTS];
  void loadBots();
  void saveBots();
  TempestData   _tempest;
  MqttValue     _mqtt_vals[GW_MAX_MQTT_MAPS];
  uint16_t      _strike_bins[60];      // per-minute lightning counts
  uint32_t      _strike_bin_minute[60];

  NodePrefs*    _prefs;
  struct CliSlot { uint32_t id; uint8_t state; char cmd[160]; char reply[160]; };  // state 0 free, 1 pending, 2 done
  CliSlot       _cli[GW_CLI_SLOTS];
  uint32_t      _cli_next_id;
  uint32_t      _udp_packets;
  char          _udp_last_from[20];
  char          _udp_last_type[16];
  void*         _mutex;
  volatile uint32_t _ntp_time;
  volatile bool _ntp_reported;
  volatile uint32_t _restart_at;
  volatile uint8_t  _reset_req = 0;
  volatile bool     _rain_dirty = false;   // rain total changed since the last NVS save
  uint32_t          _rain_saved_at = 0;
  void saveRain();
  int  dayKey(uint32_t epoch);
  bool          _ap_active;
  uint32_t      _wifi_down_since;
  uint32_t      _next_mqtt_attempt;
  uint32_t      _ap_started_at;     // millis() Wi-Fi came up (0 = down)
  char          _ap_name[32];
  char          _host_name[32];
  // set-up portal
  volatile bool    _su_pending = false;
  volatile uint8_t _su_state = SU_IDLE;
  char             _su_ssid[33] = "";
  char             _su_pass[65] = "";
  uint32_t         _su_started = 0;
  volatile uint32_t _su_ok_at = 0;
  volatile bool    _scan_req = false;
  volatile bool    _scanning = false;
  struct ScanEntry { char ssid[33]; int8_t rssi; bool open; };
  ScanEntry        _scan[16];
  int              _scan_n = -1;          // -1 = never scanned
  bool             _dns_on = false;
  bool             _mdns_on = false;
  bool             _sta_paused = false;   // old network's retries paused while a phone uses the hotspot
  uint32_t         _no_clients_since = 0;
  uint8_t          _scan_fails = 0;
  uint32_t         _scan_retry_at = 0;
  void setupLoop();
  void collectScan(int n);
  void startAp();
  void stopAp();
};

extern Gateway gateway;
