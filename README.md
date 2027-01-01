# Wand Studio

Wand Studio connects an ESP32-C6 to the original Harry Potter Magic Caster Wand over Bluetooth. The C6 projects live motion into two dimensions and runs a lightweight gesture matcher. A local server reads the C6 over USB and shows the trace, grip inputs, and recognition history in a browser.

This project adapts the [ESP32 wand gateway workflow](https://github.com/koenieee/esp32-hp-magic-caster-wand-local) for a 4 MB ESP32-C6. The C6 firmware uses the [Open Source Controller's](https://github.com/oelison/magic-caster-wand-open-source-controller/tree/aa8812b2b0c44d27822d32ed1cbaa82b45c9a207) motion projection and segment templates. Its license is in [c6/LICENSE](c6/LICENSE). The original gateway's ESP32-S3 TensorFlow model requires PSRAM. This target uses the C6's onboard BLE and USB serial hardware and needs no model, Home Assistant, or Wi-Fi credentials.

## Run it

Firmware build and upload require PlatformIO. Close any serial monitor before flashing. Substitute your device path if Linux assigns a different port.

```sh
pio run -d c6
pio run -d c6 -t upload --upload-port /dev/ttyACM0
```

The firmware connects to the first wand it sees whose Bluetooth name starts with `MCW-`. To select a particular wand when multiple are nearby, add `-D WAND_NAME=\\"MCW-A640\\"` under `build_flags` in [c6/platformio.ini](c6/platformio.ini), substituting your wand's name. The quoted value must reach the compiler as a C++ string literal.

Install the server dependency and start the app with Python 3.10 or later.

**Linux / macOS:**

```sh
python3 -m venv .venv
.venv/bin/pip install -r web/requirements.txt
./start.sh
```

**Windows 11 (PowerShell or Command Prompt):**

```powershell
py -m venv .venv
.venv\Scripts\pip install -r web\requirements.txt
.\start.bat
```

Windows 11 uses its built-in USB serial driver for the ESP32-C6, so no extra driver install is needed. Once set up, you can also double-click `start.bat` to launch Studio.

Open [http://127.0.0.1:8765](http://127.0.0.1:8765). The server binds to localhost by default. With no arguments, `./start.sh` (or `start.bat`) uses `.local/ha-webhook-url` if it exists.

Studio detects the onboard Espressif USB Serial/JTAG port and looks for it again after a disconnect, even if the device path changes. If several matching Espressif devices are plugged in, pass `--device /dev/ttyACM0` (Linux) or `--device COM3` (Windows) with the correct serial path to select one. If Linux denies serial access, check Studio's terminal output and grant the account running the server serial-device access. If the C6 stops sending telemetry for 40 seconds, the server reopens the serial connection and the browser stays connected.

## Track a cast

1. Wake the wand and wait for **C6 and wand connected**.
2. Start with the wand in position. Cover all four touch inputs to start recording.
3. Draw the gesture. Release the grip to finish.
4. Check the trace and result. Events name their source as **C6 matcher** or **Wand firmware**. A score is an on-device template score, not a probability.

The default C6 matcher uses straight-line and corner templates. It can retry a nearly straight trace as a single stroke after an exact segment match fails. A cast that loses its Bluetooth connection is interrupted.

The spellbook shows which gestures have C6 templates and which have been observed on hardware. The experimental matcher uses normalized paths to tolerate bends and support curved templates. See the [gesture lab guide](gesture-lab.md) for offline replay, coverage, and collection instructions.

The spellbook includes 74 entries and marks unavailable illustrations. See [the catalog source notes](spell-guide-sources.md) for attribution and known gaps.

## Home Assistant automations

The Studio server can send a local webhook (`{"spell": "<name>", "source": "c6"}`) whenever the C6 baseline matcher completes a spell.

1. Create a Home Assistant automation and open its **Edit in YAML** view. Paste either [the WiZ light spell example](home-assistant/wiz-light-spells.yaml) (`Lumos` toggles the light, `Protego` sets magenta at full brightness, `Bombarda` pulses purple then returns to warm white) or [the Protego TV mute example](home-assistant/protego-tv.yaml). Replace the entity ID and private webhook ID placeholders, and keep the trigger local-only. Note that Home Assistant allows only one automation per `webhook_id`, so combine actions into a single automation if you want one webhook to drive multiple devices.
2. Save the complete webhook URL in a private file, for example `.local/ha-webhook-url`. Use `http://127.0.0.1:8123/api/webhook/<id>` when Home Assistant and Studio share a host.
3. Start Studio with the webhook file and cast a spell. Check the automation's **Traces** in Home Assistant to confirm the action ran.

```sh
./start.sh --ha-webhook-file .local/ha-webhook-url
```

Keep files under `.local/` private. Home Assistant can return HTTP 200 for an unregistered webhook, so Studio's HTTP log alone does not confirm device control. To launch without Home Assistant webhooks even when `.local/ha-webhook-url` exists, run `.venv/bin/python web/server.py`. When you supply options, the launcher passes them through as written.
