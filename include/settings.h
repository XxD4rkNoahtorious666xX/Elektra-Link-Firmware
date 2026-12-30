#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "button.h"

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
constexpr int SAFE_PINS[] = {4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,21};
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr const char* CHIP = "ESP32-C3";
constexpr int SAFE_PINS[] = {3,4,5,6,7,10};
#elif defined(CONFIG_IDF_TARGET_ESP32)
constexpr const char* CHIP = "ESP32";
constexpr int SAFE_PINS[] = {0,4,13,14,18,19,21,22,23,25,26,27,32,33};
#else
#error Unsupported ESP32 chip
#endif
constexpr size_t SAFE_PIN_COUNT = sizeof(SAFE_PINS)/sizeof(SAFE_PINS[0]);

struct Target {
    String key, name, ip, peer, token;
    bool useELink = false;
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
// Only output-capable pins from the existing whitelist. Exclude GPIO0
// (BOOT) and GPIO4 on original ESP32 to avoid using boot-sensitive pins.
inline bool safeOutputPin(int pin) {
#if defined(CONFIG_IDF_TARGET_ESP32)
    if(pin==0 || pin==4) return false;
#endif
    for(int p:SAFE_PINS) if(p==pin) return true;
    return false;
}
struct Output {
    int pin=-1;
    String id;
    bool activeLow=false;

};
struct Settings {
    String name, hostname, ssid, wifiPassword, adminPassword;
    bool adminEnabled = false;
    String elinkId;
    uint16_t searchPort = 25001, elinkPort = 15000;
    size_t targetCount = 0;
    Target targets[MAX_TARGETS];
    size_t outputCount = 0;
    Output outputs[MAX_OUTPUTS];
    String outputToken;
    size_t count = 0;
    Input inputs[MAX_INPUTS];

    bool hasELink() const {
        if(outputCount) return true;
        for(size_t j=0;j<targetCount;j++) if(targets[j].useELink) return true;
        return false;
    }
    bool hasTcp() const {
        for(size_t j=0;j<targetCount;j++) if(!targets[j].useELink) return true;
        return false;
    }
};

bool validCommand(JsonVariantConst value, String& encoded, String& error);
bool parseSettings(JsonVariantConst value, Settings& out, String& error);
void encodeSettings(const Settings& s, JsonDocument& d, bool secrets);
bool transportChanged(const Settings& before, const Settings& after);
void defaultTarget(Settings& s);
void preserveTargetTokens(JsonDocument& d, const Settings& current);
