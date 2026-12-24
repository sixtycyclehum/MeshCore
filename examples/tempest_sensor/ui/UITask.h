#pragma once

#include <helpers/ui/BaseUITask.h>
#include <helpers/CommonCLI.h>
#include "qrcodegen.h"

// Tempest gateway screen:
//   wake (boot / PRG press) -> weather pages, one every few seconds, bright at first, then dimmed,
//   for a few minutes -> blank.
// PRG: wakes the screen, or shows the next page straight away. Double press: Wi-Fi + radio info
// page for a few seconds, then back to the weather. Long press powers off (as stock).
// While the set-up hotspot is on (no Wi-Fi yet, or Wi-Fi lost), set-up screens take over and stay:
//   Wi-Fi QR code <-> how to join by hand, "phone connected" once someone joins, then "connected"
//   -> the info page with the new address. Dims after 10 min and switches to a moving reminder after 30 (OLED burn-in).
class UITask : public BaseUITask {
  enum Phase : uint8_t { PH_BOOT, PH_INFO, PH_SCROLL, PH_OFF, PH_SETUP };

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

  // set-up screens
  unsigned long _setup_activity = 0;   // last PRG press / phone joining
  unsigned long _setup_page_at = 0;
  uint8_t _setup_page = 0;
  int _ap_clients = 0;
  unsigned long _clients_checked = 0;
  bool _setup_dim = false;
  char _qr_text[80] = "";
  uint8_t _qr[qrcodegen_BUFFER_LEN_FOR_VERSION(3)];   // 107 bytes

  // PRG presses, read straight off the pin so a single press acts at once (the button helper holds
  // clicks back while it waits to see if a double click is coming)
  bool _btn_down = false;
  unsigned long _btn_edge_at = 0;
  unsigned long _last_press_at = 0;
  bool _last_press_advanced = false;
  unsigned long _bright_until = 0;     // weather pages: full brightness until then, then dimmed
  bool _dimmed = false;
  uint8_t _radio_was = 0;             // Wi-Fi connected / hotspot on, last seen
  unsigned long _reinit_at = 0;        // re-init the panel then (0 = not pending)

  void onPress(unsigned long now);
  void showInfo();
  void reinitDisplay();
  void startCycle();
  void enterSetup();
  void renderSetup();
  void renderSetupQr(bool lost);
  void renderSetupManual(bool lost);
  void renderSetupPhone();
  void renderConnecting();
  void renderSaver();
  void titleBar(const char* text);
  void pageDots(int n, int cur, int x, int y);
  bool buildQr();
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
