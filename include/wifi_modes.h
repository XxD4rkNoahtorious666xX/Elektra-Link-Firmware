#pragma once
#include <cstdint>
#include <initializer_list>
enum class WifiMode : uint8_t { Automatic, STA, AP, Both };
inline const char* wifiModeName(WifiMode mode) {
    switch(mode) {
        case WifiMode::STA:return "sta";
        case WifiMode::AP:return "ap";
        case WifiMode::Both:return "ap_sta";
        default:return "auto";
    }
}
inline bool wantsSta(WifiMode mode) {return mode!=WifiMode::AP;}
inline bool wantsAp(WifiMode mode,bool staConnected) {
    return mode==WifiMode::AP || mode==WifiMode::Both || (mode==WifiMode::Automatic && !staConnected);
}
constexpr uint32_t AP_MASK=0xffffff00u;
inline bool networkOverlap(uint32_t a,uint32_t am,uint32_t b,uint32_t bm) {
    const uint32_t common=am&bm;
    return (a&common)==(b&common);
}
inline uint32_t directedBroadcast(uint32_t ip,uint32_t mask) {return ip|~mask;}
inline bool validAPAddress(uint32_t ip) {
    bool privateAddress=(ip>>24)==10 || (ip&0xfff00000u)==0xac100000u || (ip&0xffff0000u)==0xc0a80000u;
    return privateAddress && (ip&0xff)!=0 && (ip&0xff)!=255;
}
// Select a nonoverlapping /24 if AP+STA is connected to an overlapping LAN.
inline uint32_t chooseAPAddress(uint32_t preferred,uint32_t staIP,uint32_t staMask) {
    if(!staIP || !networkOverlap(preferred,AP_MASK,staIP,staMask))return preferred;
    for(uint32_t candidate:{0xc0a80501u,0xc0a86401u,0xac100401u,0x0a2a0401u})
        if(!networkOverlap(candidate,AP_MASK,staIP,staMask))return candidate;
    return 0;
}
