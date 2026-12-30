#pragma once
#include <cstdint>
#include <cstring>

// POD snapshot, copied under a short FreeRTOS critical section. A mismatch
// (e.g. a reconfigured target) must never attribute activity to a new target.
enum class TcpPhase : uint8_t { Idle, Connecting, Connected };
enum class TcpOutcome : uint8_t { None, Expired, NoWifi, ConnectFailed, Incomplete, NoReply, Reply };
struct TcpActivity {
    char key[25]{}, ip[16]{};
    uint16_t port=0;
    TcpPhase phase=TcpPhase::Idle;
    TcpOutcome outcome=TcpOutcome::None;
    uint32_t completedAt=0;
};
inline bool sameTcpEndpoint(const TcpActivity& a,const char* key,const char* ip,uint16_t port) {
    return a.port==port && std::strcmp(a.key,key)==0 && std::strcmp(a.ip,ip)==0;
}
inline void noteTcpActivity(TcpActivity& a,const char* key,const char* ip,uint16_t port,
                            TcpPhase phase,TcpOutcome outcome,uint32_t now) {
    if(!sameTcpEndpoint(a,key,ip,port)) {
        a=TcpActivity{};
        std::strncpy(a.key,key,sizeof(a.key)-1);
        std::strncpy(a.ip,ip,sizeof(a.ip)-1);
        a.port=port;
    }
    a.phase=phase;
    if(outcome!=TcpOutcome::None){a.outcome=outcome;a.completedAt=now;}
}
inline const char* tcpPhaseName(TcpPhase phase) {
    switch(phase) {
        case TcpPhase::Connecting:return "connecting";
        case TcpPhase::Connected:return "connected";
        default:return "idle";
    }
}
inline const char* tcpOutcomeName(TcpOutcome outcome) {
    switch(outcome) {
        case TcpOutcome::Expired:return "expired";
        case TcpOutcome::NoWifi:return "no_wifi";
        case TcpOutcome::ConnectFailed:return "connect_failed";
        case TcpOutcome::Incomplete:return "incomplete";
        case TcpOutcome::NoReply:return "no_reply";
        case TcpOutcome::Reply:return "reply";
        default:return "none";
    }
}
