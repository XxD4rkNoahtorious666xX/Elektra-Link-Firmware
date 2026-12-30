#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <memory>
#include <new>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "settings.h"
#include "target_router.h"
#include "output_control.h"
#include "web_generated.h"

constexpr const char* VERSION = "0.6.3";
WebServer web(80);
DNSServer portalDns;
bool portalDnsActive=false;
Preferences prefs;
Settings cfg;
Button buttons[MAX_INPUTS];
OutputState outputStates[MAX_OUTPUTS];
TargetMask momentaryActive[MAX_INPUTS]={};
String setupKey, apName;
bool storageReady=false, apActive=false, lanActive=false, mdnsActive=false;
uint32_t nextWifi=0, connectedAt=0, restartAt=0, startedAt=0;
bool restartPending=false;
constexpr size_t LOG_COUNT=40;
String logs[LOG_COUNT];
size_t logStart=0, logSize=0;

struct Job {
    char ip[16];
    uint16_t port;
    uint32_t queued;
    char label[128], command[MAX_MESSAGE];
};
struct Result { char text[300]; };
QueueHandle_t jobs=nullptr, results=nullptr;
std::atomic<bool> legacyInFlight{false};

void logLine(const String& text) {
    String line=String((millis()-startedAt)/1000)+"s | "+text;
    Serial.println(line);
    if(logSize<LOG_COUNT) logs[(logStart+logSize++)%LOG_COUNT]=line;
    else { logs[logStart]=line; logStart=(logStart+1)%LOG_COUNT; }
}

void driveOutput(size_t index,bool active,uint64_t owner=0) {
    if(index>=cfg.outputCount)return;
    outputStates[index]={active,active?owner:0};
    digitalWrite(cfg.outputs[index].pin,outputLevel(cfg.outputs[index],active)?HIGH:LOW);
}
void allOutputsOff() {
    for(size_t j=0;j<cfg.outputCount;j++)driveOutput(j,false);
}
void releaseOutputs(uint64_t session) {
    for(size_t j=0;j<cfg.outputCount;j++)if(dropOutputOwner(outputStates[j],session)) {
        driveOutput(j,false);logLine(cfg.outputs[j].id+" | Avsender frakoblet: utgang av.");
    }
}
#include "elink_native.h"

bool commandsBusy() {
    if(nativeBusy() || legacyInFlight.load() || (jobs && uxQueueMessagesWaiting(jobs)>0)) return true;
    for(size_t j=0;j<cfg.count;j++) if(momentaryActive[j]) return true;
    return false;
}

bool saveConfig(const Settings& candidate) {
    JsonDocument doc; encodeSettings(candidate,doc,true);
    if(doc.overflowed() || measureJson(doc)>MAX_CONFIG) return false;
    String json; serializeJson(doc,json);
    return storageReady && json.length() && prefs.putBytes("settings",json.c_str(),json.length())==json.length();
}

void loadConfig() {
    storageReady=prefs.begin("elink",false);
    char id[7];
    snprintf(id,sizeof(id),"%06X",unsigned((ESP.getEfuseMac()>>24)&0xFFFFFF));
    String suffix=id; suffix.toLowerCase();
    apName="E-Link-"+suffix;
    setupKey="elink1234";
    cfg.name=apName; cfg.hostname="elink-"+suffix; cfg.elinkId=cfg.hostname; defaultTarget(cfg);
    if(storageReady) {
        size_t n=prefs.getBytesLength("settings");
        if(n>0 && n<=MAX_CONFIG) {
            std::unique_ptr<char[]> buffer(new(std::nothrow) char[n+1]);
            if(buffer && prefs.getBytes("settings",buffer.get(),n)==n) {
                buffer[n]=0;
                JsonDocument doc; Settings loaded; String err;
                if(!deserializeJson(doc,buffer.get(),n) && parseSettings(doc.as<JsonVariantConst>(),loaded,err)) {
                    cfg=loaded;
                    logLine("Konfigurasjon lastet.");
                } else logLine("Ugyldig lagret konfigurasjon. Bruker standardoppsett.");
            }
        }
    } else logLine("NVS utilgjengelig. Innstillinger kan ikke lagres.");
    Serial.printf("\nE-Link %s | %s\nOppsett-WiFi: %s\nWiFi-nokkel: %s\n"
        "Web: http://192.168.4.1 | Admininnlogging: %s\n\n",
        VERSION,CHIP,apName.c_str(),setupKey.c_str(),cfg.adminEnabled?"Pa":"Av");
}

void configurePins() {
    for(size_t i=0;i<MAX_INPUTS;i++) momentaryActive[i]=false;
    for(auto& state:outputStates)state={};
    for(size_t j=0;j<cfg.outputCount;j++) {
        const Output& output=cfg.outputs[j];
        // Preload the inactive level before setting pin to output.
        digitalWrite(output.pin,outputLevel(output,false)?HIGH:LOW);
        pinMode(output.pin,OUTPUT);
        driveOutput(j,false);
    }
    for(size_t i=0;i<cfg.count;i++) {
        pinMode(cfg.inputs[i].pin,INPUT_PULLUP);
        buttons[i].reset(digitalRead(cfg.inputs[i].pin)==LOW,millis());
    }
}

void startAP() {
    if(apActive) return;
    WiFi.mode(WIFI_AP_STA);
    apActive=WiFi.softAP(apName.c_str(),setupKey.c_str());
    if(apActive) {
        portalDnsActive=portalDns.start(53,"*",WiFi.softAPIP());
        logLine("Oppsettsnett aktivt: "+apName+" / "+WiFi.softAPIP().toString());
        if(!portalDnsActive) logLine("Captive portal DNS kunne ikke starte; bruk 192.168.4.1.");
    }
    else logLine("Kunne ikke starte oppsettsnett.");
}
void beginWifi() {
    WiFi.persistent(false);
    WiFi.setHostname(cfg.hostname.c_str());
    WiFi.mode(WIFI_AP_STA);
    startAP();
    if(cfg.ssid.length()) {
        WiFi.begin(cfg.ssid.c_str(),cfg.wifiPassword.c_str());
        nextWifi=millis()+30000;
    }
}
void manageWifi() {
    uint32_t now=millis();
    bool connected=WiFi.status()==WL_CONNECTED;
    if(connected&&!lanActive) {
        lanActive=true; connectedAt=now;
        logLine("WiFi tilkoblet: "+WiFi.localIP().toString());
        mdnsActive=MDNS.begin(cfg.hostname.c_str());
        if(mdnsActive) {
            MDNS.addService("http","tcp",80);
            MDNS.addService("elink","tcp",80);
            MDNS.addServiceTxt("elink","tcp","name",cfg.name.c_str());
            MDNS.addServiceTxt("elink","tcp","version",VERSION);
            MDNS.addServiceTxt("elink","tcp","chip",CHIP);
            logLine("Web: http://"+cfg.hostname+".local");
        } else logLine("mDNS utilgjengelig; bruk IP-adressen.");
    }
    if(!connected&&lanActive) {
        lanActive=false;
        if(mdnsActive) MDNS.end();
        mdnsActive=false;
        startAP();
        nextWifi=now;
        logLine("WiFi frakoblet. Prøver igjen.");
    }
    if(connected && apActive && uint32_t(now-connectedAt)>=10000) {
        if(portalDnsActive) portalDns.stop();
        portalDnsActive=false;
        WiFi.softAPdisconnect(true);
        apActive=false; WiFi.mode(WIFI_STA);
    }
    if(!connected && !apActive) startAP();
    if(!connected && cfg.ssid.length() && int32_t(now-nextWifi)>=0) {
        WiFi.begin(cfg.ssid.c_str(),cfg.wifiPassword.c_str());
        nextWifi=now+30000;
    }
}

void reportJob(const Job& job, const String& detail) {
    Result r{};
    String message=String(job.label)+" | "+detail;
    strlcpy(r.text,message.c_str(),sizeof(r.text));
    xQueueSend(results,&r,0);
}
void worker(void*) {
    Job j{};
    for(;;) {
        if(xQueueReceive(jobs,&j,portMAX_DELAY)!=pdTRUE) continue;
        legacyInFlight.store(true);
        struct ClearActive { ~ClearActive(){legacyInFlight.store(false);} } active;
        if(uint32_t(millis()-j.queued)>5000) { reportJob(j,"Ikke sendt: utløpt i kø."); continue; }
        if(WiFi.status()!=WL_CONNECTED) { reportJob(j,"Ikke sendt: WiFi frakoblet."); continue; }
        IPAddress ip; ip.fromString(j.ip);
        WiFiClient client;
        if(!client.connect(ip,j.port,1500)) { reportJob(j,"Kunne ikke koble til EKS."); continue; }
        size_t len=strlen(j.command);
        size_t sent=client.write(reinterpret_cast<const uint8_t*>(j.command),len);
        if(sent!=len) {
            client.stop(); reportJob(j,"Ufullstendig sending; status ukjent. Ingen automatisk gjentakelse."); continue;
        }
        String response; bool truncated=false;
        uint32_t began=millis();
        while(uint32_t(millis()-began)<3500) {
            while(client.available() && uint32_t(millis()-began)<3500) {
                int b=client.read();
                if(b<0) break;
                if(response.length()<2048) response+=char(b); else truncated=true;
            }
            if(!client.connected()&&!client.available()) break;
            delay(5);
        }
        client.stop();
        response.trim();
        JsonDocument reply;
        if(!response.length() || truncated || deserializeJson(reply,response)) {
            reportJob(j,"Melding sendt, men mangler gyldig EKS-svar; status ukjent.");
            continue;
        }
        // Show the actual response, never equate a TCP write with success.
        reportJob(j,"EKS svar: "+response);
    }
}

bool enqueueOne(size_t target,const String& command,const String& label,String& error) {
    if(!command.length()) {error="Ingen kommando konfigurert.";return false;}
    if(restartPending) {error="Enheten starter på nytt.";return false;}
    if(WiFi.status()!=WL_CONNECTED) {error="WiFi er frakoblet.";return false;}
    const Target& t=cfg.targets[target];
    if(t.useELink) return sendNative(target,command,label,error);
    if(!jobs) {error="TCP-kommandokø utilgjengelig.";return false;}
    if(!t.ip.length()) {error="Målets IP er ikke konfigurert.";return false;}
    Job j{}; j.port=t.port; j.queued=millis();
    strlcpy(j.ip,t.ip.c_str(),sizeof(j.ip));
    strlcpy(j.label,label.c_str(),sizeof(j.label));
    strlcpy(j.command,command.c_str(),sizeof(j.command));
    if(xQueueSend(jobs,&j,0)!=pdTRUE) {error="TCP-kommandokø full.";return false;}
    logLine(label+" | TCP lagt i kø.");
    return true;
}

TargetMask enqueueTargets(TargetMask selected,const String& command,const String& label) {
    if(!selected) {logLine(label+" | Ingen mål valgt.");return 0;}
    return routeTargets(cfg.targetCount,selected,[&](size_t target) {
        String error;
        String targetLabel=label+" → "+cfg.targets[target].name;
        bool accepted=enqueueOne(target,command,targetLabel,error);
        if(!accepted) logLine(targetLabel+" | "+error);
        return accepted;
    });
}
void pollButtons() {
    if(restartPending) return;
    for(size_t j=0;j<cfg.count;j++) {
        const Input& i=cfg.inputs[j];
        ButtonEvent ev=buttons[j].update(digitalRead(i.pin)==LOW,millis(),i.mode,i.debounce,i.hold);
        if(ev==ButtonEvent::None) continue;
        String label=i.name+(ev==ButtonEvent::Hold?" / Hold":ev==ButtonEvent::Short?" / Kort trykk":ev==ButtonEvent::Release?" / Slipp":" / Trykk");
        if(i.mode==ButtonMode::Momentary) {
            // Stop is sent only to the destinations whose start was accepted.
            // An offline destination must not stop unrelated audio on release.
            if(ev==ButtonEvent::Press) {
                momentaryActive[j]=enqueueTargets(i.targets,i.press,label);
            } else if(ev==ButtonEvent::Release && momentaryActive[j]) {
                const TargetMask started=momentaryActive[j]; momentaryActive[j]=0;
                TargetMask stopped=enqueueTargets(started,i.release,label);
                if(stopped!=started) logLine(label+" | STOPP nådde ikke køen til alle startede mål.");
            }
        } else {
            enqueueTargets(i.targets,ev==ButtonEvent::Hold?i.longPress:i.press,label);
        }
    }
}

#include "elink_web_transport.h"

bool authorized(bool write=false) {
    if(usbWebContext) return true;
    if(cfg.adminEnabled && !web.authenticate("admin",cfg.adminPassword.c_str())) {
        web.requestAuthentication(BASIC_AUTH,"E-Link");
        return false;
    }
    if(write && web.header("X-ELink")!="1") {
        web.send(403,"application/json","{\"error\":\"Mangler E-Link forespørsel\"}");
        return false;
    }
    return true;
}
void replyJson(int code,const JsonDocument& d) {
    if(usbWebContext) {
        usbWebContext->reply["status"]=code;
        usbWebContext->reply["body"]=d.as<JsonVariantConst>();
        return;
    }
    String out; serializeJson(d,out);
    web.sendHeader("Cache-Control","no-store");
    web.send(code,"application/json; charset=utf-8",out);
}
void errorJson(int code,const String& error) {JsonDocument d;d["error"]=error;replyJson(code,d);}
void okJson() {JsonDocument d;d["ok"]=true;replyJson(200,d);}
bool body(JsonDocument& d) {
    if(usbWebContext) {
        auto data=usbWebContext->body;
        if(data.isNull() || measureJson(data)>MAX_CONFIG+1024) {errorJson(413,"Ugyldig størrelse på forespørsel.");return false;}
        d.set(data);
        if(d.overflowed()) {errorJson(507,"For lite minne.");return false;}
        return true;
    }
    const String data=web.arg("plain");
    if(!data.length()||data.length()>MAX_CONFIG+1024) {errorJson(413,"Ugyldig størrelse på forespørsel.");return false;}
    if(deserializeJson(d,data)) {errorJson(400,"Ugyldig JSON.");return false;}
    return true;
}
void sendAsset(const uint8_t* data,size_t length,const char* type) {
    if(!authorized())return;
    web.sendHeader("Content-Encoding","gzip");
    web.sendHeader("Cache-Control","no-store");
    web.send_P(200,type,reinterpret_cast<PGM_P>(data),length);
}
void scheduleRestart() {allOutputsOff();restartAt=millis()+1200;restartPending=true;}

bool requestFromAP() {
    return apActive && web.client().localIP()==WiFi.softAPIP();
}
void redirectPortal() {
    web.sendHeader("Location","http://"+WiFi.softAPIP().toString()+"/",true);
    web.sendHeader("Cache-Control","no-store");
    web.send(302,"text/plain","E-Link oppsett");
}

void routes() {
    const char* keys[]={"X-ELink"};
    web.collectHeaders(keys,1);
    web.on("/",HTTP_GET,[]{
        if(requestFromAP()) {
            String ip=WiFi.softAPIP().toString();
            String host=web.hostHeader();
            if(host.length() && host!=ip && host!=ip+":80") {redirectPortal();return;}
        }
        sendAsset(WEB_HTML,sizeof(WEB_HTML),"text/html; charset=utf-8");
    });
    web.on("/style.css",HTTP_GET,[]{sendAsset(WEB_CSS,sizeof(WEB_CSS),"text/css; charset=utf-8");});
    web.on("/app.js",HTTP_GET,[]{sendAsset(WEB_JS,sizeof(WEB_JS),"application/javascript; charset=utf-8");});
    registerApi("/api/config",HTTP_GET,[]{
        if(!authorized())return;
        JsonDocument d;encodeSettings(cfg,d,false);replyJson(200,d);
    });
    registerApi("/api/config",HTTP_POST,[]{
        if(!authorized(true))return;
        JsonDocument d;if(!body(d))return;
        if(!d.is<JsonObject>()) {errorJson(400,"Forventet JSON-objekt.");return;}
        // Absent passwords are preserved; explicit empty WiFi password permits open networks.
        if(d["wifiPassword"].isNull()) d["wifiPassword"]=cfg.wifiPassword;
        if(d["adminPassword"].isNull()) d["adminPassword"]=cfg.adminPassword;
        if(d["adminEnabled"].isNull()) d["adminEnabled"]=cfg.adminEnabled;
        if(d["schema"]!=2) {errorJson(400,"Bruk det nye webgrensesnittet for konfigurasjon med flere mål.");return;}
        preserveTargetTokens(d,cfg);
        if(d["outputToken"].isNull())d["outputToken"]=cfg.outputToken;
        if(commandsBusy()) {
            errorJson(409,"Vent til aktive kommandoer er ferdige og slipp momentanknapper før lagring.");return;
        }
        Settings candidate; String error;
        if(!parseSettings(d.as<JsonVariantConst>(),candidate,error)) {errorJson(400,error);return;}
        if(!saveConfig(candidate)) {errorJson(507,"Lagring mislyktes (maks 6144 byte eller NVS-feil).");return;}
        bool reboot=candidate.ssid!=cfg.ssid || candidate.wifiPassword!=cfg.wifiPassword || candidate.hostname!=cfg.hostname || transportChanged(cfg,candidate);
        // Stop the old receiver before index/config changes, and leave old
        // outputs inactive. The new configuration starts with all outputs off.
        stopNative();
        allOutputsOff();
        for(size_t j=0;j<cfg.outputCount;j++)pinMode(cfg.outputs[j].pin,INPUT);
        for(size_t j=0;j<cfg.count;j++)pinMode(cfg.inputs[j].pin,INPUT);
        if(jobs)xQueueReset(jobs);
        cfg=candidate; configurePins();
        if(mdnsActive) MDNS.addServiceTxt("elink","tcp","name",cfg.name.c_str());
        logLine("Innstillinger lagret. Ventende kommandoer slettet.");
        JsonDocument out;out["ok"]=true;out["restart"]=reboot;out["hostname"]=cfg.hostname;
        replyJson(200,out);
        if(reboot)scheduleRestart();
    });
    registerApi("/api/status",HTTP_GET,[]{
        if(!authorized())return;
        JsonDocument d;d["version"]=VERSION;d["chip"]=CHIP;d["name"]=cfg.name;
        d["hostname"]=cfg.hostname;d["ssid"]=cfg.ssid;
        d["connected"]=WiFi.status()==WL_CONNECTED;
        d["ip"]=WiFi.status()==WL_CONNECTED?WiFi.localIP().toString():"";
        d["ap"]=apActive;d["apName"]=apName;d["adminEnabled"]=cfg.adminEnabled;
        d["rssi"]=WiFi.status()==WL_CONNECTED?WiFi.RSSI():0;
        d["elinkId"]=cfg.elinkId;d["searchPort"]=cfg.searchPort;
        d["elinkRunning"]=nativeLink && nativeLink->running();
        d["elinkError"]=nativeError;
        JsonArray targetStatus=d["targets"].to<JsonArray>();
        for(size_t j=0;j<cfg.targetCount;j++) {
            const Target& t=cfg.targets[j];
            JsonObject item=targetStatus.add<JsonObject>();
            item["key"]=t.key;item["name"]=t.name;item["transport"]=t.useELink?"elink":"tcp";
            String destination=t.useELink?t.peer:t.ip;
            if(!t.useELink && destination.length()) destination+=":"+String(t.port);
            item["destination"]=destination;
            item["connected"]=nativeTargetConnected(j);
            item["state"]=t.useELink?(nativeTargetConnected(j)?"connected":nativeError.length()?"error":nativeLink?"searching":"waiting"):
                (!t.ip.length()?"unconfigured":WiFi.status()==WL_CONNECTED?"ready":"waiting");
        }
        d["uptime"]=(millis()-startedAt)/1000;d["storage"]=storageReady;
        JsonArray pins=d["pins"].to<JsonArray>();
        for(int pin:SAFE_PINS)pins.add(pin);
        JsonArray outputPins=d["outputPins"].to<JsonArray>();
        for(int pin:SAFE_PINS)if(safeOutputPin(pin))outputPins.add(pin);
        JsonArray outputs=d["outputs"].to<JsonArray>();
        for(size_t j=0;j<cfg.outputCount;j++) {
            JsonObject item=outputs.add<JsonObject>();
            item["id"]=cfg.outputs[j].id;item["pin"]=cfg.outputs[j].pin;
            item["active"]=outputStates[j].active;
        }
        JsonArray inputs=d["inputs"].to<JsonArray>();
        for(size_t i=0;i<cfg.count;i++) {
            JsonObject v=inputs.add<JsonObject>();
            v["pin"]=cfg.inputs[i].pin;v["name"]=cfg.inputs[i].name;v["down"]=buttons[i].down();
            v["targetCount"]=targetCountInMask(cfg.inputs[i].targets);
        }
        JsonArray lines=d["log"].to<JsonArray>();
        for(size_t j=0;j<logSize;j++) lines.add(logs[(logStart+j)%LOG_COUNT]);
        replyJson(200,d);
    });
    registerApi("/api/test",HTTP_POST,[]{
        if(!authorized(true))return;
        JsonDocument d;if(!body(d))return;
        if(!d["index"].is<int>() || !d["event"].is<const char*>()) {errorJson(400,"Ugyldig test.");return;}
        int j=d["index"].as<int>(); String event=d["event"].as<const char*>();
        if(j<0 || size_t(j)>=cfg.count || (event!="press" && event!="hold" && event!="release")) {errorJson(400,"Ugyldig inngang.");return;}
        const Input& i=cfg.inputs[j];
        if((event=="press" && i.mode==ButtonMode::Hold)||(event=="hold" && (i.mode==ButtonMode::Press || i.mode==ButtonMode::Momentary))||(event=="release" && i.mode!=ButtonMode::Momentary)) {errorJson(400,"Utløser er deaktivert.");return;}
        TargetMask accepted=enqueueTargets(i.targets,event=="hold"?i.longPress:event=="release"?i.release:i.press,"Test / "+i.name);
        if(!accepted) {errorJson(503,i.targets?"Ingen mål tok imot kommandoen. Se loggen.":"Ingen mål valgt for inngangen.");return;}
        JsonDocument out;out["ok"]=true;
        out["accepted"]=targetCountInMask(accepted);out["total"]=targetCountInMask(i.targets);
        replyJson(200,out);
    });
    registerApi("/api/reboot",HTTP_POST,[]{if(authorized(true)){okJson();scheduleRestart();}});
    // OS captive-portal probes (Android, iOS, Windows, etc.) are HTTP
    // requests to external hosts. DNS points them to the AP, then redirect.
    // Never redirect LAN requests or unknown API calls.
    web.onNotFound([]{
        if(requestFromAP() && (web.method()==HTTP_GET || web.method()==HTTP_HEAD) &&
            !web.uri().startsWith("/api/")) {redirectPortal();return;}
        if(authorized())errorJson(404,"Ikke funnet.");
    });
    web.begin();
}

#include "elink_usb.h"

void setup() {
    Serial.begin(115200);
    delay(350); startedAt=millis();
    loadConfig(); configurePins();
    if(cfg.hasTcp()) {
        jobs=xQueueCreate(16,sizeof(Job)); results=xQueueCreate(16,sizeof(Result));
        if(!jobs||!results||xTaskCreate(worker,"eks-tcp",8192,nullptr,1,nullptr)!=pdPASS) {
            if(jobs) vQueueDelete(jobs);
            if(results) vQueueDelete(results);
            jobs=nullptr; results=nullptr; logLine("Kunne ikke starte kommandotråd.");
        }
    }
    beginWifi(); routes();
}
void loop() {
    pollUsbConfig();
    manageWifi(); pollNative(); pollButtons();
    if(portalDnsActive) portalDns.processNextRequest();
    web.handleClient();
    if(results) {Result r{};while(xQueueReceive(results,&r,0)==pdTRUE)logLine(r.text);}
    if(restartPending && int32_t(millis()-restartAt)>=0)ESP.restart();
    delay(2);
}
