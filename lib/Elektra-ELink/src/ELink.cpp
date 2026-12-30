#include "ELink.hpp"
#include "Wire.hpp"
#include "Socket.hpp"
#include <algorithm>
#include <array>
#include <deque>
#include <set>
#include <utility>

namespace elink {
namespace {
using Tick=std::uint64_t;
enum class State { Dialing, Handshake, Active, Dead };
struct Peer {
    net::Socket socket;
    std::uint32_t ip=0;
    bool outgoing=false;
    std::string expected_id;
    std::string id;
    State state=State::Handshake;
    Tick deadline=0;
    std::uint64_t session=0;
    std::string handshake_rx, tx;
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
    std::deque<Event> events;
    std::size_t queued_bytes=0, round_robin=0;
    std::uint64_t next_session=0;
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
    std::array<char,4096> io_buffer{};
#else
    std::array<char,16384> io_buffer{};
#endif

    bool fail(std::string what) {error=std::move(what);stop();return false;}
    bool fail_socket(const char* op) {
        return fail(std::string(op)+" failed (socket error "+std::to_string(net::error())+")");
    }
    bool start() {
        if(running) return false;
        error.clear();
        if(!wire::valid_id(c.id) || !c.connect_port || !c.search_port || !c.broadcast_ms ||
           !c.connect_timeout_ms || !c.handshake_timeout_ms || !c.max_connections ||
           !c.max_send_bytes || !c.max_receive_bytes || c.max_receive_events<3 ||
           !c.keepalive_idle || c.keepalive_idle>3600 ||
           !c.keepalive_interval || c.keepalive_interval>3600 ||
           !c.keepalive_count || c.keepalive_count>100) return fail("Invalid E-Link configuration");
        if(!net::init()) return fail("Network initialization failed");
        network_init=true;
        in_addr ip{};
        if(!net::ip(c.broadcast_ip,ip)) return fail("Invalid IPv4 broadcast address");
        destination=net::addr(c.search_port,ip.s_addr);
        listener=net::make(SOCK_STREAM);
        if(!listener) return fail_socket("TCP socket");
#ifdef _WIN32
        if(!net::option(listener.h,SO_EXCLUSIVEADDRUSE,1)) return fail_socket("TCP exclusive bind");
#else
        if(!net::option(listener.h,SO_REUSEADDR,1)) return fail_socket("TCP reuse address");
#endif
        if(!net::bind_port(listener.h,c.connect_port)) return fail_socket("TCP bind");
        if(::listen(listener.h,8)!=0) return fail_socket("TCP listen");
        receiver=net::make(SOCK_DGRAM);
        if(!receiver) return fail_socket("UDP receive socket");
        if(!net::option(receiver.h,SO_REUSEADDR,1)) return fail_socket("UDP reuse address");
        if(!net::bind_port(receiver.h,c.search_port)) return fail_socket("UDP bind");
        sender=net::make(SOCK_DGRAM);
        if(!sender) return fail_socket("UDP send socket");
        if(!net::option(sender.h,SO_BROADCAST,1)) return fail_socket("UDP broadcast");
        discovery=wire::advertise(c.id,c.connect_port);
        next_discovery=0;
        round_robin=0;
        running=true;
        return true;
    }
    void stop() {
        running=false;
        peers.clear();
        listener.reset();receiver.reset();sender.reset();
        events.clear();queued_bytes=0;
        if(network_init){net::finish();network_init=false;}
    }
    ~Impl(){stop();}
    std::size_t socket_count() const {
        return static_cast<std::size_t>(std::count_if(peers.begin(),peers.end(),[](const Peer& p){return p.state!=State::Dead;}));
    }
    std::size_t active_count() const {
        return static_cast<std::size_t>(std::count_if(peers.begin(),peers.end(),[](const Peer& p){return p.state==State::Active;}));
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
    // Reserve one event slot for each active peer's eventual disconnect.
    bool event_space(std::size_t extra) const {
        const auto reserved=active_count();
        if(reserved>c.max_receive_events || events.size()>c.max_receive_events-reserved) return false;
        return extra<=c.max_receive_events-reserved-events.size();
    }
    void kill(Peer& p) {
        if(p.state==State::Active) {
            // Admission/read preserve capacity for this ordered lifecycle event.
            events.push_back({EventKind::Disconnected,p.id,p.session,{}});
        }
        p.state=State::Dead;p.socket.reset();
    }
    bool handshake(Peer& p,Tick now) {
        p.state=State::Handshake;p.deadline=now+c.handshake_timeout_ms;
        if(!net::configure_stream(p.socket.h,c.keepalive_idle,c.keepalive_interval,c.keepalive_count)) {
            kill(p);return false;
        }
        p.tx=wire::handshake(c.id);p.sent=0;
        return true;
    }
    void dial(const std::string& id,std::uint32_t ip,std::uint16_t port,Tick now) {
        if(socket_count()>=c.max_connections || !event_space(2)) return;
        auto s=net::make(SOCK_STREAM);
        if(!s) return;
        auto a=net::addr(port,ip);
        auto rc=::connect(s.h,reinterpret_cast<sockaddr*>(&a),sizeof(a));
        if(rc!=0 && !net::pending(net::error())) return;
        Peer p;p.socket=std::move(s);p.ip=ip;p.outgoing=true;p.expected_id=id;
        p.state=State::Dialing;p.deadline=now+c.connect_timeout_ms;
        if(rc==0 && !handshake(p,now)) return;
        peers.emplace_back(std::move(p));
    }
    void accept(Tick now) {
        for(int i=0;i<8;++i) {
            sockaddr_in a{};net::Len len=sizeof(a);
            net::Socket s(::accept(listener.h,reinterpret_cast<sockaddr*>(&a),&len));
            if(!s) break;
            if(socket_count()>=c.max_connections || !event_space(2) || !net::nonblock(s.h)) continue;
            Peer p;p.socket=std::move(s);p.ip=a.sin_addr.s_addr;
            if(handshake(p,now)) peers.emplace_back(std::move(p));
        }
    }
    void discovery_tick(Tick now) {
        if(now>=next_discovery) {
            ::sendto(sender.h,discovery.data(),static_cast<int>(discovery.size()),0,
                     reinterpret_cast<sockaddr*>(&destination),sizeof(destination));
            next_discovery=now+c.broadcast_ms;
        }
        for(int i=0;i<16;++i) {
            sockaddr_in a{};net::Len len=sizeof(a);
            auto n=::recvfrom(receiver.h,io_buffer.data(),static_cast<int>(io_buffer.size()),0,
                              reinterpret_cast<sockaddr*>(&a),&len);
            if(n<0) break;
            std::string id;std::uint16_t port=0;
            if(!wire::parse_advertisement(std::string_view(io_buffer.data(),static_cast<std::size_t>(n)),id,port)
               || id==c.id || !wanted.count(id) || active(id) || pending(id)) continue;
            dial(id,a.sin_addr.s_addr,port,now);
        }
    }
    bool register_peer(Peer& p,std::string id) {
        if(id==c.id || !wire::valid_id(id)) return false;
        if(p.outgoing && (id!=p.expected_id || !wanted.count(id))) return false;
        if(!event_space(2)) return false;
        auto* old=active(id);
        if(old) {
            if(old->ip!=p.ip) return false;
            const bool prefer_outgoing=c.id<id;
            if(old->outgoing==prefer_outgoing || p.outgoing!=prefer_outgoing) return false;
            kill(*old);
        }
        p.id=std::move(id);p.state=State::Active;
        if(++next_session==0) ++next_session;
        p.session=next_session;
        events.push_back({EventKind::Connected,p.id,p.session,{}});
        return true;
    }
    bool flush(Peer& p) {
        if(p.sent==p.tx.size()){p.tx.clear();p.sent=0;return true;}
        auto n=net::send_bytes(p.socket.h,p.tx.data()+p.sent,
             static_cast<int>(std::min<std::size_t>(p.tx.size()-p.sent,16384)));
        if(n<0) return net::pending(net::error());
        if(n==0) return false;
        p.sent+=static_cast<std::size_t>(n);
        if(p.sent==p.tx.size()){p.tx.clear();p.sent=0;}
        return true;
    }
    bool read_handshake(Peer& p) {
        // Read exactly the header and ID; never consume application bytes here.
        for(int i=0;i<2 && p.state==State::Handshake;++i) {
            auto& rx=p.handshake_rx;
            std::size_t target=wire::header_size;
            if(rx.size()>=wire::header_size) {
                std::size_t id_size=0;
                if(!wire::parse_header(rx,wire::hello,id_size)) return false;
                target+=id_size;
            }
            if(rx.size()<target) {
                auto n=::recv(p.socket.h,io_buffer.data(),static_cast<int>(target-rx.size()),0);
                if(n<0) return net::pending(net::error());
                if(n==0) return false;
                rx.append(io_buffer.data(),static_cast<std::size_t>(n));
            }
            if(rx.size()>=wire::header_size) {
                std::size_t id_size=0;
                if(!wire::parse_header(rx,wire::hello,id_size)) return false;
                if(rx.size()==wire::header_size+id_size) {
                    std::string id=rx.substr(wire::header_size);
                    rx.clear();
                    return register_peer(p,std::move(id));
                }
            }
        }
        return true;
    }
    bool read_data(Peer& p) {
        for(int batch=0;batch<4;++batch) {
            // Backpressure: stop reading if either limit is reached. No stream
            // bytes are discarded; kernel TCP flow control slows the sender.
            if(queued_bytes>=c.max_receive_bytes || !event_space(1)) return true;
            const auto cap=std::min(io_buffer.size(),c.max_receive_bytes-queued_bytes);
            auto n=::recv(p.socket.h,io_buffer.data(),static_cast<int>(cap),0);
            if(n<0) return net::pending(net::error());
            if(n==0) return false;
            const auto size=static_cast<std::size_t>(n);
            events.push_back({EventKind::Data,p.id,p.session,std::string(io_buffer.data(),size)});
            queued_bytes+=size;
        }
        return true;
    }
    void tick_peer(Peer& p,Tick now) {
        if(p.state==State::Dead) return;
        if(p.state==State::Dialing) {
            if(now>=p.deadline){kill(p);return;}
            auto result=net::connected(p.socket.h);
            if(result<0){kill(p);return;}
            if(result==0) return;
            if(!handshake(p,now)) return;
        }
        if(!flush(p)){kill(p);return;}
        if(p.state==State::Handshake) {
            if(now>=p.deadline || !read_handshake(p)){kill(p);return;}
        }
        if(p.state==State::Active && !read_data(p)){kill(p);return;}
        if(!flush(p)) kill(p);
    }
    void poll() {
        if(!running) return;
        const auto now=net::now();
        accept(now);discovery_tick(now);
        const auto n=peers.size();
        if(n) {
            const auto first=round_robin%n;
            for(std::size_t i=0;i<n;++i) tick_peer(peers[(first+i)%n],now);
            ++round_robin;
        }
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
    if(!wire::valid_id(id)||id==impl_->c.id)return false;
    impl_->wanted.insert(id);return true;
}
bool ELink::disconnect(const std::string& id){
    bool result=impl_->wanted.erase(id)>0;
    for(auto& p:impl_->peers) if(p.state!=State::Dead && (p.id==id||p.expected_id==id)){impl_->kill(p);result=true;}
    return result;
}
bool ELink::is_connected(const std::string& id) const{return impl_->active(id)!=nullptr;}
std::vector<std::string> ELink::get_connections() const{
    std::vector<std::string> result;
    for(auto& p:impl_->peers) if(p.state==State::Active) result.push_back(p.id);
    std::sort(result.begin(),result.end());return result;
}
std::vector<std::string> ELink::get_wanted_connections() const{return {impl_->wanted.begin(),impl_->wanted.end()};}
std::optional<std::uint64_t> ELink::get_session(const std::string& id) const {
    const auto* p=impl_->active(id);
    return p ? std::optional<std::uint64_t>(p->session):std::nullopt;
}
bool ELink::send(const std::string& id,std::string_view data,std::uint64_t session) {
    auto* p=impl_->active(id);
    if(!p || (session && p->session!=session)) return false;
    if(data.empty()) return true;
    auto remaining=p->tx.size()-p->sent;
    // Includes unsent handshake bytes, if any. Never partially queue a call.
    if(remaining>impl_->c.max_send_bytes || data.size()>impl_->c.max_send_bytes-remaining) return false;
    if(p->sent){p->tx.erase(0,p->sent);p->sent=0;}
    p->tx.append(data.data(),data.size());return true;
}
std::optional<Event> ELink::receive_event(){
    if(impl_->events.empty())return std::nullopt;
    auto result=std::move(impl_->events.front());impl_->events.pop_front();
    if(result.kind==EventKind::Data)impl_->queued_bytes-=result.data.size();
    return result;
}
std::optional<Message> ELink::receive(){
    while(auto event=receive_event()) {
        if(event->kind==EventKind::Data)
            return Message{std::move(event->sender),std::move(event->data),event->session};
    }
    return std::nullopt;
}
}
