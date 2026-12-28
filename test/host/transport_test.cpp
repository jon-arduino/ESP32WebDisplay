// WebTransport on a PC with a fake browser: order, backpressure, connect, replace, drop.
#include <WebTransport.h>
#include <vector>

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

    b.got.clear();                                      // newer browser replaces the older one
    send(t, frame(100, 1));
    AsyncWebSocketClient c(3);
    ws.connect(c);
    CHECK(!b.open && b.closeCode == 4001);
    ws.disconnect(b);                                   // its late disconnect changes nothing
    CHECK(t.canSend());
    send(t, frame(5, 80));
    t.flush();
    CHECK(c.got == frame(5, 80) && b.got.empty());

    c.got.clear();
    send(t, frame(100, 1));
    t.reset();                                          // reset() throws away what is waiting
    t.flush();
    CHECK(c.got.empty() && t.txSpace() == room);

    c.failSend = true;                                  // the server cannot queue the bytes: drop
    send(t, frame(5, 1));
    t.flush();
    CHECK(!c.open);

    printf("%s web transport\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
