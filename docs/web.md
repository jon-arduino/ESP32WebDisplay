# Web display notes
- Wire protocol identical to BLE/WiFi (`GraphicsProtocol`/`Protocol.h`); WebSocket is treated as a byte stream.
- Page served over plain http; up to four tabs show the display. Hidden tab sends DISPLAY_AVAILABLE(0); visible again sends AVAILABLE(1)+REDRAW.
- Query params: `?flush=ms` (idle present, default 50), `?buttons=1` (placeholder T1/T2 buttons; by default no buttons are shown until the sketch calls `setButton1/2`), `?host=`, `?ws=`, `?port=`, `?path=`, `?debug`.
- Edit `web/index.html`, then `python3 tools/embed_web.py` (CI: `--check`).
- Frames: the library never sends more than `GFX_MAX_FRAME_BYTES` (4096) per frame; bitmaps arrive as ~2 KB strips. The page accepts up to 16 KB per frame; `WebTransport::send()` refuses anything over its buffer (8 KB, 16 KB with PSRAM; `setBufferSize()`, see "Buffer size" in the README).
- Diagnostics: `transport.setStatsInterval(5000)` prints a `[Web] in=… out=… heap=…` line every 5 s (off by default).
- Link loss: the ESP drops the connection after 9 s without any inbound byte (the page answers the 3 s ping) or if a send stalls 10 s; the page reconnects and the sketch repaints. `dropLink(holdOffMs)` forces a drop for testing.
- `WebTransport` is built on `GfxClientTransport` (ESP32PhoneDisplay), as `WiFiTransport` is: change there what both should do.
- Use `drawBitmap(..., color)` (0x42) for a bitmap in its own colour; the old 0x40 uses the text colour (wire has none).

## Version query

When the ESP32 sends `VERSION_QUERY` (0x0B, ESP32PhoneDisplay 1.2 and newer, through `MultiTransport`), the page answers `VERSION` (0xE3): link protocol 1.0 and the features it implements (bitmaps, touch, keys, title, custom fonts, a font cache; not yet UTF-8). See the ESP32PhoneDisplay `docs/protocol.md`. An older ESP32 library never sends the query.

**Custom fonts.** With ESP32PhoneDisplay 1.3 or newer, `display.setFont(&FreeSans12pt7b)` (any Adafruit `GFXfont`, or your own) works in the browser. The board sends a font the first time it is needed; the page checks it, and keeps it in the browser's local storage (about 1.5 MB, the least recently used fonts go first). After a reload the board asks which fonts are kept and sends only the missing ones. If the browser blocks local storage, fonts last until the page is closed.

## Several browsers

Up to four browsers (`WebTransport::MAX_BROWSERS`) show the same picture. All read one transmit buffer, each at its own pace.

**Joining.** A browser that connects or reloads first gets the settings (size, rotation, title, buttons, fonts, text settings) and everything drawn since the last `fillScreen()` or `begin()`. The others and the sketch hear nothing. If more has been drawn since then than the buffer holds, as with animations that never clear the screen, the sketch is asked to repaint and every browser gets that repaint.

**Events.** `onConnected` fires for the first browser, `onDisconnected` when the last one leaves. `onDisplayAvailable(false)` fires when no page is in front.

**Input.** One browser has touch and keys until it has been idle for 2 s (`setInputIdleMs()`; 0 takes input from all).

**Limits.** A slow browser slows the sketch, and one that stops reading for 10 s is dropped (it reconnects and is painted again). A fifth browser is closed with code **4002**; its page says the display is full and keeps trying. With more than one browser, fonts are sent each time instead of relying on a browser's font cache.

## Access point only (no router)

`transport.setSoftAP("Remote_GFX", nullptr, 0)` makes the board open its own WiFi network (open, no password) and never try a station connection. Phones and laptops join it and open `http://192.168.4.1/` (or `http://<hostname>.local/`).

`transport.setCaptiveHelpers(true)` (call before `begin()`) adds two things for people who join:

- any name typed in a browser reaches the board (a small DNS server answers every name with the board's address), for example `http://gfx`;
- the "is there internet?" probes of iOS, Android, Windows and Firefox are answered as "yes", so the phone keeps using this network instead of switching to mobile data. Any other path is redirected to the display page.

`WiFiTransport` (ESP32PhoneDisplay 1.2 or newer, same `setSoftAP(..., 0)` call) can share the access point, so the iPhone app can connect by WiFi at the same time. The access point allows up to 8 stations; the page is shown in up to four browsers.
