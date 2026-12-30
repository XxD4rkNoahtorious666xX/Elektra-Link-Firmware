#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// This POD crosses the FreeRTOS queue without owning memory.
struct RfidUid {
    uint8_t size=0;
    uint8_t bytes[10]={};
};
inline bool validRfidUid(const RfidUid& uid) {
    return uid.size==4||uid.size==7||uid.size==10;
}
// Buffer must fit 20 hex digits plus NUL. Old MicroPython anticoll()
// returned 4 UID bytes + their XOR checksum (BCC), not just the UID.
inline bool formatRfidUid(const RfidUid& uid,bool legacy,char (&out)[21]) {
    out[0]=0;
    if(!validRfidUid(uid)||(legacy&&uid.size!=4))return false;
    const char hex[]="0123456789ABCDEF";
    uint8_t bcc=0;
    size_t n=0;
    for(size_t j=0;j<uid.size;j++){
        uint8_t b=uid.bytes[j];bcc^=b;
        out[n++]=hex[b>>4];out[n++]=hex[b&15];
    }
    if(legacy){out[n++]=hex[bcc>>4];out[n++]=hex[bcc&15];}
    out[n]=0;
    return true;
}

// One card at a time. Re-arm only after a continuous absence, not a single
// failed read or a collision. This suppresses repeats while a card is held.
class RfidPresence {
    bool latched_=false, missing_=false;
    uint32_t missingSince_=0;
public:
    static constexpr uint32_t absenceMs=400;
    bool seen(const RfidUid& uid) {
        missing_=false;
        if(!validRfidUid(uid)||latched_)return false;
        latched_=true;
        return true;
    }
    void absent(uint32_t now) {
        if(!latched_)return;
        if(!missing_){missing_=true;missingSince_=now;}
        else if(uint32_t(now-missingSince_)>=absenceMs){latched_=false;missing_=false;}
    }
    void uncertain(){missing_=false;}
    bool present()const{return latched_;}
};
