// Just enough of Arduino, ESP32 and FreeRTOS to build WebTransport.cpp on a PC.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <functional>

extern uint32_t fakeMs;
extern std::function<void()> onDelay;                   // runs while the code under test waits
inline bool fakePsram = true;
inline bool psramFound() { return fakePsram; }
inline uint32_t millis() { return fakeMs; }
inline void delay(uint32_t ms) { fakeMs += ms; if (onDelay) onDelay(); }
typedef int *SemaphoreHandle_t;
typedef uint32_t TickType_t;
#define portMAX_DELAY 0xffffffffu
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new int(0); }
inline int xSemaphoreTake(SemaphoreHandle_t m, TickType_t) { if (*m) return 0; *m = 1; return 1; }
inline int xSemaphoreGive(SemaphoreHandle_t m) { *m = 0; return 1; }
inline void vTaskDelay(TickType_t t) { fakeMs += t; if (onDelay) onDelay(); }
inline int xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int) { return 1; }

struct String : std::string {
    String() {}
    String(const char *s) : std::string(s) {}
    String(const std::string &s) : std::string(s) {}
    String(int v) : std::string(std::to_string(v)) {}
};

struct IPAddress {
    IPAddress() {}
    IPAddress(int, int, int, int) {}
    String toString() const { return "10.0.0.2"; }
};
struct FakeSerial {
    template <class... A> void printf(const char *, A...) {}
    void println(const char *) {}
    void print(const char *) {}
};
inline FakeSerial Serial;
struct FakeEsp { unsigned getFreeHeap() { return 100000; } };
inline FakeEsp ESP;
