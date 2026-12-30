#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace elink {
struct Config {
    std::string id;
    std::string broadcast_ip = "255.255.255.255";
    std::uint16_t connect_port = 15000;
    std::uint16_t search_port = 15001;
    std::uint32_t broadcast_ms = 5000;
    std::uint32_t connect_timeout_ms = 2000;
    std::uint32_t handshake_timeout_ms = 5000;
    // Native TCP keepalive (seconds/probe count). OS may round or use defaults.
    std::uint32_t keepalive_idle = 5;
    std::uint32_t keepalive_interval = 5;
    std::uint32_t keepalive_count = 3;
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
    std::size_t max_connections = 4;
    std::size_t max_send_bytes = 16384;
    std::size_t max_receive_bytes = 24576;
    std::size_t max_receive_events = 128;
#else
    std::size_t max_connections = 64;
    std::size_t max_send_bytes = 1024 * 1024;
    std::size_t max_receive_bytes = 4 * 1024 * 1024;
    std::size_t max_receive_events = 2048;
#endif
};

enum class EventKind { Connected, Data, Disconnected };
struct Event {
    EventKind kind;
    std::string sender;
    std::uint64_t session;
    std::string data; // Arbitrary bytes. Not a message boundary.
};
struct Message {
    std::string sender;
    std::string data; // Arbitrary bytes, including NUL.
    std::uint64_t session;
};

// Single-owner nonblocking engine. Drive poll() frequently on ESP32.
class ELink {
public:
    explicit ELink(Config config);
    ~ELink();
    ELink(const ELink&) = delete;
    ELink& operator=(const ELink&) = delete;
    bool start();
    void stop();
    void poll();
    bool running() const;
    const std::string& last_error() const;
    const std::string& id() const;
    bool add_connection(const std::string& id);
    bool disconnect(const std::string& id);
    bool is_connected(const std::string& id) const;
    std::vector<std::string> get_connections() const;
    std::vector<std::string> get_wanted_connections() const;
    std::optional<std::uint64_t> get_session(const std::string& id) const;
    // Atomic queue acceptance, not delivery. Nonzero session guards reconnect.
    bool send(const std::string& id, std::string_view data, std::uint64_t session = 0);
    // Two views of the SAME receive queue. Use only one consumer API.
    std::optional<Message> receive(); // skips lifecycle events
    std::optional<Event> receive_event();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
