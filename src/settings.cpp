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
        if (a.size()!=2 || !textValue(a[0],1) || !textValue(a[1],1))
            return fail(err, "spill_sang_fra_kort: [database, kort-ID].");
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
bool parseSettings(JsonVariantConst v, Settings& s, String& err) {
    if (!v.is<JsonObjectConst>() || !intRange(v["schema"],1,1))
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
    if (!readString(v["serverIp"],s.serverIp,0,15) || !intRange(v["port"],1,65535))
        return fail(err,"Ugyldig server-IP eller TCP-port.");
    IPAddress ip;
    if (s.serverIp.length() && (!ip.fromString(s.serverIp.c_str()) || ip.toString()!=s.serverIp ||
        ip[0]==0 || ip[0]==127 || ip[0]>=224))
        return fail(err,"Bruk EKS-serverens IPv4-adresse (unicast).");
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
            // Only spill_sang has the start/stopp boolean. Derive the stop
            // from the exact same parameters; never trust a second payload.
            JsonVariantConst press=e["press"];
            if (!i.press.length() || press[0].as<String>()!="spill_sang" ||
                !press[1][1].as<bool>())
                return fail(err,"Momentanknapp krever spill_sang med start=true.");
            JsonDocument stop;
            if (deserializeJson(stop,i.press)) return fail(err,"Ugyldig momentankommando.");
            stop[1][1]=false;
            if (!validCommand(stop.as<JsonVariantConst>(),i.release,err)) return false;
            i.longPress="";
        } else if ((i.mode!=ButtonMode::Hold && !i.press.length()) ||
                   (i.mode!=ButtonMode::Press && !i.longPress.length()))
            return fail(err,"Velg kommando for alle aktive utløsere.");
        ++s.count;
    }
    return true;
}
static void putCommand(JsonObject o, const char* key, const String& text) {
    if (!text.length()) { o[key]=nullptr; return; }
    JsonDocument tmp;
    if (deserializeJson(tmp,text)) o[key]=nullptr;
    else o[key].set(tmp.as<JsonVariantConst>());
}
void encodeSettings(const Settings& s, JsonDocument& d, bool secrets) {
    d.clear(); d["schema"]=1; d["name"]=s.name; d["hostname"]=s.hostname;
    d["ssid"]=s.ssid; d["serverIp"]=s.serverIp; d["port"]=s.port; d["adminEnabled"]=s.adminEnabled;
    if (secrets) { d["wifiPassword"]=s.wifiPassword; d["adminPassword"]=s.adminPassword; }
    else { d["hasWifiPassword"]=s.wifiPassword.length()>0; d["hasAdminPassword"]=s.adminPassword.length()>0; }
    JsonArray a=d["inputs"].to<JsonArray>();
    for(size_t j=0;j<s.count;j++) {
        const Input& i=s.inputs[j];
        JsonObject o=a.add<JsonObject>();
        o["name"]=i.name; o["pin"]=i.pin;
        o["mode"]=i.mode==ButtonMode::Press?"press":i.mode==ButtonMode::Hold?"hold":i.mode==ButtonMode::Momentary?"momentary":"both";
        o["debounce"]=i.debounce; o["hold"]=i.hold;
        putCommand(o,"press",i.press); putCommand(o,"longPress",i.longPress);
    }
}
