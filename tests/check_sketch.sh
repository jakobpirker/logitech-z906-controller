#!/usr/bin/env bash
# Compiles the UNMODIFIED example sketch against the library, with host stubs for
# the Arduino core, Zigbee, NeoPixel and Ticker (syntax check only). Verifies that
# the sketch still builds against the public interface of the library.
# Set CXX to override.
set -euo pipefail
cd "$(dirname "$0")/.."
CXX=${CXX:-c++}
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
$CXX -std=c++20 -x c++ -c -o "$tmp/sketch.o" -Wall -DZIGBEE_MODE_ED -include Arduino.h \
  -I tests/arduino_stubs -I lib/logitech_z906/src -I logitech_z906_control_fw \
  logitech_z906_control_fw/logitech_z906_control_fw.ino
echo "example sketch compiles against the library"
