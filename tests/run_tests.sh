#!/usr/bin/env bash
# Builds and runs all host tests with whatever C++ compiler is available.
# Set CXX to override, e.g.  CXX="python -m ziglang c++"  tests/run_tests.sh
set -euo pipefail
cd "$(dirname "$0")"
CXX=${CXX:-c++}
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
flags="-std=c++20 -Wall -Wextra -Werror"

./check_links.sh

for t in test_codec test_core test_blocking; do
  $CXX $flags -o "$out/$t" "$t.cpp"
  "$out/$t"
done

# the Arduino API, against a host stub of the Arduino core
$CXX $flags -DZ906_NEW_ADAPTER -I arduino_stubs -I ../lib/logitech_z906/src -o "$out/test_arduino_api" test_arduino_api.cpp
"$out/test_arduino_api"

# the real ESPHome glue, with stubs for the ESPHome core and a UART that behaves like ESPHome's
$CXX $flags -I esphome_stubs -I ../components/logitech_z906 -o "$out/test_esphome_glue" test_esphome_glue.cpp ../components/logitech_z906/logitech_z906.cpp ../components/logitech_z906/z906_switch.cpp ../components/logitech_z906/z906_number.cpp ../components/logitech_z906/z906_select.cpp ../components/logitech_z906/z906_sensor.cpp ../components/logitech_z906/z906_text_sensor.cpp ../components/logitech_z906/z906_binary_sensor.cpp
"$out/test_esphome_glue"

# the unmodified example sketch against the library (host stubs for Arduino, Zigbee, NeoPixel, Ticker)
./check_sketch.sh

# the Python interface, compared with the C++ code (the same compiler is used for the parity helper)
if command -v python3 >/dev/null 2>&1; then
  CXX="$CXX" python3 -m unittest discover -s . -p 'test_python_interface.py'
else
  echo "python3 not found: python interface tests skipped"
fi

# the framework independent headers under typical embedded flags
$CXX -std=c++17 -fno-exceptions -fno-rtti -pedantic -Wall -Wextra -Werror -c -o "$out/headers.o" test_headers_compile.cpp
echo "embedded flags: headers compile"
