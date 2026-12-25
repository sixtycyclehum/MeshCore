#pragma once
//
// Entities wired to a pin on the board instead of an MQTT topic. They keep working with no Wi-Fi,
// no broker and no Home Assistant. Optionally shared over MQTT, where Home Assistant finds them by itself.
//
//   voltage = analog input, through two resistors (see the guide)
//   switch = output that stays on or off      button = short pulse      sensor = input, on or off
//

#include "Entities.h"

// Free on the Heltec V3 header, and not used by MeshCore (battery, GPS probe, I2C) or for USB / boot
#define PIN_CHOICES  { 2, 4, 5, 6, 7 }          // all on ADC1, so they can measure with Wi-Fi on
#define PIN_MAX_MV   3050                       // above this the reading flattens out

class Pins {
public:
  void begin();                                      // after entities.begin()
  void loop();                                       // mesh loop: pulses, auto-off, inputs
  void configure(int ent, const Entity& e);          // entity added, changed or deleted
  bool write(int ent, const char* word);             // "on" / "off" / "press"
  void fromMqtt(int ent, const char* payload);       // Home Assistant's side of a shared pin
  static bool allowed(int pin);
  static float readMv(int pin, int samples);         // averaged

private:
  struct Slot {
    bool     active;
    uint8_t  type, pin, low, boot;
    uint16_t auto_off_s, pulse_ms;
    bool     on;             // logical state
    bool     raw;            // input: last reading, waiting to settle
    uint32_t raw_at, on_at;
    bool     analog;
    float    ratio, mv, shared;
    uint32_t read_at, set_at, shared_at;
  };
  Slot _p[GW_ENTITIES];
  void drive(int ent, bool on);
  void saveLast();
};

extern Pins pins;
