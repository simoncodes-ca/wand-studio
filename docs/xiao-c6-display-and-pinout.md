# Seeed XIAO ESP32C6 Pinout and I2C Display Wiring

Reference pinout for the **Seeed Studio XIAO ESP32C6** and wiring for a **4-pin I2C 1" OLED display** (e.g., SSD1306 / SH1106) to show recognized spells and effects on the C6.

> **3.3V logic only:** All XIAO ESP32C6 GPIO pins operate at **3.3V** and are **not 5V tolerant**. Power the display from `3V3`, not `5V`.

## 4-pin I2C display wiring (Option A)

| Display Pin | XIAO ESP32C6 Pin | ESP32-C6 GPIO | Function |
| :--- | :--- | :--- | :--- |
| `VCC` | **`3V3`** | 3.3V | Power |
| `GND` | **`GND`** | GND | Ground |
| `SDA` | **`D4`** | `GPIO22` | Hardware I2C SDA |
| `SCL` | **`D5`** | `GPIO23` | Hardware I2C SCL |

- In Arduino/PlatformIO, `Wire.begin()` maps to `D4` (`GPIO22`) and `D5` (`GPIO23`) by default.
- Using I2C leaves `D0`–`D3` and `D6`–`D10` free for future peripherals (such as an I2S audio amp/DAC and a mode toggle button/switch).

## Seeed XIAO ESP32C6 full pinout

Source: [Seeed Studio XIAO ESP32C6 Pin Multiplexing](https://wiki.seeedstudio.com/xiao_pin_multiplexing_esp32c6/)

| XIAO Pin | ESP32-C6 GPIO | Primary Function | Alternate / Multiplexed Functions |
| :--- | :--- | :--- | :--- |
| **`D0`** | `GPIO0` | Digital I/O, ADC1_CH0 | LP_GPIO0 (deep-sleep wake), PWM |
| **`D1`** | `GPIO1` | Digital I/O, ADC1_CH1 | LP_GPIO1 (deep-sleep wake), PWM |
| **`D2`** | `GPIO2` | Digital I/O, ADC1_CH2 | LP_GPIO2 (deep-sleep wake), PWM |
| **`D3`** | `GPIO21` | Digital I/O | Default SPI CS (`SS`), PWM |
| **`D4`** | `GPIO22` | **I2C SDA** | Digital I/O, `SDIO_DATA2`, PWM |
| **`D5`** | `GPIO23` | **I2C SCL** | Digital I/O, `SDIO_DATA3`, PWM |
| **`D6`** | `GPIO16` | **UART0 TX** | Digital I/O, PWM |
| **`D7`** | `GPIO17` | **UART0 RX** | Digital I/O, PWM |
| **`D8`** | `GPIO19` | **SPI SCK** | Digital I/O, `SDIO_CLK`, PWM |
| **`D9`** | `GPIO20` | **SPI MISO** | Digital I/O, `SDIO_D0`, PWM |
| **`D10`** | `GPIO18` | **SPI MOSI** | Digital I/O, `SDIO_CMD`, PWM |

### Power and onboard pins

- **`5V`:** USB VBUS power (5V output when USB-powered; do not connect to 3.3V GPIO pins).
- **`3V3`:** Regulated 3.3V output for peripherals (display, sensors).
- **`GND`:** Common ground.
- **`BAT+` / `BAT-`** (pads on back): 3.7V LiPo battery input with onboard charging via USB-C.
- **`BOOT` button:** Connected to `GPIO9` (can also be read as a user button after boot).
