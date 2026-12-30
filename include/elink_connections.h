#pragma once
#include <ArduinoJson.h>
#include <ELink.hpp>

// Snapshot the library's ACTIVE connections, including inbound sessions that
// are not configured as targets. No lifecycle events are consumed here.
// ArduinoJson copies std::string values; no pointers into the temporary vector.
inline void encodeELinkConnections(JsonArray result,const elink::ELink* link) {
    if(!link || !link->running()) return;
    for(const auto& id:link->get_connections()) result.add(id);
}
