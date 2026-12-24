#include "settings.h"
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
    std::cout<<"Alle innstillingstester bestått.\n";
}
