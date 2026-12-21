#pragma once

#include <helpers/ui/BaseUITask.h>
#include <helpers/CommonCLI.h>

// Tempest gateway screen:
//   wake (boot / PRG press) -> Wi-Fi + radio info page at full brightness
//   -> dimmed weather pages, one every few seconds, for a few minutes -> blank.
// Single PRG press restarts the cycle; long press powers off (as stock).
class UITask : public BaseUITask {
  enum Phase : uint8_t { PH_BOOT, PH_INFO, PH_SCROLL, PH_OFF };

  int _prevBtnState;
  NodePrefs* _node_prefs;
  char _version_info[32];
  const char* _role_label;
  unsigned long _powering_off_at = 0;
  unsigned long _started_at = 0;

  Phase _phase = PH_BOOT;
  unsigned long _phase_start = 0;
  unsigned long _next_page_at = 0;
  int _page = 0;

  void startCycle();
  void setContrast(uint8_t level);
  void renderInfo();
  void renderWeather();

protected:
  long renderCurrScreen() override;

public:
  UITask(mesh::MainBoard* board, DisplayDriver* display) : BaseUITask(board, display) { }
  void begin(NodePrefs* node_prefs, const char* build_date, const char* firmware_version, const char* role_lbl);

  void loop() override;
};
