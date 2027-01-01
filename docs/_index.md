# ESP32-C6 documentation

The ESP32-C6 reads motion from the Magic Caster Wand over Bluetooth and recognizes gestures on the board. Wand Studio receives the trace and results over USB. The working Home Assistant integration uses Studio to relay completed Protego casts.

| Guide | What it covers |
| --- | --- |
| [C6 hardware and firmware](c6-hardware-and-firmware.md) | The tested C6, USB access, build targets, and the original ESPHome research |
| [Wand Studio and USB recovery](wand-studio-and-usb.md) | How to start Studio, read the dashboard, and diagnose a stalled connection |
| [Gesture recognition](gesture-recognition.md) | The casting grip, match sources, hardware results, and gaps in spell coverage |
| [Home Assistant and Protego](home-assistant-protego.md) | The working Sony TV mute toggle and how to practice without triggering it |
| [Standalone operation](standalone-operation.md) | A proposed firmware path for Home Assistant control with only USB power |
| [Spell audio and speaker parts](spell-audio.md) | Bluetooth audio limits, wired I²S playback, and the proposed parts |
| [XIAO ESP32C6 pinout and I2C display](xiao-c6-display-and-pinout.md) | Full XIAO ESP32C6 GPIO pinout and 4-pin I2C OLED wiring |

The [project README](../README.md) has the quick start. The [gesture lab guide](../gesture-lab.md) has matcher benchmarks and capture commands.
