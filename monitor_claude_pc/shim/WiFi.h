#pragma once
#include <Arduino.h>
#define WIFI_STA 1
#define WL_CONNECTED 3
struct WiFiPC {
    uint8_t mac[6] = {}; struct IP { String toString() { return "esta PC"; } };
    void mode(int) {} void setAutoReconnect(bool) {} void setSleep(bool) {} void disconnect() {}
    void begin(const char*, const char*, int = 0, const uint8_t* = nullptr) {}
    int status() { return WL_CONNECTED; } int channel() { return 0; } uint8_t* BSSID() { return mac; } IP localIP() { return {}; }
};
inline WiFiPC WiFi;
