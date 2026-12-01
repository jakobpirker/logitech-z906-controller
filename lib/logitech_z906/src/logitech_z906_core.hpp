#pragma once

// Framework independent, non-blocking core of the Logitech Z906 controller.
//
// All serial transactions are queued as small "steps" and processed one at a
// time by loop(). The core never blocks and never allocates. It is used by
//  - the Arduino class LogitechZ906 (through the blocking facade), and
//  - the ESPHome component,
// so the protocol logic exists exactly once.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "logitech_z906_codec.hpp"
#include "logitech_z906_port.hpp"

namespace z906lib {

struct Config {
  /// Time to wait for the answer of one transaction.
  uint32_t response_timeout_ms = 1000;
  /// Attempts for commands and status writes. Status requests are never repeated
  /// (the periodic poll tries again), relative volume commands neither.
  uint8_t command_attempts = 1;
  /// Wait between switching the power pin and the first request.
  uint32_t boot_delay_ms = 0;
  /// A status write is refused if the cached status is older than this
  /// (it would revert changes made e.g. with the remote).
  uint32_t status_max_age_ms = 5000;
  /// After this many failed status requests in a row the amplifier counts as not responding.
  uint8_t max_poll_failures = 3;
  /// StatusActiveInput value to select after power-on, -1 = don't touch.
  int16_t power_on_input = -1;
  /// StatusEffectType value to select after power-on, -1 = don't touch.
  int16_t power_on_effect = -1;
  /// Read the status once more after the power-on commands.
  bool refresh_after_power_on = false;
  /// Effect "none" while the amplifier receives 5.1 digital audio, 4.1 otherwise.
  bool auto_effect = false;
  /// Send SAVE_SETTINGS after selecting an input or an effect (select_input(), select_effect()),
  /// so the amplifier keeps it even if it loses power without the power-off sequence.
  bool save_settings_on_change = false;
  /// After power-on send the stored effect of the active input to the amplifier again. The amplifier
  /// reports the stored effect per input, but the effect it applies right after power-up can differ
  /// from it (setting the effect again fixes that). Ignored if power_on_effect is set.
  bool reapply_effect_on_power_on = false;
  /// After selecting an input (select_input()) send the stored effect of the new input to the
  /// amplifier again. Same reason: right after an input change the amplifier can play a different
  /// effect than the one it reports for that input.
  bool reapply_effect_on_input_change = false;
  /// Remember the master volume and the auto effect setting per input and restore them when the
  /// input changes (also when it is changed with the remote) and after power-on. The adapter has to
  /// persist the profiles (set_profile_callback()/set_profiles()).
  bool per_input_settings = false;
  /// Largest increase (in steps, 0 - 43) of the master volume that set_volume() and
  /// set_channel_volume() accept, measured from the volume the core knows: the write that is still
  /// pending, otherwise the last status. A bigger jump upwards is ignored: the call returns 0 and
  /// nothing is written (so a controller that suddenly sends 100 % does not make the amplifier loud).
  /// Decreasing is never limited. Not limited either: the relative steps, the levels of the rear,
  /// center and subwoofer channels, the volume that is restored per input, and changes made at the
  /// amplifier itself (e.g. with the remote). 0 = no limit.
  uint8_t max_volume_jump = 0;
  /// Only accept the effects the active input accepts (see allowed_effects() in the codec). Also
  /// applied to the effects that are sent again after power-on or an input change, but only while the
  /// digital signal is known (5.1 or 2.0): without a signal the stored effect is sent unchanged.
  /// auto_effect does not use the rule (5.1: none, otherwise 4.1, like the example sketch).
  bool restrict_effects = false;
};

/// What is remembered for one input (index = StatusActiveInput value).
struct InputProfile {
  uint8_t volume = 0;
  bool has_volume = false;
  bool has_auto_effect = false;  ///< false: the auto_effect option of the Config applies
  bool auto_effect = false;
};

using OpId = uint32_t;  ///< 0 = nothing was queued
enum class OpState : uint8_t { Unknown, Pending, Ok, Failed };

class Controller {
 public:
  using StateCallback = void (*)(void *context);

  struct Snapshot {
    bool valid = false;  ///< a status frame has been received
    bool on = false;
    bool muted = false;
    uint8_t volume = 0;
    uint8_t input = 0;   ///< StatusActiveInput value
    uint8_t effect = 0;  ///< StatusEffectType value of the active input
    // more values of the status frame
    uint8_t volume_rear = 0;
    uint8_t volume_center = 0;
    uint8_t volume_subwoofer = 0;
    uint8_t digital_signal = 0;  ///< AmplifierDigitalStatus value
    uint8_t auto_standby = 0;    ///< 0 = enabled, 1 = disabled (as the amplifier reports it)
    uint8_t version_major = 0;
    uint8_t version_minor = 0;
    uint8_t version_patch = 0;
    // values that are only read now and then, see poll_readouts()
    bool has_temperature = false;
    uint8_t temperature[3] = {0, 0, 0};
    bool has_idle_time = false;
    uint32_t idle_time = 0;
    bool has_input_gain = false;
    uint32_t input_gain = 0;
    bool auto_effect = false;  ///< auto effect is on for the active input
    bool operator==(const Snapshot &o) const {
      return valid == o.valid && on == o.on && muted == o.muted && volume == o.volume && input == o.input &&
             effect == o.effect && volume_rear == o.volume_rear && volume_center == o.volume_center &&
             volume_subwoofer == o.volume_subwoofer && digital_signal == o.digital_signal &&
             auto_standby == o.auto_standby && version_major == o.version_major && version_minor == o.version_minor &&
             version_patch == o.version_patch && has_temperature == o.has_temperature &&
             temperature[0] == o.temperature[0] && temperature[1] == o.temperature[1] &&
             temperature[2] == o.temperature[2] && has_idle_time == o.has_idle_time && idle_time == o.idle_time &&
             has_input_gain == o.has_input_gain && input_gain == o.input_gain && auto_effect == o.auto_effect;
    }
  };

  /// The levels that can be set. `All` is the master volume.
  enum class VolumeChannel : uint8_t { All = 0, Rear = 1, Center = 2, Subwoofer = 3 };

  /// The amplifier's watchdog trips if it is asked more often right after power-on.
  /// Deliberately not part of Config.
  static constexpr uint8_t POWER_ON_PROBE_ATTEMPTS = 2;
  static constexpr size_t QUEUE_CAPACITY = 32;
  static constexpr size_t RESULT_HISTORY = 8;

  explicit Controller(Port &port, const Config &config = Config{}) : port_(port), cfg_(config) {}

  Config &config() { return cfg_; }
  const Config &config() const { return cfg_; }

  /// Drives the power pin low and publishes the initial state.
  void begin() {
    port_.set_power_pin(false);
    powered_ = false;
    power_target_ = false;
    notify();
  }

  using ProfileCallback = void (*)(void *context);
  /// Called whenever a profile changed, so that the adapter can store them.
  void set_profile_callback(ProfileCallback callback, void *context) {
    profile_callback_ = callback;
    profile_context_ = context;
  }
  const InputProfile &profile(uint8_t input) const { return profiles_[input < NUM_INPUTS ? input : 0]; }
  /// Loads stored profiles (NUM_INPUTS entries). Does not call the profile callback.
  void set_profiles(const InputProfile *profiles) {
    for (size_t i = 0; i < NUM_INPUTS; i++) {
      profiles_[i] = profiles[i];
      if (profiles_[i].volume > MAX_VOLUME)
        profiles_[i].has_volume = false;
    }
    notify();
  }
  /// Auto effect is on for the active input (or generally if per_input_settings is off).
  bool auto_effect_active() const {
    if (cfg_.per_input_settings && status_valid_) {
      const InputProfile &p = profiles_[active_input()];
      if (p.has_auto_effect)
        return p.auto_effect;
    }
    return cfg_.auto_effect;
  }
  /// Turns the auto effect on or off for the active input (generally without per_input_settings).
  /// False if it was ignored because the amplifier is off.
  bool set_auto_effect_active_input(bool on) {
    if (!cfg_.per_input_settings) {
      cfg_.auto_effect = on;
      notify();
      return true;
    }
    if (!status_valid_) {
      port_.log(LogLevel::Debug, "auto effect ignored while the amplifier is off");
      return false;
    }
    InputProfile &p = profiles_[active_input()];
    if (!p.has_auto_effect || p.auto_effect != on) {
      p.has_auto_effect = true;
      p.auto_effect = on;
      profile_changed();
    }
    notify();
    return true;
  }

  void set_state_callback(StateCallback callback, void *context) {
    callback_ = callback;
    callback_context_ = context;
  }

  /// Non-blocking, call as often as possible. Cheap while idle.
  void loop() {
    // instant steps (pin, flags) are chained, bounded so a long queue cannot starve the caller
    for (uint8_t i = 0; i < 8; i++) {
      if (!active_) {
        if (count_ == 0)
          return;
        current_ = pop();
        active_ = true;
        begin_step();
        if (active_)
          return;  // waiting for the amplifier
        continue;
      }
      run_step();
      if (active_)
        return;
    }
  }

  bool busy() const { return active_ || count_ > 0; }

  OpState op_state(OpId id) const {
    if (id == 0)
      return OpState::Unknown;
    if (active_ && current_.op == id)
      return OpState::Pending;
    for (size_t i = 0; i < count_; i++) {
      if (queue_[(head_ + i) % QUEUE_CAPACITY].op == id)
        return OpState::Pending;
    }
    for (const Result &r : results_) {
      if (r.id == id)
        return r.ok ? OpState::Ok : OpState::Failed;
    }
    return OpState::Unknown;
  }

  // ---- high level operations (ESPHome) -------------------------------------
  // Ignored (return 0) while power is not requested, except set_power().

  /// `force` = run the sequence even if the state would not change.
  OpId set_power(bool on, bool force = false) {
    if (on)
      return power_on(force);
    return power_off(force);
  }

  /// Sets the master volume (0-43). Writes are coalesced: only the latest value is sent,
  /// after refreshing the status (the whole status frame is written back).
  OpId set_volume(uint8_t raw) { return set_channel_volume(VolumeChannel::All, raw); }

  /// Sets the master volume or the level of the rear, center or subwoofer channel (0-43). All
  /// channels share one status write, so changes of several channels in a row are sent together.
  /// Returns 0 if the change was not accepted (amplifier off, or a jump bigger than max_volume_jump).
  OpId set_channel_volume(VolumeChannel channel, uint8_t raw) { return write_volume(channel, raw, true); }

  OpId set_muted(bool muted) {
    return command_then_refresh(muted ? Command::SET_MUTE_ON : Command::SET_MUTE_OFF, "mute");
  }
  OpId volume_step(bool up) {
    return command_then_refresh(up ? Command::VOLUME_ALL_UP : Command::VOLUME_ALL_DOWN, "volume step");
  }
  OpId select_input(StatusActiveInput input) {
    const bool save = cfg_.save_settings_on_change;
    const bool reapply = cfg_.reapply_effect_on_input_change;
    if (!accepts_control("input") || !reserve(2 + (save ? 1 : 0) + (reapply ? 1 : 0)))
      return 0;
    OpId op = new_op();
    const Command command = input_command(input);
    push(op, StepType::Command, static_cast<uint32_t>(command), attempts_for(command), FLAG_CRITICAL);
    if (save)
      push(op, StepType::Command, static_cast<uint32_t>(Command::SAVE_SETTINGS),
           attempts_for(Command::SAVE_SETTINGS), 0);
    // the status read after the change tells the stored effect of the new input
    push(op, StepType::Request, static_cast<uint32_t>(Request::STATUS), 1, reapply ? 0 : FLAG_LAST);
    if (reapply)
      push(op, StepType::ApplyStoredEffect, 0, attempts_for(Command::SET_EFFECT_41), FLAG_LAST);
    return op;
  }
  OpId select_effect(StatusEffectType effect) {
    if (cfg_.restrict_effects && status_valid_ &&
        !(allowed_effects(static_cast<StatusActiveInput>(active_input()), status_.digital_signal_status) &
          effect_bit(effect))) {
      port_.log(LogLevel::Warn, "this input does not accept that effect right now");
      return 0;
    }
    return command_then_refresh(effect_command(effect), "effect", true);
  }

  /// Reads the temperatures, the idle time and the input gain, which are not part of the status
  /// frame. Meant to be called now and then (they change slowly), only acts if the amplifier is
  /// powered and the core idle. Failed requests are ignored, the last values stay.
  OpId poll_readouts() {
    if (!powered_ || busy() || !reserve(3))
      return 0;
    OpId op = new_op();
    push(op, StepType::Request, static_cast<uint32_t>(Request::TEMPERATURE), 1, 0);
    push(op, StepType::Request, static_cast<uint32_t>(Request::IDLE_TIME), 1, 0);
    push(op, StepType::Request, static_cast<uint32_t>(Request::INPUT_GAIN), 1, FLAG_LAST);
    return op;
  }

  /// Queues a status refresh, only if the amplifier is powered and the core idle.
  OpId poll() {
    if (!powered_ || busy())
      return 0;
    return request(Request::STATUS);
  }

  // ---- raw operations (literal, not gated) ---------------------------------

  /// STATUS, TEMPERATURE, INPUT_GAIN or IDLE_TIME. The answer is available
  /// through status() (STATUS) or last_response().
  OpId request(Request which) {
    if (!reserve(1))
      return 0;
    OpId op = new_op();
    push(op, StepType::Request, static_cast<uint32_t>(which), 1, FLAG_CRITICAL | FLAG_LAST);
    return op;
  }

  OpId send_command(Command command) {
    if (!reserve(1))
      return 0;
    OpId op = new_op();
    push(op, StepType::Command, static_cast<uint32_t>(command), attempts_for(command), FLAG_CRITICAL | FLAG_LAST);
    return op;
  }

  /// Writes a complete status frame (the checksum is filled in) and waits for the answer.
  /// Only one raw write can be queued at a time.
  OpId write_status(const StatusResponse &frame) {
    if (raw_status_in_use_ || !reserve(1))
      return 0;
    raw_status_ = frame;
    raw_status_in_use_ = true;
    OpId op = new_op();
    push(op, StepType::WriteStatusRaw, 0, cfg_.command_attempts, FLAG_CRITICAL | FLAG_LAST);
    return op;
  }

  OpId start_speaker_test(TestSpeaker speaker) { return speaker_test(Command::START_SPEAKER_TEST, speaker); }
  OpId stop_speaker_test() { return speaker_test(Command::STOP_SPEAKER_TEST, TestSpeaker::NONE); }

  /// Copies the frame of the last successful request if it has the type of T.
  template <typename T>
  bool last_response(T &out) const {
    if (last_response_len_ != FrameSpec<T>::size || last_response_type_ != FrameSpec<T>::type)
      return false;
    std::memcpy(&out, last_response_, sizeof(T));
    return true;
  }

  // ---- state ---------------------------------------------------------------
  Snapshot snapshot() const {
    Snapshot s;
    s.valid = status_valid_;
    s.on = is_on();
    s.muted = muted_;
    s.volume = status_valid_ ? status_.volume_all : 0;
    s.input = active_input();
    s.effect = static_cast<uint8_t>(active_effect());
    if (status_valid_) {
      s.volume_rear = status_.volume_rear;
      s.volume_center = status_.volume_center;
      s.volume_subwoofer = status_.volume_subwoofer;
      s.digital_signal = status_.digital_signal_status;
      s.auto_standby = status_.auto_standby_state;
      s.version_major = status_.version_major;
      s.version_minor = status_.version_minor;
      s.version_patch = status_.version_patch;
    }
    s.has_temperature = has_temperature_;
    for (int i = 0; i < 3; i++)
      s.temperature[i] = temperature_[i];
    s.has_idle_time = has_idle_time_;
    s.idle_time = idle_time_;
    s.has_input_gain = has_input_gain_;
    s.input_gain = input_gain_;
    s.auto_effect = auto_effect_active();
    return s;
  }

  /// Switched on, responding and not in standby.
  bool is_on() const {
    return powered_ && status_valid_ && poll_failures_ < cfg_.max_poll_failures && status_.standby_state == 0;
  }
  /// The power sequence has completed (like the old LogitechZ906::getPowerState()).
  bool powered() const { return powered_; }
  bool power_target() const { return power_target_; }
  bool has_status() const { return status_valid_; }
  /// Tracked from acknowledged mute commands (including the SET_MUTE_OFF of the power-on
  /// sequence), reset by power-off. Changes made with the remote are not seen.
  bool muted() const { return muted_; }
  uint8_t volume_raw() const { return status_valid_ ? status_.volume_all : 0; }
  uint8_t channel_volume(VolumeChannel channel) const {
    if (!status_valid_)
      return 0;
    switch (channel) {
      case VolumeChannel::Rear:
        return status_.volume_rear;
      case VolumeChannel::Center:
        return status_.volume_center;
      case VolumeChannel::Subwoofer:
        return status_.volume_subwoofer;
      case VolumeChannel::All:
      default:
        return status_.volume_all;
    }
  }
  uint8_t active_input() const {
    return (status_valid_ && status_.active_input < NUM_INPUTS) ? status_.active_input : 0;
  }
  StatusEffectType active_effect() const {
    if (!status_valid_)
      return StatusEffectType::EFFECT_NONE;
    return static_cast<StatusEffectType>(effect_raw_for_input(status_, active_input()));
  }
  const StatusResponse &status() const { return status_; }

 private:
  enum class StepType : uint8_t {
    Command,              ///< write one command byte, wait for the echo
    Request,              ///< write a request byte, read the answer frame
    WriteStatusComposed,  ///< cached status with the pending volumes, wait for the 5 byte answer
    WriteStatusRaw,       ///< status frame given by the caller, wait for the 5 byte answer
    WriteTestSpeaker,     ///< speaker selection frame, no answer
    SetPin,               ///< arg: level of the power pin
    Wait,                 ///< arg: milliseconds
    SetPowered,           ///< arg: new value of powered_
    ApplyStoredEffect,    ///< becomes a Command: the effect of the active input as in the cached status
    ApplyInputProfile,    ///< restores the volume of the active input, or adopts the current one
  };

  enum : uint8_t {
    FLAG_CRITICAL = 1,  ///< if this step fails the operation fails and its remaining steps are dropped
    FLAG_LAST = 2,      ///< completing this step completes the operation
    FLAG_ABORT = 4,     ///< if this step fails: drop everything and switch the power pin off
  };

  struct Step {
    uint32_t arg = 0;
    OpId op = 0;
    StepType type = StepType::Wait;
    uint8_t attempts = 1;
    uint8_t flags = 0;
  };

  struct Result {
    OpId id = 0;
    bool ok = false;
  };

  // ---- queue ---------------------------------------------------------------
  bool reserve(size_t steps) {
    if (count_ + steps > QUEUE_CAPACITY) {
      port_.log(LogLevel::Warn, "operation queue is full");
      return false;
    }
    return true;
  }

  void push(OpId op, StepType type, uint32_t arg, uint8_t attempts, uint8_t flags) {
    Step &s = queue_[(head_ + count_) % QUEUE_CAPACITY];
    s.op = op;
    s.type = type;
    s.arg = arg;
    s.attempts = attempts;
    s.flags = flags;
    count_++;
  }

  Step pop() {
    Step s = queue_[head_];
    head_ = (head_ + 1) % QUEUE_CAPACITY;
    count_--;
    return s;
  }

  OpId new_op() {
    OpId id = next_op_++;
    if (next_op_ == 0)
      next_op_ = 1;
    return id;
  }

  void record_result(OpId id, bool ok) {
    results_[result_head_].id = id;
    results_[result_head_].ok = ok;
    result_head_ = (result_head_ + 1) % RESULT_HISTORY;
  }

  uint8_t attempts_for(Command c) const {
    return is_relative_volume_command(c) ? 1 : (cfg_.command_attempts > 0 ? cfg_.command_attempts : 1);
  }

  /// `external` = a request from outside, subject to max_volume_jump; false for the volume the core
  /// restores itself.
  OpId write_volume(VolumeChannel channel, uint8_t raw, bool external) {
    const uint8_t index = static_cast<uint8_t>(channel);
    if (index >= VOLUME_CHANNELS)
      return 0;
    if (!accepts_control("volume"))
      return 0;
    const uint8_t volume = raw > MAX_VOLUME ? MAX_VOLUME : raw;
    if (external && channel == VolumeChannel::All && cfg_.max_volume_jump > 0 && status_valid_) {
      const bool pending = volume_write_queued_ && (pending_mask_ & 1u) != 0;
      const unsigned known = pending ? pending_volume_[0] : status_.volume_all;
      if (volume > known + cfg_.max_volume_jump) {
        port_.log(LogLevel::Debug, "volume jump ignored");
        return 0;
      }
    }
    pending_volume_[index] = volume;
    pending_mask_ |= static_cast<uint8_t>(1u << index);
    if (volume_write_queued_)
      return volume_op_;
    if (!reserve(2)) {
      pending_mask_ = 0;
      return 0;
    }
    volume_op_ = new_op();
    volume_write_queued_ = true;
    push(volume_op_, StepType::Request, static_cast<uint32_t>(Request::STATUS), 1, 0);
    push(volume_op_, StepType::WriteStatusComposed, 0, cfg_.command_attempts, FLAG_CRITICAL | FLAG_LAST);
    return volume_op_;
  }

  bool accepts_control(const char *what) {
    if (!power_target_) {
      port_.log(LogLevel::Debug, what);
      port_.log(LogLevel::Debug, "ignored while the amplifier is off");
      return false;
    }
    return true;
  }

  OpId command_then_refresh(Command command, const char *what, bool save = false) {
    const bool with_save = save && cfg_.save_settings_on_change;
    if (!accepts_control(what) || !reserve(with_save ? 3 : 2))
      return 0;
    OpId op = new_op();
    push(op, StepType::Command, static_cast<uint32_t>(command), attempts_for(command), FLAG_CRITICAL);
    if (with_save)
      push(op, StepType::Command, static_cast<uint32_t>(Command::SAVE_SETTINGS),
           attempts_for(Command::SAVE_SETTINGS), 0);
    push(op, StepType::Request, static_cast<uint32_t>(Request::STATUS), 1, FLAG_LAST);
    return op;
  }

  OpId speaker_test(Command command, TestSpeaker speaker) {
    if (!reserve(2))
      return 0;
    OpId op = new_op();
    push(op, StepType::Command, static_cast<uint32_t>(command), attempts_for(command), FLAG_CRITICAL);
    push(op, StepType::WriteTestSpeaker, static_cast<uint32_t>(speaker), 1, FLAG_LAST);
    return op;
  }

  OpId power_on(bool force) {
    if (!force && (power_on_pending_ || (power_target_ && is_on())))
      return 0;
    // the stored effect can only be sent again once the real status (not the one of the standby
    // probe) has been read, so that needs its own refresh
    const bool reapply = cfg_.reapply_effect_on_power_on && cfg_.power_on_effect < 0;
    const bool profile = cfg_.per_input_settings;
    const bool refresh = cfg_.refresh_after_power_on || reapply || profile;
    size_t n = 5 + (cfg_.boot_delay_ms > 0 ? 1 : 0) + (cfg_.power_on_input >= 0 ? 1 : 0) +
               (cfg_.power_on_effect >= 0 ? 1 : 0) + (refresh ? 1 : 0) + (reapply ? 1 : 0) + (profile ? 1 : 0);
    if (!reserve(n))
      return 0;
    OpId op = new_op();
    power_target_ = true;
    power_on_pending_ = true;
    const uint8_t attempts = attempts_for(Command::SET_POWER_ON);
    push(op, StepType::SetPin, 1, 1, 0);
    if (cfg_.boot_delay_ms > 0)
      push(op, StepType::Wait, cfg_.boot_delay_ms, 1, 0);
    // the first answer of the amplifier proves that it is alive; asking more than
    // POWER_ON_PROBE_ATTEMPTS times trips its watchdog
    push(op, StepType::Request, static_cast<uint32_t>(Request::STATUS), POWER_ON_PROBE_ATTEMPTS,
         FLAG_CRITICAL | FLAG_ABORT);
    push(op, StepType::Command, static_cast<uint32_t>(Command::SET_POWER_ON), attempts, 0);
    push(op, StepType::Command, static_cast<uint32_t>(Command::SET_MUTE_OFF), attempts, 0);
    if (cfg_.power_on_input >= 0)
      push(op, StepType::Command,
           static_cast<uint32_t>(input_command(static_cast<StatusActiveInput>(cfg_.power_on_input))), attempts, 0);
    if (cfg_.power_on_effect >= 0)
      push(op, StepType::Command,
           static_cast<uint32_t>(effect_command(static_cast<StatusEffectType>(cfg_.power_on_effect))), attempts, 0);
    if (refresh)
      push(op, StepType::Request, static_cast<uint32_t>(Request::STATUS), 1, 0);
    if (reapply)
      push(op, StepType::ApplyStoredEffect, 0, attempts, 0);
    if (profile)
      push(op, StepType::ApplyInputProfile, 0, attempts, 0);
    push(op, StepType::SetPowered, 1, 1, FLAG_LAST);
    return op;
  }

  OpId power_off(bool force) {
    if (!force && !power_target_ && !powered_ && !power_on_pending_)
      return 0;
    if (!reserve(4))
      return 0;
    OpId op = new_op();
    power_target_ = false;
    const uint8_t attempts = attempts_for(Command::SET_POWER_OFF);
    push(op, StepType::Command, static_cast<uint32_t>(Command::SAVE_SETTINGS), attempts, 0);
    push(op, StepType::Command, static_cast<uint32_t>(Command::SET_POWER_OFF), attempts, 0);
    push(op, StepType::SetPin, 0, 1, 0);
    push(op, StepType::SetPowered, 0, 1, FLAG_LAST);
    return op;
  }

  // ---- state machine -------------------------------------------------------
  static bool reached(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(now - deadline) >= 0; }

  void begin_step() {
    switch (current_.type) {
      case StepType::SetPin:
        port_.set_power_pin(current_.arg != 0);
        finish_step(true);
        return;
      case StepType::SetPowered:
        powered_ = current_.arg != 0;
        power_on_pending_ = false;
        have_last_ = false;  // the first status after this does not teach or restore anything
        if (!powered_) {
          status_valid_ = false;
          poll_failures_ = 0;
          muted_ = false;
          clear_readouts();
        }
        finish_step(true);
        notify();
        return;
      case StepType::Wait:
        deadline_ = port_.now_ms() + current_.arg;
        return;
      case StepType::ApplyStoredEffect: {
        if (!status_valid_) {
          finish_step(true);
          return;
        }
        StatusEffectType effect = active_effect();
        // without a signal nothing plays: keep the stored effect instead of replacing it by "none", it
        // would be missing when a 2.0 stream (where effects are mandatory) starts
        const uint8_t signal = status_.digital_signal_status;
        const bool signal_known = signal == static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_51) ||
                                  signal == static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_20);
        if (cfg_.restrict_effects && signal_known)
          effect = coerce_effect(
              allowed_effects(static_cast<StatusActiveInput>(active_input()), status_.digital_signal_status), effect);
        current_.type = StepType::Command;
        current_.arg = static_cast<uint32_t>(effect_command(effect));
        break;
      }
      case StepType::ApplyInputProfile: {
        if (!status_valid_) {
          finish_step(true);
          return;
        }
        InputProfile &p = profiles_[active_input()];
        if (!p.has_volume) {  // never seen: adopt the current volume
          p.volume = status_.volume_all;
          p.has_volume = true;
          profile_changed();
          finish_step(true);
          return;
        }
        const uint8_t target = p.volume;
        if (target == status_.volume_all) {
          finish_step(true);
          return;
        }
        pending_volume_[0] = target;
        pending_mask_ |= 1u;
        current_.type = StepType::WriteStatusComposed;
        current_.attempts = cfg_.command_attempts > 0 ? cfg_.command_attempts : 1;
        [[fallthrough]];
      }
      case StepType::WriteStatusComposed:
        // never write back a stale copy, it would revert changes made e.g. with the remote
        if (!status_valid_ || static_cast<uint32_t>(port_.now_ms() - last_status_ms_) > cfg_.status_max_age_ms) {
          port_.log(LogLevel::Warn, "status is outdated, not writing the volume");
          volume_write_queued_ = false;
          pending_mask_ = 0;
          finish_step(false);
          return;
        }
        break;
      default:
        break;
    }
    attempts_left_ = current_.attempts > 0 ? current_.attempts : 1;
    send_current();
  }

  struct FrameInfo {
    uint8_t type;
    size_t size;
  };

  static FrameInfo frame_for_request(uint32_t request) {
    switch (static_cast<Request>(request)) {
      case Request::TEMPERATURE:
        return {FrameSpec<TemperatureResponse>::type, FrameSpec<TemperatureResponse>::size};
      case Request::INPUT_GAIN:
        return {FrameSpec<InputGainResponse>::type, FrameSpec<InputGainResponse>::size};
      case Request::IDLE_TIME:
        return {FrameSpec<IdleTimeResponse>::type, FrameSpec<IdleTimeResponse>::size};
      case Request::STATUS:
      default:
        return {FrameSpec<StatusResponse>::type, FrameSpec<StatusResponse>::size};
    }
  }

  void write_tx(const uint8_t *data, size_t len) {
    port_.write(data, len);
    if (port_.tracing())
      port_.trace(TraceDir::Tx, data, len);
  }

  template <typename T>
  void write_frame(const T &frame) {
    static_assert(sizeof(T) <= 32, "frame too large");
    uint8_t bytes[sizeof(T)];
    std::memcpy(bytes, &frame, sizeof(T));
    frame_fill_checksum(bytes, sizeof(T));
    write_tx(bytes, sizeof(T));
  }

  void send_current() {
    // drop stale bytes of an earlier (timed out) transaction
    uint8_t discard;
    while (port_.read_byte(discard)) {
    }
    trace_rx_pending_ = port_.tracing();
    rx_trace_len_ = 0;

    switch (current_.type) {
      case StepType::Command: {
        const uint8_t byte = static_cast<uint8_t>(current_.arg);
        write_tx(&byte, 1);
        break;
      }
      case StepType::Request: {
        const uint8_t byte = static_cast<uint8_t>(current_.arg);
        write_tx(&byte, 1);
        const FrameInfo info = frame_for_request(current_.arg);
        reader_.reset(info.type, info.size);
        break;
      }
      case StepType::WriteStatusComposed: {
        StatusResponse frame = status_;
        sent_mask_ = pending_mask_;
        for (uint8_t i = 0; i < VOLUME_CHANNELS; i++)
          sent_volume_[i] = pending_volume_[i];
        pending_mask_ = 0;
        volume_write_queued_ = false;  // later changes need a new write
        apply_volumes(frame, sent_volume_, sent_mask_);
        frame.mute_state = muted_ ? 1 : 0;  // the status byte is not reliable, see apply_status()
        write_frame(frame);
        reader_.reset(FrameSpec<SetStatusResponse>::type, FrameSpec<SetStatusResponse>::size);
        break;
      }
      case StepType::WriteStatusRaw:
        write_frame(raw_status_);
        reader_.reset(FrameSpec<SetStatusResponse>::type, FrameSpec<SetStatusResponse>::size);
        break;
      case StepType::WriteTestSpeaker: {
        SetTestSpeakerRequest frame;
        frame.speaker = static_cast<uint8_t>(current_.arg);
        write_frame(frame);
        finish_step(true);  // no answer
        return;
      }
      default:
        break;
    }
    deadline_ = port_.now_ms() + cfg_.response_timeout_ms;
  }

  void note_rx(uint8_t byte) {
    if (trace_rx_pending_ && rx_trace_len_ < sizeof(rx_trace_))
      rx_trace_[rx_trace_len_++] = byte;
  }

  void run_step() {
    uint8_t byte;
    switch (current_.type) {
      case StepType::Wait:
        if (reached(port_.now_ms(), deadline_))
          finish_step(true);
        return;
      case StepType::Command:
        // an acknowledged command is echoed back
        while (port_.read_byte(byte)) {
          note_rx(byte);
          if (byte == static_cast<uint8_t>(current_.arg)) {
            on_command_acknowledged();
            finish_step(true);
            return;
          }
        }
        break;
      case StepType::Request:
      case StepType::WriteStatusComposed:
      case StepType::WriteStatusRaw:
        while (port_.read_byte(byte)) {
          note_rx(byte);
          const FrameReader::Result result = reader_.feed(byte);
          if (result == FrameReader::Result::Complete) {
            on_frame();
            return;
          }
          if (result == FrameReader::Result::BadChecksum) {
            port_.log(LogLevel::Warn, "bad checksum in response");
            attempt_failed();
            return;
          }
        }
        break;
      default:
        finish_step(true);
        return;
    }
    if (reached(port_.now_ms(), deadline_))
      attempt_failed();
  }

  void on_command_acknowledged() {
    switch (static_cast<Command>(current_.arg)) {
      case Command::SET_MUTE_ON:
        muted_ = true;
        notify();
        break;
      case Command::SET_MUTE_OFF:
        muted_ = false;
        notify();
        break;
      default:
        break;
    }
  }

  void on_frame() {
    switch (current_.type) {
      case StepType::Request:
        std::memcpy(last_response_, reader_.data(), reader_.size());
        last_response_len_ = reader_.size();
        last_response_type_ = last_response_[1];
        switch (static_cast<Request>(current_.arg)) {
          case Request::STATUS:
            apply_status();
            break;
          case Request::TEMPERATURE:
            apply_temperature();
            break;
          case Request::IDLE_TIME:
            apply_idle_time();
            break;
          case Request::INPUT_GAIN:
            apply_input_gain();
            break;
          default:
            break;
        }
        break;
      case StepType::WriteStatusComposed:
        apply_volumes(status_, sent_volume_, sent_mask_);
        notify();
        break;
      default:
        break;
    }
    finish_step(true);
  }

  static void apply_volumes(StatusResponse &frame, const uint8_t *volume, uint8_t mask) {
    if (mask & 1u)
      frame.volume_all = volume[0];
    if (mask & 2u)
      frame.volume_rear = volume[1];
    if (mask & 4u)
      frame.volume_center = volume[2];
    if (mask & 8u)
      frame.volume_subwoofer = volume[3];
  }

  void clear_readouts() {
    has_temperature_ = has_idle_time_ = has_input_gain_ = false;
  }

  void apply_temperature() {
    TemperatureResponse response;
    if (!last_response(response))
      return;
    temperature_[0] = response.temperature_1;
    temperature_[1] = response.temperature_2;
    temperature_[2] = response.temperature_3;
    has_temperature_ = true;
    notify();
  }

  void apply_idle_time() {
    IdleTimeResponse response;
    if (!last_response(response))
      return;
    idle_time_ = (static_cast<uint32_t>(response.idle_time_byte_1) << 16) |
                 (static_cast<uint32_t>(response.idle_time_byte_2) << 8) |
                 static_cast<uint32_t>(response.idle_time_byte_3);
    has_idle_time_ = true;
    notify();
  }

  void apply_input_gain() {
    InputGainResponse response;
    if (!last_response(response))
      return;
    input_gain_ = (static_cast<uint32_t>(response.input_gain_byte_1) << 16) |
                  (static_cast<uint32_t>(response.input_gain_byte_2) << 8) |
                  static_cast<uint32_t>(response.input_gain_byte_3);
    has_input_gain_ = true;
    notify();
  }

  void apply_status() {
    static_assert(sizeof(StatusResponse) == STATUS_RESPONSE_SIZE);
    std::memcpy(&status_, last_response_, sizeof(status_));
    status_valid_ = true;
    last_status_ms_ = port_.now_ms();
    poll_failures_ = 0;
    // muted_ is deliberately not taken from status_.mute_state: on real hardware that byte does not
    // follow mute commands (it stays 0 while the amplifier is muted over the serial port)
    if (cfg_.per_input_settings && powered_ && power_target_)
      track_input_profile();
    handle_auto_effect();
    notify();
  }

  void profile_changed() {
    if (profile_callback_ != nullptr)
      profile_callback_(profile_context_);
  }

  /// Compares the status with the previous one: a changed input restores (or adopts) the volume of the
  /// new input, a changed volume on the same input is remembered for that input.
  void track_input_profile() {
    const uint8_t input = active_input();
    const uint8_t volume = status_.volume_all;
    if (have_last_) {
      InputProfile &p = profiles_[input];
      if (input != last_input_) {
        // the status right after the change still has the volume of the old input, it must not be learned
        if (p.has_volume) {
          if (p.volume != volume)
            write_volume(VolumeChannel::All, p.volume, false);
        } else {
          p.volume = volume;
          p.has_volume = true;
          profile_changed();
        }
      } else if (volume != last_volume_) {
        if (!p.has_volume || p.volume != volume) {
          p.volume = volume;
          p.has_volume = true;
          profile_changed();
        }
      }
    }
    have_last_ = true;
    last_input_ = input;
    last_volume_ = volume;
  }

  void handle_auto_effect() {
    // optional port of the 5 s loop of the example sketch: no effect for a 5.1 digital
    // signal, 4.1 otherwise. Only acts if the effect differs.
    if (!auto_effect_active() || !powered_ || !power_target_ || count_ != 0)
      return;
    // The digital signal field is only reliable on the digital inputs: on the analog ones it can keep
    // the value of the last digital input (it showed "unknown" after a change back from input 3).
    const bool is_51 = is_digital_input(static_cast<StatusActiveInput>(active_input())) &&
                       status_.digital_signal_status == static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_51);
    // Not restricted by allowed_effects(): without a signal "none" would be the rule, but then the first
    // seconds of the next stream would play without the effect until the next status shows the signal.
    const StatusEffectType wanted = is_51 ? StatusEffectType::EFFECT_NONE : StatusEffectType::EFFECT_4_1;
    if (active_effect() != wanted)
      send_command(effect_command(wanted));
  }

  void attempt_failed() {
    if (attempts_left_ > 1) {
      attempts_left_--;
      port_.log(LogLevel::Warn, "no valid response, retrying");
      send_current();
      return;
    }
    finish_step(false);
  }

  void flush_rx_trace() {
    if (trace_rx_pending_) {
      port_.trace(TraceDir::Rx, rx_trace_, rx_trace_len_);
      trace_rx_pending_ = false;
      rx_trace_len_ = 0;
    }
  }

  void finish_step(bool ok) {
    active_ = false;
    flush_rx_trace();
    if (current_.type == StepType::WriteStatusRaw)
      raw_status_in_use_ = false;
    if (!ok) {
      port_.log(LogLevel::Warn, "no valid response from the amplifier");
      if (current_.type == StepType::Request && static_cast<Request>(current_.arg) == Request::STATUS &&
          !(current_.flags & FLAG_ABORT) && poll_failures_ < 255) {
        poll_failures_++;
        if (poll_failures_ == cfg_.max_poll_failures) {
          port_.log(LogLevel::Error, "the amplifier is not responding");
          notify();
        }
      }
      if (current_.flags & FLAG_ABORT) {
        abort_power_on();
        return;
      }
      if (current_.flags & FLAG_CRITICAL) {
        fail_operation(current_.op);
        return;
      }
    }
    if (current_.flags & FLAG_LAST)
      record_result(current_.op, true);
  }

  void fail_operation(OpId op) {
    record_result(op, false);
    while (count_ > 0 && queue_[head_].op == op)
      pop();
  }

  void abort_power_on() {
    port_.log(LogLevel::Error, "no answer after power-on, switching the power pin off");
    record_result(current_.op, false);
    OpId last = current_.op;
    while (count_ > 0) {
      Step s = pop();
      if (s.op != last) {
        record_result(s.op, false);
        last = s.op;
      }
    }
    volume_write_queued_ = false;
    pending_mask_ = 0;
    raw_status_in_use_ = false;
    have_last_ = false;
    clear_readouts();
    port_.set_power_pin(false);
    powered_ = false;
    power_target_ = false;
    power_on_pending_ = false;
    status_valid_ = false;
    poll_failures_ = 0;
    muted_ = false;
    notify();
  }

  void notify() {
    const Snapshot now = snapshot();
    if (published_once_ && now == last_published_)
      return;
    published_once_ = true;
    last_published_ = now;
    if (callback_ != nullptr)
      callback_(callback_context_);
  }

  Port &port_;
  Config cfg_;

  // queue and state machine
  Step queue_[QUEUE_CAPACITY];
  size_t head_ = 0;
  size_t count_ = 0;
  Step current_;
  bool active_ = false;
  uint32_t deadline_ = 0;
  uint8_t attempts_left_ = 0;
  FrameReader reader_;
  OpId next_op_ = 1;
  Result results_[RESULT_HISTORY];
  size_t result_head_ = 0;

  // last answer of a request
  uint8_t last_response_[FrameReader::MAX_FRAME] = {};
  size_t last_response_len_ = 0;
  uint8_t last_response_type_ = 0;

  // cached amplifier state
  StatusResponse status_{};
  bool status_valid_ = false;
  uint32_t last_status_ms_ = 0;
  bool powered_ = false;           // the power-on sequence completed
  bool power_target_ = false;      // what was asked for last
  bool power_on_pending_ = false;  // a power-on sequence is queued or running
  bool muted_ = false;
  uint8_t poll_failures_ = 0;

  // volume writes are coalesced
  static constexpr uint8_t VOLUME_CHANNELS = 4;
  uint8_t pending_volume_[VOLUME_CHANNELS] = {};
  uint8_t pending_mask_ = 0;  // bit per channel that has a value waiting for the next write
  uint8_t sent_volume_[VOLUME_CHANNELS] = {};
  uint8_t sent_mask_ = 0;
  bool volume_write_queued_ = false;
  OpId volume_op_ = 0;

  // values that are only read now and then
  bool has_temperature_ = false;
  uint8_t temperature_[3] = {};
  bool has_idle_time_ = false;
  uint32_t idle_time_ = 0;
  bool has_input_gain_ = false;
  uint32_t input_gain_ = 0;

  // payload of a raw status write
  StatusResponse raw_status_{};
  bool raw_status_in_use_ = false;

  // tracing
  bool trace_rx_pending_ = false;
  uint8_t rx_trace_[48] = {};
  size_t rx_trace_len_ = 0;

  // state callback
  Snapshot last_published_{};
  // settings per input
  InputProfile profiles_[NUM_INPUTS];
  ProfileCallback profile_callback_ = nullptr;
  void *profile_context_ = nullptr;
  bool have_last_ = false;  // a previous status of the running session is known
  uint8_t last_input_ = 0;
  uint8_t last_volume_ = 0;

  bool published_once_ = false;
  StateCallback callback_ = nullptr;
  void *callback_context_ = nullptr;
};

}  // namespace z906lib
