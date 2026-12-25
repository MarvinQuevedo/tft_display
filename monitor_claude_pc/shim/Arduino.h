// Lo mínimo de Arduino/ESP32 para compilar monitor_claude_esp32.ino en Linux sin cambiarlo.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <time.h>
#include <vector>
using std::min; using std::max;
#define PROGMEM
#define OUTPUT 1
#define constrain(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
typedef uint8_t byte;
struct String : std::string { using std::string::string; String() {} String(const std::string& s) : std::string(s) {} String substring(int a, int b) const { return substr(a, b - a); } };

inline uint64_t usTotal() { static auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count(); }
inline uint32_t micros() { return usTotal(); }
inline unsigned long millis() { return (uint32_t)(usTotal() / 1000); }
inline void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct SerialPC {                                    // las mismas órdenes que por USB, por stdin/stdout
    std::mutex m; std::deque<char> e;
    void begin(int) {} void updateBaudRate(int) {} void flush() { fflush(stdout); }
    void printf(const char* f, ...) __attribute__((format(printf, 2, 3))) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); fflush(stdout); }
    void println(const char* s) { puts(s); fflush(stdout); }
    void write(const uint8_t* b, size_t n) { fwrite(b, 1, n, stdout); }
    int available() { std::lock_guard<std::mutex> g(m); return e.size(); }
    int read() { std::lock_guard<std::mutex> g(m); if (e.empty()) return -1; char c = e.front(); e.pop_front(); return (uint8_t)c; }
};
inline SerialPC Serial;
struct { uint32_t getFreeHeap() { return 100000; } uint32_t getMaxAllocHeap() { return 100000; } uint32_t getMinFreeHeap() { return 100000; } } inline ESP;

#define MALLOC_CAP_8BIT 0
inline size_t heap_caps_get_free_size(int) { return 100000; } inline size_t heap_caps_get_minimum_free_size(int) { return 100000; } inline size_t heap_caps_get_largest_free_block(int) { return 100000; }
inline void pinMode(int, int) {} inline void digitalWrite(int, int) {} inline void analogReadResolution(int) {}
inline int analogRead(int) { return 300; }           // sala con luz
inline void ledcAttach(int, int, int) {} inline void ledcWrite(int, int) {} inline void tone(int, int, int = 0) {}
inline void configTzTime(const char*, const char*, const char*) {}
#define settimeofday(tv, z) ((void)(tv))            // la hora de la PC no se toca

// FreeRTOS
#define portMAX_DELAY 0xFFFFFFFFu
#define pdTRUE 1
#define pdPASS 1
typedef std::mutex* SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new std::mutex; }
inline int xSemaphoreTake(SemaphoreHandle_t s, uint32_t) { s->lock(); return 1; }
inline int xSemaphoreGive(SemaphoreHandle_t s) { s->unlock(); return 1; }
struct ColaPC { std::mutex m; std::condition_variable c; std::deque<std::vector<uint8_t>> d; size_t max, tam; };
typedef ColaPC* QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t n, size_t t) { auto q = new ColaPC; q->max = n; q->tam = t; return q; }
inline int xQueueSend(QueueHandle_t q, const void* p, uint32_t w) {
    std::unique_lock<std::mutex> l(q->m); auto hay = [&] { return q->d.size() < q->max; };
    if (w) q->c.wait(l, hay); else if (!hay()) return 0;
    q->d.emplace_back((const uint8_t*)p, (const uint8_t*)p + q->tam); q->c.notify_all(); return 1;
}
inline int xQueueReceive(QueueHandle_t q, void* p, uint32_t w) {
    std::unique_lock<std::mutex> l(q->m); auto hay = [&] { return !q->d.empty(); };
    if (w) q->c.wait(l, hay); else if (!hay()) return 0;
    memcpy(p, q->d.front().data(), q->tam); q->d.pop_front(); q->c.notify_all(); return 1;
}
inline size_t uxQueueMessagesWaiting(QueueHandle_t q) { std::lock_guard<std::mutex> l(q->m); return q->d.size(); }
inline int xTaskCreatePinnedToCore(void (*f)(void*), const char*, int, void* a, int, void*, int) { std::thread(f, a).detach(); return pdPASS; }
