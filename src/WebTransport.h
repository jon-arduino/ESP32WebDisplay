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
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <GraphicsProtocol.h>
#include <transport/GfxClientTransport.h>   // shared with WiFiTransport (ESP32PhoneDisplay)

// GfxClientTransport has what a sketch calls (send, flush, callbacks, buffer size, power saving,
// dropLink), and GfxClients does the work it also does for phones: the outgoing buffer, painting a
// browser that connects, pings, input and dropping one that stops.  This class serves the page and
// moves bytes over the WebSocket.
class WebTransport : public GfxClientTransport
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
    // Print the "[Web] in=... out=... heap=..." diagnostics line every ms milliseconds while a
    // browser is connected. 0 = off (default).
    void setStatsInterval(uint32_t ms) { _statsMs = ms; }

    // Several browsers: up to MAX_BROWSERS show the same picture.  A new one is painted from the
    // history while the others carry on; one more than that is refused.  The sketch hears
    // onConnected for the first browser and onDisconnected when the last one leaves.  A browser
    // that cannot keep up slows the sketch, and one that stops reading is dropped.
    static constexpr int MAX_BROWSERS = GfxClients::MAX;
    int browserCount() const { return _clients.count(); }

    void begin();                          // blocking WiFi connect, then serves the page

    bool isClientConnected() const { return _clients.connected(); }
    String url() const;

private:
    static constexpr uint32_t DRAIN_MS  = 10;

    static constexpr uint16_t WS_CLOSE_FULL = 4002;       // WebSocket close code: all places taken (private-use range)

    // GfxClientTransport
    GfxDisplayType displayType() const override { return GfxDisplayType::Web; }
    void applyPowerSave() override { if (_started) WiFi.setSleep(mayModemSleep()); }   // station or access point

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
    bool        _started = false, _apMode = false;
    bool        _captive = false, _dnsOn = false;
    DNSServer   _dns;

    AsyncWebServer _server;
    AsyncWebSocket _ws;
    uint32_t    _statsMs = 0;                 // setStatsInterval(); 0 = no stats line
};
