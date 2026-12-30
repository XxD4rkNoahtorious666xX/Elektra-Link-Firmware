#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// ECS application envelope, not a separate E-Link protocol implementation.
// The vendored E-Link library owns discovery, handshake, TCP stream and native keepalive. Requests end in LF.
bool makeELinkRequest(const String& command, const char* requestId,
                      const String& token, String& payload);
bool parseELinkReply(const char* payload, String& requestId,
                     bool& success, String& detail);
