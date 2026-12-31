#pragma once
#include <Arduino.h>
enum wl_status_t { WL_CONNECTED = 3 };
enum wifi_mode_t { WIFI_STA = 1, WIFI_AP, WIFI_AP_STA, WIFI_MODE_AP = WIFI_AP, WIFI_MODE_APSTA = WIFI_AP_STA };
struct FakeWiFi {
    void persistent(bool) {} void mode(wifi_mode_t) {} void setHostname(const char *) {} void setAutoReconnect(bool) {}
    void begin(const char *, const char *) {} void disconnect(bool = false) {}
    bool sleeping = true;                              // the last setSleep(), for the tests
    void setSleep(bool on) { sleeping = on; }
    int status() { return WL_CONNECTED; }
    bool softAP(const char *, const char *, int, int, int) { return true; }
    void softAPConfig(IPAddress, IPAddress, IPAddress) {}
    IPAddress softAPIP() { return IPAddress(); } IPAddress localIP() { return IPAddress(); }
};
inline FakeWiFi WiFi;
