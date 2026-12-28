#pragma once
// Small, self-contained JSON validator and top-level field reader.
// Application objects are preserved as raw JSON, not decoded/re-encoded.
#include <string>
#include <string_view>
#include <map>
#include <cstdint>
#include <limits>

namespace elink::json {
inline void utf8_append(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7f) out += char(cp);
    else if (cp <= 0x7ff) { out += char(0xc0 | (cp >> 6)); out += char(0x80 | (cp & 63)); }
    else if (cp <= 0xffff) { out += char(0xe0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 63)); out += char(0x80 | (cp & 63)); }
    else { out += char(0xf0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 63)); out += char(0x80 | ((cp >> 6) & 63)); out += char(0x80 | (cp & 63)); }
}
inline std::string quote(std::string_view s) {
    std::string out = "\"";
    const char* hex = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += char(c);
    }
    return out + '"';
}
using Fields = std::map<std::string, std::string_view>;
class Parser {
    std::string_view s;
    std::size_t p = 0;
    bool take(char c) { if (p < s.size() && s[p] == c) { ++p; return true; } return false; }
    bool literal(std::string_view x) { if (s.substr(p, x.size()) != x) return false; p += x.size(); return true; }
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    bool hex4(std::uint32_t& cp) {
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            if (p == s.size()) return false;
            char c = s[p++]; unsigned x;
            if (c >= '0' && c <= '9') x = c - '0';
            else if (c >= 'a' && c <= 'f') x = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') x = c - 'A' + 10;
            else return false;
            cp = (cp << 4) | x;
        }
        return true;
    }
    bool raw_utf8(unsigned char first, std::string* out) {
        if (first < 0x80) { if (out) *out += char(first); return true; }
        unsigned n, cp, minimum;
        if (first >= 0xc2 && first <= 0xdf) { n=1; cp=first&31; minimum=0x80; }
        else if (first >= 0xe0 && first <= 0xef) { n=2; cp=first&15; minimum=0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { n=3; cp=first&7; minimum=0x10000; }
        else return false;
        if (out) *out += char(first);
        for (unsigned i=0;i<n;++i) {
            if (p==s.size()) return false;
            auto c=static_cast<unsigned char>(s[p++]);
            if ((c&0xc0)!=0x80) return false;
            cp=(cp<<6)|(c&63); if (out) *out+=char(c);
        }
        return cp>=minimum && cp<=0x10ffff && !(cp>=0xd800 && cp<=0xdfff);
    }
    bool number() {
        take('-');
        if (p == s.size()) return false;
        if (!take('0')) {
            if (s[p] < '1' || s[p] > '9') return false;
            do { ++p; } while (p < s.size() && digit(s[p]));
        }
        if (take('.')) {
            if (p == s.size() || !digit(s[p])) return false;
            while (p < s.size() && digit(s[p])) ++p;
        }
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (p == s.size() || !digit(s[p])) return false;
            while (p < s.size() && digit(s[p])) ++p;
        }
        return true;
    }
    bool array(unsigned depth) {
        if (!take('[')) return false;
        ws(); if (take(']')) return true;
        do { ws(); if (!value(depth + 1)) return false; ws(); } while (take(','));
        return take(']');
    }
    bool object(unsigned depth, Fields* fields = nullptr) {
        if (!take('{')) return false;
        ws(); if (take('}')) return true;
        do {
            ws(); std::string key;
            if (!string(fields ? &key : nullptr)) return false;
            ws(); if (!take(':')) return false; ws();
            auto begin = p; if (!value(depth + 1)) return false;
            if (fields && !fields->emplace(std::move(key), s.substr(begin, p-begin)).second) return false;
            ws();
        } while (take(','));
        return take('}');
    }
    bool value(unsigned depth) {
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
        if (depth > 24 || p == s.size()) return false;
#else
        if (depth > 64 || p == s.size()) return false;
#endif
        switch (s[p]) {
            case '{': return object(depth);
            case '[': return array(depth);
            case '"': return string(nullptr);
            case 't': return literal("true");
            case 'f': return literal("false");
            case 'n': return literal("null");
            default: return number();
        }
    }
public:
    explicit Parser(std::string_view text) : s(text) {}
    void ws() { while (p<s.size() && (s[p]==' ' || s[p]=='\t' || s[p]=='\r' || s[p]=='\n')) ++p; }
    bool string(std::string* out) {
        if (out) out->clear();
        if (!take('"')) return false;
        while (p < s.size()) {
            auto c = static_cast<unsigned char>(s[p++]);
            if (c == '"') return true;
            if (c < 32) return false;
            if (c != '\\') { if (!raw_utf8(c, out)) return false; continue; }
            if (p == s.size()) return false;
            c = static_cast<unsigned char>(s[p++]);
            char ch;
            switch (c) {
                case '"': case '\\': case '/': ch=char(c); break;
                case 'b': ch='\b'; break; case 'f': ch='\f'; break;
                case 'n': ch='\n'; break; case 'r': ch='\r'; break; case 't': ch='\t'; break;
                case 'u': {
                    std::uint32_t cp, lo;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (!literal("\\u") || !hex4(lo) || lo < 0xdc00 || lo > 0xdfff) return false;
                        cp=0x10000+((cp-0xd800)<<10)+(lo-0xdc00);
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) return false;
                    if (out) utf8_append(*out, cp);
                    continue;
                }
                default: return false;
            }
            if (out) *out += ch;
        }
        return false;
    }
    bool end() { ws(); return p == s.size(); }
    bool root(Fields* fields = nullptr) { ws(); return object(0, fields) && end(); }
};
inline bool object(std::string_view s, Fields* fields=nullptr) { return Parser(s).root(fields); }
inline bool string(std::string_view s, std::string& out) { Parser p(s); p.ws(); return p.string(&out) && p.end(); }
inline std::string_view field(const Fields& fields, const std::string& key) {
    auto i=fields.find(key); return i==fields.end()?std::string_view{}:i->second;
}
inline bool uint(std::string_view s, std::uint64_t& out) {
    if (s.empty()) return false;
    out=0;
    for (char c:s) {
        if (c<'0'||c>'9') return false;
        auto x=static_cast<unsigned>(c-'0');
        if (out>(std::numeric_limits<std::uint64_t>::max()-x)/10) return false;
        out=out*10+x;
    }
    return true;
}
inline bool valid_id(std::string_view s) {
    if (s.empty() || s.size()>512) return false;
    std::size_t count=0; bool nonspace=false;
    for (unsigned char c:s) {
        if ((c&0xc0)!=0x80) ++count;
        if (c>32) nonspace=true;
        if (c==0) return false;
    }
    std::string decoded;
    return nonspace && count<=128 && string(quote(s),decoded);
}
}
