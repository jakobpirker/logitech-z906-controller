"""Tests for python_interface/python_interface.py.

1. The constants, the frame layouts, the effect rule and the value mappings are compared with the C++ library
   (logitech_z906_protocol.hpp parsed as text, the rest by compiling and running python_parity_helper.cpp), so
   the two cannot drift apart unnoticed. Set CXX like for run_tests.sh, e.g. CXX="python -m ziglang c++".
2. The behaviour (frames, command sequences, retries, volume jump) is tested against a fake amplifier.

Run:  python3 -m unittest discover -s tests -p 'test_python_interface.py'
"""

import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "python_interface"))
import python_interface as z  # noqa: E402

PROTOCOL = os.path.join(ROOT, "lib", "logitech_z906", "src", "logitech_z906_protocol.hpp")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def cpp_enum(name):
    """{member: value} of `enum class <name> : uint8_t { ... }` in the protocol header."""
    text = _strip_comments(read(PROTOCOL))
    body = re.search(r"enum class %s\s*:\s*uint8_t\s*\{(.*?)\};" % name, text, re.S).group(1)
    members = {}
    for m in re.finditer(r"(\w+)\s*=\s*(0x[0-9A-Fa-f]+|\d+)", body):
        members[m.group(1)] = int(m.group(2), 0)
    return members


def cpp_struct(name):
    """(field names in order, {field: default}) of `struct <name> { ... };`."""
    text = _strip_comments(read(PROTOCOL))
    body = re.search(r"struct %s\s*\{(.*?)\};" % name, text, re.S).group(1)
    fields, defaults = [], {}
    for m in re.finditer(r"uint8_t\s+(\w+)\s*(?:=\s*(0x[0-9A-Fa-f]+|\d+))?\s*;", body):
        fields.append(m.group(1))
        if m.group(2):
            defaults[m.group(1)] = int(m.group(2), 0)
    return fields, defaults


def cpp_constant(name):
    text = _strip_comments(read(PROTOCOL))
    return int(re.search(r"constexpr\s+\w+\s+%s\s*=\s*(0x[0-9A-Fa-f]+|\d+)" % name, text).group(1), 0)


def enum_dict(enum_class):
    return {m.name: int(m.value) for m in enum_class}


class ProtocolParity(unittest.TestCase):
    def test_enums(self):
        for cpp_name, py_enum in (("Command", z.Command), ("Request", z.Request),
                                  ("StatusEffectType", z.StatusEffectType),
                                  ("StatusActiveInput", z.StatusActiveInput),
                                  ("AmplifierDigitalStatus", z.AmplifierDigitalStatus),
                                  ("TestSpeaker", z.TestSpeaker)):
            self.assertEqual(cpp_enum(cpp_name), enum_dict(py_enum), cpp_name)

    def test_constants(self):
        self.assertEqual(cpp_constant("BAUD_RATE"), z.BAUD_RATE)
        self.assertEqual(cpp_constant("FRAME_START"), z.FRAME_START)
        self.assertEqual(cpp_constant("MAX_VOLUME"), z.MAX_VOLUME)

    def test_frame_layouts(self):
        status_fields, status_defaults = cpp_struct("StatusResponse")
        self.assertEqual(status_fields, list(z.StatusResponse.WIRE_ORDER))
        self.assertEqual(len(status_fields), z.STATUS_SIZE)
        self.assertEqual(cpp_constant("STATUS_RESPONSE_SIZE"), z.STATUS_SIZE)
        self.assertEqual(status_defaults["message_type"], z.STATUS_TYPE)
        self.assertEqual(status_defaults["message_start"], z.FRAME_START)
        self.assertEqual(status_defaults["remaining_length"], z.StatusResponse().remaining_length)
        for struct_name, size_name, size, type_ in (
                ("SetStatusResponse", "SET_STATUS_RESPONSE_SIZE", z.SET_STATUS_SIZE, z.SET_STATUS_TYPE),
                ("TemperatureResponse", "TEMPERATURE_RESPONSE_SIZE", z.TEMPERATURE_SIZE, z.TEMPERATURE_TYPE),
                ("InputGainResponse", "INPUT_GAIN_RESPONSE_SIZE", z.INPUT_GAIN_SIZE, z.INPUT_GAIN_TYPE),
                ("IdleTimeResponse", "IDLE_TIME_RESPONSE_SIZE", z.IDLE_TIME_SIZE, z.IDLE_TIME_TYPE)):
            fields, defaults = cpp_struct(struct_name)
            self.assertEqual(len(fields), size, struct_name)
            self.assertEqual(cpp_constant(size_name), size, struct_name)
            self.assertEqual(defaults["message_type"], type_, struct_name)

    def test_request_frames(self):
        sizes = {z.Request.STATUS: z.STATUS_SIZE, z.Request.TEMPERATURE: z.TEMPERATURE_SIZE,
                 z.Request.INPUT_GAIN: z.INPUT_GAIN_SIZE, z.Request.IDLE_TIME: z.IDLE_TIME_SIZE}
        for request, size in sizes.items():
            self.assertEqual(z._FRAME_FOR_REQUEST[request][1], size)

    def test_options(self):
        text = read(os.path.join(ROOT, "lib", "logitech_z906", "src", "logitech_z906_codec.hpp"))
        for name, py in (("INPUT_OPTIONS", z.INPUT_OPTIONS), ("EFFECT_OPTIONS", z.EFFECT_OPTIONS)):
            body = re.search(r"%s\[\w+\]\s*=\s*\{(.*?)\};" % name, text, re.S).group(1)
            self.assertEqual(tuple(re.findall(r'"([^"]+)"', body)), py, name)


def _compile_helper():
    cxx = shlex.split(os.environ.get("CXX", "c++"))
    if shutil.which(cxx[0]) is None:
        return None
    out = os.path.join(tempfile.mkdtemp(), "parity_helper")
    subprocess.run(cxx + ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-o", out,
                          os.path.join(HERE, "python_parity_helper.cpp")], check=True)
    return subprocess.run([out], check=True, capture_output=True, text=True).stdout.splitlines()


class CodecParity(unittest.TestCase):
    """The value mappings and the effect rule against the C++ code itself."""

    @classmethod
    def setUpClass(cls):
        cls.lines = _compile_helper()
        if cls.lines is None:
            raise unittest.SkipTest("no C++ compiler (set CXX)")

    def rows(self, kind):
        return [line.split()[1:] for line in self.lines if line.split()[0] == kind]

    def test_allowed_effects(self):
        rows = self.rows("allowed")
        self.assertEqual(len(rows), 6 * 256)
        for input_, signal, mask in rows:
            self.assertEqual(z.allowed_effects(z.StatusActiveInput(int(input_)), int(signal)), int(mask),
                             f"input {input_}, signal {signal}")

    def test_coerce_effect(self):
        rows = self.rows("coerce")
        self.assertEqual(len(rows), 16 * 4)
        for mask, wanted, result in rows:
            self.assertEqual(int(z.coerce_effect(int(mask), z.StatusEffectType(int(wanted)))), int(result),
                             f"mask {mask}, wanted {wanted}")

    def test_percent_to_raw(self):
        rows = self.rows("percent")
        self.assertGreater(len(rows), 1000)
        for tenth, raw in rows:
            self.assertEqual(z.percent_to_raw(int(tenth) / 10.0), int(raw), f"{int(tenth) / 10.0} %")

    def test_raw_to_percent(self):
        for raw, percent in self.rows("raw"):
            self.assertAlmostEqual(z.raw_to_percent(int(raw)), float(percent), places=3, msg=raw)

    def test_relative_volume_commands(self):
        for value, relative in self.rows("relative"):
            try:
                command = z.Command(int(value))
            except ValueError:
                continue  # not a command, the C++ range check is only meaningful for commands
            self.assertEqual(z.is_relative_volume_command(command), relative == "1", command.name)

    def test_checksum(self):
        frame = bytearray([0xAA, 0x08, 0x03, 0x01, 0x02, 0x03, 0x00, 0x00])
        z.frame_fill_checksum(frame)
        self.assertEqual(frame[7], int(self.rows("checksum")[0][0]))
        self.assertTrue(z.frame_checksum_ok(frame))


# ---------------------------------------------------------------------------
# Behaviour against a fake amplifier
# ---------------------------------------------------------------------------

def make_frame(frame_type, payload):
    frame = bytearray([z.FRAME_START, frame_type, len(payload)]) + bytearray(payload) + bytearray([0])
    z.frame_fill_checksum(frame)
    return bytes(frame)


class FakeSerial:
    """A serial port with a Z906 behind it: echoes commands, answers requests, takes status writes."""

    def __init__(self):
        self.status = z.StatusResponse(volume_all=10, volume_rear=11, volume_center=12, volume_subwoofer=13,
                                       active_input=z.StatusActiveInput.INPUT_3,
                                       digital_signal_status=z.AmplifierDigitalStatus.DETECTED_20,
                                       input_3_effect=z.StatusEffectType.EFFECT_4_1, version_major=1,
                                       version_minor=2, version_patch=3)
        self.written = []  # every write() call as bytes
        self.rx = bytearray()
        self.echo_commands = True  # False: the amplifier does not answer commands
        self.status_writes = []

    def write(self, data):
        data = bytes(data)
        self.written.append(data)
        if len(data) == 1:
            self._byte(data[0])
        else:
            self.status_writes.append(data)
            assert z.frame_checksum_ok(data), "bad checksum written"
            self.status = z.StatusResponse.from_bytes(data)
            answer = bytearray([z.FRAME_START, z.SET_STATUS_TYPE, 0, 0, 0])  # no length byte in this one
            z.frame_fill_checksum(answer)
            self.rx += answer

    @property
    def in_waiting(self):
        return len(self.rx)

    def read(self, n=1):
        data, self.rx = bytes(self.rx[:n]), self.rx[n:]
        return data

    def _byte(self, value):
        if value == z.Request.STATUS:
            self.rx += self.status.to_bytes()
        elif value == z.Request.TEMPERATURE:
            self.rx += bytes([value]) + make_frame(z.TEMPERATURE_TYPE, [0, 41, 42, 43, 0])
        elif value == z.Request.IDLE_TIME:
            self.rx += bytes([value]) + make_frame(z.IDLE_TIME_TYPE, [0x01, 0x02, 0x03])
        elif value == z.Request.INPUT_GAIN:
            self.rx += bytes([value]) + make_frame(z.INPUT_GAIN_TYPE, [0x00, 0x10, 0x20])
        elif self.echo_commands and value in {c.value for c in z.Command}:
            command = z.Command(value)
            for inp in z.StatusActiveInput:
                if command == z.input_command(inp):
                    self.status.active_input = inp
            for effect in z.StatusEffectType:
                if command == z.effect_command(effect):
                    name = {0: "input_1_effect", 1: "input_2_effect", 2: "input_3_effect", 3: "input_4_effect",
                            4: "input_5_effect", 5: "input_aux_effect"}[self.status.active_input]
                    setattr(self.status, name, effect)
            self.rx.append(value)

    def commands(self):
        return [w[0] for w in self.written if len(w) == 1]


def amp(**options):
    port = FakeSerial()
    return port, z.Z906(port, response_timeout=0.02, **options)


class Frames(unittest.TestCase):
    def test_status_roundtrip_and_checksum(self):
        status = FakeSerial().status
        data = status.to_bytes()
        self.assertEqual(len(data), 24)
        self.assertTrue(z.frame_checksum_ok(data))
        self.assertEqual(data[0], 0xAA)
        self.assertEqual(data[3:7], bytes([10, 11, 12, 13]))  # master, rear, center, subwoofer
        parsed = z.StatusResponse.from_bytes(data)
        self.assertEqual(parsed.volume_rear, 11)
        self.assertEqual(parsed.version_patch, 3)
        self.assertEqual(parsed.input_3_effect, z.StatusEffectType.EFFECT_4_1)
        self.assertEqual(parsed.to_bytes(), data)

    def test_status_wire_order_of_the_effects(self):
        s = z.StatusResponse(input_4_effect=1, input_5_effect=2, input_2_effect=0, input_aux_effect=1,
                             input_1_effect=2, input_3_effect=0)
        self.assertEqual(list(s.to_bytes()[9:15]), [1, 2, 0, 1, 2, 0])  # order 4, 5, 2, AUX, 1, 3
        self.assertEqual(s.effect_for_input(z.StatusActiveInput.INPUT_4), 1)
        self.assertEqual(s.effect_for_input(z.StatusActiveInput.INPUT_AUX), 1)
        self.assertEqual(s.effect_for_input(z.StatusActiveInput.INPUT_1), 2)

    def test_reader_skips_noise_and_other_frames(self):
        reader = z.FrameReader(z.IDLE_TIME_TYPE, z.IDLE_TIME_SIZE)
        frame = make_frame(z.IDLE_TIME_TYPE, [1, 2, 3])
        other = make_frame(z.INPUT_GAIN_TYPE, [1, 2, 3])
        result = None
        for byte in bytes([0x25, 0x00]) + other + frame:
            result = reader.feed(byte)
        self.assertEqual(result, z.FrameReader.COMPLETE)
        self.assertEqual(reader.data, frame)

    def test_reader_bad_checksum(self):
        frame = bytearray(make_frame(z.IDLE_TIME_TYPE, [1, 2, 3]))
        frame[-1] ^= 0x55
        reader = z.FrameReader(z.IDLE_TIME_TYPE, z.IDLE_TIME_SIZE)
        results = [reader.feed(b) for b in frame]
        self.assertEqual(results[-1], z.FrameReader.BAD_CHECKSUM)


class Requests(unittest.TestCase):
    def test_status(self):
        port, a = amp()
        s = a.read_status()
        self.assertEqual((s.volume_all, s.active_input), (10, z.StatusActiveInput.INPUT_3))
        self.assertEqual(port.written, [bytes([0x34])])

    def test_readouts_with_echo(self):
        port, a = amp()
        t = a.read_temperatures()
        self.assertEqual((t.temperature_1, t.temperature_2, t.temperature_3), (41, 42, 43))
        self.assertEqual(a.read_idle_time(), 0x010203)
        self.assertEqual(a.read_input_gain(), 0x001020)

    def test_no_answer(self):
        port, a = amp()
        port._byte = lambda value: None
        with self.assertRaises(z.Z906Error):
            a.read_status()

    def test_bad_checksum_is_an_error(self):
        port, a = amp()
        data = bytearray(port.status.to_bytes())
        data[5] ^= 0x01
        port._byte = lambda value: port.rx.extend(data)
        with self.assertRaises(z.Z906Error):
            a.read_status()


class Commands(unittest.TestCase):
    def test_command_attempts_and_relative_volume_once(self):
        port, a = amp(command_attempts=3)
        port.echo_commands = False
        with self.assertRaises(z.Z906Error):
            a.send_command(z.Command.SET_MUTE_ON)
        self.assertEqual(port.commands(), [z.Command.SET_MUTE_ON] * 3)
        port.written.clear()
        with self.assertRaises(z.Z906Error):
            a.send_command(z.Command.VOLUME_ALL_UP)
        self.assertEqual(port.commands(), [z.Command.VOLUME_ALL_UP])  # a repeat would step twice

    def test_power_sequences(self):
        port, a = amp()
        a.power_on()
        self.assertEqual(port.commands(), [0x34, z.Command.SET_POWER_ON, z.Command.SET_MUTE_OFF])
        port.written.clear()
        a.power_off()
        self.assertEqual(port.commands(), [z.Command.SAVE_SETTINGS, z.Command.SET_POWER_OFF])

    def test_mute_and_step_refresh_the_status(self):
        port, a = amp()
        a.set_muted(True)
        self.assertEqual(port.commands(), [z.Command.SET_MUTE_ON, 0x34])
        self.assertTrue(a.muted)
        port.written.clear()
        a.volume_step(True)
        self.assertEqual(port.commands(), [z.Command.VOLUME_ALL_UP, 0x34])

    def test_select_input(self):
        port, a = amp()
        a.select_input(z.StatusActiveInput.INPUT_4)
        self.assertEqual(port.commands(), [z.Command.SET_INPUT_4, 0x34])
        self.assertEqual(a.status.active_input, z.StatusActiveInput.INPUT_4)

    def test_select_input_saves_and_reapplies(self):
        port, a = amp(save_settings_on_change=True, reapply_effect_on_input_change=True)
        port.status.input_4_effect = z.StatusEffectType.EFFECT_3D
        a.select_input(z.StatusActiveInput.INPUT_4)
        # input, SAVE_SETTINGS, status, then the stored effect of the new input (3D) again
        self.assertEqual(port.commands(), [z.Command.SET_INPUT_4, z.Command.SAVE_SETTINGS, 0x34,
                                           z.Command.SET_EFFECT_3D])

    def test_reapply_follows_the_effect_rule_only_with_a_known_signal(self):
        # 5.1 signal: effects are not accepted, "none" is sent instead of the stored 3D
        port, a = amp(reapply_effect_on_input_change=True, restrict_effects=True)
        port.status.input_4_effect = z.StatusEffectType.EFFECT_3D
        port.status.digital_signal_status = z.AmplifierDigitalStatus.DETECTED_51
        a.select_input(z.StatusActiveInput.INPUT_4)
        self.assertEqual(port.commands()[-1], z.Command.SET_EFFECT_DISABLED)
        # no signal at all (0x00): the stored effect is kept as well, nothing plays and it would be missing
        # when a 2.0 stream starts
        port, a = amp(reapply_effect_on_input_change=True, restrict_effects=True)
        port.status.input_4_effect = z.StatusEffectType.EFFECT_3D
        port.status.digital_signal_status = z.AmplifierDigitalStatus.NOT_APPLICABLE
        a.select_input(z.StatusActiveInput.INPUT_4)
        self.assertEqual(port.commands()[-1], z.Command.SET_EFFECT_3D)
        # unknown signal: the stored effect stays
        port, a = amp(reapply_effect_on_input_change=True, restrict_effects=True)
        port.status.input_4_effect = z.StatusEffectType.EFFECT_3D
        port.status.digital_signal_status = z.AmplifierDigitalStatus.UNKNOWN
        a.select_input(z.StatusActiveInput.INPUT_4)
        self.assertEqual(port.commands()[-1], z.Command.SET_EFFECT_3D)

    def test_select_effect(self):
        port, a = amp(save_settings_on_change=True)
        a.select_effect(z.StatusEffectType.EFFECT_3D)
        self.assertEqual(port.commands(), [0x34, z.Command.SET_EFFECT_3D, z.Command.SAVE_SETTINGS, 0x34])

    def test_effect_restriction(self):
        port, a = amp(restrict_effects=True)
        port.status.digital_signal_status = z.AmplifierDigitalStatus.DETECTED_51
        with self.assertRaises(ValueError):
            a.select_effect(z.StatusEffectType.EFFECT_4_1)
        self.assertNotIn(z.Command.SET_EFFECT_41, port.commands())
        a.select_effect(z.StatusEffectType.EFFECT_NONE)  # allowed
        self.assertIn(z.Command.SET_EFFECT_DISABLED, port.commands())
        # 2.0 signal: 4.1 is accepted
        port, a = amp(restrict_effects=True)
        a.select_effect(z.StatusEffectType.EFFECT_4_1)
        self.assertIn(z.Command.SET_EFFECT_41, port.commands())
        # without the restriction everything goes through
        port, a = amp()
        port.status.digital_signal_status = z.AmplifierDigitalStatus.DETECTED_51
        a.select_effect(z.StatusEffectType.EFFECT_4_1)
        self.assertIn(z.Command.SET_EFFECT_41, port.commands())


class Volume(unittest.TestCase):
    def test_writes_the_whole_status_with_the_new_volume(self):
        port, a = amp()
        before = port.status.to_bytes()
        self.assertTrue(a.set_volume(20))
        self.assertEqual(len(port.status_writes), 1)
        written = port.status_writes[0]
        self.assertEqual(len(written), 24)
        self.assertEqual(written[3], 20)  # master
        self.assertEqual(written[4:7], before[4:7])  # rear, center, subwoofer unchanged
        # only the master volume and the checksum differ
        diff = [i for i in range(24) if written[i] != before[i]]
        self.assertEqual(diff, [3, 23])

    def test_channels(self):
        port, a = amp()
        a.set_volume(5, z.VolumeChannel.REAR)
        a.set_volume(6, z.VolumeChannel.CENTER)
        a.set_volume(7, z.VolumeChannel.SUBWOOFER)
        self.assertEqual(list(port.status.to_bytes()[3:7]), [10, 5, 6, 7])

    def test_mute_byte_comes_from_the_remembered_mute(self):
        port, a = amp()
        port.status.mute_state = 1  # the status byte is not reliable
        a.set_volume(12)
        self.assertEqual(port.status_writes[-1][8], 0)
        a.set_muted(True)
        a.set_volume(13)
        self.assertEqual(port.status_writes[-1][8], 1)

    def test_volume_jump(self):
        port, a = amp(max_volume_jump=9)  # amplifier at 10
        self.assertTrue(a.set_volume(19))  # exactly 9 steps
        port.status.volume_all = 10
        self.assertFalse(a.set_volume(20))  # one more is ignored
        self.assertFalse(a.set_volume(43))
        self.assertEqual(len(port.status_writes), 1)
        self.assertTrue(a.set_volume(1))  # decreasing is never limited
        self.assertEqual(port.status.volume_all, 1)

    def test_volume_jump_does_not_limit_the_channels(self):
        port, a = amp(max_volume_jump=2)
        self.assertTrue(a.set_volume(40, z.VolumeChannel.SUBWOOFER))
        self.assertTrue(a.set_volume(40, z.VolumeChannel.REAR))
        self.assertEqual(port.status.volume_subwoofer, 40)

    def test_no_limit_by_default(self):
        port, a = amp()
        self.assertTrue(a.set_volume(43))

    def test_range(self):
        port, a = amp()
        with self.assertRaises(ValueError):
            a.set_volume(44)
        with self.assertRaises(ValueError):
            a.set_volume(-1)

    def test_percent(self):
        port, a = amp()
        a.set_volume_percent(50)
        self.assertEqual(port.status.volume_all, 22)  # 21.5 rounds up like the C++ code
        a.set_volume_percent(100)
        self.assertEqual(port.status.volume_all, 43)


if __name__ == "__main__":
    unittest.main()
