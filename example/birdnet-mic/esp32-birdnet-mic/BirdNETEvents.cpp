#include "BirdNETEvents.h"
#include "AppRuntime.h"
#include "MaTouchDisplay.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "BirdEventStream.h"
#include "BirdEventMatch.h"
#include <SHA2Builder.h>
#include "freertos/queue.h"
#include <math.h>

namespace birdnetevents {
namespace {
struct Config { char host[160], source[192], sourceId[16]; uint32_t revision; bool active; };
struct Result {
    char name[97],scientific[97],stamp[33],id[64];
    uint8_t confidence;uint32_t revision,received;bool detection;
    char state[32];
};
QueueHandle_t configQueue=nullptr,resultQueue=nullptr;
TaskHandle_t task=nullptr;
String host,sourceUrl,lastSource,lastId;
uint32_t revision=1,lastReceived=0;
bool initialized=false,lastActive=false,connected=false;
char currentState[32]="Not configured";
BirdEventStream decoder;

void publish(const Config& config,const char* state) {
    Result result={};result.revision=config.revision;
    strlcpy(result.state,state,sizeof(result.state));result.received=millis();
    xQueueSend(resultQueue,&result,0);
}
void ascii(char* out,size_t size,const char* input) {
    size_t i=0;
    for(;input&&input[i]&&i+1<size;++i) {
        const unsigned char c=input[i];out[i]=c>=32&&c<=126?c:'?';
    }
    out[i]=0;
}
void dispatch(const Config& config,const char* event,const char* data) {
    JsonDocument json;
    if(deserializeJson(json,data,DeserializationOption::NestingLimit(10)))return;
    const char* type=json["eventType"] | "";
    // Match the installed BirdNET-Go dashboard: named detection events and
    // message events containing eventType=detection both use flat payloads.
    if(!birdDetectionEvent(event,type,!json["id"].isNull()))return;
    const char* source=json["source"]["id"] | "";
    if(!birdSourceMatches(source,config.source,config.sourceId))return;
    const char* model=json["modelType"] | "bird";
    if(strcmp(model,"bird"))return;
    const char* name=json["commonName"] | "";
    if(!*name || !json["confidence"].is<float>())return;
    const float confidence=json["confidence"].as<float>();
    if(!isfinite(confidence)||confidence<0||confidence>1)return;
    Result result={};result.revision=config.revision;result.detection=true;result.received=millis();
    ascii(result.name,sizeof(result.name),name);
    ascii(result.scientific,sizeof(result.scientific),json["scientificName"] | "");
    String stamp=json["timestamp"] | "";
    if(stamp.isEmpty())stamp=String(json["date"] | "")+" "+String(json["time"] | "");
    stamp.replace('T',' ');
    ascii(result.stamp,sizeof(result.stamp),stamp.substring(0,19).c_str());
    String id=json["id"].as<String>();
    if(id.isEmpty()||id=="null")id=stamp+name;
    ascii(result.id,sizeof(result.id),id.c_str());
    result.confidence=uint8_t(confidence*100.0f+0.5f);
    strlcpy(result.state,"Connected",sizeof(result.state));
    // Detections are handed over immediately; main loop owns display strings.
    xQueueSend(resultQueue,&result,pdMS_TO_TICKS(100));
}
void worker(void*) {
    Config config={};
    for(;;) {
        if(xQueuePeek(configQueue,&config,0)!=pdTRUE||!config.active||!config.host[0]) {
            vTaskDelay(pdMS_TO_TICKS(250));continue;
        }
        publish(config,"Connecting");
        WiFiClient client;HTTPClient http;
        http.useHTTP10(true); // Identity body framing for the long-lived SSE stream.
        http.setConnectTimeout(2000);http.setTimeout(2000);
        const char* keys[]={"Content-Type"};http.collectHeaders(keys,1);
        bool ready=http.begin(client,String(config.host)+"/api/v2/detections/stream");
        int code=-1;
        if(ready){http.addHeader("Accept","text/event-stream");http.addHeader("Cache-Control","no-cache");code=http.GET();}
        if(code==200&&http.header("Content-Type").startsWith("text/event-stream")) {
            decoder.reset();publish(config,"Connected");
            auto* stream=http.getStreamPtr();
            uint32_t lastByte=millis(),lastReport=millis();
            while(http.connected()||stream->available()) {
                Config next={};xQueuePeek(configQueue,&next,0);
                if(next.revision!=config.revision||!next.active)break;
                int budget=512;
                while(budget-->0&&stream->available()) {
                    const int c=stream->read();if(c<0)break;
                    lastByte=millis();
                    if(decoder.feed(char(c))) {dispatch(config,decoder.event,decoder.data);decoder.reset();}
                }
                // Heartbeats only establish link health; they never change a bird result.
                if(uint32_t(millis()-lastReport)>10000&&uint32_t(millis()-lastByte)<15000) {
                    publish(config,"Connected");lastReport=millis();
                }
                if(uint32_t(millis()-lastByte)>60000)break;
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            publish(config,"Disconnected");
        } else publish(config,code==401||code==403?"API requires login":code==404?"SSE endpoint not found":"Connection failed");
        http.end();
        // Reconnect only after disconnect/error, never poll detection history.
        for(int i=0;i<50;++i) {
            Config next={};xQueuePeek(configQueue,&next,0);
            if(next.revision!=config.revision||!next.active)break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}
void configure(bool active) {
    Config config={};config.revision=revision;config.active=active;
    strlcpy(config.host,host.c_str(),sizeof(config.host));
    const String desired=sourceUrl.length()?sourceUrl:"rtsp://"+WiFi.localIP().toString()+":8554/audio1";
    lastSource=desired;lastActive=active;
    strlcpy(config.source,desired.c_str(),sizeof(config.source));
    // BirdNET-Go SSE uses rtsp_ + first eight SHA-256 hex characters of the
    // exact source URI. Its recent-records API instead exposes the URI itself.
    SHA256Builder hash;
    hash.begin();
    hash.add(reinterpret_cast<const uint8_t*>(desired.c_str()),desired.length());
    hash.calculate();
    uint8_t digest[32]={};hash.getBytes(digest);
    snprintf(config.sourceId,sizeof(config.sourceId),"rtsp_%02x%02x%02x%02x",
             unsigned(digest[0]),unsigned(digest[1]),unsigned(digest[2]),unsigned(digest[3]));
    xQueueOverwrite(configQueue,&config);
}
}
void begin() {
    if(initialized)return;
    initialized=true;
    Preferences settings;
    if(settings.begin("birdnet-events",true)) {host=settings.getString("host","");sourceUrl=settings.getString("source","");settings.end();}
}
String server(){begin();return host;}
String source(){begin();return sourceUrl;}
const char* status(){return currentState;}
bool online(){return connected&&uint32_t(millis()-lastReceived)<45000;}
bool save(const String& input,const String& source) {
    String normalized=input;normalized.trim();while(normalized.endsWith("/"))normalized.remove(normalized.length()-1);
    // The PC base address must be reachable from the ESP32, not localhost.
    if(normalized.length()>=160||source.length()>=192)return false;
    if(normalized.length()) {
        if(!normalized.startsWith("http://"))return false;
        const String authority=normalized.substring(7);
        if(authority.isEmpty()||authority.indexOf('/')>=0||authority.indexOf('@')>=0||authority.indexOf('?')>=0||authority.indexOf('#')>=0||
           authority.indexOf(' ')>=0||authority.startsWith("localhost")||authority.startsWith("127.")||authority.startsWith("0.0.0.0"))return false;
    }
    for(size_t i=0;i<normalized.length();++i)if(normalized[i]<33||normalized[i]>126)return false;
    for(size_t i=0;i<source.length();++i)if(source[i]<32||source[i]>126)return false;
    Preferences settings;if(!settings.begin("birdnet-events",false))return false;
    const bool ok=settings.putString("host",normalized)==normalized.length()&&settings.putString("source",source)==source.length();settings.end();
    if(!ok)return false;
    host=normalized;sourceUrl=source;++revision;lastId="";connected=false;
    matouchdisplay::clearBird();
    strlcpy(currentState,host.length()?"Connecting":"Not configured",sizeof(currentState));
    return true;
}
void loop() {
    begin();
    const bool active=s3BoardVariant==matouchboard::MaTouch&&WiFi.status()==WL_CONNECTED;
    if(!task&&host.length()&&active) {
        if(!configQueue)configQueue=xQueueCreate(1,sizeof(Config));
        if(!resultQueue)resultQueue=xQueueCreate(8,sizeof(Result));
        if(!configQueue||!resultQueue){strlcpy(currentState,"No queue memory",sizeof(currentState));return;}
        configure(active);
        if(xTaskCreate(worker,"BirdNET-SSE",12288,nullptr,1,&task)!=pdPASS){task=nullptr;strlcpy(currentState,"No task memory",sizeof(currentState));return;}
    }
    if(!task)return;
    const String desired=sourceUrl.length()?sourceUrl:"rtsp://"+WiFi.localIP().toString()+":8554/audio1";
    static uint32_t sentRevision=0;
    if(active!=lastActive||desired!=lastSource||sentRevision!=revision) {
        if(active!=lastActive||desired!=lastSource)++revision;
        configure(active);sentRevision=revision;
    }
    Result result;
    while(xQueueReceive(resultQueue,&result,0)==pdTRUE) {
        if(result.revision!=revision)continue;
        if(strcmp(currentState,result.state))simplePrintln(String("BirdNET events: ")+result.state);
        strlcpy(currentState,result.state,sizeof(currentState));
        connected=!strcmp(result.state,"Connected");lastReceived=result.received;
        if(result.detection&&lastId!=result.id) {
            lastId=result.id;
            matouchdisplay::updateBird(result.name,result.scientific,result.stamp,result.confidence,0,true);
            simplePrintln(String("BirdNET detection: ")+result.name+" ("+String(result.confidence)+"%)");
        }
    }
    if(!active){connected=false;strlcpy(currentState,"Wi-Fi disconnected",sizeof(currentState));}
}
}
