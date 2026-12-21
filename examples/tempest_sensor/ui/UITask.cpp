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

void UITask::startCycle() {
  _display->turnOn();
  setContrast(FULL_CONTRAST);
  _phase = PH_INFO;
  _phase_start = millis();
  _page = 0;
  _next_refresh = 0;   // redraw now
}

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

  if (n == 0) {
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 8, gateway.locationName());
    _display->setTextSize(2);
    _display->drawTextCentered(_display->width() / 2, 26, "Waiting");
    _display->setTextSize(1);
    _display->drawTextCentered(_display->width() / 2, 52, "for Tempest data");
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
  int ev = user_btn.check();
  if (ev == BUTTON_EVENT_CLICK) {
    if (_phase == PH_BOOT && observer.enabled()) observer.pauseThisBoot();   // rescue: skip observer this boot
    startCycle();                       // single press: start over at the info page
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    _display->turnOn();
    setContrast(FULL_CONTRAST);
    Serial.println("Powering Off");
    _powering_off_at = now + POWEROFF_DELAY;
  }
#endif

  // screen state machine
  if (_powering_off_at == 0) {
    if (_phase == PH_BOOT && now - _started_at >= BOOT_SCREEN_MILLIS) {
      startCycle();
    } else if (_phase == PH_INFO && now - _phase_start >= (unsigned long)c.oled_info_s * 1000UL) {
      _phase = PH_SCROLL;
      _phase_start = now;
      _page = 0;
      _next_page_at = now + (unsigned long)c.oled_page_s * 1000UL;
      setContrast(c.oled_dim);
      _next_refresh = 0;
    } else if (_phase == PH_SCROLL) {
      if (c.oled_scroll_min > 0 && now - _phase_start >= (unsigned long)c.oled_scroll_min * 60000UL) {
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
