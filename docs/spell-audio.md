# Spell audio and speaker parts

A wired I²S amp and speaker would let the C6 announce a recognized spell with Studio closed. The firmware would play short stored voice clips or sound effects. This is a proposed build. The parts and playback have not been tested on the project board. [ESP32-C6 I²S documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/peripherals/i2s.html)

## Parts to buy

| Part | Recommendation |
| --- | --- |
| I²S amp | **Adafruit #3006 MAX98357A mono breakout**. It accepts the C6's digital audio and drives one passive speaker. [DigiKey Canada](https://www.digikey.ca/en/products/detail/adafruit-industries-llc/3006/6058477) |
| Speaker | **Adafruit #3968, 40 mm, 4 Ω**. Its wire leads fit the amp's screw terminals. [DigiKey Canada](https://www.digikey.ca/fr/products/detail/adafruit-industries-llc/3968/9745251) |
| Supply | **5 V / 2 A USB wall adapter**. It gives the C6 and amp headroom on a shared supply. [Adafruit amplifier guide](https://learn.adafruit.com/adafruit-max98357-i2s-class-d-mono-amp?view=all) |

The C6 supplies `BCLK`, `LRC`, and `DIN`, with a shared ground to the amplifier. The speaker connects across `SPK+` and `SPK−`. Both speaker leads remain separate from ground. Confirm the exact development board and available GPIO pins before wiring. [Adafruit amplifier pinout](https://learn.adafruit.com/adafruit-max98357-i2s-class-d-mono-amp/pinouts)

## Use an existing Bluetooth speaker

The C6's supported Bluetooth stack lacks both Bluetooth Classic audio and LE Audio. Pair an existing Bluetooth speaker to a computer or another compatible playback device. A Studio audio feature could use that output during practice. [Espressif Bluetooth support](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/ble/overview.html)

With a future direct C6 webhook, Home Assistant could announce a spell through a compatible media player using text-to-speech. A Bluetooth-only speaker would still need a paired playback device. The wired C6 speaker option could play clips with Home Assistant offline. [Home Assistant text-to-speech](https://www.home-assistant.io/integrations/tts/)
