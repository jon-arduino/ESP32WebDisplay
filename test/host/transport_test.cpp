// WebTransport on a PC with fake browsers: order, backpressure, connect, drop, history, several at once.
// GfxClients (core) does the work; this checks it through the WebSocket server.
#include <WebTransport.h>
#include <vector>
#include <algorithm>

uint32_t fakeMs = 1;
std::function<void()> onDelay;
AsyncWebSocket *AsyncWebSocket::last = nullptr;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static std::vector<uint8_t> frame(size_t n, uint8_t first)
{
    std::vector<uint8_t> f(n);
    for (size_t i = 0; i < n; i++) f[i] = (uint8_t)(first + i);
    return f;
}
static void send(WebTransport &t, const std::vector<uint8_t> &f) { t.send(f.data(), (uint16_t)f.size()); }
static std::vector<uint8_t> join(std::vector<uint8_t> a, const std::vector<uint8_t> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// What a browser sends back.
static void say(AsyncWebSocket &ws, AsyncWebSocketClient &c, uint8_t cmd, std::vector<uint8_t> p)
{
    std::vector<uint8_t> f = {BC_MAGIC, (uint8_t)(p.size() + 1), 0, cmd};
    f.insert(f.end(), p.begin(), p.end());
    ws.handler(&ws, &c, WS_EVT_DATA, nullptr, f.data(), f.size());
}

// The wiring for several browsers (the rules themselves are tested in the core: clients_test.cpp).
static void several()
{
    WebTransport t("ssid", "password");
    int joins = 0, leaves = 0, keys = 0;
    t.onConnected([&] { joins++; });
    t.onDisconnected([&] { leaves++; });
    t.onKey([&](uint8_t) { keys++; });
    t.begin();
    AsyncWebSocket &ws = *AsyncWebSocket::last;

    AsyncWebSocketClient a(1), b(2), c(3), d(4), e(5);
    ws.connect(a);
    ws.connect(b);
    say(ws, b, BC_CMD_KEY1, {});                        // each browser's bytes reach the parser
    CHECK(joins == 1 && keys == 1);

    ws.connect(c);
    ws.connect(d);
    ws.connect(e);                                      // no place left: refused with our close code
    CHECK(t.browserCount() == 4 && !e.open && e.closeCode == 4002);
    ws.disconnect(e);
    CHECK(t.browserCount() == 4 && leaves == 0);

    ws.disconnect(a);
    ws.disconnect(b);
    ws.disconnect(c);
    ws.disconnect(d);
    CHECK(leaves == 1 && t.browserCount() == 0 && !t.canSend());
}

// What this transport adds to GfxClientTransport: when the radio may sleep, and refusing browsers
// after dropLink().
static void sleepAndDropLink()
{
    WebTransport t("ssid", "password");
    t.begin();
    AsyncWebSocket &ws = *AsyncWebSocket::last;
    CHECK(WiFi.sleeping);
    AsyncWebSocketClient a(1), b(2), c(3);
    ws.connect(a);
    CHECK(!WiFi.sleeping);
    ws.disconnect(a);
    CHECK(WiFi.sleeping);

    t.dropLink(5000);                                    // also with no browser there
    ws.connect(b);
    CHECK(!b.open && !t.canSend());
    ws.disconnect(b);
    fakeMs += 5000;
    ws.connect(c);
    CHECK(c.open && t.canSend());
    ws.disconnect(c);
}

int main()
{
    WebTransport t("ssid", "password");
    int joins = 0, leaves = 0;
    t.onConnected([&] { joins++; });
    t.onDisconnected([&] { leaves++; });
    t.setBufferSize(24576);                             // room for the big frames below
    t.begin();
    AsyncWebSocket &ws = *AsyncWebSocket::last;

    send(t, frame(10, 1));                              // no browser: nothing kept
    CHECK(t.txSpace() == 0 && !t.canSend());

    AsyncWebSocketClient a(1);
    ws.connect(a);
    CHECK(joins == 1 && t.canSend());
    const size_t room = t.txSpace();
    CHECK(room == 24576);
    send(t, frame(10, 1));
    send(t, frame(20, 50));
    CHECK(t.txSpace() == room - 30);
    t.flush();
    CHECK(a.got == join(frame(10, 1), frame(20, 50)));
    CHECK(t.txSpace() == room);

    a.got.clear();                                      // many buffers' worth, in order
    std::vector<uint8_t> all;
    for (int i = 0; i < 200; i++) {
        std::vector<uint8_t> f = frame(1 + (i * 37) % 900, (uint8_t)i);
        all = join(all, f);
        send(t, f);
        if (i % 7 == 0) t.flush();
    }
    t.flush();
    CHECK(a.got == all);

    a.got.clear();                                      // full buffer: send() waits for the browser
    a.ready = false;
    send(t, frame(20000, 3));
    onDelay = [&] { a.ready = true; t.flush(); };       // the drain task runs meanwhile
    send(t, frame(10000, 9));
    onDelay = nullptr;
    t.flush();
    CHECK(a.got == join(frame(20000, 3), frame(10000, 9)) && a.open);

    a.got.clear();                                      // a browser that never reads is dropped
    a.ready = false;
    send(t, frame(20000, 3));
    uint32_t before = millis();
    send(t, frame(10000, 9));
    CHECK(millis() - before >= 10000 && !a.open);
    ws.disconnect(a);
    CHECK(leaves == 1 && !t.canSend());

    AsyncWebSocketClient b(2);                          // the next browser gets nothing old
    ws.connect(b);
    CHECK(t.txSpace() == room);
    send(t, frame(5, 7));
    t.flush();
    CHECK(b.got == frame(5, 7));

    ws.disconnect(b);
    AsyncWebSocketClient c(3);
    ws.connect(c);

    c.got.clear();
    send(t, frame(100, 1));
    t.reset();                                          // reset() throws away what is waiting
    t.flush();
    CHECK(c.got.empty() && t.txSpace() == room);

    c.got.clear();                                      // flush() inside a callback does not wait
    c.queued = 2;
    bool waited = false;
    t.onKey([&](uint8_t) { send(t, frame(5, 3)); t.flush(); });
    onDelay = [&] { waited = true; };
    say(ws, c, BC_CMD_KEY1, {});
    onDelay = nullptr;
    t.onKey(nullptr);
    CHECK(!waited && c.got.empty());
    c.queued = 0;
    t.flush();
    CHECK(c.got == frame(5, 3));

    c.got.clear();
    c.queued = 2;                                       // two waiting in the server: hold the rest
    send(t, frame(5, 3));
    bool held = false;                                  // flush() waits for the browser
    onDelay = [&] { held = c.got.empty(); c.queued = 1; };
    t.flush();
    onDelay = nullptr;
    CHECK(held && c.got == frame(5, 3));
    c.queued = 0;

    c.failSend = true;                                  // the server cannot queue the bytes: drop
    send(t, frame(5, 1));
    t.flush();
    CHECK(!c.open);

    // A browser that joins late gets the settings and everything since the last clear screen.
    ws.disconnect(c);
    auto cmd = [](uint8_t op, std::vector<uint8_t> p) {
        std::vector<uint8_t> f = {0xA5, (uint8_t)(p.size() + 1), 0, op};
        f.insert(f.end(), p.begin(), p.end());
        return f;
    };
    auto has = [](const std::vector<uint8_t> &in, const std::vector<uint8_t> &f) {
        return std::search(in.begin(), in.end(), f.begin(), f.end()) != in.end();
    };
    const auto clear = cmd(GFX_CMD_FILL_SCREEN, {0, 0}), before_ = cmd(GFX_CMD_DRAW_PIXEL, {1, 0, 1, 0, 9, 9}),
               after = cmd(GFX_CMD_DRAW_PIXEL, {2, 0, 2, 0, 9, 9}), ask = cmd(GFX_CMD_VERSION_QUERY, {});
    send(t, cmd(GFX_CMD_BEGIN, {64, 0, 32, 0}));       // no browser: recorded
    send(t, before_);
    send(t, clear);
    send(t, ask);
    send(t, after);
    AsyncWebSocketClient d(4);
    ws.connect(d);
    t.flush();
    CHECK(has(d.got, cmd(GFX_CMD_BEGIN, {64, 0, 32, 0})) && has(d.got, join(clear, after)));
    CHECK(!has(d.got, before_) && !has(d.got, ask));

    d.got.clear();                                      // more than the buffer holds: no history
    for (int i = 0; i < 3000; i++) { send(t, after); if (i % 100 == 0) t.flush(); }
    ws.disconnect(d);
    AsyncWebSocketClient e(5);
    ws.connect(e);
    t.flush();
    CHECK(e.got.empty());

    for (int psram = 0; psram < 2; psram++)             // the default buffer, and one the sketch chose
        for (size_t mine : {0, 12000}) {
            fakePsram = psram;
            WebTransport w("ssid", "password");
            if (mine) w.setBufferSize(mine);
            w.begin();
            AsyncWebSocketClient c2(9);
            AsyncWebSocket::last->connect(c2);
            CHECK(w.txSpace() == (mine ? mine : psram ? 16384u : 8192u));
            AsyncWebSocket::last->disconnect(c2);
        }

    several();
    sleepAndDropLink();
    printf("%s web transport\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
