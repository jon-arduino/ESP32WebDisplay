# ESP32WebDisplay

Use any web browser as a remote [Adafruit_GFX](https://github.com/adafruit/Adafruit-GFX-Library) display and touch screen for an ESP32. The ESP32 serves a page; the page renders the same binary graphics protocol as the iPhone app, over a WebSocket.

Add-on for [ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay). It is a separate library so iPhone-only users don't need the web code and its extra dependency.

## What you can draw
Pixels, lines, rectangles, circles, triangles, bitmaps, text and custom fonts (`setFont` with any `GFXfont`), with the same pixels as Adafruit_GFX. The drawing functions come from ESP32PhoneDisplay, which does not have all of Adafruit_GFX yet: ellipses, rotated rectangles and some helpers are missing until 1.4. The full list is in [Adafruit_GFX compatibility](https://github.com/jon-arduino/ESP32PhoneDisplay/blob/main/docs/adafruit-gfx-compatibility.md). Reading pixels back (`readPixels`, `captureScreen`) works with the iPhone app only.

## Requirements
- ESP32 or ESP32-S3
- [ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay) 1.3 or newer (graphics API, protocol, touch)
- [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) and [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) (ESP32Async forks)
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)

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
Open the URL printed on Serial (or `http://esp32-display.local/`). Examples: `Web_HelloWorld`, `Web_TouchPaint3` (survives a lost connection), `Web_Bitmaps`, `Web_Meter` and `Web_Breakout` (the reference examples for repainting, below). With ESP32PhoneDisplay 1.2 or newer, `Web_Multi_TouchPaint3` shows a BLE iPhone and a browser at the same time (`MultiTransport`). `Web_Multi3_TouchPaint3` adds the WiFi iPhone app as a third display. `Web_Multi4_TftTouchPaint3` adds a real 320x480 TFT with touch (the ESP32RemoteTFT hardware: ST7796S + FT6336U) as a fourth, with one call, `transport.add(tft)`; it needs ESP32PhoneDisplay 1.2 or newer. `remote_GFX_Demo` is a stand-alone demo that needs no WiFi network: the ESP32 opens its own access point "Remote_GFX", shows a start screen with the address and the state of every connection (BLE phone, WiFi phone, browser, TFT), and runs Touch Paint or Breakout on all displays at once.

## Repainting: the reference examples
The library can restore a browser by replaying what was drawn, but only while that fits its buffer, which is meant for short breaks. An app should not depend on it: keep what is on screen in variables, and have one function that draws all of it.

```cpp
transport.onDisplayAvailable([](bool on) { if (on) screenNeeded = true; });
transport.onRedrawRequest([]() { screenNeeded = true; });
// in loop():
if (screenNeeded) { screenNeeded = false; drawScreen(); }   // begin(), buttons, fillScreen(), everything
```

- [`Web_Meter`](examples/Web_Meter/Web_Meter.ino), the simple one: three variables, `drawScreen()` for all of it, `updateReading()` for what changes.
- [`Web_Breakout`](examples/Web_Breakout/Web_Breakout.ino), a game: `repaintGame()` rebuilds the screen from the game state, including the bricks already broken, without interrupting play.

**Which examples repaint.** All the web examples can redraw their screen when asked:

| Example | What comes back |
|---|---|
| `Web_Meter`, `Web_Breakout` | everything, from the sketch's variables (start with these) |
| `Web_TouchPaint3`, `Web_Multi_TouchPaint3`, `Web_Multi3_TouchPaint3`, `Web_Multi4_TftTouchPaint3` | the controls and the last 4000 painted dots |
| `Web_HelloWorld`, `Web_Bitmaps`, `Web_Bitmaps1` | their screen, drawn again from the start |
| `remote_GFX_Demo` | the screen that is showing |

## The buffer, and memory
**What it is for.** Drawing commands pass through a buffer on their way to the browsers. It also remembers what was drawn since the last `fillScreen()`, so a browser that reloads or drops out briefly can be painted again without the sketch doing anything. It is a list of commands, not a copy of the screen. Once more has been drawn than it holds (a game or an animation gets there quickly), the library asks the sketch to repaint instead. An app that needs to come back reliably should be able to repaint itself.

**How big.** 8 KB, or 16 KB on a board with PSRAM, shared by all browsers. Set your own with `transport.setBufferSize(bytes)` before `begin()` (at least 4 KB): larger covers more drawing and longer breaks, smaller saves RAM. One frame must fit in it (the library's frames are at most 4 KB).

No PSRAM is needed. If memory is short when a browser joins, the sketch is asked to repaint, and when it is very short a further browser is refused. With BLE and the WiFi app running as well, a classic ESP32 may only manage one or two browsers.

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
