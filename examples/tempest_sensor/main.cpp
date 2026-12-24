#include "SensorMesh.h"
#include "Gateway.h"
#include "Observer.h"

class MyMesh : public SensorMesh {
public:
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables)
     : SensorMesh(board, radio, ms, rng, rtc, tables), 
       battery_data(12*24, 5*60),   // 24 hours worth of battery data, every 5 minutes
       temp_data(12*24, 5*60),      // 24 hours of Tempest temperature
       gust_data(12*24, 5*60)       // 24 hours of Tempest wind gust
  {
  }

protected:
  /* ========================== custom logic here ========================== */
  Trigger low_batt, critical_batt;
  TimeSeriesData  battery_data, temp_data, gust_data;

  void onSensorDataRead() override {
    float batt_voltage = getVoltage(TELEM_CHANNEL_SELF);

    battery_data.recordData(getRTCClock(), batt_voltage);   // record battery

    TempestData t;
    if (gateway.getTempest(t)) {
      temp_data.recordData(getRTCClock(), t.temp_c);
      gust_data.recordData(getRTCClock(), gateway.windToUnits(t.wind_gust_ms));
    }
    alertIf(batt_voltage < 3.4f, critical_batt, HIGH_PRI_ALERT, "Battery is critical!");
    alertIf(batt_voltage < 3.6f, low_batt, LOW_PRI_ALERT, "Battery is low");
  }

  int querySeriesData(uint32_t start_secs_ago, uint32_t end_secs_ago, MinMaxAvg dest[], int max_num) override {
    battery_data.calcMinMaxAvg(getRTCClock(), start_secs_ago, end_secs_ago, &dest[0], TELEM_CHANNEL_SELF, LPP_VOLTAGE);
    if (max_num < 3) return 1;
    uint8_t T = gateway.tempestChannel();
    temp_data.calcMinMaxAvg(getRTCClock(), start_secs_ago, end_secs_ago, &dest[1], T, LPP_TEMPERATURE);
    gust_data.calcMinMaxAvg(getRTCClock(), start_secs_ago, end_secs_ago, &dest[2], T + 2, LPP_ANALOG_INPUT);
    return 3;
  }

  void addExtraTelemetry(uint8_t requester_permissions, CayenneLPP& telemetry) override {
    gateway.addTelemetry(requester_permissions, telemetry);
  }

  bool includeMcuTemperature() override { return false; }

  // every received packet -> observer hosts (LetsMesh, MeshMapper, your broker ...)
  void logRx(mesh::Packet* pkt, int len, float score) override {
    observer.onRx(pkt, len, pkt->getSNR(), _radio->getLastRSSI(), score, _radio->getEstAirtimeFor(len));
  }   // the ESP32's own temp just confuses people

  /* ---------- weather replies: channel bots and DMs ---------- */
  mesh::GroupChannel bot_ch[GW_BOTS];
  bool bot_ready[GW_BOTS] = {};
  unsigned long bot_last_reply[GW_BOTS] = {};
  bool bot_replied_once[GW_BOTS] = {};

  // "wx", "!wx", "/wx", "wx coleman" ... -> true if it's for us. filter gets the text after the trigger.
  static bool matchTrigger(const char* text, const char* trigger, const char*& filter) {
    while (*text == ' ') text++;
    if (*text == '!' || *text == '/') text++;
    size_t n = strlen(trigger);
    if (n == 0 || strncasecmp(text, trigger, n) != 0) return false;
    if (text[n] != 0 && text[n] != ' ') return false;     // "wxyz" isn't "wx"
    filter = &text[n];
    while (*filter == ' ') filter++;
    return true;
  }
  static bool containsNoCase(const char* hay, const char* needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++) if (strncasecmp(hay, needle, n) == 0) return true;
    return false;
  }

public:
  void setupBot() {
    for (int i = 0; i < GW_BOTS; i++) {
      const ChannelBot& b = gateway.bot(i);
      bot_ready[i] = false;
      if (!b.enabled) continue;
      mesh::GroupChannel& ch = bot_ch[i];
      memset(&ch, 0, sizeof(ch));
      if (b.key_hex[0]) {
        if (!mesh::Utils::fromHex(ch.secret, 16, b.key_hex)) continue;          // private channel
      } else if (strcasecmp(b.channel, "public") == 0) {
        mesh::Utils::fromHex(ch.secret, 16, "8b3387e9c5cdea6ac9e5edbaa115cd72");   // MeshCore Public channel
      } else if (b.channel[0] == '#') {
        mesh::Utils::sha256(ch.secret, 16, (const uint8_t*)b.channel, strlen(b.channel));  // hashtag channel
      } else {
        continue;
      }
      mesh::Utils::sha256(ch.hash, sizeof(ch.hash), ch.secret, 16);
      bot_ready[i] = true;
    }
  }

protected:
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

  void onGroupDataRecv(mesh::Packet* packet, uint8_t type, const mesh::GroupChannel& channel, uint8_t* data, size_t len) override {
    if (type != PAYLOAD_TYPE_GRP_TXT || len <= 5) return;
    if ((data[4] >> 2) != 0) return;            // plain text only
    data[len] = 0;
    const char* msg = (const char*) &data[5];   // "<sender>: <text>"
    const char* sep = strstr(msg, ": ");
    const char* text = sep ? sep + 2 : msg;
    if (sep && (size_t)(sep - msg) == strlen(getNodeName()) && strncmp(msg, getNodeName(), sep - msg) == 0) return;  // our own echo

    for (int i = 0; i < GW_BOTS; i++) {
      if (!bot_ready[i] || memcmp(channel.secret, bot_ch[i].secret, 16) != 0) continue;
      const ChannelBot& b = gateway.bot(i);
      const char* filter;
      if (!matchTrigger(text, b.trigger, filter)) continue;
      if (*filter && !containsNoCase(gateway.locationName(), filter) && !containsNoCase(getNodeName(), filter)) continue;  // asked another station
      if (b.region_only && lastRecvRegionName()[0] == 0) continue;   // only answer region-scoped requests
      if (bot_replied_once[i] && millis() - bot_last_reply[i] < (unsigned long)b.cooldown_s * 1000UL) continue;

      char reply[GW_TEMPLATE_LEN + 32];
      gateway.renderTemplate(b.tmpl, reply, sizeof(reply));
      // random 2-8 s wait, so several stations answering the same request don't all key up together
      sendGroupText(bot_ch[i], reply, 2000 + (esp_random() % 6000), b.scope_mode, b.region);
      bot_last_reply[i] = millis();
      bot_replied_once[i] = true;
    }
  }

  bool handleIncomingMsg(ClientInfo& from, uint32_t timestamp, uint8_t* data, uint8_t flags, size_t len) override {
    const GatewayConfig& c = gateway.config();
    if (!c.dm_enabled) return false;
    const char* text = (const char*) data;
    const char* filter;
    char reply[GW_TEMPLATE_LEN + 32];

    int bot = -1;   // first enabled bot whose trigger matches
    for (int i = 0; i < GW_BOTS && bot < 0; i++) {
      if (gateway.bot(i).enabled && matchTrigger(text, gateway.bot(i).trigger, filter)) bot = i;
    }
    bool generic = matchTrigger(text, "wx", filter) || matchTrigger(text, "weather", filter);

    if (generic && (c.dm_template[0] || bot < 0)) {
      gateway.renderTemplate(c.dm_template, reply, sizeof(reply));      // DM template (or default)
    } else if (bot >= 0) {
      gateway.renderTemplate(gateway.bot(bot).tmpl, reply, sizeof(reply));   // that bot's reply
    } else {
      // help: list the words we answer
      int n = snprintf(reply, sizeof(reply), "%s weather station. Send: wx", gateway.locationName());
      for (int i = 0; i < GW_BOTS && n > 0 && n < (int)sizeof(reply) - 20; i++) {
        const ChannelBot& b = gateway.bot(i);
        if (!b.enabled || !strcasecmp(b.trigger, "wx") || !strcasecmp(b.trigger, "weather")) continue;
        bool dup = false;
        for (int j = 0; j < i; j++) if (gateway.bot(j).enabled && !strcasecmp(gateway.bot(j).trigger, b.trigger)) dup = true;
        if (!dup) n += snprintf(reply + n, sizeof(reply) - n, ", %s", b.trigger);
      }
    }
    sendTextToClient(from, reply, 1500);   // flood, after our ACK goes out
    return true;                            // => ACK the sender's message
  }

  bool handleCustomCommand(uint32_t sender_timestamp, char* command, char* reply) override {
    if (strcmp(command, "factory reset") == 0 || strcmp(command, "factory reset gateway") == 0) {
      if (sender_timestamp != 0) {   // over the mesh: refuse, a remote wipe would lock the owner out
        strcpy(reply, "Factory reset only works from serial or the web page");
      } else {
        bool all = command[13] == 0;
        gateway.requestFactoryReset(all);
        strcpy(reply, all ? "Factory reset: erasing everything and rebooting" : "Resetting gateway settings and rebooting");
      }
      return true;
    }
    return gateway.handleCommand(command, reply) || observer.handleCommand(command, reply);   // wx, wifi, observer ...
  }

public:
  void doFactoryReset(bool mesh_too) {
    gateway.eraseSettings();          // Wi-Fi, Tempest, MQTT, bots, observer, screen
    if (mesh_too) formatFileSystem(); // identity, name, radio, passwords, logins (like MeshCore's 'erase')
    delay(500);
    ESP.restart();
  }
  /* ======================================================================= */
};

StdRNG fast_rng;
SimpleMeshTables tables;

MyMesh the_mesh(board, radio_driver, *new ArduinoMillis(), fast_rng, rtc_clock, tables);

void halt() {
  while (1) ;
}

static char command[160];

#ifdef DISPLAY_CLASS
// Warm resets (USB flashing, restart, factory reset) can catch the OLED mid-transfer or still half
// powered, and it then ignores its start-up commands: a dark screen until the board is unplugged.
// Free the I2C bus, let the panel's power drain and hold it in reset, then start it normally.
static void oledColdStart() {
#if defined(PIN_BOARD_SDA) && defined(PIN_BOARD_SCL)
  Wire.end();
  pinMode(PIN_BOARD_SDA, INPUT_PULLUP);
  pinMode(PIN_BOARD_SCL, OUTPUT_OPEN_DRAIN);
  for (int i = 0; i < 9 && digitalRead(PIN_BOARD_SDA) == LOW; i++) {   // clock out a stuck byte
    digitalWrite(PIN_BOARD_SCL, LOW);  delayMicroseconds(5);
    digitalWrite(PIN_BOARD_SCL, HIGH); delayMicroseconds(5);
  }
  pinMode(PIN_BOARD_SDA, OUTPUT_OPEN_DRAIN);                            // then a STOP
  digitalWrite(PIN_BOARD_SDA, LOW);  delayMicroseconds(5);
  digitalWrite(PIN_BOARD_SCL, HIGH); delayMicroseconds(5);
  digitalWrite(PIN_BOARD_SDA, HIGH); delayMicroseconds(5);
  Wire.begin(PIN_BOARD_SDA, PIN_BOARD_SCL);
#endif
#if PIN_OLED_RESET >= 0
  pinMode(PIN_OLED_RESET, OUTPUT);
  digitalWrite(PIN_OLED_RESET, LOW);
#endif
  delay(150);   // panel power is off since board.begin(); let it drain
}
#endif

void setup() {
  Serial.begin(115200);
  delay(1000);

  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  oledColdStart();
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
  observer.begin(&the_mesh.self_id, the_mesh.getNodePrefs());   // before the gateway task starts using it
  gateway.begin(the_mesh.getNodePrefs());
  the_mesh.setupBot();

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
      the_mesh.handleCommand(NULL, 0, cli_cmd, cli_reply);   // same as typing it on serial
      gateway.cliDone(cli_id, cli_reply);
    }
  }

  // factory reset requested from the web page or console
  if (uint8_t fr = gateway.takeFactoryReset()) the_mesh.doFactoryReset(fr == 2);

  // keep the mesh clock right from NTP (only ever moves it forward)
  uint32_t ntp = gateway.takeNtpTime();
  if (ntp && rtc_clock.getCurrentTime() + 30 < ntp) {
    rtc_clock.setCurrentTime(ntp);
  }

  the_mesh.loop();
  sensors.loop();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif
}
