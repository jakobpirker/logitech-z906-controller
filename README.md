# Logitech Z906 controller

Control a Logitech Z906 5.1 sound system through its serial control port.

## Repository layout

| Path | What it is |
|---|---|
| [`lib/logitech_z906/`](lib/logitech_z906/) | **The library.** A framework independent, non-blocking protocol core plus a blocking Arduino class (`LogitechZ906`). It is a regular Arduino library and the single source of the protocol logic. |
| [`logitech_z906_control_fw/`](logitech_z906_control_fw/) | **Example use of the library in an Arduino sketch**: Zigbee end device (ESP32-C6/H2) that shows up as a dimmable light (brightness = volume, on/off = power). |
| [`components/logitech_z906/`](components/logitech_z906/) + [`esphome/`](esphome/) | **Example use of the library with ESPHome**: component for WiFi and the native Home Assistant API (switches, number, selects), with an optional S/PDIF audio output ([`esphome/packages/`](esphome/packages/)). |
| [`python_interface/`](python_interface/) | A blocking Python class for the amplifier on a PC, through a serial port (for example the Arduino sketch [`serial_bridge.ino`](python_interface/serial_bridge.ino) next to it, a USB <-> serial passthrough that is also handy for reverse engineering the protocol). Same names, command codes, frames, effect rule and volume jump limit as the library; the tests compare it with the C++ code. Not ported: the per-input settings, the auto effect and the power pin. |
| [`tests/`](tests/) | Host tests (no hardware needed). |

The library does not depend on its users. Sketch and ESPHome component are adapters that connect the core to a serial port and a GPIO.

## The library

All files are in [`lib/logitech_z906/src/`](lib/logitech_z906/src/), namespace `z906lib`:

| File | Content |
|---|---|
| `logitech_z906_protocol.hpp` | Commands, request codes and the packed frame structs. |
| `logitech_z906_codec.hpp` | Checksum, response frame reader, value mappings (volume, inputs, effects). |
| `logitech_z906_port.hpp` | `Port`: what the core needs from the outside (write, read a byte, clock, power pin, optional log and trace hooks). |
| `logitech_z906_core.hpp` | `Controller`: the **non-blocking** state machine. Serial transactions are queued as small steps and processed by `loop()`. No heap, no Arduino or ESPHome code. |
| `logitech_z906_blocking.hpp` | `BlockingClient`: blocking facade with the method names of the original Arduino class. Framework independent. |
| `logitech_z906.hpp` | Arduino adapter: class `LogitechZ906` (the only file that includes `Arduino.h`). Public methods are serialized with a mutex. |

What the core does, once, for every user:
- Power-on: power pin high, optional boot delay, ask for the status **at most twice** (the amplifier's watchdog trips if it is asked more often), then `SET_POWER_ON` and `SET_MUTE_OFF`. If the amplifier does not answer, the power pin is switched off again.
- Absolute volume: read the status, change `volume_all`, write the whole frame back. Writes are coalesced (only the latest value is sent) and the status is refreshed right before the write. A cached status older than `status_max_age_ms` is never written back, so settings changed with the remote are not reverted.
- Echo acknowledgement of commands, response frame synchronization, checksums, retries. Relative volume commands are never repeated (a lost echo would step the volume twice).
- Bytes left over from an earlier timed-out transaction are dropped before every transmission.

`Config` (all adapters can tune it, the defaults reproduce the original Arduino behaviour):

| Field | Default | Description |
|---|---|---|
| `response_timeout_ms` | 1000 | Time to wait for the answer of one transaction. |
| `command_attempts` | 1 | Attempts for commands and status writes. |
| `boot_delay_ms` | 0 | Wait between switching the power pin and the first request. |
| `status_max_age_ms` | 5000 | Maximum age of the cached status for a write. |
| `max_poll_failures` | 3 | Failed status requests in a row until the amplifier counts as not responding. |
| `power_on_input`, `power_on_effect` | -1 | Input / effect to select after power-on, -1 = leave alone. |
| `refresh_after_power_on` | false | Read the status once more after the power-on commands. |
| `auto_effect` | false | Effect "none" for a 5.1 digital signal, 4.1 otherwise (default for inputs without a setting of their own, see `per_input_settings`). |
| `per_input_settings` | false | Remember the master volume and the auto effect setting per input, restore them when the input changes (also with the remote) and after power-on. The adapter persists the profiles (`set_profile_callback()`, `set_profiles()`). |
| `restrict_effects` | false | Only accept the effects the active input accepts, see "Which effects an input accepts" below. |
| `max_volume_jump` | 0 | Largest increase (in steps, 0 to 43) of the master volume that `set_volume()` accepts, measured from the volume the core knows (the write that is still pending, otherwise the last status). A bigger jump upwards is **ignored**: the call returns 0 and nothing is written. Decreasing, the relative steps, the channel levels, the volume restored per input and changes made at the amplifier are not limited. 0 = no limit. |
| `save_settings_on_change` | false | Send `SAVE_SETTINGS` after selecting an input or an effect, so the amplifier keeps it even if it loses power without the power-off sequence. |
| `reapply_effect_on_power_on` | false | After power-on send the stored effect of the active input again (see below). Ignored if `power_on_effect` is set. |
| `reapply_effect_on_input_change` | false | After `select_input()` send the stored effect of the new input again. |

### Differences to the previous Arduino class

The Arduino class keeps its public interface, so existing sketches build unchanged. Behaviour changed in these places:

1. Stale bytes in the receive buffer are dropped before every transmission (a late echo can no longer answer a later request).
2. One time limit per transaction instead of 1000 ms for the start byte plus 1000 ms per remaining byte. Identical when the amplifier answers.
3. Frames of an unexpected type and junk bytes are skipped instead of failing the request.
4. `getMuteState()` follows acknowledged mute commands (also the `SET_MUTE_OFF` of the power-on sequence) and is reset by power-off. It used to be a local flag that stayed stale across power cycles. The mute byte of the status frame is **not** used: on real hardware it does not follow mute commands (it stays 0 while the amplifier is muted over the serial port). Mute changes made with the remote are therefore not seen.
5. `setTimeout()` is no longer called on the serial port, and `SERIAL_CONFIG`, `SERIAL_TIME_OUT`, `BAUD_RATE` are no longer global names (`z906lib::BAUD_RATE`).
6. The debug output of `print_serial_communication` keeps its format, but is produced from the trace hook.
7. All public methods are protected by a mutex.

The protocol type names (`StatusResponse`, `Command`, `Request`, `TestSpeaker`, ...) are still available globally for sketches. Define `LOGITECH_Z906_NO_GLOBAL_USING` before including `logitech_z906.hpp` to keep them in `z906lib`.

## Arduino

The library has to be installed once:

- Arduino IDE: copy or link the folder `lib/logitech_z906` to `<sketchbook>/libraries/logitech_z906` (the folder name must be `logitech_z906`), or use "Add .ZIP Library" with a zip of that folder.
- arduino-cli, without installing: `arduino-cli compile --library lib/logitech_z906 -b esp32:esp32:esp32c6 logitech_z906_control_fw`

Do not additionally copy the library files into the sketch folder (a local copy would shadow the library).

These installation steps and the library discovery of the Arduino tools have **not been tried** yet (the host tests compile the sketch with stubs). If the tools do not find `logitech_z906.hpp`, rename `lib/logitech_z906/src/logitech_z906.hpp` to `logitech_z906.h` and adapt the include in the sketch and in `library.properties`.

The example sketch [`logitech_z906_control_fw/`](logitech_z906_control_fw/) needs an ESP32-C6/H2 board package with Zigbee support. In the Arduino IDE select Tools -> Zigbee Mode: `Zigbee ED` and Partition Scheme: `Zigbee 4MB with SPIFFS`. It waits for an open serial monitor in `setup()` (`while (!Serial);`). `logitech_z906_control_fw.ino.mdns` is an old WiFi variant that does not match the current class interface.

Minimal use:

```cpp
#include "logitech_z906.hpp"

void setPowerPin(bool on) { digitalWrite(6, on ? HIGH : LOW); }
LogitechZ906 z906(Serial1, setPowerPin);

void setup() {
  z906.setPowerState(true);
  z906.sendCommand(Command::SET_INPUT_3);
}
```

## ESPHome

### Entities in Home Assistant

All entities belong to one device (the ESP). In the YAML they have short names (`Power`, `Volume`, ...). Where Home Assistant shows an entity on its own it puts the name of the device in front: with `friendly_name: "Z906"` as in the example they are called "Z906 Power", "Z906 Volume" and so on, and on the device page just by their short names. How exactly the displayed name is put together depends on the Home Assistant version (newer ones build it from the area, device and entity parts); the entity IDs stay the same. Renaming entities later creates new entities in Home Assistant (the old ones become unavailable and can be deleted).

- **Switch** `Power`: turns the amplifier on or off. It shows the real state: it turns on when the power-on sequence has completed and the amplifier is out of standby, and it stays off if the amplifier does not answer.
- **Switch** `Mute`: shows the last mute command that was acknowledged.
- **Number** `Volume`: the steps of the amplifier, 0 to 43. Home Assistant shows it as a slider (`mode: box` gives an input field instead).
- **Select** `Input`: `1`, `2`, `3`, `4`, `5`, `AUX`.
- **Select** `Effect`: `3D`, `4.1`, `2.1`, `None` (applies to the currently active input).

Every entity is optional, list only what you want in your YAML (see the example).

#### Advanced entities (hidden from the dashboards)

These carry an entity category, so Home Assistant keeps them out of the automatically generated dashboards. They only show up on the device page, in the "Configuration" and "Diagnostic" sections:

| Entity | Category | Content |
|---|---|---|
| `auto_effect` (switch) | Configuration | Turns the automatic effect on and off: effect `None` while the amplifier receives a 5.1 digital signal (a film is decoded normally), `4.1` otherwise (stereo sources such as music apps use all speakers). It is a setting of the **active input**: the switch follows the input, the value of every input is remembered (see "Settings per input"). Off until you turn it on. Checked with every status (2 s), it only sends a command if the effect differs. Cannot be changed while the amplifier is off. |
| `volume_percent` (number, 0 to 100 %) | Configuration | The master volume in percent (100 % is step 43), for external controllers that need a percentage. A value above 100 % is 100 %. Like `Volume` it is subject to `max_volume_jump`. |
| `rear_volume`, `center_volume`, `subwoofer_volume` (numbers, 0 to 43) | Configuration | Level of the single channels. Written the same way as the master volume (the whole status frame is written back). |
| `temperature_1`, `temperature_2`, `temperature_3` (sensors, °C) | Diagnostic | The three temperatures of the amplifier. |
| `idle_time` (sensor, s) | Diagnostic | Time the amplifier has been idle. |
| `input_gain` (sensor) | Diagnostic | Input gain as the amplifier reports it, the unit is not known. |
| `digital_signal` (text sensor) | Diagnostic | Detected digital signal: `5.1`, `2.0`, `none` or `unknown`. |
| `firmware_version` (text sensor) | Diagnostic | Firmware version of the amplifier, e.g. `1.5.4`. |
| `auto_standby` (binary sensor) | Diagnostic | On while the automatic standby is enabled. Read only, the protocol knows no command to change it. |

If you want an entity to disappear completely, add `disabled_by_default: true` to it in the YAML. Home Assistant then keeps it disabled until you enable it under Settings -> Entities. The three temperatures, the idle time and the input gain are not part of the status frame: the component asks for them right after power-on and then every `readout_interval`, and only if one of these entities is configured. The channel levels and the readouts have only been tried briefly on a real amplifier.

There is deliberately no `media_player`: ESPHome's media player cannot carry a source list or the current source (its API only has state, volume, mute and media commands), so the input would need a separate select anyway. If you want one media player card in Home Assistant, the "Universal Media Player" integration can combine these entities (not tried here). The optional S/PDIF output below adds a media player for audio playback, which is unrelated to the amplifier's inputs.

While the amplifier is off, mute, volume, input and effect commands are ignored and the entities show the last known values.

Mute is tracked from the commands the component sent, because the amplifier does not report its mute state. If you mute with the remote, the `Mute` switch does not follow.

### Usage

1. Copy [`esphome/secrets.example.yaml`](esphome/secrets.example.yaml) to `esphome/secrets.yaml` and fill in your WiFi credentials and an API key (`openssl rand -base64 32`). The key encrypts the connection to Home Assistant **and** the updates over WiFi, there is no separate OTA password.
2. Adapt the board, the UART pins and `power_pin` in [`esphome/z906.example.yaml`](esphome/z906.example.yaml) to your wiring. The example is written for an ESP32-S3 (DevKitC-1, N16R8 module): TX `GPIO7`, RX `GPIO15`, power pin `GPIO42`. The component itself does not depend on the chip.
3. `esphome run esphome/z906.example.yaml` (first flash via USB, later updates over the air).
4. The device shows up in Home Assistant under Settings -> Devices & services (ESPHome). Home Assistant asks for the API key once.

### Optional S/PDIF output

The example ends with a commented `packages:` block. Remove the `#` and the device also plays audio to an optical input of the amplifier, over an optical transmitter jack (tested with an OTJ-8 / FCR684208T) wired to the S/PDIF data pin:

```yaml
packages:
  spdif_output: !include
    file: packages/spdif-output.yaml
    vars:
      pin: GPIO41 # data line to the optical transmitter
      input: "3" # optical input of the amplifier the transmitter is wired to: "3" or "4"
      # power_off_after: 5min # optional: switch the amplifier off this long after the playback stopped (0s = never)
```

- It needs an **ESP32-S3 with Octal PSRAM** (for example the N16R8 module) and the file [`esphome/packages/spdif-output.yaml`](esphome/packages/spdif-output.yaml) next to the example. `pin` and `input` are the only values to set. Only `"3"` and `"4"` are optical inputs of the Z906, ESPHome does not check the value.
- The package adds a **media player** (`Player`, shown as "Z906 Player" with the example's device name) that Home Assistant can send audio to. It has nothing to do with the amplifier's inputs, see the note on the media player above. Starting playback switches the amplifier on (if it is off) and selects `input` (only if another input is active, so a track change does not store the setting in the amplifier again).
- **Switching off:** when the player pauses or goes idle, a timer starts (`power_off_after`, default 5 minutes, `0s` = never). When it runs out the amplifier is switched off, but only if nothing is playing or announced and the optical input `input` is still the active one, so a source you switched to meanwhile is left alone. Starting the playback again before that cancels the timer. The timer also starts if the amplifier is on at that input without anything playing.
- **Another input chosen meanwhile:** if the active input is changed while the player is playing (remote, Home Assistant, an automation that prefers another source), the player is **paused**. The music does not keep running unheard, and the next track does not pull the input back. Starting the playback again takes the input over again. While the device itself takes over (power-on and selecting `input`) input changes are ignored, because the amplifier first restores its stored input after switching on.
- **Volume:** the volume of the media player is the volume of the amplifier (`volume_percent`, so 100 % is step 43). The player itself does not attenuate the audio, the amplifier does. Setting the player's volume (Home Assistant or anything that controls the player) sets the amplifier, and a change at the amplifier (remote, Home Assistant) moves the player's volume, so both always show the same value. The amplifier ignores volume commands while it is off: the next start of playback applies the player's volume. The amplifier has 43 steps, so a value coming back can differ by a rounding step (about 2 %). A jump upwards that is bigger than `max_volume_jump` (for example a controller that sends 100 % right after connecting) is ignored: the amplifier stays where it is and the player's volume goes back to the real value. This needs the `volume_percent` entity in the configuration (the example has it).
- Transmitter pins (FCR684208T, seen from the front, legs pointing down: 3 - 2 - 1): 1 GND, 2 Vcc to 3V3, 3 Vin to `pin`. `GPIO5` and `GPIO6` are driven by the I2S driver although a S/PDIF output only needs the data pin, **leave them unconnected**.
- Tried on one setup: an ESP32-S3 (N16R8 module) with an OTJ-8 / FCR684208T transmitter on an optical input of the amplifier, playing audio from a media player in Home Assistant. The amplifier's digital inputs behave differently from the analog ones (effects, see above).

To use the component from your own configuration, point `external_components` to the local `components/` folder (see the example) or to the git repository:

```yaml
external_components:
  - source: github://<user>/logitech-z906-controller
    components: [logitech_z906]
```

The UART must be configured exactly as below, the component refuses other settings:

```yaml
uart:
  tx_pin: GPIOx
  rx_pin: GPIOy
  baud_rate: 57600
  data_bits: 8
  parity: ODD
  stop_bits: 1
```

### Options of the `logitech_z906` hub

| Option | Default | Description |
|---|---|---|
| `uart_id` | | The UART bus (see above). |
| `power_pin` | required | GPIO that is set high to power the amplifier's control side on (`POWER_PIN` in the Arduino sketch). Supports `inverted`. |
| `update_interval` | `2s` | How often the status (volume, input, effect, standby) is polled. Changes made with the remote show up in Home Assistant within this time. |
| `boot_delay` | `800ms` | Wait after switching the power pin before the first request. |
| `default_input` | unset | Input to select after power-on (`"1"`-`"5"`, `AUX`). |
| `default_effect` | unset | Effect to select after power-on (`"3D"`, `"4.1"`, `"2.1"`, `None`). Quote `"4.1"`, YAML would read it as a number. |
| `auto_effect` | `false` | Default of the `Auto Effect` switch for inputs that have no value of their own. |
| `max_volume_jump` | `0` | Largest increase of the master volume in steps (0 to 43) that a single change from outside (`Volume`, `Volume Percent`, a media player) may cause. A bigger jump upwards is ignored and the entity shows the real volume again; decreasing, the relative steps, the volume restored per input, the channel levels and changes at the amplifier (remote) are not limited. 0 = no limit. |
| `per_input_settings` | `true` | Remember the master volume and the auto effect per input and restore them when the input changes. See below. |
| `restrict_effects` | `true` | Only accept the effects the active input accepts. See below. |
| `readout_interval` | `60s` | How often temperatures, idle time and input gain are read (only if one of these entities is configured). |
| `save_settings_on_change` | `true` | Send `SAVE_SETTINGS` after selecting an input or an effect. Without it the amplifier only stores the settings when the power-off sequence runs (Z906 Power off in Home Assistant); a change made before an ESP restart or a power loss is lost. |
| `reapply_effect_on_power_on` | `true` | After power-on send the stored effect of the active input to the amplifier again. See below. |
| `reapply_effect_on_input_change` | `true` | After selecting an input in Home Assistant send the stored effect of the new input to the amplifier again. See below. Changing the input with the remote is not covered. |

The component sets `command_attempts: 2` and `refresh_after_power_on` for the core.

#### Settings per input

With `per_input_settings` (default) every input has its own master volume and its own `Auto Effect` setting, and they are restored when you switch inputs. The effect needs nothing of this: the amplifier already stores one effect per input.

- **Volume:** The amplifier has a single volume. The component remembers the volume you last used on every input. When the input changes (in Home Assistant, or with the remote, which is noticed with the next status, so up to 2 s later) the volume of the new input is set. An input without a stored volume takes over the current one. A volume you set on an input (in Home Assistant or with the remote) is learned for that input with the next status.
- **After power-on** the volume of the active input is set.
- **Auto Effect** follows the active input like `Effect` does, and every input has its own value.
  The digital signal (5.1 or not) only counts on the digital inputs 3 to 5. On the analog inputs the status field is not reliable, so `Auto Effect` there always means `4.1`.
- The settings are kept in the flash of the ESP and survive restarts. ESPHome writes the flash with a delay, so a change made just before the power is cut can be lost.
- Switching to an input restores a volume you set there, which can be louder than the one before. Switch it off with `per_input_settings: false`. In automations select the input first and set the volume afterwards, otherwise the restore overwrites it.
- The previous global state of the `Auto Effect` switch is not taken over.

#### Which effects an input accepts

With `restrict_effects` (default) only the effects the active input accepts can be selected. A refused effect is ignored and the `Effect` select shows what the amplifier really uses again. Home Assistant gets the list of options of a select once when it connects, so the list cannot change from input to input: all four effects stay in the list, and a refused one jumps back.

The rule:

| Input | Accepts |
|---|---|
| 1, 2, AUX | all effects (nothing is documented against them) |
| 3, 4, 5 (digital) | **5.1 signal:** only `None`. **2.0 signal:** `3D`, `2.1`, `4.1` (effects are mandatory). **`unknown`** (what the amplifier reports while nothing usable arrives, for example in a pause or with a silent stream): all effects, so one can be chosen in advance. **Not applicable and values that are not known:** only `None` |

The effects that are sent again after power-on or an input change follow the rule only while the digital signal is known (5.1 or 2.0). Without a signal the stored effect is sent unchanged: nothing plays then, and replacing it by `None` would leave a 2.0 stream (where effects are mandatory) without an effect when it starts. The auto effect does not use the rule either: `None` with a 5.1 signal, `4.1` otherwise, also without a signal (like the example sketch), so a stream that starts after a pause begins with the effect. A configured `default_effect` is not checked.

**This description may be incomplete.** Which effects an input accepts is not documented as a table, and effects that do not fit the selected input have not been tested. The rule for the inputs 3 to 5 is derived from how the console behaves (decode light, effect follows the decode state). `python_interface/python_interface.py` of this repository uses the same rule as the library (the tests compare them). The amplifier itself accepted 4.1 on input 3 without a signal when it was tried. Switch the rule off with `restrict_effects: false` if it gets in your way. The digital signal field of the status is not reliable on the analog inputs (it kept showing "unknown" after a change from a digital input), which is why only the inputs 3 to 5 use it.

#### Effect after power-on and after an input change

The amplifier stores an effect per input and reports it in its status. The effect it actually applies right after power-up can differ from that stored value (observed: the status said 4.1 for an input while 2.1 was in use; selecting another effect and 4.1 again fixed it). The same happens after switching the input (status and the `Effect` select showed 4.1 for the new input while the sound was 2.1, with fewer speakers active). With `reapply_effect_on_power_on` the component reads the status after the power-on commands, with `reapply_effect_on_input_change` the status after an input selection, and sends the stored effect of the active input again. A configured `default_effect` takes precedence at power-on.

The amplifier only keeps settings it was told to save. `save_settings_on_change` sends `SAVE_SETTINGS` after an input or effect change (rare events). It is not sent after volume or mute changes. How often the amplifier's memory may be written is not documented here; if you are worried, switch the option off and turn the amplifier off with the `Power` switch, which saves as before.

### How the component uses the library

[`components/logitech_z906/logitech_z906.cpp`](components/logitech_z906/logitech_z906.cpp) only connects the core to ESPHome: the UART is the `Port`, `loop()` runs the core, `update()` polls the status, and the ESPHome log shows the core's messages. The entity classes (`z906_switch`, `z906_number`, `z906_select`) are thin wrappers that call the hub and publish its state when it changes. With `logger: level: VERBOSE` every transmitted and received frame is logged.

ESPHome copies only `components/<name>/`, so the framework independent headers of the library are linked in with **per-file symlinks** (`logitech_z906_{protocol,codec,port,core}.hpp -> ../../lib/logitech_z906/src/`). If your checkout does not support symlinks (e.g. Windows without developer mode), or if you copy `components/` somewhere else (e.g. into the Home Assistant ESPHome add-on), replace the links with copies of the files. `tests/check_links.sh` verifies the links in the repository.

### Wiring

The amplifier's control port is a **DE-15 connector** on the amplifier (the subwoofer), where the console is plugged in. Its serial signals are 3.3 V TTL (57600 baud, 8 data bits, odd parity, 1 stop bit), so an ESP32 (a 3.3 V part, **not** 5 V tolerant) is connected directly. If your amplifier behaves differently, **measure the voltage on the amplifier's TX line before connecting it** and use a level shifter.

The wiring below was developed with an ESP32-C6 and moved unchanged to the ESP32-S3, only the GPIO numbers are different.

**Pin numbering.** The pin numbers in the table below are those of the DE-15 connector **on the amplifier** (the subwoofer), as in this picture (row 1 is pins 1 to 5, row 2 is 6 to 10, row 3 is 11 to 15):

![Pin numbering of the DE-15 connector on the amplifier](docs/de15-connector-amplifier.svg)


![Wiring of the ESP32-S3 to the Z906 console: UART, power transistor circuit and the optional S/PDIF transmitter](docs/esp32-s3-wiring.svg)

| Signal | ESP32-S3 (this example) | DE-15 pin on the amplifier |
|---|---|---|
| UART RX (amplifier to ESP) | `GPIO15` | 12 (console TX) |
| UART TX (ESP to amplifier) | `GPIO7` | 13 (console RX) |
| GND | `GND` | 6 |
| Console Enable (power) | `GPIO42` through the transistor circuit below | 15 (Console Enable, collector of the NPN transistor) |
| 3V3 of the console | not used | 11 |

- **Power the ESP over its own USB port.** Taking 3V3 from console pin 11 did **not** work with WiFi here.
- If TX and RX are the wrong way round the amplifier does not answer.

```
  ESP32-S3                                    Z906 console (DE-15)
  --------                                    --------------------
  GPIO15 (UART RX)  <------------------------ pin 12  (console TX)
  GPIO7  (UART TX)  ------------------------> pin 13  (console RX)
  GND               -------------------------- pin 6   (GND)
  GPIO42 (power)    --> [transistor circuit] --> pin 15 (Console Enable, collector of the NPN)
                                              pin 11  (3V3 of the console, not connected)
```

**Power circuit.** Console pin 15 is called **"Console Enable"**: it has to be connected to GND, the amplifier does not work without a console (no voltage and no circuit are documented for it, and the value was not measured here). The ESP does not drive pin 15 directly, it switches an NPN transistor whose collector is pin 15: GPIO high turns the transistor on and pulls pin 15 to GND, GPIO low releases it. The circuit has a 10 k resistor to 3V3 and a 1 k resistor to the GPIO (`GPIO42`). The component sets the power pin **high** to switch the amplifier's control side on (`power_pin` in the YAML, `inverted: true` for the opposite polarity). The diagram above shows the usual open-collector arrangement (base to the 1 k resistor, emitter to GND, collector to pin 15 with the 10 k pull-up to 3V3): check base, emitter and collector against your own build before you change anything.

**Optional S/PDIF transmitter** (see [Optional S/PDIF output](#optional-spdif-output)): `GPIO41` to pin 3 (Vin) of the optical transmitter, its pin 2 (Vcc) to `3V3`, pin 1 to `GND`. `GPIO5` and `GPIO6` are driven by the I2S driver and stay unconnected.

| ESP32-S3 pin | Used for |
|---|---|
| `GPIO7`, `GPIO15` | UART to the console (TX, RX) |
| `GPIO42` | power switch (transistor circuit) |
| `GPIO41` | S/PDIF data (optional) |
| `GPIO5`, `GPIO6` | I2S clocks of the S/PDIF output, unconnected (optional) |
| `GPIO0`, `3`, `45`, `46` | strapping pins, do not use |
| `GPIO19`, `20` | native USB (flashing, and the log in this example) |
| `GPIO26` to `37` | flash and Octal PSRAM of an N16R8 module |
| `GPIO43`, `44` | UART0 pins, free in this example: the log goes over the native USB port. Keep them free if you set `logger: hardware_uart: UART0`. |

### First start on real hardware

The ESPHome component has been run against a real amplifier (first on an ESP32-C6, now on an ESP32-S3): power, volume, mute, input, effect and the settings per input work. The changed Arduino adapter has not been run against a real amplifier yet. Set `logger: level: VERBOSE` and check on the first power-on that

1. the log shows `34` (status request) **at most twice** before the first `11` (`SET_POWER_ON`),
2. the amplifier answers the commands (`RX:` lines echo the command byte),
3. volume, input and effect changes reach the amplifier and come back with the next status poll, and mute is acknowledged with the echo of the command byte (`38` / `39`).

If the amplifier needs longer to start, raise `boot_delay`.

## Tests

The tests need no hardware, only a C++20 compiler:

```sh
tests/run_tests.sh           # uses `c++`; override with CXX=...
```

| Test | What it checks |
|---|---|
| `test_codec` | Checksum, frame reader, value mappings, frame specs. |
| `test_core` | The core against a simulated amplifier ([`fake_amp.hpp`](tests/fake_amp.hpp)) and a fake clock: power-on sequence, never more than two probes, abort on silence, volume coalescing, stale-status guard, retries, junk bytes, clock wrap, queue overflow, tracing, raw requests, state callbacks. |
| `test_blocking` | Semantics of the blocking facade. |
| `test_arduino_api` | The Arduino class with the calls of the example sketch, on a host stub of the Arduino core. Was first run against the original class, then unchanged against the new one. |
| `test_esphome_glue` | The real ESPHome glue (hub, power and mute switches, volume number) on the host, with stubs for the ESPHome core and a UART that, like ESPHome's, treats reading without data as an error. Guards against reading from an empty UART. |
| `check_sketch.sh` | The **unmodified** example sketch compiles against the library (stubs for Zigbee, NeoPixel, Ticker). |
| `check_links.sh` | The ESPHome symlinks resolve to the library. |
| `test_headers_compile` | The framework independent headers compile with `-std=c++17 -fno-exceptions -fno-rtti -pedantic`. |

Firmware compile check: `esphome compile esphome/z906.example.yaml`. The component was developed against ESPHome 2026.11.0; ESPHome's entity APIs change between releases.

## License

[MIT](LICENSE), Copyright (c) 2026 Jakob Pirker.
