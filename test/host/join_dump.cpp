// Plays a stream of frames into WebTransport; the browser connects after `join` of them.
// Writes what that browser received.  Exit 0: it was painted from the history, 2: there was none.
//   join_dump <frames.bin> <received.bin> <join>
#include <WebTransport.h>
#include <cstdlib>
#include <vector>

uint32_t fakeMs = 1;
std::function<void()> onDelay;
AsyncWebSocket *AsyncWebSocket::last = nullptr;

int main(int argc, char **argv)
{
    if (argc != 4) return 1;
    std::vector<uint8_t> in;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    for (int c; (c = fgetc(f)) != EOF;) in.push_back((uint8_t)c);
    fclose(f);

    WebTransport t("ssid", "password");
    t.begin();
    AsyncWebSocketClient browser(1);
    const long join = atol(argv[3]);
    bool painted = false;
    long index = 0;
    for (size_t at = 0; at + 4 <= in.size(); index++) {
        const size_t n = 3 + (in[at + 1] | (in[at + 2] << 8));
        if (index == join) {
            AsyncWebSocket::last->connect(browser);
            t.flush();
            painted = !browser.got.empty();
        }
        t.send(&in[at], (uint16_t)n);
        t.flush();
        at += n;
    }
    f = fopen(argv[2], "wb");
    if (!f) return 1;
    fwrite(browser.got.data(), 1, browser.got.size(), f);
    fclose(f);
    return painted ? 0 : 2;
}
