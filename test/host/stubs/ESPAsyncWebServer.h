// A fake web server: the test makes "browsers" and hands their events to the handler.
#pragma once
#include <Arduino.h>
#include <map>
#include <vector>

struct AsyncWebSocketClient {
    uint32_t n;
    bool ready = true, open = true, failSend = false;
    int closeCode = 0;
    std::vector<uint8_t> got;
    explicit AsyncWebSocketClient(uint32_t id) : n(id) {}
    uint32_t id() const { return n; }
    size_t queued = 0;
    size_t queueLen() const { return queued; }
    bool canSend() const { return ready; }
    bool binary(const uint8_t *d, size_t len) { if (failSend) return false; got.insert(got.end(), d, d + len); return true; }
    void close(int code = 0, const char * = nullptr) { open = false; closeCode = code; }
    IPAddress remoteIP() const { return IPAddress(); }
};
enum AwsEventType { WS_EVT_CONNECT, WS_EVT_DISCONNECT, WS_EVT_DATA };
struct AsyncWebSocket;
using AwsHandler = std::function<void(AsyncWebSocket *, AsyncWebSocketClient *, AwsEventType, void *, uint8_t *, size_t)>;
struct AsyncWebSocket {
    AwsHandler handler;
    std::map<uint32_t, AsyncWebSocketClient *> clients;
    static AsyncWebSocket *last;
    explicit AsyncWebSocket(const char *) { last = this; }
    void onEvent(AwsHandler h) { handler = h; }
    AsyncWebSocketClient *client(uint32_t id) { return clients.count(id) ? clients[id] : nullptr; }
    void cleanupClients() {}
    void connect(AsyncWebSocketClient &c) { clients[c.n] = &c; handler(this, &c, WS_EVT_CONNECT, nullptr, nullptr, 0); }
    void disconnect(AsyncWebSocketClient &c) { handler(this, &c, WS_EVT_DISCONNECT, nullptr, nullptr, 0); clients.erase(c.n); }
};
struct AsyncWebServerResponse { void addHeader(const char *, const char *) {} };
struct AsyncWebServerRequest {
    AsyncWebServerResponse r;
    AsyncWebServerResponse *beginResponse(int, const char *, const uint8_t *, size_t) { return &r; }
    void send(AsyncWebServerResponse *) {} void send(int) {} void send(int, const char *, const char *) {}
    void redirect(const char *) {}
    String url() const { return "/"; }
};
#define HTTP_GET 1
struct AsyncWebServer {
    explicit AsyncWebServer(uint16_t) {}
    void addHandler(AsyncWebSocket *) {}
    void on(const char *, int, std::function<void(AsyncWebServerRequest *)>) {}
    void onNotFound(std::function<void(AsyncWebServerRequest *)>) {}
    void begin() {}
};
