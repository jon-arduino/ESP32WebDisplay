#!/bin/sh
# WebTransport on this PC, against the stubs.  Needs ESP32PhoneDisplay next to this library.
set -e
cd "$(dirname "$0")"
CORE=${CORE:-../../../ESP32PhoneDisplay/src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
build() {   # build <name>
    ${CXX:-g++} -std=c++17 -O1 -g -Wall -Wno-unused-variable -DARDUINO=100 -Istubs -I../../src -I"$CORE" \
        -o "$OUT/$1" "$1.cpp" ../../src/WebTransport.cpp "$CORE"/BackChannelParser.cpp
}
build transport_test
"$OUT/transport_test"
# The picture a late joiner gets, drawn by the page's renderer (needs Node).
if command -v node >/dev/null; then build join_dump; node ../join.js "$OUT/join_dump"; else echo "skip join test (needs Node)"; fi
