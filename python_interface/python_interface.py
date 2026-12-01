"""Synchronous Python interface for the Logitech Z906, the counterpart of lib/logitech_z906 (C++).

It talks to the amplifier through a serial port, for example the Arduino "serial_bridge.ino" next to this
file (it forwards the bytes and keeps the power pin high; this module does not switch a power pin).

The names, the command codes, the frame layouts, the effect rule and the order of the command sequences follow
the C++ library. tests/test_python_interface.py compares the constants with logitech_z906_protocol.hpp and the
effect rule with allowed_effects() of logitech_z906_codec.hpp, so they cannot drift apart unnoticed.

Not ported (the C++ core does this in a queue with retries and is driven by Home Assistant, this is a plain
blocking tool): the per input settings (volume and auto effect remembered per input), the auto effect, the
power-on sequence with the boot delay and the power pin, and the stored effect that is sent again after
power-on.

pip install pyserial   (only needed for the real port, the tests use a fake one)
"""

import dataclasses
import struct
import time
from enum import Enum, IntEnum
from typing import List, Optional

SERIAL_PORT = "COM4"  # Linux/Mac: "/dev/ttyUSB0"

BAUD_RATE = 57600
FRAME_START = 0xAA  # first byte of every multi-byte frame
MAX_VOLUME = 43  # highest value of the volume fields


class Command(IntEnum):
    """Single byte commands. The amplifier echoes an acknowledged command."""

    SET_INPUT_1 = 0x02
    SET_INPUT_2 = 0x05
    SET_INPUT_3 = 0x03
    SET_INPUT_4 = 0x04
    SET_INPUT_5 = 0x06
    SET_INPUT_AUX = 0x07
    VOLUME_ALL_UP = 0x08
    VOLUME_ALL_DOWN = 0x09
    VOLUME_SUBWOOFER_UP = 0x0A
    VOLUME_SUBWOOFER_DOWN = 0x0B
    VOLUME_CENTER_UP = 0x0C
    VOLUME_CENTER_DOWN = 0x0D
    VOLUME_REAR_UP = 0x0E
    VOLUME_REAR_DOWN = 0x0F
    SET_POWER_OFF = 0x10
    SET_POWER_ON = 0x11
    SET_EFFECT_3D = 0x14
    SET_EFFECT_41 = 0x15
    SET_EFFECT_21 = 0x16
    SET_EFFECT_DISABLED = 0x35
    SET_HEADPHONES = 0x3F
    SAVE_SETTINGS = 0x36
    SET_MUTE_ON = 0x38
    SET_MUTE_OFF = 0x39
    START_SPEAKER_TEST = 0x22  # blocks inputs
    STOP_SPEAKER_TEST = 0x33  # unblocks inputs
    RESET_IDLE_TIME = 0x30
    UNKNOWN_REQ = 0x37


class Request(IntEnum):
    """Requests that are answered with a frame."""

    INPUT_GAIN = 0x2F  # echo of the request, then the 7 byte frame
    TEMPERATURE = 0x25  # echo of the request, then the 9 byte frame
    IDLE_TIME = 0x31  # echo of the request, then the 7 byte frame
    STATUS = 0x34  # the 24 byte frame, without an echo


class StatusEffectType(IntEnum):
    """Codes for input_<number>_effect in the status frame."""

    EFFECT_3D = 0x00
    EFFECT_2_1 = 0x01
    EFFECT_4_1 = 0x02
    EFFECT_NONE = 0x03


class StatusActiveInput(IntEnum):
    """Codes for active_input in the status frame (not the SET_INPUT_* command values)."""

    INPUT_1 = 0x00
    INPUT_2 = 0x01
    INPUT_3 = 0x02
    INPUT_4 = 0x03
    INPUT_5 = 0x04
    INPUT_AUX = 0x05


class AmplifierDigitalStatus(IntEnum):
    """Codes for digital_signal_status in the status frame."""

    NOT_APPLICABLE = 0x00
    DETECTED_51 = 0x01
    DETECTED_20 = 0x0C
    UNKNOWN = 0x0E


class TestSpeaker(IntEnum):
    __test__ = False  # not a test class for pytest

    NONE = 0x00
    ALL = 0xFF
    # those don't seem to work as expected
    FRONT_RIGHT = 0x01
    FRONT_LEFT = 0x10
    REAR_RIGHT = 0x02
    REAR_LEFT = 0x08
    CENTER = 0x04
    SUBWOOFER = 0x20


class VolumeChannel(Enum):
    ALL = "volume_all"
    REAR = "volume_rear"
    CENTER = "volume_center"
    SUBWOOFER = "volume_subwoofer"


# ---------------------------------------------------------------------------
# Frames
# ---------------------------------------------------------------------------

# Type byte and size of the response frames (logitech_z906_protocol.hpp).
STATUS_TYPE, STATUS_SIZE = 0x0A, 24
SET_STATUS_TYPE, SET_STATUS_SIZE = 0xFF, 5
TEMPERATURE_TYPE, TEMPERATURE_SIZE = 0x0C, 9
INPUT_GAIN_TYPE, INPUT_GAIN_SIZE = 0x08, 7
IDLE_TIME_TYPE, IDLE_TIME_SIZE = 0x0F, 7

_FRAME_FOR_REQUEST = {
    Request.STATUS: (STATUS_TYPE, STATUS_SIZE),
    Request.TEMPERATURE: (TEMPERATURE_TYPE, TEMPERATURE_SIZE),
    Request.INPUT_GAIN: (INPUT_GAIN_TYPE, INPUT_GAIN_SIZE),
    Request.IDLE_TIME: (IDLE_TIME_TYPE, IDLE_TIME_SIZE),
}


def frame_sum(data: bytes) -> int:
    """The 8-bit sum of all bytes from message_type (index 1) on."""
    return sum(data[1:]) & 0xFF


def frame_checksum_ok(data: bytes) -> bool:
    return len(data) >= 2 and frame_sum(data) == 0


def frame_fill_checksum(data: bytearray) -> None:
    """Writes the checksum into the last byte: the sum from index 1 up to and including it is 0."""
    data[-1] = 0
    data[-1] = (0 - frame_sum(data)) & 0xFF


class FrameReader:
    """Incremental reader for one 0xAA framed response. Bytes before the start byte (or frames of
    an unexpected type) are skipped."""

    INCOMPLETE, COMPLETE, BAD_CHECKSUM = "incomplete", "complete", "bad checksum"

    def __init__(self, expected_type: int, expected_size: int):
        self._type = expected_type
        self._size = expected_size
        self._buf = bytearray()

    def feed(self, byte: int) -> str:
        if not self._buf:
            if byte == FRAME_START:
                self._buf.append(byte)
            return self.INCOMPLETE
        if len(self._buf) == 1 and byte != self._type:
            # not the frame we are waiting for; the byte itself may start a new one
            self._buf.clear()
            if byte == FRAME_START:
                self._buf.append(byte)
            return self.INCOMPLETE
        self._buf.append(byte)
        if len(self._buf) < self._size:
            return self.INCOMPLETE
        if frame_checksum_ok(self._buf):
            return self.COMPLETE
        self._buf.clear()
        return self.BAD_CHECKSUM

    @property
    def data(self) -> bytes:
        return bytes(self._buf)


@dataclasses.dataclass
class StatusResponse:
    """The 24 byte status frame. The same frame, filled in, is what is written to change volumes."""

    volume_all: int = 0  # 0 to 43
    volume_rear: int = 0
    volume_center: int = 0
    volume_subwoofer: int = 0
    active_input: int = 0  # StatusActiveInput
    mute_state: int = 0  # does not follow the mute commands on real hardware, do not rely on it
    input_4_effect: int = 3  # StatusEffectType, the stored effect of every input (order 4, 5, 2, AUX, 1, 3)
    input_5_effect: int = 3
    input_2_effect: int = 3
    input_aux_effect: int = 3
    input_1_effect: int = 3
    input_3_effect: int = 3
    digital_signal_status: int = 0  # AmplifierDigitalStatus
    signal_status: int = 0
    version_major: int = 0
    version_minor: int = 0
    version_patch: int = 0
    standby_state: int = 0  # 0 = on, 1 = standby
    zero_1: int = 0
    auto_standby_state: int = 0  # 0 = enabled, 1 = disabled
    message_start: int = FRAME_START
    message_type: int = STATUS_TYPE
    remaining_length: int = 0x14
    checksum: int = 0

    # order of the fields on the wire
    WIRE_ORDER = (
        "message_start", "message_type", "remaining_length",
        "volume_all", "volume_rear", "volume_center", "volume_subwoofer",
        "active_input", "mute_state",
        "input_4_effect", "input_5_effect", "input_2_effect", "input_aux_effect", "input_1_effect", "input_3_effect",
        "digital_signal_status", "signal_status",
        "version_major", "version_minor", "version_patch",
        "standby_state", "zero_1", "auto_standby_state", "checksum",
    )

    @classmethod
    def from_bytes(cls, data: bytes) -> "StatusResponse":
        if len(data) != STATUS_SIZE:
            raise ValueError(f"a status frame has {STATUS_SIZE} bytes, got {len(data)}")
        return cls(**dict(zip(cls.WIRE_ORDER, struct.unpack("B" * STATUS_SIZE, data))))

    def to_bytes(self) -> bytes:
        """The frame as it goes on the wire, with the checksum filled in."""
        frame = bytearray(struct.pack("B" * STATUS_SIZE, *(getattr(self, n) for n in self.WIRE_ORDER)))
        frame_fill_checksum(frame)
        return bytes(frame)

    def effect_for_input(self, input_: int) -> int:
        return {
            StatusActiveInput.INPUT_1: self.input_1_effect,
            StatusActiveInput.INPUT_2: self.input_2_effect,
            StatusActiveInput.INPUT_3: self.input_3_effect,
            StatusActiveInput.INPUT_4: self.input_4_effect,
            StatusActiveInput.INPUT_5: self.input_5_effect,
        }.get(StatusActiveInput(input_), self.input_aux_effect)


@dataclasses.dataclass
class TemperatureResponse:
    temperature_1: int  # in degrees Celsius
    temperature_2: int
    temperature_3: int


# ---------------------------------------------------------------------------
# Value mappings (logitech_z906_codec.hpp)
# ---------------------------------------------------------------------------

INPUT_OPTIONS = ("1", "2", "3", "4", "5", "AUX")  # index == StatusActiveInput value
EFFECT_OPTIONS = ("3D", "4.1", "2.1", "None")

_INPUT_COMMANDS = {
    StatusActiveInput.INPUT_1: Command.SET_INPUT_1,
    StatusActiveInput.INPUT_2: Command.SET_INPUT_2,
    StatusActiveInput.INPUT_3: Command.SET_INPUT_3,
    StatusActiveInput.INPUT_4: Command.SET_INPUT_4,
    StatusActiveInput.INPUT_5: Command.SET_INPUT_5,
    StatusActiveInput.INPUT_AUX: Command.SET_INPUT_AUX,
}
_EFFECT_COMMANDS = {
    StatusEffectType.EFFECT_3D: Command.SET_EFFECT_3D,
    StatusEffectType.EFFECT_2_1: Command.SET_EFFECT_21,
    StatusEffectType.EFFECT_4_1: Command.SET_EFFECT_41,
    StatusEffectType.EFFECT_NONE: Command.SET_EFFECT_DISABLED,
}


def input_command(input_: StatusActiveInput) -> Command:
    return _INPUT_COMMANDS[StatusActiveInput(input_)]


def effect_command(effect: StatusEffectType) -> Command:
    return _EFFECT_COMMANDS[StatusEffectType(effect)]


def percent_to_raw(percent: float) -> int:
    """Volume in percent (0 - 100) -> amplifier steps (0 - 43), 100 % is the highest volume."""
    if not percent > 0.0:
        return 0
    if percent >= 100.0:
        return MAX_VOLUME
    return int(percent * MAX_VOLUME / 100.0 + 0.5)


def raw_to_percent(raw: int) -> float:
    return min(raw, MAX_VOLUME) * 100.0 / MAX_VOLUME


def is_relative_volume_command(command: Command) -> bool:
    """These must not be repeated: if only the echo got lost, the amplifier already acted."""
    return Command.VOLUME_ALL_UP <= command <= Command.VOLUME_REAR_DOWN


def effect_bit(effect: StatusEffectType) -> int:
    return 1 << int(effect)


ALL_EFFECTS = 0x0F


def allowed_effects(input_: StatusActiveInput, digital_signal: int) -> int:
    """Mask of the effects `input_` accepts, given the digital signal the amplifier reports.

    The rule of allowed_effects() in logitech_z906_codec.hpp, see the comment there: the inputs 3, 4 and 5
    depend on the signal (2.0: 3D, 2.1, 4.1; unknown: everything; 5.1 and the rest: none), the others accept
    every effect. It may be incomplete."""
    if StatusActiveInput(input_) in (StatusActiveInput.INPUT_3, StatusActiveInput.INPUT_4, StatusActiveInput.INPUT_5):
        if digital_signal == AmplifierDigitalStatus.DETECTED_20:
            return (effect_bit(StatusEffectType.EFFECT_3D) | effect_bit(StatusEffectType.EFFECT_2_1)
                    | effect_bit(StatusEffectType.EFFECT_4_1))
        if digital_signal == AmplifierDigitalStatus.UNKNOWN:
            return ALL_EFFECTS
        return effect_bit(StatusEffectType.EFFECT_NONE)
    return ALL_EFFECTS


def coerce_effect(allowed_mask: int, wanted: StatusEffectType) -> StatusEffectType:
    """`wanted` if the mask allows it, otherwise none, then 4.1, then the first allowed one."""
    if allowed_mask & effect_bit(wanted):
        return wanted
    for effect in (StatusEffectType.EFFECT_NONE, StatusEffectType.EFFECT_4_1,
                   StatusEffectType.EFFECT_3D, StatusEffectType.EFFECT_2_1):
        if allowed_mask & effect_bit(effect):
            return effect
    return wanted  # empty mask, nothing to choose from


# ---------------------------------------------------------------------------
# The amplifier
# ---------------------------------------------------------------------------


class Z906Error(Exception):
    """The amplifier did not answer (after all attempts) or the request was refused."""


class Z906:
    """Blocking access to the amplifier. `port` is an open pyserial port (or anything with
    write(bytes) and read(n) returning at most n bytes, waiting no longer than its timeout).

    The options have the names and meanings of the Config of the C++ core (default: off):
      parity                    "N" through the Arduino bridge (it talks to the amplifier with 8O1 itself), "O"
                                (odd) if the port is wired straight to the amplifier
      command_attempts          how often a command is sent if no echo comes back (relative volume
                                commands are sent once)
      save_settings_on_change   SAVE_SETTINGS after select_input() and select_effect()
      reapply_effect_on_input_change  after select_input() send the stored effect of the new input again
      restrict_effects          only accept the effects allowed_effects() lists for the active input
      max_volume_jump           largest increase of the master volume (steps) one set_volume() call accepts
                                from the volume the amplifier reports, 0 = no limit
    """

    def __init__(self, port=None, *, port_name: str = SERIAL_PORT, parity: str = "N", response_timeout: float = 0.5,
                 command_attempts: int = 1, save_settings_on_change: bool = False,
                 reapply_effect_on_input_change: bool = False, restrict_effects: bool = False,
                 max_volume_jump: int = 0):
        self._port_name = port_name
        self._parity = parity
        self._port = port
        self._own_port = port is None
        self.response_timeout = response_timeout
        self.command_attempts = max(1, command_attempts)
        self.save_settings_on_change = save_settings_on_change
        self.reapply_effect_on_input_change = reapply_effect_on_input_change
        self.restrict_effects = restrict_effects
        self.max_volume_jump = max_volume_jump
        self.status: Optional[StatusResponse] = None  # the last status read
        self.muted = False  # remembered here, the status byte does not follow the mute commands

    def __enter__(self):
        if self._own_port:
            import serial  # pip install pyserial

            self._port = serial.Serial(self._port_name, BAUD_RATE, bytesize=8, parity=self._parity,
                                       stopbits=1, timeout=0.05)
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        if self._own_port and self._port is not None:
            self._port.close()

    # ---- low level ----------------------------------------------------------------------------

    def _flush_input(self) -> None:
        waiting = getattr(self._port, "in_waiting", 0)
        if waiting:
            self._port.read(waiting)

    def _read_byte(self) -> Optional[int]:
        data = self._port.read(1)
        return data[0] if data else None

    def _read_frame(self, frame_type: int, size: int) -> Optional[bytes]:
        reader = FrameReader(frame_type, size)
        deadline = time.monotonic() + self.response_timeout
        while time.monotonic() < deadline:
            byte = self._read_byte()
            if byte is None:
                continue
            result = reader.feed(byte)
            if result == FrameReader.COMPLETE:
                return reader.data
            if result == FrameReader.BAD_CHECKSUM:
                return None
        return None

    def send_command(self, command: Command) -> None:
        """Writes a command and waits for its echo, repeated up to command_attempts times."""
        attempts = 1 if is_relative_volume_command(command) else self.command_attempts
        for _ in range(attempts):
            self._flush_input()
            self._port.write(bytes([command]))
            deadline = time.monotonic() + self.response_timeout
            while time.monotonic() < deadline:
                if self._read_byte() == int(command):
                    return
        raise Z906Error(f"no answer to {command.name}")

    def request(self, request: Request):
        """Sends a request and returns the parsed answer (StatusResponse, TemperatureResponse, or the
        value (int) of the idle time and the input gain)."""
        frame_type, size = _FRAME_FOR_REQUEST[Request(request)]
        self._flush_input()
        self._port.write(bytes([request]))
        data = self._read_frame(frame_type, size)
        if data is None:
            raise Z906Error(f"no valid answer to {Request(request).name}")
        if request == Request.STATUS:
            self.status = StatusResponse.from_bytes(data)
            return self.status
        if request == Request.TEMPERATURE:
            return TemperatureResponse(data[4], data[5], data[6])
        return (data[3] << 16) | (data[4] << 8) | data[5]  # U24BE: idle time (seconds) or input gain

    def write_status(self, frame: StatusResponse) -> None:
        """Writes a complete status frame (the checksum is filled in) and waits for the answer."""
        self._flush_input()
        self._port.write(frame.to_bytes())
        if self._read_frame(SET_STATUS_TYPE, SET_STATUS_SIZE) is None:
            raise Z906Error("no answer to the status write")

    # ---- operations ---------------------------------------------------------------------------

    def read_status(self) -> StatusResponse:
        return self.request(Request.STATUS)

    def read_temperatures(self) -> TemperatureResponse:
        return self.request(Request.TEMPERATURE)

    def read_idle_time(self) -> int:
        return self.request(Request.IDLE_TIME)

    def read_input_gain(self) -> int:
        return self.request(Request.INPUT_GAIN)

    def power_on(self) -> None:
        """Status probe (the first answer shows that the amplifier is alive), SET_POWER_ON, SET_MUTE_OFF."""
        self.read_status()
        self.send_command(Command.SET_POWER_ON)
        self.send_command(Command.SET_MUTE_OFF)
        self.muted = False

    def power_off(self) -> None:
        self.send_command(Command.SAVE_SETTINGS)
        self.send_command(Command.SET_POWER_OFF)
        self.muted = False

    def set_muted(self, muted: bool) -> None:
        self.send_command(Command.SET_MUTE_ON if muted else Command.SET_MUTE_OFF)
        self.muted = muted
        self.read_status()

    def volume_step(self, up: bool) -> None:
        self.send_command(Command.VOLUME_ALL_UP if up else Command.VOLUME_ALL_DOWN)
        self.read_status()

    def set_volume(self, raw: int, channel: VolumeChannel = VolumeChannel.ALL) -> bool:
        """Sets the master volume or the level of the rear, center or subwoofer channel (0 - 43): reads
        the status and writes it back with the new value (the whole status frame is written).

        Returns False, and writes nothing, if the master volume would rise by more than
        max_volume_jump steps; the levels of the single channels and decreasing are never limited."""
        if not 0 <= raw <= MAX_VOLUME:
            raise ValueError(f"the volume is 0 to {MAX_VOLUME}, got {raw}")
        frame = self.read_status()
        if (channel == VolumeChannel.ALL and self.max_volume_jump > 0
                and raw > frame.volume_all + self.max_volume_jump):
            return False
        setattr(frame, channel.value, raw)
        frame.mute_state = 1 if self.muted else 0  # the status byte is not reliable
        self.write_status(frame)
        self.status = frame
        return True

    def set_volume_percent(self, percent: float) -> bool:
        return self.set_volume(percent_to_raw(percent))

    def select_input(self, input_: StatusActiveInput) -> None:
        """Selects an input; then (as configured) SAVE_SETTINGS, and the stored effect of the new input
        is sent again; the status is read last."""
        self.send_command(input_command(input_))
        if self.save_settings_on_change:
            self.send_command(Command.SAVE_SETTINGS)
        frame = self.read_status()
        if self.reapply_effect_on_input_change:
            effect = StatusEffectType(frame.effect_for_input(frame.active_input))
            # without a signal nothing plays: keep the stored effect, see ApplyStoredEffect in the C++ core
            known = frame.digital_signal_status in (AmplifierDigitalStatus.DETECTED_51,
                                                    AmplifierDigitalStatus.DETECTED_20)
            if self.restrict_effects and known:
                effect = coerce_effect(allowed_effects(StatusActiveInput(frame.active_input),
                                                       frame.digital_signal_status), effect)
            self.send_command(effect_command(effect))

    def select_effect(self, effect: StatusEffectType) -> None:
        """Selects an effect. With restrict_effects a ValueError is raised if the active input does not
        accept it right now."""
        frame = self.status if self.status is not None else self.read_status()
        if self.restrict_effects and not (
                allowed_effects(StatusActiveInput(frame.active_input), frame.digital_signal_status)
                & effect_bit(StatusEffectType(effect))):
            raise ValueError("this input does not accept that effect right now")
        self.send_command(effect_command(effect))
        if self.save_settings_on_change:
            self.send_command(Command.SAVE_SETTINGS)
        self.read_status()

    def start_speaker_test(self) -> None:
        self.send_command(Command.START_SPEAKER_TEST)

    def stop_speaker_test(self) -> None:
        self.send_command(Command.STOP_SPEAKER_TEST)


if __name__ == "__main__":
    with Z906(port_name=SERIAL_PORT) as z906:
        # you can set a breakpoint here and execute commands in the interactive shell
        print(z906.read_status())
        print(z906.read_temperatures())
        print("idle time (s):", z906.read_idle_time())
        print("input gain:", z906.read_input_gain())
