#pragma once

#include <helpers/ui/BaseUITask.h>
#include <helpers/CommonCLI.h>
#include "qrcodegen.h"

// Tempest gateway screen:
//   wake (boot / PRG press) -> Wi-Fi + radio info page at full brightness
//   -> dimmed weather pages, one every few seconds, for a few minutes -> blank.
// Single PRG press restarts the cycle; long press powers off (as stock).
// While the set-up hotspot is on (no Wi-Fi yet, or Wi-Fi lost), set-up screens take over and stay:
//   Wi-Fi QR code <-> how to join by hand, "phone connected" once someone joins, then "connected"
//   with the new address. Dims after 10 min and switches to a moving reminder after 30 (OLED burn-in).
class UITask : public BaseUITask {
  enum Phase : uint8_t { PH_BOOT, PH_INFO, PH_SCROLL, PH_OFF, PH_SETUP, PH_JOINED };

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

  void reinitDisplay();
  void startCycle();
  void enterSetup();
  void renderSetup();
  void renderSetupQr(bool lost);
  void renderSetupManual(bool lost);
  void renderSetupPhone();
  void renderConnecting();
  void renderJoined();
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
