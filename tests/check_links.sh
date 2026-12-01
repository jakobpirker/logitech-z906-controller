#!/usr/bin/env bash
# The ESPHome component uses the framework independent headers of the library
# through per-file symlinks (ESPHome only copies components/<name>/). This checks
# that the links exist, resolve to the library, and were not replaced by copies.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
lib="$root/lib/logitech_z906/src"
comp="$root/components/logitech_z906"
status=0

# headers that must be linked into the component
linked=(logitech_z906_protocol.hpp logitech_z906_codec.hpp logitech_z906_port.hpp logitech_z906_core.hpp)
# headers that must NOT be linked (Arduino adapter, blocking facade is for the Arduino adapter and tests)
not_linked=(logitech_z906.hpp logitech_z906_blocking.hpp)

for f in "${linked[@]}"; do
  if [ ! -L "$comp/$f" ]; then
    echo "FAIL: $comp/$f is not a symlink"; status=1; continue
  fi
  if [ "$(readlink -f "$comp/$f")" != "$(readlink -f "$lib/$f")" ]; then
    echo "FAIL: $comp/$f does not point to $lib/$f"; status=1
  fi
done
for f in "${not_linked[@]}"; do
  if [ -e "$comp/$f" ] || [ -L "$comp/$f" ]; then
    echo "FAIL: $comp/$f must not exist in the component"; status=1
  fi
done
# every library header is either linked or explicitly excluded
for path in "$lib"/*.hpp; do
  f="$(basename "$path")"
  found=0
  for l in "${linked[@]}" "${not_linked[@]}"; do [ "$l" = "$f" ] && found=1; done
  if [ $found -eq 0 ]; then echo "FAIL: $f is neither linked nor excluded, update tests/check_links.sh"; status=1; fi
done
# no stray copies of library files in the component
for path in "$comp"/*.hpp; do
  [ -e "$path" ] || continue
  if [ ! -L "$path" ]; then echo "FAIL: $path is a regular file"; status=1; fi
done
[ $status -eq 0 ] && echo "links ok"
exit $status
