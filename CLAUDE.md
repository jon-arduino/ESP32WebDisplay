# CLAUDE.md — ESP32WebDisplay

Lets a web browser be the display of an ESP32 sketch, using the same commands as
[ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay), which this library depends
on. The ESP serves the page and sends commands over a WebSocket. **This repository is public.**

Read `CLAUDE.md` in ESP32PhoneDisplay first: the rules, tools and release order are there.

## Layout

- `web/index.html`: the page. It is embedded in `src/web/WebDisplayPage.h`; after editing it, run
  `python3 tools/embed_web.py` and commit both.
- `src/`: `WebTransport`. `examples/`: sketches, in folders by audience; test sketches in `extras/tests/`. `docs/web.md`: how it works.

## Test

    bash test/ref/build.sh                 # once: builds a reference from real Adafruit_GFX
    (cd test && npm ci)                    # once
    bash run_tests.sh                      # transport (host), unit, pixel-exact, end to end
    sh test/host/run.sh                    # transport (C++ compiler) and late-joiner pixels (Node)

Without the first step the pixel-exact test is skipped, not failed.
To run an example on a board, use `../ESP32PhoneDisplay/extras/tools/esp.py run <example>`.

## Traps

- Up to four browsers share one buffer; a fifth is closed with code 4002. The logic is in the core's
  `GfxClients.h`; `WebTransport` only does WiFi, the web server and moving bytes. A joiner is painted
  from the history, so anything that changes drawing state on the wire must be tracked in the core's
  `GfxHistory.h`.
- Character 255 of the built-in font draws a blank cell here and nothing in Adafruit_GFX 2.x.

## Tests on the Mac

The person may be typing on the same Mac. Run test browsers headless and don't bring the
Simulator or any other window to the front: nothing may take keyboard focus.
