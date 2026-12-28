# CLAUDE.md — ESP32WebDisplay

Lets a web browser be the display of an ESP32 sketch, using the same commands as
[ESP32PhoneDisplay](https://github.com/jon-arduino/ESP32PhoneDisplay), which this library depends
on. The ESP serves the page and sends commands over a WebSocket. **This repository is public.**

Read `CLAUDE.md` in ESP32PhoneDisplay first: the rules, tools and release order are there.

## Layout

- `web/index.html`: the page. It is embedded in `src/web/WebDisplayPage.h`; after editing it, run
  `python3 tools/embed_web.py` and commit both.
- `src/`: `WebTransport`. `examples/`: sketches. `docs/web.md`: how it works.

## Test

    bash test/ref/build.sh                 # once: builds a reference from real Adafruit_GFX
    (cd test && npm ci)                    # once
    bash run_tests.sh                      # transport (host), unit, pixel-exact, end to end
    sh test/host/run.sh                    # transport (C++ compiler) and late-joiner pixels (Node)

Without the first step the pixel-exact test is skipped, not failed.
To run an example on a board, use `../ESP32PhoneDisplay/extras/tools/esp.py run <example>`.

## Traps

- One browser at a time: a newer one replaces the old (close code 4001).
- Character 255 of the built-in font draws a blank cell here and nothing in Adafruit_GFX 2.x.
