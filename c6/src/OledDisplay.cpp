#include "OledDisplay.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "generated/OledSpellIcons.h"

namespace {

// Minimal 5x7 uppercase + digit + symbol glyph lookup (column-major, 5 bytes/glyph).
const uint8_t *glyph5x7(char c) {
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    static constexpr uint8_t kBlank[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    static constexpr uint8_t kDot[5] = {0x00, 0x60, 0x60, 0x00, 0x00};
    static constexpr uint8_t kDash[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static constexpr uint8_t kQuestion[5] = {0x02, 0x01, 0x51, 0x09, 0x06};
    static constexpr uint8_t kDigits[10][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E},  // 0
        {0x00, 0x42, 0x7F, 0x40, 0x00},  // 1
        {0x42, 0x61, 0x51, 0x49, 0x46},  // 2
        {0x21, 0x41, 0x45, 0x4B, 0x31},  // 3
        {0x18, 0x14, 0x12, 0x7F, 0x10},  // 4
        {0x27, 0x45, 0x45, 0x45, 0x39},  // 5
        {0x3C, 0x4A, 0x49, 0x49, 0x30},  // 6
        {0x01, 0x71, 0x09, 0x05, 0x03},  // 7
        {0x36, 0x49, 0x49, 0x49, 0x36},  // 8
        {0x06, 0x49, 0x49, 0x29, 0x1E},  // 9
    };
    static constexpr uint8_t kLetters[26][5] = {
        {0x7E, 0x11, 0x11, 0x11, 0x7E},  // A
        {0x7F, 0x49, 0x49, 0x49, 0x36},  // B
        {0x3E, 0x41, 0x41, 0x41, 0x22},  // C
        {0x7F, 0x41, 0x41, 0x22, 0x1C},  // D
        {0x7F, 0x49, 0x49, 0x49, 0x41},  // E
        {0x7F, 0x09, 0x09, 0x09, 0x01},  // F
        {0x3E, 0x41, 0x49, 0x49, 0x7A},  // G
        {0x7F, 0x08, 0x08, 0x08, 0x7F},  // H
        {0x00, 0x41, 0x7F, 0x41, 0x00},  // I
        {0x20, 0x40, 0x41, 0x3F, 0x01},  // J
        {0x7F, 0x08, 0x14, 0x22, 0x41},  // K
        {0x7F, 0x40, 0x40, 0x40, 0x40},  // L
        {0x7F, 0x02, 0x0C, 0x02, 0x7F},  // M
        {0x7F, 0x04, 0x08, 0x10, 0x7F},  // N
        {0x3E, 0x41, 0x41, 0x41, 0x3E},  // O
        {0x7F, 0x09, 0x09, 0x09, 0x06},  // P
        {0x3E, 0x41, 0x51, 0x21, 0x5E},  // Q
        {0x7F, 0x09, 0x19, 0x29, 0x46},  // R
        {0x46, 0x49, 0x49, 0x49, 0x31},  // S
        {0x01, 0x01, 0x7F, 0x01, 0x01},  // T
        {0x3F, 0x40, 0x40, 0x40, 0x3F},  // U
        {0x1F, 0x20, 0x40, 0x20, 0x1F},  // V
        {0x3F, 0x40, 0x38, 0x40, 0x3F},  // W
        {0x63, 0x14, 0x08, 0x14, 0x63},  // X
        {0x07, 0x08, 0x70, 0x08, 0x07},  // Y
        {0x61, 0x51, 0x49, 0x45, 0x43},  // Z
    };
    if (c >= 'A' && c <= 'Z') return kLetters[c - 'A'];
    if (c >= '0' && c <= '9') return kDigits[c - '0'];
    if (c == '.') return kDot;
    if (c == '-') return kDash;
    if (c == '?') return kQuestion;
    return kBlank;
}

}  // namespace

bool OledDisplay::begin(int sdaPin, int sclPin) {
    Wire.begin(sdaPin, sclPin);
    Wire.setClock(400000);
    delay(10);

    for (uint8_t candidate : {static_cast<uint8_t>(0x3C), static_cast<uint8_t>(0x3D)}) {
        Wire.beginTransmission(candidate);
        if (Wire.endTransmission() == 0) {
            addr_ = candidate;
            break;
        }
    }
    if (addr_ == 0) {
        Serial.println("OLED not detected on I2C; display disabled.");
        return false;
    }

    initPanel();
    memset(fb_, 0, sizeof(fb_));
    forceFullFlush_ = true;
    flushDirtyPages();
    Serial.printf("OLED initialized at 0x%02X (SDA=%d, SCL=%d).\n", addr_, sdaPin, sclPin);
    return true;
}

void OledDisplay::sendCommand(uint8_t cmd) {
    Wire.beginTransmission(addr_);
    Wire.write(0x00);
    Wire.write(cmd);
    Wire.endTransmission();
}

void OledDisplay::initPanel() {
    static constexpr uint8_t kInit[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF,
    };
    for (uint8_t cmd : kInit) {
        sendCommand(cmd);
    }
}

void OledDisplay::flushDirtyPages() {
    if (addr_ == 0) return;
    for (int page = 0; page < kPages; ++page) {
        if (!forceFullFlush_ && memcmp(fb_[page], prevFb_[page], kWidth) == 0) {
            continue;
        }
        sendCommand(static_cast<uint8_t>(0xB0 + page));
        sendCommand(0x00);
        sendCommand(0x10);
        for (int col = 0; col < kWidth; col += 16) {
            Wire.beginTransmission(addr_);
            Wire.write(0x40);
            Wire.write(&fb_[page][col], 16);
            Wire.endTransmission();
        }
        memcpy(prevFb_[page], fb_[page], kWidth);
    }
    forceFullFlush_ = false;
}

void OledDisplay::onCastStarted() {
    activeSpell_ = nullptr;
    activeNoMatch_ = false;
}

void OledDisplay::onCastFinished(const char *spellName, uint32_t nowMs) {
    activeSpell_ = spellName;
    activeNoMatch_ = (spellName == nullptr);
    resultShownAt_ = nowMs;
}

void OledDisplay::clearRect(int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            setPixel(x, y, false);
        }
    }
}

void OledDisplay::setPixel(int x, int y, bool on) {
    if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
    const uint8_t mask = static_cast<uint8_t>(1U << (y & 7));
    if (on) {
        fb_[y >> 3][x] |= mask;
    } else {
        fb_[y >> 3][x] &= static_cast<uint8_t>(~mask);
    }
}

void OledDisplay::drawRect(int x, int y, int w, int h, bool fill) {
    for (int dy = 0; dy < h; ++dy) {
        for (int dx = 0; dx < w; ++dx) {
            if (fill || dx == 0 || dx == w - 1 || dy == 0 || dy == h - 1) {
                setPixel(x + dx, y + dy, true);
            }
        }
    }
}

void OledDisplay::drawLine(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    while (true) {
        setPixel(x0, y0, true);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void OledDisplay::drawChar(int x, int y, char c, int scale) {
    const uint8_t *cols = glyph5x7(c);
    for (int col = 0; col < 5; ++col) {
        uint8_t bits = cols[col];
        for (int row = 0; row < 7; ++row) {
            if (bits & (1U << row)) {
                drawRect(x + col * scale, y + row * scale, scale, scale, true);
            }
        }
    }
}

void OledDisplay::drawText(int x, int y, const char *text, int scale) {
    if (text == nullptr) return;
    int cx = x;
    const int step = 6 * scale;
    while (*text) {
        drawChar(cx, y, *text, scale);
        cx += step;
        ++text;
    }
}

void OledDisplay::drawTextCentered(int y, const char *text, int scale) {
    if (text == nullptr) return;
    const int len = static_cast<int>(strlen(text));
    if (len == 0) return;
    const int textW = len * 6 * scale - scale;
    const int x = (kWidth - textW) / 2;
    drawText(x, y, text, scale);
}

void OledDisplay::drawWifiIcon(int x, int y, bool connected) {
    // Small 9x8 Wi-Fi indicator
    setPixel(x + 4, y + 6, true);
    if (connected) {
        drawLine(x + 2, y + 4, x + 6, y + 4);
        setPixel(x + 1, y + 5, true);
        setPixel(x + 7, y + 5, true);
        drawLine(x + 1, y + 2, x + 7, y + 2);
        setPixel(x + 0, y + 3, true);
        setPixel(x + 8, y + 3, true);
        drawLine(x + 2, y + 0, x + 6, y + 0);
    } else {
        // Dimmed arcs with diagonal slash indicating Wi-Fi off
        setPixel(x + 2, y + 4, true);
        setPixel(x + 6, y + 4, true);
        setPixel(x + 1, y + 2, true);
        setPixel(x + 7, y + 2, true);
        drawLine(x + 1, y + 1, x + 7, y + 7);
    }
}

void OledDisplay::drawBatteryIcon(int x, int y, int8_t batteryPct) {
    // 18x9 battery body + 2x5 terminal nub on right
    drawRect(x, y, 18, 9, false);
    drawRect(x + 18, y + 2, 2, 5, true);
    if (batteryPct < 0) {
        // USB-powered / battery sensor not yet wired: small lightning bolt inside
        drawLine(x + 9, y + 2, x + 6, y + 4);
        drawLine(x + 6, y + 4, x + 11, y + 4);
        drawLine(x + 11, y + 4, x + 8, y + 6);
    } else {
        int clamped = batteryPct > 100 ? 100 : batteryPct;
        int fillW = (clamped * 14 + 50) / 100;
        if (fillW > 0) {
            drawRect(x + 2, y + 2, fillW, 5, true);
        }
    }
}

void OledDisplay::drawTopBar(bool wandConnected, uint8_t gripMask, bool wifiConnected, int8_t batteryPct, uint32_t nowMs) {
    clearRect(0, 0, kWidth, 16);

    // 1. Wand connection status (left)
    if (wandConnected) {
        // Small diamond wand tip + "WAND"
        setPixel(3, 5, true);
        setPixel(2, 6, true);
        setPixel(4, 6, true);
        setPixel(3, 7, true);
        drawLine(4, 7, 8, 11);
        drawText(11, 4, "OK", 1);
    } else {
        const int dots = static_cast<int>((nowMs / 400) % 4);
        char label[9] = "SCAN";
        for (int i = 0; i < dots; ++i) {
            label[4 + i] = '.';
        }
        label[4 + dots] = '\0';
        drawText(1, 4, label, 1);
    }

    // 2. Four wand grip sensor dots (filled when engaged, empty square when off)
    for (int i = 0; i < 4; ++i) {
        const bool active = ((gripMask >> i) & 0x01) != 0;
        drawRect(44 + i * 9, 4, 7, 7, active);
    }

    // 3. Wi-Fi status icon
    drawWifiIcon(91, 4, wifiConnected);

    // 4. Battery indicator
    drawBatteryIcon(106, 3, batteryPct);
}

void OledDisplay::drawLivePath(const float *posX, const float *posY, int sampleCount) {
    clearRect(0, 16, kWidth, 48);
    if (sampleCount <= 0 || posX == nullptr || posY == nullptr) {
        drawTextCentered(36, "CASTING...", 1);
        return;
    }

    float minX = posX[0], maxX = posX[0];
    float minY = posY[0], maxY = posY[0];
    for (int i = 1; i < sampleCount; ++i) {
        if (posX[i] < minX) minX = posX[i];
        if (posX[i] > maxX) maxX = posX[i];
        if (posY[i] < minY) minY = posY[i];
        if (posY[i] > maxY) maxY = posY[i];
    }

    const float spanX = fmaxf(0.8f, maxX - minX);
    const float spanY = fmaxf(0.8f, maxY - minY);
    const float midX = 0.5f * (minX + maxX);
    const float midY = 0.5f * (minY + maxY);
    const float scale = fminf(116.0f / spanX, 40.0f / spanY);

    auto mapX = [&](float x) {
        return static_cast<int>(lroundf(64.0f + (x - midX) * scale));
    };
    auto mapY = [&](float y) {
        return static_cast<int>(lroundf(40.0f - (y - midY) * scale));
    };

    // Decimate slightly if sampleCount is huge so drawing stays fast
    const int step = (sampleCount > 160) ? (sampleCount / 160) : 1;
    int prevX = mapX(posX[0]);
    int prevY = mapY(posY[0]);
    drawRect(prevX - 1, prevY - 1, 3, 3, true);  // Start marker

    for (int i = step; i < sampleCount; i += step) {
        const int cx = mapX(posX[i]);
        const int cy = mapY(posY[i]);
        drawLine(prevX, prevY, cx, cy);
        prevX = cx;
        prevY = cy;
    }
    const int lastX = mapX(posX[sampleCount - 1]);
    const int lastY = mapY(posY[sampleCount - 1]);
    drawLine(prevX, prevY, lastX, lastY);
    drawRect(lastX - 1, lastY - 1, 3, 3, true);  // Current tip marker
}

void OledDisplay::drawSpellIcon(const char *spellName) {
    clearRect(0, 16, kWidth, 48);
    const uint8_t *bmp = oledSpellIconForName(spellName);
    if (bmp == nullptr) {
        drawSpellName(spellName);
        return;
    }
    const int ox = (kWidth - kOledSpellIconSize) / 2;  // 40
    const int oy = 16;
    for (int y = 0; y < kOledSpellIconSize; ++y) {
        const uint8_t *row = bmp + y * kOledSpellIconStride;
        for (int x = 0; x < kOledSpellIconSize; ++x) {
            if (row[x >> 3] & (0x80 >> (x & 7))) {
                setPixel(ox + x, oy + y, true);
            }
        }
    }
}

void OledDisplay::drawSpellName(const char *spellName) {
    clearRect(0, 16, kWidth, 48);
    if (spellName == nullptr) return;

    const char *space = strchr(spellName, ' ');
    if (space != nullptr) {
        // Two-word spell (e.g. "Expecto Patronum", "Wingardium Leviosa")
        char line1[24] = {};
        const size_t n1 = static_cast<size_t>(space - spellName);
        const size_t copyLen = n1 < sizeof(line1) - 1 ? n1 : sizeof(line1) - 1;
        memcpy(line1, spellName, copyLen);
        const char *line2 = space + 1;

        const size_t maxLen = strlen(line1) > strlen(line2) ? strlen(line1) : strlen(line2);
        const int scale = (maxLen <= 10) ? 2 : 1;
        if (scale == 2) {
            drawTextCentered(22, line1, 2);
            drawTextCentered(42, line2, 2);
        } else {
            drawTextCentered(28, line1, 1);
            drawTextCentered(42, line2, 1);
        }
        return;
    }

    const int len = static_cast<int>(strlen(spellName));
    if (len <= 10) {
        drawTextCentered(33, spellName, 2);
    } else {
        drawTextCentered(36, spellName, 1);
    }
}

void OledDisplay::update(bool wandConnected,
                         uint8_t gripMask,
                         bool wifiConnected,
                         int8_t batteryPct,
                         bool recording,
                         const float *posX,
                         const float *posY,
                         int sampleCount,
                         uint32_t nowMs) {
    if (addr_ == 0) return;
    if (nowMs - lastFlushAt_ < kFrameIntervalMs) return;
    lastFlushAt_ = nowMs;

    drawTopBar(wandConnected, gripMask, wifiConnected, batteryPct, nowMs);

    if (recording) {
        drawLivePath(posX, posY, sampleCount);
    } else if (activeSpell_ != nullptr) {
        const uint32_t elapsed = nowMs - resultShownAt_;
        if (elapsed < kSymbolDurationMs) {
            drawSpellIcon(activeSpell_);
        } else if (elapsed < kSymbolDurationMs + kNameDurationMs) {
            drawSpellName(activeSpell_);
        } else {
            activeSpell_ = nullptr;
            clearRect(0, 16, kWidth, 48);
            drawTextCentered(36, wandConnected ? "READY" : "WAKE WAND", 1);
        }
    } else if (activeNoMatch_) {
        if (nowMs - resultShownAt_ < kNoMatchDurationMs) {
            clearRect(0, 16, kWidth, 48);
            drawTextCentered(36, "NO MATCH", 1);
        } else {
            activeNoMatch_ = false;
            clearRect(0, 16, kWidth, 48);
            drawTextCentered(36, wandConnected ? "READY" : "WAKE WAND", 1);
        }
    } else {
        clearRect(0, 16, kWidth, 48);
        drawTextCentered(36, wandConnected ? "READY" : "WAKE WAND", 1);
    }

    flushDirtyPages();
}
