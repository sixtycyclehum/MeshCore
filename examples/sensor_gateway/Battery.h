#pragma once
#include <stdint.h>

// The board's own lithium cell, for the web page and the screen. (12 V batteries on a pin are entities: see Pins.)
// The board can't tell charging or USB power apart from a full battery, so neither can this.
void batterySample(uint16_t mv);   // mesh loop, every 10 s
uint16_t batteryMv();              // smoothed; 0 = no battery
int batteryPercent();              // to the nearest 5, -1 = no battery
