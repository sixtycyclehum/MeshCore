#include "Observer.h"

#include <WiFi.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <time.h>
#include <mqtt_client.h>
#include <esp_heap_caps.h>
#include <mbedtls/base64.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#if __has_include(<esp_tls_errors.h>)
  #include <esp_tls_errors.h>
#endif
#include <Mesh.h>
#include <helpers/CommonCLI.h>
#include <target.h>
#include "SensorMesh.h"   // FIRMWARE_VERSION
#include "Gateway.h"      // requestRestart()

// The ESP-IDF x509 bundle (CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y in Arduino-ESP32 2.0.x)
extern "C" esp_err_t esp_crt_bundle_attach(void* conf);

#define OBS_CLIENT_VERSION   "tempest-gateway/" GATEWAY_VERSION
#define TOKEN_TTL_SECS       3600
#define TOKEN_SIZE           640
#define RETRY_MIN_MS         5000UL
#define RETRY_MAX_MS         300000UL
#define OUTBOX_LIMIT         16384      // skip publishing to a host that has this much queued
// Keep a reserve so the web page, Wi-Fi and the mesh always have room. A secure (TLS/WSS)
// session needs ~40 KB, mostly two 16 KB buffers, so it must find big blocks too.
#define SECURE_MIN_FREE      (90 * 1024)
#define SECURE_MIN_BLOCK     (40 * 1024)
#define PLAIN_MIN_FREE       (40 * 1024)
#define DEF_TOPIC_STATUS     "meshcore/{IATA}/{PUBLIC_KEY}/status"
#define DEF_TOPIC_PACKETS    "meshcore/{IATA}/{PUBLIC_KEY}/packets"

enum ObsState : uint8_t { ST_OFF = 0, ST_WAITING = 1, ST_CONNECTING = 2, ST_CONNECTED = 3, ST_ERROR = 4 };

Observer observer;

struct PresetDef { const char* label; const char* host; uint16_t port; uint8_t transport; const char* path; uint8_t auth; };
static const PresetDef PRESETS[OBS_PRESET_COUNT] = {
  { "Custom",       "",                        1883, OBS_TCP, "/mqtt", OBS_AUTH_NONE  },
  { "LetsMesh US",  "mqtt-us-v1.letsmesh.net",  443, OBS_WSS, "/mqtt", OBS_AUTH_TOKEN },
  { NULL,           "mqtt-eu-v1.letsmesh.net",  443, OBS_WSS, "/mqtt", OBS_AUTH_TOKEN },   // retired (LetsMesh EU)
  { "MeshMapper",   "mqtt.meshmapper.cc",       443, OBS_WSS, "/mqtt", OBS_AUTH_TOKEN },   // per wiki.meshmapper.net/mqtt-main
  { "RF Lab",       "mqtt.rflab.io",            443, OBS_WSS, "/",     OBS_AUTH_TOKEN },   // per rflab.io observer guide / packet-capture preset
};
static const char* TRANSPORT_NAMES[] = { "tcp", "tls", "ws", "wss" };
static const char* AUTH_NAMES[] = { "none", "password", "token" };

/* ------------------------------------------------------------------ helpers */

static void copyStr(char* dest, size_t sz, const char* src) {
  if (!src) src = "";
  strncpy(dest, src, sz - 1);
  dest[sz - 1] = 0;
}

static void jsonEscape(const char* in, char* out, size_t sz) {
  size_t o = 0;
  for (; *in && o + 2 < sz; in++) {
    char c = *in;
    if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = c; }
    else if ((unsigned char)c < 0x20) out[o++] = '_';
    else out[o++] = c;
  }
  out[o] = 0;
}

static void hexUpper(const uint8_t* in, size_t n, char* out) {
  static const char* H = "0123456789ABCDEF";
  for (size_t i = 0; i < n; i++) { out[i * 2] = H[in[i] >> 4]; out[i * 2 + 1] = H[in[i] & 15]; }
  out[n * 2] = 0;
}

static void isoNow(char* out, size_t sz) {
  time_t now = time(nullptr);
  struct tm t;
  gmtime_r(&now, &t);
  strftime(out, sz, "%Y-%m-%dT%H:%M:%S.000000+00:00", &t);
}

static inline uint32_t umin(uint32_t a, uint32_t b) { return a < b ? a : b; }

static bool isSecure(uint8_t transport) { return transport == OBS_TLS || transport == OBS_WSS; }

static size_t b64url(const uint8_t* in, size_t len, char* out, size_t sz) {
  size_t n = 0;
  if (mbedtls_base64_encode((unsigned char*)out, sz - 1, &n, in, len) != 0) return 0;
  for (size_t i = 0; i < n; i++) { if (out[i] == '+') out[i] = '-'; else if (out[i] == '/') out[i] = '_'; }
  while (n > 0 && out[n - 1] == '=') n--;
  out[n] = 0;
  return n;
}

void Observer::lock()   { xSemaphoreTake((SemaphoreHandle_t)_mutex, portMAX_DELAY); }
void Observer::unlock() { xSemaphoreGive((SemaphoreHandle_t)_mutex); }

/* ------------------------------------------------------------------ config */

void Observer::applyPreset(ObsSlot& s, uint8_t preset) {
  if (preset == OBS_CUSTOM || preset >= OBS_PRESET_COUNT || !PRESETS[preset].label) { s.preset = OBS_CUSTOM; return; }
  const PresetDef& p = PRESETS[preset];
  s.preset = preset;
  copyStr(s.host, sizeof(s.host), p.host);
  s.port = p.port;
  s.transport = p.transport;
  copyStr(s.path, sizeof(s.path), p.path);
  s.auth = p.auth;
  copyStr(s.audience, sizeof(s.audience), p.host);   // LetsMesh / MeshMapper: aud = broker host
  if (s.name[0] == 0) copyStr(s.name, sizeof(s.name), p.label);
}

void Observer::setDefaults() {
  memset(&_g, 0, sizeof(_g));
  _g.version = OBS_CONFIG_VERSION;
  _g.status_minutes = 5;
  memset(_s, 0, sizeof(_s));
  for (int i = 0; i < OBS_SLOTS; i++) {
    _s[i].port = 1883;
    copyStr(_s[i].path, sizeof(_s[i].path), "/mqtt");
  }
  applyPreset(_s[0], OBS_LETSMESH_US);
  applyPreset(_s[1], OBS_RFLAB);
  applyPreset(_s[2], OBS_MESHMAPPER);
}

void Observer::loadConfig() {
  setDefaults();
  Preferences p;
  p.begin("observer", true);
  if (p.getBytesLength("g") == sizeof(ObsGlobal)) {
    ObsGlobal g;
    p.getBytes("g", &g, sizeof(g));
    if (g.version == OBS_CONFIG_VERSION) {
      _g = g;
      for (int i = 0; i < OBS_SLOTS; i++) {
        char key[4] = { 's', (char)('0' + i), 0 };
        if (p.getBytesLength(key) == sizeof(ObsSlot)) p.getBytes(key, &_s[i], sizeof(ObsSlot));
      }
    }
  }
  p.end();
  // Preset slots always use the current preset's server, so a corrected preset (e.g. MeshMapper's
  // host, fixed in 1.3.0) reaches boards that saved the old one. The slot's name is kept.
  for (int i = 0; i < OBS_SLOTS; i++) if (_s[i].preset != OBS_CUSTOM) applyPreset(_s[i], _s[i].preset);
}

void Observer::saveConfig() {
  Preferences p;
  p.begin("observer", false);
  p.putBytes("g", &_g, sizeof(_g));
  for (int i = 0; i < OBS_SLOTS; i++) {   // one key per slot keeps each NVS blob small
    char key[4] = { 's', (char)('0' + i), 0 };
    p.putBytes(key, &_s[i], sizeof(ObsSlot));
  }
  p.end();
}

void Observer::begin(mesh::LocalIdentity* id, NodePrefs* prefs) {
  _id = id;
  _prefs = prefs;
  _mutex = xSemaphoreCreateMutex();
  memset(_rt, 0, sizeof(_rt));
  _rx_count = 0;
  _next_status_ms = 0;
  _abandoned = 0;
  hexUpper(id->pub_key, PUB_KEY_SIZE, _pubkey_hex);
  for (int i = 0; i < OBS_SLOTS; i++) _rt[i].backoff_ms = RETRY_MIN_MS;
  loadConfig();
}

void Observer::expandTopic(char* out, size_t sz, const char* tmpl, const char* def) {
  if (!tmpl || !tmpl[0]) tmpl = def;
  size_t o = 0;
  while (*tmpl && o + 1 < sz) {
    if (strncmp(tmpl, "{IATA}", 6) == 0) {
      for (const char* p = _g.iata; *p && o + 1 < sz; p++) out[o++] = *p;
      tmpl += 6;
    } else if (strncmp(tmpl, "{PUBLIC_KEY}", 12) == 0) {
      for (const char* p = _pubkey_hex; *p && o + 1 < sz; p++) out[o++] = *p;
      tmpl += 12;
    } else {
      out[o++] = *tmpl++;
    }
  }
  out[o] = 0;
}

/* ------------------------------------------------------------------ token (JWT signed with the node key) */
// Same token as meshcoretomqtt's auth_token.py; C version adapted from MeshCore-EastMesh's JWTHelper (MIT).

bool Observer::makeToken(int i) {
  ObsSlot& s = _s[i];
  Runtime& r = _rt[i];
  time_t now = time(nullptr);
  if (now < 1700000000) return false;
  if (!r.token) r.token = (char*) malloc(TOKEN_SIZE);
  if (!r.token) return false;

  char header[64];
  static const char hdr_json[] = "{\"alg\":\"Ed25519\",\"typ\":\"JWT\"}";
  if (!b64url((const uint8_t*)hdr_json, strlen(hdr_json), header, sizeof(header))) return false;

  char pj[400];
  int n = snprintf(pj, sizeof(pj), "{\"publicKey\":\"%s\",\"aud\":\"%s\",\"iat\":%lu,\"exp\":%lu",
                   _pubkey_hex, s.audience[0] ? s.audience : s.host,
                   (unsigned long)now, (unsigned long)(now + TOKEN_TTL_SECS));
  if (isSecure(s.transport)) {   // like meshcoretomqtt: owner/email only over verified TLS
    if (_g.owner_key[0])   n += snprintf(pj + n, sizeof(pj) - n, ",\"owner\":\"%s\"", _g.owner_key);
    if (_g.owner_email[0]) n += snprintf(pj + n, sizeof(pj) - n, ",\"email\":\"%s\"", _g.owner_email);
  }
  n += snprintf(pj + n, sizeof(pj) - n, ",\"client\":\"%s\"}", OBS_CLIENT_VERSION);
  if (n <= 0 || n >= (int)sizeof(pj)) return false;

  char payload[560];
  if (!b64url((const uint8_t*)pj, n, payload, sizeof(payload))) return false;

  char signing[640];
  int sl = snprintf(signing, sizeof(signing), "%s.%s", header, payload);
  if (sl <= 0 || sl >= (int)sizeof(signing)) return false;

  uint8_t sig[64];
  _id->sign(sig, (const uint8_t*)signing, sl);
  char sig_hex[129];
  hexUpper(sig, 64, sig_hex);

  int tl = snprintf(r.token, TOKEN_SIZE, "%s.%s", signing, sig_hex);
  if (tl <= 0 || tl >= TOKEN_SIZE) return false;
  r.token_exp = now + TOKEN_TTL_SECS;
  return true;
}

/* ------------------------------------------------------------------ messages */

int Observer::buildStatus(char* out, size_t sz, bool online) {
  char ts[40], origin[80], model[48];
  isoNow(ts, sizeof(ts));
  jsonEscape(_prefs->node_name, origin, sizeof(origin));
  jsonEscape(board.getManufacturerName(), model, sizeof(model));
  return snprintf(out, sz,
    "{\"status\":\"%s\",\"timestamp\":\"%s\",\"origin\":\"%s\",\"origin_id\":\"%s\",\"model\":\"%s\","
    "\"firmware_version\":\"%s\",\"radio\":\"%.6f,%.1f,%u,%u\",\"client_version\":\"%s\","
    "\"stats\":{\"battery_mv\":%u,\"uptime_secs\":%lu,\"packets_received\":%lu}}",
    online ? "online" : "offline", ts, origin, _pubkey_hex, model, FIRMWARE_VERSION,
    (double)_prefs->freq, (double)_prefs->bw, (unsigned)_prefs->sf, (unsigned)_prefs->cr, OBS_CLIENT_VERSION,
    (unsigned)board.getBattMilliVolts(), (unsigned long)(millis() / 1000), (unsigned long)_rx_count);
}

void Observer::publishStatus(int i, bool online) {
  Runtime& r = _rt[i];
  if (!r.client) return;
  char buf[512];
  int n = buildStatus(buf, sizeof(buf), online);
  if (n > 0 && n < (int)sizeof(buf))
    esp_mqtt_client_enqueue((esp_mqtt_client_handle_t)r.client, r.t_status, buf, n, 0, 1, true);   // retained
}

void Observer::onRx(const mesh::Packet* pkt, int raw_len, float snr, float rssi, float score, uint32_t air_ms) {
  if (!_g.enabled) return;
  _rx_count++;

  bool any = false;
  for (int i = 0; i < OBS_SLOTS; i++) if (_rt[i].state == ST_CONNECTED) { any = true; break; }
  if (!any) return;

  // never stall the mesh loop: if core 0 is busy (re)connecting a host, skip this packet
  if (xSemaphoreTake((SemaphoreHandle_t)_mutex, 0) != pdTRUE) {
    for (int i = 0; i < OBS_SLOTS; i++) if (_rt[i].state == ST_CONNECTED) _rt[i].dropped++;
    return;
  }

  static uint8_t raw[260];
  static char raw_hex[2 * 260 + 1];
  static char json[1200];
  int rl = pkt->writeTo(raw);
  hexUpper(raw, rl, raw_hex);
  uint8_t h[MAX_HASH_SIZE];
  pkt->calculatePacketHash(h);
  char hash_hex[MAX_HASH_SIZE * 2 + 1];
  hexUpper(h, MAX_HASH_SIZE, hash_hex);

  char ts[40], tm_s[12], dt_s[16], origin[80];
  isoNow(ts, sizeof(ts));
  time_t now = time(nullptr);
  struct tm t;
  gmtime_r(&now, &t);
  snprintf(tm_s, sizeof(tm_s), "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
  snprintf(dt_s, sizeof(dt_s), "%d/%d/%d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);   // as MeshCore's log
  jsonEscape(_prefs->node_name, origin, sizeof(origin));

  int n = snprintf(json, sizeof(json),
    "{\"origin\":\"%s\",\"origin_id\":\"%s\",\"timestamp\":\"%s\",\"type\":\"PACKET\",\"direction\":\"rx\","
    "\"time\":\"%s\",\"date\":\"%s\",\"len\":\"%d\",\"packet_type\":\"%u\",\"route\":\"%s\",\"payload_len\":\"%u\","
    "\"raw\":\"%s\",\"SNR\":\"%.1f\",\"RSSI\":\"%d\",\"score\":\"%d\",\"duration\":\"%lu\",\"hash\":\"%s\"",
    origin, _pubkey_hex, ts, tm_s, dt_s, rl, (unsigned)pkt->getPayloadType(), pkt->isRouteDirect() ? "D" : "F",
    (unsigned)pkt->payload_len, raw_hex, (double)snr, (int)rssi, (int)(score * 1000), (unsigned long)air_ms, hash_hex);
  if (n > 0 && n < (int)sizeof(json) - 64) {
    if (pkt->isRouteDirect() && pkt->path_len > 0) {
      n += snprintf(json + n, sizeof(json) - n, ",\"path\":\"path_%dx%d_%db\"",
                    (int)pkt->getPathHashCount(), (int)pkt->getPathHashSize(), (int)pkt->getPathByteLen());
    }
    json[n++] = '}';
    json[n] = 0;

    for (int i = 0; i < OBS_SLOTS; i++) {
      Runtime& r = _rt[i];
      if (r.state != ST_CONNECTED || !r.client) continue;
      esp_mqtt_client_handle_t c = (esp_mqtt_client_handle_t) r.client;
      if (esp_mqtt_client_get_outbox_size(c) > OUTBOX_LIMIT) { r.dropped++; continue; }
      if (esp_mqtt_client_enqueue(c, r.t_packets, json, n, 0, 0, true) < 0) r.dropped++;
      else r.sent++;
    }
  }
  unlock();
}

/* ------------------------------------------------------------------ connections */

static void mqttEventThunk(void* arg, esp_event_base_t base, int32_t event_id, void* data) {
  observer.onEvent((int)(intptr_t)arg, event_id, data);
}

void Observer::onEvent(int i, int32_t event_id, void* data) {
  if (i < 0 || i >= OBS_SLOTS) return;
  Runtime& r = _rt[i];
  esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t) data;

  switch (event_id) {
    case MQTT_EVENT_CONNECTED:
      r.state = ST_CONNECTED;
      r.connected_ms = millis();
      r.err[0] = 0;
      publishStatus(i, true);
      break;

    case MQTT_EVENT_DISCONNECTED:
      if (r.state == ST_CONNECTED) copyStr(r.err, sizeof(r.err), "Disconnected");
      else if (r.err[0] == 0) copyStr(r.err, sizeof(r.err), "Connection failed");
      r.state = ST_ERROR;
      r.need_reset = true;
      break;

    case MQTT_EVENT_ERROR: {
      esp_mqtt_error_codes_t* e = ev ? ev->error_handle : nullptr;
      if (e && e->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
        switch (e->connect_return_code) {
          case MQTT_CONNECTION_REFUSE_BAD_USERNAME:
          case MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED: copyStr(r.err, sizeof(r.err), "Login refused"); break;
          case MQTT_CONNECTION_REFUSE_ID_REJECTED:    copyStr(r.err, sizeof(r.err), "Client ID rejected"); break;
          case MQTT_CONNECTION_REFUSE_SERVER_UNAVAILABLE: copyStr(r.err, sizeof(r.err), "Server unavailable"); break;
          default: snprintf(r.err, sizeof(r.err), "Refused (code %d)", (int)e->connect_return_code); break;
        }
      } else if (e && e->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
        esp_err_t te = e->esp_tls_last_esp_err;
#ifdef ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME
        if (te == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) { copyStr(r.err, sizeof(r.err), "Can't find host (DNS)"); break; }
#endif
#ifdef ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT
        if (te == ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT) { copyStr(r.err, sizeof(r.err), "Connection timed out"); break; }
#endif
#ifdef ESP_ERR_ESP_TLS_FAILED_CONNECT_TO_HOST
        if (te == ESP_ERR_ESP_TLS_FAILED_CONNECT_TO_HOST) { copyStr(r.err, sizeof(r.err), "Host refused connection"); break; }
#endif
        if (e->esp_tls_cert_verify_flags) {
          copyStr(r.err, sizeof(r.err), "TLS certificate rejected");
        } else if (te != 0 || e->esp_tls_stack_err != 0) {
          bool low = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 45000;
          snprintf(r.err, sizeof(r.err), "TLS error 0x%x%s", (unsigned)(te ? te : e->esp_tls_stack_err), low ? " (low memory)" : "");
        } else if (e->esp_transport_sock_errno) {
          snprintf(r.err, sizeof(r.err), "Network error %d", e->esp_transport_sock_errno);
        } else {
          copyStr(r.err, sizeof(r.err), "Transport error");
        }
      } else {
        copyStr(r.err, sizeof(r.err), "Error");
      }
      r.state = ST_ERROR;
      r.need_reset = true;
      break;
    }
    default:
      break;
  }
}

void Observer::startSlot(int i) {
  ObsSlot& s = _s[i];
  Runtime& r = _rt[i];

  static const char* schemes[] = { "mqtt", "mqtts", "ws", "wss" };
  uint8_t tr = s.transport < 4 ? s.transport : OBS_TCP;
  if (tr == OBS_WS || tr == OBS_WSS) {
    const char* path = s.path[0] ? s.path : "/";
    snprintf(r.uri, sizeof(r.uri), "%s://%s:%u%s%s", schemes[tr], s.host, (unsigned)s.port, path[0] == '/' ? "" : "/", path);
  } else {
    snprintf(r.uri, sizeof(r.uri), "%s://%s:%u", schemes[tr], s.host, (unsigned)s.port);
  }
  snprintf(r.client_id, sizeof(r.client_id), "meshcore_%.12s_%d", _pubkey_hex, i);
  expandTopic(r.t_status, sizeof(r.t_status), s.topic_status, DEF_TOPIC_STATUS);
  expandTopic(r.t_packets, sizeof(r.t_packets), s.topic_packets, DEF_TOPIC_PACKETS);
  buildStatus(r.lwt, sizeof(r.lwt), false);

  const char* user = nullptr;
  const char* pass = nullptr;
  if (s.auth == OBS_AUTH_TOKEN) {
    if (!makeToken(i)) {
      r.state = ST_WAITING;
      copyStr(r.err, sizeof(r.err), "Couldn't make login token");
      r.next_attempt_ms = millis() + RETRY_MIN_MS;
      return;
    }
    snprintf(r.user, sizeof(r.user), "v1_%s", _pubkey_hex);
    user = r.user;
    pass = r.token;
  } else if (s.auth == OBS_AUTH_PASSWORD) {
    user = s.username;
    pass = s.password;
  }

  esp_mqtt_client_config_t cfg = {};
  cfg.uri = r.uri;
  cfg.client_id = r.client_id;
  cfg.username = user;
  cfg.password = pass;
  cfg.keepalive = 60;
  cfg.disable_auto_reconnect = true;   // we reconnect ourselves (fresh token, backoff)
  cfg.network_timeout_ms = 10000;
  cfg.buffer_size = 1024;
  cfg.out_buffer_size = 1536;
  cfg.lwt_topic = r.t_status;
  cfg.lwt_msg = r.lwt;
  cfg.lwt_qos = 0;
  cfg.lwt_retain = 1;
  if (isSecure(tr)) cfg.crt_bundle_attach = esp_crt_bundle_attach;

  esp_mqtt_client_handle_t c = esp_mqtt_client_init(&cfg);
  if (!c) {
    r.state = ST_ERROR;
    copyStr(r.err, sizeof(r.err), "Out of memory");
    r.next_attempt_ms = millis() + r.backoff_ms;
    r.backoff_ms = umin(r.backoff_ms * 2, RETRY_MAX_MS);
    return;
  }
  esp_mqtt_client_register_event(c, MQTT_EVENT_ANY, mqttEventThunk, (void*)(intptr_t)i);
  lock();
  r.client = c;
  r.need_reset = false;
  r.state = ST_CONNECTING;
  r.err[0] = 0;
  unlock();
  if (esp_mqtt_client_start(c) != ESP_OK) {
    copyStr(r.err, sizeof(r.err), "Couldn't start client");
    r.state = ST_ERROR;
    r.need_reset = true;
  }
}

void Observer::stopSlot(int i) {
  Runtime& r = _rt[i];
  lock();
  esp_mqtt_client_handle_t c = (esp_mqtt_client_handle_t) r.client;
  r.client = nullptr;
  unlock();
  if (!c) return;
  esp_mqtt_client_stop(c);
  // Known IDF 4.4 WSS issue (seen by MeshCore-EastMesh): a failed WSS session can leave the heap
  // damaged, and freeing through esp-mqtt then crashes. Only free when the heap checks out.
  if (heap_caps_check_integrity_all(true)) esp_mqtt_client_destroy(c);
  else _abandoned++;
}

void Observer::loop() {
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 200) return;
  last = now;

  bool wifi = WiFi.status() == WL_CONNECTED;
  time_t epoch = time(nullptr);

  for (int i = 0; i < OBS_SLOTS; i++) {
    ObsSlot& s = _s[i];
    Runtime& r = _rt[i];

    if (!_g.enabled || !s.enabled || _paused) {
      if (r.client) stopSlot(i);
      r.state = ST_OFF;
      if (_paused && _g.enabled && s.enabled) { r.state = ST_WAITING; copyStr(r.err, sizeof(r.err), "Paused (PRG at boot)"); }
      continue;
    }

    if (r.client) {
      if (r.need_reset) {
        stopSlot(i);
        r.next_attempt_ms = now + r.backoff_ms;
        r.backoff_ms = umin(r.backoff_ms * 2, RETRY_MAX_MS);
        continue;
      }
      if (r.state == ST_CONNECTED && now - r.connected_ms > 120000UL) r.backoff_ms = RETRY_MIN_MS;   // stable again
      if (s.auth == OBS_AUTH_TOKEN && r.state == ST_CONNECTED && (uint32_t)epoch + 300 > r.token_exp) {
        stopSlot(i);                       // token about to expire: reconnect with a fresh one
        r.state = ST_WAITING;
        copyStr(r.err, sizeof(r.err), "Renewing login");
        r.next_attempt_ms = now;
      }
      continue;
    }

    if ((int32_t)(now - r.next_attempt_ms) < 0) continue;
    if (!wifi) { r.state = ST_WAITING; copyStr(r.err, sizeof(r.err), "Waiting for Wi-Fi"); continue; }
    if (!s.host[0]) { r.state = ST_ERROR; copyStr(r.err, sizeof(r.err), "No host set"); continue; }
    if (s.auth == OBS_AUTH_TOKEN && epoch < 1700000000) {
      r.state = ST_WAITING;
      copyStr(r.err, sizeof(r.err), "Waiting for clock (NTP)");
      r.next_attempt_ms = now + 2000;
      continue;
    }
    {
      size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      bool secure = isSecure(s.transport);
      if (free_now < (secure ? SECURE_MIN_FREE : PLAIN_MIN_FREE) || (secure && block < SECURE_MIN_BLOCK)) {
        r.state = ST_WAITING;
        snprintf(r.err, sizeof(r.err), "Waiting: low memory (%u KB free)", (unsigned)(free_now / 1024));
        r.next_attempt_ms = now + 30000;
        continue;
      }
    }
    startSlot(i);
  }

  if (_g.enabled && _g.status_minutes && (int32_t)(now - _next_status_ms) >= 0) {
    _next_status_ms = now + (uint32_t)_g.status_minutes * 60000UL;
    for (int i = 0; i < OBS_SLOTS; i++) {
      if (_rt[i].state != ST_CONNECTED) continue;
      lock();
      publishStatus(i, true);
      unlock();
    }
  }
}

/* ------------------------------------------------------------------ web / CLI */

String Observer::configJson() {
  JsonDocument d;
  d["enabled"] = (bool)_g.enabled;
  d["iata"] = _g.iata;
  d["owner_key"] = _g.owner_key;
  d["owner_email"] = _g.owner_email;
  d["status_minutes"] = _g.status_minutes;
  d["public_key"] = _pubkey_hex;
  d["default_topic_status"] = DEF_TOPIC_STATUS;
  d["default_topic_packets"] = DEF_TOPIC_PACKETS;
  JsonArray pa = d["presets"].to<JsonArray>();
  for (int p = 0; p < OBS_PRESET_COUNT; p++) {
    JsonObject o = pa.add<JsonObject>();
    o["label"] = PRESETS[p].label ? PRESETS[p].label : "";
    if (!PRESETS[p].label) o["hidden"] = true;   // retired: kept so ids don't shift
    o["host"] = PRESETS[p].host;
    o["port"] = PRESETS[p].port;
    o["transport"] = TRANSPORT_NAMES[PRESETS[p].transport];
    o["path"] = PRESETS[p].path;
    o["auth"] = AUTH_NAMES[PRESETS[p].auth];
  }
  JsonArray sa = d["slots"].to<JsonArray>();
  for (int i = 0; i < OBS_SLOTS; i++) {
    const ObsSlot& s = _s[i];
    JsonObject o = sa.add<JsonObject>();
    o["enabled"] = (bool)s.enabled;
    o["preset"] = s.preset;
    o["name"] = s.name;
    o["host"] = s.host;
    o["port"] = s.port;
    o["transport"] = TRANSPORT_NAMES[s.transport < 4 ? s.transport : 0];
    o["path"] = s.path;
    o["auth"] = AUTH_NAMES[s.auth < 3 ? s.auth : 0];
    o["username"] = s.username;
    o["password_set"] = s.password[0] != 0;
    o["audience"] = s.audience;
    o["topic_status"] = s.topic_status;
    o["topic_packets"] = s.topic_packets;
  }
  String out;
  serializeJson(d, out);
  return out;
}

static int indexOf(const char* const* names, int n, const char* v, int def) {
  for (int i = 0; i < n; i++) if (v && strcasecmp(names[i], v) == 0) return i;
  return def;
}

bool Observer::applyConfigJson(const char* body, size_t len, String& err) {
  JsonDocument d;
  if (deserializeJson(d, body, len)) { err = "bad JSON"; return false; }
  ObsGlobal g = _g;
  static ObsSlot s[OBS_SLOTS];
  memcpy(s, _s, sizeof(s));

  if (!d["enabled"].isNull()) g.enabled = d["enabled"].as<bool>();
  if (!d["status_minutes"].isNull()) g.status_minutes = constrain(d["status_minutes"].as<int>(), 0, 120);
  if (d["iata"].is<const char*>()) {
    copyStr(g.iata, sizeof(g.iata), d["iata"]);
    for (char* p = g.iata; *p; p++) *p = toupper((unsigned char)*p);
  }
  if (d["owner_key"].is<const char*>()) {
    const char* k = d["owner_key"];
    size_t kl = strlen(k);
    bool ok = kl == 0 || kl == 64;
    for (size_t i = 0; ok && i < kl; i++) ok = isxdigit((unsigned char)k[i]);
    if (!ok) { err = "Owner public key must be 64 hex characters (or blank)"; return false; }
    copyStr(g.owner_key, sizeof(g.owner_key), k);
    for (char* p = g.owner_key; *p; p++) *p = toupper((unsigned char)*p);
  }
  if (d["owner_email"].is<const char*>()) {
    copyStr(g.owner_email, sizeof(g.owner_email), d["owner_email"]);
    for (char* p = g.owner_email; *p; p++) *p = tolower((unsigned char)*p);
  }

  if (d["slots"].is<JsonArrayConst>()) {
    JsonArrayConst a = d["slots"];
    for (int i = 0; i < OBS_SLOTS && i < (int)a.size(); i++) {
      JsonObjectConst o = a[i];
      ObsSlot& x = s[i];
      x.enabled = o["enabled"] | false;
      copyStr(x.name, sizeof(x.name), o["name"] | "");
      int preset = o["preset"] | 0;
      if (preset > OBS_CUSTOM && preset < OBS_PRESET_COUNT) {
        applyPreset(x, preset);      // presets fix host/port/transport/login
      } else {
        x.preset = OBS_CUSTOM;
        copyStr(x.host, sizeof(x.host), o["host"] | "");
        x.port = constrain((int)(o["port"] | 1883), 1, 65535);
        x.transport = indexOf(TRANSPORT_NAMES, 4, o["transport"] | "tcp", 0);
        copyStr(x.path, sizeof(x.path), o["path"] | "/mqtt");
        x.auth = indexOf(AUTH_NAMES, 3, o["auth"] | "none", 0);
        copyStr(x.audience, sizeof(x.audience), o["audience"] | "");
      }
      copyStr(x.username, sizeof(x.username), o["username"] | "");
      const char* pw = o["password"] | "";
      if (pw[0]) copyStr(x.password, sizeof(x.password), pw);
      if (o["password_clear"] | false) x.password[0] = 0;
      copyStr(x.topic_status, sizeof(x.topic_status), o["topic_status"] | "");
      copyStr(x.topic_packets, sizeof(x.topic_packets), o["topic_packets"] | "");
      for (char* p = x.host; *p; p++) if (*p == ' ') *p = 0;   // trim stray spaces from pasted hosts
      if (x.enabled && !x.host[0]) { err = "Host " + String(i + 1) + " needs a server address"; return false; }
    }
  }
  bool any = false;
  for (int i = 0; i < OBS_SLOTS; i++) any |= s[i].enabled;
  if (g.enabled && any && strlen(g.iata) < 3) { err = "Set your IATA code (3 letters, e.g. MBS) first"; return false; }

  lock();
  _g = g;
  memcpy(_s, s, sizeof(_s));
  unlock();
  saveConfig();
  gateway.requestRestart(1500);
  return true;
}

String Observer::statusJson() {
  JsonDocument d;
  static const char* names[] = { "off", "waiting", "connecting", "connected", "error" };
  d["enabled"] = (bool)_g.enabled;
  d["free_heap"] = ESP.getFreeHeap();
  d["largest_block"] = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  d["rx"] = _rx_count;
  d["abandoned"] = _abandoned;
  JsonArray a = d["slots"].to<JsonArray>();
  uint32_t now = millis();
  for (int i = 0; i < OBS_SLOTS; i++) {
    const Runtime& r = _rt[i];
    JsonObject o = a.add<JsonObject>();
    o["state"] = names[r.state < 5 ? r.state : 0];
    o["text"] = r.err;
    o["sent"] = r.sent;
    o["dropped"] = r.dropped;
    if (r.state == ST_CONNECTED) o["up_s"] = (now - r.connected_ms) / 1000;
  }
  String out;
  serializeJson(d, out);
  return out;
}

bool Observer::handleCommand(const char* cmd, char* reply) {
  if (strcmp(cmd, "observer off") == 0 || strcmp(cmd, "observer on") == 0) {
    _g.enabled = cmd[10] == 'n';
    saveConfig();
    gateway.requestRestart(2000);
    snprintf(reply, 160, "Observer %s - rebooting", _g.enabled ? "on" : "off");
    return true;
  }
  if (strcmp(cmd, "observer") != 0) return false;
  if (_paused) { strcpy(reply, "Observer paused this boot (PRG at boot). 'observer off' to turn it off."); return true; }
  if (!_g.enabled) { strcpy(reply, "Observer off (turn on in web page)"); return true; }
  int on = 0, up = 0, n = 0;
  n = snprintf(reply, 160, "Observer %s:", _g.iata);
  for (int i = 0; i < OBS_SLOTS && n < 150; i++) {
    if (!_s[i].enabled) continue;
    on++;
    if (_rt[i].state == ST_CONNECTED) up++;
    n += snprintf(reply + n, 160 - n, " %d%s", i + 1, _rt[i].state == ST_CONNECTED ? "=ok" : "=down");
  }
  snprintf(reply + n, 160 - n, " (%d/%d up, %lu rx)", up, on, (unsigned long)_rx_count);
  return true;
}
