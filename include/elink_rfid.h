#pragma once
// Included after enqueueTargets(). Only this worker touches the SPI bus.
// It never reads cfg or uses network functions; all dispatch is on the main loop.
#include "rfid_logic.h"
#if defined(CONFIG_IDF_TARGET_ESP32)
#include <SPI.h>
#include <MFRC522.h>
#endif

struct RfidSnapshot {
    bool ready=false, present=false;
    uint32_t dropped=0;
};
static RfidSnapshot rfidSnapshot;
static QueueHandle_t rfidEvents=nullptr, rfidSnapshots=nullptr;
static char rfidLastUid[21]={}, rfidLastCardId[21]={};
static bool rfidStarted=false, rfidIncompatible=false;
static uint32_t rfidDropped=0;

#if defined(CONFIG_IDF_TARGET_ESP32)
static void rfidWorker(void*) {
    SPI.begin(RFID_SCK,RFID_MISO,RFID_MOSI,RFID_CS);
    MFRC522 reader(RFID_CS,RFID_RST);
    RfidPresence presence;
    RfidSnapshot sample;
    uint32_t nextInit=0;
    for(;;){
        const uint32_t now=millis();
        if(!sample.ready){
            if(int32_t(now-nextInit)>=0){
                reader.PCD_Init();
                nextInit=millis()+2000;
                const byte ver=reader.PCD_ReadRegister(MFRC522::VersionReg);
                sample.ready=ver!=0&&ver!=0xff;
            }
        }else{
            const byte ver=reader.PCD_ReadRegister(MFRC522::VersionReg);
            if(ver==0||ver==0xff){
                // Do not immediately re-arm if the reader resets with a card
                // still held over it. Require a confirmed absence.
                sample.ready=false;presence.uncertain();nextInit=now+2000;
            }else{
                byte atqa[2],len=sizeof(atqa);
                const auto wake=reader.PICC_WakeupA(atqa,&len);
                if(wake==MFRC522::STATUS_TIMEOUT)presence.absent(millis());
                else if(wake==MFRC522::STATUS_OK){
                    MFRC522::Uid card{};
                    if(reader.PICC_Select(&card)==MFRC522::STATUS_OK){
                        RfidUid uid;
                        if(card.size<=sizeof(uid.bytes)){
                            uid.size=card.size;memcpy(uid.bytes,card.uidByte,card.size);
                            if(presence.seen(uid)&&xQueueSend(rfidEvents,&uid,0)!=pdTRUE)++sample.dropped;
                        }
                        // HALT frees ACTIVE state; WUPA will detect the same
                        // card on later polls, including while it is held.
                        if(reader.PICC_HaltA()!=MFRC522::STATUS_OK){
                            reader.PCD_AntennaOff();vTaskDelay(pdMS_TO_TICKS(8));reader.PCD_AntennaOn();
                        }
                        reader.PCD_StopCrypto1();
                    }else{presence.uncertain();reader.PCD_AntennaOff();vTaskDelay(pdMS_TO_TICKS(8));reader.PCD_AntennaOn();}
                }else presence.uncertain(); // collision/CRC error is not removal
            }
        }
        sample.present=presence.present();
        xQueueOverwrite(rfidSnapshots,&sample);
        vTaskDelay(pdMS_TO_TICKS(80));
    }
}
#endif

static void beginRfid(){
#if defined(CONFIG_IDF_TARGET_ESP32)
    if(!cfg.rfid.enabled)return;
    rfidEvents=xQueueCreate(8,sizeof(RfidUid));
    rfidSnapshots=xQueueCreate(1,sizeof(RfidSnapshot));
    if(!rfidEvents||!rfidSnapshots||xTaskCreate(rfidWorker,"rfid",4096,nullptr,1,nullptr)!=pdPASS){
        if(rfidEvents)vQueueDelete(rfidEvents);
        if(rfidSnapshots)vQueueDelete(rfidSnapshots);
        rfidEvents=nullptr;rfidSnapshots=nullptr;
        logLine("RFID: kunne ikke starte lesertråd.");
        return;
    }
    rfidStarted=true;
    logLine("RFID: starter kortleser.");
#endif
}

static void pollRfid(){
    if(!rfidStarted||!cfg.rfid.enabled||restartPending)return;
    RfidSnapshot sample;
    if(xQueueReceive(rfidSnapshots,&sample,0)==pdTRUE){
        if(sample.ready!=rfidSnapshot.ready)logLine(sample.ready?"RFID: leser klar.":"RFID: mistet kontakt med leser.");
        if(sample.dropped!=rfidDropped){logLine("RFID: kortlesingskø full.");rfidDropped=sample.dropped;}
        rfidSnapshot=sample;
    }
    RfidUid uid;
    // Bounded work; network output uses the same validated command routing
    // as physical inputs, not SPI worker or a separate TCP connection.
    for(unsigned count=0;count<8&&xQueueReceive(rfidEvents,&uid,0)==pdTRUE;++count){
        if(!formatRfidUid(uid,false,rfidLastUid))continue;
        rfidIncompatible=!formatRfidUid(uid,cfg.rfid.legacyUid,rfidLastCardId);
        if(rfidIncompatible){
            logLine("RFID: 7/10-byte UID krever vanlig UID-format.");
            continue;
        }
        JsonDocument doc;auto command=doc.to<JsonArray>();
        command.add("spill_sang_fra_kort");command.add<JsonArray>().add(rfidLastCardId);
        String encoded,error;
        if(!validCommand(doc.as<JsonVariantConst>(),encoded,error)){logLine("RFID: "+error);continue;}
        logLine(String("RFID: ")+rfidLastCardId);
        if(cfg.rfid.targets)enqueueTargets(cfg.rfid.targets,encoded,String("RFID / ")+rfidLastCardId);
    }
}

static void encodeRfidStatus(JsonObject out){
    out["supported"]=RFID_SUPPORTED;
    out["enabled"]=cfg.rfid.enabled;
    out["state"]=!cfg.rfid.enabled?"disabled":!rfidStarted?"error":rfidSnapshot.ready?"ready":"waiting";
    out["present"]=rfidSnapshot.ready&&rfidSnapshot.present;
    out["lastUid"]=rfidLastUid;
    out["lastCardId"]=rfidLastCardId;
    out["incompatible"]=rfidIncompatible;
}
