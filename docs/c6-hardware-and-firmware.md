# C6 hardware and firmware

The tested board has an ESP32-C6FH4 revision 0.2 with 4 MB of flash. It exposes an Espressif USB Serial/JTAG device. Linux used `/dev/ttyACM0` during testing. The device number can change after reconnecting.

## Build the working firmware

Build the default Studio target with PlatformIO. Stop any process using the serial port before uploading. Use the path assigned to your board.

```sh
pio run -d c6 -e esp32c6_wand
pio run -d c6 -e esp32c6_wand -t upload --upload-port /dev/ttyACM0
```

The target uses Arduino and NimBLE. It receives wand motion over Bluetooth Low Energy (BLE) and sends telemetry through USB Serial/JTAG. The running Studio setup needs neither Wi-Fi credentials nor a TensorFlow model on the C6. [PlatformIO configuration](../c6/platformio.ini)

## Identify the board on Linux

```sh
lsusb -d 303a:1001
ls -l /dev/ttyACM* /dev/serial/by-id/
```

Linux may require serial permissions for the account running Studio. The original setup used a device ACL to grant access. Check the permissions again after unplugging and reconnecting the board.

## Other firmware approaches

ESPHome can use an ESP32-C6 as an active Bluetooth proxy for Home Assistant. In that setup, Home Assistant receives the wand's built-in spell reports through the proxy. The ESPHome proxy configuration passed validation. The current Studio firmware was tested on the physical C6. [ESPHome proxy documentation](https://esphome.io/components/bluetooth_proxy/) · [Original integration research](/home/snodel/research/2026/magic-caster-wand/esp32-integration.md)

The TensorFlow gateway documents the ESP32-S3 with PSRAM as its working target. Its author reported Bluetooth disconnects on the C6. Studio's C6 firmware builds on a separate controller with a lightweight matcher. [TensorFlow gateway](https://github.com/koenieee/esp32-hp-magic-caster-wand-local) · [Open Source Controller](https://github.com/oelison/magic-caster-wand-open-source-controller)
