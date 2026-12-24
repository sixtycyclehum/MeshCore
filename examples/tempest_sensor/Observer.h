#pragma once
//
// Packet observer: publishes every received LoRa packet, plus an online/offline
// status, to up to 8 MQTT hosts (LetsMesh, MeshMapper, RF Lab, your own broker ...).
//
// Message formats and topics follow meshcoretomqtt / meshcore-packet-capture:
//   meshcore/{IATA}/{PUBLIC_KEY}/packets   and   meshcore/{IATA}/{PUBLIC_KEY}/status
// "MeshCore token" logins use a JWT signed with this node's own Ed25519 key,
// username "v1_<PUBLIC_KEY>", the same way those tools do it.
//
// Each host gets its own esp-mqtt client (own task), so TCP, TLS, WS and WSS all work.
// A secure (TLS/WSS) connection costs ~40 KB of RAM on the V3, so expect only a few
// secure hosts at once; the web page shows each one's status and the free memory.
//

#include <Arduino.h>

#define OBS_SLOTS            8
#define OBS_CONFIG_VERSION   1

namespace mesh { class Packet; class LocalIdentity; }
class NodePrefs;

enum ObsTransport : uint8_t { OBS_TCP = 0, OBS_TLS = 1, OBS_WS = 2, OBS_WSS = 3 };
enum ObsAuth      : uint8_t { OBS_AUTH_NONE = 0, OBS_AUTH_PASSWORD = 1, OBS_AUTH_TOKEN = 2 };
// ids are saved in settings, so they never move; 2 was LetsMesh EU (retired: such slots become Custom)
enum ObsPreset    : uint8_t { OBS_CUSTOM = 0, OBS_LETSMESH_US = 1, OBS_RETIRED_2 = 2, OBS_MESHMAPPER = 3, OBS_RFLAB = 4, OBS_PRESET_COUNT };

struct ObsGlobal {
  uint16_t version;
  uint8_t  enabled;            // master switch
  uint8_t  status_minutes;     // re-publish status this often (0 = only on connect)
  char     iata[8];            // 3-letter airport code for your area, e.g. "MBS"
  char     owner_key[65];      // optional, LetsMesh: your companion's public key (hex)
  char     owner_email[64];    // optional, LetsMesh contact
};

struct ObsSlot {
  uint8_t  enabled;
  uint8_t  preset;             // ObsPreset
  uint8_t  transport;          // ObsTransport
  uint8_t  auth;               // ObsAuth
  uint16_t port;
  char     name[24];
  char     host[64];
  char     path[24];           // websocket path, e.g. "/mqtt"
  char     username[48];
  char     password[72];
  char     audience[64];       // token "aud" claim; blank = host
  char     topic_status[96];   // blank = default template
  char     topic_packets[96];
};

class Observer {
public:
  void begin(mesh::LocalIdentity* id, NodePrefs* prefs);

  // core 1 (mesh loop): every received packet
  void onRx(const mesh::Packet* pkt, int raw_len, float snr, float rssi, float score, uint32_t air_ms);

  // core 0 (gateway network task)
  void loop();

  // web / CLI
  String configJson();
  String statusJson();
  bool   applyConfigJson(const char* body, size_t len, String& err);
  bool   handleCommand(const char* cmd, char* reply);
  bool   enabled() const { return _g.enabled; }
  void   pauseThisBoot() { _paused = true; }      // PRG during the boot logo: don't connect this boot
  bool   paused() const { return _paused; }

  // used by the esp-mqtt event callback
  void onEvent(int slot, int32_t event_id, void* event_data);

private:
  struct Runtime {
    void*    client;           // esp_mqtt_client_handle_t
    volatile uint8_t state;    // see ObsState in .cpp
    volatile bool need_reset;
    char     err[56];
    uint32_t connected_ms;
    uint32_t next_attempt_ms;
    uint32_t backoff_ms;
    uint32_t token_exp;        // epoch secs
    uint32_t sent, dropped;
    char*    token;
    char     uri[112];
    char     user[80];
    char     client_id[40];
    char     t_status[128];
    char     t_packets[128];
    char     lwt[384];
  };

  void loadConfig();
  void saveConfig();
  void setDefaults();
  static void applyPreset(ObsSlot& s, uint8_t preset);
  void expandTopic(char* out, size_t sz, const char* tmpl, const char* def);
  void startSlot(int i);
  void stopSlot(int i);
  bool makeToken(int i);
  int  buildStatus(char* out, size_t sz, bool online);
  void publishStatus(int i, bool online);
  void lock();
  void unlock();

  ObsGlobal _g;
  ObsSlot   _s[OBS_SLOTS];
  Runtime   _rt[OBS_SLOTS];
  mesh::LocalIdentity* _id;
  NodePrefs* _prefs;
  void*     _mutex;
  char      _pubkey_hex[65];
  uint32_t  _rx_count;
  uint32_t  _next_status_ms;
  uint32_t  _abandoned;
  volatile bool _paused = false;
};

extern Observer observer;
