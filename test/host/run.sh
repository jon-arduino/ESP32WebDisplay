#!/bin/sh
# WebTransport on this PC, against the stubs.  Needs ESP32PhoneDisplay next to this library.
set -e
cd "$(dirname "$0")"
CORE=${CORE:-../../../ESP32PhoneDisplay/src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wno-unused-variable -DARDUINO=100 -Istubs -I../../src -I"$CORE" \
    -o "$OUT/transport_test" transport_test.cpp ../../src/WebTransport.cpp "$CORE"/BackChannelParser.cpp
"$OUT/transport_test"
