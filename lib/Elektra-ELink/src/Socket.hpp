#pragma once
// Thin BSD/Winsock/lwIP adaptation. The state machine stays in ELink.cpp.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <chrono>
#elif defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <lwip/tcp.h>
#include <fcntl.h>
#include <esp_timer.h>
#include <unistd.h>
#include <errno.h>
#else
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <chrono>
#endif
#include <cstdint>
#include <string>
#include <utility>

namespace elink::net {
#ifdef _WIN32
using Handle=SOCKET;
using Len=int;
constexpr Handle invalid=INVALID_SOCKET;
inline int error() { return WSAGetLastError(); }
inline bool pending(int e) { return e==WSAEWOULDBLOCK || e==WSAEINPROGRESS || e==WSAEALREADY; }
inline void close_handle(Handle h) { closesocket(h); }
inline bool nonblock(Handle h) { u_long flag=1; return ioctlsocket(h,FIONBIO,&flag)==0; }
#else
using Handle=int;
using Len=socklen_t;
constexpr Handle invalid=-1;
inline int error() { return errno; }
inline bool pending(int e) { return e==EWOULDBLOCK || e==EAGAIN || e==EINPROGRESS || e==EALREADY || e==EINTR; }
inline void close_handle(Handle h) { ::close(h); }
inline bool nonblock(Handle h) { auto flags=fcntl(h,F_GETFL,0); return flags>=0 && fcntl(h,F_SETFL,flags|O_NONBLOCK)==0; }
#endif
inline std::uint64_t now() {
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
    return static_cast<std::uint64_t>(esp_timer_get_time()/1000);
#else
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
inline bool init() {
#ifdef _WIN32
    WSADATA wsa{}; return WSAStartup(MAKEWORD(2,2),&wsa)==0;
#else
    return true;
#endif
}
inline void finish() {
#ifdef _WIN32
    WSACleanup();
#endif
}
struct Socket {
    Handle h=invalid;
    Socket()=default;
    explicit Socket(Handle value):h(value) {}
    ~Socket(){ reset(); }
    Socket(Socket&& o) noexcept:h(std::exchange(o.h,invalid)) {}
    Socket& operator=(Socket&& o) noexcept { if(this!=&o){reset(); h=std::exchange(o.h,invalid);} return *this; }
    Socket(const Socket&)=delete;
    Socket& operator=(const Socket&)=delete;
    explicit operator bool() const { return h!=invalid; }
    void reset(){if(h!=invalid){net::close_handle(h);h=invalid;}}
};
inline Socket make(int kind) {
    Socket s(::socket(AF_INET,kind,0));
    if (s && !nonblock(s.h)) s.reset();
    return s;
}
inline bool option(Handle s,int name,int value) {
    return setsockopt(s,SOL_SOCKET,name,reinterpret_cast<const char*>(&value),sizeof(value))==0;
}
inline sockaddr_in addr(std::uint16_t port,std::uint32_t ip=INADDR_ANY) {
    sockaddr_in a{}; a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=ip;return a;
}
inline bool ip(std::string text,in_addr& address) { return inet_pton(AF_INET,text.c_str(),&address)==1; }
inline bool bind_port(Handle h,std::uint16_t port) {
    auto a=addr(port);return ::bind(h,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0;
}
inline int connected(Handle h) {
    // Poll an in-progress nonblocking connect. 0 = pending, 1 = success, -1 = error.
#ifndef _WIN32
    if (h>=FD_SETSIZE) return -1;
#endif
    fd_set write_set, error_set;FD_ZERO(&write_set);FD_ZERO(&error_set);
    FD_SET(h,&write_set);FD_SET(h,&error_set);timeval tv{};
#ifdef _WIN32
    auto n=::select(0,nullptr,&write_set,&error_set,&tv);
#else
    auto n=::select(h+1,nullptr,&write_set,&error_set,&tv);
#endif
    if (n==0) return 0;
    if (n<0) return pending(error())?0:-1;
    int e=0;Len len=sizeof(e);
    if (getsockopt(h,SOL_SOCKET,SO_ERROR,reinterpret_cast<char*>(&e),&len)!=0) return -1;
    return e==0?1:-1;
}
inline int send_bytes(Handle s,const char* data,int size) {
#ifdef MSG_NOSIGNAL
    return static_cast<int>(::send(s,data,size,MSG_NOSIGNAL));
#else
    return static_cast<int>(::send(s,data,size,0));
#endif
}
// Native TCP keepalive is independent of application data. Individual timing
// options are best-effort because not every OS/lwIP build exposes all of them.
inline bool configure_stream(Handle h, std::uint32_t idle,
                             std::uint32_t interval, std::uint32_t count) {
    if (!option(h,SO_KEEPALIVE,1)) return false;
    int one=1;
#ifdef TCP_NODELAY
    (void)setsockopt(h,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&one),sizeof(one));
#endif
#ifdef SO_NOSIGPIPE
    option(h,SO_NOSIGPIPE,1);
#endif
#ifdef _WIN32
    tcp_keepalive vals{};
    vals.onoff=1;
    vals.keepalivetime=idle*1000u;
    vals.keepaliveinterval=interval*1000u;
    DWORD returned=0;
    (void)WSAIoctl(h,SIO_KEEPALIVE_VALS,&vals,sizeof(vals),nullptr,0,&returned,nullptr,nullptr);
#else
    int idle_value=static_cast<int>(idle);
#ifdef TCP_KEEPIDLE
    (void)setsockopt(h,IPPROTO_TCP,TCP_KEEPIDLE,reinterpret_cast<const char*>(&idle_value),sizeof(idle_value));
#elif defined(TCP_KEEPALIVE)
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
    idle_value *= 1000; // lwIP TCP_KEEPALIVE uses ms.
#endif
    (void)setsockopt(h,IPPROTO_TCP,TCP_KEEPALIVE,reinterpret_cast<const char*>(&idle_value),sizeof(idle_value));
#endif
#endif
#ifdef TCP_KEEPINTVL
    int interval_value=static_cast<int>(interval);
    (void)setsockopt(h,IPPROTO_TCP,TCP_KEEPINTVL,reinterpret_cast<const char*>(&interval_value),sizeof(interval_value));
#endif
#ifdef TCP_KEEPCNT
    int count_value=static_cast<int>(count);
    (void)setsockopt(h,IPPROTO_TCP,TCP_KEEPCNT,reinterpret_cast<const char*>(&count_value),sizeof(count_value));
#endif
    return true;
}
}
