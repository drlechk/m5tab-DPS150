# Changelog

## 1.3.1

- Open the Tab5 web dashboard in English by default. Choose **DE** for German. Script validation messages follow the selected language.
- Explain why script storage is unavailable and keep the warning visible while editing. Unreadable volumes stay protected.
- [Check script storage over USB](https://drlechk.github.io/m5tab-DPS150/storage.html) without reinstalling. The tool also works with the original v1.3.0 release. It requires a verified local backup and confirmation before resetting unrecognized data.

The factory image replaces saved settings. For an update that keeps Wi-Fi settings, use the four files at the [documented offsets](https://github.com/drlechk/m5tab-DPS150/blob/v1.3.1/README.md#flash-with-esptool).

## 1.3.0

- Write voltage scripts in the local web editor. Preview, edit or duplicate six waveform templates and save six additional profiles on the Tab5. Open **Prog. → My scripts** to run them without a browser.
- Combine ramps, holds and waveforms with finite or continuous repetition. Wait for GPIO edges or levels with debounce and timeout. Signal measured voltage, current or power on digital outputs with optional hysteresis.
- See the [scripting guide](https://github.com/drlechk/m5tab-DPS150/blob/v1.3.0/docs/scripting.md) before connecting GPIO. Start with the load disconnected. Scripts require manual output enable. **Stop** holds the last setpoint and **OFF** requests output shutdown.
- Expand all three web history traces to fill the chart card and adjust the scale margin to the labels.
- Add an English web view, the three-color logo, a startup screen with progress and updated English screenshots.
- Organize firmware, web assets and tests by function. Add script, storage, GPIO and browser simulation coverage.

For a fresh install use the factory image at **0x0**. To keep existing settings, use the four individual binaries at the [documented offsets](https://github.com/drlechk/m5tab-DPS150/blob/v1.3.0/README.md#flash-with-esptool). Verify the SHA-256 checksums before flashing.

## 1.2.0

- Choose **Once** or **Repeat** for every voltage program on the tablet and in the browser. Periodic ramps return to their starting voltage at the cycle boundary.
- Restore the original palette with warm yellow for voltage, turquoise for current and purple for power.
- Publish the combined factory image, all four individual flash binaries and SHA-256 checksums.

Use the factory image at **0x0** for a fresh installation. This replaces the application and stored settings. For an update of this firmware that retains settings, use the four files at the offsets in the README.

## 1.1.0

- Match the DPS-150 channel colors on the tablet and in the browser. Voltage is yellow, current is cyan and power is purple.
- Read each chart against five labeled levels, horizontal grid lines and a vertical line at the right edge. Small signals use milli-units.
- Keep the time labels visible when switching the tablet language.

Flash the combined factory image at **0x0** on the 16 MB Tab5. Verify the SHA-256 checksum first.

## 1.0.1

- Render German umlauts and ß in 20 px tablet labels, including Wi-Fi network names and the empty selection message.
- Clear both regions of a wrapped USB diagnostic buffer when switching to DPS emulation.

Flash the combined factory image at **0x0** on the 16 MB Tab5. Verify the SHA-256 checksum first.

## 1.0.0

First public firmware release for the M5Stack Tab5 and FNIRSI DPS-150.

- Monitor voltage, current and power on the touchscreen or in a browser. Adjust setpoints with sliders or the keypad and manage six presets on the supply.
- Run sine, triangle and square waves, rising and falling ramps, or a ten-step sweep. Each change is checked against the supply's readback.
- Relay the DPS serial protocol between the USB-C computer port and the USB-A power supply. Enable **DPS emulation** on the tablet and select the Tab5 serial port in the PC application. The tablet and browser keep showing readings in read-only mode and label stale data.
- Use English or German on the tablet. English is the default.
- Connect to Wi-Fi by camera QR scan, run a local access point or use both. Includes the ESP32-C6 firmware and an on-device installer.

### Installation

Use the **factory.bin** image at address **0x0** on a 16 MB Tab5. Verify the SHA-256 checksum first. Keep power connected during the first boot while the tablet checks the C6 firmware. Check the output at the power supply before connecting a load.
