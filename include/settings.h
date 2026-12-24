#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "button.h"

constexpr size_t MAX_CONFIG = 6144;
constexpr size_t MAX_MESSAGE = 768;
constexpr size_t MAX_INPUTS = 8;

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

struct Input {
    int pin = -1;
    String name;
    ButtonMode mode = ButtonMode::Press;
    uint32_t debounce = 35, hold = 800;
    String press, longPress, release; // complete EKS JSON arrays, compact and validated
};

struct Settings {
    String name, hostname, ssid, wifiPassword, adminPassword, serverIp;
    bool adminEnabled = false;
    uint16_t port = 12000;
    size_t count = 0;
    Input inputs[MAX_INPUTS];
};

bool validCommand(JsonVariantConst value, String& encoded, String& error);
bool parseSettings(JsonVariantConst value, Settings& out, String& error);
void encodeSettings(const Settings& s, JsonDocument& d, bool secrets);
