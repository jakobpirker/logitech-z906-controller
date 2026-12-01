#pragma once

// Simulated Logitech Z906 for host tests. Deliberately independent of the
// library headers: all frames are built from raw bytes, so it acts as an
// independent oracle for the protocol implementation.
//
// Frame layouts (from reverse engineering, see the protocol header):
//   status       AA 0A 14 <24 byte frame, see build_status()>
//   temperature  AA 0C 05 00 t1 t2 t3 00 cs            (9 bytes)
//   input gain   AA 08 03 g1 g2 g3 cs                  (7 bytes)
//   idle time    AA 0F 03 i1 i2 i3 cs                  (7 bytes)
//   status write AA 0A 14 ... (24 bytes) -> answered with AA FF 00 00 cs
//   speaker test AA 07 08 01 spk 00 00 00 00 09 2B cs  (12 bytes, no answer)

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

struct FakeClock {
  uint32_t now = 0;
};

class FakeAmp {
 public:
  explicit FakeAmp(FakeClock &clock) : clk_(clock) {}

  // ---- behaviour knobs -----------------------------------------------------
  uint32_t latency_ms = 0;          // delay before a response byte becomes readable
  uint32_t boot_ms = 0;             // not responsive for this long after the power pin went high
  bool silent = false;              // ignore everything (but still log it)
  int drop_responses = 0;           // swallow the next N responses
  int corrupt_checksums = 0;        // corrupt the checksum of the next N framed responses
  std::vector<uint8_t> junk_before; // emitted once, in front of the next response
  bool watchdog_enabled = true;     // trip if asked for status > 2 times before SET_POWER_ON
  // Observed on real hardware: the mute byte of the status frame does NOT follow mute commands
  // (it stays 0 while the amplifier is muted over the serial port).
  bool status_shows_mute = false;
  // Observed on real hardware: while in standby (right after the power pin went high) the status
  // frame is an empty default frame: volume 11, input 1, all effects 3D.
  bool cold_status_in_standby = false;
  // Temperature, input gain and idle time answers start with an echo of the request byte, the
  // status answer does not (python_interface.py models 10 bytes for the temperature, the original
  // header comments said 10 / 8 / 8 bytes and 24 for the status).
  bool echo_requests = true;
  bool ignore_status_writes = false;  // receives a status write (it is logged) but neither applies nor answers it

  // ---- observable state ----------------------------------------------------
  bool pin = false;
  bool tripped = false;
  int status_requests_since_pin = 0;
  bool power_on_seen_since_pin = false;
  std::vector<uint8_t> tx_log;                    // every byte written by the host
  std::vector<std::vector<uint8_t>> frames_in;    // every complete 0xAA frame written by the host

  uint8_t volume_all = 20, volume_rear = 21, volume_center = 22, volume_sub = 23;
  uint8_t active_input = 2;  // status encoding 0-5
  uint8_t mute = 0;
  uint8_t standby = 1;
  uint8_t effects[6] = {1, 2, 3, 0, 1, 3};  // per input in status encoding order 1,2,3,4,5,AUX: 0=3D 1=2.1 2=4.1 3=none
  uint8_t digital_status = 0x0C;
  uint8_t auto_standby = 0;  // status field: 0 = enabled, 1 = disabled
  uint8_t temps[3] = {30, 31, 32};
  uint32_t gain = 0x010203, idle = 0x000102;
  int speaker_test_started = 0, speaker_test_stopped = 0;
  uint8_t last_test_speaker = 0;

  // ---- host side -----------------------------------------------------------
  void set_pin(bool high) {
    if (high && !pin) {
      pin_high_at_ = clk_.now;
      status_requests_since_pin = 0;
      power_on_seen_since_pin = false;
      tripped = false;
      standby = 1;  // the amplifier starts in standby until it gets SET_POWER_ON
    }
    pin = high;
    if (!high) {
      collecting_.clear();
      out_.clear();
    }
  }

  void host_write(const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
      tx_log.push_back(data[i]);
      on_byte(data[i]);
    }
  }

  size_t available() const {
    size_t n = 0;
    for (const auto &e : out_) {
      if (static_cast<int32_t>(clk_.now - e.ready_at) < 0)
        break;
      n++;
    }
    return n;
  }

  bool host_read(uint8_t &b) {
    if (available() == 0)
      return false;
    b = out_.front().value;
    out_.pop_front();
    return true;
  }

  size_t pending_response_bytes() const { return out_.size(); }

  static uint8_t checksum_of(const std::vector<uint8_t> &f) {
    uint8_t sum = 0;
    for (size_t i = 1; i + 1 < f.size(); i++)
      sum = static_cast<uint8_t>(sum + f[i]);
    return static_cast<uint8_t>(0u - sum);
  }

  std::vector<uint8_t> build_status() const {
    if (cold_status_in_standby && standby) {
      std::vector<uint8_t> cold(24, 0);
      cold[0] = 0xAA;
      cold[1] = 0x0A;
      cold[2] = 0x14;
      cold[3] = 11;
      cold[20] = 1;
      cold[23] = checksum_of(cold);
      return cold;
    }
    std::vector<uint8_t> f(24, 0);
    f[0] = 0xAA;
    f[1] = 0x0A;
    f[2] = 0x14;
    f[3] = volume_all;
    f[4] = volume_rear;
    f[5] = volume_center;
    f[6] = volume_sub;
    f[7] = active_input;
    f[8] = status_shows_mute ? mute : 0;
    // effects are stored in the odd order 4, 5, 2, AUX, 1, 3
    f[9] = effects[3];
    f[10] = effects[4];
    f[11] = effects[1];
    f[12] = effects[5];
    f[13] = effects[0];
    f[14] = effects[2];
    f[15] = digital_status;
    f[16] = 0;
    f[17] = 1;
    f[18] = 2;
    f[19] = 3;
    f[20] = standby;
    f[21] = 0;
    f[22] = auto_standby;
    f[23] = checksum_of(f);
    return f;
  }

 private:
  struct OutByte {
    uint8_t value;
    uint32_t ready_at;
  };

  FakeClock &clk_;
  uint32_t pin_high_at_ = 0;
  std::vector<uint8_t> collecting_;
  std::deque<OutByte> out_;

  bool responsive() const {
    return pin && !silent && !tripped && static_cast<int32_t>(clk_.now - (pin_high_at_ + boot_ms)) >= 0;
  }

  void emit(std::vector<uint8_t> bytes, bool framed) {
    if (!responsive())
      return;
    if (drop_responses > 0) {
      drop_responses--;
      return;
    }
    if (framed && corrupt_checksums > 0) {
      corrupt_checksums--;
      bytes.back() = static_cast<uint8_t>(bytes.back() ^ 0x5A);
    }
    for (uint8_t j : junk_before)
      out_.push_back({j, clk_.now + latency_ms});
    junk_before.clear();
    for (uint8_t b : bytes)
      out_.push_back({b, clk_.now + latency_ms});
  }

  void echo(uint8_t cmd) { emit({cmd}, false); }

  std::vector<uint8_t> with_echo(uint8_t request, std::vector<uint8_t> frame) const {
    if (echo_requests)
      frame.insert(frame.begin(), request);
    return frame;
  }

  void on_byte(uint8_t b) {
    if (!collecting_.empty() || b == 0xAA) {
      collecting_.push_back(b);
      if (collecting_.size() >= 3 && collecting_.size() == static_cast<size_t>(collecting_[2]) + 4u)
        on_frame();
      return;
    }
    on_command(b);
  }

  void on_frame() {
    std::vector<uint8_t> f;
    f.swap(collecting_);
    frames_in.push_back(f);
    if (!responsive() || ignore_status_writes)
      return;
    if (f[1] == 0x0A) {  // status write
      if (checksum_of(f) == f.back()) {
        volume_all = f[3];
        volume_rear = f[4];
        volume_center = f[5];
        volume_sub = f[6];
      }
      std::vector<uint8_t> ack = {0xAA, 0xFF, 0x00, 0x00, 0x00};
      ack.back() = checksum_of(ack);
      emit(ack, true);
    } else if (f[1] == 0x07) {  // speaker test selection, no answer
      last_test_speaker = f[4];
    }
  }

  void on_command(uint8_t c) {
    if (c == 0x34) {
      if (pin && !power_on_seen_since_pin && ++status_requests_since_pin > 2 && watchdog_enabled)
        tripped = true;
    }
    if (c == 0x11 && pin)
      power_on_seen_since_pin = true;
    if (!responsive())
      return;
    switch (c) {
      case 0x34:
        emit(build_status(), true);
        return;
      case 0x25: {
        std::vector<uint8_t> f = {0xAA, 0x0C, 0x05, 0x00, temps[0], temps[1], temps[2], 0x00, 0x00};
        f.back() = checksum_of(f);
        emit(with_echo(c, f), true);
        return;
      }
      case 0x2F: {
        std::vector<uint8_t> f = {0xAA, 0x08, 0x03, static_cast<uint8_t>(gain >> 16), static_cast<uint8_t>(gain >> 8),
                                  static_cast<uint8_t>(gain), 0x00};
        f.back() = checksum_of(f);
        emit(with_echo(c, f), true);
        return;
      }
      case 0x31: {
        std::vector<uint8_t> f = {0xAA, 0x0F, 0x03, static_cast<uint8_t>(idle >> 16), static_cast<uint8_t>(idle >> 8),
                                  static_cast<uint8_t>(idle), 0x00};
        f.back() = checksum_of(f);
        emit(with_echo(c, f), true);
        return;
      }
      default:
        break;
    }
    switch (c) {
      case 0x02: active_input = 0; break;
      case 0x05: active_input = 1; break;
      case 0x03: active_input = 2; break;
      case 0x04: active_input = 3; break;
      case 0x06: active_input = 4; break;
      case 0x07: active_input = 5; break;
      case 0x08: if (volume_all < 43) volume_all++; break;
      case 0x09: if (volume_all > 0) volume_all--; break;
      case 0x10: standby = 1; break;
      case 0x11: standby = 0; break;
      case 0x14: effects[active_input] = 0; break;
      case 0x16: effects[active_input] = 1; break;
      case 0x15: effects[active_input] = 2; break;
      case 0x35: effects[active_input] = 3; break;
      case 0x38: mute = 1; break;
      case 0x39: mute = 0; break;
      case 0x22: speaker_test_started++; break;
      case 0x33: speaker_test_stopped++; break;
      default: break;
    }
    echo(c);
  }
};
