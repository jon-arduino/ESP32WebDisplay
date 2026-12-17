# remote_GFX_Demo

A stand-alone demo that needs no WiFi network and no setup on the phone.

The board opens its own WiFi network **Remote_GFX** (no password) and shows a start screen on the TFT. The same screen appears on every display that joins, and any of them can start a program:

- **Touch Paint**: colour swatches along the bottom, CLR clears.
- **Breakout**: drag to move the paddle. **AUTO** makes it play itself.

Back to the start screen: the **MENU** box at the top of each program, toolbar button 1 ("Menu") in the phone app and the browser, or the **BOOT** button on the board.

The start screen shows the network name (green dot = started), the web address, and one line per connection: BLE client, WiFi client, Web client, TFT. Each says **Available** (waiting), **Connected**, or **Disconnected** (was connected, now gone).

## Joining

| Display | How |
|---|---|
| Browser (phone or laptop) | Join WiFi **Remote_GFX**, open `http://192.168.4.1` (or `http://remote-gfx.local`; with the access point helpers any name works, e.g. `http://gfx`) |
| iPhone app over WiFi | Join WiFi **Remote_GFX**, then connect in the app (WiFi) |
| iPhone app over Bluetooth | Connect to **Remote_GFX** in the app (Bluetooth) |

One display owns touch at a time; after 5 s without input another display can take over by touching. Everybody sees everything.

## Build

ESP32 DevKit V1 + ST7796S 320x480 + FT6336U (see `TftBoard.h`). Needs ESP32PhoneDisplay and ESP32WebDisplay with the access point option (`setSoftAP(ssid, nullptr, 0)`, `setCaptiveHelpers()`), Adafruit GFX, Adafruit BusIO, "Adafruit ST7735 and ST7789 Library", NimBLE-Arduino, AsyncTCP, ESPAsyncWebServer. Choose the "Huge APP" partition scheme. With `run_example2` the `pio_env` file picks the `esp32tft` environment.

First start asks for four taps on crosshairs (skipped if ESP32RemoteTFT calibrated the board).

Serial Monitor: `1` Touch Paint, `2` Breakout, `m` start screen, `h` memory report.

## Files

- `remote_GFX_Demo.ino`: start screen, connection status, switching programs
- `DemoPaint.h`, `DemoBreakout.h`: the two programs
- `TftBoard.h`: the TFT and touch panel
