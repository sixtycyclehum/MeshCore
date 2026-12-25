#pragma once

#include <helpers/ui/BaseUITask.h>
#include <helpers/CommonCLI.h>

// Sensor gateway screen and PRG button:
//   wake -> Wi-Fi + radio info page -> dimmed entity pages, one every few seconds -> blank.
//   Press: next page. The scrolling waits while you're using it.
//   Double-tap: the info page, from anywhere.
//   Hold:  on an entity, do what the bottom line says; on the info page, power off.
//   On a blank screen any press only wakes it, so a bump can't switch anything.
class UITask : public BaseUITask {
  enum Phase : uint8_t { PH_BOOT, PH_INFO, PH_SCROLL, PH_BROWSE, PH_OFF };

  NodePrefs* _node_prefs;
  char _version_info[32];
  const char* _role_label;
  unsigned long _powering_off_at = 0;
  unsigned long _started_at = 0;

  Phase _phase = PH_BOOT;
  unsigned long _phase_start = 0;
  unsigned long _next_page_at = 0;
  int _ent = -1;                       // entity on the screen (slot number)

  // PRG
  bool _btn = false, _btn_raw = false, _btn_used = false;
  unsigned long _btn_raw_at = 0, _btn_down_at = 0, _last_input = 0;

  // answer to a held press
  char _toast[64] = "";
  unsigned long _toast_until = 0;
  int  _toast_ent = -1;                // the page it belongs to
  bool _waiting = false;               // for Home Assistant or MQTT to confirm
  int  _act_ent = -1;
  char _hold_word[12] = "";            // what the page offered when PRG went down
  int  _confirm_ent = -1;
  char _confirm_word[12] = "";
  unsigned long _confirm_until = 0;

  void startCycle();
  void browse(int ent);
  void nextPage();
  void hold();
  void act(const char* word);
  void toast(const char* text, unsigned long ms);
  bool confirming(const char* word) const;
  void checkButton();
  void setContrast(uint8_t level);
  void renderInfo();
  void renderEntities();
  void renderToast();
  int  holdPercent() const;            // 0-100 while PRG is held on something that acts

protected:
  long renderCurrScreen() override;

public:
  UITask(mesh::MainBoard* board, DisplayDriver* display) : BaseUITask(board, display) { }
  void begin(NodePrefs* node_prefs, const char* build_date, const char* firmware_version, const char* role_lbl);
  void showResult(const char* text);   // late answer to a held press

  void loop() override;
};
