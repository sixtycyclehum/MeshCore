#pragma once
//
// Sensor gateway: Home Assistant states and commands over the mesh. Ties the modules together.
//
//   Net        Wi-Fi, set-up hotspot, NTP          (network task, core 0)
//   Mqtt       broker connection, HA discovery     (network task, core 0)
//   Web        pages and API                       (web server's task)
//   Entities   keyword <-> topics, states, telemetry
//   Commands   parses and tracks mesh commands
//   Bots       channels and status templates
//   AccessLog  permissions, limits, replay guard, log
//
// The mesh loop (core 1) never waits on the network.
//

#include "Config.h"

#define GW_CLI_SLOTS  12   // queued commands from the web console

class NodePrefs;

class Gateway {
public:
  void begin(NodePrefs* prefs);

  const char* nodeName() const;
  const char* adminPassword() const;
  bool defaultPassword() const;                    // still "password"?
  bool handleCommand(char* command, char* reply);  // "ver", "wifi ...", "mqtt", "start ota"

  // Web console: commands queued by the web task, run by the mesh loop (core 1)
  uint32_t enqueueCli(const char* cmd);            // returns id (0 = queue full)
  bool     nextCli(uint32_t& id, char* cmd);
  void     cliDone(uint32_t id, const char* reply);
  bool     cliResult(uint32_t id, bool& done, String& reply);

  String statusJson();
  String meshJson();
  bool   applyMeshJson(const char* body, size_t len, String& ids_json, String& err);
  void   requestRestart(uint32_t delay_ms) { _restart_at = (millis() + delay_ms) | 1; }

  void taskLoop();

private:
  NodePrefs* _prefs = nullptr;
  struct CliSlot { uint32_t id; uint8_t state; char cmd[160]; char reply[168]; };  // state 0 free, 1 pending, 2 done, 3 running
  CliSlot    _cli[GW_CLI_SLOTS];
  uint32_t   _cli_next_id = 1;
  volatile uint32_t _restart_at = 0;
};

extern Gateway gateway;
