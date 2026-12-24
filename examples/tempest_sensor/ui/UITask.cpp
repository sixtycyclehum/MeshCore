#include "UITask.h"
#include "target.h"
#include <Arduino.h>
#include <Wire.h>
#include <helpers/CommonCLI.h>
#include "../Gateway.h"
#include "../Observer.h"

#ifndef USER_BTN_PRESSED
#define USER_BTN_PRESSED LOW
#endif

#define BOOT_SCREEN_MILLIS   4000   // 4 seconds
#define POWEROFF_DELAY       3000
#define FULL_CONTRAST        0xCF   // SSD1306 power-on default
#define SETUP_PAGE_MILLIS    7000             // QR <-> manual instructions
#define SETUP_DIM_MILLIS     (10UL * 60000)   // then dim
#define SETUP_SAVER_MILLIS   (30UL * 60000)   // then a small moving reminder (burn-in)
#define JOINED_MILLIS        (3UL * 60000)    // "connected" screen with the new address
#define DOUBLE_PRESS_MILLIS  350              // two PRG presses closer than this = double press
#define DEBOUNCE_MILLIS      40
#define MANUAL_PAGE_MILLIS   10000            // after a PRG press, hold that page at least this long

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
  _prevBtnState = HIGH;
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

// Re-send the panel's start-up commands. Cheap insurance at the natural screen changes (end of the
// boot logo, set-up mode, PRG presses), in case a power dip during Wi-Fi start-up reset the panel.
void UITask::reinitDisplay() {
#ifdef DISPLAY_CLASS
  display.begin();
#endif
  _display->turnOn();
}

// wake up on the weather pages (keeps the current page), bright for a few seconds before dimming
void UITask::startCycle() {
  const GatewayConfig& c = gateway.config();
  unsigned long now = millis();
  if (!_display->isOn() || _phase == PH_BOOT || _phase == PH_OFF) reinitDisplay();
  else _display->turnOn();
  setContrast(FULL_CONTRAST);
  _dimmed = false;
  _phase = PH_SCROLL;
  _phase_start = now;                 // the blank-out timer counts from here
  _bright_until = now + (unsigned long)c.oled_info_s * 1000UL;
  _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
  _next_refresh = 0;                  // redraw now
}

// Wi-Fi + radio info page (double press)
void UITask::showInfo() {
  reinitDisplay();
  setContrast(FULL_CONTRAST);
  _dimmed = false;
  _phase = PH_INFO;
  _phase_start = millis();
  _next_refresh = 0;
}

void UITask::onPress(unsigned long now) {
  const GatewayConfig& c = gateway.config();
  bool dbl = _last_press_at && now - _last_press_at < DOUBLE_PRESS_MILLIS;
  bool advanced = false;

  if (_phase == PH_BOOT) {
    if (observer.enabled()) observer.pauseThisBoot();   // rescue: skip the observer this boot
    startCycle();
  } else if (_phase == PH_SETUP) {      // set-up: wake up / other page
    reinitDisplay();
    setContrast(FULL_CONTRAST);
    _setup_dim = false;
    if (now - _setup_activity < SETUP_DIM_MILLIS) _setup_page ^= 1;
    _setup_activity = now;
    _setup_page_at = now + SETUP_PAGE_MILLIS;
    _next_refresh = 0;
  } else if (dbl && _phase != PH_INFO) {
    if (_last_press_advanced && _page > 0) _page--;   // undo the first press's page turn
    showInfo();
  } else if (_phase == PH_SCROLL && _display->isOn()) {
    _page++;                            // next page now, and hold it a while
    advanced = true;
    if (_dimmed) { setContrast(FULL_CONTRAST); _dimmed = false; }
    _phase_start = now;
    _bright_until = now + (unsigned long)c.oled_info_s * 1000UL;
    unsigned long hold = (unsigned long)c.oled_page_s * 1000UL;
    _next_page_at = now + (hold > MANUAL_PAGE_MILLIS ? hold : MANUAL_PAGE_MILLIS);
    _next_refresh = 0;
  } else {
    startCycle();                       // off, info page or "connected": back to the weather
  }
  _last_press_at = dbl ? 0 : now;       // a third quick press starts a new pair
  _last_press_advanced = advanced;
}

/* ---------------------------------------------------------------- set-up screens */

void UITask::enterSetup() {
  reinitDisplay();
  setContrast(FULL_CONTRAST);
  _phase = PH_SETUP;
  _setup_activity = millis();
  _setup_page_at = millis() + SETUP_PAGE_MILLIS;
  _setup_page = 0;
  _setup_dim = false;
  _next_refresh = 0;
}

// standard Wi-Fi join code; the stock password goes in, a chosen one doesn't (phone asks for it)
static void qrEscape(char* out, size_t sz, const char* in) {
  size_t o = 0;
  for (; *in && o + 2 < sz; in++) {
    if (strchr("\\;,:\"", *in)) out[o++] = '\\';
    out[o++] = *in;
  }
  out[o] = 0;
}

bool UITask::buildQr() {
  char ssid[40], text[80];
  qrEscape(ssid, sizeof(ssid), gateway.apName());
  if (gateway.apOpen()) snprintf(text, sizeof(text), "WIFI:T:nopass;S:%s;;", ssid);
  else if (gateway.adminIsDefault()) snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;P:password;;", ssid);
  else snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;;", ssid);
  if (strcmp(text, _qr_text) == 0) return _qr[0] != 0;
  strcpy(_qr_text, text);
  uint8_t tmp[sizeof(_qr)];
  // version 3 at most: 29 modules, drawn 2 px each = 58 px on the 64 px tall screen
  if (!qrcodegen_encodeText(text, tmp, _qr, qrcodegen_Ecc_LOW, 1, 3, qrcodegen_Mask_AUTO, true)) { _qr[0] = 0; return false; }
  return true;
}

void UITask::titleBar(const char* text) {
  _display->setColor(UIColor::primary_txt);
  _display->fillRect(0, 0, _display->width(), 11);
  _display->setColor(UIColor::window_bkg);
  _display->setTextSize(1);
  _display->drawTextCentered(_display->width() / 2, 2, text);
  _display->setColor(UIColor::primary_txt);
}

void UITask::pageDots(int n, int cur, int x, int y) {   // x = right edge
  for (int i = 0; i < n; i++) {
    int px = x - (n - i) * 7 + 2;
    if (i == cur) _display->fillRect(px, y, 4, 4);
    else _display->drawRect(px, y, 4, 4);
  }
}

void UITask::renderSetupQr(bool lost) {
  // dark modules on a lit square: right way round for every phone camera
  _display->setColor(UIColor::primary_txt);
  _display->fillRect(0, 0, 64, 64);
  if (buildQr()) {
    int n = qrcodegen_getSize(_qr), scale = n * 2 <= 60 ? 2 : 1;
    int off = (64 - n * scale) / 2;
    _display->setColor(UIColor::window_bkg);
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++)
        if (qrcodegen_getModule(_qr, x, y)) _display->fillRect(off + x * scale, off + y * scale, scale, scale);
  }
  _display->setColor(UIColor::primary_txt);
  _display->setTextSize(1);
  static const char* fresh[] = { "Scan with", "your phone", "camera to", "set up" };
  static const char* again[] = { "No Wi-Fi.", "Scan with", "your phone", "to fix" };
  const char** l = lost ? again : fresh;
  for (int i = 0; i < 4; i++) { _display->setCursor(67, 4 + i * 11); _display->print(l[i]); }
  pageDots(2, 0, _display->width(), 56);
}

void UITask::renderSetupManual(bool lost) {
  char tmp[32];
  titleBar(lost ? "WI-FI NOT CONNECTED" : "WI-FI SETUP");
  _display->setTextSize(1);
  snprintf(tmp, sizeof(tmp), "Join %s", gateway.apName());
  _display->setCursor(0, 15); _display->print(tmp);
  if (gateway.apOpen()) strcpy(tmp, "(no password)");
  else if (gateway.adminIsDefault()) strcpy(tmp, "Password  password");
  else strcpy(tmp, "Password = admin pw");
  _display->setCursor(0, 26); _display->print(tmp);
  _display->setCursor(0, 37); _display->print("Open  192.168.4.1");
  _display->setCursor(0, 48); _display->print(gateway.adminIsDefault() ? "Login admin/password" : "Login admin + yours");
  pageDots(2, 1, _display->width(), 59);
}

void UITask::renderSetupPhone() {
  char tmp[32];
  bool failed = gateway.setupState() == Gateway::SU_FAIL;
  titleBar(failed ? "TRY AGAIN" : "PHONE CONNECTED");
  _display->setTextSize(1);
  if (failed) {
    snprintf(tmp, sizeof(tmp), "%.21s", gateway.setupTrySsid());
    _display->drawTextCentered(_display->width() / 2, 16, "Couldn't join");
    _display->drawTextCentered(_display->width() / 2, 27, tmp);
    _display->drawTextCentered(_display->width() / 2, 38, "Check the password.");
  } else {
    _display->drawTextCentered(_display->width() / 2, 16, "Finish on your phone.");
    _display->drawTextCentered(_display->width() / 2, 30, "No page? Open");
    _display->drawTextCentered(_display->width() / 2, 41, "192.168.4.1");
  }
  _display->drawTextCentered(_display->width() / 2, 54, gateway.adminIsDefault() ? "Login admin/password" : "Login admin + yours");
}

void UITask::renderConnecting() {
  char tmp[32];
  titleBar("CONNECTING");
  _display->setTextSize(1);
  snprintf(tmp, sizeof(tmp), "%.21s", gateway.setupTrySsid());
  _display->drawTextCentered(_display->width() / 2, 22, tmp);
  // sliding block under the name
  int w = _display->width() - 24, pos = (millis() / 60) % (w * 2);
  if (pos > w) pos = w * 2 - pos;
  _display->drawRect(12, 40, w, 6);
  _display->fillRect(12 + (pos * (w - 16)) / w, 40, 16, 6);
}

void UITask::renderJoined() {
  char wifi[40], ip[40], wx[40], host[40];
  gateway.displayLines(wifi, ip, wx, sizeof(ip));   // we only need the address
  titleBar("CONNECTED!");
  _display->setTextSize(1);
  snprintf(host, sizeof(host), "%.21s", gateway.wifiSsid());
  _display->drawTextCentered(_display->width() / 2, 15, host);
  int w = _display->getTextWidth(ip) + 12;   // the address, framed
  _display->drawRect((_display->width() - w) / 2, 27, w, 15);
  _display->drawTextCentered(_display->width() / 2, 31, ip);
  snprintf(host, sizeof(host), "%s.local", gateway.hostName());
  _display->drawTextCentered(_display->width() / 2, 53, host);
}

void UITask::renderSaver() {
  // small reminder that hops around every few seconds
  unsigned long slot = millis() / 5000;
  int x = (slot * 37) % 40, y = (slot * 23) % 46;
  _display->setTextSize(1);
  _display->setCursor(x, y);      _display->print("Wi-Fi setup");
  _display->setCursor(x, y + 10); _display->print("press PRG");
}

void UITask::renderSetup() {
  unsigned long idle = millis() - _setup_activity;
  if (gateway.setupState() == Gateway::SU_CONNECTING) renderConnecting();
  else if (_ap_clients > 0) renderSetupPhone();
  else if (idle >= SETUP_SAVER_MILLIS) renderSaver();
  else if (_setup_page == 0) renderSetupQr(gateway.wifiConfigured());
  else renderSetupManual(gateway.wifiConfigured());
}

/* ---------------------------------------------------------------- normal screens */

void UITask::renderInfo() {
  char tmp[40], l_wifi[40], l_ip[40], l_wx[40];
  gateway.displayLines(l_wifi, l_ip, l_wx, 22);   // 21 chars fit across the 128px screen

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
  if (observer.paused()) snprintf(tmp, sizeof(tmp), "OBSERVER PAUSED");
  else snprintf(tmp, sizeof(tmp), "CR%d  TX %ddBm", _node_prefs->cr, _node_prefs->tx_power_dbm);
  _display->print(tmp);
}

void UITask::renderWeather() {
  OledPage pages[8];
  int n = gateway.weatherPages(pages, 8);
  _display->setColor(UIColor::primary_txt);

  if (n == 0) {   // say what we're actually waiting for
    bool wifi = gateway.wifiConnected(), tempest = gateway.config().tempest_enabled;
    char sub[32];
    if (!wifi) snprintf(sub, sizeof(sub), "%.21s", gateway.wifiSsid());
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 8, wifi ? gateway.locationName() : "Wi-Fi");
    _display->setTextSize(2);
    _display->drawTextCentered(_display->width() / 2, 26, !wifi ? "Joining" : tempest ? "Waiting" : "Tempest");
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 52, !wifi ? sub : tempest ? "for Tempest data" : "is turned off");
    return;
  }
  const OledPage& p = pages[_page % n];

  // top line: label left, page counter right
  char cnt[8];
  snprintf(cnt, sizeof(cnt), "%d/%d", (_page % n) + 1, n);
  _display->setTextSize(1);
  _display->setCursor(0, 0);
  _display->print(p.label);
  _display->drawTextRightAlign(_display->width(), 0, cnt);

  // big value: size 3 if it fits, else size 2
  _display->setTextSize(3);
  int y = 18;
  if (_display->getTextWidth(p.big) > _display->width()) { _display->setTextSize(2); y = 22; }
  _display->drawTextCentered(_display->width() / 2, y, p.big);

  _display->setTextSize(1);
  _display->drawTextCentered(_display->width() / 2, 54, p.sub);
}

long UITask::renderCurrScreen() {
  if (_powering_off_at > 0) {
    _display->setColor(UIColor::corp_blue);
    _display->drawXbm((_display->width() - 128) / 2, 3, meshcore_logo, 128, 13);
    _display->setColor(UIColor::primary_txt);
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 48, "Turning OFF");
  } else if (_phase == PH_BOOT) {
    _display->setColor(UIColor::corp_blue);
    _display->drawXbm((_display->width() - 128) / 2, 3, meshcore_logo, 128, 13);
    _display->setColor(UIColor::primary_txt);
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 22, "Tempest GW v" GATEWAY_VERSION);
    _display->drawTextCentered(_display->width() / 2, 35, _version_info);
    _display->drawTextCentered(_display->width() / 2, 48, observer.enabled() ? "PRG = pause observer" : _role_label);
  } else if (_phase == PH_SETUP) {
    renderSetup();
  } else if (_phase == PH_JOINED) {
    renderJoined();
  } else if (_phase == PH_INFO) {
    renderInfo();
  } else {
    renderWeather();
  }
  return 500;
}

void UITask::loop() {
  unsigned long now = millis();
  const GatewayConfig& c = gateway.config();

#if defined(PIN_USER_BTN) && defined(DISPLAY_CLASS)
  int ev = user_btn.check();           // still the source of long presses (power off)
  bool down = user_btn.isPressed();
  if (down != _btn_down && now - _btn_edge_at >= DEBOUNCE_MILLIS) {
    _btn_down = down;
    _btn_edge_at = now;
    if (down && _powering_off_at == 0) onPress(now);   // act on the press itself: no waiting
  }
  if (ev == BUTTON_EVENT_LONG_PRESS) {
    _display->turnOn();
    setContrast(FULL_CONTRAST);
    Serial.println("Powering Off");
    _powering_off_at = now + POWEROFF_DELAY;
  }
#endif
  now = millis();   // a PRG press may have re-initialised the panel (~15 ms): don't time against a stale clock

  // set-up mode takes over the screen until Wi-Fi works
  if (_powering_off_at == 0 && _phase != PH_BOOT) {
    if (now - _clients_checked > 1000) {
      _clients_checked = now;
      int cl = gateway.apClients();
      if (cl > _ap_clients) _setup_activity = now;   // someone joined: wake up
      if (cl != _ap_clients) _next_refresh = 0;
      _ap_clients = cl;
    }
    bool setup = gateway.inSetup() || gateway.setupState() == Gateway::SU_CONNECTING;
    if (setup && _phase != PH_SETUP) {
      enterSetup();
    } else if (!setup && _phase == PH_SETUP) {
      uint32_t ok = gateway.setupOkAt();
      if (ok && now - ok < 15000) {     // just set up from a phone: show off the new address
        reinitDisplay();
        setContrast(FULL_CONTRAST);
        _phase = PH_JOINED;
        _phase_start = now;
        _next_refresh = 0;
      } else {
        startCycle();
      }
    } else if (_phase == PH_SETUP) {
      unsigned long idle = (long)(now - _setup_activity) > 0 ? now - _setup_activity : 0;
      bool dim = idle >= SETUP_DIM_MILLIS;
      if (dim != _setup_dim) { _setup_dim = dim; setContrast(dim ? c.oled_dim : FULL_CONTRAST); _next_refresh = 0; }
      if (!dim && (long)(now - _setup_page_at) >= 0) {
        _setup_page ^= 1;
        _setup_page_at = now + SETUP_PAGE_MILLIS;
        _next_refresh = 0;
      }
    } else if (_phase == PH_JOINED && (long)(now - _phase_start) >= (long)JOINED_MILLIS) {
      startCycle();
    }
  }

  // screen state machine (signed elapsed times: startCycle() stamps _phase_start a little after `now`)
  now = millis();
  if (_powering_off_at == 0) {
    if (_phase == PH_BOOT && now - _started_at >= BOOT_SCREEN_MILLIS) {
      startCycle();
    } else if (_phase == PH_INFO && (long)(now - _phase_start) >= (long)c.oled_info_s * 1000L) {
      _phase = PH_SCROLL;               // back to the weather, on the page we left, dimmed
      _phase_start = now;
      _bright_until = now;
      _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
      setContrast(c.oled_dim);
      _dimmed = true;
      _next_refresh = 0;
    } else if (_phase == PH_SCROLL) {
      if (!_dimmed && (long)(now - _bright_until) >= 0) { setContrast(c.oled_dim); _dimmed = true; }
      if (c.oled_scroll_min > 0 && (long)(now - _phase_start) >= (long)c.oled_scroll_min * 60000L) {
        _display->turnOff();
        _phase = PH_OFF;
      } else if ((long)(now - _next_page_at) >= 0) {
        _page++;
        _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
        _next_refresh = 0;
      }
    }
  }
  if (_phase != PH_OFF) _auto_off = now + 60000;   // we decide when to blank, not BaseUITask

  BaseUITask::loop();

  if (_powering_off_at > 0) {   // power off timer armed
#if defined(LED_PIN) && defined(LED_STATE_ON)
    digitalWrite(LED_PIN, LED_STATE_ON);
    delay(1000);
    digitalWrite(LED_PIN, !LED_STATE_ON);
#endif
    if (now > _powering_off_at) {
      _board->powerOff();  // should not return
    }
  }
}
