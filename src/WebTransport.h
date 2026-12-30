#pragma once
// -----------------------------------------------------------------------------
//  WebTransport - GraphicsTransport that serves a web page and talks the standard
//  display protocol over a WebSocket (/ws). Up to four browser tabs show the display.
//
//    WebTransport transport(WIFI_SSID, WIFI_PASS, "esp32-display");
//    ESP32PhoneDisplay display(transport);
//    RemoteTouchScreen ts(transport);
//    transport.onConnected([]{ ...set a flag; draw from loop()... });
//    transport.begin();            // then open http://esp32-display.local/
//
//  Callbacks run on the network task: only set flags there, draw from loop().
//  Browser option: http://host/?flush=50 sets the idle auto-present time in ms.
// -----------------------------------------------------------------------------
#include <Arduino.h>
#if defined(__has_include)
#  if __has_include("esp_bt.h")
#    include "esp_bt.h"
#  endif
#endif
#include <functional>
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <GraphicsTransport.h>
#include <GraphicsProtocol.h>   // GFX_MAX_FRAME_BYTES (newer core only)
#include <GfxClients.h>         // several browsers: buffer, join paint, input (newer core only)

class WebTransport : public GraphicsTransport, private GfxClientLink
{
public:
    WebTransport(const char *ssid, const char *password,
                 const char *hostname = "esp32-display", uint16_t port = 80);

    // Optional: start a SoftAP if the station connection fails within staTimeoutMs.
    // staTimeoutMs == 0: access point only, no station connection is tried (apPassword nullptr =
    // open network).  WiFiTransport (ESP32PhoneDisplay) can use the same access point: whichever
    // begin() runs first starts it, the other shares it.
    void setSoftAP(const char *apSsid, const char *apPassword, uint32_t staTimeoutMs = 15000);

    // Access point helpers for phones and laptops that join it (call before begin(); no effect
    // when the board is on a normal WiFi network):
    //   * any name typed in a browser (http://gfx, http://anything.com) reaches this board, and
    //   * the "is there internet?" probes that iOS, Android, Windows and Firefox send are answered
    //     as "yes", so the phone stays on this network instead of switching to mobile data.
    // Anything else typed after a name is redirected to the display page.
    void setCaptiveHelpers(bool on = true) { _captive = on; }
    bool isApMode() const { return _apMode; }
    void setDeviceName(const char *name) { _hostname = name; }
    // WiFi power saving. Default: modem sleep while no browser is connected, radio
    // awake while one is (inbound pongs/touch are otherwise delayed 100-300 ms).
    //   setPowerSave(false)               always awake
    //   setPowerSaveWhileConnected(true)  also sleep while connected (battery; laggy)
    void setPowerSave(bool enable)               { _powerSave = enable; applyPowerSave(); }
    void setPowerSaveWhileConnected(bool enable) { _sleepWhileConnected = enable; applyPowerSave(); }

    // Print the "[Web] in=... out=... heap=..." diagnostics line every ms milliseconds while a
    // browser is connected. 0 = off (default).
    void setStatsInterval(uint32_t ms) { _statsMs = ms; }

    // Size of the buffer between the sketch and the browsers, at least 4 KB.  Default: 8 KB, or 16 KB
    // on a board with PSRAM.  Larger covers longer breaks and more history for a browser that joins;
    // smaller saves RAM.  Call before begin().
    void setBufferSize(size_t bytes) { _bufferSize = bytes; }

    // Several browsers: up to MAX_BROWSERS show the same picture.  A new one is painted from the
    // history while the others carry on; one more than that is refused.  The sketch hears
    // onConnected for the first browser and onDisconnected when the last one leaves.  A browser
    // that cannot keep up slows the sketch, and one that stops reading is dropped.
    static constexpr int MAX_BROWSERS = GfxClients::MAX;
    int browserCount() const { return _clients.count(); }
    // One browser at a time has touch and keys: it keeps them until it has been idle this long.
    // 0 = take input from all of them.
    void setInputIdleMs(uint32_t ms) { _clients.setInputIdleMs(ms); }

    // TEST AID: close the browser connections now. With holdOffMs > 0 also close every
    // new connection for that long ("out of range"); the page keeps retrying.
    void dropLink(uint32_t holdOffMs = 0);

    void begin();                          // blocking WiFi connect, then serves the page

    // GraphicsTransport
    bool canSend() const override { return _clients.connected(); }
    // send() records even with no browser, so a browser that (re)connects is painted with all
    // that was drawn since the last fillScreen() or begin() -- while that fits the buffer.  Not
    // `override`: see below.
    bool keepsHistory() const { return true; }
    // In a MultiTransport, browsers and the WiFi app read one shared buffer (needs the newer core).
    bool shareLog(const std::shared_ptr<GfxLog> &log) override { return _clients.share(log); }
    void send(const uint8_t *data, uint16_t len) override;
    // Returns when the fastest display has been handed what was drawn (not: has drawn it); a
    // display that takes nothing for 10 s is dropped.  Inside a callback it does not wait.
    void flush() override;
    void reset() override;
    void onTouch(std::function<void(uint8_t, int16_t, int16_t, uint8_t)> cb) override { _clients.onTouch(cb); }

    // These match the optional virtuals on newer GraphicsTransport (ESP32PhoneDisplay 1.2+), so
    // MultiTransport can drive this transport. No `override` keyword: kept from when the
    // library also built against ESP32PhoneDisplay 1.1.x (it now needs GfxSharedBuffer).
    void onConnected(std::function<void()> cb)             { _clients.onConnected(cb); }
    void onDisconnected(std::function<void()> cb)          { _clients.onDisconnected(cb); }
    void onKey(std::function<void(uint8_t)> cb)            { _clients.onKey(cb); }
    void onRedrawRequest(std::function<void()> cb)         { _clients.onRedrawRequest(cb); }
    void onDisplayAvailable(std::function<void(bool)> cb)  { _clients.onDisplayAvailable(cb); }
    // Screen readback: one browser answers, the longest connected of those showing.
    void onPixelReply(PixelReplyFn cb)                     { _clients.onPixelReply(cb); }
    // Each browser is a display of its own, named by its IP address.
    uint8_t displays(GfxDisplayInfo *list, uint8_t max)    { return _clients.displays(list, max, GfxDisplayType::Web); }
    void setReader(uint32_t id)                            { _clients.setReader(id); }
    void onVersion(std::function<void(uint8_t, uint8_t, uint32_t)> cb) { _clients.onVersion(cb); }

#ifdef GFX_FONT_SLOTS   // ESP32PhoneDisplay 1.3+: fonts sent by the ESP, and which ones the browser keeps
    void onFontReply(FontReplyFn cb)        { _clients.onFontReply(cb); }
    uint32_t replySources() const { return _clients.connected() ? 1u : 0u; }   // the browsers answer as one, source 0
    uint32_t linkEpoch() const    { return _clients.linkEpoch(); }             // +1 when fonts must be sent again
#endif

    // MultiTransport hooks (same note as above). Free room in the transmit buffer, never
    // blocks; and closing the browser connections (the pages reconnect by themselves).
    size_t txSpace() const;
    // (A transport that has stopped draining: only the browsers furthest behind are closed.)
    void   disconnectClient();
    bool isClientConnected() const { return _clients.connected(); }
    String url() const;

private:
    static constexpr size_t   SMALL_TX  = 8192;    // default buffer size without PSRAM
    static constexpr size_t   MAX_TX    = 16384;   // ...and with it
#ifdef GFX_MAX_FRAME_BYTES
    static_assert(MAX_TX >= GFX_MAX_FRAME_BYTES, "a maximum-size frame must fit the web transmit buffer");
#endif
    static constexpr uint32_t DRAIN_MS  = 10;

    static constexpr uint16_t WS_CLOSE_FULL = 4002;       // WebSocket close code: all places taken (private-use range)

    void applyPowerSave() {
        if (!_started) return;
        bool sleep = _powerSave && (!_clients.connected() || _sleepWhileConnected);
        if (!sleep && bluetoothActive()) {
            // WiFi and BLE share the radio: ESP-IDF aborts if modem sleep is off while BLE is on.
            static bool told = false;
            if (!told) { told = true; Serial.println("[Web] BLE is active: keeping WiFi modem sleep on (required by ESP-IDF)"); }
            sleep = true;
        }
        WiFi.setSleep(sleep);
    }
    static bool bluetoothActive() {
#if defined(__has_include)
#  if __has_include("esp_bt.h")
        return esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE;
#  endif
#endif
        return false;
    }
    // GfxClientLink: a client id is the WebSocket client id
    bool ready(uint32_t id) override;
    bool write(uint32_t id, const uint8_t *data, size_t len) override;
    void close(uint32_t id) override;

    void startSoftAP();
    void startServer();
    void onWsEvent(AsyncWebSocket *s, AsyncWebSocketClient *c, AwsEventType t, void *arg, uint8_t *data, size_t len);
    static void taskThunk(void *p);

    const char *_ssid, *_password;
    String      _hostname;
    uint16_t    _port;
    const char *_apSsid = nullptr, *_apPassword = nullptr;
    uint32_t    _staTimeoutMs = 15000;
    bool        _powerSave = true, _sleepWhileConnected = false, _started = false, _apMode = false;
    bool        _captive = false, _dnsOn = false;
    DNSServer   _dns;

    AsyncWebServer _server;
    AsyncWebSocket _ws;
    size_t _bufferSize = 0;                   // 0 = the default for the board
    GfxClients _clients;                      // the browsers: shared buffer, join paint, input
    uint32_t    _statsMs = 0;                         // setStatsInterval(); 0 = no stats line
    volatile bool     _holdOff = false;               // dropLink(): refuse connections until...
    volatile uint32_t _holdOffUntilMs = 0;            // ...this millis() deadline
};
