// Host integration client: built with the SAME C++ library and request encoder
// as firmware. Usage: ./elink-roundtrip <search-port> <local-tcp-port>
// A Python ECS adapter running with EKS-Server and token test-token-123456
// is used by the test harness (no actual lights or sound).
#include <ELink.hpp>
#include "elink_request.h"
#include "elink_stream.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <cassert>

using namespace std::chrono;
int main(int argc,char** argv){
    if(argc!=3) return 2;
    elink::Config cfg;
    cfg.id="ESP32-Firmware-Test";
    cfg.search_port=std::stoi(argv[1]);
    cfg.connect_port=std::stoi(argv[2]);
    cfg.broadcast_ip="127.255.255.255";
    cfg.broadcast_ms=150;
    elink::ELink link(cfg);
    assert(link.add_connection("EKS-Server"));
    if(!link.start()) {std::cerr<<link.last_error()<<'\n';return 3;}
    auto deadline=steady_clock::now()+seconds(8);
    while(!link.is_connected("EKS-Server") && steady_clock::now()<deadline) {
        link.poll();std::this_thread::sleep_for(milliseconds(10));
    }
    assert(link.is_connected("EKS-Server"));
    ELinkReplyStream stream;
    stream.reset(*link.get_session("EKS-Server"));
    auto request=[&](const char* id,const String& token,bool expected){
        String payload;
        assert(makeELinkRequest(R"(["qlc_input",["/button1",255]])",id,token,payload));
        assert(link.send("EKS-Server",payload.c_str(),stream.session()));
        deadline=steady_clock::now()+seconds(4);
        while(steady_clock::now()<deadline) {
            link.poll();
            bool matched=false;
            if(auto response=link.receive()){
                if(response->sender=="EKS-Server")
                    stream.feed(response->session,response->data,[&](const char* line){
                        String requestId,detail;bool success=false;
                        if(parseELinkReply(line,requestId,success,detail) && requestId==id) {
                            std::cout<<id<<": "<<detail<<'\n';
                            assert(success==expected);
                            matched=true;
                        }
                    });
            }
            if(matched) return;
            std::this_thread::sleep_for(milliseconds(10));
        }
        assert(false && "No matching response");
    };
    request("firmware-valid","test-token-123456",true);
    request("firmware-invalid","wrong-token-123456",false);
    link.stop();
    std::cout<<"Actual E-Link C++ to ECS adapter integration passed.\n";
}
