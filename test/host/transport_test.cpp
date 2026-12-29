// WebTransport on a PC with fake browsers: order, backpressure, connect, drop, history, several at once.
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

static void several()
{
    WebTransport t("ssid", "password");
    int joins = 0, leaves = 0, redraws = 0, keys = 0;
    std::vector<int> shown, touches, have;
    t.onConnected([&] { joins++; });
    t.onDisconnected([&] { leaves++; });
    t.onRedrawRequest([&] { redraws++; });
    t.onDisplayAvailable([&](bool on) { shown.push_back(on); });
    t.onKey([&](uint8_t) { keys++; });
    t.onTouch([&](uint8_t cmd, int16_t, int16_t, uint8_t) { touches.push_back(cmd); });
    t.onFontReply([&](uint8_t, const uint8_t *p, size_t) { have.push_back(p[1]); });
    t.begin();
    AsyncWebSocket &ws = *AsyncWebSocket::last;
    auto cmd = [](uint8_t op, std::vector<uint8_t> p) {
        std::vector<uint8_t> f = {0xA5, (uint8_t)(p.size() + 1), 0, op};
        f.insert(f.end(), p.begin(), p.end());
        return f;
    };
    const auto clear = cmd(GFX_CMD_FILL_SCREEN, {0, 0}), dot = cmd(GFX_CMD_DRAW_PIXEL, {1, 0, 1, 0, 9, 9});
    const std::vector<uint8_t> at = {5, 0, 6, 0, 128};

    AsyncWebSocketClient a(1), b(2), c(3), d(4), e(5);
    ws.connect(a);
    say(ws, a, BC_CMD_DISPLAY_AVAILABLE, {1});
    CHECK(joins == 1 && shown == std::vector<int>{1});
    say(ws, a, BC_CMD_FONT_HAVE, {7, 3});               // one browser: its answer goes through
    send(t, clear);
    send(t, dot);
    t.flush();
    a.got.clear();

    ws.connect(b);                                      // painted alone; the others and the sketch hear nothing
    say(ws, b, BC_CMD_DISPLAY_AVAILABLE, {1});
    t.flush();
    CHECK(t.browserCount() == 2 && a.open && b.open);
    CHECK(a.got.empty() && !b.got.empty());
    CHECK(joins == 1 && shown.size() == 1 && redraws == 0);
    say(ws, a, BC_CMD_FONT_HAVE, {8, 3});               // several: fonts must be sent
    CHECK((have == std::vector<int>{3, 0}));

    b.got.clear();
    send(t, dot);                                       // both get what is drawn from now on
    t.flush();
    CHECK(a.got == dot && b.got == dot);

    say(ws, a, BC_CMD_KEY1, {});                        // a has the input; b waits until a is idle
    say(ws, b, BC_CMD_KEY1, {});
    say(ws, b, BC_CMD_TOUCH_DOWN, at);
    CHECK(keys == 1 && touches.empty());
    fakeMs += 1999;
    say(ws, b, BC_CMD_KEY1, {});
    CHECK(keys == 1);
    fakeMs += 1;
    say(ws, b, BC_CMD_TOUCH_DOWN, at);
    say(ws, a, BC_CMD_KEY1, {});
    CHECK(keys == 1 && (touches == std::vector<int>{BC_CMD_TOUCH_DOWN}));
    fakeMs += 9000;                                     // a finger held still keeps the input
    say(ws, a, BC_CMD_KEY1, {});
    CHECK(keys == 1);

    say(ws, b, BC_CMD_DISPLAY_AVAILABLE, {0});          // one page hidden: still shown elsewhere
    say(ws, b, BC_CMD_DISPLAY_AVAILABLE, {1});
    say(ws, b, BC_CMD_REDRAW_REQUEST, {});
    CHECK(shown.size() == 1 && redraws == 0);

    ws.connect(c);
    ws.connect(d);
    ws.connect(e);                                      // no place left: refused, nobody else disturbed
    CHECK(t.browserCount() == 4 && !e.open && e.closeCode == 4002);
    CHECK(a.open && b.open && c.open && d.open);
    ws.disconnect(e);
    CHECK(t.browserCount() == 4 && leaves == 0);

    ws.disconnect(b);                                   // its finger is lifted
    CHECK((touches == std::vector<int>{BC_CMD_TOUCH_DOWN, BC_CMD_TOUCH_UP}) && leaves == 0);
    ws.disconnect(c);
    ws.disconnect(d);

    ws.connect(b);                                      // a browser that stops reading is dropped, the other carries on
    t.flush();
    a.got.clear();
    b.ready = false;
    onDelay = [&] { t.flush(); };
    for (int i = 0; i < 40; i++) send(t, frame(1000, (uint8_t)i));
    onDelay = nullptr;
    t.flush();
    CHECK(!b.open && a.open && a.got.size() == 40000);
    ws.disconnect(b);

    ws.connect(b);                                      // disconnectClient(): only the one furthest behind
    t.flush();
    b.ready = false;
    send(t, frame(100, 1));
    t.flush();
    t.disconnectClient();
    CHECK(!b.open && a.open);
    ws.disconnect(b);

    shown.clear();                                      // no history now: the newcomer needs the sketch
    b.open = b.ready = true;
    ws.connect(b);
    const uint32_t epoch = t.linkEpoch();
    say(ws, b, BC_CMD_DISPLAY_AVAILABLE, {1});
    CHECK(shown == std::vector<int>{1} && t.linkEpoch() == epoch + 1);

    shown.clear();
    say(ws, a, BC_CMD_DISPLAY_AVAILABLE, {0});
    CHECK(shown.empty());
    say(ws, b, BC_CMD_DISPLAY_AVAILABLE, {0});          // the last one hidden
    CHECK(shown == std::vector<int>{0});
    ws.disconnect(a);
    ws.disconnect(b);
    CHECK(leaves == 1 && t.browserCount() == 0 && !t.canSend());
}

int main()
{
    WebTransport t("ssid", "password");
    int joins = 0, leaves = 0;
    t.onConnected([&] { joins++; });
    t.onDisconnected([&] { leaves++; });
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

    several();
    printf("%s web transport\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
