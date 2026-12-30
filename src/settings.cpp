#include "settings.h"
#include <WiFi.h>
#include <ctype.h>

static bool fail(String& err, const char* msg) { err = msg; return false; }
static bool readString(JsonVariantConst v, String& out, size_t min, size_t max) {
    if (!v.is<const char*>()) return false;
    JsonString js = v.as<JsonString>();
    if (js.size() < min || js.size() > max) return false;
    // Reject embedded NUL/control bytes; UTF-8 is allowed.
    const char* p = js.c_str();
    for (size_t i=0; i<js.size(); ++i) if (uint8_t(p[i]) < 32 || p[i] == 127) return false;
    out = p;
    return true;
}
static bool hostnameValid(const String& s) {
    if (s.length() == 0 || s.length() > 32 || s[0]=='-' || s[s.length()-1]=='-') return false;
    for (size_t i=0; i<s.length(); ++i) { char c=s[i]; if (!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='-')) return false; }
    return true;
}
static bool intRange(JsonVariantConst v, int low, int high) {
    return v.is<int>() && v.as<int>() >= low && v.as<int>() <= high;
}
static bool textValue(JsonVariantConst v, size_t min=0, size_t max=128) {
    String s; return readString(v, s, min, max);
}
static bool outputIdValid(const String& s) {
    if(!s.length() || s.length()>24)return false;
    for(size_t j=0;j<s.length();j++){
        char c=s[j];
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;
    }
    return true;
}
bool validCommand(JsonVariantConst v, String& encoded, String& err) {
    encoded = "";
    if (v.isNull()) return true;
    if (!v.is<JsonArrayConst>() || v.size()!=2 || !v[0].is<const char*>() || !v[1].is<JsonArrayConst>())
        return fail(err, "Kommando skal være [funksjon, [parametre]].");
    String f = v[0].as<const char*>();
    JsonArrayConst a = v[1].as<JsonArrayConst>();
    if (f=="spill_sang") {
        if (a.size()!=6 || !textValue(a[0]) || !a[1].is<bool>() ||
            !a[2].is<float>() || !(a[2].as<float>()>=0 && a[2].as<float>()<=1) ||
            !a[3].is<bool>() || !textValue(a[4]) || !textValue(a[5]) ||
            (a[1].as<bool>() && strlen(a[0].as<const char*>())==0))
            return fail(err, "spill_sang: [lydfil, start/stopp, volum 0–1, pause Spotify, scene, broadcast].");
    } else if (f=="spill_sang_fra_kort") {
        // Canonical [card ID] or [card ID, start]. Migrate former
        // [database, card ID] settings; the receiver owns its database.
        if (a.size()==2 && a[0].is<const char*>() && a[1].is<const char*>()) {
            if (!textValue(a[0],1) || !textValue(a[1],1))
                return fail(err,"Ugyldig kort-ID.");
            JsonDocument migrated;
            JsonArray cmd=migrated.to<JsonArray>();
            cmd.add("spill_sang_fra_kort");
            cmd.add<JsonArray>().add(a[1]);
            if (migrated.overflowed()) return fail(err,"For lite minne.");
            return validCommand(migrated.as<JsonVariantConst>(),encoded,err);
        }
        String cardId;
        if ((a.size()!=1 && a.size()!=2) || !readString(a[0],cardId,1,128) ||
            (a.size()==2 && !a[1].is<bool>()))
            return fail(err,"spill_sang_fra_kort: [kort-ID] eller [kort-ID, start/stopp].");
        bool nonspace=false;
        for(size_t j=0;j<cardId.length();j++) if(uint8_t(cardId[j])>32) nonspace=true;
        if(!nonspace) return fail(err,"Kort-ID kan ikke være tom.");
    } else if (f=="set_output") {
        String id;
        if(a.size()!=2 || !readString(a[0],id,1,24) || !outputIdValid(id) || !a[1].is<bool>())
            return fail(err,"set_output: [utgangs-ID, true/false]. ID: A-Z, a-z, 0-9, - eller _.");
    } else if (f=="qlc_input") {
        if (a.size()!=2 || !textValue(a[0],1) || !intRange(a[1],0,255))
            return fail(err, "qlc_input: [OSC-adresse, heltall 0–255].");
    } else {
        return fail(err, "Denne EKS-funksjonen støttes ikke.");
    }
    if (measureJson(v)>=MAX_MESSAGE) return fail(err,"Kommandoen er for lang.");
    serializeJson(v, encoded);
    return encoded.length() > 0;
}
static bool readId(JsonVariantConst v, String& out) {
    if (!readString(v,out,1,128)) return false;
    bool nonspace=false;
    for (size_t i=0;i<out.length();i++) if (uint8_t(out[i])>32) nonspace=true;
    return nonspace;
}
static bool keyValid(const String& s) {
    if(!s.length() || s.length()>24) return false;
    for(size_t i=0;i<s.length();i++) {
        char c=s[i];
        if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-')) return false;
    }
    return true;
}
static bool validIp(const String& s) {
    IPAddress ip;
    return !s.length() || (ip.fromString(s.c_str()) && ip.toString()==s &&
        ip[0]!=0 && ip[0]!=127 && ip[0]<224);
}
static bool validToken(JsonVariantConst v, String& token) {
    token="";
    return v.isNull() || (readString(v,token,0,128) &&
        (!token.length() || token.length()>=16));
}
static int findTarget(const Settings& s,const String& key) {
    for(size_t j=0;j<s.targetCount;j++) if(s.targets[j].key==key) return int(j);
    return -1;
}
void defaultTarget(Settings& s) {
    s.targetCount=1;
    s.targets[0]=Target{};
    s.targets[0].key="standard";
    s.targets[0].name="Standardmål";
}
bool transportChanged(const Settings& a, const Settings& b) {
    if(a.rfid.enabled!=b.rfid.enabled || a.rfid.legacyUid!=b.rfid.legacyUid || a.rfid.targets!=b.rfid.targets)return true;
    if(a.outputCount!=b.outputCount || a.outputToken!=b.outputToken)return true;
    for(size_t j=0;j<a.outputCount;j++) {
        const Output& x=a.outputs[j];const Output& y=b.outputs[j];
        if(x.id!=y.id || x.pin!=y.pin || x.activeLow!=y.activeLow)return true;
    }
    if(a.wifiMode!=b.wifiMode || a.apSsid!=b.apSsid || a.apPassword!=b.apPassword || a.apAddress!=b.apAddress ||
       a.elinkId!=b.elinkId || a.searchPort!=b.searchPort ||
       a.elinkPort!=b.elinkPort || a.targetCount!=b.targetCount) return true;
    for(size_t j=0;j<a.targetCount;j++) {
        const Target& x=a.targets[j]; const Target& y=b.targets[j];
        if(x.key!=y.key || x.name!=y.name || x.useELink!=y.useELink || x.useLocal!=y.useLocal ||
           x.ip!=y.ip || x.port!=y.port || x.peer!=y.peer || x.token!=y.token) return true;
    }
    return false;
}
// Tokens never appear in public config. Preserve by stable key and unchanged
// peer identity; never carry a saved secret to a newly edited destination.
void preserveTargetTokens(JsonDocument& d,const Settings& current) {
    if(!d["targets"].is<JsonArray>()) return;
    for(JsonObject target:d["targets"].as<JsonArray>()) {
        if(!target["token"].isNull() || target["transport"]!="elink") continue;
        if(!target["key"].is<const char*>() || !target["peer"].is<const char*>()) continue;
        int index=findTarget(current,target["key"].as<const char*>());
        if(index>=0 && current.targets[index].useELink &&
           current.targets[index].peer==target["peer"].as<const char*>())
            target["token"]=current.targets[index].token;
    }
}
bool parseSettings(JsonVariantConst v, Settings& s, String& err) {
    if (!v.is<JsonObjectConst>() || !intRange(v["schema"],1,2))
        return fail(err,"Ukjent konfigurasjonsformat.");
    if (!readString(v["name"],s.name,1,48) || !readString(v["hostname"],s.hostname,1,32) || !hostnameValid(s.hostname))
        return fail(err,"Navn eller vertsnavn er ugyldig (a–z, 0–9, bindestrek).");
    if (!readString(v["ssid"],s.ssid,0,32) || !readString(v["wifiPassword"],s.wifiPassword,0,63) ||
        (s.wifiPassword.length() && s.wifiPassword.length()<8))
        return fail(err,"WiFi: passord må være tomt (åpent nett) eller 8–63 byte.");
    // v0.1 configurations had no switch. Missing means opt-in/disabled.
    if (!v["adminEnabled"].isNull() && !v["adminEnabled"].is<bool>())
        return fail(err,"Ugyldig admininnstilling.");
    s.adminEnabled=v["adminEnabled"] | false;
    if (!readString(v["adminPassword"],s.adminPassword,0,63) ||
        (s.adminPassword.length() && s.adminPassword.length()<12) ||
        (s.adminEnabled && s.adminPassword.length()<12))
        return fail(err,"Velg et adminpassord på 12–63 byte før innlogging aktiveres.");
    s.wifiMode=WifiMode::Automatic;s.apSsid="";s.apPassword="elink1234";s.apAddress="192.168.4.1";
    if (!v["wifiMode"].isNull()) {
        String mode;
        if(!readString(v["wifiMode"],mode,2,6))return fail(err,"Ugyldig nettverksmodus.");
        if(mode=="auto")s.wifiMode=WifiMode::Automatic;
        else if(mode=="sta")s.wifiMode=WifiMode::STA;
        else if(mode=="ap")s.wifiMode=WifiMode::AP;
        else if(mode=="ap_sta")s.wifiMode=WifiMode::Both;
        else return fail(err,"Ugyldig nettverksmodus.");
    }
    if((s.wifiMode==WifiMode::STA||s.wifiMode==WifiMode::Both)&&!s.ssid.length())
        return fail(err,"Velg WiFi-nettverksnavn for STA eller AP + STA.");
    if(!v["apSsid"].isNull()&&!readString(v["apSsid"],s.apSsid,0,32))
        return fail(err,"AP-navn: maks 32 byte.");
    if(!v["apPassword"].isNull()&&!readString(v["apPassword"],s.apPassword,8,63))
        return fail(err,"AP-passord: 8–63 byte.");
    if(!v["apAddress"].isNull()&&!readString(v["apAddress"],s.apAddress,7,15))
        return fail(err,"Ugyldig AP-IP.");
    IPAddress apIP;
    if(!apIP.fromString(s.apAddress.c_str())||apIP.toString()!=s.apAddress||
       !validAPAddress((uint32_t(apIP[0])<<24)|(uint32_t(apIP[1])<<16)|(uint32_t(apIP[2])<<8)|apIP[3]))
        return fail(err,"AP-IP må være en privat IPv4-vertsadresse i et /24-nett.");
    const bool legacy=v["schema"].as<int>()==1;
    s.elinkId=s.hostname;
    s.searchPort=25001; s.elinkPort=15000;
    if (!v["elinkId"].isNull() && !readId(v["elinkId"],s.elinkId))
        return fail(err,"Egen E-Link-ID må være 1–128 byte og ikke bare mellomrom.");
    if (!v["searchPort"].isNull()) {
        if (!intRange(v["searchPort"],1,65535)) return fail(err,"Ugyldig søkeport.");
        s.searchPort=v["searchPort"].as<uint16_t>();
    }
    if (!v["elinkPort"].isNull()) {
        if (!intRange(v["elinkPort"],1,65535) || v["elinkPort"].as<int>()==80)
            return fail(err,"Ugyldig lokal E-Link TCP-port (80 brukes til web).");
        s.elinkPort=v["elinkPort"].as<uint16_t>();
    }
    s.targetCount=0;
    if(legacy) {
        // Schema 1: one global EKS endpoint; all previous inputs inherit it.
        defaultTarget(s);
        Target& t=s.targets[0];
        if(!v["transport"].isNull()) {
            String mode;
            if(!readString(v["transport"],mode,3,5) || (mode!="tcp" && mode!="elink"))
                return fail(err,"Ugyldig tidligere transport.");
            t.useELink=mode=="elink";
        }
        if(t.useELink) {
            t.peer="EKS-Server";
            if(!v["elinkServerId"].isNull() && !readId(v["elinkServerId"],t.peer))
                return fail(err,"Ugyldig tidligere mottaker-ID.");
            if(t.peer==s.elinkId || !validToken(v["elinkToken"],t.token))
                return fail(err,"Ugyldig tidligere E-Link-ID eller token.");
        } else {
            if(!readString(v["serverIp"],t.ip,0,15) || !validIp(t.ip) ||
               !intRange(v["port"],1,65535))
                return fail(err,"Ugyldig tidligere TCP-mål.");
            t.port=v["port"].as<uint16_t>();
        }
    } else {
        if(!v["targets"].is<JsonArrayConst>() || v["targets"].size()>MAX_TARGETS)
            return fail(err,"Maks 8 mål.");
        size_t nativeCount=0; bool localSeen=false;
        for(JsonVariantConst item:v["targets"].as<JsonArrayConst>()) {
            Target& t=s.targets[s.targetCount]; t=Target{};
            String mode;
            if(!item.is<JsonObjectConst>() || !readString(item["key"],t.key,1,24) ||
               !keyValid(t.key) || findTarget(s,t.key)>=0 ||
               !readId(item["name"],t.name) || t.name.length()>48 ||
               !readString(item["transport"],mode,3,5) || (mode!="tcp" && mode!="elink" && mode!="local"))
                return fail(err,"Ugyldig mål-ID, navn eller transport.");
            t.useELink=mode=="elink";t.useLocal=mode=="local";
            if(t.useLocal){if(localSeen)return fail(err,"Kun ett lokalt mål er nødvendig.");localSeen=true;}
            else if(t.useELink) {
                if(++nativeCount>MAX_ELINK_TARGETS)
                    return fail(err,"Maks 4 E-Link-mål samtidig.");
                if(!readId(item["peer"],t.peer) || t.peer==s.elinkId ||
                   !validToken(item["token"],t.token))
                    return fail(err,"E-Link-mål: kontroller ID og token (tomt eller 16–128 byte).");
            } else {
                if(!readString(item["ip"],t.ip,0,15) || !validIp(t.ip) ||
                   !intRange(item["port"],1,65535))
                    return fail(err,"TCP-mål: ugyldig IP eller port.");
                t.port=item["port"].as<uint16_t>();
            }
            for(size_t j=0;j<s.targetCount;j++) {
                const Target& old=s.targets[j];
                if(!t.useLocal && !old.useLocal && t.useELink==old.useELink &&
                   (t.useELink ? t.peer==old.peer : (t.ip.length() && t.ip==old.ip && t.port==old.port)))
                    return fail(err,"Samme mottaker kan ikke legges til flere ganger.");
            }
            ++s.targetCount;
        }
    }
    if (!v["inputs"].is<JsonArrayConst>() || v["inputs"].size()>MAX_INPUTS)
        return fail(err,"Maks 8 innganger.");
    s.count=0;
    for (JsonVariantConst e : v["inputs"].as<JsonArrayConst>()) {
        Input& i=s.inputs[s.count];
        if (!e.is<JsonObjectConst>() || !intRange(e["pin"],0,48) || !readString(e["name"],i.name,1,48))
            return fail(err,"Ugyldig inngang eller navn.");
        i.pin=e["pin"].as<int>();
        bool valid=false;
        for (int p : SAFE_PINS) if (p==i.pin) valid=true;
        if (!valid) return fail(err,"GPIO er ikke i listen over tillatte innganger.");
        for (size_t j=0;j<s.count;j++) if (s.inputs[j].pin==i.pin) return fail(err,"GPIO kan ikke brukes flere ganger.");
        String mode;
        if (!readString(e["mode"],mode,1,9)) return fail(err,"Ugyldig knappemodus.");
        if (mode=="press") i.mode=ButtonMode::Press;
        else if (mode=="hold") i.mode=ButtonMode::Hold;
        else if (mode=="both") i.mode=ButtonMode::Both;
        else if (mode=="momentary") i.mode=ButtonMode::Momentary;
        else return fail(err,"Ukjent knappemodus.");
        if (!intRange(e["debounce"],10,250) || !intRange(e["hold"],300,10000))
            return fail(err,"Debounce 10–250 ms; hold 300–10000 ms.");
        i.debounce=e["debounce"].as<uint32_t>(); i.hold=e["hold"].as<uint32_t>();
        if (!validCommand(e["press"],i.press,err) || !validCommand(e["longPress"],i.longPress,err)) return false;
        i.release="";
        if (i.mode==ButtonMode::Momentary) {
            // Both audio and card-ID commands have an explicit start flag
            // in momentary mode. Stop is derived from the validated payload.
            JsonDocument stop;
            if (!i.press.length() || deserializeJson(stop,i.press))
                return fail(err,"Ugyldig momentankommando.");
            const String function=stop[0].as<String>();
            if ((function!="spill_sang" && function!="spill_sang_fra_kort" && function!="set_output") ||
                !stop[1][1].is<bool>() || !stop[1][1].as<bool>())
                return fail(err,"Momentanknapp krever lyd, kort-ID eller utgang med start=true.");
            stop[1][1]=false;
            if (!validCommand(stop.as<JsonVariantConst>(),i.release,err)) return false;
            i.longPress="";
        } else if ((i.mode!=ButtonMode::Hold && !i.press.length()) ||
                   (i.mode!=ButtonMode::Press && !i.longPress.length()))
            return fail(err,"Velg kommando for alle aktive utløsere.");
        i.targets=0;
        if(legacy) i.targets=targetBit(0);
        else {
            if(!e["targets"].is<JsonArrayConst>() || e["targets"].size()>MAX_TARGETS)
                return fail(err,"Velg gyldige mål for inngangen.");
            for(JsonVariantConst key:e["targets"].as<JsonArrayConst>()) {
                if(!key.is<const char*>()) return fail(err,"Ugyldig målreferanse.");
                int index=findTarget(s,key.as<const char*>());
                if(index<0 || (i.targets&targetBit(index)))
                    return fail(err,"Inngangen har ukjent eller duplisert mål.");
                i.targets|=targetBit(index);
            }
        }
        for(const String* command:{&i.press,&i.longPress}) {
            if((command==&i.press && i.mode==ButtonMode::Hold) || (command==&i.longPress && (i.mode==ButtonMode::Press || i.mode==ButtonMode::Momentary)) || !command->length()) continue;
            JsonDocument parsed;
            if(!deserializeJson(parsed,*command)) {
                const bool isOutput=parsed[0]=="set_output";
                for(size_t k=0;k<s.targetCount;k++) if(i.targets&targetBit(k)) {
                    if(isOutput && !s.targets[k].useELink && !s.targets[k].useLocal)
                        return fail(err,"Utgangskommandoer krever E-Link eller lokalt mål, ikke vanlig TCP.");
                    if(!isOutput && s.targets[k].useLocal)
                        return fail(err,"Lokalt mål krever Styr utgang for alle aktive knappetrykk.");
                }
            }
        }
        ++s.count;
    }
    // Optional RFID reader. Older saved configurations remain disabled.
    s.rfid=RfidSettings{};
    if(!v["rfid"].isNull()){
        auto reader=v["rfid"];
        if(!reader.is<JsonObjectConst>() || !reader["enabled"].is<bool>() ||
           !reader["legacyUid"].is<bool>() || !reader["targets"].is<JsonArrayConst>() ||
           reader["targets"].size()>MAX_TARGETS)
            return fail(err,"Ugyldig RFID-konfigurasjon.");
        s.rfid.enabled=reader["enabled"].as<bool>();
        s.rfid.legacyUid=reader["legacyUid"].as<bool>();
        if(s.rfid.enabled&&!RFID_SUPPORTED)return fail(err,"RFID støttes foreløpig på vanlig ESP32.");
        for(JsonVariantConst key:reader["targets"].as<JsonArrayConst>()){
            if(!key.is<const char*>())return fail(err,"Ugyldig RFID-mål.");
            int index=findTarget(s,key.as<const char*>());
            if(index<0||(s.rfid.targets&targetBit(index)))return fail(err,"Ukjent eller duplisert RFID-mål.");
            if(s.targets[index].useLocal)return fail(err,"RFID kort-ID krever E-Link eller vanlig TCP-mål.");
            s.rfid.targets|=targetBit(index);
        }
        if(s.rfid.enabled)for(size_t j=0;j<s.count;j++)
            if(rfidReservedPin(s.inputs[j].pin))return fail(err,"RFID bruker GPIO 5, 18, 19, 22 og 23. Flytt inngangen først.");
    }
    // Older configurations have no outputs and migrate without changes to inputs.
    s.outputCount=0;
    if(!validToken(v["outputToken"],s.outputToken))
        return fail(err,"Mottakstoken må være tomt eller 16-128 byte.");
    if(!v["outputs"].isNull() && (!v["outputs"].is<JsonArrayConst>() || v["outputs"].size()>MAX_OUTPUTS))
        return fail(err,"Maks 8 utganger.");
    for(JsonVariantConst item:v["outputs"].as<JsonArrayConst>()) {
        Output& o=s.outputs[s.outputCount];o=Output{};
        if(!item.is<JsonObjectConst>() || !intRange(item["pin"],0,48) ||
           !readString(item["id"],o.id,1,24) || !outputIdValid(o.id) || !item["activeLow"].is<bool>())
            return fail(err,"Ugyldig utgang: ID, GPIO eller polaritet.");
        o.pin=item["pin"].as<int>();o.activeLow=item["activeLow"].as<bool>();
        if(s.rfid.enabled&&rfidReservedPin(o.pin))return fail(err,"RFID bruker GPIO 5, 18, 19, 22 og 23. Flytt utgangen først.");
        if(!safeOutputPin(o.pin)) return fail(err,"GPIO kan ikke brukes som utgang.");
        for(size_t j=0;j<s.count;j++) if(s.inputs[j].pin==o.pin) return fail(err,"GPIO brukes allerede som inngang.");
        for(size_t j=0;j<s.outputCount;j++) if(s.outputs[j].pin==o.pin || s.outputs[j].id==o.id)
            return fail(err,"Utgangs-ID og GPIO må være unike.");
        // v0.6.0 source lists are intentionally ignored. The existing
        // receiver token remains the sole command-level access check.
        ++s.outputCount;
    }
    // Local output IDs must resolve on THIS device; remote IDs remain independent.
    for(size_t j=0;j<s.count;j++){
        const Input& i=s.inputs[j];
        bool local=false;
        for(size_t k=0;k<s.targetCount;k++)if((i.targets&targetBit(k))&&s.targets[k].useLocal)local=true;
        if(!local)continue;
        for(const String* command:{&i.press,&i.longPress}){
            if((command==&i.press&&i.mode==ButtonMode::Hold)||(command==&i.longPress&&(i.mode==ButtonMode::Press||i.mode==ButtonMode::Momentary)))continue;
            JsonDocument action;
            if(deserializeJson(action,*command)||action[0]!="set_output")return fail(err,"Lokalt mål krever utgangskommando.");
            const String id=action[1][0].as<String>();
            bool found=false;
            for(size_t k=0;k<s.outputCount;k++)if(s.outputs[k].id==id)found=true;
            if(!found)return fail(err,"Velg en eksisterende lokal utgangs-ID.");
        }
    }
    return true;
}
static void putCommand(JsonObject o, const char* key, const String& text) {
    if (!text.length()) { o[key]=nullptr; return; }
    JsonDocument tmp;
    if (deserializeJson(tmp,text)) o[key]=nullptr;
    else o[key].set(tmp.as<JsonVariantConst>());
}
void encodeRfidSettings(const Settings& s,JsonObject out){
    out["enabled"]=s.rfid.enabled;
    out["legacyUid"]=s.rfid.legacyUid;
    auto targets=out["targets"].to<JsonArray>();
    for(size_t j=0;j<s.targetCount;j++)if(s.rfid.targets&targetBit(j))targets.add(s.targets[j].key);
}
void preserveRfidSettings(JsonDocument& d,const Settings& current){
    if(d["rfid"].isNull())encodeRfidSettings(current,d["rfid"].to<JsonObject>());
}
void encodeSettings(const Settings& s, JsonDocument& d, bool secrets) {
    d.clear(); d["schema"]=2; d["name"]=s.name; d["hostname"]=s.hostname;
    encodeRfidSettings(s,d["rfid"].to<JsonObject>());
    d["ssid"]=s.ssid; d["adminEnabled"]=s.adminEnabled;
    d["wifiMode"]=wifiModeName(s.wifiMode);d["apSsid"]=s.apSsid;d["apAddress"]=s.apAddress;
    if(secrets)d["apPassword"]=s.apPassword;else d["hasApPassword"]=s.apPassword.length()>0;
    if(secrets)d["outputToken"]=s.outputToken;
    else d["hasOutputToken"]=s.outputToken.length()>0;
    JsonArray outputs=d["outputs"].to<JsonArray>();
    for(size_t j=0;j<s.outputCount;j++) {
        const Output& o=s.outputs[j];
        JsonObject item=outputs.add<JsonObject>();
        item["id"]=o.id;item["pin"]=o.pin;item["activeLow"]=o.activeLow;
    }
    d["elinkId"]=s.elinkId; d["searchPort"]=s.searchPort; d["elinkPort"]=s.elinkPort;
    if(secrets) {d["wifiPassword"]=s.wifiPassword; d["adminPassword"]=s.adminPassword;}
    else {d["hasWifiPassword"]=s.wifiPassword.length()>0; d["hasAdminPassword"]=s.adminPassword.length()>0;}
    JsonArray targets=d["targets"].to<JsonArray>();
    for(size_t j=0;j<s.targetCount;j++) {
        const Target& t=s.targets[j];
        JsonObject o=targets.add<JsonObject>();
        o["key"]=t.key; o["name"]=t.name; o["transport"]=t.useLocal?"local":t.useELink?"elink":"tcp";
        if(t.useELink) {
            o["peer"]=t.peer;
            if(secrets) o["token"]=t.token;
            else o["hasToken"]=t.token.length()>0;
        } else if(!t.useLocal) {o["ip"]=t.ip; o["port"]=t.port;}
    }
    JsonArray a=d["inputs"].to<JsonArray>();
    for(size_t j=0;j<s.count;j++) {
        const Input& i=s.inputs[j];
        JsonObject o=a.add<JsonObject>();
        o["name"]=i.name; o["pin"]=i.pin;
        o["mode"]=i.mode==ButtonMode::Press?"press":i.mode==ButtonMode::Hold?"hold":i.mode==ButtonMode::Momentary?"momentary":"both";
        o["debounce"]=i.debounce; o["hold"]=i.hold;
        JsonArray selected=o["targets"].to<JsonArray>();
        for(size_t k=0;k<s.targetCount;k++) if(i.targets&targetBit(k)) selected.add(s.targets[k].key);
        putCommand(o,"press",i.press); putCommand(o,"longPress",i.longPress);
    }
}
