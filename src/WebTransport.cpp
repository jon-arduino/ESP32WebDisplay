#include "WebTransport.h"
#include "web/WebDisplayPage.h"
#include <ESPmDNS.h>
#include <algorithm>
#include <esp_wifi.h>
#if defined(__has_include)
#  if __has_include("esp_netif.h")
#    include <esp_netif.h>
#    define GFX_HAVE_ESP_NETIF 1
#  endif
#endif

// AsyncWebSocketClient::binary() returns bool in current ESPAsyncWebServer forks and void in older ones.
template <class C> static auto wsEnqueued(C *c, const uint8_t *d, size_t n, int) -> decltype(static_cast<bool>(c->binary(d, n))) { return c->binary(d, n); }
template <class C> static bool wsEnqueued(C *c, const uint8_t *d, size_t n, long) { c->binary(d, n); return true; }
template <class C> static bool wsEnqueued(C *c, const uint8_t *d, size_t n) { return wsEnqueued(c, d, n, 0); }

WebTransport::WebTransport(const char *ssid, const char *password, const char *hostname, uint16_t port)
    : _ssid(ssid), _password(password), _hostname(hostname), _port(port), _server(port), _ws("/ws")
{
    for (int i = 0; i < MAX_BROWSERS; i++) {
        BackChannelParser &p = _b[i].parser;
        p.onTouch([this, i](uint8_t cmd, int16_t x, int16_t y, uint8_t z) {
            if (!acceptInput(i, cmd == BC_CMD_TOUCH_DOWN, cmd == BC_CMD_TOUCH_UP)) return;
            if (cmd != BC_CMD_TOUCH_UP) { _lastX = x; _lastY = y; }
            if (_onTouch) _onTouch(cmd, x, y, z);
        });
        p.onKey([this, i](uint8_t k) { if (acceptInput(i, false, false) && _onKey) _onKey(k); });
        p.onDisplayAvailable([this, i](bool on) { onAvailability(i, on); });
        p.onRedrawRequest([this, i]() {                 // a page back in front; the others never lost it
            for (int k = 0; k < MAX_BROWSERS; k++) if (k != i && _b[k].used && _b[k].visible) return;
            if (_onRedraw) _onRedraw();
        });
        p.onVersion([this](uint8_t major, uint8_t minor, uint32_t caps) { if (_onVersion) _onVersion(major, minor, caps); });
#ifdef GFX_FONT_SLOTS
        p.onFontReply([this](const uint8_t *d, size_t n) {
            if (!_onFont) return;
            // With several browsers, one keeping a font says nothing about the others: say no.
            if (_count > 1 && n == 2) { const uint8_t none[2] = {d[0], 0}; _onFont(0, none, 2); }
            else _onFont(0, d, n);
        });
#endif
    }
}

void WebTransport::setSoftAP(const char *s, const char *p, uint32_t t) { _apSsid = s; _apPassword = p; _staTimeoutMs = t; }

String WebTransport::url() const {
    IPAddress ip = _apMode ? WiFi.softAPIP() : WiFi.localIP();
    return "http://" + ip.toString() + (_port == 80 ? "" : ":" + String(_port)) + "/";
}

// True when the access point is already up with this name (the phone transport may have started it).
static bool softApRunningAs(const char *ssid) {
    wifi_mode_t mode;
    if (esp_wifi_get_mode(&mode) != ESP_OK || (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)) return false;
    wifi_config_t cfg;
    if (esp_wifi_get_config(WIFI_IF_AP, &cfg) != ESP_OK) return false;
    size_t n = strlen(ssid);
    return cfg.ap.ssid_len == n && memcmp(cfg.ap.ssid, ssid, n) == 0;
}

// Make the access point's DHCP server tell joining devices to use this board as their DNS server.
// Without it a device keeps the DNS server of its other networks (Ethernet, mobile data) and a typed
// name like http://gfx never reaches the DNSServer below.
static void offerThisBoardAsDns() {
#ifdef GFX_HAVE_ESP_NETIF
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap) return;
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(ap, &info) != ESP_OK) return;
    esp_netif_dns_info_t dns;
    memset(&dns, 0, sizeof(dns));
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4 = info.ip;
    esp_netif_dhcps_stop(ap);
    esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns);
    uint8_t offer = 1;
    esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer));
    esp_netif_dhcps_start(ap);
    Serial.println("[Web] DHCP offers this board as the DNS server");
#endif
}

void WebTransport::startSoftAP() {
    if (softApRunningAs(_apSsid)) { _apMode = true; return; }          // shared with WiFiTransport
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(_apSsid, _apPassword, 1, 0, 8)) { Serial.println("[Web] SoftAP failed"); return; }   // channel 1, visible, up to 8 stations
    IPAddress ip(192, 168, 4, 1);                                       // same as WiFiTransport: phones get this board as gateway and DNS
    WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
    _apMode = true;
}

void WebTransport::begin() {
    if (!_mutex) _mutex = xSemaphoreCreateMutex();
    if (!_sendMutex) _sendMutex = xSemaphoreCreateMutex();
    if (!_tx.begin(MAX_TX)) Serial.println("[Web] not enough memory for the transmit buffer");

    WiFi.persistent(false);
    const bool apOnly = _apSsid && _staTimeoutMs == 0;      // no station connection at all
    if (apOnly) {
        startSoftAP();
        if (_captive && _apMode) { offerThisBoardAsDns(); _dns.start(53, "*", WiFi.softAPIP()); _dnsOn = true; }   // every name -> this board
    } else {
    WiFi.mode(_apSsid ? WIFI_AP_STA : WIFI_STA);
    WiFi.setHostname(_hostname.c_str());      // after mode(): the STA interface exists now
    WiFi.setAutoReconnect(true);
    WiFi.begin(_ssid, _password);
    Serial.print("[Web] Connecting");
    uint32_t t0 = millis(), lastTry = t0;
    while (WiFi.status() != WL_CONNECTED) {
        if (_apSsid && millis() - t0 >= _staTimeoutMs) {
            Serial.println("\n[Web] STA timeout - starting SoftAP");
            WiFi.disconnect(true);
            startSoftAP();
            break;
        }
        if (millis() - lastTry >= 10000) {     // retry: first attempt after a flash often fails
            Serial.printf("\n[Web] retrying (status %d)", WiFi.status());
            WiFi.disconnect();
            delay(100);
            WiFi.begin(_ssid, _password);
            lastTry = millis();
        }
        delay(500); Serial.print(".");
    }
    if (_captive && _apMode) { offerThisBoardAsDns(); _dns.start(53, "*", WiFi.softAPIP()); _dnsOn = true; }
    }   // station / access point
    Serial.println("\n[Web] WiFi up");
    if (MDNS.begin(_hostname.c_str())) MDNS.addService("http", "tcp", _port);
    startServer();
    _started = true;
    applyPowerSave();                      // idle: modem sleep; connected: awake
    xTaskCreatePinnedToCore(taskThunk, "webTx", 6144, this, 1, nullptr, 0);
    Serial.printf("\n[Web] Open %s  (or http://%s.local/)\n", url().c_str(), _hostname.c_str());
}

void WebTransport::startServer() {
    _ws.onEvent([this](AsyncWebSocket *s, AsyncWebSocketClient *c, AwsEventType t, void *a, uint8_t *d, size_t l) {
        onWsEvent(s, c, t, a, d, l);
    });
    _server.addHandler(&_ws);
    _server.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
        AsyncWebServerResponse *res = r->beginResponse(200, "text/html", WEB_DISPLAY_PAGE_GZ, WEB_DISPLAY_PAGE_GZ_LEN);
        res->addHeader("Content-Encoding", "gzip");
        res->addHeader("Cache-Control", "no-cache");
        r->send(res);
    });
    if (_captive) {
        // Phones and laptops probe a known URL to learn whether the network has internet.  Answering
        // like the real server makes them keep using this network; the DNS server sends every name here.
        _server.onNotFound([](AsyncWebServerRequest *r) {
            const String u = r->url();
            if (u == "/generate_204" || u == "/gen_204")                 { r->send(204); return; }                       // Android, Chrome
            if (u == "/hotspot-detect.html" || u == "/library/test/success.html")                                         // iOS, macOS
                { r->send(200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>"); return; }
            if (u == "/connecttest.txt") { r->send(200, "text/plain", "Microsoft Connect Test"); return; }               // Windows
            if (u == "/ncsi.txt")        { r->send(200, "text/plain", "Microsoft NCSI"); return; }                        // Windows (older)
            if (u == "/success.txt")     { r->send(200, "text/plain", "success\n"); return; }                             // Firefox
            r->redirect("/");                                                                                            // any other path: the display page
        });
    } else {
        _server.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "not found"); });
    }
    _server.begin();
}

int WebTransport::findBrowser(uint32_t id) const {
    for (int i = 0; i < MAX_BROWSERS; i++) if (_b[i].used && _b[i].id == id) return i;
    return -1;
}

void WebTransport::onWsEvent(AsyncWebSocket *, AsyncWebSocketClient *c, AwsEventType t, void *, uint8_t *data, size_t len) {
    switch (t) {
    case WS_EVT_CONNECT: {
        if (_holdOff) {                                    // dropLink() test: pretend to be out of range
            if ((int32_t)(millis() - _holdOffUntilMs) < 0) {
                Serial.printf("[Web] hold-off: refusing connection (%d ms left)\n", (int)(_holdOffUntilMs - millis()));
                c->close(); break;
            }
            _holdOff = false;
        }
        int i = 0;
        while (i < MAX_BROWSERS && _b[i].used) i++;
        if (i == MAX_BROWSERS) {
            Serial.printf("[Web] %d browsers already: refusing %s\n", MAX_BROWSERS, c->remoteIP().toString().c_str());
            c->close(WS_CLOSE_FULL, "full");
            break;
        }
        const bool first = _count == 0;
        Browser &b = _b[i];
        b.parser.reset();
        xSemaphoreTake(_mutex, portMAX_DELAY);
        b.used = true;
        b.id = c->id();
        b.joining = true;
        b.visible = false;
        b.lastInMs = millis();
        addBrowser(i);                                     // paints it from the history
        _count = _count + 1;
        xSemaphoreGive(_mutex);
        if (first) _linkEpoch = _linkEpoch + 1;
        _connected = true;
        applyPowerSave();                                  // browser connected: radio awake
        Serial.printf("[Web] browser %d of %d connected from %s\n", (int)_count, MAX_BROWSERS, c->remoteIP().toString().c_str());
        if (first && _onConnected) _onConnected();
        break;
    }
    case WS_EVT_DISCONNECT: {
        const int i = findBrowser(c->id());
        if (i < 0) break;                                  // a refused one
        const bool wasVisible = _b[i].visible;
        const bool fingerWasDown = _owner == i && _fingerDown;
        if (_owner == i) { _owner = -1; _fingerDown = false; }
        xSemaphoreTake(_mutex, portMAX_DELAY);
        removeBrowser(i);
        _b[i].used = false;
        _b[i].visible = false;
        _count = _count - 1;
        _connected = _count > 0;
        xSemaphoreGive(_mutex);
        Serial.printf("[Web] browser disconnected, %d left\n", (int)_count);
        if (fingerWasDown && _onTouch) _onTouch(BC_CMD_TOUCH_UP, _lastX, _lastY, 0);   // lift its finger
        bool seen = false;
        for (int k = 0; k < MAX_BROWSERS; k++) if (_b[k].used && _b[k].visible) seen = true;
        if (wasVisible && !seen && _count && _onAvailable) _onAvailable(false);       // the rest are hidden
        if (!_count) {
            applyPowerSave();                              // no browser: back to modem sleep
            if (_onDisconnected) _onDisconnected();
        }
        break;
    }
    case WS_EVT_DATA: {                                     // byte stream: fragments/messages are irrelevant
        const int i = findBrowser(c->id());
        if (i >= 0) { _b[i].lastInMs = millis(); _b[i].parser.feed(data, len); }
        break;
    }
    default: break;
    }
}

// The sketch hears that the display is available when the first browser shows it, not for each
// one that joins: those are painted from the history, unless it could not paint them.
void WebTransport::onAvailability(int i, bool on) {
    Browser &b = _b[i];
    bool others = false;
    for (int k = 0; k < MAX_BROWSERS; k++) if (k != i && _b[k].used && _b[k].visible) others = true;
    const bool unpainted = on && b.joining && !b.painted;
    b.visible = on;
    if (on) b.joining = false;
    if (!others) { if (_onAvailable) _onAvailable(on); }
    if (unpainted && (others || (_count > 1 && !_onAvailable))) repaintAll();
}

// The history could not paint a newcomer: ask the sketch to draw again, for everyone.
void WebTransport::repaintAll() {
    Serial.println("[Web] no history for the new browser: asking the sketch to repaint");
    _linkEpoch = _linkEpoch + 1;                          // fonts too
    if (_onAvailable)    _onAvailable(true);
    else if (_onRedraw)  _onRedraw();
    else if (_onConnected) _onConnected();
}

bool WebTransport::acceptInput(int i, bool down, bool up) {
    const uint32_t now = millis();
    if (_inputIdleMs && _owner != i) {
        // Free: nobody, or idle long enough.  A finger held still sends nothing, so one that is down
        // counts as lost only after 10 s (or twice the idle time, if that is longer).
        const uint32_t idle = now - _lastInputMs;
        const bool isFree = _owner < 0 || !_b[_owner].used || idle >= (_fingerDown ? std::max<uint32_t>(10000, 2 * _inputIdleMs) : _inputIdleMs);
        if (!isFree) return false;
        if (_fingerDown && _onTouch) _onTouch(BC_CMD_TOUCH_UP, _lastX, _lastY, 0);
        _fingerDown = false;
    }
    _owner = i;
    _lastInputMs = now;
    if (down) _fingerDown = true;
    if (up) _fingerDown = false;
    return true;
}

// A new browser: first the settings and everything since the last clear screen (when that is
// still in the buffer), then the frames sent from now on.
void WebTransport::addBrowser(int i) {
    Browser &b = _b[i];
    b.join.clear();
    b.painted = false;
    if (_tx.hasHistory()) {
        std::vector<uint8_t> past(_tx.historySize());
        _tx.copyHistory(past.data());
        _history.prelude(b.join);
        for (size_t at = 0; at + 4 <= past.size();) {          // the history is whole frames
            size_t n = 3 + (past[at + 1] | (past[at + 2] << 8));
            if (at + n > past.size()) break;
            if (GfxHistory::replayable(GfxHistory::command(&past[at], n)))
                b.join.insert(b.join.end(), past.begin() + at, past.begin() + at + n);
            at += n;
        }
        // A font the history only asked about is in the first browser's cache, maybe not in others'.
        b.painted = _count == 0 || _history.fontsComplete();
    }
    b.reader = _tx.addReader();
}

void WebTransport::removeBrowser(int i) {
    _tx.removeReader(_b[i].reader);
    _b[i].reader = -1;
    std::vector<uint8_t>().swap(_b[i].join);
}

// A frame that has just gone into the buffer: note where the picture starts and what the
// settings were there.
void WebTransport::record(const uint8_t *data, uint16_t len) {
    const uint8_t cmd = GfxHistory::command(data, len);
    if (GfxHistory::startsPicture(cmd)) { _history.save(); _tx.mark(len); }
    _history.observe(data, len);
    if (cmd == GFX_CMD_CLOSE_DISPLAY) { _history.save(); _tx.mark(); }   // the screen is black again
    if (!_history.intact()) _tx.dropMark();
}

void WebTransport::send(const uint8_t *data, uint16_t len) {
    if (!_mutex) return;
    if (len > MAX_TX) {                                  // could never fit: refuse instead of stalling 10 s and dropping the link
        Serial.printf("[Web] send(): %u byte frame exceeds the %u byte buffer -- dropped\n", (unsigned)len, (unsigned)MAX_TX);
        _dropFrames++;
        return;
    }
    uint32_t t0 = millis();
    for (;;) {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        if (_tx.append(data, len)) {
            record(data, len);
            if (_count) {
                _bytesIn += len;
                const size_t fill = _tx.capacity() - _tx.freeSpace();
                if (fill > _maxFill) _maxFill = fill;
            }
            xSemaphoreGive(_mutex);
            return;
        }
        if (!_tx.capacity()) { xSemaphoreGive(_mutex); return; }     // no memory for the buffer
        // Full: wait for the slowest browser.  After 10 s drop whoever leaves no room.  Dropping just
        // this frame would corrupt the picture; the page reconnects and is painted from the history.
        const bool give_up = millis() - t0 > WAIT_MS;
        uint32_t slow[MAX_BROWSERS];
        int nSlow = 0;
        if (give_up) {
            for (int i = 0; i < MAX_BROWSERS; i++)
                if (_b[i].used && _b[i].reader >= 0 && _tx.pending(_b[i].reader) + len > _tx.capacity()) {
                    slow[nSlow++] = _b[i].id;
                    removeBrowser(i);
                }
        }
        xSemaphoreGive(_mutex);
        _stalls++;
        if (give_up) {
            for (int k = 0; k < nSlow; k++) {
                Serial.println("[Web] Dropping a browser: tx stalled");
                if (AsyncWebSocketClient *c = _ws.client(slow[k])) c->close();
            }
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

void WebTransport::drain() {
    if (!_connected || !_sendMutex) return;
    if (!xSemaphoreTake(_sendMutex, pdMS_TO_TICKS(20))) { _skipDrains++; return; }   // another thread is draining
    for (int i = 0; i < MAX_BROWSERS; i++) {
        Browser &b = _b[i];
        if (!b.used) continue;
        AsyncWebSocketClient *c = _ws.client(b.id);
        if (!c || !c->canSend()) continue;                       // else keep buffering
        std::vector<uint8_t> out;
        if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(5))) {
            out.swap(b.join);
            const size_t had = out.size(), more = _tx.pending(b.reader);
            out.resize(had + more);
            if (more) _tx.read(b.reader, out.data() + had, more);
            xSemaphoreGive(_mutex);
        }
        if (out.empty()) continue;
        _bytesOut += out.size();
        if (!wsEnqueued(c, out.data(), out.size())) {      // batch lost: the picture is now inconsistent,
            _sendFails++;                                  // so drop the connection; the page reconnects
            dropBrowser(i, "ws enqueue failed");           // and is painted again.
        }
    }
    xSemaphoreGive(_sendMutex);
}

size_t WebTransport::txSpace() const {
    if (!_connected || !_mutex) return 0;
    if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(5)) != pdTRUE) return 0;   // busy: "no room yet"
    size_t room = _tx.freeSpace();
    xSemaphoreGive(_mutex);
    return room;
}

void WebTransport::flush() { drain(); }

void WebTransport::dropBrowser(int i, const char *why) {
    if (!_b[i].used) return;
    Serial.printf("[Web] Dropping a browser: %s\n", why);
    if (AsyncWebSocketClient *c = _ws.client(_b[i].id)) c->close();
}

void WebTransport::disconnectClient() {
    size_t behind[MAX_BROWSERS] = {}, most = 0;
    if (xSemaphoreTake(_mutex, portMAX_DELAY)) {
        for (int i = 0; i < MAX_BROWSERS; i++) {
            if (_b[i].used) behind[i] = _tx.pending(_b[i].reader);
            if (behind[i] > most) most = behind[i];
        }
        xSemaphoreGive(_mutex);
    }
    for (int i = 0; i < MAX_BROWSERS; i++) if (behind[i] == most) dropBrowser(i, "disconnectClient");
}

void WebTransport::dropClient(const char *why) {
    for (int i = 0; i < MAX_BROWSERS; i++) dropBrowser(i, why);
}

void WebTransport::dropLink(uint32_t holdOffMs) {
    if (!_connected) return;
    Serial.printf("[Web] TEST: dropping link (refusing connections for %u ms)\n", (unsigned)holdOffMs);
    if (holdOffMs > 0) { _holdOffUntilMs = millis() + holdOffMs; _holdOff = true; }
    else _holdOff = false;
    dropClient("test dropLink");
}

void WebTransport::reset() { clearTx(); }

void WebTransport::clearTx() {
    if (!xSemaphoreTake(_mutex, portMAX_DELAY)) return;
    _tx.clear();
    for (int i = 0; i < MAX_BROWSERS; i++) _b[i].join.clear();
    xSemaphoreGive(_mutex);
}

// Sent past the buffer, so that pings do not fill up the history.
void WebTransport::ping() {
    static const uint8_t frame[] = {0xA5, 0x01, 0x00, GFX_CMD_PING};
    if (!xSemaphoreTake(_sendMutex, pdMS_TO_TICKS(20))) return;
    for (int i = 0; i < MAX_BROWSERS; i++) {
        if (!_b[i].used) continue;
        AsyncWebSocketClient *c = _ws.client(_b[i].id);
        if (c && c->canSend()) wsEnqueued(c, frame, sizeof(frame));
    }
    xSemaphoreGive(_sendMutex);
}

void WebTransport::taskThunk(void *p) {
    WebTransport *self = static_cast<WebTransport *>(p);
    uint32_t lastPing = millis();
    for (;;) {
        self->drain();
        self->_ws.cleanupClients();
        if (self->_dnsOn) self->_dns.processNextRequest();
        static uint32_t lastStat = 0;
        if (self->_statsMs && self->_connected && millis() - lastStat >= self->_statsMs) {
            lastStat = millis();
            Serial.printf("[Web] browsers=%d in=%u out=%u maxFill=%u stalls=%u drops=%u skipDrains=%u sendFails=%u heap=%u\n",
                          (int)self->_count, (unsigned)self->_bytesIn, (unsigned)self->_bytesOut,
                          (unsigned)self->_maxFill, (unsigned)self->_stalls, (unsigned)self->_dropFrames,
                          (unsigned)self->_skipDrains, (unsigned)self->_sendFails, (unsigned)ESP.getFreeHeap());
        }
        for (int i = 0; i < MAX_BROWSERS; i++) {          // browser/laptop vanished without a close
            Browser &b = self->_b[i];
            if (b.used && millis() - b.lastInMs > DEAD_MS) {
                b.lastInMs = millis();                    // give the close time to complete
                self->dropBrowser(i, "no data from browser");
            }
        }
        if (self->_connected && millis() - lastPing >= 3000) {
            self->ping();
            lastPing = millis();
        }
        vTaskDelay(pdMS_TO_TICKS(DRAIN_MS));
    }
}
