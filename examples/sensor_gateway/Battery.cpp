#include "Battery.h"

static volatile uint16_t _mv = 0;

void batterySample(uint16_t mv) {
  // a big step is a battery or USB being plugged in: show it straight away
  int d = (int)mv - _mv;
  _mv = (d > 150 || d < -150) ? mv : _mv + d / 4;
}

uint16_t batteryMv() { uint16_t v = _mv; return v < 2500 ? 0 : v; }

int batteryPercent() {
  // usual resting voltages of a lithium-ion cell; mostly flat in the middle, so a straight line would mislead
  static const struct { uint16_t mv; uint8_t pct; } T[] = {
    {3300, 0}, {3450, 5}, {3680, 10}, {3740, 20}, {3770, 30}, {3790, 40}, {3820, 50},
    {3870, 60}, {3920, 70}, {3980, 80}, {4060, 90}, {4170, 100} };
  const int n = sizeof(T) / sizeof(T[0]);
  int mv = batteryMv();
  if (!mv) return -1;
  if (mv <= T[0].mv) return 0;
  for (int i = 1; i < n; i++) if (mv < T[i].mv) {
    float p = T[i-1].pct + (float)(mv - T[i-1].mv) * (T[i].pct - T[i-1].pct) / (T[i].mv - T[i-1].mv);
    return (int)(p / 5 + 0.5f) * 5;
  }
  return 100;
}
