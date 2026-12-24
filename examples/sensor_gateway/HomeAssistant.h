#pragma once
//
// Direct link to Home Assistant on the local network: no topics, no automations.
// It uses Home Assistant's own WebSocket API with an access token. A normal (non-admin) user is enough.
//
// An entity from here keeps its Home Assistant id in state_topic, an attribute name (or nothing) in
// json_key, and actions as "domain.service" or "domain.service:key=value" in the payload fields.
//

#include "Config.h"
#include <ArduinoJson.h>

class HaClient {
public:
  void begin();                                 // starts its own task on core 0
  bool connected() const { return _up; }
  const char* status() const { return _status; }
  void entitiesChanged() { _resub = true; }

  // Web page: look through Home Assistant's entities. Runs in the background; poll searchJson().
  bool   search(const char* text, const char* kind, String& err);
  String searchJson();

  void taskLoop();
  void runSearch();

  static bool validId(const char* id);          // "switch.tree"
  static bool validAction(const char* a);       // "switch.turn_on", "climate.set_hvac_mode:hvac_mode=heat"

private:
  bool open();
  void close(const char* why, uint32_t retry_ms);
  bool subscribe();
  bool send(const String& text);
  bool sendFrame(uint8_t opcode, const char* data, size_t len);
  void receive();
  bool callService(int job, const char* id, const char* action);

  volatile bool _up = false, _resub = false;
  char     _status[48] = "off";
  uint32_t _next_try = 0, _last_rx = 0, _last_ping = 0;
  uint32_t _msg_id = 0, _sub_id = 0;
  struct Call { uint32_t msg_id; int job; uint32_t ticket; };
  Call     _calls[8] = {};
  uint8_t  _call_next = 0;

  volatile bool _searching = false;
  char     _q[40] = "", _kind[10] = "";
  String   _found;                              // under the lock
};

extern HaClient ha;
