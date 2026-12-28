#include "settings.h"
#include "target_router.h"
#include <vector>
#include <cassert>
#include <iostream>

int main() {
    JsonDocument d;
    assert(!deserializeJson(d,R"({"schema":1,"name":"Test","hostname":"elink-test","ssid":"","wifiPassword":"","adminPassword":"","serverIp":"192.168.1.2","port":12000,"inputs":[{"name":"BOOT","pin":0,"mode":"momentary","debounce":35,"hold":800,"press":["spill_sang",["test",true,0.5,true,"scene","broadcast"]],"longPress":null}]})"));
    Settings s;
    String err;
    assert(parseSettings(d.as<JsonVariantConst>(),s,err));
    assert(!s.adminEnabled);
    assert(s.inputs[0].mode==ButtonMode::Momentary);
    assert(s.inputs[0].pin==0);
    JsonDocument stop;
    assert(!deserializeJson(stop,s.inputs[0].release));
    assert(stop[1][1].is<bool>()&&!stop[1][1].as<bool>());
    assert(stop[1][0].as<String>()=="test");
    assert(stop[1][2].as<float>()==0.5f);
    assert(stop[1][3].as<bool>());
    assert(stop[1][4].as<String>()=="scene");
    assert(stop[1][5].as<String>()=="broadcast");
    d["inputs"][0]["press"][1][1]=false;
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["inputs"][0]["press"][1][1]=true;
    d["adminEnabled"]=true;
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["adminPassword"]="unique-test-password";
    assert(parseSettings(d.as<JsonVariantConst>(),s,err));
    assert(s.adminEnabled);
    JsonDocument publicConfig;
    encodeSettings(s,publicConfig,false);
    assert(publicConfig["adminEnabled"].as<bool>());
    assert(publicConfig["hasAdminPassword"].as<bool>());
    assert(publicConfig["adminPassword"].isNull());
    assert(publicConfig["inputs"][0]["mode"].as<String>()=="momentary");
    JsonDocument privateConfig;
    encodeSettings(s,privateConfig,true);
    Settings reloaded;
    assert(parseSettings(privateConfig.as<JsonVariantConst>(),reloaded,err));
    assert(reloaded.adminEnabled);
    assert(reloaded.inputs[0].release==s.inputs[0].release);
    d.remove("adminEnabled"); // upgrade from older saved settings
    assert(parseSettings(d.as<JsonVariantConst>(),s,err));
    assert(!s.adminEnabled);
    assert(s.adminPassword=="unique-test-password");
    assert(!s.hasELink() && s.hasTcp());
    assert(s.targetCount==1 && s.targets[0].ip=="192.168.1.2" && s.inputs[0].targets==targetBit(0));
    assert(s.elinkId=="elink-test" && s.searchPort==25001 && s.elinkPort==15000);
    d["transport"]="elink";
    d["elinkId"]="ESP32-Test";
    d["elinkServerId"]="EKS-Server";
    d["searchPort"]=25001;
    d["elinkPort"]=15000;
    d["elinkToken"]="test-token-123456";
    assert(parseSettings(d.as<JsonVariantConst>(),s,err));
    assert(s.hasELink() && !s.hasTcp() && s.targets[0].token=="test-token-123456");
    encodeSettings(s,publicConfig,false);
    assert(publicConfig["targets"][0]["hasToken"].as<bool>());
    assert(publicConfig["targets"][0]["token"].isNull());
    assert(publicConfig["targets"][0]["transport"]=="elink");
    assert(publicConfig["schema"]==2);
    encodeSettings(s,privateConfig,true);
    assert(parseSettings(privateConfig.as<JsonVariantConst>(),reloaded,err));
    assert(!transportChanged(s,reloaded));
    assert(reloaded.targets[0].token==s.targets[0].token);
    d["elinkServerId"]="ESP32-Test";
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["elinkServerId"]="EKS-Server";
    d["searchPort"]=0;
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["searchPort"]=25001;
    d["elinkPort"]=80;
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["elinkPort"]=15000;
    d["elinkToken"]="short";
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    d["elinkToken"]="";
    assert(parseSettings(d.as<JsonVariantConst>(),s,err));
    assert(transportChanged(s,reloaded));
    d["transport"]="mqtt";
    assert(!parseSettings(d.as<JsonVariantConst>(),s,err));
    // New schema: one input to two destinations (one of each transport),
    // second input to only one, third input unassigned.
    JsonDocument multi;
    assert(!deserializeJson(multi,R"({
      "schema":2,"name":"Multi","hostname":"elink-multi","ssid":"","wifiPassword":"",
      "adminPassword":"","elinkId":"ESP-Multi","searchPort":25001,"elinkPort":15000,
      "targets":[
        {"key":"sound","name":"Lyd","transport":"elink","peer":"Sound","token":"test-token-123456"},
        {"key":"light","name":"Lys","transport":"tcp","ip":"192.168.1.3","port":12000},
        {"key":"bar","name":"Bar","transport":"elink","peer":"Bar"}
      ],
      "inputs":[
        {"name":"A","pin":0,"mode":"momentary","debounce":35,"hold":800,
          "press":["spill_sang",["test",true,0.5,true,"",""]],"longPress":null,"targets":["sound","light"]},
        {"name":"B","pin":4,"mode":"press","debounce":35,"hold":800,
          "press":["qlc_input",["/button1",255]],"longPress":null,"targets":["bar"]},
        {"name":"C","pin":13,"mode":"press","debounce":35,"hold":800,
          "press":["qlc_input",["/button2",0]],"longPress":null,"targets":[]}
      ]
    })"));
    assert(parseSettings(multi.as<JsonVariantConst>(),s,err));
    assert(s.hasTcp() && s.hasELink() && s.targetCount==3);
    assert(s.inputs[0].targets==(targetBit(0)|targetBit(1)));
    assert(s.inputs[1].targets==targetBit(2) && s.inputs[2].targets==0);
    encodeSettings(s,publicConfig,false);
    assert(publicConfig["targets"][0]["hasToken"].as<bool>() && publicConfig["targets"][0]["token"].isNull());
    publicConfig["wifiPassword"]="";publicConfig["adminPassword"]="";
    preserveTargetTokens(publicConfig,s);
    assert(publicConfig["targets"][0]["token"]=="test-token-123456");
    publicConfig["targets"][0].remove("token");
    publicConfig["targets"][0]["peer"]="New";
    preserveTargetTokens(publicConfig,s);
    assert(publicConfig["targets"][0]["token"].isNull()); // no secret leakage to a new peer
    // Roundtrip config, reordering must remap input by stable key.
    encodeSettings(s,privateConfig,true);
    JsonDocument reordered;
    reordered.set(privateConfig.as<JsonVariantConst>());
    JsonDocument saved;
    saved.set(reordered["targets"][0]);
    reordered["targets"][0].set(reordered["targets"][2]);
    reordered["targets"][2].set(saved.as<JsonVariantConst>());
    assert(parseSettings(reordered.as<JsonVariantConst>(),reloaded,err));
    assert(reloaded.targets[0].key=="bar" && reloaded.targets[2].key=="sound");
    assert(reloaded.inputs[0].targets==(targetBit(2)|targetBit(1)));
    assert(reloaded.inputs[1].targets==targetBit(0));
    assert(transportChanged(s,reloaded));
    // Reject dangling references, repeated assignments, duplicate peers and
    // self-addressing. Never silently route to a different target.
    multi["inputs"][0]["targets"][0]="missing";
    assert(!parseSettings(multi.as<JsonVariantConst>(),s,err));
    multi["inputs"][0]["targets"][0]="light";
    assert(!parseSettings(multi.as<JsonVariantConst>(),s,err));
    multi["inputs"][0]["targets"][0]="sound";
    multi["targets"][2]["peer"]="Sound";
    assert(!parseSettings(multi.as<JsonVariantConst>(),s,err));
    multi["targets"][2]["peer"]="ESP-Multi";
    assert(!parseSettings(multi.as<JsonVariantConst>(),s,err));
    multi["targets"][2]["peer"]="Bar";
    assert(parseSettings(multi.as<JsonVariantConst>(),s,err));
    // Send independently to each selected target; a failure does not prevent
    // the next target from sending. Release uses exactly the accepted mask.
    std::vector<size_t> attempted;
    const TargetMask start=routeTargets(3,targetBit(0)|targetBit(1)|targetBit(2),[&](size_t j){
        attempted.push_back(j);return j!=1;
    });
    assert((attempted==std::vector<size_t>{0,1,2}));
    assert(start==(targetBit(0)|targetBit(2)));
    attempted.clear();
    auto release=routeTargets(3,start,[&](size_t j){attempted.push_back(j);return true;});
    assert((attempted==std::vector<size_t>{0,2}));
    assert(release==start && targetCountInMask(release)==2);
    // No target is a legitimate disabled input.
    assert(routeTargets(3,0,[](size_t){assert(false);return false;})==0);
    std::cout<<"Alle innstillingstester bestått.\n";
}
