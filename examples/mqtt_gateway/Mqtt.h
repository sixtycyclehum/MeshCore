#pragma once
//
// MQTT client: entity subscriptions, commands out, this node's own status, Home Assistant discovery.
// Everything except the flags runs in the network task.
//

#include "AccessLog.h"

class Mqtt {
public:
  void loop();                          // network task
  void stop();                          // clean goodbye before a restart
  bool connected() const { return _up; }
  int  lastError() const { return _err; }        // PubSubClient state()
  void resubscribe() { _resub = true; }
  void announceLog(const LogEntry& e);           // any task: published on the next pass
  void setMeshStats(uint16_t batt_mv, uint32_t rx, uint32_t tx, int16_t noise);   // mesh loop

private:
  void onConnect();
  void subscribeAll();
  void discovery(bool on);
  void publishState();
  bool sub(const char* suffix, const char* payload, bool retain);

  volatile bool _up = false, _resub = false;
  volatile int  _err = 0;
  uint32_t _next_try = 0, _next_state = 0;
  volatile uint16_t _batt = 0;
  volatile uint32_t _rx = 0, _tx = 0, _rx_at = 0;
  volatile int16_t  _noise = 0;
  LogEntry _logq[8];                    // waiting to be announced
  uint8_t  _logn = 0;
};

extern Mqtt mqttc;
