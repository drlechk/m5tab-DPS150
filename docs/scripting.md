# Voltage scripts for the Tab5

The Tab5 runs the entire voltage profile locally. The browser edits and previews the script. It can disconnect after the run starts. The script changes the voltage setpoint only. It never switches on the supply or changes its current limit, OVP or OCP.

<img src="screenshots/editor.png" width="370" alt="Web editor showing a three-cycle GPIO ramp"> <img src="screenshots/scripts.png" width="280" alt="The same profile selected under My scripts on Tab5">

## Try a profile without GPIO

1. Open the tablet's web address. English is the default in v1.3.1. Select **DE** for German. Enter the Tab5 web code when prompted.
2. Select **Scripts**. Choose a template and **Duplicate** it. Replace the name and source with your own. The tablet checks the code after each edit. A syntax error points to its line. Saving and previewing never start playback.
3. Save with **Save on Tab5**. You can edit and save with the supply disconnected. Reopen **Prog. → My scripts** on the tablet to select your copy.
4. Check the entire voltage range, starting setpoint, current limit, protection and any GPIO connections. First test without a load. Enable the output manually, then choose **Start program**. In the browser, **Run** starts the current editor contents, including unsaved edits.
5. **Stop** ends playback and leaves the last setpoint. **OFF** requests output shutdown. Check the supply itself. No script runs automatically on boot or USB reconnection.

```text
once
ramp 0.00 3.30 5
hold 3.30 2
ramp 3.30 0.00 5
```

This example takes 12 seconds and finishes at 0 V. The output remains enabled.

## Library

The six template slots T1–T6 contain the existing waveforms as source code. Save changes directly or use **Reset** to recover the factory version. **New** loads the GPIO example into a free custom slot. **Duplicate** copies the current draft. Both require **Save on Tab5** to persist. S1–S6 hold custom scripts. **Delete** frees a custom slot. The six M1–M6 presets on the power supply are separate.

The web **Prog. → Edit as script** action transfers the current quick settings into a draft for the corresponding template. A single waveform with once or unbounded repeat and no GPIO also offers timing and range controls on the tablet. Those adjustments are temporary. Use the web editor to persist changes.

Names accept 1–24 UTF-8 bytes of printable ASCII or German letters ÄÖÜäöüß, without leading or trailing spaces. Scripts allow 1,536 bytes and 32 voltage segments. Comments and blank lines count towards the byte limit. Files live in LittleFS on the existing data partition labelled `spiffs`. An erased partition is initialized on first use. Unreadable non-empty storage is left intact. Keep a separate copy before erasing flash. If a browser reports a stale slot, copy out the draft and reopen the editor to reload the library.

### If script storage is unavailable

Reinstalling the factory image leaves the script partition intact. Even one byte left by an earlier application can prevent first-use formatting when LittleFS cannot open the volume.

With the DPS disconnected, open [Check script storage](https://drlechk.github.io/m5tab-DPS150/storage.html) in desktop Chrome or Edge over USB-C. The read-only check supports the current web installer firmware and the original v1.3.0 release. It restarts the tablet.

- **Empty** — let the tablet restart and check the editor again.
- **LittleFS signature** — keep a backup. Reset is blocked to protect existing scripts.
- **Unrecognized data** — if the error persists, save a verified backup. Only confirm a reset if you can discard the old partition contents. This erases the entire script partition, including any damaged scripts. The firmware and Wi-Fi settings stay intact.

After a reset, reopen Scripts, duplicate a template, save it and check **Prog. → My scripts** after restarting. For missing partitions, flash read failures or mount errors, report the exact message and firmware version. Keep raw backups private.

## Language

Write one lowercase instruction per line. Separate words with spaces or tabs. Use a decimal point, a leading zero for values below one and no unit suffixes. A `#` starts a comment. Arguments in brackets are optional. Place playback and output declarations above the first wait or segment.

| Instruction | Effect |
| --- | --- |
| `once` | Run once, the default for new source without a playback instruction. |
| `repeat` or `repeat N` | Repeat until Stop or run exactly N cycles, 1–999. A cycle contains all voltage segments and waits. |
| `hold V seconds` | Set V and hold it for the specified time. |
| `ramp fromV toV seconds` | Move linearly between the two values in either direction. |
| `sine minV maxV Hz` | Smooth cycle starting at the minimum. |
| `triangle minV maxV Hz` | Linear rise and fall. |
| `square minV maxV Hz` | Low for half a cycle, then high. |
| `rise minV maxV Hz` | Ramp from minimum to maximum. |
| `fall minV maxV Hz` | Ramp from maximum to minimum. |
| `steps minV maxV Hz` | Staircase with ten voltage increments. |
| `wait Gpin event [timeout_s [debounce_ms [pull]]]` | Wait for a digital input before the following voltage segment. |
| `out Gpin metric comparison threshold [hysteresis]` | Drive a digital pin from a measured value throughout playback. |

Setpoints range from 0 to 30.00 V in 0.01 V steps. The connected supply and protection settings may impose lower limits. Hold and ramp times range from 0.20 to 3,600 seconds with up to two decimals. Waveform frequencies range from 0.01 to 0.50 Hz in 0.01 Hz steps. At 0.25 Hz one cycle takes four seconds. The maximum must exceed the minimum.

Each waveform line contributes one cycle. A final sine, triangle or square returns to minimum, a rise or staircase ends at maximum and a fall ends at minimum. Adjacent segments can jump in voltage. Add an explicit hold when a specific plateau is required. The preview samples one cycle and omits trigger delays. The controller schedules by elapsed time and verifies changed setpoints before issuing the next write. USB latency, device response and load settling affect actual timing. Brief transitions can be missed.

## GPIO

Use only free pins on the original M5Stack Tab5. Use 3.3 V logic and a shared reference ground. The red wire on PORT.A is a 5 V supply. Keep 5 V and the DPS output off GPIOs. Disconnect conflicting modules, bus peripherals and external debuggers. Use a suitable interface for loads. GPIO signalling is software controlled and unsuitable as a safety interlock.

| Connector | Accepted GPIO names |
| --- | --- |
| PORT.A, HY2.0-4P | G53 (yellow), G54 (white) |
| Side EXT | G0, G1, G49, G50 |
| Rear M5-Bus | G2, G3, G4, G16, G45, G47, G48, G51 |

See the [M5Stack Tab5 pin map](https://docs.m5stack.com/en/core/Tab5), [connector schematic, page 4](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1132/Tab5_Schematics_PDF.pdf#page=4) and [ESP32-P4 pin restrictions and electrical characteristics](https://documentation.espressif.com/esp32-p4_datasheet_en.pdf). G2–G4 share external JTAG functions. A pin cannot be both an input and an output in a script.

### Trigger inputs

`wait G53 falling 10 30 up` waits up to 10 seconds for a falling edge stable for 30 ms, using the internal pull-up. A button can connect the input to ground. The input is sampled when the wait starts. An already low input needs a new falling edge. Use `low` if the initial level should count.

| Event | Condition |
| --- | --- |
| `rising`, `falling` | Low to high or high to low after arming |
| `change` | Either edge |
| `high`, `low` | Stable level, including the initial state |

The default timeout is 0 for no timeout. The maximum is 3,600 seconds with up to two decimals. A nonzero timeout must exceed the debounce time, which defaults to 20 ms and accepts integers from 0 to 1,000 ms. Pull options are `float` (default), `up` and `down`. An externally driven signal or a pull resistor must define the idle level. Polling typically runs every 2 ms and can be delayed by USB transfers. Short pulses can be missed.

Each wait belongs to the next voltage segment and re-arms every cycle. The first wait holds the existing setpoint. Later waits hold the previous endpoint. A timeout ends the script and leaves that setpoint. USB status checks continue while waiting.

### Measurement outputs

Use up to six unique output pins. Each declaration compares measured `voltage` (V), `current` (A) or `power` (W) with a threshold using `<`, `<=`, `>` or `>=`. Use up to three decimals. The threshold and the release boundary must fit 0–30 V, 0–5 A or 0–150 W. Comparisons use readings rounded to the nearest milli-unit.

```text
once
out G54 current >= 0.500 0.025
out G49 voltage < 2.00 0.05
out G50 power > 1.50
hold 3.30 10
```

G54 goes high at 0.500 A and returns low at or below 0.475 A. G49 goes high below 2.00 V and returns low at or above 2.05 V. G50 follows the comparison directly because the default hysteresis is zero. Outputs are evaluated during waits too. Playback completion, Stop, OFF, timeout, invalid device state, USB loss or a stale full status release the outputs. The firmware drives them low and then configures them as inputs with weak pull-downs. Use an external pull-down if low must persist during reset.

### Combined example

```text
repeat 3
out G54 current >= 0.500 0.025
wait G53 rising 30 20 down
ramp 0.00 3.30 4
hold 3.30 2
ramp 3.30 1.00 2
triangle 1.00 3.30 0.25
ramp 1.00 0.00 2
```

Each rising edge starts a 14-second profile. The three cycles take 42 seconds plus waiting time. If any wait reaches 30 seconds, playback ends.

## Local API

Use `POST /api/scripts` with the same host, control and web-code headers as [the control API](../README.md#local-http-api). Bodies use plain UTF-8 with LF separators. Slots are zero-based, 0–11. The revision comes from the current library response.

| Body | Response |
| --- | --- |
| `list` | Writable flag, storage status and all entries, including source, name and revision |
| `check\nSOURCE` | Duration in ms, cycle count (0 means continuous), waits, outputs, voltage limits and preview points in mV |
| `save,slot,revision\nNAME\nSOURCE` | Updated library after validation and atomic replacement |
| `reset,slot,revision` | Restore a template or delete a custom entry |
| `run,session\nSOURCE` | 202 on acceptance of the submitted source |

Use `GET /api/state` to check `running` and `waitingPin` (−1 when no wait is active). Send `session,4,0` to `POST /api/control` to stop. HTTP 400 indicates invalid input, 403 an access failure and 409 a conflict or unavailable device or storage.
