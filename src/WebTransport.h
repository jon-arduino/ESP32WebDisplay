#pragma once
// -----------------------------------------------------------------------------
//  WebTransport - GraphicsTransport that serves a web page and talks the standard
//  display protocol over a WebSocket (/ws). One browser tab is the display.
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
#include <vector>
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <GraphicsTransport.h>
#include <BackChannelParser.h>
#include <GraphicsProtocol.h>   // GFX_MAX_FRAME_BYTES (newer core only)
#include <GfxSharedBuffer.h>    // core with several-browser support
#include <GfxHistory.h>

class WebTransport : public GraphicsTransport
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

    // TEST AID: close the browser connection now. With holdOffMs > 0 also close every
    // new connection for that long ("out of range"); the page keeps retrying.
    void dropLink(uint32_t holdOffMs = 0);

    void begin();                          // blocking WiFi connect, then serves the page

    // GraphicsTransport
    bool canSend() const override { return _connected; }
    // send() records even with no browser, so a browser that (re)connects is painted with all
    // that was drawn since the last fillScreen() or begin() -- while that fits the buffer.  Not
    // `override`: see below.
    bool keepsHistory() const { return true; }
    void send(const uint8_t *data, uint16_t len) override;
    void flush() override;
    void reset() override;
    void onTouch(std::function<void(uint8_t, int16_t, int16_t, uint8_t)> cb) override { _parser.onTouch(cb); }

    // These match the optional virtuals on newer GraphicsTransport (ESP32PhoneDisplay 1.2+), so
    // MultiTransport can drive this transport. No `override` keyword: kept from when the
    // library also built against ESP32PhoneDisplay 1.1.x (it now needs GfxSharedBuffer).
    void onConnected(std::function<void()> cb)             { _onConnected = cb; }
    void onDisconnected(std::function<void()> cb)          { _onDisconnected = cb; }
    void onKey(std::function<void(uint8_t)> cb)            { _parser.onKey(cb); }
    void onRedrawRequest(std::function<void()> cb)         { _parser.onRedrawRequest(cb); }
    void onDisplayAvailable(std::function<void(bool)> cb)  { _parser.onDisplayAvailable(cb); }
    void onVersion(std::function<void(uint8_t, uint8_t, uint32_t)> cb) { _parser.onVersion(cb); }

#ifdef GFX_FONT_SLOTS   // ESP32PhoneDisplay 1.3+: fonts sent by the ESP, and which ones the browser keeps
    void onFontReply(FontReplyFn cb) {
        _parser.onFontReply([cb](const uint8_t *p, size_t n) { if (cb) cb(0, p, n); });
    }
    uint32_t replySources() const { return _connected ? 1u : 0u; }   // one browser, source 0
    uint32_t linkEpoch() const    { return _linkEpoch; }             // +1 per connection
#endif

    // MultiTransport hooks (same note as above). Free room in the transmit buffer, never
    // blocks; and closing the browser connection (the page reconnects by itself).
    size_t txSpace() const;
    void   disconnectClient() { dropClient("disconnectClient"); }
    bool isClientConnected() const { return _connected; }
    String url() const;

private:
    static constexpr size_t   MAX_TX    = 24576;
#ifdef GFX_MAX_FRAME_BYTES
    static_assert(MAX_TX >= GFX_MAX_FRAME_BYTES, "a maximum-size frame must fit the web transmit buffer");
#endif
    static constexpr uint32_t DRAIN_MS  = 10;
    static constexpr uint32_t WAIT_MS   = 10000;   // backpressure: block the sketch rather than drop a frame (a dropped frame corrupts the picture)

    static constexpr uint16_t WS_CLOSE_REPLACED = 4001;   // WebSocket close code: another browser took over (private-use range)
    static constexpr uint32_t DEAD_MS   = 9000;    // no inbound byte (pongs arrive every 3 s) -> drop the connection

    void applyPowerSave() {
        if (!_started) return;
        bool sleep = _powerSave && (!_connected || _sleepWhileConnected);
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
    void dropClient(const char *why);
    void startSoftAP();
    void startServer();
    void onWsEvent(AsyncWebSocket *s, AsyncWebSocketClient *c, AwsEventType t, void *arg, uint8_t *data, size_t len);
    void drain();
    void ping();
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
    BackChannelParser _parser;
    SemaphoreHandle_t _mutex = nullptr;       // protects _tx, _reader, _history and _join
    SemaphoreHandle_t _sendMutex = nullptr;   // serialises drain(): read + send must be atomic or chunks reorder
    GfxSharedBuffer _tx;                      // outgoing frames; one reader per browser
    int         _reader = -1;                 // the connected browser's place in _tx
    void clearTx();
    void record(const uint8_t *data, uint16_t len);
    void addBrowser();                        // caller holds _mutex
    void removeBrowser();                     // caller holds _mutex
    GfxHistory  _history;                     // settings that go with the start of the history
    std::vector<uint8_t> _join;               // what a new browser gets before anything else
    // diagnostics (printed to Serial every 5 s while a browser is connected)
    volatile uint32_t _bytesIn = 0, _bytesOut = 0, _dropFrames = 0, _stalls = 0, _maxFill = 0, _skipDrains = 0, _sendFails = 0;
    volatile bool     _connected = false;
    volatile uint32_t _clientId  = 0;
    volatile uint32_t _linkEpoch = 0;                 // linkEpoch(): bumped on every browser connect
    uint32_t    _statsMs = 0;                         // setStatsInterval(); 0 = no stats line
    volatile uint32_t _lastInMs  = 0;                 // millis() of the last inbound byte (liveness)
    volatile bool     _holdOff = false;               // dropLink(): refuse connections until...
    volatile uint32_t _holdOffUntilMs = 0;            // ...this millis() deadline
    std::function<void()> _onConnected, _onDisconnected;
};
