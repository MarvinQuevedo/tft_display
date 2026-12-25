#pragma once
#include <Arduino.h>
#include <map>
struct Preferences {                                 // solo mientras la ventana está abierta
    static std::map<std::string, std::vector<uint8_t>>& d() { static std::map<std::string, std::vector<uint8_t>> m; return m; }
    void begin(const char*, bool) {} void end() {}
    template <class T> T g(const char* k, T v) { auto i = d().find(k); if (i != d().end() && i->second.size() == sizeof v) memcpy(&v, i->second.data(), sizeof v); return v; }
    template <class T> void p(const char* k, T v) { d()[k].assign((uint8_t*)&v, (uint8_t*)&v + sizeof v); }
    bool getBool(const char* k, bool v) { return g(k, v); } void putBool(const char* k, bool v) { p(k, v); }
    uint8_t getUChar(const char* k, uint8_t v) { return g(k, v); } void putUChar(const char* k, uint8_t v) { p(k, v); }
    int16_t getShort(const char* k, int16_t v) { return g(k, v); } void putShort(const char* k, int16_t v) { p(k, v); }
    size_t getBytes(const char*, void*, size_t) { return 0; } void putBytes(const char*, const void*, size_t) {}
};
