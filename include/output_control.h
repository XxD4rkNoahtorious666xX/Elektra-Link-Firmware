#pragma once
#include "settings.h"

// Runtime-only state: never persist activation to flash.
struct OutputState {
    bool active=false;
    uint64_t owner=0;
};
inline bool outputAccess(const String& expected, JsonVariantConst provided) {
    if(!expected.length())return provided.isNull() || provided.is<const char*>();
    if(!provided.is<const char*>())return false;
    auto candidate=provided.as<JsonString>();
    if(candidate.size()!=expected.length())return false;
    unsigned diff=0;
    for(size_t i=0;i<expected.length();i++)
        diff|=static_cast<unsigned char>(expected[i])^static_cast<unsigned char>(candidate.c_str()[i]);
    return diff==0;
}
// Local callers have already passed the local/admin trust boundary.
inline bool resolveOutputArgs(const Settings& s,JsonVariantConst args,size_t& index,bool& active,String& error) {
    if(!args.is<JsonArrayConst>() || args.size()!=2 || !args[0].is<const char*>() || !args[1].is<bool>()) {
        error="Forventet [utgangs-ID, true/false].";return false;
    }
    const auto id=args[0].as<JsonString>();
    for(size_t j=0;j<s.outputCount;j++)
        if(id.size()==s.outputs[j].id.length() && s.outputs[j].id==id.c_str()){
            index=j;active=args[1].as<bool>();return true;
        }
    error="Ukjent utgang.";return false;
}
// Return a valid index and state only after all checks (no GPIO side effects).
inline bool resolveOutputRequest(const Settings& s,JsonVariantConst request,
                                 size_t& index,bool& active,String& error) {
    if(request["command"]!="set_output") {error="Ukjent kommando.";return false;}
    if(!outputAccess(s.outputToken,request["token"])) {error="Ingen tilgang.";return false;}
    return resolveOutputArgs(s,request["args"],index,active,error);
}
inline bool outputLevel(const Output& output,bool active) {return active!=output.activeLow;}
inline bool dropOutputOwner(OutputState& state,uint64_t session) {
    if(!session || !state.active || state.owner!=session)return false;
    state={};return true;
}
