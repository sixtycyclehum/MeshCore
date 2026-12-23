#include "Net.h"
#include "Gateway.h"

#include <WiFi.h>
#include <time.h>

#define AP_FALLBACK_MS        30000UL    // start the set-up hotspot after this long without Wi-Fi
#define AP_LINGER_MS          120000UL   // keep it up this long after Wi-Fi connects
#define NTP_PUSH_INTERVAL_MS  600000UL

Net net;

void Net::begin() {
  uint8_t a, b;
  macTail(a, b);
  snprintf(_ap_name, sizeof(_ap_name), "Sensor-GW-%02X%02X", a, b);
  _down_since = millis();
  setenv("TZ", gw_cfg.tz, 1);
  tzset();

  WiFi.persistent(false);
  WiFi.setHostname(_ap_name);
  if (gw_cfg.wifi_ssid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(gw_cfg.wifi_ssid, gw_cfg.wifi_pass);
  } else {
    WiFi.mode(WIFI_AP);   // nothing configured yet: go straight to set-up mode
  }
}

bool Net::up() const { return WiFi.status() == WL_CONNECTED; }

void Net::loop() {
  uint32_t now = millis();
  if (up()) {
    _down_since = 0;
    if (!_ntp_started) {
      // the SNTP client keeps these pointers; gw_cfg lives for the whole run
      configTzTime(gw_cfg.tz, gw_cfg.ntp1[0] ? gw_cfg.ntp1 : "pool.ntp.org", gw_cfg.ntp2[0] ? gw_cfg.ntp2 : nullptr);
      _ntp_started = true;
    }
    if (_up_since == 0) _up_since = now | 1;
    if (_ap && now - _up_since > AP_LINGER_MS) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      _ap = false;
    }
  } else {
    _up_since = 0;
    if (_down_since == 0) _down_since = now | 1;
    bool want_ap = gw_cfg.wifi_ssid[0] == 0 || (now - _down_since > AP_FALLBACK_MS);
    if (want_ap && !_ap) {
      WiFi.mode(gw_cfg.wifi_ssid[0] ? WIFI_AP_STA : WIFI_AP);
      const char* pw = gateway.adminPassword();
      WiFi.softAP(_ap_name, strlen(pw) >= 8 ? pw : NULL);
      _ap = true;
    }
  }

  // hand the time to the mesh clock now and then
  if (_ntp_started && (int32_t)(now - _next_ntp) >= 0) {
    uint32_t t = clockNow();
    if (t) _ntp_time = t;
    _next_ntp = now + (t ? NTP_PUSH_INTERVAL_MS : 5000);
  }
}

uint32_t Net::takeNtpTime() {
  uint32_t t = _ntp_time;
  _ntp_time = 0;
  return t;
}

void Net::displayLines(char* wifi, char* ip, size_t sz) {
  if (up()) {
    snprintf(wifi, sz, "WiFi %s", gw_cfg.wifi_ssid);
    snprintf(ip, sz, "%s", WiFi.localIP().toString().c_str());
  } else if (_ap) {
    snprintf(wifi, sz, "AP %s", _ap_name);
    snprintf(ip, sz, "%s", WiFi.softAPIP().toString().c_str());
  } else {
    snprintf(wifi, sz, "WiFi connecting...");
    snprintf(ip, sz, "%s", gw_cfg.wifi_ssid);
  }
}

void Net::statusText(char* out, size_t sz) {
  if (up())
    snprintf(out, sz, "Wi-Fi %s %s %ddBm%s", gw_cfg.wifi_ssid, WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(), _ap ? " (setup hotspot on)" : "");
  else if (_ap)
    snprintf(out, sz, "Not connected. Setup hotspot %s at %s", _ap_name, WiFi.softAPIP().toString().c_str());
  else
    snprintf(out, sz, "Not connected (ssid '%s')", gw_cfg.wifi_ssid);
}
