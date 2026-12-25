#include "UITask.h"
#include "target.h"
#include <Arduino.h>
#include <Wire.h>
#include <helpers/CommonCLI.h>
#include "../Battery.h"
#include "../Commands.h"
#include "../Config.h"
#include "../Entities.h"
#include "../Net.h"

#ifndef USER_BTN_PRESSED
#define USER_BTN_PRESSED LOW
#endif

#define BOOT_SCREEN_MILLIS   4000   // 4 seconds
#define POWEROFF_DELAY       3000
#define HOLD_MILLIS          900
#define HOLD_SHOW_MILLIS     200    // a normal press doesn't flash the progress bar
#define DEBOUNCE_MILLIS      25
#define DOUBLE_TAP_MILLIS    280    // from one press to the next; slower is two steps
#define BROWSE_MILLIS        20000  // back to scrolling after this long without a press
#define CONFIRM_MILLIS       8000
#define FULL_CONTRAST        0xCF   // SSD1306 power-on default

// 'meshcore', 128x13px
static const uint8_t meshcore_logo [] PROGMEM = {
    0x3c, 0x01, 0xe3, 0xff, 0xc7, 0xff, 0x8f, 0x03, 0x87, 0xfe, 0x1f, 0xfe, 0x1f, 0xfe, 0x1f, 0xfe, 
    0x3c, 0x03, 0xe3, 0xff, 0xc7, 0xff, 0x8e, 0x03, 0x8f, 0xfe, 0x3f, 0xfe, 0x1f, 0xff, 0x1f, 0xfe, 
    0x3e, 0x03, 0xc3, 0xff, 0x8f, 0xff, 0x0e, 0x07, 0x8f, 0xfe, 0x7f, 0xfe, 0x1f, 0xff, 0x1f, 0xfc, 
    0x3e, 0x07, 0xc7, 0x80, 0x0e, 0x00, 0x0e, 0x07, 0x9e, 0x00, 0x78, 0x0e, 0x3c, 0x0f, 0x1c, 0x00, 
    0x3e, 0x0f, 0xc7, 0x80, 0x1e, 0x00, 0x0e, 0x07, 0x1e, 0x00, 0x70, 0x0e, 0x38, 0x0f, 0x3c, 0x00, 
    0x7f, 0x0f, 0xc7, 0xfe, 0x1f, 0xfc, 0x1f, 0xff, 0x1c, 0x00, 0x70, 0x0e, 0x38, 0x0e, 0x3f, 0xf8, 
    0x7f, 0x1f, 0xc7, 0xfe, 0x0f, 0xff, 0x1f, 0xff, 0x1c, 0x00, 0xf0, 0x0e, 0x38, 0x0e, 0x3f, 0xf8, 
    0x7f, 0x3f, 0xc7, 0xfe, 0x0f, 0xff, 0x1f, 0xff, 0x1c, 0x00, 0xf0, 0x1e, 0x3f, 0xfe, 0x3f, 0xf0, 
    0x77, 0x3b, 0x87, 0x00, 0x00, 0x07, 0x1c, 0x0f, 0x3c, 0x00, 0xe0, 0x1c, 0x7f, 0xfc, 0x38, 0x00, 
    0x77, 0xfb, 0x8f, 0x00, 0x00, 0x07, 0x1c, 0x0f, 0x3c, 0x00, 0xe0, 0x1c, 0x7f, 0xf8, 0x38, 0x00, 
    0x73, 0xf3, 0x8f, 0xff, 0x0f, 0xff, 0x1c, 0x0e, 0x3f, 0xf8, 0xff, 0xfc, 0x70, 0x78, 0x7f, 0xf8, 
    0xe3, 0xe3, 0x8f, 0xff, 0x1f, 0xfe, 0x3c, 0x0e, 0x3f, 0xf8, 0xff, 0xfc, 0x70, 0x3c, 0x7f, 0xf8, 
    0xe3, 0xe3, 0x8f, 0xff, 0x1f, 0xfc, 0x3c, 0x0e, 0x1f, 0xf8, 0xff, 0xf8, 0x70, 0x3c, 0x7f, 0xf8, 
};

void UITask::begin(NodePrefs* node_prefs, const char* build_date, const char* firmware_version, const char* role_lbl) {
  _started_at = millis();
  _auto_off = millis() + 60000;
  _node_prefs = node_prefs;
  _display->turnOn();
  _phase = PH_BOOT;

#if defined(PIN_USER_BTN) && defined(DISPLAY_CLASS)
  user_btn.begin();
#endif

  // strip off dash and commit hash: v1.2.3-abcdef -> v1.2.3
  char *version = strdup(firmware_version);
  char *dash = strchr(version, '-');
  if (dash) *dash = 0;
  snprintf(_version_info, sizeof(_version_info), "%s (%s)", version, build_date);
  free(version);

  _role_label = role_lbl;
}

// SSD1306 "set contrast" (0x81) sent straight to the panel; the driver has no brightness call
void UITask::setContrast(uint8_t level) {
#ifdef DISPLAY_ADDRESS
  Wire.beginTransmission(DISPLAY_ADDRESS);
  Wire.write(0x00);   // control byte: command stream
  Wire.write(0x81);
  Wire.write(level);
  Wire.endTransmission();
#endif
}

void UITask::startCycle() {
  _display->turnOn();
  setContrast(FULL_CONTRAST);
  _phase = PH_INFO;
  _phase_start = millis();
  _ent = -1;
  _confirm_ent = -1;
  _next_refresh = 0;   // redraw now
}

/* ------------------------------------------------------------------ pages */

static OledPage pages[GW_ENTITIES];

// position of the page showing `ent`, or of the first one after it
static int pageFor(int n, int ent) {
  int at = entities.rankOf(ent);            // -1 = before all of them
  for (int i = 0; i < n; i++) if (entities.rankOf(pages[i].ent) >= at) return i;
  return 0;
}

void UITask::browse(int ent) {
  setContrast(FULL_CONTRAST);
  _phase = PH_BROWSE;
  _ent = ent;
  _confirm_ent = -1;
  _next_refresh = 0;
}

void UITask::nextPage() {
  int n = entities.oledPages(pages, GW_ENTITIES, true);
  if (_phase == PH_INFO) { browse(n ? pages[0].ent : -1); return; }
  int at = entities.rankOf(_ent);
  for (int i = 0; i < n; i++) if (entities.rankOf(pages[i].ent) > at) { browse(pages[i].ent); return; }
  startCycle();        // past the last one: the info page again
}

/* ------------------------------------------------------------------ holding PRG */

void UITask::toast(const char* text, unsigned long ms) {
  copyStr(_toast, sizeof(_toast), text);
  _toast_until = millis() + ms;
  _toast_ent = _ent;
  _next_refresh = 0;
}

void UITask::showResult(const char* text) {
  _waiting = false;
  if (_ent != _act_ent) {                      // moved on meanwhile: say what it's about, name and all
    if (_ent >= 0) toast(text, 5000);
    return;
  }
  const char* tail = strstr(text, ": ");
  tail = tail ? tail + 2 : text;
  char st[64];
  entities.stateText(_ent, st, sizeof(st));
  if (strcmp(tail, st) == 0) { _toast_until = 0; _next_refresh = 0; return; }   // the page itself shows it
  toast(tail, 5000);
}

bool UITask::confirming(const char* word) const {
  return _confirm_ent == _ent && _ent >= 0 && (long)(_confirm_until - millis()) > 0 && strcmp(_confirm_word, word) == 0;
}

void UITask::act(const char* word) {
  char kw[16];
  uint8_t source;
  EntityValue v;
  if (!entities.command(_ent, word, source, v, kw, sizeof(kw))) return;
  _act_ent = _ent;
  Requester r;
  ReplyTo to;
  memset(&r, 0, sizeof(r));
  memset(&to, 0, sizeof(to));
  r.src = SRC_BUTTON;
  r.bot = to.bot = -1;
  r.max_len = 80;
  char cmd[32], reply[100];
  snprintf(cmd, sizeof(cmd), "%s.%s", kw, word);
  CmdResult res = commands.submit(r, to, cmd, reply, sizeof(reply));
  if (res == CMD_PENDING) { _waiting = true; toast("Sending...", 65000); }
  else if (res == CMD_REPLY) showResult(reply);
}

void UITask::hold() {
  if (_phase == PH_INFO) {
    Serial.println("Powering Off");
    _powering_off_at = millis() + POWEROFF_DELAY;
    _next_refresh = 0;
    return;
  }
  if (_phase != PH_BROWSE || !gw_cfg.oled_control || _waiting) return;
  char word[12];
  Entities::Hold h = entities.holdAction(_ent, word, sizeof(word));
  if (strcmp(word, _hold_word) != 0) return;   // it changed while PRG was down: not what they meant any more
  switch (h) {
    case Entities::HOLD_NOTHING: return;
    case Entities::HOLD_PIN:     toast("Needs a PIN: use the mesh or web page", 4000); return;
    case Entities::HOLD_UNSURE:  toast("Can't tell its state, so not touching it", 4000); return;
    case Entities::HOLD_CONFIRM:
      if (!confirming(word)) {
        _confirm_ent = _ent;
        copyStr(_confirm_word, sizeof(_confirm_word), word);
        _confirm_until = millis() + CONFIRM_MILLIS;
        _next_refresh = 0;
        return;
      }
      break;
    default: break;
  }
  _confirm_ent = -1;
  act(word);
}

int UITask::holdPercent() const {
  if (!_btn || _btn_used) return 0;
  unsigned long t = millis() - _btn_down_at;
  if (t < HOLD_SHOW_MILLIS) return 0;
  if (_phase == PH_BROWSE) {
    char w[12];
    if (!gw_cfg.oled_control || _waiting || entities.holdAction(_ent, w, sizeof(w)) == Entities::HOLD_NOTHING) return 0;
  } else if (_phase != PH_INFO) return 0;
  return t >= HOLD_MILLIS ? 100 : (int)((t - HOLD_SHOW_MILLIS) * 100 / (HOLD_MILLIS - HOLD_SHOW_MILLIS));
}

void UITask::checkButton() {
#if defined(PIN_USER_BTN) && defined(DISPLAY_CLASS)
  unsigned long now = millis();
  bool raw = user_btn.isPressed();
  if (raw != _btn_raw) { _btn_raw = raw; _btn_raw_at = now; }
  if (raw != _btn && now - _btn_raw_at >= DEBOUNCE_MILLIS) {
    _btn = raw;
    _last_input = now;
    if (_btn) {
      bool twice = now - _btn_down_at < DOUBLE_TAP_MILLIS;
      _btn_down_at = now;
      _btn_used = false;
      if (_powering_off_at) { _powering_off_at = 0; startCycle(); _btn_used = true; }            // changed your mind
      else if (_phase == PH_OFF || _phase == PH_BOOT) { startCycle(); _btn_used = true; }        // only wakes it
      else if (_phase == PH_SCROLL) browse(_ent);                                              // hold still while PRG is down
      else if (twice && _phase != PH_BOOT) { startCycle(); _btn_used = true; }                   // the first tap already moved on a page
      if (_phase != PH_BROWSE || _ent < 0) _hold_word[0] = 0;
      else entities.holdAction(_ent, _hold_word, sizeof(_hold_word));
    } else if (!_btn_used) nextPage();
  }
  if (_btn && !_btn_used) {
    if (now - _btn_down_at >= HOLD_MILLIS) { _btn_used = true; hold(); }
    else if (now - _btn_down_at >= HOLD_SHOW_MILLIS && _next_refresh > now + 60) _next_refresh = now + 60;   // animate the bar
  }
#endif
}

/* ------------------------------------------------------------------ drawing */

void UITask::renderInfo() {
  char tmp[40], l_wifi[40], l_ip[40];
  net.displayLines(l_wifi, l_ip, 22);   // 21 chars fit across the 128px screen

  _display->setTextSize(1);
  _display->setColor(UIColor::primary_txt);
  _display->setCursor(0, 0);
  _display->print(_node_prefs->node_name);
  _display->setCursor(0, 13);
  _display->print(l_wifi);
  _display->setCursor(0, 24);
  _display->print(l_ip);
  _display->setCursor(0, 37);
  snprintf(tmp, sizeof(tmp), "%.3f SF%d BW%g", _node_prefs->freq, _node_prefs->sf, _node_prefs->bw);
  _display->print(tmp);
  _display->setCursor(0, 48);
  int pct = holdPercent();
  if (pct) {
    _display->print("Hold: power off");
    _display->fillRect(0, 59, _display->width() * pct / 100, 4);
    return;
  }
  snprintf(tmp, sizeof(tmp), "CR%d  TX %ddBm", _node_prefs->cr, _node_prefs->tx_power_dbm);
  _display->print(tmp);
  int batt = batteryPercent();
  if (batt >= 0) {                      // bottom right: "85%" and a little battery
    int x = _display->width() - 18;
    snprintf(tmp, sizeof(tmp), "%d%%", batt);
    _display->drawTextRightAlign(x - 1, 48, tmp);
    _display->drawRect(x, 47, 16, 9);
    _display->fillRect(x + 16, 49, 2, 5);
    if (batt) _display->fillRect(x + 2, 49, (12 * batt + 99) / 100, 5);
  }
}

// The driver's own width measurement wraps at the screen edge, so it never says "too wide".
// The font is 6 pixels a character, the last one being the gap.
static int largestSize(const char* text, int width, int max) {
  int n = strlen(text);
  while (max > 1 && n * 6 * max - max > width) max--;
  return max;
}

void UITask::renderEntities() {
  int n = entities.oledPages(pages, GW_ENTITIES, _phase == PH_BROWSE);
  _display->setColor(UIColor::primary_txt);

  if (n == 0) {
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 8, _node_prefs->node_name);
    _display->drawTextCentered(_display->width() / 2, 28, "No entities yet");
    _display->drawTextCentered(_display->width() / 2, 44, "Add them on the web");
    return;
  }
  int at = pageFor(n, _ent);
  _ent = pages[at].ent;
  const OledPage& p = pages[at];

  // top line: label left, page counter right
  char cnt[12];
  snprintf(cnt, sizeof(cnt), "%d/%d", at + 1, n);
  _display->setTextSize(1);
  _display->setCursor(0, 0);
  _display->print(p.label);
  _display->drawTextRightAlign(_display->width(), 0, cnt);

  if (_toast_ent == _ent && (long)(_toast_until - millis()) > 0) { renderToast(); return; }

  // big value: the largest size that fits
  int size = largestSize(p.big, _display->width(), 3);
  int y = size == 3 ? 18 : size == 2 ? 22 : 28;
  _display->setTextSize(size);
  _display->drawTextCentered(_display->width() / 2, y, p.big);

  // bottom line: how old it is, or while someone is using the button, what holding it does
  char hint[24], word[12];
  copyStr(hint, sizeof(hint), p.sub);
  if (_phase == PH_BROWSE && gw_cfg.oled_control) {
    Entities::Hold h = entities.holdAction(_ent, word, sizeof(word));
    bool again = confirming(word);
    for (char* c = word; *c; c++) *c = toupper((unsigned char)*c);
    bool sw = !strcmp(word, "ON") || !strcmp(word, "OFF");
    if (h == Entities::HOLD_OK || h == Entities::HOLD_CONFIRM) snprintf(hint, sizeof(hint), "%s%s%s", again ? "Hold again: " : "Hold: ", sw ? "turn " : "", word);
    if (strlen(hint) > 21) snprintf(hint, sizeof(hint), "Again: %s", word);
    else if (h == Entities::HOLD_PIN) snprintf(hint, sizeof(hint), "%s needs a PIN", word);
  }
  int pct = holdPercent();
  if (pct) _display->fillRect(0, 47, _display->width() * pct / 100, 4);
  _display->setTextSize(1);
  _display->drawTextCentered(_display->width() / 2, 55, hint);
}

void UITask::renderToast() {
  _display->setTextSize(2);
  if (largestSize(_toast, _display->width(), 2) == 2) { _display->drawTextCentered(_display->width() / 2, 24, _toast); return; }
  _display->setTextSize(1);
  const char* p = _toast;
  for (int y = 18; *p && y < 58; y += 12) {     // wrap at words, 21 characters a line
    int n = strlen(p);
    if (n > 21) { n = 21; while (n > 0 && p[n] != ' ') n--; if (n == 0) n = 21; }
    char line[22];
    memcpy(line, p, n);
    line[n] = 0;
    _display->drawTextCentered(_display->width() / 2, y, line);
    p += n;
    while (*p == ' ') p++;
  }
}

long UITask::renderCurrScreen() {
  if (_powering_off_at > 0) {
    _display->setColor(UIColor::corp_blue);
    _display->drawXbm((_display->width() - 128) / 2, 3, meshcore_logo, 128, 13);
    _display->setColor(UIColor::primary_txt);
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 24, "Turning OFF");
    _display->drawTextCentered(_display->width() / 2, 38, "PRG: cancel");
    _display->drawTextCentered(_display->width() / 2, 50, "RST: start again");
  } else if (_phase == PH_BOOT) {
    _display->setColor(UIColor::corp_blue);
    _display->drawXbm((_display->width() - 128) / 2, 3, meshcore_logo, 128, 13);
    _display->setColor(UIColor::primary_txt);
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 22, "Sensor gateway v" GATEWAY_VERSION);
    _display->drawTextCentered(_display->width() / 2, 35, _version_info);
    _display->drawTextCentered(_display->width() / 2, 48, _role_label);
  } else if (_phase == PH_INFO) {
    renderInfo();
  } else {
    renderEntities();
  }
  return _btn && !_btn_used ? 60 : 500;
}

void UITask::loop() {
  unsigned long now = millis();
  const GatewayConfig& c = gw_cfg;

  checkButton();

  // screen state machine
  if (_powering_off_at == 0) {
    if (_phase == PH_BOOT && now - _started_at >= BOOT_SCREEN_MILLIS) {
      startCycle();
    } else if (_phase == PH_INFO && !_btn && now - _phase_start >= (unsigned long)c.oled_info_s * 1000UL) {
      _phase = PH_SCROLL;
      _phase_start = now;
      _ent = -1;
      _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
      setContrast(c.oled_dim);
      _next_refresh = 0;
    } else if (_phase == PH_SCROLL) {
      if (c.oled_scroll_min > 0 && now - _phase_start >= (unsigned long)c.oled_scroll_min * 60000UL) {
        _display->turnOff();
        _phase = PH_OFF;
      } else if ((long)(now - _next_page_at) >= 0) {
        int n = entities.oledPages(pages, GW_ENTITIES, false);
        _ent = n ? pages[(pageFor(n, _ent) + 1) % n].ent : -1;
        _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
        _next_refresh = 0;
      }
    }
  }
  if (_phase == PH_BROWSE && !_btn && !_waiting && now - _last_input >= BROWSE_MILLIS) {   // left alone: scroll on from here
    _phase = PH_SCROLL;
    _phase_start = now;
    _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
    setContrast(c.oled_dim);
    _next_refresh = 0;
  }
  if (_waiting && (long)(now - _toast_until) >= 0) _waiting = false;
  if (_phase != PH_OFF) _auto_off = now + 60000;   // we decide when to blank, not BaseUITask

  BaseUITask::loop();

  // only RST or a power cycle brings it back
  if (_powering_off_at > 0 && !_btn && (long)(now - _powering_off_at) >= 0) _board->powerOff();   // should not return
}
