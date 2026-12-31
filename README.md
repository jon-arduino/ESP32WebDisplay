# ESP32WebDisplay

Use any web browser as a remote [Adafruit_GFX](https://github.com/adafruit/Adafruit-GFX-Library) display and touch screen for an ESP32. The ESP32 serves a page; the page renders the same binary graphics protocol as the [RemoteGFX](https://apps.apple.com/app/remotegfx/id6777516724) iPhone and iPad app, over a WebSocket. No app is needed for the browser.

Add-on for [ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay). It is a separate library so iPhone-only users don't need the web code and its extra dependency.

## What you can draw
Pixels, lines, rectangles, circles, triangles, bitmaps, text and custom fonts (`setFont` with any `GFXfont`), with the same pixels as Adafruit_GFX. The drawing functions come from ESP32PhoneDisplay, which does not have all of Adafruit_GFX yet: ellipses, rotated rectangles and some helpers are not there yet. The full list is in [Adafruit_GFX compatibility](https://github.com/jon-arduino/ESP32PhoneDisplay/blob/main/docs/adafruit-gfx-compatibility.md). Reading pixels back (`readPixels`, `readChecksum`, `captureScreen`) works too; with several browsers the longest connected one that is visible answers, or the one you choose with `displays()` and `setReadSource()`. For a quick picture, press S in the page to save it as a PNG.

## Requirements
- ESP32 or ESP32-S3
- [ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay) 1.3 (graphics API, protocol, touch), from the same release
- [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) and [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) (ESP32Async forks)
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)

## Install

Arduino IDE: install **ESP32PhoneDisplay** from the Library Manager, then this library and the others listed above (this one: download the ZIP from GitHub, then Sketch > Include Library > Add .ZIP Library).

PlatformIO: add `https://github.com/jon-arduino/ESP32WebDisplay.git` to `lib_deps`.

## Quick start
```cpp
#include <ESP32WebDisplay.h>

WebTransport      transport("YOUR_SSID", "YOUR_PASSWORD", "esp32-display");
ESP32PhoneDisplay display(transport);

volatile bool paintPending = false;

void setup() {
    transport.onDisplayAvailable([](bool available) { if (available) paintPending = true; });
    transport.begin();                     // prints the URL on Serial
}

void loop() {
    if (paintPending) {                    // never draw inside a callback
        paintPending = false;
        display.begin(240, 320);
        display.fillScreen(0x0000);
        display.setTextColor(0xFFFF);
        display.setTextSize(2);
        display.setCursor(8, 8);
        display.print("Hello browser");
        display.flush();
    }
}
```
Open the URL printed on Serial (or `http://esp32-display.local/`). More sketches: see Examples below.

## Repainting: the reference examples
The library can restore a browser by replaying what was drawn, but only while that fits its buffer, which is meant for short breaks. An app should not depend on it: keep what is on screen in variables, and have one function that draws all of it.

```cpp
transport.onDisplayAvailable([](bool on) { if (on) screenNeeded = true; });
transport.onRedrawRequest([]() { screenNeeded = true; });
// in loop():
if (screenNeeded) { screenNeeded = false; drawScreen(); }   // begin(), buttons, fillScreen(), everything
```

- [`Web_Meter`](examples/3_Survive_reconnect/Web_Meter/Web_Meter.ino), the simple one: three variables, `drawScreen()` for all of it, `updateReading()` for what changes.
- [`Web_Breakout`](examples/3_Survive_reconnect/Web_Breakout/Web_Breakout.ino), a game: `repaintGame()` rebuilds the screen from the game state, including the bricks already broken, without interrupting play.

## Examples

The folders say who each example is for, and each sketch says the same at the top. All of them can repaint their screen.

| Group | Example | Needs | What it shows |
|---|---|---|---|
| **1 Start here** | `Web_HelloWorld` | web only | a browser as the display |
| **3 Survive reconnects** | `Web_Meter` | web only | the simple reference: redraws everything from its variables |
| | `Web_Breakout` | web only | a game in progress comes back |
| | `Web_TouchPaint3` | web only | the controls and the last 4000 painted dots come back |
| **4 Showcase** | `Web_Multi_TouchPaint3` | BLE + web | two displays at once |
| | `Web_Multi3_TouchPaint3` | BLE + WiFi + web | three at once |
| | `Web_Multi4_TftTouchPaint3` | BLE + WiFi + web + TFT | four at once |
| | `remote_GFX_Demo` | BLE + WiFi + web + TFT | stand-alone demo on the board's own WiFi network |

**Start with one transport.** On a classic ESP32 (DevKit V1) a web-only sketch had about 170 KB of memory free; with BLE and the WiFi app as well, about 58 KB, and several browsers loading the page at the same moment could crash it. With four browsers and four phones connected there, little memory is left: use one or two transports on a classic ESP32, or an ESP32-S3 with PSRAM for all three.

For moving an existing TFT sketch over, see "Port a sketch" in the [ESP32PhoneDisplay examples](https://github.com/jon-arduino/ESP32PhoneDisplay#examples). Bitmap test patterns are in `extras/tests`.

## Buffer size

What the sketch draws goes into a buffer on the ESP32 that all browsers read, each at its own pace: 8 KB, or 16 KB on a board with PSRAM. To change it, call `transport.setBufferSize(bytes)` before `transport.begin()`. The smallest is 4 KB.

A browser that joins or reloads is painted from that buffer if everything drawn since the last `fillScreen()` still fits; otherwise the sketch is asked to repaint, so register `onDisplayAvailable()`. In a `MultiTransport` the browsers share the buffer with the WiFi phones. Details, including what happens when memory is short: [Buffer size](https://github.com/jon-arduino/ESP32PhoneDisplay#buffer-size) in ESP32PhoneDisplay.

## Behaviour
- Up to four browsers show the same display. One that joins or reloads is painted from what was drawn since the last `fillScreen()`, without bothering the others. One browser at a time has touch and keys (until idle for 2 s). A fifth is refused until there is room.
- Link loss behaves like the BLE and WiFi transports (see "Connection loss and reconnect" in the ESP32PhoneDisplay README): the page reconnects by itself. If that cannot restore the screen, `onDisplayAvailable(true)` asks the sketch to repaint. The ESP drops a browser that sends nothing for 9 s.
- Two optional buttons: `display.setButton1("label")` / `setButton2`; presses arrive in `transport.onKey`.
- WiFi modem sleep is used only while no browser is connected (`setPowerSave`, `setPowerSaveWhileConnected`).
- `transport.dropLink(holdOffMs)` forces a drop for testing; `setStatsInterval(ms)` prints a diagnostics line.

## Development
- `src/WebTransport.*` - GraphicsTransport (HTTP page at `/`, WebSocket at `/ws`)
- `web/index.html` - the page: pixel-exact Adafruit_GFX renderer (verified against the real library); embedded gzipped via `tools/embed_web.py`
- `tools/mock_server.js` - run the page without hardware: `node tools/mock_server.js`
- Tests: `./run_tests.sh` (needs Node; the end-to-end tests need `jsdom`)

See docs/web.md for protocol and page notes.

## License
MIT (see LICENSE). Third-party notices: THIRD_PARTY_NOTICES.md.
