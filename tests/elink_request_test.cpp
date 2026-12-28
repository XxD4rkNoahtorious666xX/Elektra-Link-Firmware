#include "elink_request.h"
#include <cassert>
#include <iostream>

int main() {
    String payload, id, detail;
    bool ok=false;
    assert(makeELinkRequest(R"(["spill_sang",["test",true,0.5,true,"scene","broadcast"]])",
                            "boot-1","shared-secret-12345",payload));
    JsonDocument doc;
    assert(!deserializeJson(doc,payload));
    assert(doc["request_id"]=="boot-1");
    assert(doc["command"]=="spill_sang");
    assert(doc["args"][0]=="test" && doc["args"][1].as<bool>());
    assert(doc["token"]=="shared-secret-12345");
    assert(makeELinkRequest(R"(["qlc_input",["/button1",255]])","boot-2","",payload));
    assert(!deserializeJson(doc,payload));
    assert(doc["token"].isNull());
    assert(!makeELinkRequest("{}", "x","",payload));
    assert(parseELinkReply(R"({"request_id":"boot-1","success":true,"result":true})",id,ok,detail));
    assert(id=="boot-1" && ok);
    assert(parseELinkReply(R"({"request_id":"boot-2","success":true,"result":false})",id,ok,detail));
    assert(!ok);
    assert(parseELinkReply(R"({"request_id":"boot-3","success":false,"error":"Ingen tilgang"})",id,ok,detail));
    assert(!ok && detail=="Ingen tilgang");
    assert(!parseELinkReply(R"({"request_id":"boot-1","success":"true"})",id,ok,detail));
    assert(!parseELinkReply(R"({"command":"on","args":[]})",id,ok,detail));
    std::cout << "ECS request/response tests passed.\n";
}
