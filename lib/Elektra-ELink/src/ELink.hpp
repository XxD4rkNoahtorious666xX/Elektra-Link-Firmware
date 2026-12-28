#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace elink {

struct Config {
    std::string id;
    std::string broadcast_ip = "255.255.255.255";
    std::uint16_t connect_port = 15000;
    std::uint16_t search_port = 15001;
    std::uint32_t broadcast_ms = 5000;
    std::uint32_t heartbeat_ms = 5000;
    std::uint32_t heartbeat_timeout_ms = 15000;
    std::uint32_t connect_timeout_ms = 2000;
    std::uint32_t handshake_timeout_ms = 5000;
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
    std::size_t max_connections = 4;
    std::size_t max_frame = 8192;
    std::size_t max_messages = 32;
    std::size_t max_receive_bytes = 24576;
#else
    std::size_t max_connections = 64;
    std::size_t max_frame = 65536;
    std::size_t max_messages = 1000;
    std::size_t max_receive_bytes = 4 * 1024 * 1024;
#endif
};

struct Message {
    std::string sender;
    std::string json;  // Application payload: a complete JSON object.
};

// Common single-owner, nonblocking C++ engine. Call poll() frequently (5–20 ms).
// No Arduino, Python, thread or external JSON dependency.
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
    // True = queued for transmission, not an application delivery receipt.
    bool send(const std::string& id, const std::string& json_object);
    std::optional<Message> receive();
    std::size_t dropped_messages() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
