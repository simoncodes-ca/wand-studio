#include <Arduino.h>
#include <Wire.h>

namespace {

constexpr int kSdaPin = 22;  // Seeed XIAO ESP32C6 D4
constexpr int kSclPin = 23;  // Seeed XIAO ESP32C6 D5
constexpr int kWidth = 128;
constexpr int kHeight = 64;
constexpr int kPages = kHeight / 8;

uint8_t gAddr = 0;
uint8_t gBuf[kPages][kWidth];

void sendCommand(uint8_t cmd) {
    Wire.beginTransmission(gAddr);
    Wire.write(0x00);
    Wire.write(cmd);
    Wire.endTransmission();
}

void sendCommands(const uint8_t* cmds, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        sendCommand(cmds[i]);
    }
}

void initOled() {
    static const uint8_t kInit[] = {
        0xAE,        // Display OFF
        0xD5, 0x80,  // Clock divide
        0xA8, 0x3F,  // Multiplex = 64
        0xD3, 0x00,  // Display offset = 0
        0x40,        // Start line = 0
        0x8D, 0x14,  // Enable charge pump (SSD1306)
        0x20, 0x02,  // Page addressing mode (works on SSD1306 & SH1106)
        0xA1,        // Segment remap
        0xC8,        // COM scan dec
        0xDA, 0x12,  // COM pins (128x64)
        0x81, 0xCF,  // Contrast
        0xD9, 0xF1,  // Pre-charge
        0xDB, 0x40,  // VCOMH deselect
        0xA4,        // Resume RAM content display
        0xA6,        // Normal display (not inverted)
        0xAF,        // Display ON
    };
    sendCommands(kInit, sizeof(kInit));
}

void flushDisplay() {
    for (int page = 0; page < kPages; ++page) {
        sendCommand(0xB0 + page);
        sendCommand(0x00);
        sendCommand(0x10);
        for (int col = 0; col < kWidth; col += 16) {
            Wire.beginTransmission(gAddr);
            Wire.write(0x40);
            Wire.write(&gBuf[page][col], 16);
            Wire.endTransmission();
        }
    }
}

void fillAll(uint8_t byteVal) {
    memset(gBuf, byteVal, sizeof(gBuf));
}

void setPixel(int x, int y, bool on) {
    if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
    uint8_t mask = static_cast<uint8_t>(1U << (y & 7));
    if (on) {
        gBuf[y >> 3][x] |= mask;
    } else {
        gBuf[y >> 3][x] &= static_cast<uint8_t>(~mask);
    }
}

uint8_t scanBus(int sda, int scl) {
    Wire.end();
    Wire.begin(sda, scl);
    Wire.setClock(400000);
    delay(20);
    uint8_t found = 0;
    for (uint8_t addr = 0x03; addr <= 0x77; ++addr) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("I2C_FOUND\t0x%02X\tsda=%d\tscl=%d\n", addr, sda, scl);
            if (addr == 0x3C || addr == 0x3D || found == 0) {
                found = addr;
            }
        }
    }
    return found;
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(1200);
    Serial.println("DISPLAY_DEMO_BOOT");

    gAddr = scanBus(kSdaPin, kSclPin);
    if (gAddr == 0) {
        Serial.println("I2C_NONE_DEFAULT\ttrying_swapped_pins");
        gAddr = scanBus(kSclPin, kSdaPin);
    }

    if (gAddr == 0) {
        Serial.println("I2C_NOT_FOUND");
        return;
    }

    Serial.printf("OLED_INIT\t0x%02X\n", gAddr);
    initOled();
    fillAll(0x00);
    flushDisplay();
}

void loop() {
    if (gAddr == 0) {
        delay(2000);
        gAddr = scanBus(kSdaPin, kSclPin);
        if (gAddr != 0) {
            Serial.printf("OLED_INIT\t0x%02X\n", gAddr);
            initOled();
        }
        return;
    }

    // 1. All pixels ON (lights up full yellow + blue zones)
    Serial.println("DEMO_PHASE\tall_on");
    fillAll(0xFF);
    flushDisplay();
    delay(1500);

    // 2. All pixels OFF
    Serial.println("DEMO_PHASE\tall_off");
    fillAll(0x00);
    flushDisplay();
    delay(700);

    // 3. Top-to-bottom row wipe ON then OFF
    Serial.println("DEMO_PHASE\trow_wipe");
    for (int y = 0; y < kHeight; y += 2) {
        for (int x = 0; x < kWidth; ++x) {
            setPixel(x, y, true);
            setPixel(x, y + 1, true);
        }
        flushDisplay();
        delay(25);
    }
    delay(300);
    for (int y = 0; y < kHeight; y += 2) {
        for (int x = 0; x < kWidth; ++x) {
            setPixel(x, y, false);
            setPixel(x, y + 1, false);
        }
        flushDisplay();
        delay(25);
    }

    // 4. Left-to-right column wipe ON then OFF
    Serial.println("DEMO_PHASE\tcol_wipe");
    for (int x = 0; x < kWidth; x += 4) {
        for (int dx = 0; dx < 4; ++dx) {
            for (int y = 0; y < kHeight; ++y) {
                setPixel(x + dx, y, true);
            }
        }
        flushDisplay();
        delay(20);
    }
    delay(300);
    for (int x = 0; x < kWidth; x += 4) {
        for (int dx = 0; dx < 4; ++dx) {
            for (int y = 0; y < kHeight; ++y) {
                setPixel(x + dx, y, false);
            }
        }
        flushDisplay();
        delay(20);
    }

    // 5. 1-pixel alternating checkerboard (tests every individual pixel)
    Serial.println("DEMO_PHASE\tcheckerboard");
    for (int cycle = 0; cycle < 4; ++cycle) {
        uint8_t evenCol = (cycle & 1) ? 0x55 : 0xAA;
        uint8_t oddCol = (cycle & 1) ? 0xAA : 0x55;
        for (int page = 0; page < kPages; ++page) {
            for (int x = 0; x < kWidth; ++x) {
                gBuf[page][x] = (x & 1) ? oddCol : evenCol;
            }
        }
        flushDisplay();
        delay(450);
    }

    // 6. Expanding rectangle frame
    Serial.println("DEMO_PHASE\texpand_box");
    for (int step = 0; step < 32; step += 2) {
        fillAll(0x00);
        int x0 = 63 - step * 2;
        int x1 = 64 + step * 2;
        int y0 = 31 - step;
        int y1 = 32 + step;
        for (int x = x0; x <= x1; ++x) {
            setPixel(x, y0, true);
            setPixel(x, y1, true);
        }
        for (int y = y0; y <= y1; ++y) {
            setPixel(x0, y, true);
            setPixel(x1, y, true);
        }
        flushDisplay();
        delay(40);
    }
    delay(400);
}
