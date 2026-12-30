#pragma once
// ECS application framing: newline-delimited JSON on the E-Link 0.3 byte stream.
// Transport chunks are NOT message boundaries. One decoder per configured peer,
// with lifecycle/session handling to avoid combining bytes across reconnects.
#include <cstdint>
#include <string>
#include <string_view>

class ELinkReplyStream {
public:
    static constexpr size_t MAX_LINE = 4096; // Firmware only expects command ACKs.
    void reset(uint64_t session=0) {
        session_=session;
        line_.clear();
        discard_=false;
    }
    uint64_t session() const { return session_; }

    // Ignore stale session events. Oversized or binary (NUL) lines are
    // discarded through the next newline; following valid replies still work.
    template<class Handler>
    void feed(uint64_t session, std::string_view data, Handler&& handler) {
        if(!session || session!=session_) return;
        for(char ch:data) {
            if(ch=='\n') {
                if(!discard_ && !line_.empty()) {
                    if(line_.back()=='\r') line_.pop_back();
                    if(!line_.empty()) handler(line_.c_str());
                }
                line_.clear();
                discard_=false;
            } else if(!discard_) {
                if(ch=='\0' || line_.size()>=MAX_LINE) {
                    line_.clear();
                    discard_=true;
                } else line_.push_back(ch);
            }
        }
    }
private:
    uint64_t session_=0;
    std::string line_;
    bool discard_=false;
};
