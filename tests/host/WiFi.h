#pragma once
#include "Arduino.h"
#include <arpa/inet.h>
class IPAddress {
    in_addr addr_{};
public:
    bool fromString(const char* s) { return inet_pton(AF_INET,s,&addr_)==1; }
    String toString() const {
        char b[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET,&addr_,b,sizeof(b));
        return b;
    }
    uint8_t operator[](size_t i) const { return reinterpret_cast<const uint8_t*>(&addr_)[i]; }
};
