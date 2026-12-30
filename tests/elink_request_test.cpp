#include "elink_request.h"
#include "elink_stream.h"
#include <vector>
#include <cassert>
#include <iostream>

int main() {
    String payload, id, detail;
    bool ok=false;
    assert(makeELinkRequest(R"(["spill_sang",["test",true,0.5,true,"scene","broadcast"]])",
                            "boot-1","shared-secret-12345",payload));
    assert(payload.back()=='\n');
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
    // Fragmentation, coalescing, separate peers, reconnect and oversized/binary replies.
    ELinkReplyStream a,b;
    a.reset(1);b.reset(2);
    std::vector<std::string> lines;
    auto collect=[&](const char* line){lines.emplace_back(line);};
    a.feed(1,"{\"first\":",collect);
    b.feed(2,"other\n",collect);
    a.feed(1,"true}\nsecond\r\nthird",collect);
    assert((lines==std::vector<std::string>{"other","{\"first\":true}","second"}));
    a.reset(3);
    a.feed(1,"stale\n",collect);
    a.feed(3,"new\n",collect);
    a.feed(3,std::string(ELinkReplyStream::MAX_LINE+1,'x')+"\nvalid\n",collect);
    a.feed(3,std::string("bad\0suffix\n",11)+"clean\n",collect);
    assert((lines==std::vector<std::string>{"other","{\"first\":true}","second","new","valid","clean"}));
    std::cout << "ECS request/response tests passed.\n";
}
