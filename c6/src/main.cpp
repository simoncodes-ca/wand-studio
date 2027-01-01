#include <Arduino.h>
#include <NimBLEDevice.h>

#include "DynamicData.h"
#include "GestureMatcher.h"
#include "OledDisplay.h"
#include "generated/SpellColors.h"

#ifdef WAND_SAMPLE_TEMPLATES
#include "generated/SamplePaths.h"
static_assert(kSamplePathVersion == 2, "Regenerate sample paths for the current lab matcher");
#endif
#include "NVMData.h"

namespace {
constexpr char WAND_NAME_PREFIX[] = "MCW-";
#ifndef WAND_NAME
#define WAND_NAME ""
#endif
constexpr char TARGET_WAND_NAME[] = WAND_NAME;
constexpr uint32_t SCAN_DURATION_MS = 0; // Continuous scan while disconnected
constexpr uint32_t WAND_RESCAN_INTERVAL_MS = 500;
constexpr uint32_t CONNECT_TIMEOUT_MS = 4500;
constexpr uint32_t DIRECT_RECONNECT_DELAY_MS = 150;
constexpr uint32_t IMU_INIT_TIMEOUT_MS = 2500;
constexpr uint8_t MAX_CONSECUTIVE_INIT_FAILURES = 2;
constexpr uint32_t CAST_COOLDOWN_MS = 250;

volatile uint32_t lastImuDataAt = 0;
volatile uint32_t lastCastEndedAt = 0;
volatile bool hasEndedCast = false;
volatile bool fingerPressed = false;
volatile bool oldFingerPressed = false;
volatile bool spellFound = false;
const char *volatile recognizedSpell = nullptr;
volatile uint8_t consecutiveInitFailures = 0;
volatile bool oledCastStartedEvent = false;
volatile bool oledCastFinishedEvent = false;
const char *volatile oledFinishedSpell = nullptr;
OledDisplay oled;

uint32_t lastWandScan = 0;
constexpr char SERVICE_UUID[] = "57420001-587E-48A0-974C-544D6163C577";
constexpr char SERVICE_NOTIFY[] = "57420003-587E-48A0-974C-544D6163C577";
constexpr char SERVICE_WRITE[] = "57420002-587E-48A0-974C-544D6163C577";

NimBLEClient *wandClient = nullptr;
NimBLERemoteCharacteristic *notifyCharacteristic = nullptr;
NimBLERemoteCharacteristic *writeCharacteristic = nullptr;
NimBLEAddress selectedAddress;
bool hasKnownAddress = false;
volatile bool connectPending = false;
volatile bool fastReconnectPending = false;
volatile uint32_t disconnectedAtMs = 0;
volatile bool scanRequested = false;

class WandScanCallbacks : public NimBLEScanCallbacks
{
    void onResult(const NimBLEAdvertisedDevice *device) override
    {
        const String name(device->getName().c_str());
        DynamicData::get().bleAdvertisementsSeen++;
        if (name.startsWith(WAND_NAME_PREFIX)) {
            DynamicData::get().addWand(name, String(device->getAddress().toString().c_str()), device->getRSSI());
        }
        if (DynamicData::get().connected || connectPending || fastReconnectPending) return;
        if (name.startsWith(WAND_NAME_PREFIX) &&
            (TARGET_WAND_NAME[0] == '\0' || name == TARGET_WAND_NAME)) {
            Serial.printf("Selected wand found: %s (RSSI %d). Stopping scan and requesting connection.\n",
                          device->getAddress().toString().c_str(), device->getRSSI());
            selectedAddress = device->getAddress();
            hasKnownAddress = true;
            connectPending = true;
            scanRequested = false;
            NimBLEDevice::getScan()->stop();
        }
    }
};

void startScan(bool resetWandList)
{
    DynamicData::get().lastBLEEvent = "Scanning for MCW devices";
    NimBLEDevice::getScan()->start(SCAN_DURATION_MS, false, resetWandList);
}

gesture::Matcher matcher;

void gestureComplete()
{
    auto &data = DynamicData::get();
    if (!data.dataValid || data.sampleCounter < gesture::kMinPoints) {
        recognizedSpell = nullptr;
        spellFound = false;
        return;
    }

#if defined(WAND_PATH_MATCHER) && defined(WAND_SAMPLE_TEMPLATES)
    const auto match = matcher.motion(data.posX, data.posY, data.sampleCounter,
                                    kSamplePaths, sizeof(kSamplePaths) / sizeof(kSamplePaths[0]));
#elif defined(WAND_PATH_MATCHER)
    const auto match = matcher.motion(data.posX, data.posY, data.sampleCounter);
#elif defined(WAND_FOCUS_MATCHER) && defined(WAND_SAMPLE_TEMPLATES)
    const auto match = matcher.focus(data.posX, data.posY, data.sampleCounter,
                                     kSamplePaths, sizeof(kSamplePaths) / sizeof(kSamplePaths[0]));
#elif defined(WAND_FOCUS_MATCHER)
    const auto match = matcher.focus(data.posX, data.posY, data.sampleCounter);
#else
    const auto match = matcher.baseline(data.posX, data.posY, data.sampleCounter);
#endif

    recognizedSpell = match.name;
    spellFound = match.name != nullptr;
    if (match.name) {
        data.lastBLEEvent = "Gesture Complete - Recognized " + String(match.name);
#ifdef WAND_PATH_MATCHER
        Serial.printf("MCW\tcandidate\t%s\t%d\n", match.name, match.score);
#else
        Serial.printf("MCW\tmatch\t%s\t%d\n", match.name, match.score);
#endif
    } else {
        data.lastBLEEvent = "No matching spell recognized.";
    }
}

void add_projection_point(float x, float y)
{
    int arrayIndex = DynamicData::get().sampleCounter;
    if (arrayIndex >= gesture::kMaxPoints) {
        if (DynamicData::get().dataValid) Serial.println("Projection point array full.");
        DynamicData::get().dataValid = false;
        return;
    }
    DynamicData::get().sampleCounter++;
    DynamicData::get().posX[arrayIndex] = x;
    DynamicData::get().posY[arrayIndex] = y;
    DynamicData::get().dataValid = true;
#ifdef WAND_CAPTURE_POINTS
    Serial.printf("MCW\tsample\t%d\t%.9g\t%.9g\n", arrayIndex, x, y);
#else
    if (arrayIndex % 8 == 0) {
        Serial.printf("MCW\tpoint\t%.5f\t%.5f\n", x, y);
    }
#endif
}

float gestureAXFilter = 0;
float gestureAZFilter = 0;
float gestureGxSum = 0;
float gestureGzSum = 0;

bool initializeHapticHardware()
{
    if (writeCharacteristic == nullptr)
        return false;

    static const uint8_t cmds[][3] = {
        {0x00},
        {0x08},
        {0x09},

        {0x0e, 0x02},
        {0x0e, 0x04},
        {0x0e, 0x08},
        {0x0e, 0x09},
        {0x0e, 0x01},

        {0xdd, 0x00},
        {0xdd, 0x04},
        {0xdd, 0x01},
        {0xdd, 0x05},
        {0xdd, 0x02},
        {0xdd, 0x06},
        {0xdd, 0x03},
        {0xdd, 0x07},

        {0xdc, 0x00, 0x07},
        {0xdc, 0x04, 0x0a},
        {0xdc, 0x01, 0x07},
        {0xdc, 0x05, 0x0a},
        {0xdc, 0x02, 0x07},
        {0xdc, 0x06, 0x0a},
        {0xdc, 0x03, 0x07},
        {0xdc, 0x07, 0x0a},

        {0xdd, 0x00},
        {0xdd, 0x04},
        {0xdd, 0x01},
        {0xdd, 0x05},
        {0xdd, 0x02},
        {0xdd, 0x06},
        {0xdd, 0x03},
        {0xdd, 0x07}
    };

    static const uint8_t lengths[] = {
        1, 1, 1,

        2, 2, 2, 2, 2,

        2, 2, 2, 2,
        2, 2, 2, 2,

        3, 3, 3, 3,
        3, 3, 3, 3,

        2, 2, 2, 2,
        2, 2, 2, 2
    };

    constexpr size_t commandCount =
        sizeof(lengths) / sizeof(lengths[0]);

    for (size_t i = 0; i < commandCount; ++i)
    {
        if (!writeCharacteristic->writeValue(
                cmds[i],
                lengths[i],
                true))
        {
            Serial.printf(
                "Haptic init failed at command %u\n",
                static_cast<unsigned>(i)
            );
            return false;
        }
    }

    delay(100);

    Serial.println("Haptic hardware initialized.");
    return true;
}

bool sendWandCommand(size_t commandIndex)
{
    if (writeCharacteristic == nullptr)
        return false;

    const uint8_t commands[][8] = {
        {0x30, 0x00, 0x80}, // Command 0
        {0x10, 0x01}, // Command 1
        {0x60}, // Command 2
        {0x40}, // Command 3
        {0xc8}, // Command 4
        {0x68, 0x50, 0x64, 0x00}, // Command 5
        {0x68, 0x50, 0xc8, 0x00}, // Command 6
        {0x68, 0x22, 0x00, 0x00, 0x00, 0xff, 0x10, 0x00}, // Command 7
        {0x68, 0x22, 0x00, 0x00, 0xff, 0x00, 0x10, 0x00}, // Command 8
        {0x68, 0x22, 0x00, 0xff, 0x00, 0x00, 0x10, 0x00}, // Command 9
        {0x68, 0x22, 0x01, 0x00, 0xff, 0x00, 0x20, 0x03}, // Command 10
        {0x68, 0x22, 0x02, 0x00, 0x00, 0xff, 0x20, 0x03}, // Command 11
        {0x68, 0x22, 0x03, 0xff, 0xff, 0xff, 0x00, 0x01}, // Command 12
        {0x68, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f}, // Command 13
        {0x68, 0x22, 0x01, 0x00, 0x00, 0x00, 0x00, 0x04}, // Command 14
        {0x68, 0x22, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04}, // Command 15
        {0x68, 0x22, 0x03, 0x00, 0x00, 0x00, 0x00, 0x04} // Command 16
    };

    const size_t commandLengths[] = {3, 2, 1, 1, 1, 4, 4, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8};

    
        Serial.printf("Sending command %u.\n", commandIndex);

        if (!writeCharacteristic->writeValue(commands[commandIndex], commandLengths[commandIndex], true)) {
            Serial.printf("Command %u failed.\n", commandIndex);
            return false;
        }
       
    return true;
}

bool sendTipColor(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs = 16)
{
    if (writeCharacteristic == nullptr)
        return false;

    const uint8_t command[8] = {
        0x68,
        0x22,
        0x00,
        r,
        g,
        b,
        static_cast<uint8_t>(durationMs & 0xff),
        static_cast<uint8_t>((durationMs >> 8) & 0xff),
    };

    Serial.printf("Setting wand tip LED to #%02X%02X%02X.\n", r, g, b);
    if (!writeCharacteristic->writeValue(command, sizeof(command), true)) {
        Serial.printf("Tip LED color #%02X%02X%02X failed.\n", r, g, b);
        return false;
    }
    return true;
}

void notificationHandler(NimBLERemoteCharacteristic *, uint8_t *data, size_t length, bool)
{
    if (length == 0) return;
    DynamicData::get().notifyCounter++;
    DynamicData::get().lastNotifyTime = millis();
    if (data[0] == 0x24 && length >= 5 && data[3] <= length - 4) {
        char name[65] = {};
        const size_t size = std::min<size_t>(data[3], sizeof(name) - 1);
        for (size_t i = 0; i < size; ++i) {
            const char character = static_cast<char>(data[4 + i]);
            if (!character) break;
            if (character < ' ' || character > '~') return;
            name[i] = character == '_' ? ' ' : character;
        }
        if (name[0]) Serial.printf("MCW\tnative\t%s\n", name);
        return;
    }
    if (data[0] == 0x10 && length >= 2) {
        const uint8_t grip = data[1] & 0x0f;
        if (grip != DynamicData::get().finger) {
            DynamicData::get().finger = grip;
            Serial.printf("MCW\tgrip\t%u\n", static_cast<unsigned>(grip));
        }
        if (grip == 0x0f && !DynamicData::get().gestureRecording) {
            if (hasEndedCast && (millis() - lastCastEndedAt) < CAST_COOLDOWN_MS) {
                return;
            }
            DynamicData::get().sampleCounter = 0;
            DynamicData::get().dataValid = false;
            DynamicData::get().gestureRecording = true;
            gestureGxSum = 0;
            gestureGzSum = 0;
            recognizedSpell = nullptr;
            spellFound = false;
            fingerPressed = true;
            oledCastStartedEvent = true;
            oledCastFinishedEvent = false;
#ifdef WAND_PATH_MATCHER
            Serial.println("MCW\tstart\tpath-v2");
#else
            Serial.println("MCW\tstart");
#endif
        } else if (grip != 0x0f && DynamicData::get().gestureRecording) {
            DynamicData::get().gestureRecording = false;
            const int count = DynamicData::get().sampleCounter;
#ifndef WAND_CAPTURE_POINTS
            if (count) {
                Serial.printf("MCW\tpoint\t%.5f\t%.5f\n",
                              DynamicData::get().posX[count - 1], DynamicData::get().posY[count - 1]);
            }
#endif
            if (count && !DynamicData::get().dataValid) Serial.println("MCW\tinvalid");
            gestureComplete();
            oledFinishedSpell = spellFound ? recognizedSpell : nullptr;
            oledCastFinishedEvent = true;
            Serial.printf("MCW\tend\t%d\n", count);
            lastCastEndedAt = millis();
            hasEndedCast = true;
            fingerPressed = false;
        }
        return;
    }
    if (data[0] != 0x2c || length < 4) return;
    const uint8_t sampleCount = data[3];
    if (length < 4 + static_cast<size_t>(sampleCount) * 12) return;
    lastImuDataAt = millis();
    consecutiveInitFailures = 0;
    for (uint8_t i = 0; i < sampleCount; ++i) {
        const uint8_t *sample = data + 4 + i * 12;
        auto readInt16 = [](const uint8_t *value) {
            return static_cast<int16_t>(value[0] | (static_cast<uint16_t>(value[1]) << 8));
        };
        // Same offsets as the proven capture program, test.py.
        DynamicData::get().gx = readInt16(sample + 0) + 63;
        DynamicData::get().gy = readInt16(sample + 2);
        DynamicData::get().gz = readInt16(sample + 4) - 10;
        DynamicData::get().ax = readInt16(sample + 6);
        DynamicData::get().ay = readInt16(sample + 8);
        DynamicData::get().az = readInt16(sample + 10);
        DynamicData::get().imuSampleCount++;

        gestureAXFilter = (gestureAXFilter * 99 + DynamicData::get().ax) / 100;
        gestureAZFilter = (gestureAZFilter * 99 + DynamicData::get().az) / 100;
        if (DynamicData::get().gestureRecording) {
            gestureGxSum += DynamicData::get().gx;
            gestureGzSum += DynamicData::get().gz;
        
            float ax_f = gestureAXFilter;
            float az_f = gestureAZFilter;
            if (ax_f == 0 && az_f == 0) {
                gestureGxSum = 0;
                gestureGzSum = 0;
                continue;
            }
            float projection_angle = atan2f(static_cast<float>(az_f), static_cast<float>(-ax_f));
            float gx_sum = static_cast<float>(gestureGxSum);
            float gz_sum = static_cast<float>(gestureGzSum);
            float gx_sum_rot = gx_sum * cosf(projection_angle) - gz_sum * sinf(projection_angle);
            float gz_sum_rot = gx_sum * sinf(projection_angle) + gz_sum * cosf(projection_angle);
            float px = (gx_sum_rot) / 100000.0f;
            float py = (gz_sum_rot) / 100000.0f;
            add_projection_point(px, py);
        } else {
            gestureGxSum = 0;
            gestureGzSum = 0;
        }
    }
}

class WandClientCallbacks : public NimBLEClientCallbacks
{
    void onDisconnect(NimBLEClient *, int reason) override {
        Serial.printf("Wand disconnected (reason=%d); scheduling fast reconnect.\n", reason);
        DynamicData::get().connected = false;
        DynamicData::get().clientConnected = false;
        DynamicData::get().gestureRecording = false;
        DynamicData::get().finger = 0;
        notifyCharacteristic = nullptr;
        writeCharacteristic = nullptr;
        hasEndedCast = false;
        fingerPressed = false;
        spellFound = false;
        recognizedSpell = nullptr;
        consecutiveInitFailures = 0;
        Serial.println("MCW\tstatus\tscanning");
        DynamicData::get().disconnectCounter++;
        DynamicData::get().lastBLEEvent = "Wand disconnected; reconnecting";
        disconnectedAtMs = millis();
        if (hasKnownAddress) {
            fastReconnectPending = true;
            scanRequested = false;
        } else {
            scanRequested = true;
        }
    }
    void onConnectFail(NimBLEClient *, int reason) override {
        Serial.printf("Wand connection attempt failed (reason=%d); scheduling scan.\n", reason);
        DynamicData::get().connected = false;
        DynamicData::get().lastBLEEvent = "Wand connection failed; scanning again";
        fastReconnectPending = false;
        scanRequested = true;
    }
};

bool initializeWand()
{
    for (size_t i = 0; i < 3; ++i)
    {
        Serial.printf("Sending initialization command %u.\n", i + 1);

        if (!sendWandCommand(i)) {
            Serial.printf("Initialization command %u failed.\n", i + 1);
            return false;
        }
        delay(20);
    }
    Serial.println("Wand initialized successfully.");
    DynamicData::get().lastBLEEvent = "Wand initialized successfully";
    return true;
}

bool connectSelectedWand(bool isDirectReconnect)
{
    connectPending = false;
    fastReconnectPending = false;
    if (NimBLEDevice::getScan()->isScanning()) {
        NimBLEDevice::getScan()->stop();
    }
    DynamicData::get().bleConnectAttempts++;
    DynamicData::get().lastBLEEvent = isDirectReconnect ? "Fast reconnecting to wand" : "Connecting to selected wand";
    Serial.printf("%s to wand %s (attempt %u).\n",
                  isDirectReconnect ? "Fast reconnecting" : "Connecting",
                  selectedAddress.toString().c_str(),
                  DynamicData::get().bleConnectAttempts);
    if (wandClient == nullptr) {
        wandClient = NimBLEDevice::createClient();
        wandClient->setClientCallbacks(new WandClientCallbacks(), true);
        wandClient->setConnectTimeout(CONNECT_TIMEOUT_MS);
        wandClient->setConnectRetries(1);
        // 15-30 ms interval, 0 latency, 6.0 s supervision timeout for RF resilience
        wandClient->setConnectionParams(12, 24, 0, 600, 16, 16);
    } else if (wandClient->isConnected()) {
        wandClient->disconnect();
        delay(50);
    }
    const uint32_t connectStartedAt = millis();
    if (!wandClient->connect(selectedAddress)) {
        Serial.printf("Connection failed after %lu ms, NimBLE error %d.\n",
                      millis() - connectStartedAt, wandClient->getLastError());
        DynamicData::get().lastBLEEvent = "Could not connect to selected wand; scanning";
        scanRequested = true;
        return false;
    }
    // Request resilient 6.0 s supervision timeout on the active link as well
    wandClient->updateConnParams(12, 24, 0, 600);

    NimBLERemoteService *service = wandClient->getService(SERVICE_UUID);
    if (service == nullptr) {
        Serial.println("Connected, but service 57420001-587E-48A0-974C-544D6163C577 was not found.");
        DynamicData::get().lastBLEEvent = "Wand notify service not found";
        wandClient->disconnect();
        scanRequested = true;
        return false;
    }
    notifyCharacteristic = service->getCharacteristic(SERVICE_NOTIFY);
    writeCharacteristic = service->getCharacteristic(SERVICE_WRITE);
    if (notifyCharacteristic == nullptr || writeCharacteristic == nullptr || !notifyCharacteristic->canNotify() || !writeCharacteristic->canWrite()) {
        Serial.printf("Characteristics: notify=%p write=%p notify-capable=%d write-capable=%d\n", notifyCharacteristic, writeCharacteristic,
                      notifyCharacteristic != nullptr && notifyCharacteristic->canNotify(),
                      writeCharacteristic != nullptr && writeCharacteristic->canWrite());
        DynamicData::get().lastBLEEvent = "Wand characteristics not available";
        notifyCharacteristic = nullptr;
        writeCharacteristic = nullptr;
        wandClient->disconnect();
        scanRequested = true;
        return false;
    }
    if (!notifyCharacteristic->subscribe(true, notificationHandler, true)) {
        Serial.println("Notification subscription failed.");
        DynamicData::get().lastBLEEvent = "Wand notification subscription failed";
        notifyCharacteristic = nullptr;
        writeCharacteristic = nullptr;
        wandClient->disconnect();
        scanRequested = true;
        return false;
    }
    if (!initializeWand()) {
        Serial.println("Wand initialization failed.");
        DynamicData::get().lastBLEEvent = "Wand initialization failed";
        notifyCharacteristic = nullptr;
        writeCharacteristic = nullptr;
        wandClient->disconnect();
        scanRequested = true;
        return false;
    }
    //initializeHapticHardware();
    lastImuDataAt = millis();
    consecutiveInitFailures = 0;
    hasKnownAddress = true;
    DynamicData::get().connected = true;
    DynamicData::get().clientConnected = true;
    DynamicData::get().connections++;
    DynamicData::get().lastBLEEvent = "Connected to selected wand; waiting for IMU data";
    Serial.printf("Wand connected in %lu ms, subscribed, and initialized.\n", millis() - connectStartedAt);
    Serial.println("MCW\tstatus\tconnected");
    return true;
}
} // namespace

void setup()
{
    Serial.begin(115200);
    Serial.println("Starting wand detection...");
    oled.begin(22, 23);
    NVMData::get().Init();
    DynamicData::get().Init();
    NimBLEDevice::init("");
    NimBLEDevice::setPower(9); // Max +9 dBm TX power on ESP32-C6 for stronger link
    NimBLEDevice::setMTU(247);
    Serial.println("MCW\tstatus\tscanning");
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(new WandScanCallbacks(), true); // wantDuplicates = true for immediate reconnect
    scan->setDuplicateFilter(false);
    scan->setActiveScan(true);
    scan->setInterval(45);
    scan->setWindow(45);
    scanRequested = true;
}

void loop()
{
    if (fastReconnectPending && !DynamicData::get().connected &&
        millis() - disconnectedAtMs >= DIRECT_RECONNECT_DELAY_MS) {
        connectSelectedWand(true);
    }
    if (connectPending && !DynamicData::get().connected) {
        connectSelectedWand(false);
    }
    if (!DynamicData::get().connected && !connectPending && !fastReconnectPending &&
        !NimBLEDevice::getScan()->isScanning() &&
        millis() - lastWandScan >= WAND_RESCAN_INTERVAL_MS) {
        scanRequested = true;
    }
    if (scanRequested && !DynamicData::get().connected && !NimBLEDevice::getScan()->isScanning()) {
        scanRequested = false;
        lastWandScan = millis();
        startScan(true);
    }
    static uint32_t lastStatusAt = 0;
    if (millis() - lastStatusAt >= 1000) {
        lastStatusAt = millis();
        Serial.printf("MCW\tstatus\t%s\n", DynamicData::get().connected ? "connected" : "scanning");
    }
    if (DynamicData::get().connected && wandClient != nullptr && !wandClient->isConnected()) {
        Serial.println("Detected dropped BLE client state; triggering fast reconnect.");
        DynamicData::get().connected = false;
        DynamicData::get().clientConnected = false;
        notifyCharacteristic = nullptr;
        writeCharacteristic = nullptr;
        Serial.println("MCW\tstatus\tscanning");
        disconnectedAtMs = millis();
        if (hasKnownAddress) {
            fastReconnectPending = true;
        } else {
            scanRequested = true;
        }
    }
    if (DynamicData::get().connected && millis() - lastImuDataAt >= IMU_INIT_TIMEOUT_MS) {
        Serial.println("No IMU data received recently; retrying wand initialization.");

        lastImuDataAt = millis();

        if (initializeWand()) {
            consecutiveInitFailures = 0;
        } else {
            consecutiveInitFailures = consecutiveInitFailures + 1;
            Serial.printf("Retry initialization failed (%u/%u).\n",
                          static_cast<unsigned>(consecutiveInitFailures),
                          static_cast<unsigned>(MAX_CONSECUTIVE_INIT_FAILURES));
            DynamicData::get().lastBLEEvent = "Wand initialization failed after timeout";
            if (consecutiveInitFailures >= MAX_CONSECUTIVE_INIT_FAILURES && wandClient != nullptr) {
                Serial.println("Link appears stalled; disconnecting to trigger fast reconnect.");
                wandClient->disconnect();
            }
        }
    }
    if (fingerPressed != oldFingerPressed) {
        oldFingerPressed = fingerPressed;
        if (fingerPressed) {
            if (NVMData::get().GetVibration()) {
                sendWandCommand(5);
            }
            sendWandCommand(7);
        } else {
            if (NVMData::get().GetVibration()) {
                sendWandCommand(6);
            }
            if (spellFound) {
                const SpellColor color = spellColorForName(recognizedSpell);
                sendTipColor(color.r, color.g, color.b);
            } else {
                sendWandCommand(9);
            }
            sendWandCommand(13);
        }
    }   
    if (oledCastStartedEvent) {
        oledCastStartedEvent = false;
        oled.onCastStarted();
    }
    if (oledCastFinishedEvent) {
        oledCastFinishedEvent = false;
        oled.onCastFinished(oledFinishedSpell, millis());
    }
    {
        auto &data = DynamicData::get();
        const int count = data.sampleCounter < 0 ? 0
            : (data.sampleCounter > gesture::kMaxPoints ? gesture::kMaxPoints : data.sampleCounter);
        oled.update(data.connected,
                    data.finger,
                    false,  // Wi-Fi not yet enabled on C6
                    -1,     // USB-powered / battery ADC not yet wired
                    data.gestureRecording,
                    data.posX,
                    data.posY,
                    count,
                    millis());
    }
    delay(10);
}
