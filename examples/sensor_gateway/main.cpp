#include "Battery.h"
#include "SensorMesh.h"
#include "Bots.h"
#include "Alerts.h"
#include "Commands.h"
#include "Entities.h"
#include "Gateway.h"
#include "Mqtt.h"
#include "Net.h"
#include "Pins.h"

#define PUBLIC_CHANNEL_KEY  "8b3387e9c5cdea6ac9e5edbaa115cd72"

class MyMesh : public SensorMesh {
public:
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables)
     : SensorMesh(board, radio, ms, rng, rtc, tables),
       battery_data(12*24, 5*60)    // 24 hours worth of battery data, every 5 minutes
  {
  }

protected:
  /* ========================== sensor ========================== */
  Trigger low_batt, critical_batt;
  TimeSeriesData  battery_data;

  void onSensorDataRead() override {
    float batt_voltage = getVoltage(TELEM_CHANNEL_SELF);
    battery_data.recordData(getRTCClock(), batt_voltage);
    alertIf(batt_voltage < 3.4f, critical_batt, HIGH_PRI_ALERT, "Battery is critical!");
    alertIf(batt_voltage < 3.6f, low_batt, LOW_PRI_ALERT, "Battery is low");
  }

  int querySeriesData(uint32_t start_secs_ago, uint32_t end_secs_ago, MinMaxAvg dest[], int max_num) override {
    battery_data.calcMinMaxAvg(getRTCClock(), start_secs_ago, end_secs_ago, &dest[0], TELEM_CHANNEL_SELF, LPP_VOLTAGE);
    return 1;
  }

  bool includeMcuTemperature() override { return false; }   // the ESP32's own temp just confuses people

  void addExtraTelemetry(ClientInfo* from, CayenneLPP& telemetry) override {
    if (!from) { entities.telemetry(NULL, telemetry); return; }
    Requester r;
    fromClient(r, *from, SRC_DM, 0);
    entities.telemetry(&r, telemetry);
  }

  /* ========================== who is asking ========================== */
  static void fromClient(Requester& r, const ClientInfo& c, Source src, uint32_t timestamp) {
    memset(&r, 0, sizeof(r));
    r.src = src;
    r.admin = c.isAdmin();
    r.has_key = true;
    memcpy(r.key, c.id.pub_key, sizeof(r.key));
    r.bot = -1;
    r.timestamp = timestamp;
    r.max_len = src == SRC_CLI ? 155 : 150;
  }

  static void replyTo(ReplyTo& to, const TransportKey& scope) {
    memset(&to, 0, sizeof(to));
    static_assert(sizeof(to.scope) == sizeof(scope.key), "region key size");
    memcpy(to.scope, scope.key, sizeof(to.scope));
    to.bot = -1;
  }

  /* ========================== channel bots ========================== */
  mesh::GroupChannel bot_ch[GW_BOTS];
  bool bot_ready[GW_BOTS] = {};
  bool bot_open[GW_BOTS] = {};             // Public: anyone may be chatting there
  unsigned long bot_last_status[GW_BOTS] = {};
  unsigned long bot_last_ping[GW_BOTS] = {};
  bool bot_pinged[GW_BOTS] = {};
  bool bot_status_sent[GW_BOTS] = {};
  uint32_t bots_seen = 0;

  void setupBots() {
    for (int i = 0; i < GW_BOTS; i++) {
      Bot b;
      bot_ready[i] = false;
      if (!botGet(i, b)) continue;
      mesh::GroupChannel& ch = bot_ch[i];
      memset(&ch, 0, sizeof(ch));
      if (b.key_hex[0]) {
        if (!mesh::Utils::fromHex(ch.secret, 16, b.key_hex)) continue;                    // private channel
      } else if (strcasecmp(b.channel, "public") == 0) {
        mesh::Utils::fromHex(ch.secret, 16, PUBLIC_CHANNEL_KEY);
      } else if (b.channel[0] == '#') {
        mesh::Utils::sha256(ch.secret, 16, (const uint8_t*)b.channel, strlen(b.channel));  // hashtag channel
      } else {
        continue;
      }
      uint8_t pub[16];
      mesh::Utils::fromHex(pub, 16, PUBLIC_CHANNEL_KEY);
      bot_open[i] = memcmp(pub, ch.secret, 16) == 0;
      mesh::Utils::sha256(ch.hash, sizeof(ch.hash), ch.secret, 16);
      bot_ready[i] = true;
    }
  }

  // MeshCore decrypts a channel message with the first matching entry only, so hand back each
  // distinct channel once; onGroupDataRecv then checks every bot that uses that channel.
  int searchChannelsByHash(const uint8_t* hash, mesh::GroupChannel channels[], int max_matches) override {
    int n = 0;
    for (int i = 0; i < GW_BOTS && n < max_matches; i++) {
      if (!bot_ready[i] || memcmp(hash, bot_ch[i].hash, sizeof(bot_ch[i].hash)) != 0) continue;
      bool dup = false;
      for (int j = 0; j < n; j++) if (memcmp(channels[j].secret, bot_ch[i].secret, 16) == 0) { dup = true; break; }
      if (!dup) channels[n++] = bot_ch[i];
    }
    return n;
  }

  // "home", "!home" or "/home", nothing after it
  static bool isWord(const char* text, const char* word) {
    while (*text == ' ') text++;
    if (*text == '!' || *text == '/') text++;
    size_t n = strlen(word);
    if (n == 0 || strncasecmp(text, word, n) != 0) return false;
    for (text += n; *text; text++) if (*text != ' ') return false;
    return true;
  }

  // "@[Ann] pong, 2 hops, SNR 7.5 dB" / "@[Ann] 2 hops: 3359 > 436D, SNR 7.5 dB". The path starts at the sender's end.
  static void pingReply(const mesh::Packet* p, bool path, const char* who, char* out, size_t sz) {
    int hops = p->getPathHashCount(), hs = p->getPathHashSize();
    size_t n = who[0] ? snprintf(out, sz, "@[%s] ", who) : 0;
    if (!path) n += snprintf(out + n, sz - n, "pong, ");
    if (!hops) n += snprintf(out + n, sz - n, "heard you directly");
    else n += snprintf(out + n, sz - n, "%d hop%s", hops, hops == 1 ? "" : "s");
    for (int i = 0; path && i < hops; i++) {
      if (n > 105) { n += snprintf(out + n, sz - n, " > ..."); break; }     // the whole message has to fit in 150
      n += snprintf(out + n, sz - n, i ? " > " : ": ");
      for (int k = 0; k < hs; k++) n += snprintf(out + n, sz - n, "%02X", p->path[i * hs + k]);
    }
    snprintf(out + n, sz - n, ", SNR %.1f dB", p->getSNR());
  }

  void onGroupDataRecv(mesh::Packet* packet, uint8_t type, const mesh::GroupChannel& channel, uint8_t* data, size_t len) override {
    if (type != PAYLOAD_TYPE_GRP_TXT || len <= 5 || len >= MAX_PACKET_PAYLOAD) return;
    if ((data[4] >> 2) != 0) return;            // plain text only
    data[len] = 0;
    const char* msg = (const char*) &data[5];   // "<sender>: <text>"
    const char* sep = strstr(msg, ": ");
    const char* text = sep ? sep + 2 : msg;
    if (sep && (size_t)(sep - msg) == strlen(getNodeName()) && strncmp(msg, getNodeName(), sep - msg) == 0) return;  // our own echo

    for (int i = 0; i < GW_BOTS; i++) {
      Bot b;
      if (!bot_ready[i] || memcmp(channel.secret, bot_ch[i].secret, 16) != 0 || !botGet(i, b)) continue;
      if (b.region_only && lastRecvRegionName()[0] == 0) continue;   // only answer region-scoped requests

      TransportKey scope = replyScope(b.scope_mode, b.region);
      char reply[256];
      bool status = b.trigger[0] && isWord(text, b.trigger);
      bool list = isWord(text, "list") || isWord(text, "help");
      if (list && bot_open[i] && strchr("!/", text[strspn(text, " ")]) == NULL) continue;   // people say "help" on Public; answer "!help"
      if (status || list) {
        if (bot_status_sent[i] && millis() - bot_last_status[i] < (unsigned long)b.cooldown_s * 1000UL) continue;
        bot_last_status[i] = millis();
        bot_status_sent[i] = true;
      }
      if (status) {
        renderTemplate(b.tmpl, b.entities, reply, sizeof(reply));
        sendGroupText(bot_ch[i], reply, 1000 + (esp_random() % 3000), scope);
        continue;
      }

      bool path = isWord(text, "path");
      if (b.ping && (path || isWord(text, "ping"))) {
        int own = entities.find(path ? "path" : "ping");
        if (own < 0 || !(b.entities & (1UL << own))) {          // an entity with that name comes first
          uint32_t gap = (b.cooldown_s > 3 ? b.cooldown_s : 3) * 1000UL;
          if (bot_pinged[i] && millis() - bot_last_ping[i] < gap) continue;
          bot_last_ping[i] = millis();
          bot_pinged[i] = true;
          char who[32];
          size_t n = sep ? sep - msg : 0;
          if (n >= sizeof(who)) n = sizeof(who) - 1;
          memcpy(who, msg, n);
          who[n] = 0;
          utf8Trim(who, sizeof(who) - 1);
          pingReply(packet, path, who, reply, sizeof(reply));
          sendGroupText(bot_ch[i], reply, 1000 + (esp_random() % 3000), scope);
          continue;
        }
      }

      Requester r;
      memset(&r, 0, sizeof(r));
      r.src = SRC_CHANNEL;
      r.ping = b.ping;
      r.bot = i;
      copyStr(r.channel, sizeof(r.channel), b.channel);
      if (sep) {
        char who[32];
        size_t n = sep - msg;
        if (n >= sizeof(who)) n = sizeof(who) - 1;
        memcpy(who, msg, n);
        who[n] = 0;
        cleanText(r.name, sizeof(r.name), who);
      }
      memcpy(&r.timestamp, data, 4);
      r.exposed = b.entities;
      r.is_public = bot_open[i];
      r.can_control = b.can_control && !bot_open[i];
      size_t nl = strlen(getNodeName()) + 2;           // channel messages also carry "<node name>: "
      r.max_len = nl < 130 ? 150 - nl : 20;
      ReplyTo to;
      replyTo(to, scope);
      to.bot = i;
      if (commands.submit(r, to, text, reply, sizeof(reply)) == CMD_REPLY)
        sendGroupText(bot_ch[i], reply, list ? 1000 + (esp_random() % 3000) : 500, scope);
    }
  }

  /* ========================== DMs ========================== */
  bool handleIncomingMsg(ClientInfo& from, uint32_t timestamp, uint8_t* data, uint8_t flags, size_t len) override {
    if (!gw_cfg.dm_enabled) return false;
    const char* text = (const char*) data;
    char reply[256];
    Requester r;
    fromClient(r, from, SRC_DM, timestamp);
    ReplyTo to;
    TransportKey scope = replyScope(0);
    replyTo(to, scope);
    CmdResult res = commands.submit(r, to, text, reply, sizeof(reply));
    if (res == CMD_NOT_MINE) { commands.help(r, 1, reply, sizeof(reply)); res = CMD_REPLY; }
    if (res == CMD_REPLY) sendTextToClient(from, reply, 1500, scope);   // after our ACK goes out
    return true;                                                         // => ACK the sender's message
  }

  /* ========================== consoles ========================== */
  Source   local_src = SRC_SERIAL;
  uint32_t local_id = 0;
  bool     local_later = false;

  bool handleGatewayCommand(ClientInfo* from, uint32_t timestamp, const char* prefix, const char* command, char* reply) override {
    Requester r;
    ReplyTo to;
    if (from) {
      fromClient(r, *from, SRC_CLI, timestamp);
      replyTo(to, replyScope(0));
      copyStr(to.prefix, sizeof(to.prefix), prefix);
    } else {
      memset(&r, 0, sizeof(r));
      memset(&to, 0, sizeof(to));
      r.src = local_src;
      r.bot = to.bot = -1;
      r.max_len = 155;
      to.cli_id = local_id;
    }
    char out[256];
    CmdResult res = commands.submit(r, to, command, out, sizeof(out));
    if (res == CMD_NOT_MINE) return false;
    if (res == CMD_REPLY) { utf8Trim(out, 156); strcpy(reply, out); }
    local_later = res == CMD_PENDING;
    return true;
  }

  bool handleCustomCommand(uint32_t sender_timestamp, char* command, char* reply) override {
    // over the mesh, "ver" keeps MeshCore's own wording in case an app reads it; "ver gateway" has ours
    if (sender_timestamp && strcmp(command, "ver") == 0) return false;
    if (strcmp(command, "ver gateway") == 0) strcpy(command, "ver");
    return gateway.handleCommand(command, reply);
  }

  // answers that had to wait for Home Assistant
  void sendFinished() {
    Requester r;
    ReplyTo to;
    char text[160];
    if (!commands.poll(r, to, text, sizeof(text))) return;
    TransportKey scope;
    memcpy(scope.key, to.scope, sizeof(scope.key));
    if (r.src == SRC_WEB) {
      gateway.cliDone(to.cli_id, text);
    } else if (r.src == SRC_SERIAL) {
      Serial.print("  -> "); Serial.println(text);
    } else if (r.src == SRC_BUTTON) {
#ifdef DISPLAY_CLASS
      ui_task.showResult(text);
#endif
    } else if (r.src == SRC_CHANNEL) {
      Bot b;
      if (to.bot >= 0 && bot_ready[to.bot] && botGet(to.bot, b)) sendGroupText(bot_ch[to.bot], text, 300, scope);
    } else {
      ClientInfo* c = findClient(r.key);
      if (!c) return;                       // removed meanwhile
      if (r.src == SRC_DM) { sendTextToClient(*c, text, 300, scope); return; }
      char t[170];
      snprintf(t, sizeof(t), "%s%s", to.prefix, text);
      sendCliReply(*c, t, 300, scope);
    }
  }

  /* ========================== alerts ========================== */
  AlertMessage am;                         // the one being sent
  bool     am_busy = false;
  uint8_t  am_try = 0;
  uint32_t am_time = 0, am_ack[3] = {};
  unsigned long am_at = 0;

  // One at a time, spaced out. A DM is tried again until their radio acknowledges it, but only for people who have
  // logged in: MeshCore needs that to hear their answer.
  void sendAlerts() {
    if ((long)(millis() - am_at) < 0) return;
    if (!am_busy) {
      if (!alerts.next(am)) { am_at = millis() + 500; return; }
      if (!am.person) {
        Bot b;
        if (bot_ready[am.to] && !bot_open[am.to] && botGet(am.to, b))
          sendGroupText(bot_ch[am.to], am.text, 0, replyScope(b.scope_mode == 0 ? 1 : b.scope_mode, b.region));
        else accessLog.update(am.log_id, LOG_NOT_SENT);
        am_at = millis() + 5000;
        return;
      }
      am_busy = true;
      am_try = 0;
      am_time = getRTCClock()->getCurrentTimeUnique();
    }
    bool can_ack = findClient(am.key) != nullptr;
    if (am_try >= (can_ack ? 3 : 1)) {
      am_busy = false;
      if (can_ack) accessLog.update(am.log_id, LOG_UNCONFIRMED);
      return;
    }
    uint8_t data[5 + 160], secret[PUB_KEY_SIZE];
    size_t n = strlen(am.text);
    if (n > 150) { utf8Trim(am.text, 150); n = strlen(am.text); }
    memcpy(data, &am_time, 4);
    data[4] = (TXT_TYPE_PLAIN << 2) | am_try;
    memcpy(&data[5], am.text, n);
    mesh::Utils::sha256((uint8_t*)&am_ack[am_try], 4, data, 5 + n, self_id.pub_key, PUB_KEY_SIZE);
    am_try++;
    self_id.calcSharedSecret(secret, am.key);
    auto pkt = createDatagram(PAYLOAD_TYPE_TXT_MSG, mesh::Identity(am.key), secret, data, 5 + n);
    if (pkt) sendFloodScoped(replyScope(1), pkt, 0, getNodePrefs()->path_hash_mode + 1);
    am_at = millis() + (can_ack ? 15000 : 5000);
  }

  bool alertAck(uint32_t ack) {
    for (int i = 0; am_busy && i < am_try; i++) if (am_ack[i] == ack) {
      am_busy = false;
      am_at = millis() + 3000;
      accessLog.update(am.log_id, LOG_CONFIRMED);
      return true;
    }
    return false;
  }

  void onAckRecv(mesh::Packet* packet, uint32_t ack) override {
    if (alertAck(ack)) packet->markDoNotRetransmit();       // it was for us
    else SensorMesh::onAckRecv(packet, ack);
  }

  // the answer to a flooded DM comes back as a path, with the acknowledgement tucked inside
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override {
    uint32_t ack;
    if (extra_type == PAYLOAD_TYPE_ACK && extra_len >= 4) { memcpy(&ack, extra, 4); alertAck(ack); }
    return SensorMesh::onPeerPathRecv(packet, sender_idx, secret, path, path_len, extra_type, extra, extra_len);
  }

public:
  void setLocalConsole(Source src, uint32_t id) { local_src = src; local_id = id; local_later = false; }
  bool replyComesLater() const { return local_later; }

  void gatewayLoop() {
    if (bots_seen != botsVersion()) { bots_seen = botsVersion(); setupBots(); }   // bots were edited
    sendFinished();
    pins.loop();
    alerts.loop();
    sendAlerts();
    static unsigned long next_batt = 0;
    if ((long)(millis() - next_batt) >= 0) { next_batt = millis() + 10000; batterySample(board.getBattMilliVolts()); }
    static unsigned long next_stats = 0;
    if ((long)(millis() - next_stats) >= 0) {
      next_stats = millis() + 30000;
      mqttc.setMeshStats(board.getBattMilliVolts(), getNumRecvFlood() + getNumRecvDirect(),
                         getNumSentFlood() + getNumSentDirect(), _radio->getNoiseFloor());
    }
  }
};

StdRNG fast_rng;
SimpleMeshTables tables;

MyMesh the_mesh(board, radio_driver, *new ArduinoMillis(), fast_rng, rtc_clock, tables);

void halt() {
  while (1) ;
}

static char command[160];

void setup() {
  Serial.begin(115200);
  delay(1000);

  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  if (display.begin()) {
    display.startFrame();
    display.print("Please wait...");
    display.endFrame();
  }
#endif

  if (!radio_init()) { halt(); }

  fast_rng.begin(radio_driver.getRngSeed());

  FILESYSTEM* fs;
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  InternalFS.begin();
  fs = &InternalFS;
  IdentityStore store(InternalFS, "");
#elif defined(ESP32)
  SPIFFS.begin(true);
  fs = &SPIFFS;
  IdentityStore store(SPIFFS, "/identity");
#elif defined(RP2040_PLATFORM)
  LittleFS.begin();
  fs = &LittleFS;
  IdentityStore store(LittleFS, "/identity");
  store.begin();
#else
  #error "need to define filesystem"
#endif
  if (!store.load("_main", the_mesh.self_id)) {
    MESH_DEBUG_PRINTLN("Generating new keypair");
    the_mesh.self_id = radio_new_identity();   // create new random identity
    int count = 0;
    while (count < 10 && (the_mesh.self_id.pub_key[0] == 0x00 || the_mesh.self_id.pub_key[0] == 0xFF)) {  // reserved id hashes
      the_mesh.self_id = radio_new_identity(); count++;
    }
    store.save("_main", the_mesh.self_id);
  }

  Serial.print("Sensor ID: ");
  mesh::Utils::printHex(Serial, the_mesh.self_id.pub_key, PUB_KEY_SIZE); Serial.println();

  command[0] = 0;

  sensors.begin();

  the_mesh.begin(fs);

  board.setInhibitSleep(true);   // Wi-Fi gateway stays awake
  gateway.begin(the_mesh.getNodePrefs());

#ifdef DISPLAY_CLASS
  ui_task.begin(the_mesh.getNodePrefs(), FIRMWARE_BUILD_DATE, FIRMWARE_VERSION, "< Sensor >");
#endif

  // send out initial zero hop Advertisement to the mesh
#if ENABLE_ADVERT_ON_BOOT == 1
  the_mesh.sendSelfAdvertisement(16000, false);
#endif
}

void loop() {
  int len = strlen(command);
  // `command` must stay NUL-terminated within its bounds. If it ever isn't,
  // strlen() above can return >= sizeof(command) and the loop below would then
  // index past the buffer, so clamp defensively.
  if (len >= (int)sizeof(command)) {
    command[0] = 0;
    len = 0;
  }
  while (Serial.available() && len < sizeof(command)-1) {
    char c = Serial.read();
    if (c != '\n') {
      command[len++] = c;
      command[len] = 0;
    }
    Serial.print(c);
  }
  if (len == sizeof(command)-1) {  // buffer full: treat as a completed line
    command[sizeof(command)-2] = '\r';  // place end-of-line marker inside the buffer
    command[sizeof(command)-1] = 0;     // keep the buffer NUL-terminated
  }

  if (len > 0 && command[len - 1] == '\r') {  // received complete line
    command[len - 1] = 0;  // replace newline with C string null terminator
    char reply[160];
    reply[0] = 0;
    the_mesh.setLocalConsole(SRC_SERIAL, 0);
    the_mesh.handleCommand(NULL, 0, command, reply);  // NOTE: there is no sender_timestamp via serial!
    if (reply[0]) {
      Serial.print("  -> "); Serial.println(reply);
    }

    command[0] = 0;  // reset command buffer
  }

  board.loop();   // let the board feed its watchdog, run periodic housekeeping

  // run one queued command from the web console per pass
  {
    uint32_t cli_id;
    char cli_cmd[160];
    if (gateway.nextCli(cli_id, cli_cmd)) {
      char cli_reply[160];
      cli_reply[0] = 0;
      the_mesh.setLocalConsole(SRC_WEB, cli_id);
      the_mesh.handleCommand(NULL, 0, cli_cmd, cli_reply);   // same as typing it on serial
      if (!the_mesh.replyComesLater()) gateway.cliDone(cli_id, cli_reply);
    }
  }

  // keep the mesh clock right from NTP (only ever moves it forward)
  uint32_t ntp = net.takeNtpTime();
  if (ntp && rtc_clock.getCurrentTime() + 30 < ntp) {
    rtc_clock.setCurrentTime(ntp);
  }

  the_mesh.loop();
  the_mesh.gatewayLoop();
  sensors.loop();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif
}
