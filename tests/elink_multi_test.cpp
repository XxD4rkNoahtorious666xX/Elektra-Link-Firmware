// Actual shared E-Link library with several peers. The Python integration
// harness runs two ECS adapters with different tokens and simulated dispatch.
#include <ELink.hpp>
#include "elink_request.h"
#include "target_router.h"
#include <chrono>
#include <iostream>
#include <thread>
#include <cassert>
using namespace std::chrono;
int main(int argc,char** argv){
    if(argc!=3)return 2;
    elink::Config config;
    config.id="ESP-Multi-Test";config.search_port=std::stoi(argv[1]);
    config.connect_port=std::stoi(argv[2]);config.broadcast_ip="127.255.255.255";
    config.broadcast_ms=150;config.max_connections=4;
    elink::ELink link(config);
    const char* peers[]={"Sound","Offline","Bar"};
    const char* tokens[]={"sound-token-12345","","bar-token-123456"};
    for(auto peer:peers)assert(link.add_connection(peer));
    assert(link.start());
    auto deadline=steady_clock::now()+seconds(8);
    while(steady_clock::now()<deadline && !(link.is_connected("Sound")&&link.is_connected("Bar"))){
        link.poll();std::this_thread::sleep_for(milliseconds(10));
    }
    assert(link.is_connected("Sound")&&link.is_connected("Bar"));
    const TargetMask all=targetBit(0)|targetBit(1)|targetBit(2);
    auto send=[&](TargetMask mask,const char* phase,bool down){
        return routeTargets(3,mask,[&](size_t j){
            String command=down?R"(["spill_sang",["test",true,0.5,false,"",""]])":
                R"(["spill_sang",["test",false,0.5,false,"",""]])";
            String payload,id=String(phase)+"-"+std::to_string(j);
            assert(makeELinkRequest(command,id.c_str(),tokens[j],payload));
            return link.send(peers[j],payload.c_str());
        });
    };
    auto await=[&](TargetMask expected,const char* phase){
        TargetMask received=0; auto end=steady_clock::now()+seconds(4);
        while(received!=expected && steady_clock::now()<end){
            link.poll();
            if(auto reply=link.receive()){
                String id,detail;bool success=false;
                if(parseELinkReply(reply->json.c_str(),id,success,detail)){
                    for(size_t j=0;j<3;j++)if(reply->sender==peers[j] &&
                        id==String(phase)+"-"+std::to_string(j)){
                        assert(success);received|=targetBit(j);
                    }
                }
            }
            std::this_thread::sleep_for(milliseconds(10));
        }
        assert(received==expected);
    };
    TargetMask started=send(all,"start",true);
    assert(started==(targetBit(0)|targetBit(2))); // Offline did not block Bar.
    await(started,"start");
    TargetMask stopped=send(started,"stop",false);
    assert(stopped==started);await(stopped,"stop");
    link.stop();std::cout<<"Two ECS targets received both start and stop; offline target skipped.\n";
}
