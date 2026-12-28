#include "ELink.hpp"
#include "Json.hpp"
#include "Socket.hpp"
#include <algorithm>
#include <array>
#include <deque>
#include <set>
#include <utility>

namespace elink {
namespace {
using Tick=std::uint64_t;
std::string packet(std::string_view kind,std::string_view fields={}) {
    return "{\"protocol\":\"ELink\",\"version\":1,\"type\":"+json::quote(kind)+std::string(fields)+"}";
}
bool packet_type(const json::Fields& f,std::string& kind) {
    std::string protocol; std::uint64_t version=0;
    return json::string(json::field(f,"protocol"),protocol) && protocol=="ELink"
        && json::uint(json::field(f,"version"),version) && version==1
        && json::string(json::field(f,"type"),kind);
}
enum class State { Dialing, Handshake, Active, Dead };
struct Peer {
    net::Socket socket;
    std::uint32_t ip=0;
    bool outgoing=false;
    std::string expected_id;
    std::string id;
    State state=State::Handshake;
    Tick deadline=0, next_ping=0, ping_deadline=0;
    std::uint64_t seq=0, pending_ping=0;
    std::string rx,tx;
    std::size_t sent=0;
};
}

struct ELink::Impl {
    explicit Impl(Config cfg): c(std::move(cfg)) {}
    Config c;
    bool running=false, network_init=false;
    std::string error;
    net::Socket listener, receiver, sender;
    sockaddr_in destination{};
    Tick next_discovery=0;
    std::string discovery;
    std::vector<Peer> peers;
    std::set<std::string> wanted;
    std::deque<Message> messages;
    std::size_t dropped=0, queued_bytes=0;
    std::array<char,4097> io_buffer{}; // Stored on the heap with Impl, not on the ESP32 loop stack.

    bool fail(std::string what) {
        error=std::move(what);
        stop();
        return false;
    }
    bool fail_socket(const char* operation) {
        return fail(std::string(operation)+" failed (socket error "+std::to_string(net::error())+")");
    }
    bool start() {
        if (running) return false;
        error.clear();
        if (!json::valid_id(c.id) || !c.connect_port || !c.search_port || !c.broadcast_ms
            || !c.heartbeat_ms || !c.heartbeat_timeout_ms || !c.connect_timeout_ms
            || !c.handshake_timeout_ms || !c.max_connections || c.max_frame<512
            || c.max_frame>65536 || !c.max_messages || !c.max_receive_bytes) return fail("Invalid E-Link configuration");
        if (!net::init()) return fail("Network initialization failed");
        network_init=true;
        in_addr ip{};
        if (!net::ip(c.broadcast_ip,ip)) return fail("Invalid IPv4 broadcast address");
        destination=net::addr(c.search_port,ip.s_addr);
        listener=net::make(SOCK_STREAM);
        if (!listener) return fail_socket("TCP socket");
#ifdef _WIN32
        if (!net::option(listener.h,SO_EXCLUSIVEADDRUSE,1)) return fail_socket("TCP exclusive bind");
#else
        if (!net::option(listener.h,SO_REUSEADDR,1)) return fail_socket("TCP reuse address");
#endif
        if (!net::bind_port(listener.h,c.connect_port)) return fail_socket("TCP bind");
        if (::listen(listener.h,8)!=0) return fail_socket("TCP listen");
        receiver=net::make(SOCK_DGRAM);
        if (!receiver) return fail_socket("UDP receive socket");
        if (!net::option(receiver.h,SO_REUSEADDR,1)) return fail_socket("UDP reuse address");
        if (!net::bind_port(receiver.h,c.search_port)) return fail_socket("UDP bind");
        sender=net::make(SOCK_DGRAM);
        if (!sender) return fail_socket("UDP send socket");
        if (!net::option(sender.h,SO_BROADCAST,1)) return fail_socket("UDP broadcast");
        discovery=packet("discovery",",\"id\":"+json::quote(c.id)+",\"port\":"+std::to_string(c.connect_port));
        next_discovery=0;
        dropped=0;
        running=true;
        return true;
    }

    void stop() {
        running=false;
        peers.clear();
        listener.reset(); receiver.reset(); sender.reset();
        messages.clear(); queued_bytes=0;
        if (network_init) { net::finish(); network_init=false; }
    }
    ~Impl(){stop();}
    std::size_t active_count() const {
        return static_cast<std::size_t>(std::count_if(peers.begin(),peers.end(),[](const Peer& p){return p.state!=State::Dead;}));
    }
    Peer* active(const std::string& id) {
        for(auto& p:peers) if(p.state==State::Active && p.id==id) return &p;
        return nullptr;
    }
    const Peer* active(const std::string& id) const {
        for(auto& p:peers) if(p.state==State::Active && p.id==id) return &p;
        return nullptr;
    }
    bool pending(const std::string& id) const {
        for(auto& p:peers) if(p.state!=State::Dead && p.expected_id==id) return true;
        return false;
    }
    void kill(Peer& p) {
        p.state=State::Dead; p.socket.reset();
    }
    bool enqueue(Peer& p,const std::string& frame) {
        if (frame.size()>c.max_frame || p.state==State::Dead) return false;
        if (p.sent) { p.tx.erase(0,p.sent); p.sent=0; }
        // Bound queued transmit data even when a remote peer stops reading.
        if (p.tx.size()+frame.size()+1>c.max_frame*2+512) return false;
        p.tx+=frame; p.tx+='\n'; return true;
    }
    void handshake(Peer& p,Tick now) {
        p.state=State::Handshake; p.deadline=now+c.handshake_timeout_ms;
        net::configure_stream(p.socket.h);
        if(!enqueue(p,packet("handshake",",\"id\":"+json::quote(c.id)))) kill(p);
    }
    void dial(const std::string& id,std::uint32_t ip,std::uint16_t port,Tick now) {
        if (active_count()>=c.max_connections) return;
        auto s=net::make(SOCK_STREAM);
        if (!s) return;
        auto a=net::addr(port,ip);
        auto rc=::connect(s.h,reinterpret_cast<sockaddr*>(&a),sizeof(a));
        if(rc!=0 && !net::pending(net::error())) return;
        Peer p; p.socket=std::move(s); p.ip=ip; p.outgoing=true; p.expected_id=id;
        p.state=State::Dialing; p.deadline=now+c.connect_timeout_ms;
        if(rc==0) handshake(p,now);
        peers.emplace_back(std::move(p));
    }
    void accept(Tick now) {
        for(int i=0;i<8;++i) {
            sockaddr_in a{}; net::Len len=sizeof(a);
            net::Socket s(::accept(listener.h,reinterpret_cast<sockaddr*>(&a),&len));
            if (!s) break;
            if(active_count()>=c.max_connections || !net::nonblock(s.h)) continue;
            Peer p; p.socket=std::move(s); p.ip=a.sin_addr.s_addr;
            handshake(p,now);
            peers.emplace_back(std::move(p));
        }
    }

    void discovery_tick(Tick now) {
        if(now>=next_discovery) {
            ::sendto(sender.h,discovery.data(),static_cast<int>(discovery.size()),0,
                     reinterpret_cast<sockaddr*>(&destination),sizeof(destination));
            next_discovery=now+c.broadcast_ms;
        }
        // UDP only discovers addresses. It never resets any heartbeat deadline.
        for(int i=0;i<16;++i) {
            auto& buf=io_buffer; sockaddr_in a{}; net::Len len=sizeof(a);
            auto n=::recvfrom(receiver.h,buf.data(),static_cast<int>(buf.size()),0,reinterpret_cast<sockaddr*>(&a),&len);
            if(n<0) break;
            if(n==0 || static_cast<std::size_t>(n)>=buf.size()) continue;
            json::Fields f; std::string kind,id; std::uint64_t port=0;
            if(!json::object(std::string_view(buf.data(),static_cast<std::size_t>(n)),&f)
               || !packet_type(f,kind) || kind!="discovery"
               || !json::string(json::field(f,"id"),id) || !json::valid_id(id)
               || !json::uint(json::field(f,"port"),port) || !port || port>65535
               || id==c.id || !wanted.count(id) || active(id) || pending(id)) continue;
            dial(id,a.sin_addr.s_addr,static_cast<std::uint16_t>(port),now);
        }
    }

    bool register_peer(Peer& p,std::string id,Tick now) {
        if(id==c.id || !json::valid_id(id)) return false;
        if(p.outgoing && (id!=p.expected_id || !wanted.count(id))) return false;
        auto* old=active(id);
        if(old) {
            // If both peers dial simultaneously, both prefer the connection
            // started by the lexicographically smaller ID.
            if(old->ip!=p.ip) return false;
            const bool prefer_outgoing=c.id<id;
            if(old->outgoing==prefer_outgoing || p.outgoing!=prefer_outgoing) return false;
            kill(*old);
        }
        p.id=std::move(id); p.state=State::Active; p.next_ping=now+c.heartbeat_ms;
        return true;
    }
    bool frame(Peer& p,std::string_view line,Tick now) {
        json::Fields fields; std::string kind;
        if(!json::object(line,&fields)||!packet_type(fields,kind)) return false;
        if(p.state==State::Handshake) {
            std::string id;
            return kind=="handshake" && json::string(json::field(fields,"id"),id)
                && register_peer(p,std::move(id),now);
        }
        if(p.state!=State::Active) return false;
        if(kind=="ping" || kind=="pong") {
            std::uint64_t nonce=0;
            if(!json::uint(json::field(fields,"nonce"),nonce)) return false;
            if(kind=="ping") return enqueue(p,packet("pong",",\"nonce\":"+std::to_string(nonce)));
            if(p.pending_ping && nonce==p.pending_ping) {
                p.pending_ping=0; p.next_ping=now+c.heartbeat_ms;
            }
            return true;
        }
        if(kind=="message") {
            auto data=json::field(fields,"data");
            if(!json::object(data)) return false;
            if(messages.size()<c.max_messages && queued_bytes+data.size()<=c.max_receive_bytes) {
                messages.push_back({p.id,std::string(data)}); queued_bytes+=data.size();
            } else ++dropped;
            return true;
        }
        return false;
    }
    bool flush(Peer& p) {
        if(p.sent==p.tx.size()) {p.tx.clear();p.sent=0;return true;}
        auto n=net::send_bytes(p.socket.h,p.tx.data()+p.sent,
            static_cast<int>(std::min<std::size_t>(p.tx.size()-p.sent,8192)));
        if(n<0) return net::pending(net::error());
        if(n==0) return false;
        p.sent+=static_cast<std::size_t>(n);
        if(p.sent==p.tx.size()) {p.tx.clear();p.sent=0;}
        return true;
    }
    bool read(Peer& p,Tick now) {
        // Limit work per poll so one busy device cannot starve heartbeat.
        for(int batch=0;batch<4;++batch) {
            auto& buf=io_buffer;
            auto n=::recv(p.socket.h,buf.data(),4096,0);
            if(n<0) return net::pending(net::error());
            if(n==0) return false;
            p.rx.append(buf.data(),static_cast<std::size_t>(n));
            std::size_t consumed=0;
            while(true) {
                auto end=p.rx.find('\n',consumed);
                if(end==std::string::npos) break;
                if(end-consumed>c.max_frame || !frame(p,std::string_view(p.rx).substr(consumed,end-consumed),now)) return false;
                consumed=end+1;
            }
            if(consumed) p.rx.erase(0,consumed);
            if(p.rx.size()>c.max_frame) return false;
        }
        return true;
    }
    void tick_peer(Peer& p,Tick now) {
        if(p.state==State::Dead) return;
        if(p.state==State::Dialing) {
            if(now>=p.deadline) {kill(p);return;}
            auto result=net::connected(p.socket.h);
            if(result<0) {kill(p);return;}
            if(result==0) return;
            handshake(p,now);
        }
        if(p.state==State::Dead) return;
        if(!flush(p) || !read(p,now)) {kill(p);return;}
        if(p.state==State::Handshake && now>=p.deadline) {kill(p);return;}
        if(p.state==State::Active) {
            if(p.pending_ping && now>=p.ping_deadline) {kill(p);return;}
            if(!p.pending_ping && now>=p.next_ping) {
                if(++p.seq==0) ++p.seq;
                p.pending_ping=p.seq; p.ping_deadline=now+c.heartbeat_timeout_ms;
                if(!enqueue(p,packet("ping",",\"nonce\":"+std::to_string(p.seq)))) {kill(p);return;}
            }
        }
        if(!flush(p)) kill(p);
    }
    void poll() {
        if(!running) return;
        auto now=net::now();
        accept(now);
        discovery_tick(now);
        for(auto& p:peers) tick_peer(p,now);
        peers.erase(std::remove_if(peers.begin(),peers.end(),[](const Peer& p){return p.state==State::Dead;}),peers.end());
    }
};

ELink::ELink(Config c):impl_(new Impl(std::move(c))){}
ELink::~ELink()=default;
bool ELink::start(){return impl_->start();}
void ELink::stop(){impl_->stop();}
void ELink::poll(){impl_->poll();}
bool ELink::running() const{return impl_->running;}
const std::string& ELink::last_error() const{return impl_->error;}
const std::string& ELink::id() const{return impl_->c.id;}
bool ELink::add_connection(const std::string& id){
    if(!json::valid_id(id)||id==impl_->c.id)return false;
    impl_->wanted.insert(id); return true;
}
bool ELink::disconnect(const std::string& id){
    bool result=impl_->wanted.erase(id)>0;
    for(auto& p:impl_->peers) if(p.state!=State::Dead && (p.id==id||p.expected_id==id)){impl_->kill(p);result=true;}
    return result;
}
bool ELink::is_connected(const std::string& id) const{return impl_->active(id)!=nullptr;}
std::vector<std::string> ELink::get_connections() const{
    std::vector<std::string> result;
    for(auto& p:impl_->peers) if(p.state==State::Active)result.push_back(p.id);
    std::sort(result.begin(),result.end());return result;
}
std::vector<std::string> ELink::get_wanted_connections() const{return {impl_->wanted.begin(),impl_->wanted.end()};}
bool ELink::send(const std::string& id,const std::string& data){
    // Raw CR/LF is not allowed inside a line-delimited frame; Python json.dumps
    // and normal compact JSON serializers escape them in strings.
    if(data.size()>impl_->c.max_frame || data.find_first_of("\r\n")!=std::string::npos || !json::object(data))return false;
    auto* p=impl_->active(id);
    return p && impl_->enqueue(*p,packet("message",",\"data\":"+data));
}
std::optional<Message> ELink::receive(){
    if(impl_->messages.empty())return std::nullopt;
    auto result=std::move(impl_->messages.front());impl_->queued_bytes-=result.json.size();impl_->messages.pop_front();return result;
}
std::size_t ELink::dropped_messages() const{return impl_->dropped;}
}
