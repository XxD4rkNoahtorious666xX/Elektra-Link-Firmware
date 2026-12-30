#include "settings.h"
#include "rfid_logic.h"
#include "target_router.h"
#include <cassert>
#include <cstring>
#include <iostream>

int main(){
    RfidUid uid{4,{0xDE,0xAD,0xBE,0xEF}};
    char hex[21];
    assert(formatRfidUid(uid,true,hex)&&strcmp(hex,"DEADBEEF22")==0);
    assert(formatRfidUid(uid,false,hex)&&strcmp(hex,"DEADBEEF")==0);
    RfidUid longUid{7,{0x04,0x01,0x02,0x03,0x04,0x05,0x06}};
    assert(!formatRfidUid(longUid,true,hex)&&hex[0]==0);
    assert(formatRfidUid(longUid,false,hex)&&strcmp(hex,"04010203040506")==0);
    RfidUid ten{10,{0,1,2,3,4,5,6,7,8,9}};
    assert(formatRfidUid(ten,false,hex)&&strcmp(hex,"00010203040506070809")==0);
    RfidPresence gate;
    assert(gate.seen(uid)&&gate.present());
    assert(!gate.seen(uid));
    gate.absent(100);gate.absent(300);assert(gate.present());
    assert(!gate.seen(uid)); // a brief missed read is not a new scan
    gate.absent(400);gate.uncertain();gate.absent(900);
    gate.absent(1299);assert(gate.present());
    gate.absent(1300);assert(!gate.present());
    assert(gate.seen(longUid));assert(!gate.seen(uid));
    gate.absent(UINT32_MAX-200);gate.absent(200);assert(!gate.present());

    JsonDocument d;
    assert(!deserializeJson(d,R"({"schema":2,"name":"ESP","hostname":"esp","ssid":"","wifiPassword":"","adminPassword":"","targets":[{"key":"sound","name":"Server","transport":"elink","peer":"Server"},{"key":"tcp","name":"TCP","transport":"tcp","ip":"192.168.1.30","port":12000},{"key":"local","name":"Local","transport":"local"}],"inputs":[],"outputs":[]})"));
    Settings old,candidate;String error;
    assert(parseSettings(d.as<JsonVariantConst>(),old,error));
    assert(!old.rfid.enabled&&old.rfid.legacyUid);
    d["rfid"]["enabled"]=true;d["rfid"]["legacyUid"]=true;
    auto targets=d["rfid"]["targets"].to<JsonArray>();targets.add("sound");targets.add("tcp");
    assert(parseSettings(d.as<JsonVariantConst>(),candidate,error)==RFID_SUPPORTED);
    if(!RFID_SUPPORTED){std::cout<<"RFID unsupported chip rejects activation.\n";return 0;}
    assert(candidate.rfid.enabled&&candidate.rfid.legacyUid);
    assert(candidate.rfid.targets==(targetBit(0)|targetBit(1)));
    assert(transportChanged(old,candidate));
    JsonDocument encoded;encodeSettings(candidate,encoded,true);
    Settings reloaded;assert(parseSettings(encoded.as<JsonVariantConst>(),reloaded,error));
    assert(!transportChanged(candidate,reloaded));
    encoded.remove("rfid");preserveRfidSettings(encoded,candidate);
    assert(parseSettings(encoded.as<JsonVariantConst>(),reloaded,error)&&reloaded.rfid.enabled);
    targets.add("local");assert(!parseSettings(d.as<JsonVariantConst>(),reloaded,error));targets.remove(2);
    targets.add("missing");assert(!parseSettings(d.as<JsonVariantConst>(),reloaded,error));targets.remove(2);
    targets.add("sound");assert(!parseSettings(d.as<JsonVariantConst>(),reloaded,error));targets.remove(2);
    d["outputs"].add<JsonObject>();
    d["outputs"][0]["id"]="Relay";d["outputs"][0]["pin"]=23;d["outputs"][0]["activeLow"]=false;
    assert(!parseSettings(d.as<JsonVariantConst>(),reloaded,error));
    d["outputs"][0]["pin"]=2;
    assert(parseSettings(d.as<JsonVariantConst>(),reloaded,error));
    JsonDocument input;assert(!deserializeJson(input,R"({"name":"Button","pin":19,"mode":"press","debounce":35,"hold":800,"press":["spill_sang_fra_kort",["1"]],"longPress":null,"targets":["sound"]})"));
    d["inputs"].add(input.as<JsonVariantConst>());
    assert(!parseSettings(d.as<JsonVariantConst>(),reloaded,error));
    d["inputs"][0]["pin"]=13;assert(parseSettings(d.as<JsonVariantConst>(),reloaded,error));
    d["rfid"]["enabled"]=false;d["inputs"][0]["pin"]=19;
    assert(parseSettings(d.as<JsonVariantConst>(),reloaded,error));
    // Send legacy format through the existing command router unchanged.
    assert(formatRfidUid(uid,true,hex));
    JsonDocument command;auto array=command.to<JsonArray>();array.add("spill_sang_fra_kort");array.add<JsonArray>().add(hex);
    String payload;assert(validCommand(command.as<JsonVariantConst>(),payload,error));
    assert(payload==R"(["spill_sang_fra_kort",["DEADBEEF22"]])");
    unsigned delivered=0;
    auto routed=routeTargets(candidate.targetCount,candidate.rfid.targets,[&](size_t j){assert(!candidate.targets[j].useLocal);++delivered;return true;});
    assert(routed==candidate.rfid.targets&&delivered==2);
    std::cout<<"RFID UID/BCC, release gate, millis wrap, command, settings, routing, migration and pin reservation passed.\n";
}
