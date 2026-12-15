# DPS 150 for M5Stack Tab5

Control a [FNIRSI DPS-150](https://www.fnirsi.com/products/dps-150) from a Tab5 touchscreen, a browser or a PC serial application. The tablet connects to the power supply over USB-A and serves the web interface locally. No Internet connection is required to use it.

[Install from your browser](https://drlechk.github.io/m5tab-DPS150/) · [Illustrated user guide](https://drlechk.github.io/m5tab-DPS150/#guide) · [Download firmware](https://github.com/drlechk/m5tab-DPS150/releases/latest) · [Script guide](docs/scripting.md) · [Changelog](CHANGELOG.md) · [Web preview](docs/screenshots/web.png) · [Mobile preview](docs/screenshots/mobile.png)

<img src="docs/screenshots/tablet.png" width="300" alt="Tab5 dashboard with simulated voltage, current and power traces"> <img src="docs/screenshots/program.png" width="300" alt="Voltage program with a linear ramp">

<a href="https://buymeacoffee.com/drlechk"><img src="installer/buy-me-a-coffee.png" width="180" alt="Buy me a coffee"></a>

## Getting started

1. Use a Tab5 with 16 MB flash. Switch off the supply output, disconnect the DPS from USB-A and connect the Tab5 to the computer with a USB-C data cable. Open the **[web installer](https://drlechk.github.io/m5tab-DPS150/)** in desktop Chrome or Edge, choose **Install firmware**, confirm the fresh installation and select the Espressif USB Serial/JTAG port. A fresh install replaces the application and saved settings. To preserve settings or use a different browser, see [Flash with esptool](#flash-with-esptool).
2. Keep the tablet powered during the first boot. It checks the ESP32-C6 Wi-Fi firmware and may update it and restart.
3. Power the DPS separately. Connect the **Micro-USB data port** on the DPS to the **USB-A host** on the Tab5 with a data cable. The USB-C input on the DPS supplies power. Leave the load disconnected for initial testing.
4. Tap the USB icon next to Wi-Fi to check the model, firmware and packet counters. Compare the readings, limits and output state with the power supply before connecting a load.
5. The tablet starts in English. Use **Settings → Deutsch** or **English** to change languages. The selection survives restarts. [German Wi-Fi example](docs/screenshots/wifi-german.png). The browser also starts in English. Select **DE** or open `/?lang=de` for German.

**Check the output on the DPS itself before disconnecting cables.** Boot, USB release and reconnection do not send an output switching command. The last output state and setpoints can remain active after a disconnect.

## Flash with esptool

Use a USB-C data cable, close the serial monitor and turn off DPS emulation. Stop any running program and check the output on the DPS before rebooting the tablet. Disconnect the DPS from USB-A for installation. Install [esptool 5](https://docs.espressif.com/projects/esptool/en/latest/esp32p4/esptool/basic-commands.html) in a Python environment. In these examples replace PORT with the Tab5 serial port, such as `COM5`, `/dev/ttyACM0` or `/dev/cu.usbmodem…`.

For a **fresh install**, download the versioned factory image and SHA256SUMS from the same GitHub release. Compare its SHA-256 with that file using <code>shasum -a 256 IMAGE</code> (macOS), <code>sha256sum IMAGE</code> (Linux) or <code>Get-FileHash IMAGE -Algorithm SHA256</code> (PowerShell). Replace the filename for other versions. This combined image overwrites settings including Wi-Fi credentials.

```sh
python -m pip install "esptool>=5,<6"
python -m esptool --chip esp32p4 --port PORT flash-id
python -m esptool --chip esp32p4 --port PORT write-flash 0x0 DPS-150-Tab5-1.3.1.factory.bin
```

For an **update** of a Tab5 already using this project's partition layout, download the four individual binaries from one release. Verify them against SHA256SUMS (PARTS.SHA256 on older releases). The following command leaves the settings partition at 0x9000 intact.

```sh
python -m esptool --chip esp32p4 --port PORT write-flash 0x2000 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

Use one method per installation. Wait for write verification and reset. If automatic connection fails, enter download mode following the [Tab5 instructions](https://docs.m5stack.com/en/core/Tab5) and retry with the port that appears.

## Touchscreen and browser

- Tap the voltage or current setpoint. Drag the slider, enter digits or use the fine adjustment buttons. Only **Set** sends the value. With the output on, a change takes effect immediately.
- **ON** requires confirmation of both setpoints. **OFF** interrupts a running program and requests output shutdown. Check the readback. OVP and OCP are protective trip thresholds, separate from the operating setpoints.
- The supply automatically regulates voltage (CV) until the load demands more than the current limit. In CC it reduces voltage to limit current. Set both limits to suit the load. The status shows the reported mode. The known protocol exposes register `0xDD` as a status value. There is no verified command for forcing CV or CC.
- Choose a 5, 15, 30 or 60 second history. Pause freezes the chart while sampling continues. Yellow shows voltage, cyan shows current and purple shows power. Each chart has five scale marks from zero to the upper bound. The upper bound includes headroom above the measured peak. Small ranges use mV, mA or mW. The right edge marks the latest time. The rate in Hz counts received measurement packets, including unsolicited samples.
- **Memory** manages M1–M6 on the DPS. Select a slot, edit both values or copy the active setpoints. Save overwrites that slot. Recall applies the stored pair with the output off. Both operations require the output off. Current is written and verified before voltage. Check both values if interrupted.
- **Settings → Release USB** ends the tablet session. **Connect USB** starts a new session.

## Voltage programs

Select **Prog.** and choose a waveform and **Once** or **Repeat**. The first three shapes default to Repeat and the other three to Once. Set the minimum and maximum voltage and the frequency (0.01–0.50 Hz) or duration (2–100 seconds). Check the current limit and protection settings, then manually enable the output before starting.

| Shape | Behavior |
| --- | --- |
| Sine | Starts from the minimum for smooth sweeps |
| Triangle | Linear rise and fall |
| Square | Alternates low and high with 50% duty cycle |
| Ramp up / Ramp down | Moves linearly from one endpoint to the other |
| 10 steps | Increases in ten equal steps over one sweep |

A falling ramp starts at the **maximum**. All other shapes start at the minimum. The tablet computes the voltage from elapsed time, rounds to 10 mV and verifies changes before sending the next step. Actual timing and settling depend on USB latency, the supply and the load. **Stop** holds the last setpoint. Once holds the final value after one cycle. Sine, triangle and square finish at minimum. Repeated ramps and staircases jump back to the start at each cycle boundary. Protection events, missing acknowledgements, unexpected setpoint changes or USB loss stop the program. Closing a browser or changing Wi-Fi does not stop it.

## Script editor and GPIO

Open **Scripts** (**Skripte**) in the tablet's web interface. Edit one of six templates or duplicate it into one of six custom slots. The editor previews the voltage curve and checks each instruction before saving. Use **Prog. → My scripts** on the tablet to run a saved profile without a browser. The power supply's own M1–M6 presets stay independent.

<img src="docs/screenshots/editor.png" width="370" alt="Web script editor with a GPIO example"> <img src="docs/screenshots/scripts.png" width="280" alt="Saved voltage profile, trigger input and measurement output on Tab5">

This profile repeats three times. Each rising edge on G53 starts a ramp. G54 signals when measured current reaches 0.500 A and goes low again at 0.475 A.

```text
repeat 3
out G54 current >= 0.500 0.025
wait G53 rising 30 20 down
ramp 0.00 3.30 4
hold 3.30 2
ramp 3.30 0.00 4
```

Check pin assignments and the initial setpoint before enabling output. A wait holds the previous setpoint. Read the [scripting guide](docs/scripting.md) for all commands, supported PORT.A, EXT and M5-Bus pins, timing, hysteresis, limits and the local script API.

## Serial DPS emulation

<img src="docs/screenshots/usb.png" width="275" alt="Settings with language selection and USB-C DPS emulation">

1. Wait for valid DPS readings on the tablet. Stop any running program. Close the PC serial monitor.
2. On the tablet, open **Settings → USB-C / DPS emulation**. Wait for **DPS emulation active**.
3. Select the Tab5 serial port in the PC application, using **115200, 8N1**. Open the port after switching modes and clear any data left by the previous session. The ESP32-P4 [hardware USB Serial/JTAG port](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/api-guides/usb-serial-jtag-console.html) retains its Espressif USB ID. Applications that only accept the DPS USB ID need a port-selection option.
4. Close the PC application and tap the same switch to resume local control. The setting is session-only. Closing the serial port alone may leave emulation active.

**The PC controls the real output.** A valid command goes directly to the supply, bypassing tablet entry limits and confirmations. Tablet and browser controls, including OFF, are disabled while the PC owns the session. Use a trusted computer. The tablet mutes serial diagnostics and keeps reading status until the first valid PC request. From that point it forwards complete checksum-valid `F1` frames unchanged and passes the raw replies back without injecting polls. The tablet and browser display incoming data and keep the last readings visible. A notice identifies partial or stale data after 1.2 seconds without a full status. For continuous live updates, have the PC poll register `0xFF`. No requests are replayed after reconnecting.

## Wi-Fi and web control

Open **Wi-Fi settings**. Choose **Access Point**, **Client** or **AP + Client**. The protected AP uses a new password at each restart. Open the displayed address, usually [192.168.4.1](http://192.168.4.1). The AP can move to 192.168.54.1 if the client network uses the same subnet.

For client mode, choose **Scan QR code** and hold a standard Wi-Fi sharing QR code in view with its white border visible. Check the network name and tap **Apply**. The tablet saves the successful configuration in NVS and attempts to restore the previous network on failure. Use **Forget** and **Apply** to clear the saved client. [Camera implementation notes](docs/wifi-qr.md) are available in German.

An **open AP** allows anyone in range to see measurements. On an open AP or whenever client mode is enabled, browser commands require the eight-digit web code shown on the tablet. The code changes on reboot. HTTP is unencrypted. Use only on trusted networks.

## Firmware and diagnostics

- **Settings → C6 firmware** displays the detected and embedded ESP-Hosted versions. On first boot for a new target version, a known mismatch triggers one update. An unknown version does not trigger a blind write. An NVS record prevents a reboot loop. To reinstall manually, stop any program, switch off the output and exit PC mode first. Keep power connected until verification and restart finish. The embedded C6 application in `assets/` is checked by SHA-256 during packaging and before use. Flash only the combined P4 image to the tablet.
- The USB icon is turquoise for valid readings, yellow for a device still being identified, purple for PC control and red for errors. Check the data cable and separate DPS power if disconnected. The Tab5 uses the high-speed USB host, USB5V_EN on expander P3 and the CDC interface of `2E3C:5740`. Other USB IDs do not receive DPS commands.
- In local mode the serial monitor reports USB packet counts, checksum errors and rendering times. The tablet requests a full status every 50 ms when idle and keeps 2,048 samples. A DPS-150 V1.2 delivered about 21 packets/s on the test tablet. The display refreshed at about 33 frames/s. These are separate rates.

## Local HTTP API

`GET /api/state?since=<seq>` returns the session, status, presets and up to 64 samples. Send decimal comma-separated commands to `POST /api/control` on the tablet IP with header `X-DPS-Control: 1` and, when required, `X-DPS-Code`. HTTP 202 indicates acceptance. Check subsequent status for confirmation.

| Body | Operation |
| --- | --- |
| `session,register,value` | 193 voltage or 209 OVP in mV, 194 current or 210 OCP in mA |
| `session,219,1,mV,mA` / `session,219,0` | Enable with confirmed setpoints / disable |
| `session,1,slot,mV,mA` / `session,2,slot,mV,mA` | Save / recall matching slot 1–6 |
| `session,3,min_mV,max_mV,frequency_mHz,shape,repeat` | Start program. Shape 0–5 selects sine, triangle, square, rise, fall or steps. Use 0 for once or 1 for repeat. Omitting repeat selects the shape default. Omitting both selects repeating sine. |
| `session,4,0` | Stop the program |

## Project layout

| Directory | Contents |
| --- | --- |
| `include/control`, `src/control` | DPS protocol, controller, USB writer and serial bridge |
| `include/scripting`, `src/scripting` | Script compiler, timeline, trigger rules and LittleFS library |
| `include/hardware`, `src/hardware` | Display, camera, QR scanner and GPIO driver |
| `include/ui`, `src/ui` | LVGL screens, translations, layout and fonts |
| `include/network`, `src/network` | Wi-Fi, access point and C6 firmware |
| `include/web`, `src/web`, `web` | HTTP handlers and the tablet's offline browser interface |
| `installer` | GitHub Pages site and Web Serial installer |
| `scripts`, `test`, `docs` | Build and release tools, test fixtures and documentation |

## Build and test

Install PlatformIO Core with Python 3.11. The first build downloads the ESP-IDF and Arduino dependencies and prepares the LVGL simulator libraries.

```sh
pio run -e tab5
pio run -e tab5 -t upload --upload-port PORT
```

The combined image is `.pio/build/tab5/firmware.factory.bin`. The app-only image is `firmware.bin` at 0x10000. To extend the tablet translations, use matching keys and format placeholders in [English](include/ui/lang/en.inc) and [German](include/ui/lang/de.inc). The language selection is in [Language.h](include/ui/Language.h).

```sh
for test in protocol network c6 scripts; do
  c++ -std=c++17 -Wall -Wextra -Werror -Iinclude test/$test.cpp -o .pio/$test && .pio/$test
done
python3 scripts/check_c6.py
python3 test/check_camera_tuning.py
python3 test/test_wifi_qr.py
cmake -S test/ui -B .pio/preview -DCMAKE_BUILD_TYPE=Release
cmake --build .pio/preview --parallel 4
.pio/preview/preview
npm install --prefix .pio/webtest playwright@1.55.1
.pio/webtest/node_modules/.bin/playwright install chromium
NODE_PATH=.pio/webtest/node_modules node test/web.cjs
```

These tests use captures, simulated UI events and intercepted HTTP requests. They never write to a connected power supply. The screenshots use simulated traces. After both simulators pass, run `python3 scripts/screenshots.py` with ImageMagick 7 to regenerate the English Pages images. The Pages installer imports only these English captures. Local German test captures are kept separate.

Use the repository's `.clang-format` for C/C++ and `.prettierrc.json` for browser and installer code. Leave generated fonts and vendored components untouched. The build inlines the CSS and JavaScript from `web/` with `scripts/embed_web.py`.

For a new release, update `PROJECT_VER` in CMakeLists.txt, add a matching section to [CHANGELOG.md](CHANGELOG.md), commit and push a matching `vX.Y.Z` tag. The [workflow](.github/workflows/firmware.yml) runs tests, verifies the image version, and publishes the factory image and its SHA-256 with that section as release notes.

## GitHub Pages installer

[GitHub Pages](https://drlechk.github.io/m5tab-DPS150/) serves the latest stable release. The [Pages workflow](.github/workflows/pages.yml) downloads the factory image from GitHub Releases and checks its SHA-256, target and version before publishing. Release workflow completion also triggers deployment when GitHub suppresses events from its own automation token. Pages uses **GitHub Actions** as the deployment source.

The browser uses [Espressif esptool-js](https://github.com/espressif/esptool-js) over Web Serial. It verifies the download, checks the ESP32-P4 and flash size, writes the combined image at 0x0 and verifies the flash contents before reset. The browser cannot identify the exact board model from the chip alone. Select only your Tab5. All fonts, scripts and firmware are served locally by the static site.

To preview the installer after building the firmware and packaging it with <code>python3 scripts/release.py v1.3.1</code>, use Node.js 22 or newer and run the following from the project root. Match RELEASE_TAG to the packaged build.

```sh
cd installer
npm ci
RELEASE_TAG=v1.3.1 npm run build
node --test test.mjs
python3 -m http.server 8080 --bind 127.0.0.1 --directory dist
```

Open [localhost:8080](http://localhost:8080). The optional <code>node browser.cjs</code> test requires Playwright with Chromium and mocks the serial chooser.

## Credits

The display, camera, font, SDIO configuration and embedded C6 image come from Embedded Filter Lab. The Tab5 port uses M5Unified, M5GFX, LVGL and Espressif drivers. The QR decoder is [quirc](components/quirc/LICENSE).

Protocol references include [dps150tool](https://github.com/svenk123/dps150tool/tree/e7181fce9f9ff9b2b749e9921e8c710cd543dedd), [cho45's WebSerial implementation](https://github.com/cho45/fnirsi-dps-150/blob/6107bd34531aa52692d757e3b82d9573750311ac/dps-150.js) and [Kaushik Ray's driver](https://github.com/kaushikray2/fnirsi-dps150/blob/8c84f50a02d8a0d766b4b82c4e01dfb335b8b1df/fnirsi.py). Tests replay captures by [Kaushik Ray](https://github.com/kaushikray2/fnirsi-dps150/blob/8c84f50a02d8a0d766b4b82c4e01dfb335b8b1df/probe/web_unit_capture.bin) and [Markus Mayer](https://github.com/sunsided/fnirsi/tree/126a84546487c1e7f3027557e86e0b082906fd5b/crates/fnirsi-psu/tests/fixtures). See [third-party notices](docs/licenses) and the [project license](LICENSE).
