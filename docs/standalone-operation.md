# Standalone operation

A proposed firmware update would let the C6 trigger Home Assistant directly while powered from a USB wall adapter. The C6 already classifies gestures on-device. The new part would be a Wi-Fi connection and an HTTP request for each completed match.

## Proposed connection

```text
Wand ── BLE motion ──> ESP32-C6 ── Wi-Fi webhook ──> Home Assistant ──> TV
```

The C6 would need a one-time setup for the local 2.4 GHz Wi-Fi network and the private webhook URL. Use Home Assistant's address on the local network. The current loopback URL reaches Home Assistant only from the Studio host. Home Assistant still needs to be running for the TV action. [C6 radio coexistence](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html) · [Home Assistant webhooks](https://www.home-assistant.io/triggers/webhook/)

Keep USB telemetry for practice. Once direct delivery is implemented, let the C6 be the sole webhook sender. Start Studio in [practice mode](home-assistant-protego.md#practice-without-tv-control) so one cast generates one TV command. The direct Wi-Fi path was discussed for future work and has no hardware validation in this project.
