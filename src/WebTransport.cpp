#include "WebTransport.h"
#include "web/WebDisplayPage.h"
#include <ESPmDNS.h>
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

// Messages waiting in the server for this client (0 on forks that cannot tell).
template <class C> static auto wsQueued(C *c, int) -> decltype(static_cast<size_t>(c->queueLen())) { return c->queueLen(); }
template <class C> static size_t wsQueued(C *, long) { return 0; }

WebTransport::WebTransport(const char *ssid, const char *password, const char *hostname, uint16_t port)
    : _ssid(ssid), _password(password), _hostname(hostname), _port(port), _server(port), _ws("/ws"), _clients(*this, "[Web]")
{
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
    if (!_bufferSize) _bufferSize = psramFound() ? MAX_TX : SMALL_TX;
    if (!_clients.begin(_bufferSize)) Serial.println("[Web] not enough memory for the transmit buffer");
    else if (_clients.capacity() < _bufferSize) Serial.printf("[Web] short of memory: transmit buffer is %u bytes\n", (unsigned)_clients.capacity());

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
        if (!_clients.add(c->id(), c->remoteIP().toString().c_str())) {
            Serial.printf("[Web] %d browsers connected: refusing %s\n", _clients.count(), c->remoteIP().toString().c_str());
            c->close(WS_CLOSE_FULL, "full");
            break;
        }
        applyPowerSave();                                  // browser connected: radio awake
        Serial.printf("[Web] browser %d of %d connected from %s\n", _clients.count(), MAX_BROWSERS, c->remoteIP().toString().c_str());
        break;
    }
    case WS_EVT_DISCONNECT:
        if (!_clients.remove(c->id())) break;              // a refused one
        Serial.printf("[Web] browser disconnected, %d left\n", _clients.count());
        applyPowerSave();                                  // no browser: back to modem sleep
        break;
    case WS_EVT_DATA:                                      // byte stream: fragments/messages are irrelevant
        _clients.receive(c->id(), data, len);
        break;
    default: break;
    }
}

bool WebTransport::ready(uint32_t id) {
    AsyncWebSocketClient *c = _ws.client(id);
    return c && c->canSend() && wsQueued(c, 0) < 2;      // each one waiting is a copy in RAM
}

bool WebTransport::write(uint32_t id, const uint8_t *data, size_t len) {
    AsyncWebSocketClient *c = _ws.client(id);
    return c && wsEnqueued(c, data, len);
}

void WebTransport::close(uint32_t id) {
    if (AsyncWebSocketClient *c = _ws.client(id)) c->close();
}

void WebTransport::send(const uint8_t *data, uint16_t len) { _clients.send(data, len); }
// As for the WiFi app: returns when the fastest display has been handed what was drawn.
void WebTransport::flush() { _clients.flushWait(); }
void WebTransport::reset() { _clients.clear(); }
size_t WebTransport::txSpace() const { return _clients.txSpace(); }
void WebTransport::disconnectClient() { _clients.closeSlowest("disconnectClient"); }

void WebTransport::dropLink(uint32_t holdOffMs) {
    if (!_clients.connected()) return;
    Serial.printf("[Web] TEST: dropping link (refusing connections for %u ms)\n", (unsigned)holdOffMs);
    if (holdOffMs > 0) { _holdOffUntilMs = millis() + holdOffMs; _holdOff = true; }
    else _holdOff = false;
    _clients.closeAll("test dropLink");
}

void WebTransport::taskThunk(void *p) {
    WebTransport *self = static_cast<WebTransport *>(p);
    uint32_t lastStat = 0;
    for (;;) {
        self->_clients.drain();
        self->_ws.cleanupClients();
        if (self->_dnsOn) self->_dns.processNextRequest();
        if (self->_statsMs && self->_clients.connected() && millis() - lastStat >= self->_statsMs) {
            lastStat = millis();
            const GfxClients::Stats &s = self->_clients.stats();
            Serial.printf("[Web] browsers=%d in=%u out=%u maxFill=%u stalls=%u drops=%u skipDrains=%u sendFails=%u heap=%u\n",
                          self->_clients.count(), (unsigned)s.bytesIn, (unsigned)s.bytesOut,
                          (unsigned)s.maxFill, (unsigned)s.stalls, (unsigned)s.dropFrames,
                          (unsigned)s.skipDrains, (unsigned)s.sendFails, (unsigned)ESP.getFreeHeap());
        }
        self->_clients.service();
        vTaskDelay(pdMS_TO_TICKS(DRAIN_MS));
    }
}
