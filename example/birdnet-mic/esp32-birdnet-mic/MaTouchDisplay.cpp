#include "AppRuntime.h"
#include "MaTouchDisplay.h"
#include "BirdNETEvents.h"
#include <math.h>

namespace matouchdisplay {
namespace {
struct BirdResult {
    String name, scientific, detectedAt;
    uint8_t confidence=0;
    uint32_t received=0, ageSeconds=0, revision=0;
    bool available=false;
} bird;
}
void clearBird() {
    const uint32_t revision=bird.revision+1;
    bird=BirdResult{};bird.revision=revision;
}
void updateBird(const String& name,const String& scientific,const String& detectedAt,
                uint8_t confidence,uint32_t ageSeconds,bool available) {
    if(bird.available!=available||bird.name!=name||bird.scientific!=scientific||
       bird.detectedAt!=detectedAt||bird.confidence!=confidence)++bird.revision;
    bird.name=name;bird.scientific=scientific;bird.detectedAt=detectedAt;
    bird.confidence=confidence;bird.ageSeconds=ageSeconds;
    bird.available=available;bird.received=millis();
}
}

// Install "Adafruit ST7735 and ST7789 Library" and its GFX/BusIO dependencies.
// GT911 touch uses the board's bb_captouch library. No LVGL is needed.
#include <SPI.h>
#include <Adafruit_ST7789.h>
#include <bb_captouch.h>
#include <esp_heap_caps.h>
#include <new>

namespace matouchdisplay {
namespace {
constexpr uint16_t kColorBG=0x0862, kColorCARD=0x10E4, kColorEDGE=0x21A7;
constexpr uint16_t kColorINK=0xEF9D, kColorMUTED=0x8C72, kColorMINT=0x4F35, kColorBLUE=0x555F, kColorAMBER=0xFD88;
SPIClass* bus=nullptr;
Adafruit_ST7789* lcd=nullptr;
Adafruit_GFX* draw=nullptr;
// Explicit PSRAM allocation: do not consume the audio/DMA internal heap.
class PageCanvas : public GFXcanvas16 {
public:
    PageCanvas() : GFXcanvas16(320,240,false) {
        buffer=static_cast<uint16_t*>(heap_caps_malloc(320*240*sizeof(uint16_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    }
    ~PageCanvas() { if(buffer)heap_caps_free(buffer);buffer=nullptr; }
};
PageCanvas* pageCanvas=nullptr;
bool initialized=false, attempted=false, visible=false;
uint32_t tick=0;
uint8_t band=0;
int oldBars=-1;
String values[8];
BBCapTouch touch;
bool touchReady=false, touchDown=false, birdsPage=false;
uint32_t touchTick=0, lastPageChange=0, lastTouchSeen=0, pageRevision=UINT32_MAX;

void navigation();
void resultShell();
void renderPage();

void text(int x,int y,const String& value,uint16_t color,uint8_t size=1) {
    draw->setTextColor(color);draw->setTextSize(size);draw->setCursor(x,y);draw->print(value);
}
void field(uint8_t key,int x,int y,int w,const String& value,uint16_t color,uint8_t size=1) {
    // Default GFX font occupies six pixels per character, including spacing.
    // Never draw outside the region erased by the next update.
    const String fitted=value.substring(0,w/(6*size));
    if(values[key]==fitted)return;
    values[key]=fitted;draw->fillRect(x,y,w,8*size,kColorCARD);text(x,y,fitted,color,size);
}
void shell() {
    draw->fillScreen(kColorBG);draw->setTextWrap(false);
    // Built-in GFX font: CP437 0xF8 is the degree symbol (not UTF-8).
    draw->cp437(true);
    // Small bird mark; all artwork is drawn locally, with no image allocation.
    draw->fillCircle(22,23,10,kColorMINT);draw->fillCircle(30,17,6,kColorMINT);
    draw->fillTriangle(35,16,42,19,35,21,kColorMINT);draw->fillCircle(32,16,1,kColorBG);
    draw->drawLine(15,29,10,35,kColorMINT);
    text(50,11,"BirdNET",kColorINK,2);text(51,32,"FIELD AUDIO / MATOUCH",kColorMUTED);
    draw->fillRoundRect(12,53,296,57,10,kColorCARD);
    text(24,63,"AUDIO LINK",kColorMUTED);
    draw->fillRoundRect(12,119,296,49,10,kColorCARD);
    text(24,128,"MIC LEVEL",kColorMUTED);text(249,128,"dBFS",kColorMUTED);
    draw->fillRoundRect(12,177,144,48,9,kColorCARD);
    draw->fillRoundRect(164,177,144,48,9,kColorCARD);
    text(23,185,"NETWORK / IP",kColorMUTED);text(175,185,"SYSTEM",kColorMUTED);
    navigation();
    for(auto& value:values)value="";
    oldBars=-1;
}
bool begin() {
    // Board reference: DC21, CS40, SCK48, MOSI13, MISO12; SD CS47.
    // Keep the unused shared-bus peripheral deselected so it cannot interfere with the LCD.
    pinMode(47,OUTPUT);digitalWrite(47,HIGH);
    pinMode(45,OUTPUT);digitalWrite(45,LOW);
    // Reuse these objects if the saved board is switched away and back.
    if(!bus)bus=new(std::nothrow) SPIClass(HSPI);
    if(!bus)return false;
    bus->begin(48,12,13,40);
    if(!lcd)lcd=new(std::nothrow) Adafruit_ST7789(bus,40,21,-1);
    if(!lcd)return false;
    draw=lcd;
    lcd->init(240,320,SPI_MODE0);
    lcd->setSPISpeed(20000000);
    lcd->setRotation(1);
    lcd->invertDisplay(true);
    if(!pageCanvas)pageCanvas=new(std::nothrow) PageCanvas;
    simplePrintln(pageCanvas&&pageCanvas->getBuffer()?"MaTouch page buffer ready: 150 KiB PSRAM":"MaTouch page buffer unavailable; direct drawing fallback");
    if(!touchReady) {
        const int touchResult=touch.init(39,38,18,14,100000);
        touchReady=touchResult==CT_SUCCESS;
        Wire.setTimeOut(20);
        simplePrintln(String("MaTouch touch: init=")+String(touchResult)+
                      ", sensor="+String(touch.sensorType())+", SDA=39 SCL=38");
        simplePrintln(touchReady?"MaTouch touch ready: tap STATUS or BIRDS tab":"MaTouch touch initialization failed");
    }
    simplePrintln("MaTouch LCD ready: ST7789V 320x240, SPI 20 MHz");
    return true;
}
void meter() {
    const bool running=audioProducerRunning&&!overheatLatched;
    const uint16_t peak=running?lastPeakAbs16:0;
    const float db=peak?20.0f*log10f(float(peak)/32768.0f):-60.0f;
    int bars=int((db+60.0f)*28.0f/60.0f);
    if(bars<0)bars=0;
    if(bars>28)bars=28;
    for(int i=0;i<28;++i) {
        if(oldBars>=0 && ((i<oldBars)==(i<bars)))continue;
        draw->fillRoundRect(24+i*10,147,7,10,2,i<bars?(i>=25?kColorAMBER:i>=21?kColorBLUE:kColorMINT):kColorEDGE);
    }
    oldBars=bars;
    field(0,206,128,39,String(db<-60?-60:db,0),audioClippedLastBlock?kColorAMBER:kColorINK);
}
void status() {
    const bool wifi=WiFi.status()==WL_CONNECTED;
    const auto mic=microphoneSignal.state(millis(),audioProducerRunning&&!overheatLatched);
    const bool streaming=streamStats[0].streaming||streamStats[1].streaming;
    const bool healthy=mic==MicrophoneSignal::Healthy;
    const char* title=overheatLatched?"COOLING DOWN":!wifi?"CONNECTING":!healthy?"CHECK MIC":streaming?"LIVE STREAM":"READY";
    const uint16_t color=overheatLatched||!healthy?kColorAMBER:streaming?kColorMINT:kColorBLUE;
    field(1,24,80,269,title,color,2);
    String detail=wifi?String(WiFi.RSSI())+" dBm":String("OFFLINE");
    detail+=" / "+String(currentSampleRate/1000)+" kHz";
    field(2,175,63,125,detail,kColorMUTED);
}
void network() {
    const bool wifi=WiFi.status()==WL_CONNECTED;
    const IPAddress address=wifi?WiFi.localIP():WiFi.softAPIP();
    const bool hasAddress=uint32_t(address)!=0;
    const String ip=hasAddress?address.toString():String("Not connected");
    if(values[3]!=ip) simplePrintln(String("MaTouch screen IP (")+(wifi?"Home Wi-Fi":"Device hotspot")+"): "+ip);
    field(3,23,199,122,ip,hasAddress?kColorINK:kColorAMBER);
    field(4,23,212,122,wifi?"Home Wi-Fi address":hasAddress?"Device hotspot IP":"Waiting for Wi-Fi",kColorMUTED);
}
void system() {
    const String unit=String(char(0xF8))+"C";
    const String temp=(lastTemperatureValid?String(lastTemperatureC,1):String("--"))+" "+unit;
    field(5,175,199,121,temp+" / "+String(getRtspClientCount())+" client",kColorINK);
    const uint32_t seconds=millis()/1000;
    char uptime[24];snprintf(uptime,sizeof(uptime),"UP %luh %02lum",(unsigned long)(seconds/3600),(unsigned long)((seconds/60)%60));
    field(6,175,212,121,uptime,kColorMUTED);
}
void navigation() {
    draw->fillRect(0,225,320,15,kColorBG);
    draw->fillRoundRect(12,226,144,14,4,birdsPage?kColorCARD:kColorBLUE);
    draw->fillRoundRect(164,226,144,14,4,birdsPage?kColorBLUE:kColorCARD);
    text(65,229,"STATUS",kColorINK);text(220,229,"BIRDS",kColorINK);
}
void nameLines(const String& name) {
    String remaining=name;
    for(int line=0;line<3 && remaining.length();++line) {
        int count=remaining.length()>23?23:remaining.length();
        if(remaining.length()>23) {
            const int space=remaining.lastIndexOf(' ',23);
            if(space>0)count=space;
        }
        String part=remaining.substring(0,count);
        remaining=remaining.substring(count);remaining.trim();
        if(line==2 && remaining.length())part=part.substring(0,20)+"...";
        text(24,78+line*19,part,kColorINK,2);
    }
}
void resultShell() {
    shell();
    draw->fillRect(0,51,320,174,kColorBG);
    draw->fillRoundRect(12,53,296,106,10,kColorCARD);
    draw->fillRoundRect(12,166,296,59,10,kColorCARD);
    text(24,63,"LATEST DETECTION",kColorMUTED);
    if(bird.available) {
        nameLines(bird.name);
        text(24,142,bird.scientific.substring(0,46),kColorMUTED);
        text(24,177,String(bird.confidence)+"%",kColorMINT,2);
        text(24,199,"CONFIDENCE",kColorMUTED);
        text(100,177,bird.detectedAt.substring(0,32),kColorINK);
        text(24,213,"Saved result / not live identification",kColorMUTED);
    } else {
        text(24,84,"Listening for birds",kColorINK,2);
        text(24,116,"Waiting for a NEW detection.",kColorMUTED);
        text(24,178,"BirdNET-Go event stream",kColorINK);
        text(24,195,"Set PC address at /birdnet",kColorMUTED);
    }
    pageRevision=bird.revision;
}
void resultStatus() {
    if(pageRevision!=bird.revision){renderPage();return;}
    const bool online=birdnetevents::online();
    field(7,212,63,84,online?"PC LINK OK":"PC OFFLINE",online?kColorMINT:kColorAMBER);
    if(bird.available) {
        const uint64_t age=uint64_t(bird.ageSeconds)+uint32_t(millis()-bird.received)/1000;
        String ago=age<60?String((unsigned long)age)+" sec ago":age<3600?String((unsigned long)(age/60))+" min ago":age<86400?String((unsigned long)(age/3600))+" hr ago":String((unsigned long)(age/86400))+" day(s) ago";
        field(0,100,195,194,"Received "+ago,kColorMUTED);
    }
}
void renderPage() {
    const bool buffered=pageCanvas&&pageCanvas->getBuffer();
    draw=buffered?static_cast<Adafruit_GFX*>(pageCanvas):static_cast<Adafruit_GFX*>(lcd);
    if(birdsPage){resultShell();resultStatus();}
    else {shell();status();network();system();meter();}
    if(buffered) {
        // One complete prepared image; no visible clear-then-redraw sequence.
        lcd->startWrite();
        lcd->setAddrWindow(0,0,320,240);
        lcd->writePixels(pageCanvas->getBuffer(),320UL*240UL);
        lcd->endWrite();
    }
    draw=lcd;
    // Normal dynamic updates use the same fixed-font settings as the canvas.
    lcd->setTextWrap(false);lcd->cp437(true);
}
void pollTouch() {
    if(!touchReady || uint32_t(millis()-touchTick)<40)return;
    touchTick=millis();
    TOUCHINFO points={};
    const bool down=touch.getSamples(&points)>0 && points.count>0;
    if(!down) {
        // GT911 can report "no fresh data" while a finger is still held down.
        // Require a quiet interval instead of treating one empty poll as release.
        if(uint32_t(millis()-lastTouchSeen)>=250)touchDown=false;
        return;
    }
    lastTouchSeen=millis();
    if(touchDown)return;
    touchDown=true;
    simplePrintln(String("MaTouch tap: raw x=")+String(points.x[0])+", y="+String(points.y[0]));
    // Hardware test: raw Y runs right-to-left relative to the landscape LCD.
    const int x=319-int(points.y[0]), y=points.x[0];
    if(y<226||y>=240)return;
    bool next;
    if(x>=12&&x<156)next=false;
    else if(x>=164&&x<308)next=true;
    else return;
    if(next==birdsPage)return;
    if(uint32_t(millis()-lastPageChange)<500)return;
    lastPageChange=millis();
    birdsPage=next;
    renderPage();
}
}
void loop() {
    if(s3BoardVariant!=matouchboard::MaTouch) {
        if(visible)digitalWrite(45,LOW);
        visible=false;initialized=false;attempted=false;return;
    }
    if(!initialized) {
        if(attempted)return;
        attempted=true;initialized=begin();
        if(!initialized){simplePrintln("MaTouch LCD initialization failed; audio continues");return;}
        renderPage();
    }
    if(!visible){digitalWrite(45,HIGH);visible=true;}
    pollTouch();
    // Refresh only a small region per turn, after RTSP/browser audio servicing.
    // Full-page PSRAM drawing is reserved for page and bird-result changes.
    if(uint32_t(millis()-tick)<100)return;
    tick=millis();
    if(birdsPage){resultStatus();return;}
    if((band++&1)==0)meter();
    else switch((band/2)%3){case 0:status();break;case 1:network();break;default:system();break;}
}
}
