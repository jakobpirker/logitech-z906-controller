// Prints the value mappings and the effect rule of the C++ library as text. tests/test_python_interface.py
// compiles and runs this and compares the output with python_interface/python_interface.py.
#include <cstdio>

#include "../lib/logitech_z906/src/logitech_z906_codec.hpp"

using namespace z906lib;

int main() {
  // allowed effect mask for every input and every value of the digital signal
  for (int input = 0; input < 6; input++)
    for (int signal = 0; signal < 256; signal++)
      std::printf("allowed %d %d %d\n", input, signal,
                  allowed_effects(static_cast<StatusActiveInput>(input), static_cast<uint8_t>(signal)));
  // coerce_effect for every mask and every wanted effect
  for (int mask = 0; mask < 16; mask++)
    for (int wanted = 0; wanted < 4; wanted++)
      std::printf("coerce %d %d %d\n", mask, wanted,
                  static_cast<int>(coerce_effect(static_cast<uint8_t>(mask), static_cast<StatusEffectType>(wanted))));
  // percent and raw volume
  for (int tenth = -10; tenth <= 1100; tenth++) {
    const float percent = static_cast<float>(tenth) / 10.0f;
    std::printf("percent %d %d\n", tenth, percent_to_raw(percent));
  }
  for (int raw = 0; raw <= 60; raw++)
    std::printf("raw %d %.4f\n", raw, static_cast<double>(raw_to_percent(static_cast<uint8_t>(raw))));
  // which commands are not repeated
  for (int c = 0; c < 256; c++) {
    bool known = false;
    // is_relative_volume_command takes a Command, the cast of unknown values is fine for a range check
    (void)known;
    std::printf("relative %d %d\n", c, is_relative_volume_command(static_cast<Command>(c)) ? 1 : 0);
  }
  // checksum of a sample frame
  uint8_t frame[8] = {0xAA, 0x08, 0x03, 0x01, 0x02, 0x03, 0x00, 0x00};
  frame_fill_checksum(frame, sizeof(frame));
  std::printf("checksum %d\n", frame[7]);
  return 0;
}
