#pragma once
// Single owner: the Arduino main loop. The real library manages discovery,
// handshake, native keepalive and the TCP connections for all E-Link destinations.
#include <ELink.hpp>
#include <Socket.hpp>
#include <Wire.hpp>
#include <esp_system.h>
#include "elink_request.h"
#include "elink_stream.h"

static std::unique_ptr<elink::ELink> nativeLink;
static uint32_t nativeNextStart=0, nativeNonce=0, nativeSeq=0;
static TargetMask nativeConnected=0;
static String nativeError;
static NetworkSnapshot nativeNetwork;
static uint32_t nextAPAdvertise=0;
constexpr size_t MAX_NATIVE_PENDING=24;
constexpr uint32_t NATIVE_REPLY_TIMEOUT=8000;
struct NativePending {
    String id;
    String label;
    size_t target=0;
    uint32_t sent=0;
    uint64_t session=0;
};
static NativePending nativePending[MAX_NATIVE_PENDING];
static ELinkReplyStream nativeStreams[MAX_ELINK_TARGETS];
static size_t targetForPeer(const std::string& sender) {
    for(size_t j=0;j<cfg.targetCount;j++)
        if(cfg.targets[j].useELink && sender==cfg.targets[j].peer.c_str())return j;
    return cfg.targetCount;
}
// Reply using the same session; receiving commands and replies shares the
// stream but JSON request/response shapes distinguish them.
static void receiveOutput(const elink::Event& event,const char* line) {
    JsonDocument request;
    if(deserializeJson(request,line) || !request.is<JsonObject>() ||
       !request["request_id"].is<const char*>() || !request["command"].is<const char*>() ||
       !request["success"].isNull())return;
    auto requestId=request["request_id"].as<JsonString>();
    if(!requestId.size() || requestId.size()>128 ||
       nativeLink->get_session(event.sender)!=event.session)return;
    size_t index=0;bool active=false;String error;
    bool ok=resolveOutputRequest(cfg,request.as<JsonVariantConst>(),index,active,error);
    if(ok) {
        driveOutput(index,active,event.session);
        logLine(cfg.outputs[index].id+(active?" | PÅ fra ":" | AV fra ")+String(event.sender.c_str()));
    }
    JsonDocument reply;
    reply["request_id"]=request["request_id"];
    reply["success"]=ok;
    if(ok)reply["result"]=true;else reply["error"]=error;
    String encoded;serializeJson(reply,encoded);encoded+='\n';
    nativeLink->send(event.sender,std::string_view(encoded.c_str(),encoded.length()),event.session);
}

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
    remoteOutputsOff();
    for(auto& stream:nativeStreams) stream=ELinkReplyStream{};
    for(auto& p:nativePending) nativeUnknown(p,"E-Link-forbindelsen er brutt.");
    nativeNextStart=millis();
}
static void pollNative() {
    const auto network=networkSnapshot();
    if(!cfg.hasELink() || (!network.sta&&!network.ap) || restartPending) {
        if(nativeLink) stopNative();
        return;
    }
    const uint32_t now=millis();
    if(nativeLink && nativeNetwork!=network) stopNative();
    if(!nativeLink) {
        if(int32_t(now-nativeNextStart)<0) return;
        nativeNextStart=now+5000;
        elink::Config config;
        config.id=cfg.elinkId.c_str();
        const auto broadcast=network.sta?directedBroadcast(network.sta,network.mask):directedBroadcast(network.ap,AP_MASK);
        config.broadcast_ip=ipFromValue(broadcast).toString().c_str();
        config.search_port=cfg.searchPort;
        config.connect_port=cfg.elinkPort;
        config.broadcast_ms=2000;
        config.max_connections=MAX_ELINK_TARGETS;
        config.max_receive_events=48;
        config.max_send_bytes=8192;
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
        nativeNetwork=network;nextAPAdvertise=now;nativeError="";
        logLine(String("E-Link søker etter konfigurerte mål på UDP ")+std::to_string(cfg.searchPort).c_str());
    }
    // E-Link 0.3.0 sends to one broadcast address. In dual mode also
    // advertise using the library's own wire format on the AP subnet.
    if(network.sta&&network.ap&&int32_t(now-nextAPAdvertise)>=0){
        nextAPAdvertise=now+2000;
        auto sock=elink::net::make(SOCK_DGRAM);
        if(sock&&elink::net::option(sock.h,SO_BROADCAST,1)){
            auto source=elink::net::addr(0,htonl(network.ap));
            auto dst=elink::net::addr(cfg.searchPort,htonl(directedBroadcast(network.ap,AP_MASK)));
            const auto data=elink::wire::advertise(cfg.elinkId.c_str(),cfg.elinkPort);
            if(::bind(sock.h,reinterpret_cast<const sockaddr*>(&source),sizeof(source))==0)
                ::sendto(sock.h,data.data(),data.size(),0,reinterpret_cast<const sockaddr*>(&dst),sizeof(dst));
        }
    }
    nativeLink->poll();
    // Lifecycle events and bytes are consumed from the same ordered queue.
    // Each destination has its own stream decoder and pending session IDs.
    for(unsigned count=0;count<64;++count) {
        auto event=nativeLink->receive_event();
        if(!event) break;
        const size_t j=targetForPeer(event->sender);
        // A receiver may accept any peer. Access to its GPIO is checked
        // only when a command arrives, using the configured receiver token.
        // An input-only device still accepts only its configured targets.
        const bool known=j<cfg.targetCount || cfg.outputCount>0;
        if(!known) {
            if(event->kind==elink::EventKind::Connected &&
               nativeLink->get_session(event->sender)==event->session)
                nativeLink->disconnect(event->sender);
            continue;
        }
        ELinkReplyStream* stream=nullptr;
        for(auto& s:nativeStreams)if(s.session()==event->session){stream=&s;break;}
        if(event->kind==elink::EventKind::Connected) {
            if(!stream)for(auto& s:nativeStreams)if(!s.session()){stream=&s;break;}
            if(stream)stream->reset(event->session);
            else if(nativeLink->get_session(event->sender)==event->session)
                nativeLink->disconnect(event->sender);
        } else if(event->kind==elink::EventKind::Disconnected) {
            if(stream)stream->reset();
            releaseOutputs(event->session);
            for(auto& p:nativePending)
                if(p.target==j && p.session==event->session)
                    nativeUnknown(p,"Mottaker frakoblet.");
        } else if(stream) {
            stream->feed(event->session,event->data,[&](const char* line) {
                String id,detail; bool success=false;
                if(!parseELinkReply(line,id,success,detail)) {
                    receiveOutput(*event,line);
                    return;
                }
                if(j>=cfg.targetCount)return;
                for(auto& p:nativePending) {
                    if(!p.id.length() || p.id!=id || p.target!=j ||
                       p.session!=event->session) continue;
                    String clean;
                    for(size_t k=0;k<detail.length() && k<180;++k)
                        clean+=uint8_t(detail[k])<32?' ':detail[k];
                    logLine(p.label+(success?" | E-Link OK: ":" | E-Link FEIL: ")+clean);
                    p.id=""; p.label="";
                    break;
                }
            });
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
        if(p.target>=cfg.targetCount || !nativeTargetConnected(p.target) ||
           nativeLink->get_session(cfg.targets[p.target].peer.c_str())!=p.session)
            nativeUnknown(p,"Mottaker frakoblet.");
        else if(uint32_t(now-p.sent)>=NATIVE_REPLY_TIMEOUT) nativeUnknown(p,"Ingen bekreftelse fra mottaker.");
    }
}
static bool sendNative(size_t target,const String& command,const String& label,String& error) {
    const Target& t=cfg.targets[target];
    const auto session=nativeLink?nativeLink->get_session(t.peer.c_str()):std::nullopt;
    if(!session) {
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
    if(!nativeLink->send(t.peer.c_str(),std::string_view(payload.c_str(),payload.length()),*session)) {error="E-Link sendekø kunne ikke ta imot kommandoen.";return false;}
    slot->id=id; slot->label=label;slot->target=target;slot->sent=millis();slot->session=*session;
    logLine(label+" | E-Link lagt i kø (venter på svar).");
    return true;
}
