#pragma once
//
// Wi-Fi, the set-up hotspot and NTP. Runs in the network task.
//

#include "Config.h"

class Net {
public:
  void begin();
  void loop();
  bool up() const;
  bool apActive() const { return _ap; }
  const char* apName() const { return _ap_name; }
  uint32_t takeNtpTime();                               // mesh loop: non-zero when there's a time to pass on
  void displayLines(char* wifi, char* ip, size_t sz);   // for the OLED
  void statusText(char* out, size_t sz);                // "wifi" command

private:
  bool     _ap = false;
  char     _ap_name[24];
  uint32_t _down_since = 0, _up_since = 0, _next_ntp = 0;
  bool     _ntp_started = false;
  volatile uint32_t _ntp_time = 0;
};

extern Net net;
