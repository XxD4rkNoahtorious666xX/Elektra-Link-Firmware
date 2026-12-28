#include "elink_request.h"

bool makeELinkRequest(const String& command, const char* requestId,
                      const String& token, String& payload) {
    JsonDocument original;
    if (deserializeJson(original,command) || !original.is<JsonArray>() ||
        original.size()!=2 || !original[0].is<const char*>() ||
        !original[1].is<JsonArray>()) return false;
    JsonDocument request;
    request["request_id"]=requestId;
    request["command"]=original[0].as<const char*>();
    request["args"]=original[1].as<JsonArrayConst>();
    if (token.length()) request["token"]=token;
    if (request.overflowed()) return false;
    payload="";
    return serializeJson(request,payload)>0 && payload.length()<=2048;
}

bool parseELinkReply(const char* payload, String& requestId,
                     bool& success, String& detail) {
    JsonDocument response;
    if (deserializeJson(response,payload) || !response.is<JsonObject>() ||
        !response["request_id"].is<const char*>() ||
        !response["success"].is<bool>()) return false;
    requestId=response["request_id"].as<const char*>();
    if (requestId.length()==0 || requestId.length()>32) return false;
    success=response["success"].as<bool>();
    if (!success) {
        detail=response["error"] | "Server avviste kommandoen.";
    } else if (response["result"].is<bool>() && !response["result"].as<bool>()) {
        success=false;
        detail="Serveren svarte result=false.";
    } else {
        detail="Serveren bekreftet kommandoen.";
    }
    return true;
}
