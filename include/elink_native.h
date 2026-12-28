#pragma once
// Single owner: the Arduino main loop. The real library manages discovery,
// handshake, heartbeats and the TCP connections for all E-Link destinations.
#include <ELink.hpp>
#include <esp_system.h>
#include "elink_request.h"

static std::unique_ptr<elink::ELink> nativeLink;
static uint32_t nativeNextStart=0, nativeNonce=0, nativeSeq=0;
static TargetMask nativeConnected=0;
static String nativeError;
static IPAddress nativeIp;
constexpr size_t MAX_NATIVE_PENDING=24;
constexpr uint32_t NATIVE_REPLY_TIMEOUT=8000;
struct NativePending {
    String id;
    String label;
    size_t target=0;
    uint32_t sent=0;
};
static NativePending nativePending[MAX_NATIVE_PENDING];

static bool nativeBusy() {
    for(const auto& p:nativePending) if(p.id.length()) return true;
    return false;
}
static void nativeUnknown(NativePending& p,const char* reason) {
    if(!p.id.length()) return;
    logLine(p.label+" | "+reason+" Status ukjent; ingen automatisk gjentakelse.");
    p.id=""; p.label="";
}
static bool nativeTargetConnected(size_t j) {
    return j<cfg.targetCount && cfg.targets[j].useELink && (nativeConnected & targetBit(j));
}
static void stopNative() {
    if(nativeLink) {nativeLink->stop();nativeLink.reset();}
    if(nativeConnected) logLine("E-Link-forbindelser frakoblet.");
    nativeConnected=0;
    for(auto& p:nativePending) nativeUnknown(p,"E-Link-forbindelsen er brutt.");
    nativeNextStart=millis();
}
static void pollNative() {
    if(!cfg.hasELink() || WiFi.status()!=WL_CONNECTED || apActive || restartPending) {
        if(nativeLink) stopNative();
        return;
    }
    const uint32_t now=millis();
    if(nativeLink && nativeIp!=WiFi.localIP()) stopNative();
    if(!nativeLink) {
        if(int32_t(now-nativeNextStart)<0) return;
        nativeNextStart=now+5000;
        elink::Config config;
        config.id=cfg.elinkId.c_str();
        config.search_port=cfg.searchPort;
        config.connect_port=cfg.elinkPort;
        config.broadcast_ms=2000;
        config.max_connections=MAX_ELINK_TARGETS;
        config.max_messages=12;
        config.max_receive_bytes=12288;
        nativeLink.reset(new(std::nothrow) elink::ELink(std::move(config)));
        if(!nativeLink) {nativeError="For lite minne.";logLine(nativeError);return;}
        bool valid=true;
        for(size_t j=0;j<cfg.targetCount;j++)
            if(cfg.targets[j].useELink && !nativeLink->add_connection(cfg.targets[j].peer.c_str())) valid=false;
        if(!valid || !nativeLink->start()) {
            nativeError=nativeLink->last_error().c_str();
            if(!nativeError.length()) nativeError="Ugyldig mottaker-ID.";
            logLine("E-Link oppstart: "+nativeError);
            nativeLink.reset();
            return;
        }
        nativeIp=WiFi.localIP(); nativeError="";
        logLine("E-Link søker etter konfigurerte mål på UDP "+String(cfg.searchPort));
    }
    nativeLink->poll();
    for(unsigned count=0;count<8;++count) {
        auto message=nativeLink->receive();
        if(!message) break;
        String id,detail; bool success=false;
        if(!parseELinkReply(message->json.c_str(),id,success,detail)) continue;
        for(auto& p:nativePending) {
            if(!p.id.length() || p.id!=id || p.target>=cfg.targetCount ||
               message->sender!=cfg.targets[p.target].peer.c_str()) continue;
            String clean;
            for(size_t j=0;j<detail.length() && j<180;++j)
                clean+=uint8_t(detail[j])<32?' ':detail[j];
            logLine(p.label+(success?" | E-Link OK: ":" | E-Link FEIL: ")+clean);
            p.id=""; p.label="";
            break;
        }
    }
    TargetMask connected=0;
    for(size_t j=0;j<cfg.targetCount;j++) {
        const Target& t=cfg.targets[j];
        if(!t.useELink) continue;
        if(nativeLink->is_connected(t.peer.c_str())) connected|=targetBit(j);
        if(bool(connected&targetBit(j))!=bool(nativeConnected&targetBit(j)))
            logLine(t.name+((connected&targetBit(j))?" | E-Link tilkoblet: ":" | E-Link frakoblet: ")+t.peer);
    }
    nativeConnected=connected;
    for(auto& p:nativePending) {
        if(!p.id.length()) continue;
        if(!nativeTargetConnected(p.target)) nativeUnknown(p,"Mottaker frakoblet.");
        else if(uint32_t(now-p.sent)>=NATIVE_REPLY_TIMEOUT) nativeUnknown(p,"Ingen bekreftelse fra mottaker.");
    }
}
static bool sendNative(size_t target,const String& command,const String& label,String& error) {
    const Target& t=cfg.targets[target];
    if(!nativeLink || !nativeLink->is_connected(t.peer.c_str())) {
        error="E-Link venter på "+t.peer+".";
        return false;
    }
    NativePending* slot=nullptr;
    for(auto& p:nativePending) if(!p.id.length()) {slot=&p;break;}
    if(!slot) {error="For mange ventende E-Link-svar.";return false;}
    if(!nativeNonce) nativeNonce=esp_random() | 1U;
    char id[24];
    snprintf(id,sizeof(id),"%08lX-%08lX",(unsigned long)nativeNonce,(unsigned long)++nativeSeq);
    String payload;
    if(!makeELinkRequest(command,id,t.token,payload)) {error="Kunne ikke bygge E-Link-kommando.";return false;}
    if(!nativeLink->send(t.peer.c_str(),payload.c_str())) {error="E-Link sendekø kunne ikke ta imot kommandoen.";return false;}
    slot->id=id; slot->label=label;slot->target=target;slot->sent=millis();
    logLine(label+" | E-Link lagt i kø (venter på svar).");
    return true;
}
