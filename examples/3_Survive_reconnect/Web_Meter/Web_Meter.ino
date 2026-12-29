// 3 Survive reconnects  |  Transport: Web
// For: the simple reference for an app that repaints itself.
//
// Web_Meter - reference example: keep the screen's state in variables, and be able to redraw it.
// Open the URL printed on Serial (or http://esp32-display.local/). "Hold" freezes the reading,
// "Reset" clears the peak.
//
// The library can restore a browser that joins or reloads by replaying what was drawn, but only
// while that still fits its buffer.  A sketch that can redraw itself works however long it has
// been running.  The pattern:
//   1. Everything shown on screen comes from variables   (value, peak, held)
//   2. drawScreen() draws it all, starting with fillScreen()
//   3. updateReading() draws only what changes
//   4. When a display needs the screen, callbacks set a flag and loop() calls drawScreen()
#include <ESP32WebDisplay.h>
#include <math.h>

const char *WIFI_SSID = "YOUR_SSID";
const char *WIFI_PASS = "YOUR_PASSWORD";

WebTransport      transport(WIFI_SSID, WIFI_PASS, "esp32-display");
ESP32PhoneDisplay display(transport);

// ── Layout ───────────────────────────────────────────────────────────────────
#define BLACK   0x0000
#define WHITE   0xFFFF
#define GREY    0x8410
#define RED     0xF800
#define NAVY    0x1AB3

const int CX = 120, CY = 180;      // needle pivot
const int TICK_IN = 90, TICK_OUT = 102, NEEDLE = 82;

// ── 1. State: all that the screen shows ──────────────────────────────────────
int  value = 0;                    // 0..100
int  peak  = 0;
bool held  = false;

// Callbacks run on the network task: only set flags there.
volatile bool screenNeeded = false;
volatile bool holdPressed  = false;
volatile bool resetPressed = false;

bool started = false;              // nothing to update until the screen has been drawn once

// ── Drawing ──────────────────────────────────────────────────────────────────
void drawNeedle(int v, uint16_t color) {
    const float a = PI - PI * v / 100.0f;          // 0 points left, 100 right
    display.drawLine(CX, CY, CX + (int)lroundf(NEEDLE * cosf(a)), CY - (int)lroundf(NEEDLE * sinf(a)), color);
}

// The parts that depend on the state.  Text has a background colour, so it overwrites itself.
void drawNumbers() {
    char line[16];
    display.setTextSize(4);
    display.setTextColor(WHITE, BLACK);
    snprintf(line, sizeof(line), "%3d", value);
    display.setCursor(CX - 36, 205);
    display.print(line);

    display.setTextSize(2);
    display.setTextColor(RED, BLACK);
    snprintf(line, sizeof(line), "peak %3d", peak);
    display.setCursor(CX - 48, 250);
    display.print(line);

    display.setTextColor(held ? RED : BLACK, BLACK);
    display.setCursor(CX - 24, 280);
    display.print("HELD");
}

// ── 2. The whole screen, from the state ──────────────────────────────────────
void drawScreen() {
    display.begin(240, 320);                       // a new display needs the size, title, buttons
    display.setTitle("Web Meter");
    display.setButton1("Hold");
    display.setButton2("Reset");

    display.fillScreen(BLACK);                     // also where a new history starts
    display.fillRect(0, 0, 240, 30, NAVY);
    display.setTextColor(WHITE);
    display.setTextSize(2);
    display.setCursor(8, 8);
    display.print("Level");

    for (int v = 0; v <= 100; v += 10) {
        const float a = PI - PI * v / 100.0f;
        display.drawLine(CX + (int)lroundf(TICK_IN * cosf(a)),  CY - (int)lroundf(TICK_IN * sinf(a)),
                         CX + (int)lroundf(TICK_OUT * cosf(a)), CY - (int)lroundf(TICK_OUT * sinf(a)), GREY);
    }
    display.setTextSize(1);
    display.setTextColor(GREY);
    display.setCursor(16, 186);
    display.print("0");
    display.setCursor(114, 66);
    display.print("50");
    display.setCursor(209, 186);
    display.print("100");

    drawNeedle(value, WHITE);
    drawNumbers();
    display.flush();
    started = true;
}

// ── 3. Only what changed ─────────────────────────────────────────────────────
void updateReading(int newValue) {
    drawNeedle(value, BLACK);                      // the needle stops short of the ticks
    value = newValue;
    if (value > peak) peak = value;
    drawNeedle(value, WHITE);
    drawNumbers();
    display.flush();
}

// Stands in for a sensor: replace with analogRead() and map() to 0..100.
int readSensor() {
    const float t = millis() / 1000.0f;
    return constrain((int)(50 + 35 * sinf(t * 0.9f) + 12 * sinf(t * 2.7f)), 0, 100);
}

void setup() {
    Serial.begin(115200);
    transport.setPowerSave(false);                 // lower latency
    // 4. A display needs the screen: it has just shown up and could not be restored for us,
    //    or its page came back to the front.
    transport.onDisplayAvailable([](bool on) { if (on) screenNeeded = true; });
    transport.onRedrawRequest([]() { screenNeeded = true; });
    transport.onKey([](uint8_t k) {
        if (k == '1') holdPressed = true;
        if (k == '2') resetPressed = true;
    });
    transport.begin();
}

void loop() {
    if (screenNeeded) { screenNeeded = false; drawScreen(); }

    // Keys change the state; then draw it.  No display needed for the state to stay right.
    if (holdPressed)  { holdPressed = false;  held = !held;   if (started) { drawNumbers(); display.flush(); } }
    if (resetPressed) { resetPressed = false; peak = value;   if (started) { drawNumbers(); display.flush(); } }

    static uint32_t last = 0;
    if (started && !held && millis() - last >= 100) {
        last = millis();
        const int v = readSensor();
        if (v != value) updateReading(v);
    }
    delay(5);
}
