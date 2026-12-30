#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "button.h"
#include "wifi_modes.h"

constexpr size_t MAX_CONFIG = 6144;
constexpr size_t MAX_MESSAGE = 768;
constexpr size_t MAX_INPUTS = 8;
constexpr size_t MAX_TARGETS = 8;
constexpr size_t MAX_OUTPUTS = 8;
constexpr size_t MAX_ELINK_TARGETS = 4;
using TargetMask = uint16_t;
constexpr TargetMask targetBit(size_t index) { return TargetMask(1U << index); }

#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr const char* CHIP = "ESP32-S3";
inline constexpr int SAFE_PINS[] = {4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,21};
inline constexpr auto& SAFE_OUTPUT_PINS = SAFE_PINS;
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr const char* CHIP = "ESP32-C3";
inline constexpr int SAFE_PINS[] = {3,4,5,6,7,10};
inline constexpr auto& SAFE_OUTPUT_PINS = SAFE_PINS;
#elif defined(CONFIG_IDF_TARGET_ESP32)
constexpr const char* CHIP = "ESP32";
inline constexpr int SAFE_PINS[] = {0,4,13,14,18,19,21,22,23,25,26,27,32,33};
// GPIO2 is an opt-in output only; avoid selecting it as the default.
inline constexpr int SAFE_OUTPUT_PINS[] = {13,14,18,19,21,22,23,25,26,27,32,33,2};
#else
#error Unsupported ESP32 chip
#endif
constexpr size_t SAFE_PIN_COUNT = sizeof(SAFE_PINS)/sizeof(SAFE_PINS[0]);

struct Target {
    String key, name, ip, peer, token;
    bool useELink = false, useLocal = false;
    uint16_t port = 12000;
};
struct Input {
    int pin = -1;
    String name;
    ButtonMode mode = ButtonMode::Press;
    uint32_t debounce = 35, hold = 800;
    String press, longPress, release;
    TargetMask targets = 0;
};
// Use the same output-only whitelist for validation and status/API listing.
inline bool safeOutputPin(int pin) {
    for(int p:SAFE_OUTPUT_PINS) if(p==pin) return true;
    return false;
}
struct Output {
    int pin=-1;
    String id;
    bool activeLow=false;

};
// Fixed wiring matches the user's existing ESP32 MicroPython installation.
#if defined(CONFIG_IDF_TARGET_ESP32)
constexpr bool RFID_SUPPORTED=true;
#else
constexpr bool RFID_SUPPORTED=false;
#endif
constexpr int RFID_SCK=18, RFID_MOSI=23, RFID_MISO=19, RFID_CS=5, RFID_RST=22;
inline bool rfidReservedPin(int pin) {
    return pin==RFID_SCK||pin==RFID_MOSI||pin==RFID_MISO||pin==RFID_CS||pin==RFID_RST;
}
struct RfidSettings {
    bool enabled=false, legacyUid=true;
    TargetMask targets=0;
};
struct Settings {
    String name, hostname, ssid, wifiPassword, adminPassword;
    bool adminEnabled = false;
    WifiMode wifiMode=WifiMode::Automatic;
    String apSsid, apPassword="elink1234", apAddress="192.168.4.1";
    String elinkId;
    uint16_t searchPort = 25001, elinkPort = 15000;
    size_t targetCount = 0;
    Target targets[MAX_TARGETS];
    size_t outputCount = 0;
    Output outputs[MAX_OUTPUTS];
    String outputToken;
    RfidSettings rfid;
    size_t count = 0;
    Input inputs[MAX_INPUTS];

    bool hasELink() const {
        if(outputCount) return true;
        for(size_t j=0;j<targetCount;j++) if(targets[j].useELink) return true;
        return false;
    }
    bool hasTcp() const {
        for(size_t j=0;j<targetCount;j++) if(!targets[j].useELink && !targets[j].useLocal) return true;
        return false;
    }
};

bool validCommand(JsonVariantConst value, String& encoded, String& error);
bool parseSettings(JsonVariantConst value, Settings& out, String& error);
void encodeSettings(const Settings& s, JsonDocument& d, bool secrets);
bool transportChanged(const Settings& before, const Settings& after);
void defaultTarget(Settings& s);
void preserveTargetTokens(JsonDocument& d, const Settings& current);
void encodeRfidSettings(const Settings& s, JsonObject out);
void preserveRfidSettings(JsonDocument& d,const Settings& current);
