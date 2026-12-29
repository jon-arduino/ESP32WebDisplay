// 4 Showcase  |  Transport: BLE + WiFi + Web + TFT
// For: stand-alone demo on the board's own WiFi network.
//
// remote_GFX_Demo — a stand-alone demo that needs no WiFi network and no phone setup.
//
// The ESP32 opens its own WiFi network "Remote_GFX" (no password) and shows a start screen on
// the TFT.  The same screen appears on every display that joins: the iPhone app over BLE, the iPhone
// app over WiFi, or any browser.  From any of them (and from the TFT) you pick a program:
//
//     Touch Paint     colour swatches along the bottom, CLR clears.
//     Breakout        drag to move the paddle.  AUTO makes it play itself.
//
// Back to the start screen: the MENU box at the top of each program, toolbar button 1 ("Menu") on
// the phone app and in the browser, or the BOOT button on the board.
//
// The start screen lists the network name, the web address and the state of every connection:
//     Starting / Available / Connected / Disconnected
//
// Joining by browser:  join the WiFi network "Remote_GFX", then open  http://192.168.4.1
//   (http://remote-gfx.local also works on most phones; with the access point helpers on, ANY name
//   typed with http:// reaches the board, e.g. http://gfx).
//
// Hardware and libraries: ESP32-S3 or DevKit V1 + ST7796S 320x480 + FT6336U touch, as in TftBoard.h.
// Needs ESP32PhoneDisplay 1.2 or newer with the access point option, and this library.
// If the sketch is too big for the default partition, choose "Huge APP" (Tools > Partition Scheme).
//
// Serial Monitor:  1 = Touch Paint,  2 = Breakout,  m = start screen,  h = memory report.
//
// One display owns the touch input at a time: after 2 s without input another display can take
// over by touching.  Everybody sees everything.

#include <ESP32WebDisplay.h>   // also pulls in ESP32PhoneDisplay and RemoteTouchScreen
#include <transport/BleTransport.h>
#include <transport/WiFiTransport.h>
#include <transport/MultiTransport.h>
#include "TftBoard.h"          // the TFT and its touch panel (this folder)

// ── Names ─────────────────────────────────────────────────────────────────────
#define AP_SSID      "Remote_GFX"     // the WiFi network the board opens (no password)
#define HOST_NAME    "remote-gfx"     // http://remote-gfx.local
#define BLE_NAME     "Remote_GFX"     // what the iPhone app lists for Bluetooth

#define BOOT_PIN     0                // DevKit BOOT button: back to the start screen

// ── Colours (RGB565) ──────────────────────────────────────────────────────────
#define BLACK   0x0000
#define WHITE   0xFFFF
#define RED     0xF800
#define YELLOW  0xFFE0
#define GREEN   0x07E0
#define CYAN    0x07FF
#define BLUE    0x001F
#define MAGENTA 0xF81F
#define ORANGE  0xFD20
#define NAVY    0x000F
#define DKGREY  0x4208
#define LTGREY  0xBDF7

#define DISP_W  320
#define DISP_H  480

// ── Objects ───────────────────────────────────────────────────────────────────
BleTransport      ble;
WiFiTransport     wifi("", "", HOST_NAME);              // the iPhone app over TCP, on our own network
WebTransport      web("", "", HOST_NAME);               // the browser page, on our own network
MultiTransport    transport;                            // the sketch talks only to this
ESP32PhoneDisplay display(transport);
RemoteTouchScreen ts(transport);

// ── Shared state ──────────────────────────────────────────────────────────────
enum App : uint8_t { APP_MENU, APP_PAINT, APP_BREAKOUT };
static App           app = APP_MENU;
static volatile bool repaintPending = false;   // a display joined: redraw the current screen
static volatile bool menuRequested  = false;   // toolbar button 1, MENU box, BOOT button
static volatile bool autoRequested  = false;   // toolbar button 2 / AUTO box (Breakout)

struct Rect { int16_t x, y, w, h; };
static inline bool inRect(const Rect &r, int16_t px, int16_t py)
{
    return px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h;
}

// Small drawing helpers (used by the menu and both programs)
static void text(int16_t x, int16_t y, uint8_t size, uint16_t color, const char *s)
{
    display.setTextSize(size);
    display.setTextColor(color);
    display.setCursor(x, y);
    display.print(s);
}

// Text centred in a rectangle (built-in 6x8 font scaled by size)
static void textCentered(const Rect &r, uint8_t size, uint16_t color, const char *s)
{
    int16_t w = (int16_t)strlen(s) * 6 * size, h = 8 * size;
    text(r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, size, color, s);
}

// fillRect that stays inside the screen.  A real TFT clips a rectangle that runs past the edge; the
// iPhone app ignores the whole rectangle instead, so a box that is a few pixels too wide would never
// be drawn there.  Every rectangle that may touch an edge goes through this.
static void fillRectClip(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > DISP_W) w = DISP_W - x;
    if (y + h > DISP_H) h = DISP_H - y;
    if (w > 0 && h > 0) display.fillRect(x, y, w, h, color);
}

static void button(const Rect &r, uint16_t fill, uint16_t textColor, uint8_t size, const char *label)
{
    display.fillRect(r.x, r.y, r.w, r.h, fill);
    textCentered(r, size, textColor, label);
}

// The programs (header-only, one translation unit)
#include "DemoPaint.h"
#include "DemoBreakout.h"

// ── Connection status ─────────────────────────────────────────────────────────
enum LinkState : uint8_t { LS_STARTING, LS_AVAILABLE, LS_CONNECTED, LS_DISCONNECTED };
// Declared here so PlatformIO, which writes prototypes near the top of an .ino, does not put these
// two above LinkState.
static const char *stateName(LinkState s);
static uint16_t stateColor(LinkState s);

struct Link {
    const char *label;
    LinkState   state;
    bool        everConnected;
};
static Link links[4] = {
    { "BLE client",  LS_STARTING, false },
    { "WiFi client", LS_STARTING, false },
    { "Web client",  LS_STARTING, false },
    { "TFT (local)", LS_STARTING, false },
};
static const uint8_t TFT_LINK = 3;

static bool    linksStarted = false;   // set when every begin() has returned
static bool    tftReady     = false;
static bool    apStarted    = false;
static String  apIp;
static volatile bool statusDirty = false;

static const char *stateName(LinkState s)
{
    switch (s) {
        case LS_AVAILABLE:    return "Available";
        case LS_CONNECTED:    return "Connected";
        case LS_DISCONNECTED: return "Disconnected";
        default:              return "Starting";
    }
}
static uint16_t stateColor(LinkState s)
{
    switch (s) {
        case LS_AVAILABLE:    return CYAN;
        case LS_CONNECTED:    return GREEN;
        case LS_DISCONNECTED: return ORANGE;
        default:              return LTGREY;
    }
}

// Look at every transport; remember changes (the start screen redraws the rows that changed).
static void pollLinks()
{
    bool conn[3] = { ble.canSend(), wifi.canSend(), web.canSend() };
    for (uint8_t i = 0; i < 4; i++) {
        LinkState ns;
        if (i == TFT_LINK)            ns = tftReady ? LS_CONNECTED : LS_STARTING;
        else if (conn[i])             ns = LS_CONNECTED;
        else if (!linksStarted)       ns = LS_STARTING;
        else                          ns = links[i].everConnected ? LS_DISCONNECTED : LS_AVAILABLE;
        if (ns == LS_CONNECTED) links[i].everConnected = true;
        if (ns != links[i].state) {
            links[i].state = ns;
            statusDirty = true;
            Serial.printf("[Link] %s: %s\n", links[i].label, stateName(ns));
        }
    }
}

// ── Start screen ──────────────────────────────────────────────────────────────
static const int16_t ROW_Y0 = 178, ROW_H = 28;
static const Rect BTN_PAINT    = { 20, 308, 280, 60 };
static const Rect BTN_BREAKOUT = { 20, 380, 280, 60 };

static LinkState menuShown[4];                     // what the start screen shows now, per row

static void menuStatusRow(uint8_t i)
{
    menuShown[i] = links[i].state;
    int16_t y = ROW_Y0 + i * ROW_H;
    display.fillRect(150, y, DISP_W - 150, 20, BLACK);
    text(152, y, 2, stateColor(links[i].state), stateName(links[i].state));
}

static void menuDraw()
{
    display.begin(DISP_W, DISP_H);
    display.setTitle("Remote GFX Demo");
    display.clearButtons();
    display.fillScreen(BLACK);

    // Title
    display.fillRect(0, 0, DISP_W, 40, NAVY);
    text(14, 12, 2, WHITE, "Remote GFX Demo");

    // Network
    text(12, 50, 1, LTGREY, "WiFi network (no password):");
    text(12, 64, 2, WHITE, AP_SSID);
    if (apStarted) {
        display.fillCircle(212, 72, 7, GREEN);
        text(226, 64, 2, GREEN, "Started");
    } else {
        display.fillCircle(212, 72, 7, RED);
        text(226, 64, 2, RED, "FAILED");
    }

    // Web address
    text(12, 92, 1, LTGREY, "Open in a browser:");
    char url[40];
    snprintf(url, sizeof(url), "http://%s", apIp.length() ? apIp.c_str() : "192.168.4.1");
    text(12, 106, 2, YELLOW, url);
    text(12, 128, 1, LTGREY, "or http://" HOST_NAME ".local");

    // Connections
    display.drawFastHLine(0, 148, DISP_W, DKGREY);
    text(12, 156, 1, LTGREY, "Connections   (Bluetooth name: " BLE_NAME ")");
    for (uint8_t i = 0; i < 4; i++) {
        int16_t y = ROW_Y0 + i * ROW_H;
        text(12, y, 2, WHITE, links[i].label);
        menuStatusRow(i);
    }

    // Programs
    display.drawFastHLine(0, 296, DISP_W, DKGREY);
    button(BTN_PAINT,    BLUE,    WHITE, 3, "Touch Paint");
    button(BTN_BREAKOUT, MAGENTA, WHITE, 3, "Breakout");
    text(12, 454, 1, LTGREY, "MENU button / BOOT = back to this screen");

    display.flush();
    ts.begin(TOUCH_MODE_RESISTIVE, 30);          // LAST: touch on
}

// Redraw only the rows whose state changed (start screen only)
static void menuUpdateStatus()
{
    bool any = false;
    for (uint8_t i = 0; i < 4; i++) {
        if (menuShown[i] != links[i].state) { menuStatusRow(i); any = true; }
    }
    if (any) display.flush();
}

// ── Switching programs ────────────────────────────────────────────────────────
static void enterApp(App a)
{
    app = a;
    while (ts.available()) ts.getQueuedPoint();      // touches from the previous screen
    switch (a) {
        case APP_MENU:     menuDraw();    break;
        case APP_PAINT:    paintStart();  break;
        case APP_BREAKOUT: boStart();     break;
    }
}

static void repaintCurrent()
{
    while (ts.available()) ts.getQueuedPoint();
    switch (app) {
        case APP_MENU:     menuDraw();    break;
        case APP_PAINT:    paintDraw();   break;
        case APP_BREAKOUT: boDraw();      break;
    }
}

// ── Console and BOOT button ───────────────────────────────────────────────────
static void pollConsole()
{
    while (Serial.available()) {
        int c = Serial.read();
        if      (c == '1') enterApp(APP_PAINT);
        else if (c == '2') enterApp(APP_BREAKOUT);
        else if (c == 'm') menuRequested = true;
        else if (c == 'h') {
            Serial.printf("[Mem] heap: %u of %u bytes free, lowest ever %u, largest free block %u; program %u bytes; up %lu s\n",
                          (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getHeapSize(),
                          (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                          (unsigned)ESP.getSketchSize(), millis() / 1000UL);
            Serial.printf("[Mem] stations on the access point: %d\n", (int)WiFi.softAPgetStationNum());
        }
    }

    static bool wasDown = false;
    static uint32_t downAt = 0;
    bool down = (digitalRead(BOOT_PIN) == LOW);
    uint32_t now = millis();
    if (down && !wasDown)  { wasDown = true; downAt = now; }
    if (!down && wasDown)  { wasDown = false; if (now - downAt > 30) menuRequested = true; }
}

// ── setup() ──────────────────────────────────────────────────────────────────

void setup()
{
    Serial.begin(115200);
    pinMode(BOOT_PIN, INPUT_PULLUP);

    // The real display first: it must be ready before the sketch draws.
    tftReady = tftBegin();
    if (!tftReady) Serial.println("[TFT] not ready: continuing with the phones and the browser only");
    else {
        tft.fillScreen(BLACK);
        tft.setTextColor(WHITE);
        tft.setTextSize(2);
        tft.setCursor(20, 200); tft.print("Remote GFX Demo");
        tft.setCursor(20, 228); tft.print("starting...");
    }

    // Callbacks only set flags.  They may run on a network task, so no drawing here.
    transport.add(ble);
    transport.add(wifi);
    transport.add(web);
    if (tftReady) {
        transport.add(tft);                   // the real TFT: plain Adafruit_GFX calls, always available
        transport.setLocalTouch(tftTouch);    // and its touch panel
    }

    transport.onDisplayAvailable([](bool available) {
        if (available) repaintPending = true;           // any display (re)joined: redraw what is on screen
    });
    transport.onKey([](uint8_t key) {
        if (key == '1') menuRequested = true;           // toolbar button 1 = "Menu"
        else if (key == '2') autoRequested = true;      // toolbar button 2 = "Auto" (Breakout)
    });
    transport.onConnected([]() { Serial.println("[Multi] a display connected"); });
    transport.onDisconnected([]() { Serial.println("[Multi] last display disconnected"); });

    // Our own WiFi network, open, no station connection at all.
    wifi.setSoftAP(AP_SSID, nullptr, 0);
    web.setSoftAP(AP_SSID, nullptr, 0);
    // web.setCaptiveHelpers(true);              // any name reaches us; phones stay on this network

    ble.setDeviceName(BLE_NAME);
    ble.begin();         // advertises, waits for the iPhone app
    web.begin();         // starts the access point, serves the page, waits for a browser
    wifi.begin();        // shares the access point: TCP server for the iPhone app

    apStarted = ((int)WiFi.getMode() & (int)WIFI_AP) && WiFi.softAPIP() != IPAddress(0, 0, 0, 0);
    apIp      = WiFi.softAPIP().toString();
    linksStarted = true;
    Serial.printf("[Demo] WiFi network \"%s\" %s, address http://%s  (or http://%s.local)\n",
                  AP_SSID, apStarted ? "started" : "FAILED", apIp.c_str(), HOST_NAME);
}

// ── loop() ───────────────────────────────────────────────────────────────────

void loop()
{
    pollConsole();
    pollLinks();

    if (menuRequested) {
        menuRequested = false;
        if (app != APP_MENU) enterApp(APP_MENU);
    }

    if (repaintPending && transport.canSend()) {
        repaintPending = false;
        repaintCurrent();
    }

    if (!transport.canSend()) { delay(20); return; }

    switch (app) {
        case APP_MENU: {
            if (statusDirty) { statusDirty = false; menuUpdateStatus(); }
            while (ts.available()) {
                TSPoint p = ts.getQueuedPoint();
                if (p.z <= RemoteTouchScreen::MINPRESSURE) continue;
                if (inRect(BTN_PAINT, p.x, p.y))         { enterApp(APP_PAINT);    break; }
                if (inRect(BTN_BREAKOUT, p.x, p.y))      { enterApp(APP_BREAKOUT); break; }
            }
            delay(10);
            break;
        }
        case APP_PAINT:    paintLoop(); break;
        case APP_BREAKOUT: boLoop();    break;
    }
}
