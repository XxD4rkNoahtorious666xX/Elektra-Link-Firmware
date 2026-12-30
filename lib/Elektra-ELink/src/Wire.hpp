#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace elink::wire {
// E-Link 2 transport header: ELNK | version | type | id length (BE16).
// Discovery appends TCP port (BE16), then ID. Handshake appends ID only.
constexpr std::uint8_t version = 2;
constexpr std::uint8_t discovery = 1;
constexpr std::uint8_t hello = 2;
constexpr std::size_t header_size = 8;
constexpr std::size_t max_id_bytes = 512;

inline bool valid_id(std::string_view s) {
    if (s.empty() || s.size() > max_id_bytes) return false;
    std::size_t i = 0, count = 0;
    bool nonspace = false;
    while (i < s.size()) {
        auto b = static_cast<unsigned char>(s[i++]);
        std::uint32_t cp = b;
        unsigned n = 0;
        if (b < 0x80) {}
        else if (b >= 0xc2 && b <= 0xdf) { cp = b & 0x1f; n = 1; }
        else if (b >= 0xe0 && b <= 0xef) { cp = b & 0x0f; n = 2; }
        else if (b >= 0xf0 && b <= 0xf4) { cp = b & 0x07; n = 3; }
        else return false;
        if (i + n > s.size()) return false;
        for (unsigned j = 0; j < n; ++j) {
            auto x = static_cast<unsigned char>(s[i++]);
            if ((x & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (x & 0x3f);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) ||
            (n == 3 && cp < 0x10000) || cp == 0 ||
            cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
        if (++count > 128) return false;
        if (cp > 32) nonspace = true;
    }
    return nonspace;
}
inline void append16(std::string& out, std::uint16_t n) {
    out.push_back(static_cast<char>(n >> 8));
    out.push_back(static_cast<char>(n & 255));
}
inline std::uint16_t read16(const char* p) {
    return static_cast<std::uint16_t>((static_cast<unsigned char>(p[0]) << 8) |
                                      static_cast<unsigned char>(p[1]));
}
inline std::string header(std::uint8_t kind, std::string_view id) {
    std::string out = "ELNK";
    out.push_back(static_cast<char>(version));
    out.push_back(static_cast<char>(kind));
    append16(out, static_cast<std::uint16_t>(id.size()));
    return out;
}
inline bool parse_header(std::string_view bytes, std::uint8_t kind, std::size_t& size) {
    if (bytes.size() < header_size || bytes.substr(0, 4) != "ELNK" ||
        static_cast<unsigned char>(bytes[4]) != version ||
        static_cast<unsigned char>(bytes[5]) != kind) return false;
    size = read16(bytes.data() + 6);
    return size > 0 && size <= max_id_bytes;
}
inline std::string advertise(std::string_view id, std::uint16_t port) {
    if (!valid_id(id) || !port) return {};
    auto out = header(discovery, id);
    append16(out, port);
    out.append(id.data(), id.size());
    return out;
}
inline bool parse_advertisement(std::string_view bytes, std::string& id, std::uint16_t& port) {
    std::size_t n = 0;
    if (!parse_header(bytes, discovery, n) || bytes.size() != header_size + 2 + n) return false;
    port = read16(bytes.data() + header_size);
    auto name = bytes.substr(header_size + 2, n);
    if (!port || !valid_id(name)) return false;
    id.assign(name.data(), name.size());
    return true;
}
inline std::string handshake(std::string_view id) {
    if (!valid_id(id)) return {};
    auto out = header(hello, id);
    out.append(id.data(), id.size());
    return out;
}
}
