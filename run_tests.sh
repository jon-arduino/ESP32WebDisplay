#!/bin/sh
set -e
cd "$(dirname "$0")"
python3 tools/embed_web.py --check
sh test/host/run.sh      # WebTransport on this PC (needs ../ESP32PhoneDisplay)
node test/unit.js
if [ -x test/ref/gfx_ref ]; then node test/pixel_exact.js 100; else echo "skip pixel_exact (build test/ref/build.sh)"; fi
node test/e2e.js
