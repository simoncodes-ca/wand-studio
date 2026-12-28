# Set up the Philips WiZ A21 bulb in Home Assistant

The Philips WiZ Smart LED A21 E26 100W-equivalent full-color bulb is listed in Canada as model **606665**, store SKU **1001566696**. Home Assistant’s built-in **WiZ** integration supports Philips Smart LED lights marked **WiZ Connected** and controls them over the local network. A separate bridge is unnecessary. [Bulb listing](https://www.homedepot.ca/product/philips-wiz-smart-led-a21-e26-100w-a-line-light-bulb-dimmable-full-color-and-tunable-white-2200-6500k/1001566696) · [Home Assistant WiZ integration](https://www.home-assistant.io/integrations/wiz/)

## Pair the bulb

1. Power on the bulb and add it in the **WiZ** phone app. Follow the app prompts to join your 2.4 GHz Wi-Fi network.
2. In the WiZ app, open **Settings → Security** and enable **Allow local** and **Allow all controls**. Older app versions show a single **Allow local communication** option.
3. Confirm you can turn the bulb on and off from the WiZ app. Leave the physical switch on so the bulb stays reachable.

[WiZ pairing guide](https://faq.wizconnected.com/hc/en/7-wiz-v2/faq/527-adding-wiz-lights-in-your-home/) · [Home Assistant local connectivity instructions](https://www.home-assistant.io/integrations/wiz/#enable-local-connectivity)

## Add the bulb to Home Assistant

1. Go to **Settings → Devices & services**. Configure the bulb if it appears under **Discovered**. Otherwise, select **Add integration**, search for **WiZ**, and follow the prompts. Use the bulb’s local IP address if prompted.
2. Open the new light entity and test on/off, brightness, and color. Note the entity ID for automations, for example `light.wiz_a21`.
3. If Home Assistant cannot find the bulb, check that the bulb is powered, local controls are enabled in the WiZ app, and Home Assistant can reach the bulb on your local network.

[Home Assistant WiZ configuration](https://www.home-assistant.io/integrations/wiz/#configuration)

## Connect it to Wand Studio

Studio’s existing webhook forwards completed baseline **Protego** matches to Home Assistant for the TV. To control the bulb with the wand, extend Studio’s spell-to-action mapping and wire those events to Home Assistant actions such as `light.turn_on` for **Lumos** and `light.turn_off` for **Nox**. The bulb setup above works independently of that change. Nox recognition still needs hardware validation before relying on it.

[Studio webhook setup](../README.md#toggle-tv-mute-with-protego)
