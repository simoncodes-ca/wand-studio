# Home Assistant and Protego

The working automation toggles mute on the Sony XR-50X90J. The C6 classifies Protego, Studio receives the completed match over USB, and Studio sends a local webhook. Home Assistant reads the TV's current mute state and calls `media_player.volume_mute` with the opposite value. The first live test successfully toggled the TV. [Home Assistant mute action](https://www.home-assistant.io/actions/media_player.volume_mute/)

## Connect or inspect the automation

The installed automation is **Protego toggles TV mute** and targets `media_player.sony_xr_50x90j`. Turn the TV on before casting. Home Assistant checks that the TV reports a valid mute state. Use the automation's **Traces** to verify the action. [Home Assistant webhooks](https://www.home-assistant.io/triggers/webhook/)

The [automation example](../home-assistant/protego-tv.yaml) has a placeholder webhook ID. Studio reads the existing private URL from `.local/ha-webhook-url` when launched with the webhook option. The webhook is local-only and the ID is private.

```sh
./start.sh --ha-webhook-file .local/ha-webhook-url
```

Studio sends one request for a completed Protego match from the default C6 matcher. A built-in wand report or a lab match stays in the recognition history without toggling the TV. Studio skips retries after an uncertain request so a single cast cannot toggle the TV twice through a retry.

## Practice without TV control

Run Studio without the webhook option. Stop the existing Studio instance first so it releases the serial device.

```sh
.venv/bin/python web/server.py
```

Use this mode for repeated practice or hardware collection. The [gesture lab](../gesture-lab.md) also supports offline replay without a live device or webhook.
