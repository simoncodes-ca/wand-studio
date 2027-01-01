#pragma once

#include <stdint.h>

class OledDisplay {
public:
    bool begin(int sdaPin = 22, int sclPin = 23);
    bool isPresent() const { return addr_ != 0; }

    void onCastStarted();
    void onCastFinished(const char *spellName, uint32_t nowMs);

    void update(bool wandConnected,
                uint8_t gripMask,
                bool wifiConnected,
                int8_t batteryPct,
                bool recording,
                const float *posX,
                const float *posY,
                int sampleCount,
                uint32_t nowMs);

private:
    static constexpr int kWidth = 128;
    static constexpr int kHeight = 64;
    static constexpr int kPages = kHeight / 8;
    static constexpr uint32_t kSymbolDurationMs = 2000;
    static constexpr uint32_t kNameDurationMs = 2000;
    static constexpr uint32_t kNoMatchDurationMs = 1500;
    static constexpr uint32_t kFrameIntervalMs = 60;

    uint8_t addr_ = 0;
    uint8_t fb_[kPages][kWidth] = {};
    uint8_t prevFb_[kPages][kWidth] = {};
    bool forceFullFlush_ = true;

    const char *activeSpell_ = nullptr;
    bool activeNoMatch_ = false;
    uint32_t resultShownAt_ = 0;
    uint32_t lastFlushAt_ = 0;

    void sendCommand(uint8_t cmd);
    void initPanel();
    void flushDirtyPages();

    void clearRect(int x0, int y0, int w, int h);
    void setPixel(int x, int y, bool on = true);
    void drawRect(int x, int y, int w, int h, bool fill);
    void drawLine(int x0, int y0, int x1, int y1);
    void drawChar(int x, int y, char c, int scale = 1);
    void drawText(int x, int y, const char *text, int scale = 1);
    void drawTextCentered(int y, const char *text, int scale = 1);

    void drawTopBar(bool wandConnected, uint8_t gripMask, bool wifiConnected, int8_t batteryPct, uint32_t nowMs);
    void drawWifiIcon(int x, int y, bool connected);
    void drawBatteryIcon(int x, int y, int8_t batteryPct);
    void drawLivePath(const float *posX, const float *posY, int sampleCount);
    void drawSpellIcon(const char *spellName);
    void drawSpellName(const char *spellName);
};
