#include <Arduino.h>
#ifndef HEATCONTROL_GIT_SHA
#define HEATCONTROL_GIT_SHA "unknown"
#endif
#ifndef HEATCONTROL_BUILD_NUMBER
#define HEATCONTROL_BUILD_NUMBER "0"
#endif
#define HEATCONTROL_VERSION "0.6.3"
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <WebServer.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include <time.h>
#include <math.h>
#include <esp32_smartdisplay.h>
#include <lvgl.h>
#include "HeatControlLcdFont.h"
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include "RoomSource.h"
#include "CircuitControl.h"

// HeatControl v0.6.3: deutsche Sonderzeichen auf dem LCD.
// Basis: v0.5.9, Simulation mit Niedervolt-Pruefstand-Automatik.
// OTA nur im Heim-WLAN (STA), nie im offenen Test-Access-Point.
#ifndef HEATCONTROL_OTA_PASSWORD
#define HEATCONTROL_OTA_PASSWORD ""
#endif
static void relayOff();
static void mixerStop();
static void relayUpdate();
static bool relayPinsInitialized = false;
// PCF8574 erkannt und initialisiert
static String relayDiagnosticJson();
static bool relayArmed=false;
static bool relayOtaInProgress=false;
static bool otaStarted=false;
static void maintainOTA(){
  if(WiFi.status()!=WL_CONNECTED){
if(otaStarted){ArduinoOTA.end();
    otaStarted=false;
    Serial.println("OTA: WLAN getrennt");
    }
return;
  }
  if(!otaStarted){
    if(strlen(HEATCONTROL_OTA_PASSWORD)<8){
static bool warned=false;
if(!warned){Serial.println("OTA: deaktiviert – Passwort in platformio.ini setzen (mind. 8 Zeichen)");
      warned=true;
      }
return;
    }
ArduinoOTA.setHostname("heatcontrol");
ArduinoOTA.setPassword(HEATCONTROL_OTA_PASSWORD);
ArduinoOTA.onStart([](){relayOtaInProgress=true;relayArmed=false;mixerStop();relayOff();Serial.println("OTA: Firmwaretransfer gestartet");});
ArduinoOTA.onEnd([](){Serial.println("OTA: abgeschlossen, Neustart");});
ArduinoOTA.onError([](ota_error_t error){relayOtaInProgress=false;relayOff();Serial.printf("OTA: Fehler %u\n",(unsigned)error);});
ArduinoOTA.begin();
    otaStarted=true;
Serial.print("OTA: bereit unter ");
    Serial.println(WiFi.localIP());
  }
ArduinoOTA.handle();
}
// Counters exported by scripts/patch_webserver_timeout.py (WebServer.cpp).
extern volatile uint32_t heatcontrolHttpParseMs;
extern volatile uint32_t heatcontrolHttpHandleMs;
extern volatile uint32_t heatcontrolHttpParseSeq;
extern volatile uint32_t heatcontrolHttpHandleSeq;
extern char heatcontrolHttpLastUri[96];
WebServer server(80);
Preferences prefs;
RoomSource roomSource;
float outsideTemp=NAN, roomTemp=NAN, boilerTemp=NAN;
float flowTemp=NAN, returnTemp=NAN;
static MixerPreview mixer;
static ExtensionConfig extensions;
static String extensionJson(){
 return String("{\"sensors\":")+(extensions.sensors()?"true":"false")+",\"mixer\":"+(extensions.mixer()?"true":"false")+"}";
}
float slope=1.2f, curveLevel=0.0f, targetRoom=21, hysteresis=5;
uint16_t minBurnerOnSeconds=30, minBurnerOffSeconds=20;
// Nur Testbetrieb
uint32_t lastBurnerTransitionMs=0;
bool burnerTransitionKnown=false;
float comfortRoom=21.0f, reducedRoom=17.0f, holidayRoom=15.0f;
bool scheduleEnabled=false, holidayEnabled=false;
// 0=Montag .. 6=Sonntag; bis zu 3 Zeitfenster je Tag.
struct Phase {
uint16_t from;
uint16_t to;
bool enabled;
};
Phase phases[7][3];
uint8_t phaseTempHalf[7][3]; // temperature in 0.5 C units, independent of legacy phase layout
int selectedDay=0, selectedPhase=0;
int64_t holidayStart=0, holidayEnd=0;
// Unix-Sekunden, Endzeit exklusiv
bool testClockEnabled=false;
int testWeekday=0, testMinute=720;
bool clockValid=false, holidayActive=false, comfortActive=true;
const char *tzRule="CET-1CEST,M3.5.0/2,M10.5.0/3";
bool automatic=true, burnerDemand=false;
bool manualMode=false, manualBurner=false, manualPump=false;
bool pumpDemand=false;
// Vor historySample() deklariert
// 0: Software-Temperatursimulation (Relais strikt gesperrt), 1: reale NTC am ADS1115.
uint8_t inputMode=1;
float virtualOutside=10.0f,virtualRoom=21.0f,virtualBoiler=45.0f;
static constexpr float POT_MAX_R=20000.0f;
bool simulationRunning=true; // Automatischer Start nur am Niedervolt-Pruefstand.
static bool sensorFaultLatched=false; // Hand-Brenner bleibt nach Sensor-/Grenzwertfehler AUS.
static uint8_t previousSensorFaultMask=255; // 255 = erster Messzyklus
uint32_t simCommandSequence=0;
// Simuliertes thermisches Modell, kein realer Brenner.
// Bei Brenner EIN: +0.20 C/s, bei AUS: -0.06 C/s (vereinfachtes Modell).
static constexpr float HEATING_C_PER_S=0.20f;
static constexpr float COOLING_C_PER_S=0.06f;
static constexpr float SIM_STEP_SECONDS=1.0f;
unsigned long lastTick=0;
uint32_t burnerStarts=0, burnerSeconds=0, simulationSeconds=0;
float oilLitersPerHour=2.0f;
// Schaetzwert, keine Messung
// Statistik: 5-Minuten-Samples, 7 Tage im RAM, optional in LittleFS gespeichert.
// Alle Laufzeiten und Verbrauchswerte stammen AUSSCHLIESSLICH aus der Simulation.
static constexpr size_t HISTORY_MAX=2016;
#include "HistorySample.h"
static HistorySample history[HISTORY_MAX];
static size_t historyCount=0,historyHead=0;
static bool historyFS=false;
static uint32_t pumpSeconds=0;
static uint32_t lastHistoryMs=0;
static uint32_t lastCounterSaveMs=0;
static uint32_t historyWrites=0;
static uint32_t historyWriteErrors=0;
static const char *HISTORY_FILE="/history.csv";
// Ereignislog: simulierte Anforderungen, keine Rueckmeldung vom realen Brenner.
static constexpr size_t EVENT_MAX=500;
struct EventEntry {
uint32_t epoch;
uint32_t uptime;
String kind;
String detail;
};
static EventEntry events[EVENT_MAX];
static size_t eventHead=0,eventCount=0;
static uint32_t eventFileErrors=0;
static String csvSafe(String s){s.replace(";",",");
s.replace("\r"," ");
s.replace("\n"," ");
return s;
}
static void eventLog(const String &kind,const String &detail){
time_t now=time(nullptr);
EventEntry e={(uint32_t)(now>1700000000?now:0),millis()/1000,kind,detail};
events[eventHead]=e;
  eventHead=(eventHead+1)%EVENT_MAX;
if(eventCount<EVENT_MAX)eventCount++;
Serial.printf("EVENT [%s] %s\n",kind.c_str(),detail.c_str());
if(!historyFS)return;
File f=LittleFS.open("/events.csv","a");
if(!f){eventFileErrors++;
  return;
  }
size_t n=f.printf("%lu;%lu;%s;%s\n",(unsigned long)e.epoch,(unsigned long)e.uptime,csvSafe(kind).c_str(),csvSafe(detail).c_str());
size_t size=f.size();
  f.close();
  if(!n)eventFileErrors++;
  if(size>250000){
LittleFS.remove("/events-old.csv");
if(!LittleFS.rename("/events.csv","/events-old.csv"))eventFileErrors++;
  }
}
static void eventLoadFromFlash(){
 if(!historyFS)return;
 for(const char *path : {"/events-old.csv","/events.csv"}){
  File f=LittleFS.open(path,"r");
  if(!f)continue;
  while(f.available()){
   String line=f.readStringUntil('\n');line.trim();
   int a=line.indexOf(';'),b=line.indexOf(';',a+1),c=line.indexOf(';',b+1);
   if(a<0||b<0||c<0)continue;
   EventEntry e={(uint32_t)strtoul(line.substring(0,a).c_str(),nullptr,10),
                 (uint32_t)strtoul(line.substring(a+1,b).c_str(),nullptr,10),
                 line.substring(b+1,c),line.substring(c+1)};
   events[eventHead]=e;eventHead=(eventHead+1)%EVENT_MAX;
   if(eventCount<EVENT_MAX)eventCount++;
  }
  f.close();
 }
}
static void eventSendJson(){
  // Batch JSON output: avoid a TCP/chunk write for every event.
  server.sendHeader("Cache-Control","no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200,"application/json","");
  String chunk;
  chunk.reserve(2048);
  chunk=String("{\"simulationOnly\":true,\"storage\":\"")+
    (historyFS?"LittleFS":"RAM")+"\",\"writeErrors\":"+
    String(eventFileErrors)+",\"events\":[";
  for(size_t i=0;i<eventCount;i++){
    const EventEntry &e=events[(eventHead+EVENT_MAX-eventCount+i)%EVENT_MAX];
    String d=e.detail;
    d.replace("\\","\\\\");
    d.replace("\"","\\\"");
    d.replace("\n","\\n");
    d.replace("\r","\\r");
    String item=String(i?",":"")+"{\"t\":"+String(e.epoch)+
      ",\"uptime\":"+String(e.uptime)+",\"type\":\""+e.kind+
      "\",\"detail\":\""+d+"\"}";
    if(chunk.length()+item.length()>1800 && chunk.length()){
      server.sendContent(chunk);
      chunk="";
    }
    chunk+=item;
  }
  chunk+="]}";
  server.sendContent(chunk);
  server.sendContent("");
}
static void eventSendCsv(){
  server.sendHeader("Content-Disposition","attachment; filename=heatcontrol-events.csv");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200,"text/csv; charset=utf-8","");
  String chunk;
  chunk.reserve(2048);
  chunk="epoch;uptime_s;typ;details\n";
  // Preserve full LittleFS event archive, including rotated file.
  if(historyFS){
    for(const char *name : {"/events-old.csv","/events.csv"}){
      File f=LittleFS.open(name,"r");
      if(!f)continue;
      while(f.available()){
        String line=f.readStringUntil('\n')+"\n";
        if(chunk.length()+line.length()>1800 && chunk.length()){
          server.sendContent(chunk);
          chunk="";
        }
        chunk+=line;
      }
      f.close();
    }
  }else{
    for(size_t i=0;i<eventCount;i++){
      const EventEntry &e=events[(eventHead+EVENT_MAX-eventCount+i)%EVENT_MAX];
      String line=String(e.epoch)+";"+String(e.uptime)+";"+
        csvSafe(e.kind)+";"+csvSafe(e.detail)+"\n";
      if(chunk.length()+line.length()>1800 && chunk.length()){
        server.sendContent(chunk);
        chunk="";
      }
      chunk+=line;
    }
  }
  if(chunk.length())server.sendContent(chunk);
  server.sendContent("");
}
static void historyInsert(const HistorySample &r){
history[historyHead]=r;
  historyHead=(historyHead+1)%HISTORY_MAX;
if(historyCount<HISTORY_MAX)historyCount++;
}
static HistorySample historyAt(size_t i){
return history[(historyHead+HISTORY_MAX-historyCount+i)%HISTORY_MAX];
}
static void historyInit(){
historyFS=LittleFS.begin(false);
if(!historyFS){Serial.println("STATISTIK: LittleFS nicht bereit, RAM-Aufzeichnung aktiv");
  return;
  }
File f=LittleFS.open(HISTORY_FILE,"r");
  if(f){
    while(f.available()){
String line=f.readStringUntil('\n');
unsigned long e,u,st,bs,ps;
      int a,r,b,fl,v=INT16_MIN,rl=INT16_MIN;
      int fields=sscanf(line.c_str(),"%lu,%lu,%d,%d,%d,%d,%lu,%lu,%lu,%d,%d",&e,&u,&a,&r,&b,&fl,&st,&bs,&ps,&v,&rl);
      if(fields==9 || fields==11){
HistorySample h={(uint32_t)e,(uint32_t)u,(int16_t)a,(int16_t)r,(int16_t)b,(uint8_t)fl,(uint32_t)st,(uint32_t)bs,(uint32_t)ps,(int16_t)v,(int16_t)rl};
        historyInsert(h);
      }
    }
f.close();
  }
Serial.printf("STATISTIK: %u Datensaetze geladen\n",(unsigned)historyCount);
}

 // Separate hourly archive; existing five-minute history remains unchanged.
struct AnnualHour {
 uint32_t t;
 int16_t lo[3],hi[3];
 int32_t sum[3];
 uint16_t n[3],burn,covered;
};
// V1 archive remains byte-for-byte readable. New V2 files hold both circuit sensors.
struct AnnualHourV2 {
 AnnualHour base;
 int16_t lo[2],hi[2];
 int32_t sum[2];
 uint16_t n[2];
};
static uint32_t annualLast=0;
static uint32_t annualErrors=0;
static bool annualScanned=false;
static const uint32_t ANNUAL_BLOCK=30UL*86400UL;
static String annualPath(uint32_t block,bool v2=false){return String(v2?"/annual2-":"/annual-")+String(block)+".bin";}
static void annualScan(uint32_t now){
 if(annualScanned)return;
 annualScanned=true;
 File root=LittleFS.open("/");
 if(!root)return;
 File f=root.openNextFile();
 while(f){
  String name=f.name();if(!name.startsWith("/"))name="/"+name;
  if((name.startsWith("/annual-")||name.startsWith("/annual2-"))&&name.endsWith(".bin")){
   bool v2=name.startsWith("/annual2-");
   uint32_t block=name.substring(v2?9:8).toInt();
   if(block+13<now/ANNUAL_BLOCK){f.close();LittleFS.remove(name.c_str());}
   else {
    const size_t size=v2?sizeof(AnnualHourV2):sizeof(AnnualHour);
    if(f.size()>=size){AnnualHour h;size_t pos=(f.size()/size-1)*size;
    if(f.seek(pos)&&f.read((uint8_t*)&h,sizeof(h))==sizeof(h))annualLast=max(annualLast,h.t);}
   }
  }
  f.close();f=root.openNextFile();
 }
 root.close();
}
static void annualCollect(uint32_t now){
 if(!historyFS||now<1700000000)return;
 annualScan(now);
 uint32_t complete=now/3600*3600;
 AnnualHourV2 rec={}; AnnualHour &h=rec.base;HistorySample prev={};
 auto flush=[&](){
  if(!h.t||h.t<=annualLast||h.t>=complete)return;
  String path=annualPath(h.t/ANNUAL_BLOCK,true);
  File f=LittleFS.open(path.c_str(),"a");
  if(!f){annualErrors++;return;}
  size_t n=f.write((const uint8_t*)&rec,sizeof(rec));f.close();
  if(n==sizeof(rec))annualLast=h.t;else annualErrors++;
 };
 for(size_t i=0;i<historyCount;i++){
  HistorySample p=historyAt(i);
  if(p.epoch<1700000000){prev=p;continue;}
  uint32_t hour=p.epoch/3600*3600;
  if(hour<=annualLast||hour>=complete){prev=p;continue;}
  if(h.t!=hour){flush();rec=AnnualHourV2{};h.t=hour;}
  int16_t v[3]={p.outside10,p.room10,p.boiler10};
  for(int k=0;k<3;k++){
   if(v[k]<(k==0?-400:0)||v[k]>(k==0?600:k==1?450:1100))continue;
   if(!h.n[k])h.lo[k]=h.hi[k]=v[k];
   else {h.lo[k]=min(h.lo[k],v[k]);h.hi[k]=max(h.hi[k],v[k]);}
   h.sum[k]+=v[k];h.n[k]++;
  }
  int16_t cv[2]={p.flow10,p.return10};
  for(int k=0;k<2;k++){
   if(cv[k]<-200||cv[k]>1100)continue;
   if(!rec.n[k])rec.lo[k]=rec.hi[k]=cv[k];
   else {rec.lo[k]=min(rec.lo[k],cv[k]);rec.hi[k]=max(rec.hi[k],cv[k]);}
   rec.sum[k]+=cv[k];rec.n[k]++;
  }
  if(prev.epoch&&p.epoch>prev.epoch&&p.epoch-prev.epoch<=900&&p.burnerSec>=prev.burnerSec){
   uint32_t dt=p.epoch-prev.epoch,ds=p.burnerSec-prev.burnerSec;
   if(ds<=dt+2){h.burn+=ds;h.covered+=dt;}
  }
  prev=p;
 }
 flush();
 static uint32_t lastBlock=0;
 if(lastBlock!=now/ANNUAL_BLOCK){lastBlock=now/ANNUAL_BLOCK;annualScanned=false;annualScan(now);}
}
static void annualSend(){
 uint32_t now=time(nullptr);
 if(now<1700000000||!historyFS){server.send(200,"application/json","[]");return;}
 annualCollect(now);
 int hours=constrain(server.arg("hours").toInt(),1,8760);
 uint32_t cutoff=now-(uint32_t)hours*3600;
 server.setContentLength(CONTENT_LENGTH_UNKNOWN);server.send(200,"application/json","");
 String chunk="[";bool first=true;
 for(uint32_t block=cutoff/ANNUAL_BLOCK;block<=now/ANNUAL_BLOCK;block++){
  for(int version=0;version<2;version++){
  File f=LittleFS.open(annualPath(block,version==1).c_str(),"r");if(!f)continue;
  AnnualHourV2 rec={}; AnnualHour &h=rec.base;
  size_t recordSize=version?sizeof(rec):sizeof(h);
  while(f.read((uint8_t*)&rec,recordSize)==recordSize){
   if(h.t<cutoff||h.t>now)continue;
   String item=String(first?"":",")+"{\"t\":"+String(h.t)+",\"burn\":"+String(h.burn)+",\"covered\":"+String(h.covered);
   const char* keys[3]={"a","r","b"};
   for(int k=0;k<3;k++){
    item+=",\""+String(keys[k])+"\":"+(h.n[k]?String(h.sum[k]/(10.f*h.n[k]),1):String("null"));
    item+=",\""+String(keys[k])+"lo\":"+(h.n[k]?String(h.lo[k]/10.f,1):String("null"));
    item+=",\""+String(keys[k])+"hi\":"+(h.n[k]?String(h.hi[k]/10.f,1):String("null"));
   }
   if(version){
    const char* keys2[2]={"v","rl"};
    for(int k=0;k<2;k++){
     item+=",\""+String(keys2[k])+"\":"+(rec.n[k]?String(rec.sum[k]/(10.f*rec.n[k]),1):String("null"));
     item+=",\""+String(keys2[k])+"lo\":"+(rec.n[k]?String(rec.lo[k]/10.f,1):String("null"));
     item+=",\""+String(keys2[k])+"hi\":"+(rec.n[k]?String(rec.hi[k]/10.f,1):String("null"));
    }
   }
   item+="}";first=false;
   if(chunk.length()+item.length()>1800){server.sendContent(chunk);chunk="";}
   chunk+=item;
  }
  f.close();
  }
 }
 chunk+="]";server.sendContent(chunk);server.sendContent("");
}

static int16_t historyTemp(float v){return isfinite(v)?(int16_t)lroundf(v*10):INT16_MIN;}
static String historyTempJson(int16_t v){return v==INT16_MIN?String("null"):String(v/10.f,1);}
static String historyTempCsv(int16_t v){return v==INT16_MIN?String(""):String(v/10.f,1);}
static void historySample(){
time_t t=time(nullptr);
  HistorySample h={t>1700000000?(uint32_t)t:0,(uint32_t)(millis()/1000),
    historyTemp(outsideTemp),historyTemp(roomTemp),historyTemp(boilerTemp),
(uint8_t)((burnerDemand?1:0)|(pumpDemand?2:0)|(simulationRunning?4:0)),burnerStarts,burnerSeconds,pumpSeconds,historyTemp(flowTemp),historyTemp(returnTemp)};
historyInsert(h);
annualCollect((uint32_t)t);
if(!historyFS)return;
File f=LittleFS.open(HISTORY_FILE,"a");
if(!f){historyWriteErrors++;
  return;
  }
size_t n=f.printf("%lu,%lu,%d,%d,%d,%u,%lu,%lu,%lu,%d,%d\n",(unsigned long)h.epoch,(unsigned long)h.uptime,(int)h.outside10,(int)h.room10,(int)h.boiler10,(unsigned)h.flags,(unsigned long)h.starts,(unsigned long)h.burnerSec,(unsigned long)h.pumpSec,(int)h.flow10,(int)h.return10);
f.close();
  if(n>0)historyWrites++;
  else historyWriteErrors++;
  // Rotation nur selten: bei ca. 180 KB Datei auf die letzten 7 Tage kuerzen.
  if(LittleFS.exists(HISTORY_FILE)){
File check=LittleFS.open(HISTORY_FILE,"r");
    size_t size=check?check.size():0;
    if(check)check.close();
    if(size>180000){
File out=LittleFS.open("/history.tmp","w");
if(out){for(size_t i=0;i<historyCount;i++){HistorySample x=historyAt(i);
      out.printf("%lu,%lu,%d,%d,%d,%u,%lu,%lu,%lu,%d,%d\n",(unsigned long)x.epoch,(unsigned long)x.uptime,(int)x.outside10,(int)x.room10,(int)x.boiler10,(unsigned)x.flags,(unsigned long)x.starts,(unsigned long)x.burnerSec,(unsigned long)x.pumpSec,(int)x.flow10,(int)x.return10);
      }out.close();
      LittleFS.remove(HISTORY_FILE);
      LittleFS.rename("/history.tmp",HISTORY_FILE);
      }
    }
  }
}
static String historyStatusJson(){
  return String("{\"simulationOnly\":true,\"storage\":\"")+(historyFS?"LittleFS":"RAM")+
    "\",\"extensions\":"+extensionJson()+",\"samples\":"+String(historyCount)+",\"intervalSeconds\":300,\"burnerStarts\":"+String(burnerStarts)+
    ",\"burnerSeconds\":"+String(burnerSeconds)+",\"pumpSeconds\":"+String(pumpSeconds)+
    ",\"oilRate\":"+String(oilLitersPerHour,2)+",\"estimatedLiters\":"+String(burnerSeconds*oilLitersPerHour/3600.f,3)+
",\"annualWriteErrors\":"+String(annualErrors)+",\"writeErrors\":"+String(historyWriteErrors)+"}";
}
static void historySendJson(){
  int hours=server.hasArg("hours")?server.arg("hours").toInt():24;
  hours=constrain(hours,1,168);
  const uint32_t nowEpoch=time(nullptr)>1700000000?(uint32_t)time(nullptr):0;
  const uint32_t nowUp=millis()/1000;
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200,"application/json","");
  String chunk;
  chunk.reserve(2048);
  chunk="[";
  bool first=true;
  for(size_t i=0;i<historyCount;i++){
    HistorySample h=historyAt(i);
    bool recent=(nowEpoch && h.epoch)?
      (nowEpoch>=h.epoch && nowEpoch-h.epoch<=(uint32_t)hours*3600):
      (nowUp>=h.uptime && nowUp-h.uptime<=(uint32_t)hours*3600);
    if(!recent)continue;
    String item=String(first?"":",")+"{\"t\":"+String(h.epoch)+",\"u\":"+String(h.uptime)+
      ",\"a\":"+historyTempJson(h.outside10)+",\"r\":"+historyTempJson(h.room10)+
      ",\"b\":"+historyTempJson(h.boiler10)+",\"v\":"+historyTempJson(h.flow10)+",\"rl\":"+historyTempJson(h.return10)+",\"burner\":"+String((h.flags&1)?1:0)+
      ",\"pump\":"+String((h.flags&2)?1:0)+",\"burnerSec\":"+String(h.burnerSec)+"}";
    if(chunk.length()+item.length()>1800 && chunk.length()){
      server.sendContent(chunk);
      chunk="";
    }
    chunk+=item;
    first=false;
  }
  chunk+="]";
  server.sendContent(chunk);
  server.sendContent("");
}
static void historyCsv(){
  server.sendHeader("Content-Disposition","attachment; filename=heatcontrol-simulation.csv");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200,"text/csv; charset=utf-8","");
  String chunk;
  chunk.reserve(2048);
  chunk="epoch_utc,uptime_s,aussen_C,raum_C,kessel_C,brenner_sim,pumpe_sim,starts_sim,brennersekunden_sim,pumpensekunden_sim,vorlauf_C,ruecklauf_C\n";
  for(size_t i=0;i<historyCount;i++){
    HistorySample h=historyAt(i);
    String line=String(h.epoch)+","+String(h.uptime)+","+
      historyTempCsv(h.outside10)+","+historyTempCsv(h.room10)+","+
      historyTempCsv(h.boiler10)+","+String((h.flags&1)?1:0)+","+
      String((h.flags&2)?1:0)+","+String(h.starts)+","+
      String(h.burnerSec)+","+String(h.pumpSec)+","+historyTempCsv(h.flow10)+","+historyTempCsv(h.return10)+"\n";
    if(chunk.length()+line.length()>1800 && chunk.length()){
      server.sendContent(chunk);
      chunk="";
    }
    chunk+=line;
  }
  if(chunk.length())server.sendContent(chunk);
  server.sendContent("");
}

// v0.5.4: Read-only simulation diagnostics; no automatic changes to control settings.
static String optimizationJson(){
 const int periodHours=(server.hasArg("hours") && server.arg("hours").toInt()==168)?168:24;
 const uint32_t periodSeconds=(uint32_t)periodHours*3600UL;
 const uint32_t now=(uint32_t)time(nullptr);
 const bool clockOk=now>1700000000UL;
 const uint32_t up=millis()/1000UL;
 uint32_t first=0,last=0,starts=0,burner=0,pump=0;
 uint32_t prevStarts=0,prevBurn=0,prevPump=0,prevEpoch=0,prevUptime=0;
 uint32_t counterSegments=0;
 bool havePrev=false;
 double sumA=0,sumR=0,sumB=0;
 size_t n=0;
 for(size_t i=0;i<historyCount;i++){
  HistorySample h=historyAt(i);
  // Bei synchronisierter Uhr nur absolute Zeitstempel verwenden.
  // Ein Zeitstempel 0 darf nicht mit uptime gemischt werden:
  // das verursachte Zeitfenster von hunderttausenden Stunden.
  bool recent=clockOk ? (h.epoch>=1700000000UL && now>=h.epoch &&
    now-h.epoch<=periodSeconds) :
    (up>=h.uptime && up-h.uptime<=periodSeconds);
  if(!recent)continue;
  // Unplausible Sensormesswerte nicht in Temperaturmittel aufnehmen.
  float a=h.outside10/10.0f,r=h.room10/10.0f,k=h.boiler10/10.0f;
  if(a< -40||a>60||r<0||r>45||k<0||k>110)continue;
  uint32_t stamp=clockOk?h.epoch:h.uptime;
  if(!n)first=stamp;
  last=stamp;
  sumA+=a;sumR+=r;sumB+=k;n++;
  // Zaehlerdifferenzen nur innerhalb desselben monotonen Abschnitts.
  // Ein Reset darf nie die bisherige Temperaturhistorie verwerfen.
  if(havePrev){
   bool sameSegment=h.starts>=prevStarts && h.burnerSec>=prevBurn &&
     h.pumpSec>=prevPump && h.uptime>=prevUptime;
   if(h.epoch && prevEpoch && h.epoch<prevEpoch)sameSegment=false;
   if(sameSegment){
    starts+=h.starts-prevStarts;
    burner+=h.burnerSec-prevBurn;
    pump+=h.pumpSec-prevPump;
   }else counterSegments++;
  }
  prevStarts=h.starts;prevBurn=h.burnerSec;prevPump=h.pumpSec;
  prevEpoch=h.epoch;prevUptime=h.uptime;havePrev=true;
 }
 uint32_t duration=n>1 && last>=first?last-first:0;
 if(duration>periodSeconds)duration=periodSeconds;
 float hours=duration/3600.0f;
 float duty=duration?100.0f*burner/duration:0.0f;
 float startsPerHour=hours>=0.25f?starts/hours:0.0f;
 bool sufficient=n>=4 && duration>=900;
 String advice="Zu wenig Messdaten: mindestens vier Messpunkte und 15 Minuten benoetigt.";
 if(sufficient){
  if(startsPerHour>6.0f)advice="Mehr als sechs Brenneranforderungen pro Stunde: Hysterese und Mindestlaufzeit pruefen. Keine automatische Aenderung.";
  else if(duty>90.0f)advice="Brenneranforderung ueber 90 Prozent: Kesselsollwert, Heizkurve und Sensorwerte pruefen.";
  else if(startsPerHour<1.0f)advice="Weniger als eine Brenneranforderung pro Stunde. Raumtemperatur gegen Sollwert beobachten.";
  else advice="Keine auffaellige Anforderungsrate. Heizkurve nur bei wiederholter Raumabweichung anpassen.";
 }
 String j="{\"simulationOnly\":true,\"period\":\"letzte "+String(periodHours==168?"7 Tage":"24 Stunden")+"\",\"samples\":"+String(n)+
   ",\"requestedHours\":"+String(periodHours)+",\"windowSeconds\":"+String(duration)+",\"burnerStarts\":"+String(starts)+
   ",\"burnerSeconds\":"+String(burner)+",\"pumpSeconds\":"+String(pump)+
   ",\"counterResets\":"+String(counterSegments)+
   ",\"burnerDutyPercent\":"+String(duty,1)+",\"startsPerHour\":"+String(startsPerHour,2)+
   ",\"estimatedOilLiters\":"+String(burner*oilLitersPerHour/3600.0f,3)+
   ",\"averageOutside\":"+String(n?sumA/n:0,1)+",\"averageRoom\":"+String(n?sumR/n:0,1)+
   ",\"averageBoiler\":"+String(n?sumB/n:0,1)+",\"sufficientData\":"+(sufficient?"true":"false")+
   ",\"advice\":\""+advice+"\"}";
 return j;
}

// Tankbilanz: manueller Anfangsbestand/Lieferungen minus geschaetzter Brennerverbrauch.
static constexpr float TANK_CAPACITY_L=4200.0f;
float tankLiters=0.0f;
bool tankLevelKnown=false;
float tankLastDeliveryL=0.0f;
uint32_t tankDeliveryCount=0;
uint32_t tankLastSaveMs=0;
float tankEstimatedConsumed=0.0f;
void tankPersist(){
 if(!tankLevelKnown)return;
 prefs.putFloat("tankLiters",tankLiters);
 prefs.putFloat("tankUsed",tankEstimatedConsumed);
 tankLastSaveMs=millis();
}

static constexpr const char* TANK_LOG_FILE="/tank-history.csv";
static uint32_t tankLastLoggedDay=0;
static bool tankLogDayLoaded=false;
static uint32_t tankLogErrors=0;
static uint32_t tankLocalDay(time_t now){
 struct tm local;
 if(!localtime_r(&now,&local))return 0;
 return (uint32_t)(local.tm_year+1900)*10000UL+(uint32_t)(local.tm_mon+1)*100UL+(uint32_t)local.tm_mday;
}
static void tankLoadLogDay(){
 if(tankLogDayLoaded || !historyFS)return;
 tankLogDayLoaded=true;
 File f=LittleFS.open(TANK_LOG_FILE,"r");
 if(!f)return;
 while(f.available()){
  String line=f.readStringUntil('\n');
  unsigned long epoch=0,day=0;
  if(sscanf(line.c_str(),"%lu,%lu,",&epoch,&day)==2)tankLastLoggedDay=(uint32_t)day;
 }
 f.close();
}
static void tankLog(const char* reason,bool daily=false){
 if(!historyFS || !tankLevelKnown)return;
 time_t now=time(nullptr);
 if(now<1700000000)return;
 tankLoadLogDay();
 const uint32_t day=tankLocalDay(now);
 if(!day || (daily && day==tankLastLoggedDay))return;
 File f=LittleFS.open(TANK_LOG_FILE,"a");
 if(!f){tankLogErrors++;return;}
 // Bounded log: stop at 512 KB, never erase existing history automatically.
 if(f.size()>=512UL*1024UL){f.close();tankLogErrors++;return;}
 if(f.size()==0)f.print("epoch,local_day,liters,event\n");
 size_t written=f.printf("%lu,%lu,%.1f,%s\n",(unsigned long)now,(unsigned long)day,tankLiters,reason);
 f.close();
 if(written) tankLastLoggedDay=day;
 else tankLogErrors++;
}
static void tankHistorySend(bool csv){
 if(!historyFS){server.send(503,"text/plain","LittleFS nicht verfuegbar");return;}
 server.sendHeader("Cache-Control","no-store");
 File f=LittleFS.open(TANK_LOG_FILE,"r");
 if(!f){server.send(200,csv?"text/csv; charset=utf-8":"application/json",csv?"epoch,local_day,liters,event\n":"[]");return;}
 if(csv)server.sendHeader("Content-Disposition","attachment; filename=heatcontrol-tankverlauf.csv");
 server.setContentLength(CONTENT_LENGTH_UNKNOWN);
 server.send(200,csv?"text/csv; charset=utf-8":"application/json","");
 String chunk;
 chunk.reserve(2048);
 if(!csv)chunk="[";
 bool first=true;
 while(f.available()){
  String line=f.readStringUntil('\n');
  line.trim();
  if(!line.length())continue;
  if(csv){
   chunk+=line+"\n";
  }else{
   unsigned long epoch=0,day=0;
   float liters=0;
   char event[24]={0};
   if(sscanf(line.c_str(),"%lu,%lu,%f,%23[^\r\n]",&epoch,&day,&liters,event)!=4)continue;
   if(!first)chunk+=",";
   first=false;
   chunk+="{\"t\":"+String(epoch)+",\"day\":"+String(day)+",\"liters\":"+String(liters,1)+",\"event\":\""+String(event)+"\"}";
  }
  if(chunk.length()>=1800){server.sendContent(chunk);chunk="";}
 }
 f.close();
 if(!csv)chunk+="]";
 if(chunk.length())server.sendContent(chunk);
 server.sendContent("");
}

String tankJson(){
  return String("{\"capacity\":4200,\"levelKnown\":")+(tankLevelKnown?"true":"false")+
    ",\"liters\":"+String(tankLiters,1)+",\"percent\":"+String(tankLevelKnown?tankLiters*100.0f/TANK_CAPACITY_L:0,1)+
    ",\"lastDelivery\":"+String(tankLastDeliveryL,1)+",\"deliveryCount\":"+String(tankDeliveryCount)+
",\"source\":\"manual_plus_estimated_burner\",\"estimatedConsumed\":"+String(tankEstimatedConsumed,2)+",\"geometry\":\"slightly_bulged_steel\"}";
}

// Virtuelle Heizkreispumpe: KEIN GPIO und keine Netzspannungs-Schaltung.
// Pumpenbetrieb waehrend Heizbedarf, Nachlauf nach Wegfall des Bedarfs.
uint8_t pumpMode=0;
// 0=Automatik, 1=Hand EIN, 2=Hand AUS
uint16_t pumpOverrunSeconds=180;
float summerCutoffC=18.0f, frostThresholdC=3.0f;
bool pumpHeatRequest=false, pumpFrostRequest=false, pumpSummerLock=false;
uint32_t lastPumpNeedMs=0;
bool pumpHadNeed=false;
uint32_t pumpOverrunRemaining(){
if(!pumpHadNeed || pumpHeatRequest || pumpFrostRequest)return 0;
uint32_t elapsed=millis()-lastPumpNeedMs;
uint32_t duration=(uint32_t)pumpOverrunSeconds*1000UL;
return elapsed>=duration?0:(duration-elapsed+999)/1000;
}
static const char* pumpReason(){
if(!pumpDemand){
 if(!simulationRunning)return "Regelung gesperrt";
 if(manualMode)return "Manuelle Pumpenanforderung AUS";
 if(pumpMode==2)return "Pumpe dauerhaft AUS";
 if(!automatic)return "Automatik ausgeschaltet";
 if(pumpSummerLock)return "Sommerabschaltung";
 return "Kein Heizbedarf / keine Freigabe";
}
if(manualMode)return "Manuelle Pumpenanforderung EIN";
if(pumpMode==1)return "Pumpe dauerhaft EIN";
if(pumpFrostRequest)return "Frostschutz";
if(pumpHeatRequest)return "Witterungsgeführter Heizbetrieb";
if(pumpOverrunRemaining()>0)return "Pumpennachlauf";
return "Automatik";
}
void updateVirtualPump(bool permitted){
  // Fehler und Simulationsstopp: aus, auch bei Hand EIN. Keine reale Schutzfunktion.
if(!permitted){pumpDemand=false;
  pumpHeatRequest=false;
  pumpFrostRequest=false;
  return;
  }
pumpSummerLock=outsideTemp>=summerCutoffC;
pumpFrostRequest=outsideTemp<=frostThresholdC || boilerTemp<=frostThresholdC;
  // Raumtemperatur wird nicht fuer die Pumpenanforderung verwendet.
  // Bei aktiver witterungsgefuehrter Heizung laeuft die Heizkreispumpe
  // unabhaengig davon, ob der Brenner gerade seine Solltemperatur erreicht hat.
  pumpHeatRequest = automatic && !pumpSummerLock;
bool need=pumpHeatRequest || pumpFrostRequest;
if(need){lastPumpNeedMs=millis();
  pumpHadNeed=true;
  }
if(pumpMode==1){pumpDemand=true;
  return;
  }
if(pumpMode==2){pumpDemand=false;
  return;
  }
pumpDemand=need || (pumpHadNeed && pumpOverrunRemaining()>0);
}

static void setVirtualBurner(bool on){
if(burnerDemand==on)return;
burnerDemand=on;
  lastBurnerTransitionMs=millis();
  burnerTransitionKnown=true;
}
static uint32_t burnerLockRemaining(){
if(!burnerTransitionKnown)return 0;
uint32_t minMs=(uint32_t)(burnerDemand?minBurnerOnSeconds:minBurnerOffSeconds)*1000UL;
uint32_t elapsed=millis()-lastBurnerTransitionMs;
return elapsed>=minMs?0:(minMs-elapsed+999)/1000;
}
static void updateVirtualBurner(float setpoint, bool permitted){
  // Freigabeentzug und Sensorausfall haben immer Vorrang vor Mindestlaufzeit.
if(!permitted){setVirtualBurner(false);
  return;
  }
  if(burnerDemand){
if(boilerTemp>setpoint+hysteresis/2 && burnerLockRemaining()==0)setVirtualBurner(false);
  }else{
if(boilerTemp<setpoint-hysteresis/2 && burnerLockRemaining()==0)setVirtualBurner(true);
  }
}


// ADS1115: Messung nur zu Diagnosezwecken, NICHT zur Brennerregelung.
Adafruit_ADS1115 ads;
bool adsReady=false;
uint32_t adsErrorCount=0;
uint32_t adsRecoveryCount=0;
uint32_t adsGoodPolls=0;
static constexpr uint8_t ADS_ADDRESS=0x48;
struct SensorReading { float volts=NAN, ohms=NAN, temp=NAN;
bool valid=false;
};
SensorReading sensor[5];
static Adafruit_ADS1115 adsCircuit;
static bool circuitAdcReady=false;
static uint8_t circuitFaultPrevious=255;
static constexpr float DIVIDER_R=NTC_DIVIDER_R;
static constexpr float SENSOR_VDD=3.3f;
static constexpr float TEMP_BETA[3]={NTC_A0_BETA,NTC_A1_BETA,NTC_A2_BETA};
// Individuelle NTC-Nennwiderstaende; Wolf-Fuehlerkennlinien noch nicht kalibriert.
static constexpr float TEMP_R25[3]={NTC_A0_R25,NTC_A1_R25,NTC_A2_R25};
uint32_t lastSensorPoll=0;
// Individuelle gleitende Mittelung. Messzyklus ca. 1,5 s; 0 = Rohwert.
static constexpr uint16_t TEMP_FILTER_CAPACITIES[5]={1200,600,80,80,80}; // 1800/900/120 s bei 1,5 s
uint16_t tempFilterSeconds[5]={300,120,20,20,20};
static float tempSamplesOutside[TEMP_FILTER_CAPACITIES[0]]={};
static float tempSamplesRoom[TEMP_FILTER_CAPACITIES[1]]={};
static float tempSamplesBoiler[TEMP_FILTER_CAPACITIES[2]]={};
static float tempSamplesFlow[TEMP_FILTER_CAPACITIES[3]]={};
static float tempSamplesReturn[TEMP_FILTER_CAPACITIES[4]]={};
static float* const tempSamples[5]={tempSamplesOutside,tempSamplesRoom,tempSamplesBoiler,tempSamplesFlow,tempSamplesReturn};
float rawTemperature[5]={NAN,NAN,NAN,NAN,NAN};
uint16_t tempSampleCount[5]={},tempSampleNext[5]={};
float tempSampleSum[5]={};
static void clearTempFilter(uint8_t channel){
 tempSampleCount[channel]=0;tempSampleNext[channel]=0;tempSampleSum[channel]=0;
}
static float smoothTemperature(uint8_t channel,float value){
 const uint16_t capacity=TEMP_FILTER_CAPACITIES[channel];
 const uint16_t wanted=(uint16_t)constrain((int)((tempFilterSeconds[channel]*1000UL+1499UL)/1500UL),1,(int)capacity);
 while(tempSampleCount[channel]>wanted){
  const uint16_t oldest=(tempSampleNext[channel]+capacity-tempSampleCount[channel])%capacity;
  tempSampleSum[channel]-=tempSamples[channel][oldest];tempSampleCount[channel]--;
 }
 if(tempSampleCount[channel]==wanted){
  const uint16_t oldest=(tempSampleNext[channel]+capacity-tempSampleCount[channel])%capacity;
  tempSampleSum[channel]-=tempSamples[channel][oldest];tempSampleCount[channel]--;
 }
 tempSamples[channel][tempSampleNext[channel]]=value;
 tempSampleSum[channel]+=value;tempSampleCount[channel]++;
 tempSampleNext[channel]=(tempSampleNext[channel]+1)%capacity;
 return tempFilterSeconds[channel]==0?value:tempSampleSum[channel]/tempSampleCount[channel];
}
bool adsPing(){
Wire.beginTransmission(ADS_ADDRESS);
return Wire.endTransmission()==0;
}
void adsConfigure(){
ads.setGain(GAIN_ONE);
ads.setDataRate(RATE_ADS1115_128SPS);
}
void adsInitBus(){
 circuitAdcReady=false;
  // NACH smartdisplay_init(): Bibliotheken koennen Wire zwischenzeitlich umkonfigurieren.
Wire.end();
delay(5);
Wire.begin(HEATCONTROL_I2C_SDA, HEATCONTROL_I2C_SCL);
Wire.setClock(100000);
Wire.setTimeOut(100);
adsReady=ads.begin(ADS_ADDRESS,&Wire);
if(adsReady){adsConfigure();
  Serial.println("ADS1115: erkannt an 0x48 (nach Displayinitialisierung)");
  }
else Serial.println("ADS1115: nicht erreichbar, nur Simulation");
}
static bool circuitPing(){Wire.beginTransmission(0x49);return Wire.endTransmission()==0;}
static void clearCircuitReadings(){
 circuitAdcReady=false;circuitFaultPrevious=255;
 for(int i=3;i<5;i++){sensor[i]=SensorReading{};rawTemperature[i]=NAN;clearTempFilter(i);}
 flowTemp=NAN;returnTemp=NAN;
}
static void pollCircuitSensors(){
 if(!extensions.sensors())return;
 for(int i=3;i<5;i++){sensor[i]=SensorReading{};rawTemperature[i]=NAN;}
 if(!circuitPing()){circuitAdcReady=false;}
 else if(!circuitAdcReady){
  circuitAdcReady=adsCircuit.begin(0x49,&Wire);
  if(circuitAdcReady){adsCircuit.setGain(GAIN_ONE);adsCircuit.setDataRate(RATE_ADS1115_128SPS);}
 }
 for(int i=3;i<5;i++){
  if(circuitAdcReady && circuitPing()){
   auto &r=sensor[i];
   r.volts=adsCircuit.computeVolts(adsCircuit.readADC_SingleEnded(i-3));
   if(circuitPing()){
    r.temp=circuitTemperature(r.volts);
    if(isfinite(r.temp)){
     r.ohms=10000.f*r.volts/(3.3f-r.volts);
     r.valid=true;rawTemperature[i]=r.temp;r.temp=smoothTemperature(i,r.temp);
    }
   }else circuitAdcReady=false;
  }
  if(!sensor[i].valid)clearTempFilter(i);
 }
 uint8_t fault=(!sensor[3].valid?1:0)|(!sensor[4].valid?2:0);
 if(fault!=circuitFaultPrevious){
  eventLog("SENSOREN",String("Zusatzkreis: Vorlauf ")+(sensor[3].valid?"gueltig":"nicht verfuegbar")+", Ruecklauf "+(sensor[4].valid?"gueltig":"nicht verfuegbar"));
  circuitFaultPrevious=fault;
 }
}
void pollSensors(){
  // Ungueltige Werte niemals als gemessene Temperaturen ausgeben.
for(int i=0;i<3;i++){sensor[i]=SensorReading{};rawTemperature[i]=NAN;}
  if(!adsPing()){
adsErrorCount++;
adsReady=false;
    // Ein einzelner erneuter Initialisierungsversuch pro Messzyklus.
adsInitBus();
if(!adsReady || !adsPing()){for(uint8_t i=0;i<3;i++)clearTempFilter(i);return;}
adsRecoveryCount++;
  }
  if(!adsReady){
adsReady=ads.begin(ADS_ADDRESS,&Wire);
if(!adsReady){adsErrorCount++;
    for(uint8_t i=0;i<3;i++)clearTempFilter(i);
    return;
    }
adsConfigure();
    adsRecoveryCount++;
  }
  for(int i=0;i<3;i++){
    // Bei Ausfall vor jedem Kanal nicht weiter mit veralteten Daten rechnen.
if(!adsPing()){adsErrorCount++;
    adsReady=false;
    for(uint8_t j=0;j<3;j++)clearTempFilter(j);
    return;
    }
int16_t raw=ads.readADC_SingleEnded(i);
float v=ads.computeVolts(raw);
SensorReading &r=sensor[i];
    r.volts=v;
    // 3.3V -- 5k Festwiderstand -- ADC -- NTC -- GND
if(!isfinite(v)||v<0.04f||v>SENSOR_VDD-0.04f){clearTempFilter(i);continue;}
r.ohms=DIVIDER_R*v/(SENSOR_VDD-v);
if(!isfinite(r.ohms)||r.ohms<100.0f||r.ohms>150000.0f){clearTempFilter(i);continue;}
float invT=1.0f/298.15f+logf(r.ohms/TEMP_R25[i])/TEMP_BETA[i];
r.temp=1.0f/invT-273.15f;
r.valid=isfinite(r.temp)&&r.ohms>=100.0f&&r.ohms<=POT_MAX_R*1.05f;
    if(r.valid){rawTemperature[i]=r.temp;r.temp=smoothTemperature(i,r.temp);}
    else clearTempFilter(i);
  }
adsGoodPolls++;
}
bool applyPotiTemperatures(){
  outsideTemp = inputMode==0 ? virtualOutside : (sensor[0].valid ? sensor[0].temp : NAN);
  roomTemp = inputMode==0 ? virtualRoom : roomSource.selected(sensor[1].valid ? sensor[1].temp : NAN);
  boilerTemp = inputMode==0 ? virtualBoiler : (sensor[2].valid ? sensor[2].temp : NAN);
  flowTemp=extensions.sensors()&&inputMode==1&&sensor[3].valid?sensor[3].temp:NAN;
  returnTemp=extensions.sensors()&&inputMode==1&&sensor[4].valid?sensor[4].temp:NAN;
  // Der Raumfuehler ist fuer die witterungsgefuehrte Brennerfreigabe optional.
  return inputMode==0 || (sensor[0].valid && sensor[2].valid && isfinite(outsideTemp) && isfinite(boilerTemp));
}
String sensorJson(){
String out="{\"connected\":"+String(adsReady?"true":"false")+",\"calibrated\":false,\"i2cErrors\":"+String(adsErrorCount)+",\"recoveries\":"+String(adsRecoveryCount)+",\"goodPolls\":"+String(adsGoodPolls);
  out+=",\"circuitEnabled\":"+String(extensions.sensors()?"true":"false");
  out+=",\"circuitConnected\":"+String(extensions.sensors()&&circuitAdcReady?"true":"false");
  out+=",\"channels\":[";
  for(int i=0;i<(extensions.sensors()?5:3);i++){
if(i)out+=",";
out+="{\"valid\":"+String(sensor[i].valid?"true":"false");
out+=",\"volts\":"+(isfinite(sensor[i].volts)?String(sensor[i].volts,4):String("null"));
out+=",\"ohms\":"+(isfinite(sensor[i].ohms)?String(sensor[i].ohms,1):String("null"));
out+=",\"tempApprox\":"+(sensor[i].valid?String(sensor[i].temp,1):String("null"));
out+=",\"tempCurrent\":"+(sensor[i].valid&&isfinite(rawTemperature[i])?String(rawTemperature[i],1):String("null"))+"}";
  }
return out+"]}";
}
bool clockNow(struct tm &t) {
if(testClockEnabled){memset(&t,0,sizeof(t));
  t.tm_wday=(testWeekday+1)%7;
  t.tm_hour=testMinute/60;
  t.tm_min=testMinute%60;
  clockValid=true;
  return true;
  }
time_t now=time(nullptr);
if(now<1700000000){clockValid=false;
  return false;
  }
localtime_r(&now,&t);
  clockValid=true;
  return true;
}
int dayIndex(const struct tm &t){return (t.tm_wday+6)%7;
}
int minuteNow(const struct tm &t){return t.tm_hour*60+t.tm_min;
}
bool inPhase(int day,int minute){
  for(int i=0;i<3;i++){
Phase &p=phases[day][i];
if(p.enabled && p.from<p.to && minute>=p.from && minute<p.to)return true;
  }
return false;
}
int activeSchedulePhase(){
 if(!scheduleEnabled || holidayActive)return -1;
 struct tm t{};
 if(!clockNow(t))return -1;
 int day=dayIndex(t),minute=minuteNow(t);
 for(int i=0;i<3;i++){
  const Phase &p=phases[day][i];
  if(p.enabled && p.from<p.to && minute>=p.from && minute<p.to)return i;
 }
 return -1;
}
void evaluateProgram(){
struct tm t{};
bool valid=clockNow(t);
holidayActive=false;
comfortActive=true;
  if(!valid){
if(scheduleEnabled || holidayEnabled)setVirtualBurner(false);
    // Bei aktivierter Schaltuhr ohne Zeit keine automatische Brenneranforderung.
if(scheduleEnabled || holidayEnabled)targetRoom=holidayRoom;
else targetRoom=comfortRoom;
return;
  }
  if(holidayEnabled && !testClockEnabled){
time_t now=time(nullptr);
holidayActive=holidayStart>0 && holidayEnd>holidayStart && now>=holidayStart && now<holidayEnd;
  }
if(holidayActive){targetRoom=holidayRoom;
  comfortActive=false;
  }
else if(scheduleEnabled){
  const int d=dayIndex(t),minute=minuteNow(t);
  const int phase=activeSchedulePhase();
  comfortActive=phase>=0;
  targetRoom=comfortActive?phaseTempHalf[d][phase]*0.5f:reducedRoom;
  }
else targetRoom=comfortRoom;
}
void saveProgram(){
prefs.putBytes("phases",phases,sizeof(phases));
prefs.putBytes("phaseTemps",phaseTempHalf,sizeof(phaseTempHalf));
prefs.putBool("schedule",scheduleEnabled);
  prefs.putBool("holiday",holidayEnabled);
prefs.putFloat("comfort",comfortRoom);
  prefs.putFloat("reduced",reducedRoom);
  prefs.putFloat("holidaytemp",holidayRoom);
prefs.putLong64("holidayfrom",holidayStart);
  prefs.putLong64("holidayto",holidayEnd);
}
void initProgram(){
  for(int d=0;d<7;d++){
phases[d][0]={360,540,true};
    phases[d][1]={960,1320,true};
    phases[d][2]={0,0,false};
  }
if(prefs.getBytesLength("phases")==sizeof(phases))prefs.getBytes("phases",phases,sizeof(phases));
const uint8_t defaultHalf=(uint8_t)constrain((int)roundf(prefs.getFloat("comfort",21.0f)*2),20,56);
for(auto &day:phaseTempHalf)for(auto &v:day)v=defaultHalf;
if(prefs.getBytesLength("phaseTemps")==sizeof(phaseTempHalf))prefs.getBytes("phaseTemps",phaseTempHalf,sizeof(phaseTempHalf));
for(auto &day:phaseTempHalf)for(auto &v:day)if(v<20||v>56)v=defaultHalf;
for(auto &day:phases)for(auto &p:day){if(p.from>1439||p.to>1440||p.from>=p.to){p.enabled=false;
  p.from=0;
  p.to=0;
  }}
scheduleEnabled=prefs.getBool("schedule",false);
  holidayEnabled=prefs.getBool("holiday",false);
comfortRoom=constrain(prefs.getFloat("comfort",21),10.f,28.f);
reducedRoom=constrain(prefs.getFloat("reduced",17),10.f,28.f);
holidayRoom=constrain(prefs.getFloat("holidaytemp",15),10.f,28.f);
holidayStart=prefs.getLong64("holidayfrom",0);
  holidayEnd=prefs.getLong64("holidayto",0);
}
String programJson(){
  String out="{\"scheduleEnabled\":"+String(scheduleEnabled?"true":"false")+
    ",\"holidayEnabled\":"+String(holidayEnabled?"true":"false")+
    ",\"holidayActive\":"+String(holidayActive?"true":"false")+
    ",\"clockValid\":"+String(clockValid?"true":"false")+
    ",\"testClock\":"+String(testClockEnabled?"true":"false")+
    ",\"comfortActive\":"+String(comfortActive?"true":"false")+
    ",\"comfort\":"+String(comfortRoom,1)+",\"reduced\":"+String(reducedRoom,1)+
    ",\"holidayTemp\":"+String(holidayRoom,1)+",\"holidayStart\":"+String((double)holidayStart,0)+
",\"holidayEnd\":"+String((double)holidayEnd,0)+",\"days\":[";
  for(int d=0;d<7;d++){
if(d)out+=",";
    out+="[";
    for(int i=0;i<3;i++){
if(i)out+=",";
out+="["+String(phases[d][i].from)+","+String(phases[d][i].to)+","+String(phases[d][i].enabled?1:0)+","+String(phaseTempHalf[d][i])+"]";
    }
out+="]";
  }
out+="]}";
  return out;
}
// Heizkurven-Ermittlung: nur ein fluechtiger, begrenzter Sollwert-Override.
// Die gespeicherte Steilheit wird niemals automatisch geaendert.
bool slopeTestActive=false;
float slopeTestOffset=0.0f;
float slopeTestStartRoom=NAN;
float slopeTestStartOutside=NAN;
uint32_t slopeTestStartedMs=0;
uint32_t slopeTestLastStepMs=0;
uint16_t slopeTestSteps=0;
String slopeTestStopReason="Nicht gestartet";
static constexpr uint32_t SLOPE_TEST_STEP_MS=3UL*60UL*60UL*1000UL;
static constexpr float SLOPE_TEST_MAX_OFFSET=6.0f;
// Langfristige Optimierungs-Messpunkte, unabhaengig von /history.csv.
// CSV: Unixzeit;Modus;Aussen;Raum;RaumSoll;KesselIst;KesselSoll;Steilheit;Offset
static constexpr char SLOPE_POINTS_FILE[]="/slope-points.csv";
uint32_t slopePointsSaved=0,slopePointsErrors=0;
void slopePointSave(const char *mode){
 if(!historyFS || !isfinite(outsideTemp)||!isfinite(roomTemp)||!isfinite(boilerTemp)||
    !isfinite(targetRoom)||!isfinite(slope))return;
 time_t epoch=time(nullptr);
 if(epoch<1700000000)return;
 File f=LittleFS.open(SLOPE_POINTS_FILE,"a");
 if(!f){slopePointsErrors++;return;}
 if(f.size()>=256UL*1024UL){f.close();return;}
 float set=targetRoom+slope*(targetRoom-outsideTemp)+curveLevel+(slopeTestActive?slopeTestOffset:0);
 size_t n=f.printf("%lu;%s;%.2f;%.2f;%.2f;%.2f;%.2f;%.3f;%.2f\n",
  (unsigned long)epoch,mode,outsideTemp,roomTemp,targetRoom,boilerTemp,
  constrain(set,25.0f,70.0f),slope,slopeTestActive?slopeTestOffset:0.0f);
 f.close();
 if(n)slopePointsSaved++;else slopePointsErrors++;
 // 256 KB Obergrenze; bei Erreichen keine weiteren Schreibvorgaenge.
 // Die vorhandenen Messpunkte werden nicht automatisch geloescht.
}
static uint32_t slopePassiveLastSavedMs=0;
static String slopePassiveReason="Warte auf geeignete Messwerte";
void slopePointPassiveTick(){
 const uint32_t now=millis();
 if(slopePassiveLastSavedMs && (uint32_t)(now-slopePassiveLastSavedMs)<30UL*60UL*1000UL){
  slopePassiveReason="Naechster Messpunkt nach 30 Minuten";
  return;
 }
 if(!historyFS){slopePassiveReason="LittleFS nicht bereit";return;}
 if(slopeTestActive){slopePassiveReason="Aktiver Steilheitstest laeuft";return;}
 if(inputMode!=1){slopePassiveReason="NTC-Messbetrieb nicht aktiv";return;}
 if(manualMode || !automatic || !simulationRunning){slopePassiveReason="Automatik/Regelung nicht aktiv";return;}
 if(!sensor[0].valid || !sensor[2].valid || !isfinite(roomTemp) ||
    !isfinite(outsideTemp) || !isfinite(boilerTemp) || !isfinite(targetRoom)){
  slopePassiveReason="Temperaturmessung ungueltig";return;
 }
 bool stable=fabsf(roomTemp-targetRoom)<=0.5f && historyCount>=7;
 if(stable){
  float lo=roomTemp,hi=roomTemp;
  for(size_t k=historyCount-7;k<historyCount;k++){
   float v=historyAt(k).room10/10.0f;
   if(v<lo)lo=v;
   if(v>hi)hi=v;
  }
  stable=(hi-lo)<=0.3f;
 }
 if(time(nullptr)<1700000000){slopePassiveReason="Uhrzeit nicht synchronisiert";return;}
 File f=LittleFS.open(SLOPE_POINTS_FILE,"r");
 size_t bytes=f?f.size():0;if(f)f.close();
 if(bytes>=256UL*1024UL){slopePassiveReason="Messpunktdatei voll (256 KB)";return;}
 uint32_t before=slopePointsSaved;
 slopePointSave(stable?"PASSIV_STABIL":"PASSIV_BEOB");
 if(slopePointsSaved>before){
  slopePassiveLastSavedMs=now?now:1;
  slopePassiveReason=stable?"Stabiler Messpunkt gespeichert":"Beobachtung gespeichert (nicht fuer Empfehlung)";
 }else{
  slopePassiveReason="Speichern fehlgeschlagen oder ungueltige Daten";
 }
}
void slopeTestStop(const String &reason){
 if(slopeTestActive){slopePointSave("ENDE");slopeTestActive=false;slopeTestOffset=0;eventLog("STEILHEIT",String("Ermittlung beendet: ")+reason);}
 slopeTestStopReason=reason;
}
void slopeTestTick(){
 if(!slopeTestActive)return;
 if(inputMode!=1 || manualMode || !automatic || !simulationRunning || !clockValid ||
    !isfinite(roomTemp) || !isfinite(outsideTemp) || !isfinite(boilerTemp) ||
    !sensor[0].valid || !sensor[2].valid || boilerTemp>=70.0f ||
    (roomSource.source==RoomSource::WLAN && !roomSource.available())){
   slopeTestStop("Regelung/Sensoren nicht freigegeben");return;
 }
 if(fabsf(outsideTemp-slopeTestStartOutside)>2.0f){
   slopeTestStop("Aussentemperatur zu stark veraendert");return;
 }
 uint32_t now=millis();
 if((uint32_t)(now-slopeTestLastStepMs)<SLOPE_TEST_STEP_MS)return;
 // Nur nach mindestens drei Stunden: in 1-K-Schritten zur Raum-Solltemperatur.
 float error=targetRoom-roomTemp;
 if(fabsf(error)<0.3f){slopeTestStop("Raumtemperatur stabil; Messpunkt erreicht");return;}
 float next=slopeTestOffset+(error>0?1.0f:-1.0f);
 if(fabsf(next)>SLOPE_TEST_MAX_OFFSET){slopeTestStop("Maximale Testabweichung erreicht");return;}
 slopeTestOffset=next;slopeTestSteps++;slopeTestLastStepMs=now;
 slopePointSave("SCHRITT");
 eventLog("STEILHEIT",String("Kessel-Soll Korrektur ")+String(slopeTestOffset,1)+" K; Raum "+String(roomTemp,1)+" C");
}
String slopeTestJson(){
 float delta=targetRoom-outsideTemp;
 float candidate=(isfinite(delta)&&delta>5.0f)?slope+slopeTestOffset/delta:NAN;
 return String("{\"active\":")+(slopeTestActive?"true":"false")+
 ",\"offset\":"+String(slopeTestOffset,1)+
 ",\"steps\":"+String(slopeTestSteps)+
 ",\"elapsedMinutes\":"+String(slopeTestActive?(uint32_t)(millis()-slopeTestStartedMs)/60000UL:0)+
 ",\"suggestedSlope\":"+(isfinite(candidate)?String(candidate,2):String("null"))+
 ",\"savedSlope\":"+String(slope,2)+
 ",\"reason\":\""+slopeTestStopReason+"\"}";
}
float curveSetpoint(float outside) {
if (!isfinite(outside)) return NAN;
float setpoint = targetRoom + slope * (targetRoom-outside) + curveLevel;
if(slopeTestActive)setpoint+=slopeTestOffset;
return constrain(setpoint, 25.0f, 70.0f);
}
float desiredBoiler(){return curveSetpoint(outsideTemp);}
static String jsonFloat(float v, unsigned decimals=1) { return isfinite(v) ? String(v,decimals) : String("null"); }
static float mixerTarget(){
 const float target=desiredBoiler();
 return isfinite(target)?fminf(target,mixer.maxTarget):NAN;
}
static bool mixerValid(){
 return extensions.mixer() && extensions.sensors() && !relayOtaInProgress && inputMode==1 && simulationRunning && pumpDemand &&
        sensor[0].valid && sensor[2].valid && isfinite(rawTemperature[2]) && rawTemperature[2]<75.f &&
        circuitAdcReady && sensor[3].valid && sensor[4].valid && isfinite(flowTemp) && isfinite(returnTemp);
}
static const char* mixerModeName(){
 return mixer.mode==MixerPreview::Mode::Off?"Aus":mixer.mode==MixerPreview::Mode::Auto?"Automatik-Vorschau":"Manuelle Vorschau";
}
static const char* mixerDirectionName(){
 return mixer.direction==MixerDirection::Open?"AUF":mixer.direction==MixerDirection::Close?"ZU":"STOPP";
}
static void mixerStop(){mixer.setMode(MixerPreview::Mode::Off,millis());}
// Shared LCD/Web configuration. Store both flags atomically in one NVS entry.
// Mode remains Off after activating the feature or restarting the device.
static bool applyExtensions(const ExtensionConfig &next){
 if(next.flags()==extensions.flags())return true;
 if(prefs.putUChar("extFlags",next.flags())!=sizeof(uint8_t))return false;
 const bool sensorChanged=next.sensors()!=extensions.sensors();
 mixerStop();
 extensions=next;
 if(sensorChanged)clearCircuitReadings();
 eventLog("KONFIGURATION",String("Zusatzsensoren: ")+(extensions.sensors()?"EIN":"AUS")+", Mischer-Vorschau: "+(extensions.mixer()?"EIN":"AUS"));
 return true;
}
static void mixerTick(){
 if(!extensions.mixer()){if(mixer.mode!=MixerPreview::Mode::Off || mixer.direction!=MixerDirection::Stop)mixerStop();return;}
 mixer.tick(millis(),mixerValid(),mixerTarget(),flowTemp);
}
static void saveMixer(){
 prefs.putFloat("mixBand",mixer.deadband);prefs.putFloat("mixMax",mixer.maxTarget);
 prefs.putUInt("mixPulse",mixer.pulseMs);prefs.putUInt("mixPause",mixer.pauseMs);
}
static String mixerJson(){
 return String("{\"enabled\":")+(extensions.mixer()?"true":"false")+",\"mode\":\""+mixerModeName()+"\",\"direction\":\""+mixerDirectionName()+
 "\",\"valid\":"+(mixerValid()?"true":"false")+",\"target\":"+jsonFloat(mixerTarget())+
 ",\"deadband\":"+String(mixer.deadband,1)+",\"maxTarget\":"+String(mixer.maxTarget,1)+
 ",\"pulseMs\":"+String(mixer.pulseMs)+",\"pauseMs\":"+String(mixer.pauseMs)+
 ",\"outputsEnabled\":false,\"openPin\":2,\"closePin\":3}";
}
String burnerBlockReason(){
 if(!sensor[0].valid && !sensor[2].valid)return "Sensorfehler A0 und A2";
 if(!sensor[0].valid)return "Sensorfehler A0 (Außen)";
 if(!sensor[2].valid)return "Sensorfehler A2 (Kessel)";
 if(!isfinite(boilerTemp) || boilerTemp>=75.0f || (inputMode==1 && (!isfinite(rawTemperature[2]) || rawTemperature[2]>=75.0f)))return "Kesselgrenze 75 C";
 if(manualMode && sensorFaultLatched)return "Manuelle Freigabe nach Störung erforderlich";
 if(!simulationRunning)return "Regelung gesperrt";
 if(!manualMode && !automatic)return "Automatik ausgeschaltet";
 if(!manualMode && !clockValid && (scheduleEnabled || holidayEnabled))return "Uhrzeit fehlt";
 if(manualMode && !manualBurner)return "Manuell: Brenneranforderung AUS";
 if(!manualMode && burnerLockRemaining()>0 && !burnerDemand)return "Mindestpause";
 return "Keine Störung";
}
String json() {
  String s="{\"version\":\"" HEATCONTROL_VERSION "\",\"build\":\"" HEATCONTROL_BUILD_NUMBER "\",\"git\":\"" HEATCONTROL_GIT_SHA "\",\"inputMode\":"+String(inputMode)+",\"potiReady\":"+String(inputMode==1 && sensor[0].valid && sensor[2].valid?"true":"false")+",\"outside\":"+jsonFloat(outsideTemp,1)+",\"room\":"+jsonFloat(roomTemp,1)+
    ",\"extensions\":"+extensionJson()+",\"boiler\":"+jsonFloat(boilerTemp,1)+",\"flow\":"+jsonFloat(flowTemp)+",\"return\":"+jsonFloat(returnTemp)+",\"deltaT\":"+jsonFloat(flowTemp-returnTemp)+",\"mixer\":"+mixerJson()+",\"setpoint\":"+jsonFloat(desiredBoiler(),1)+",\"curveTestOffset\":"+String(slopeTestActive?slopeTestOffset:0.f,1)+
    ",\"slope\":"+String(slope,2)+",\"curveLevel\":"+String(curveLevel,1)+",\"targetRoom\":"+String(targetRoom,1)+
    ",\"scheduleEnabled\":"+String(scheduleEnabled?"true":"false")+
    ",\"holidayActive\":"+String(holidayActive?"true":"false")+
    ",\"clockValid\":"+String(clockValid?"true":"false")+
    ",\"comfortActive\":"+String(comfortActive?"true":"false")+
    ",\"activePhase\":"+String(activeSchedulePhase())+
    ",\"automatic\":"+String(automatic?"true":"false")+
    ",\"manualMode\":"+String(manualMode?"true":"false")+
    ",\"pumpDemand\":"+String(pumpDemand?"true":"false")+
    ",\"pumpMode\":"+String(pumpMode)+
    ",\"pumpOverrun\":"+String(pumpOverrunSeconds)+
    ",\"pumpReason\":\""+String(pumpReason())+"\""+
    ",\"pumpOverrunRemaining\":"+String(pumpOverrunRemaining())+
    ",\"summerCutoff\":"+String(summerCutoffC,1)+
    ",\"frostThreshold\":"+String(frostThresholdC,1)+
    ",\"pumpHeatRequest\":"+String(pumpHeatRequest?"true":"false")+
    ",\"pumpFrostRequest\":"+String(pumpFrostRequest?"true":"false")+
    ",\"pumpSummerLock\":"+String(pumpSummerLock?"true":"false")+
    ",\"burnerDemand\":"+String(burnerDemand?"true":"false")+
    ",\"burnerBlockReason\":\""+burnerBlockReason()+"\""+
    ",\"sensorFaultLatched\":"+String(sensorFaultLatched?"true":"false")+
    ",\"simulationRunning\":"+String(simulationRunning?"true":"false")+
    ",\"simCommandSequence\":"+String(simCommandSequence)+
    ",\"burnerStarts\":"+String(burnerStarts)+
    ",\"burnerSeconds\":"+String(burnerSeconds)+
    ",\"simulationSeconds\":"+String(simulationSeconds)+
    ",\"hysteresis\":"+String(hysteresis,1)+
    ",\"minBurnerOn\":"+String(minBurnerOnSeconds)+
    ",\"minBurnerOff\":"+String(minBurnerOffSeconds)+
    ",\"burnerLockRemaining\":"+String(burnerLockRemaining())+
    ",\"clockValid\":"+String(clockValid?"true":"false")+
    ",\"holidayActive\":"+String(holidayActive?"true":"false")+
    ",\"comfortActive\":"+String(comfortActive?"true":"false")+
    ",\"oilEstimate\":"+String(burnerSeconds*oilLitersPerHour/3600.0f,2)+
    ",\"oilRate\":"+String(oilLitersPerHour,1)+
",\"clockText\":\""+([](){struct tm t{};if(!clockNow(t))return String("--:--");char b[24];strftime(b,sizeof(b),"%d.%m.%Y %H:%M",&t);return String(b);})()+"\"}";
return s;
}
#include "WebDashboardPage.h"

// 480x272 Touchdisplay: grafische Heizkurve und aktueller Betriebspunkt.
// Nur Simulation: keinerlei Brenner-GPIO.
static lv_obj_t *statusLabel=nullptr,*tempLabel=nullptr,*curveLabel=nullptr,*modeLabel=nullptr,*statsLabel=nullptr;
static lv_obj_t *curveLine=nullptr,*marker=nullptr,*graphLabel=nullptr;
static lv_obj_t *boilerLine=nullptr,*targetLine=nullptr;
enum ScreenPage { Overview, Curve, Schedule, Holiday, Mixer, Pump, Tank, Stats, Sensors, Events, Optimization, System, Menu, PageCount };
static const char* pageNames[PageCount]={"Übersicht","Heizkurve","Schaltuhr","Urlaub","Mischer","Pumpe","Öltank","Statistik","Sensoren","Ereignisse","Optimierung","System","Menü"};
static lv_obj_t *pages[PageCount]={},*pageTitle=nullptr,*pageInfo[PageCount]={};
static lv_obj_t *temperatureTiles[6]={},*temperatureCards[6]={};
static lv_obj_t *menuButtons[PageCount]={};
static lv_obj_t *extensionSensorsLabel=nullptr,*extensionMixerLabel=nullptr,*extensionStatusLabel=nullptr;
static String extensionFeedback;
static const int menuOrder[]={Overview,Curve,Mixer,Pump,Schedule,Holiday,Tank,Stats,Sensors,Events,Optimization,System};
static uint8_t lcdSensorSelection=0;
static String lcdOutputFeedback;

static int activeTab=-1,requestedTab=Overview;
static lv_obj_t *lcdPageRoot=nullptr;
static uint32_t lcdPageGeneration=0;
static bool lcdReady=false;
static void lcdPageService();
static lv_obj_t *schedInfo=nullptr,*holidayInfo=nullptr,*overviewInfo=nullptr,*touchFeedback=nullptr;
static lv_obj_t *scheduleFeedback=nullptr,*holidayFeedback=nullptr;
static uint32_t feedbackUntil=0;
static void refreshDisplay();
static void setOperatingMode(bool hand){
 manualMode=hand;automatic=!hand;manualBurner=false;manualPump=false;
 setVirtualBurner(false);pumpDemand=false;relayUpdate();
}
static bool setManualRequests(bool burner,bool pump){
 if(!manualMode)return false;
 const bool ok=inputMode==1&&sensor[0].valid&&sensor[2].valid&&isfinite(boilerTemp)&&boilerTemp<75.f&&isfinite(rawTemperature[2])&&rawTemperature[2]<75.f&&simulationRunning;
 if(burner&&!ok){manualBurner=false;manualPump=false;return false;}
 manualBurner=burner&&ok;manualPump=pump||manualBurner;
 if(manualBurner&&sensorFaultLatched){sensorFaultLatched=false;eventLog("STOERUNG","Manuelle Brenneranforderung nach gueltigen Sensorwerten erneut freigegeben");}
 return !burner||manualBurner;
}
static String changeRegulation(bool start){
 if(!start){
  simulationRunning=false;mixerStop();setVirtualBurner(false);pumpDemand=false;manualBurner=false;manualPump=false;
  relayOff();relayUpdate();eventLog("FREIGABE","Regelung manuell gestoppt");return "";
 }
 if(inputMode!=1)return "Start nur mit realen Sensoren";
 if(!sensor[0].valid||!isfinite(outsideTemp)||!sensor[2].valid||!isfinite(boilerTemp)||boilerTemp>=75.f||!isfinite(rawTemperature[2])||rawTemperature[2]>=75.f)
  return "Start gesperrt: Aussen-/Kesselsensor oder Kesselgrenzwert pruefen";
 if(!clockValid&&(scheduleEnabled||holidayEnabled))return "Start gesperrt: Uhrzeit fuer Schaltprogramm fehlt";
 manualBurner=false;manualPump=false;sensorFaultLatched=false;simulationRunning=true;
 eventLog("FREIGABE","Regelung manuell freigegeben");return "";
}
static lv_obj_t* regulationButtonLabel=nullptr;
static void lcdRegulationToggle(lv_event_t *){
 String error=changeRegulation(!simulationRunning);
 feedbackUntil=millis()+3500;
 if(touchFeedback)lv_label_set_text(touchFeedback,error.length()?error.c_str():"Regelung umgeschaltet");
 refreshDisplay();
}
static void touchManualMode(lv_event_t *e){
 bool hand=(intptr_t)lv_event_get_user_data(e)==1;
 setOperatingMode(hand);lcdOutputFeedback="";
 eventLog("BETRIEB",hand?"Touch: Manuelle Steuerung":"Touch: Automatikbetrieb");
 setVirtualBurner(false);pumpDemand=false;refreshDisplay();
}
static void touchManualOutputs(lv_event_t *e){
 if(!manualMode){lcdOutputFeedback="Zuerst manuelle Steuerung wählen";refreshDisplay();return;}
 intptr_t action=(intptr_t)lv_event_get_user_data(e);
 if(!setManualRequests(action==1,action==1||action==2)){lcdOutputFeedback="Brenneranforderung gesperrt";eventLog("BEDIENUNG","Brenneranforderung abgelehnt");refreshDisplay();return;}
 lcdOutputFeedback="Anforderung übernommen";
 eventLog("BEDIENUNG",String("Touch: Brenner ")+(manualBurner?"EIN":"AUS")+", Pumpe "+(manualPump?"EIN":"AUS"));
 refreshDisplay();
}
static void touchAck(lv_event_t *) {
evaluateProgram();
feedbackUntil=millis()+2500;
if(touchFeedback)lv_label_set_text(touchFeedback,"Eingabe übernommen");
if(scheduleFeedback)lv_label_set_text(scheduleFeedback,"Auswahl / Einstellung übernommen");
if(holidayFeedback)lv_label_set_text(holidayFeedback,"Einstellung übernommen");
refreshDisplay();
}
static void selectTab(int index){
 if(index<0||index>=PageCount)return;
 requestedTab=(index==Mixer&&!extensions.mixer())?System:index;
}
// Keine Loeschung/Neuerzeugung von LVGL-Objekten im Button-Callback.
static void tabClick(lv_event_t *e){selectTab((int)(intptr_t)lv_event_get_user_data(e));}
static void nextDay(lv_event_t *e){selectedDay=(selectedDay+7+(int)(intptr_t)lv_event_get_user_data(e))%7;
}
static void nextPhase(lv_event_t *e){selectedPhase=(selectedPhase+3+(int)(intptr_t)lv_event_get_user_data(e))%3;
}
static void togglePhase(lv_event_t *){Phase &p=phases[selectedDay][selectedPhase];
p.enabled=!p.enabled;
if(p.from>=p.to){p.from=360;
p.to=540;
}saveProgram();
}
static void adjustPhase(lv_event_t *e){
int code=(int)(intptr_t)lv_event_get_user_data(e);
Phase &p=phases[selectedDay][selectedPhase];
if(p.from>=p.to){p.from=360;
  p.to=540;
  }
int delta=(abs(code)==1?-30:30);
if(code<0)p.from=(uint16_t)constrain((int)p.from+delta,0,(int)p.to-1);
else p.to=(uint16_t)constrain((int)p.to+delta,(int)p.from+1,1440);
saveProgram();
}
static void toggleSchedule(lv_event_t *){scheduleEnabled=!scheduleEnabled;
saveProgram();
}
static bool realClockAvailable(){return time(nullptr)>=1700000000;
}
static void initializeHolidayDates(){
if(holidayStart>=1700000000LL && holidayEnd>holidayStart)return;
if(!realClockAvailable())return;
time_t now=time(nullptr);
holidayStart=(int64_t)now;
holidayEnd=(int64_t)now+7LL*86400LL;
}
static void toggleHoliday(lv_event_t *){
  if(!holidayEnabled){
    if(!realClockAvailable()){
if(holidayFeedback)lv_label_set_text(holidayFeedback,"NTP-Uhr fehlt: Urlaub nicht aktivierbar");
feedbackUntil=millis()+6000;
return;
    }
initializeHolidayDates();
    if(holidayEnd<=holidayStart){
if(holidayFeedback)lv_label_set_text(holidayFeedback,"Zeitraum ungültig");
feedbackUntil=millis()+6000;
return;
    }
  }
holidayEnabled=!holidayEnabled;
  saveProgram();
}
static void adjustHolidayDate(lv_event_t *e){
  if(!realClockAvailable()){
if(holidayFeedback)lv_label_set_text(holidayFeedback,"NTP-Uhr erforderlich");
feedbackUntil=millis()+6000;
return;
  }
initializeHolidayDates();
int direction=(int)(intptr_t)lv_event_get_user_data(e);
int64_t delta=86400LL*(direction<0?-1:1);
  if(abs(direction)==1){
int64_t candidate=holidayStart+delta;
if(candidate>=1700000000LL && candidate<holidayEnd)holidayStart=candidate;
  }else{
int64_t candidate=holidayEnd+delta;
if(candidate>holidayStart)holidayEnd=candidate;
  }
saveProgram();
}
static void adjustScheduleRoom(lv_event_t *e){
int direction=(int)(intptr_t)lv_event_get_user_data(e);
if(abs(direction)==1){
 uint8_t &half=phaseTempHalf[selectedDay][selectedPhase];
 half=(uint8_t)constrain((int)half+(direction<0?-1:1),20,56);
}else{
 reducedRoom=roundf(constrain(reducedRoom+(direction<0?-0.5f:0.5f),10.0f,28.0f)*2.0f)/2.0f;
}
saveProgram();
}
static void adjustHolidayTemp(lv_event_t *e){holidayRoom=constrain(holidayRoom+(float)(intptr_t)lv_event_get_user_data(e)*0.5f,10.f,20.f);
saveProgram();
}

static lv_point_precise_t boilerPoints[2], targetPoints[2];
static lv_point_precise_t curvePoints[16];
static constexpr int GX=42,GY=12,GW=390,GH=90;
static float graphSetpoint(float outside) {
return curveSetpoint(outside);
}
static int graphX(float t){return GX+(int)((t+20.0f)/45.0f*GW);
}
static int graphY(float t){return GY+GH-(int)((t-20.0f)/60.0f*GH);
}
static void adjustOutside(lv_event_t *e){
intptr_t d=(intptr_t)lv_event_get_user_data(e);
if(inputMode==0){virtualOutside=constrain(virtualOutside+(float)d,-30.0f,45.0f);applyPotiTemperatures();}
}
static void adjustBoiler(lv_event_t *e){
intptr_t d=(intptr_t)lv_event_get_user_data(e);
if(inputMode==0){virtualBoiler=constrain(virtualBoiler+(float)d,0.0f,110.0f);applyPotiTemperatures();}
}
static void adjustSlope(lv_event_t *e){
intptr_t direction=(intptr_t)lv_event_get_user_data(e);
slope=roundf(constrain(slope+0.1f*(float)direction,0.2f,3.0f)*10.0f)/10.0f;
prefs.putFloat("slope",slope);
}
static void adjustHysteresis(lv_event_t *e){
intptr_t d=(intptr_t)lv_event_get_user_data(e);
hysteresis=roundf(constrain(hysteresis+0.5f*(float)d,2.0f,15.0f)*2.0f)/2.0f;
prefs.putFloat("hyst",hysteresis);
}
static void adjustLevel(lv_event_t *e){
 curveLevel=constrain(curveLevel+0.5f*(intptr_t)lv_event_get_user_data(e),-15.f,15.f);
 prefs.putFloat("curveLevel",curveLevel);
}
static void lcdMixerCommand(lv_event_t *e){
 if(!extensions.mixer())return;
 int cmd=(int)(intptr_t)lv_event_get_user_data(e);uint32_t now=millis();
 if(cmd==0)mixerStop();
 else if(cmd==1)mixer.setMode(MixerPreview::Mode::Auto,now);
 else if(cmd==2)mixer.setMode(MixerPreview::Mode::Manual,now);
 else if(cmd==3)mixer.stop(now);
 else mixer.manual(cmd==4?MixerDirection::Open:MixerDirection::Close,now,mixerValid());
}
static void lcdMixerSetting(lv_event_t *e){
 if(!extensions.mixer())return;
 int cmd=(int)(intptr_t)lv_event_get_user_data(e),d=cmd>0?1:-1;
 mixer.stop(millis());
 if(abs(cmd)==1)mixer.deadband=constrain(mixer.deadband+d*0.5f,0.5f,5.f);
 if(abs(cmd)==2)mixer.maxTarget=constrain(mixer.maxTarget+d*1.f,25.f,70.f);
 if(abs(cmd)==3)mixer.pulseMs=constrain((int)mixer.pulseMs+d*500,500,5000);
 if(abs(cmd)==4)mixer.pauseMs=constrain((int)mixer.pauseMs+d*5000,5000,60000);
 saveMixer();
}
static void lcdPumpSetting(lv_event_t *e){
 int cmd=(int)(intptr_t)lv_event_get_user_data(e),d=cmd>0?1:-1;
 if(abs(cmd)==1)pumpMode=(pumpMode+1)%3;
 if(abs(cmd)==2)pumpOverrunSeconds=constrain((int)pumpOverrunSeconds+d*15,0,1800);
 if(abs(cmd)==3)summerCutoffC=constrain(summerCutoffC+d*0.5f,10.f,30.f);
 if(abs(cmd)==4)frostThresholdC=constrain(frostThresholdC+d*0.5f,-10.f,10.f);
 prefs.putUChar("pumpMode",pumpMode);prefs.putUInt("pumpRun",pumpOverrunSeconds);
 prefs.putFloat("pumpSummer",summerCutoffC);prefs.putFloat("pumpFrost",frostThresholdC);
}
static void lcdSensorSetting(lv_event_t *e){
 int cmd=(int)(intptr_t)lv_event_get_user_data(e);
 if(!cmd){lcdSensorSelection=(lcdSensorSelection+1)%(extensions.sensors()?5:3);return;}
 const int maximum[]={1800,900,120,120,120};
 uint8_t i=lcdSensorSelection;
 if(i>=3&&!extensions.sensors())return;
 tempFilterSeconds[i]=constrain((int)tempFilterSeconds[i]+cmd*5,0,maximum[i]);
 clearTempFilter(i);prefs.putUInt((String("flt")+i).c_str(),tempFilterSeconds[i]);
}

static void lcdExtensionCommand(lv_event_t *e){
 ExtensionConfig next=extensions;
 const int choice=(int)(intptr_t)lv_event_get_user_data(e);
 if(choice==0)next.setSensors(!next.sensors());
 else if(!next.setMixer(!next.mixer())){extensionFeedback="Zuerst Zusatzsensoren aktivieren";refreshDisplay();return;}
 extensionFeedback=applyExtensions(next)?"Konfiguration gespeichert":"Speichern fehlgeschlagen";
 refreshDisplay();
}
static lv_obj_t* makeLabel(lv_obj_t *parent,const char *value,int x,int y){
lv_obj_t *o=lv_label_create(parent);
  lv_label_set_text(o,value);
  lv_obj_set_pos(o,x,y);
lv_obj_set_style_text_color(o,lv_color_hex(0xFFFFFF),0);
lv_obj_set_style_text_opa(o,LV_OPA_COVER,0);
lv_obj_set_style_text_font(o,heatcontrol_lcd_font::font(),0);
return o;
}
static lv_obj_t* makeButton(lv_obj_t *parent,const char *label,int x,int y,int w,
                       lv_event_cb_t callback,intptr_t arg){
lv_obj_t *b=lv_btn_create(parent);
  lv_obj_set_size(b,w,32);
  lv_obj_set_style_bg_color(b,lv_color_hex(0x285574),0);
  lv_obj_set_style_text_font(b,heatcontrol_lcd_font::font(),0);
  lv_obj_set_pos(b,x,y);
lv_obj_add_event_cb(b,callback,LV_EVENT_CLICKED,(void*)arg);
if(callback!=tabClick && callback!=lcdMixerCommand && callback!=lcdRegulationToggle && callback!=touchManualOutputs && callback!=lcdExtensionCommand)lv_obj_add_event_cb(b,touchAck,LV_EVENT_CLICKED,nullptr);
lv_obj_t *l=lv_label_create(b);
  lv_label_set_text(l,label);
  lv_obj_set_style_text_font(l,heatcontrol_lcd_font::font(),0);
  lv_obj_center(l);
  return l;
}
// Touch-Kalibrierung auf Basis der bereits vom Smartdisplay-Treiber gelieferten
// Koordinaten. Drei Punkte ergeben eine affine Korrektur (auch Achsentausch).
// KEINE Aenderung am XPT2046-Treiber und an dessen SPI-GPIOs.
// LCD dimming only; regulation and web services continue normally.
static uint8_t lcdBrightness=80;
static uint16_t lcdTimeoutSec=120; // 0 = always on
static uint32_t lcdLastTouchMs=0;
static bool lcdSleeping=false;
static void lcdApplyBrightness(){
 smartdisplay_lcd_set_backlight(lcdSleeping?0.0f:(float)lcdBrightness/100.0f);
}
static void lcdWake(){
 lcdLastTouchMs=millis();
 if(lcdSleeping){lcdSleeping=false;lcdApplyBrightness();}
}
static void lcdIdleTick(){
 if(lcdTimeoutSec && !lcdSleeping && (uint32_t)(millis()-lcdLastTouchMs)>=(uint32_t)lcdTimeoutSec*1000UL){
  lcdSleeping=true;lcdApplyBrightness();
 }
}
static void lcdDisplaySetting(lv_event_t *e){
 int cmd=(int)(intptr_t)lv_event_get_user_data(e);
 if(abs(cmd)==1){lcdBrightness=constrain((int)lcdBrightness+(cmd>0?5:-5),10,100);prefs.putUChar("lcdBright",lcdBrightness);lcdApplyBrightness();}
 if(abs(cmd)==2){lcdTimeoutSec=constrain((int)lcdTimeoutSec+(cmd>0?15:-15),0,3600);prefs.putUInt("lcdTimeout",lcdTimeoutSec);}
}
static lv_indev_t *calIndev=nullptr;
static lv_indev_read_cb_t originalTouchRead=nullptr;
static bool touchCalActive=false, touchCalRequested=false, touchCalResetRequested=false;
static int touchCalStep=0;
static lv_point_t touchCalMeasured[3];
static const lv_point_t touchCalTargets[3]={{48,52},{432,52},{240,222}};
static lv_obj_t *touchCalOverlay=nullptr,*touchCalCross=nullptr,*touchCalText=nullptr;
static bool touchCalWasDown=false;
static uint32_t touchCalLastSample=0;
static bool touchCalValid=false;
static float touchAffine[6]={1,0,0,0,1,0};
static void touchReadCalibrated(lv_indev_t *indev, lv_indev_data_t *data){
originalTouchRead(indev,data);
  if(data->state==LV_INDEV_STATE_PRESSED){
    const bool wasSleeping=lcdSleeping;
    lcdWake();
    if(wasSleeping){data->state=LV_INDEV_STATE_RELEASED;touchCalWasDown=true;return;}
const lv_point_t raw=data->point;
    if(touchCalActive){
      // Ein Punkt je Beruehrung, 300ms Entprellung. Keine LVGL-Objekte im Callback aendern.
      if(!touchCalWasDown && millis()-touchCalLastSample>300 && touchCalStep<3){
touchCalMeasured[touchCalStep]=raw;
touchCalStep++;
touchCalLastSample=millis();
Serial.printf("TOUCH CAL: Punkt %d, gemessen (%d,%d)\n",touchCalStep,raw.x,raw.y);
      }
data->state=LV_INDEV_STATE_RELEASED;
      // Kalibrierung darf keine UI-Tasten ausloesen
    }else if(touchCalValid){
float x=touchAffine[0]*raw.x+touchAffine[1]*raw.y+touchAffine[2];
float y=touchAffine[3]*raw.x+touchAffine[4]*raw.y+touchAffine[5];
data->point.x=(int32_t)roundf(constrain(x,0.f,479.f));
data->point.y=(int32_t)roundf(constrain(y,0.f,271.f));
    }
touchCalWasDown=true;
}else touchCalWasDown=false;
}
static bool solveTouchCalibration(){
const float x0=touchCalMeasured[0].x,y0=touchCalMeasured[0].y;
const float x1=touchCalMeasured[1].x,y1=touchCalMeasured[1].y;
const float x2=touchCalMeasured[2].x,y2=touchCalMeasured[2].y;
float det=x0*(y1-y2)+x1*(y2-y0)+x2*(y0-y1);
if(fabsf(det)<1000.f)return false;
const float xx[3]={x0,x1,x2},yy[3]={y0,y1,y2};
float next[6];
  for(int axis=0;axis<2;axis++){
const float a=axis?touchCalTargets[0].y:touchCalTargets[0].x;
const float b=axis?touchCalTargets[1].y:touchCalTargets[1].x;
const float c=axis?touchCalTargets[2].y:touchCalTargets[2].x;
next[axis*3+0]=(a*(yy[1]-yy[2])+b*(yy[2]-yy[0])+c*(yy[0]-yy[1]))/det;
next[axis*3+1]=(a*(xx[2]-xx[1])+b*(xx[0]-xx[2])+c*(xx[1]-xx[0]))/det;
next[axis*3+2]=(a*(xx[1]*yy[2]-xx[2]*yy[1])+b*(xx[2]*yy[0]-xx[0]*yy[2])+c*(xx[0]*yy[1]-xx[1]*yy[0]))/det;
  }
for(int i=0;i<6;i++)if(!isfinite(next[i])||fabsf(next[i])>10000.f)return false;
memcpy(touchAffine,next,sizeof(touchAffine));
touchCalValid=true;
prefs.putBytes("touchMatrix",touchAffine,sizeof(touchAffine));
Serial.println("TOUCH CAL: Kalibrierung gespeichert (NVS)");
return true;
}
static void touchCalDraw(){
if(!touchCalOverlay)return;
  if(touchCalStep<3){
lv_obj_set_pos(touchCalCross,touchCalTargets[touchCalStep].x-16,touchCalTargets[touchCalStep].y-16);
lv_label_set_text_fmt(touchCalText,"Touch-Kalibrierung: Punkt %d/3",touchCalStep+1);
  }
}
static void touchCalStart(){
touchCalValid=false;
  touchCalActive=true;
  touchCalStep=0;
  touchCalWasDown=false;
touchCalLastSample=millis()-1000;
  if(!touchCalOverlay){
touchCalOverlay=lv_obj_create(lv_layer_top());
lv_obj_set_size(touchCalOverlay,480,272);
    lv_obj_set_pos(touchCalOverlay,0,0);
lv_obj_set_style_bg_color(touchCalOverlay,lv_color_hex(0x142434),0);
lv_obj_set_style_bg_opa(touchCalOverlay,LV_OPA_COVER,0);
lv_obj_set_style_border_width(touchCalOverlay,0,0);
lv_obj_set_style_radius(touchCalOverlay,0,0);
lv_obj_set_scrollable(touchCalOverlay,false);
touchCalText=lv_label_create(touchCalOverlay);
lv_obj_set_style_text_font(touchCalText,heatcontrol_lcd_font::font(),0);
lv_obj_set_style_text_color(touchCalText,lv_color_white(),0);
lv_obj_align(touchCalText,LV_ALIGN_BOTTOM_MID,0,-10);
touchCalCross=lv_label_create(touchCalOverlay);
lv_label_set_text(touchCalCross,"+");
lv_obj_set_style_text_font(touchCalCross,heatcontrol_lcd_font::font(),0);
lv_obj_set_style_text_color(touchCalCross,lv_color_hex(0x00FF99),0);
  }
lv_obj_set_hidden(touchCalOverlay,false);
touchCalDraw();
}
static void touchCalService(){
  if(touchCalResetRequested){
touchCalResetRequested=false;
    touchCalActive=false;
    touchCalValid=false;
prefs.remove("touchMatrix");
if(touchCalOverlay)lv_obj_set_hidden(touchCalOverlay,true);
Serial.println("TOUCH CAL: zurueckgesetzt");
  }
if(touchCalRequested){touchCalRequested=false;
  touchCalStart();
  }
  if(touchCalActive){
static int drawn=-1;
if(touchCalStep!=drawn){drawn=touchCalStep;
    touchCalDraw();
    }
    if(touchCalStep==3){
bool ok=solveTouchCalibration();
touchCalActive=false;
if(touchCalOverlay)lv_obj_set_hidden(touchCalOverlay,true);
Serial.println(ok?"TOUCH CAL: ERFOLG":"TOUCH CAL: Punkte ungueltig; bitte wiederholen");
    }
  }
}
static void touchCalInstall(){
  if(prefs.getBytesLength("touchMatrix")==sizeof(touchAffine)){
prefs.getBytes("touchMatrix",touchAffine,sizeof(touchAffine));
    touchCalValid=true;
  }
  for(lv_indev_t *d=lv_indev_get_next(nullptr);d;d=lv_indev_get_next(d)){
    if(lv_indev_get_type(d)==LV_INDEV_TYPE_POINTER){
calIndev=d;
      originalTouchRead=lv_indev_get_read_cb(d);
if(originalTouchRead){lv_indev_set_read_cb(d,touchReadCalibrated);
      Serial.println("TOUCH CAL: Eingabegeraet gefunden");
      }
break;
    }
  }
if(!originalTouchRead)Serial.println("TOUCH CAL: Kein Pointer-Callback gefunden");
}
static void touchCalButton(lv_event_t *){touchCalRequested=true;
}

// Only one content page exists at a time.  The navigation and footer stay alive.
static void printDisplayMemory(const char* stage){
 Serial.printf("DISPLAY: %s | heap frei %lu | min %lu | PSRAM frei %lu\n",stage,(unsigned long)ESP.getFreeHeap(),(unsigned long)ESP.getMinFreeHeap(),(unsigned long)ESP.getFreePsram());
#if defined(LV_USE_STDLIB_MALLOC) && LV_USE_STDLIB_MALLOC == LV_STDLIB_BUILTIN
 lv_mem_monitor_t m{};
 lv_mem_monitor(&m);
 Serial.printf("DISPLAY: LVGL frei %lu | groesster Block %lu\n",(unsigned long)m.free_size,(unsigned long)m.free_biggest_size);
#endif
}
static void resetPagePointers(){
 statusLabel=tempLabel=curveLabel=modeLabel=statsLabel=nullptr;
 curveLine=marker=graphLabel=boilerLine=targetLine=nullptr;
 schedInfo=holidayInfo=overviewInfo=touchFeedback=nullptr;
 scheduleFeedback=holidayFeedback=regulationButtonLabel=nullptr;
 extensionSensorsLabel=extensionMixerLabel=extensionStatusLabel=nullptr;
 for(int i=0;i<PageCount;i++){pages[i]=pageInfo[i]=menuButtons[i]=nullptr;}
 for(int i=0;i<6;i++)temperatureTiles[i]=temperatureCards[i]=nullptr;
 feedbackUntil=0;
}
static void buildContentPage(int index){
 if(index!=Overview&&index!=Curve&&index!=Schedule&&index!=Holiday&&index!=Menu){
  pageInfo[index]=makeLabel(lcdPageRoot,"",10,6);
  lv_obj_set_width(pageInfo[index],460);
  lv_label_set_long_mode(pageInfo[index],LV_LABEL_LONG_WRAP);
 }
 switch(index){
 case Curve: {
lv_obj_t *root=pages[1];
lv_obj_set_style_bg_color(root,lv_color_hex(0x142434),0);
lv_obj_set_style_text_color(root,lv_color_hex(0xFFFFFF),0);

makeLabel(root,"80",8,7);
  makeLabel(root,"20",8,92); // Unterer Wert der Kesseltemperatur-Y-Achse
  // Aussentemperatur-X-Achse: unmittelbar unter dem Diagramm, links -20, rechts +25.
  makeLabel(root,"-20",GX,GH+GY+3);
  makeLabel(root,"+25 C",GX+GW-52,GH+GY+3);
  // Linie in lokalen Koordinaten; statisches Array bleibt dauerhaft gueltig.
curveLine=lv_line_create(root);
lv_obj_set_pos(curveLine,GX,GY);
lv_obj_set_size(curveLine,GW,GH);
lv_obj_set_style_line_color(curveLine,lv_color_hex(0x58C6FF),0);
lv_obj_set_style_line_width(curveLine,3,0);
  // Waagerechte Referenzlinien: Kessel-Ist (orange) und Soll (gruen).
boilerLine=lv_line_create(root);
lv_obj_set_pos(boilerLine,GX,GY);
lv_obj_set_style_line_color(boilerLine,lv_color_hex(0xFFB84A),0);
lv_obj_set_style_line_width(boilerLine,2,0);
targetLine=lv_line_create(root);
lv_obj_set_pos(targetLine,GX,GY);
lv_obj_set_style_line_color(targetLine,lv_color_hex(0x78DD99),0);
lv_obj_set_style_line_width(targetLine,1,0);
marker=lv_obj_create(root);
lv_obj_set_size(marker,11,11);
lv_obj_set_style_radius(marker,LV_RADIUS_CIRCLE,0);
lv_obj_set_style_bg_color(marker,lv_color_hex(0xFFB84A),0);
lv_obj_set_style_border_width(marker,0,0);
graphLabel=makeLabel(root,"",10,117);
tempLabel=makeLabel(root,"",10,134);
curveLabel=makeLabel(root,"",10,151);
statusLabel=makeLabel(root,"",10,168);
modeLabel=makeLabel(root,"",279,168);
statsLabel=nullptr;
makeButton(root,"Steil -",4,184,76,adjustSlope,-1);
makeButton(root,"Steil +",83,184,76,adjustSlope,1);
makeButton(root,"Niv -",162,184,76,adjustLevel,-1);
makeButton(root,"Niv +",241,184,76,adjustLevel,1);
makeButton(root,"Hyst -",320,184,76,adjustHysteresis,-1);
makeButton(root,"Hyst +",399,184,76,adjustHysteresis,1);



 break;
 }
 case Overview: {
lv_obj_t *overview=pages[0];
const char* tileNames[]={"Außen","Raum","Kessel","Kessel-Soll","Vorlauf","Rücklauf"};
for(int i=0;i<6;i++){
 lv_obj_t *tile=lv_obj_create(overview);
 temperatureCards[i]=tile;
 lv_obj_set_pos(tile,6+(i%3)*158,4+(i/3)*51);
 lv_obj_set_size(tile,152,47);lv_obj_set_style_pad_all(tile,0,0);
 lv_obj_set_style_bg_color(tile,lv_color_hex(0x20394d),0);
 lv_obj_set_style_border_width(tile,0,0);lv_obj_set_scrollable(tile,false);
 makeLabel(tile,tileNames[i],8,3);
 temperatureTiles[i]=makeLabel(tile,"---",8,23);
}
overviewInfo=makeLabel(overview,"",8,108);
lv_obj_set_width(overviewInfo,464);lv_label_set_long_mode(overviewInfo,LV_LABEL_LONG_WRAP);
makeButton(overview,"Automatik",6,153,151,touchManualMode,0);
makeButton(overview,"Manuell",164,153,151,touchManualMode,1);
regulationButtonLabel=makeButton(overview,"Regelung AUS",322,153,151,lcdRegulationToggle,0);
touchFeedback=makeLabel(overview,"",8,191);
lv_obj_set_width(touchFeedback,464);lv_label_set_long_mode(touchFeedback,LV_LABEL_LONG_WRAP);
 break;
 }
 case Schedule: {
lv_obj_t *schedule=pages[2];
schedInfo=makeLabel(schedule,"",8,6);
lv_obj_set_width(schedInfo,460);
  lv_label_set_long_mode(schedInfo,LV_LABEL_LONG_WRAP);
makeButton(schedule,"Tag -",8,76,82,nextDay,-1);
makeButton(schedule,"Tag +",98,76,82,nextDay,1);
makeButton(schedule,"Phase -",188,76,90,nextPhase,-1);
makeButton(schedule,"Phase +",286,76,90,nextPhase,1);
makeButton(schedule,"Von -",8,112,82,adjustPhase,-1);
makeButton(schedule,"Von +",98,112,82,adjustPhase,-2);
makeButton(schedule,"Bis -",188,112,82,adjustPhase,1);
makeButton(schedule,"Bis +",278,112,82,adjustPhase,2);
makeButton(schedule,"Phase EIN/AUS",8,148,160,togglePhase,0);
makeButton(schedule,"Plan EIN/AUS",178,148,160,toggleSchedule,0);
makeButton(schedule,"Phase °C -",8,184,108,adjustScheduleRoom,-1);
makeButton(schedule,"Phase °C +",128,184,108,adjustScheduleRoom,1);
makeButton(schedule,"Absenk -",248,184,108,adjustScheduleRoom,-2);
makeButton(schedule,"Absenk +",368,184,108,adjustScheduleRoom,2);
scheduleFeedback=makeLabel(schedule,"Bereit",8,57);
 break;
 }
 case Holiday: {
lv_obj_t *holiday=pages[3];
holidayInfo=makeLabel(holiday,"",8,8);
lv_obj_set_width(holidayInfo,460);
  lv_label_set_long_mode(holidayInfo,LV_LABEL_LONG_WRAP);
makeButton(holiday,"Start -1T",8,108,110,adjustHolidayDate,-1);
makeButton(holiday,"Start +1T",128,108,110,adjustHolidayDate,1);
makeButton(holiday,"Ende -1T",248,108,110,adjustHolidayDate,-2);
makeButton(holiday,"Ende +1T",368,108,110,adjustHolidayDate,2);
makeButton(holiday,"Urlaub EIN/AUS",8,152,170,toggleHoliday,0);
makeButton(holiday,"Temp -",188,152,110,adjustHolidayTemp,-1);
makeButton(holiday,"Temp +",308,152,110,adjustHolidayTemp,1);
holidayFeedback=makeLabel(holiday,"Bereit",8,201);
 break;
 }
 case Menu: {
lv_obj_t *menu=pages[Menu];
for(int i=0;i<12;i++){
 menuButtons[menuOrder[i]]=lv_obj_get_parent(makeButton(menu,pageNames[menuOrder[i]],5+(i%3)*158,8+(i/3)*49,151,tabClick,menuOrder[i]));
}
 break;
 }
 case Mixer: {
lv_obj_t *mp=pages[Mixer];
makeButton(mp,"Aus",5,84,110,lcdMixerCommand,0);
makeButton(mp,"Auto-Vorschau",124,84,171,lcdMixerCommand,1);
makeButton(mp,"Manuell",304,84,170,lcdMixerCommand,2);
makeButton(mp,"AUF",5,119,150,lcdMixerCommand,4);
makeButton(mp,"STOPP",164,119,150,lcdMixerCommand,3);
makeButton(mp,"ZU",323,119,150,lcdMixerCommand,5);
const char* mixLabels[]={"Band -","Band +","Max -","Max +","Impuls -","Impuls +","Pause -","Pause +"};
for(int i=0;i<8;i++)makeButton(mp,mixLabels[i],5+(i%4)*119,154+(i/4)*33,113,lcdMixerSetting,(i%2?1:-1)*(i/2+1));
 break;
 }
 case Pump: {
lv_obj_t *pp=pages[Pump];
makeButton(pp,"Pumpenmodus",6,94,152,lcdPumpSetting,1);
makeButton(pp,"Nachlauf -",165,94,150,lcdPumpSetting,-2);
makeButton(pp,"Nachlauf +",324,94,150,lcdPumpSetting,2);
makeButton(pp,"Sommer -",6,132,113,lcdPumpSetting,-3);
makeButton(pp,"Sommer +",124,132,113,lcdPumpSetting,3);
makeButton(pp,"Frost -",242,132,113,lcdPumpSetting,-4);
makeButton(pp,"Frost +",360,132,113,lcdPumpSetting,4);
makeButton(pp,"Brenner + Pumpe",6,184,158,touchManualOutputs,1);
makeButton(pp,"Nur Pumpe EIN",168,184,151,touchManualOutputs,2);
makeButton(pp,"Beide AUS",323,184,151,touchManualOutputs,0);
 break;
 }
 case Sensors: {
lv_obj_t *sp=pages[Sensors];
makeButton(sp,"Sensor wählen",6,165,155,lcdSensorSetting,0);
makeButton(sp,"Mittelung -5 s",165,165,150,lcdSensorSetting,-1);
makeButton(sp,"Mittelung +5 s",324,165,150,lcdSensorSetting,1);
 break;
 }
 case System: {
lv_obj_t *sys=pages[System];
makeButton(sys,"Licht -",6,92,113,lcdDisplaySetting,-1);
makeButton(sys,"Licht +",124,92,113,lcdDisplaySetting,1);
makeButton(sys,"Auszeit -",242,92,113,lcdDisplaySetting,-2);
makeButton(sys,"Auszeit +",360,92,113,lcdDisplaySetting,2);
makeButton(sys,"Touch kalibrieren",6,130,230,touchCalButton,0);
extensionStatusLabel=makeLabel(sys,"",8,165);
lv_obj_set_width(extensionStatusLabel,464);lv_label_set_long_mode(extensionStatusLabel,LV_LABEL_LONG_WRAP);
extensionSensorsLabel=makeButton(sys,"Zusatzsensoren AUS",6,186,230,lcdExtensionCommand,0);
extensionMixerLabel=makeButton(sys,"Mischer-Vorschau AUS",242,186,232,lcdExtensionCommand,1);
 break;
 }
 default: break; // Read-only pages need only pageInfo.
 }
}
static void lcdPageService(){
 if(!lcdReady||!lcdPageRoot)return;
 if(requestedTab==Mixer&&!extensions.mixer())requestedTab=System;
 if(activeTab==requestedTab)return;
 const int next=requestedTab;
 Serial.printf("DISPLAY: Seite %s erstellen\n",pageNames[next]);
 // Called only outside the input event dispatcher, after lv_timer_handler().
 lv_obj_clean(lcdPageRoot);
 lv_obj_scroll_to_y(lcdPageRoot,0,LV_ANIM_OFF);
 lv_obj_set_scrollable(lcdPageRoot,next==Events);
 resetPagePointers();
 activeTab=next;
 pages[next]=lcdPageRoot;
 ++lcdPageGeneration;
 lv_label_set_text(pageTitle,pageNames[next]);
 buildContentPage(next);
 refreshDisplay();
 printDisplayMemory(pageNames[next]);
}
static void initDisplay(){
Serial.println("DISPLAY: smartdisplay_init begin");
smartdisplay_init();
Serial.println("DISPLAY: smartdisplay_init done");
printDisplayMemory("nach Treiber");
bool germanGlyphsOk=true;
const uint32_t germanCodepoints[]={0xC4u,0xD6u,0xDCu,0xDFu,0xE4u,0xF6u,0xFCu,0x1E9Eu,0x2013u,0x2014u,0x2026u};
for (uint32_t cp : germanCodepoints) {
 lv_font_glyph_dsc_t glyph{};
 if(!lv_font_get_glyph_dsc(heatcontrol_lcd_font::font(),&glyph,cp,0)||glyph.is_placeholder)
  germanGlyphsOk=false;
}
Serial.printf("DISPLAY: Zeichensatz Deutsch %s\n",germanGlyphsOk?"OK":"FEHLER");
lcdLastTouchMs=millis();lcdApplyBrightness();
touchCalInstall();
lv_obj_t *screen=lv_scr_act();
lv_obj_set_style_bg_color(screen,lv_color_hex(0x142434),0);
lv_obj_set_style_text_color(screen,lv_color_hex(0xFFFFFF),0);
// Globaler Fussbereich, auf allen vier LCD-Tabs sichtbar.
lv_obj_t *brand=lv_label_create(screen);
lv_label_set_text(brand,"HeatControl by HK 2026 | v" HEATCONTROL_VERSION " | Git " HEATCONTROL_GIT_SHA);
lv_obj_set_style_text_font(brand,heatcontrol_lcd_font::font(),0);
lv_obj_set_style_text_color(brand,lv_color_hex(0xC9D8E8),0);
lv_obj_set_style_bg_color(brand,lv_color_hex(0x142434),0);
lv_obj_set_style_bg_opa(brand,LV_OPA_COVER,0);
lv_obj_set_style_pad_left(brand,6,0);
lv_obj_set_style_pad_right(brand,6,0);
lv_obj_set_pos(brand,0,252);
lv_obj_set_size(brand,480,20);
makeButton(screen,"Menü",4,0,88,tabClick,Menu);
pageTitle=makeLabel(screen,pageNames[Overview],106,8);
makeButton(screen,"Übersicht",360,0,116,tabClick,Overview);
lcdPageRoot=lv_obj_create(screen);
lv_obj_set_pos(lcdPageRoot,0,32);
lv_obj_set_size(lcdPageRoot,480,220);
lv_obj_set_style_bg_color(lcdPageRoot,lv_color_hex(0x142434),0);
lv_obj_set_style_bg_opa(lcdPageRoot,LV_OPA_COVER,0);
lv_obj_set_style_border_width(lcdPageRoot,0,0);
lv_obj_set_style_pad_all(lcdPageRoot,0,0);
lv_obj_set_style_radius(lcdPageRoot,0,0);
lv_obj_set_scrollbar_mode(lcdPageRoot,LV_SCROLLBAR_MODE_OFF);
lv_obj_set_scrollable(lcdPageRoot,false);
lv_obj_set_style_text_color(lcdPageRoot,lv_color_hex(0xFFFFFF),0);
lv_obj_set_style_text_opa(lcdPageRoot,LV_OPA_COVER,0);
lv_obj_set_style_text_font(lcdPageRoot,heatcontrol_lcd_font::font(),0);
lcdReady=true;
selectTab(Overview);
lcdPageService();
Serial.println("DISPLAY: LVGL objects created");
}
static void refreshExtensionLayout(){
 static int previousFlags=-1;
 static uint32_t previousPageGeneration=0;
 if(previousFlags==(int)extensions.flags()&&previousPageGeneration==lcdPageGeneration)return;
 previousFlags=extensions.flags();previousPageGeneration=lcdPageGeneration;
 if(activeTab==Mixer&&!extensions.mixer())selectTab(System);
 if(!extensions.sensors()&&lcdSensorSelection>=3)lcdSensorSelection=0;
 int pos=0;
 for(int i:menuOrder){
  if(!menuButtons[i])continue;
  const bool hide=i==Mixer&&!extensions.mixer();
  lv_obj_set_hidden(menuButtons[i],hide);
  if(!hide){lv_obj_set_pos(menuButtons[i],5+(pos%3)*158,8+(pos/3)*49);pos++;}
 }
 const bool expanded=extensions.sensors();
 for(int i=0;i<6;i++){
  if(!temperatureCards[i])continue;
  lv_obj_set_hidden(temperatureCards[i],i>=4&&!expanded);
  const int cols=expanded?3:2, width=expanded?152:231, step=expanded?158:237;
  lv_obj_set_size(temperatureCards[i],width,47);
  lv_obj_set_pos(temperatureCards[i],6+(i%cols)*step,4+(i/cols)*51);
 }
 if(extensionSensorsLabel)lv_label_set_text(extensionSensorsLabel,expanded?"Zusatzsensoren EIN":"Zusatzsensoren AUS");
 if(extensionMixerLabel){
  lv_label_set_text(extensionMixerLabel,extensions.mixer()?"Mischer-Vorschau EIN":"Mischer-Vorschau AUS");
  lv_obj_set_style_bg_color(lv_obj_get_parent(extensionMixerLabel),lv_color_hex(expanded?0x285574:0x555555),0);
 }
}
static void refreshDisplay(){
if(!lcdReady||activeTab<0)return;
refreshExtensionLayout();
char buffer[256];
const bool outsideValid=isfinite(outsideTemp);
const bool boilerValid=isfinite(boilerTemp);
const float setpoint=desiredBoiler();
const bool setpointValid=isfinite(setpoint);
if(activeTab==Curve&&curveLine&&boilerLine&&targetLine&&marker){
for(int i=0;i<16;i++){
  float a=-20.0f+i*3.0f;
  curvePoints[i].x=(int)((a+20.0f)/45.0f*GW);
  curvePoints[i].y=graphY(graphSetpoint(a))-GY;
}
lv_line_set_points(curveLine,curvePoints,16);
if(boilerValid){
  int by=constrain(graphY(boilerTemp)-GY,0,GH);
  boilerPoints[0]={0,(decltype(boilerPoints[0].y))by};
  boilerPoints[1]={(decltype(boilerPoints[0].x))GW,(decltype(boilerPoints[0].y))by};
  lv_line_set_points(boilerLine,boilerPoints,2);
  lv_obj_set_hidden(boilerLine, false);
} else lv_obj_set_hidden(boilerLine, true);
if(setpointValid){
  int ty=constrain(graphY(setpoint)-GY,0,GH);
  targetPoints[0]={0,(decltype(targetPoints[0].y))ty};
  targetPoints[1]={(decltype(targetPoints[0].x))GW,(decltype(targetPoints[0].y))ty};
  lv_line_set_points(targetLine,targetPoints,2);
  lv_obj_set_hidden(targetLine, false);
} else lv_obj_set_hidden(targetLine, true);
if(outsideValid && setpointValid){
  lv_obj_set_pos(marker,constrain(graphX(outsideTemp),GX,GX+GW)-5,graphY(setpoint)-5);
  lv_obj_set_hidden(marker, false);
} else lv_obj_set_hidden(marker, true);
}
// Display temperatures are held for 20 seconds; control uses fresh filtered readings.
static uint32_t lastVisibleTempMs=0;
static float visibleTemp[3]={NAN,NAN,NAN};
if(lastVisibleTempMs==0 || millis()-lastVisibleTempMs>=20000UL ||
   (isfinite(visibleTemp[0]) != outsideValid) ||
   (isfinite(visibleTemp[1]) != isfinite(roomTemp)) ||
   (isfinite(visibleTemp[2]) != boilerValid)){
  visibleTemp[0]=outsideTemp;visibleTemp[1]=roomTemp;visibleTemp[2]=boilerTemp;
  lastVisibleTempMs=millis();
}
char aText[24],rText[24],bText[24],sText[24];
if(isfinite(visibleTemp[0])) snprintf(aText,sizeof(aText),"%.1f C",visibleTemp[0]); else snprintf(aText,sizeof(aText),"--- C");
if(isfinite(visibleTemp[1])) snprintf(rText,sizeof(rText),"%.1f C",visibleTemp[1]); else snprintf(rText,sizeof(rText),"--- C");
if(isfinite(visibleTemp[2])) snprintf(bText,sizeof(bText),"%.1f C",visibleTemp[2]); else snprintf(bText,sizeof(bText),"--- C");
if(setpointValid) snprintf(sText,sizeof(sText),"%.1f C",setpoint); else snprintf(sText,sizeof(sText),"--- C");
if(activeTab==Curve&&graphLabel&&tempLabel&&curveLabel&&statusLabel&&modeLabel){
snprintf(buffer,sizeof(buffer),"Außen %s  ->  Soll %s",aText,sText);
lv_label_set_text(graphLabel,buffer);
snprintf(buffer,sizeof(buffer),"Raum %s    Kessel IST %s",rText,bText);
lv_label_set_text(tempLabel,buffer);
if(setpointValid) snprintf(buffer,sizeof(buffer),"Steilheit %.1f | Niveau %.1f | Hyst %.1f K",slope,curveLevel,hysteresis);
else snprintf(buffer,sizeof(buffer),"Steilheit %.1f   Schaltschwellen --- / --- C",slope);
lv_label_set_text(curveLabel,buffer);
snprintf(buffer,sizeof(buffer),"Brenner: %s   Pumpe: %s",burnerDemand?"EIN":"AUS",pumpDemand?"EIN":"AUS");
lv_label_set_text(statusLabel,buffer);
lv_label_set_text(modeLabel,simulationRunning?"REGELUNG AKTIV":"REGELUNG GESPERRT");
snprintf(buffer,sizeof(buffer),"Starts %lu  Laufzeit %lu:%02lu  Betrieb %lu:%02lu",
  (unsigned long)burnerStarts,
  (unsigned long)(burnerSeconds/60),(unsigned long)(burnerSeconds%60),
  (unsigned long)(simulationSeconds/60),(unsigned long)(simulationSeconds%60));
if(statsLabel)lv_label_set_text(statsLabel,buffer);
}
 if(feedbackUntil && (int32_t)(millis()-feedbackUntil)>=0){
  if(scheduleFeedback)lv_label_set_text(scheduleFeedback,"Bereit");
  if(holidayFeedback)lv_label_set_text(holidayFeedback,"Bereit");
  feedbackUntil=0;
 }
  if(overviewInfo){
 const float tileValues[]={visibleTemp[0],visibleTemp[1],visibleTemp[2],setpoint,flowTemp,returnTemp};
 for(int i=0;i<6;i++){
  String val=isfinite(tileValues[i])?String(tileValues[i],1)+" °C":String("---");
  lv_label_set_text(temperatureTiles[i],val.c_str());
 }
 snprintf(buffer,sizeof(buffer),"%s | Regelung %s | Brenner %s\nPumpe %s%s%s",
 manualMode?"Manuell":automatic?"Automatik":"Automatik aus",simulationRunning?"aktiv":"gesperrt",
 burnerDemand?"EIN":"AUS",pumpDemand?"EIN":"AUS",extensions.mixer()?" | Mischer-Vorschau ":"",extensions.mixer()?mixerDirectionName():"");
 lv_label_set_text(overviewInfo,buffer);
 if(regulationButtonLabel)lv_label_set_text(regulationButtonLabel,simulationRunning?"Regelung AUS":"Regelung EIN");
 if(touchFeedback&&feedbackUntil==0)lv_label_set_text(touchFeedback,burnerBlockReason().c_str());
 }
 if(activeTab==Mixer){
  snprintf(buffer,sizeof(buffer),"%s | %s | Ausgänge GESPERRT\nVorlauf %s / Soll %s | Rücklauf %s\nBand %.1f K | Max %.0f °C | Impuls %.1f s | Pause %lu s\n%s",mixerModeName(),mixerDirectionName(),jsonFloat(flowTemp).c_str(),jsonFloat(mixerTarget()).c_str(),jsonFloat(returnTemp).c_str(),mixer.deadband,mixer.maxTarget,mixer.pulseMs/1000.f,(unsigned long)(mixer.pauseMs/1000),mixerValid()?"Vorschau bereit":"Vorschau: Sensoren/Pumpe/Regelung nicht bereit");
  lv_label_set_text(pageInfo[Mixer],buffer);
 }
 if(activeTab==Pump){
  snprintf(buffer,sizeof(buffer),"Pumpe %s | %s\nModus: %s | Nachlauf %lu / %u s\nSommergrenze %.1f °C | Frostgrenze %.1f °C\nAusgänge: %s | Brenneranforderung %s",pumpDemand?"EIN":"AUS",pumpReason(),pumpMode==0?"Automatik":pumpMode==1?"Dauer-EIN":"Dauer-AUS",(unsigned long)pumpOverrunRemaining(),pumpOverrunSeconds,summerCutoffC,frostThresholdC,manualMode?"manuell":"Automatik",burnerDemand?"EIN":"AUS");
  String pumpStatus=String(buffer);
  if(lcdOutputFeedback.length())pumpStatus+="\n"+lcdOutputFeedback;
  lv_label_set_text(pageInfo[Pump],pumpStatus.c_str());
 }
 if(activeTab==Tank){
  String t=tankLevelKnown?String(tankLiters,0)+" / "+String(TANK_CAPACITY_L,0)+" L":String("Bestand unbekannt");
  snprintf(buffer,sizeof(buffer),"Tank: %s\nVerbrauch seit Bestandserfassung: %.1f L (Schätzung)\nLetzte Lieferung: %.0f L | Lieferungen: %lu\nÖldurchsatz %.1f L/h\nBuchungen und Verlauf im Webinterface",t.c_str(),tankEstimatedConsumed,tankLastDeliveryL,(unsigned long)tankDeliveryCount,oilLitersPerHour);
  lv_label_set_text(pageInfo[Tank],buffer);
 }
 if(activeTab==Stats){
  snprintf(buffer,sizeof(buffer),"Brenneranforderungen: %lu Starts\nBrenner: %.2f h | Pumpe: %.2f h\nRegelungsdauer: %.2f h\nMesspunkte (5 min): %u | Speicher: %s\nArchiv-Schreibfehler: %lu\nJahresdiagramm und CSV im Webinterface",(unsigned long)burnerStarts,burnerSeconds/3600.f,pumpSeconds/3600.f,simulationSeconds/3600.f,(unsigned)historyCount,historyFS?"LittleFS":"RAM",(unsigned long)annualErrors);
  lv_label_set_text(pageInfo[Stats],buffer);
 }
 if(activeTab==Sensors){
  const char* names[]={"Außen","Raum-NTC","Kessel","Vorlauf","Rücklauf"};
  String t=String("ADS 0x48: ")+(adsReady?"OK":"fehlt");
  if(extensions.sensors())t+=String(" | 0x49: ")+(circuitAdcReady?"OK":"fehlt");
  t+="\nRohwert / Mittelwert | Mittelungszeit\n";
  for(int i=0;i<(extensions.sensors()?5:3);i++){
   t+=(i==lcdSensorSelection?"> ":"  ");t+=names[i];t+=": ";
   t+=sensor[i].valid?String(rawTemperature[i],1)+"/"+String(sensor[i].temp,1)+" C":String("ungültig");
   t+=" | "+String(tempFilterSeconds[i])+" s\n";
  }
  lv_label_set_text(pageInfo[Sensors],t.c_str());
 }
 if(activeTab==Events){
  String t;
  for(size_t i=0;i<min(eventCount,(size_t)5);i++){
   const EventEntry& e=events[(eventHead+EVENT_MAX-1-i)%EVENT_MAX];
   t+=e.kind+": "+e.detail.substring(0,82)+"\n";
  }
  lv_label_set_text(pageInfo[Events],t.length()?t.c_str():"Keine Ereignisse");
 }
 if(activeTab==Optimization){
  snprintf(buffer,sizeof(buffer),"Steilheit %.2f | Niveau %.1f K\nSteilheitstest: %s\nKorrektur %.1f K | Schritte %u\n%s\nAnalyse und Teststart im Webinterface",slope,curveLevel,slopeTestActive?"aktiv":"inaktiv",slopeTestOffset,slopeTestSteps,slopeTestStopReason.c_str());
  lv_label_set_text(pageInfo[Optimization],buffer);
 }
 if(activeTab==System){
  snprintf(buffer,sizeof(buffer),"WLAN: %s\nIP: %s\nHelligkeit %u %% | Abschaltzeit %u s (0 = nie)\nVersion " HEATCONTROL_VERSION " | Git " HEATCONTROL_GIT_SHA,WiFi.status()==WL_CONNECTED?"verbunden":"nicht verbunden",WiFi.localIP().toString().c_str(),lcdBrightness,lcdTimeoutSec);
  lv_label_set_text(pageInfo[System],buffer);
  if(extensionStatusLabel)lv_label_set_text(extensionStatusLabel,extensionFeedback.length()?extensionFeedback.c_str():"Hardwareerweiterungen");
 }
  if(schedInfo){
Phase &p=phases[selectedDay][selectedPhase];
    snprintf(buffer,sizeof(buffer),"SCHALTUHR: %s  Zeit: %s\nTag %d  Phase %d: %02d:%02d - %02d:%02d  %s\nPhase-Soll %.1f C  Absenk %.1f C",
      scheduleEnabled?"EIN":"AUS",clockValid?"OK":"FEHLT",selectedDay+1,selectedPhase+1,
p.from/60,p.from%60,p.to/60,p.to%60,p.enabled?"EIN":"AUS",phaseTempHalf[selectedDay][selectedPhase]*0.5f,reducedRoom);
lv_label_set_text(schedInfo,buffer);
  }
  if(holidayInfo){
char from[24]="nicht gesetzt",to[24]="nicht gesetzt";
if(holidayStart>=1700000000LL){time_t t=(time_t)holidayStart;
    struct tm local{};
    localtime_r(&t,&local);
    strftime(from,sizeof(from),"%d.%m.%y %H:%M",&local);
    }
if(holidayEnd>=1700000000LL){time_t t=(time_t)holidayEnd;
    struct tm local{};
    localtime_r(&t,&local);
    strftime(to,sizeof(to),"%d.%m.%y %H:%M",&local);
    }
    snprintf(buffer,sizeof(buffer),"URLAUB %s / %s   %.1f C\nBeginn: %s\nRückkehr: %s\nNTP: %s  (Tasten: +/- 1 Tag)",
holidayEnabled?"EIN":"AUS",holidayActive?"AKTIV":"INAKTIV",holidayRoom,from,to,realClockAvailable()?"OK":"FEHLT");
lv_label_set_text(holidayInfo,buffer);
  }
}

// HeatControl v0.5.5: PCF8574 auf dem bereits initialisierten ADS1115-I2C-Bus.
// KEINE Relais-GPIOs am ESP32! XPT2046-Touch bleibt unberuehrt.
// PCF8574 (ohne A-Suffix): A0=A1=A2=GND -> 0x20. P0=Brenner, P1=Pumpe.
// PCF8574-Ausgaenge sind quasi-bidirektional; HIGH ist nur schwach getrieben.
// Nur fuer galvanisch getrennten Niedervolt-Pruefstand, keine reale Heizung.
#ifndef HEATCONTROL_PCF8574_ADDRESS
#define HEATCONTROL_PCF8574_ADDRESS 0x20
#endif
#ifndef HEATCONTROL_PCF8574_OUTPUTS_ENABLED
#define HEATCONTROL_PCF8574_OUTPUTS_ENABLED 0
#endif
static constexpr uint8_t PCF_OFF=0xFF;
// Alle acht Pins HIGH (quasi-bidirektional)
static bool pcfPresent=false;
static bool pcfOutputHealthy=false;
static uint8_t pcfRequested=PCF_OFF;
static uint8_t pcfLastWritten=PCF_OFF;
static uint32_t pcfLastProbe=0, pcfLastWrite=0;
static uint32_t pcfErrors=0, pcfSuccess=0;
// Ausschliesslich kurzzeitige manuelle Niedervolt-Tests. Keine Automatik-Freigabe.
static uint8_t relayTestPin=255;
static uint32_t relayTestUntil=0;
static bool relayTestActive=false;
// Zeitlich begrenzte Automatik ausschliesslich fuer den getrennten Niedervolt-Pruefstand.
static bool relayBenchAuto=false;
// Beim Start nach erfolgreicher PCF-Initialisierung automatisch freigeben (nur Niedervolt-Pruefstand).
static void relayBenchStop(const char *reason){
if(relayBenchAuto){relayBenchAuto=false;
  eventLog("RELAIS",String("Relaisfreigabe (Niedervolt-Test) AUS: ")+reason);
  }
}

static void relayTestStop(const char *reason);
static char relayCommand[32];
static size_t relayCommandLen=0;
static bool pcfWrite(uint8_t data){
// P2/P3 only reserved until motor hardware and independent shutdown have been verified.
data |= MIXER_OPEN_MASK | MIXER_CLOSE_MASK;
Wire.beginTransmission(HEATCONTROL_PCF8574_ADDRESS);
Wire.write(data);
uint8_t error=Wire.endTransmission();
if(error){pcfErrors++;
  pcfPresent=false;
  pcfOutputHealthy=false;
  return false;
  }
pcfPresent=true;
  pcfOutputHealthy=true;
  pcfLastWritten=data;
  pcfLastWrite=millis();
  pcfSuccess++;
return true;
}
static void relayTestStop(const char *reason){
  if(relayTestActive){
relayTestActive=false;
    relayTestPin=255;
    relayTestUntil=0;
eventLog("RELAIS",String("Test beendet: ")+reason);
  }
pcfRequested=PCF_OFF;
if(pcfPresent)pcfWrite(PCF_OFF);
}
static bool relayTestStart(uint8_t pin){
if(pin>1 || !pcfPresent || !pcfOutputHealthy || relayOtaInProgress)return false;
relayBenchStop("Einzeltest");
relayTestStop("Neuer Test");
relayTestPin=pin;
relayTestUntil=millis()+2000;
relayTestActive=true;
uint8_t value=(uint8_t)(PCF_OFF & ~(1u<<pin));
pcfRequested=value;
  if(!pcfWrite(value)){
relayTestActive=false;
    relayTestPin=255;
    relayTestUntil=0;
eventLog("FEHLER","PCF8574: Testausgang konnte nicht gesetzt werden");
return false;
  }
eventLog("RELAIS",String("Niedervolt-Test P")+String(pin)+" gestartet (max. 2 s)");
return true;
}
static void relayOff(){
relayBenchStop("Not-Aus / OTA");
  // Ein Schreibversuch ist nur sinnvoll, wenn das Modul zuvor erkannt wurde.
relayTestStop("Relais AUS");
}
static void relayInit(){
  // Aufruf NACH initDisplay() und adsInitBus(). PCF kann noch nicht angesteckt sein.
Serial.printf("PCF8574: Suche auf I2C 0x%02X (ADS1115: 0x48)\n",HEATCONTROL_PCF8574_ADDRESS);
pcfLastProbe=millis();
Wire.beginTransmission(HEATCONTROL_PCF8574_ADDRESS);
if(Wire.endTransmission()!=0){Serial.println("PCF8574: noch nicht angeschlossen; Touch/ADS bleiben aktiv");
  return;
  }
pcfPresent=true;
  if(pcfWrite(PCF_OFF)){
relayBenchAuto=true;
eventLog("RELAIS","Niedervolt-Pruefstand: Ausgaenge nach Initialisierung dauerhaft freigegeben");
Serial.println("PCF8574: erkannt; Pruefstand-Ausgaenge automatisch freigegeben (aktuell AUS)");
  }
}
static void relayUpdate(){
if(inputMode==0){
  if(relayTestActive)relayTestStop("Software-Simulation");
  if(relayBenchAuto)relayBenchStop("Software-Simulation");
  if(pcfPresent && pcfLastWritten!=PCF_OFF)pcfWrite(PCF_OFF);
  return;
}
const uint32_t now=millis();
  if(relayBenchAuto && (relayOtaInProgress || !pcfPresent || !pcfOutputHealthy)){
relayBenchStop("I2C / OTA");
  }
  if(relayTestActive){
    if(relayOtaInProgress || (int32_t)(now-relayTestUntil)>=0 || !pcfPresent){
relayTestStop("Zeit abgelaufen / OTA / I2C-Verlust");
}else return;
  }
  if(!pcfPresent){
relayBenchStop("PCF8574 nicht erreichbar");
if(now-pcfLastProbe<5000)return;
pcfLastProbe=now;
Wire.beginTransmission(HEATCONTROL_PCF8574_ADDRESS);
if(Wire.endTransmission()!=0)return;
pcfPresent=true;
if(!pcfWrite(PCF_OFF))return;
relayBenchAuto=true;
eventLog("RELAIS","Niedervolt-Pruefstand: Ausgaenge nach I2C-Wiedererkennung freigegeben");
Serial.println("PCF8574: nachtraeglich erkannt, Pruefstand-Ausgaenge freigegeben");
  }
uint8_t wanted=PCF_OFF;
  if(relayBenchAuto && !relayOtaInProgress && simulationRunning && (automatic || manualMode) && pcfOutputHealthy && inputMode==1 && sensor[0].valid && sensor[2].valid && isfinite(boilerTemp) && boilerTemp<75.0f && (inputMode==0 || (isfinite(rawTemperature[2]) && rawTemperature[2]<75.0f))){
if(burnerDemand && (!manualMode || (!sensorFaultLatched && manualBurner)))wanted &= (uint8_t)~0x01;
if(pumpDemand)wanted &= (uint8_t)~0x02;
  }
pcfRequested=wanted;
  if(wanted!=pcfLastWritten || now-pcfLastWrite>=1000){
const uint8_t previous=pcfLastWritten;
    if(!pcfWrite(wanted)){
relayBenchStop("I2C-Schreibfehler");
Serial.println("PCF8574: I2C-Fehler, Ausgangszustand unbekannt!");
eventLog("FEHLER","PCF8574 I2C-Schreibfehler: Ausgangszustand unbekannt");
    }else if((previous^wanted)&0x03){
eventLog("RELAIS",String("P0=")+((wanted&1)?"AUS":"EIN")+", P1="+((wanted&2)?"AUS":"EIN")+" (Niedervolt-Pruefstand)");
    }
  }
}
static bool relayBenchStart(){
if(!pcfPresent || !pcfOutputHealthy || relayOtaInProgress || !simulationRunning || !automatic || relayTestActive)return false;
relayBenchAuto=true;
eventLog("RELAIS","Relaisfreigabe für Niedervolt-Test aktiviert (bis AUS/Neustart/Fehler)");
relayUpdate();
return true;
}
static String relayDiagnosticJson(){
  return String("{\"version\":\"" HEATCONTROL_VERSION "\",\"type\":\"PCF8574\",\"address\":\"")+String(HEATCONTROL_PCF8574_ADDRESS,HEX)+
    "\",\"present\":"+(pcfPresent?"true":"false")+
    ",\"initialized\":"+(pcfOutputHealthy?"true":"false")+
    ",\"outputsEnabled\":"+(relayBenchAuto?"true":"false")+
    ",\"benchAuto\":"+(relayBenchAuto?"true":"false")+
    ",\"benchRemainingSeconds\":"+String(relayBenchAuto?-1:0)+
    ",\"testActive\":"+(relayTestActive?"true":"false")+
    ",\"testPin\":"+String(relayTestActive?relayTestPin:-1)+
    ",\"testRemainingMs\":"+String(relayTestActive?(uint32_t)max(0L,(long)(relayTestUntil-millis())):0)+
    ",\"burnerDemand\":"+(burnerDemand?"true":"false")+
    ",\"pumpDemand\":"+(pumpDemand?"true":"false")+
    ",\"burnerRelay\":"+((pcfOutputHealthy && !(pcfLastWritten&0x01))?"true":"false")+
    ",\"pumpRelay\":"+((pcfOutputHealthy && !(pcfLastWritten&0x02))?"true":"false")+
    ",\"lastWritten\":"+String(pcfLastWritten)+
    ",\"errors\":"+String(pcfErrors)+
",\"success\":"+String(pcfSuccess)+"}";
}
static void relaySerial(){
  while(Serial.available()){
char c=(char)Serial.read();
    if(c=='\r'||c=='\n'){
if(!relayCommandLen)continue;
relayCommand[relayCommandLen]=0;
String cmd(relayCommand);
      cmd.trim();
      cmd.toUpperCase();
      relayCommandLen=0;
if(cmd=="RELAY STATUS")Serial.println(relayDiagnosticJson());
else if(cmd=="RELAY OFF"){relayOff();
      Serial.println("PCF8574: AUS angefordert; Automatik ggf. im naechsten Zyklus aktiv");
      }
else Serial.println("Befehle: RELAY STATUS, RELAY OFF");
}else if(relayCommandLen<sizeof(relayCommand)-1)relayCommand[relayCommandLen++]=c;
else relayCommandLen=0;
  }
}
void setup(){
Serial.begin(115200);
 delay(300);
 Serial.println("HeatControl v" HEATCONTROL_VERSION " | Build " HEATCONTROL_BUILD_NUMBER " | Git " HEATCONTROL_GIT_SHA " – SIMULATION / RELAIS-PRUEFSTAND");
prefs.begin("heatcontrol",false);
extensions=ExtensionConfig::fromStored(prefs.getUChar("extFlags",0));
mixer.deadband=constrain(prefs.getFloat("mixBand",1.f),0.5f,5.f);
mixer.maxTarget=constrain(prefs.getFloat("mixMax",55.f),25.f,70.f);
mixer.pulseMs=constrain((int)prefs.getUInt("mixPulse",2000),500,5000);
mixer.pauseMs=constrain((int)prefs.getUInt("mixPause",10000),5000,60000);
roomSource.begin(prefs);
for(int i=0;i<5;i++)tempFilterSeconds[i]=(uint16_t)constrain((int)prefs.getUInt((String("flt")+i).c_str(),i==0?300:(i==1?120:20)),0,i==0?1800:(i==1?900:120));
 burnerStarts=prefs.getUInt("burnStarts",0);
 burnerSeconds=prefs.getUInt("burnSecs",0);
 pumpSeconds=prefs.getUInt("pumpSecs",0);
 simulationSeconds=prefs.getUInt("simSecs",0);
tankLevelKnown=prefs.getBool("tankKnown",false);
tankLiters=constrain(prefs.getFloat("tankLiters",0),0.0f,TANK_CAPACITY_L);
tankLastDeliveryL=prefs.getFloat("tankLast",0);
tankDeliveryCount=prefs.getUInt("tankCount",0);
tankEstimatedConsumed=max(0.0f,prefs.getFloat("tankUsed",0.0f));
oilLitersPerHour=constrain(prefs.getFloat("oilRate",2.0f),0.1f,20.f);
lcdBrightness=(uint8_t)constrain((int)prefs.getUChar("lcdBright",80),10,100);
lcdTimeoutSec=(uint16_t)constrain((int)prefs.getUInt("lcdTimeout",120),0,3600);
historyInit();
eventLoadFromFlash();
eventLog("SYSTEM","Neustart; PCF8574 wird initialisiert (Niedervolt-Test)");
initProgram();
 inputMode=prefs.getUChar("inputMode",1)==0?0:1;
 virtualOutside=prefs.getFloat("simOutside",10.f);
 virtualRoom=prefs.getFloat("simRoom",21.f);
 virtualBoiler=prefs.getFloat("simBoiler",45.f);
 if(inputMode==0)simulationRunning=false; // Kein automatischer Start im Simulationsmodus
setenv("TZ",tzRule,1);
 tzset();
slope=constrain(prefs.getFloat("slope",1.2f),0.2f,3.f);
 curveLevel=constrain(prefs.getFloat("curveLevel",0.0f),-15.0f,15.0f);
 targetRoom=prefs.getFloat("roomset",21);
 hysteresis=constrain(prefs.getFloat("hyst",5.f),2.f,15.f);
 minBurnerOnSeconds=constrain((int)prefs.getUInt("minOn",30),0,600);
 minBurnerOffSeconds=constrain((int)prefs.getUInt("minOff",20),0,600);
 pumpMode=constrain((int)prefs.getUChar("pumpMode",0),0,2);
 pumpOverrunSeconds=constrain((int)prefs.getUInt("pumpRun",180),0,1800);
 summerCutoffC=constrain(prefs.getFloat("pumpSummer",18.f),10.f,30.f);
 frostThresholdC=constrain(prefs.getFloat("pumpFrost",3.f),-10.f,10.f);
WiFi.mode(WIFI_AP_STA);
 WiFi.softAP("HeatControl-Test");
String ssid=prefs.getString("ssid","");
 if(ssid.length()){
WiFi.begin(ssid.c_str(),prefs.getString("wifiPass","").c_str());
configTzTime(tzRule,"pool.ntp.org","time.google.com");
 }
Serial.print("Test-WLAN HeatControl-Test, Browser: http://");
 Serial.println(WiFi.softAPIP());
server.on("/api/sensor-filter",HTTP_GET,[]{
 server.send(200,"application/json",String("{\"outside\":")+tempFilterSeconds[0]+",\"room\":"+tempFilterSeconds[1]+",\"boiler\":"+tempFilterSeconds[2]+",\"flow\":"+tempFilterSeconds[3]+",\"return\":"+tempFilterSeconds[4]+"}");
});
server.on("/api/sensor-filter",HTTP_POST,[]{
 const char* keys[]={"outside","room","boiler","flow","return"};
 const int maximum[]={1800,900,120,120,120};
 uint16_t next[5];
 for(int i=0;i<5;i++){
  if(i>=3&&!server.hasArg(keys[i])){next[i]=tempFilterSeconds[i];continue;}
  if(!server.hasArg(keys[i])){server.send(400,"text/plain","Einstellung fehlt");return;}
  String value=server.arg(keys[i]);
  if(!value.length()){server.send(400,"text/plain","Wert fehlt");return;}
  for(size_t j=0;j<value.length();j++)if(!isdigit((unsigned char)value[j])){server.send(400,"text/plain","Ungueltige Zahl");return;}
  int v=value.toInt();
  if(v<0||v>maximum[i]){server.send(400,"text/plain","Zeit ausserhalb Bereich");return;}
  next[i]=(uint16_t)v;
 }
 for(int i=0;i<5;i++){tempFilterSeconds[i]=next[i];clearTempFilter(i);prefs.putUInt((String("flt")+i).c_str(),next[i]);}
 server.send(200,"application/json","{\"saved\":true}");
});
server.on("/api/display",HTTP_GET,[]{
 server.sendHeader("Cache-Control","no-store");
 server.send(200,"application/json",String("{\"brightness\":")+String(lcdBrightness)+",\"timeout\":"+String(lcdTimeoutSec)+",\"sleeping\":"+(lcdSleeping?"true":"false")+"}");
});
server.on("/api/display",HTTP_POST,[]{
 if(!server.hasArg("brightness") || !server.hasArg("timeout")){server.send(400,"text/plain","Helligkeit und Zeit fehlen");return;}
 const int bright=server.arg("brightness").toInt(),timeout=server.arg("timeout").toInt();
 if(bright<10||bright>100||timeout<0||timeout>3600){server.send(400,"text/plain","Ungueltige Display-Einstellung");return;}
 lcdBrightness=(uint8_t)bright;lcdTimeoutSec=(uint16_t)timeout;
 prefs.putUChar("lcdBright",lcdBrightness);prefs.putUInt("lcdTimeout",lcdTimeoutSec);
 lcdWake();lcdApplyBrightness();
 server.send(200,"application/json",String("{\"brightness\":")+String(lcdBrightness)+",\"timeout\":"+String(lcdTimeoutSec)+"}");
});
server.on("/",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html; charset=utf-8",PAGE);});
server.on("/api/slope-points.csv",HTTP_GET,[]{
 if(!historyFS || !LittleFS.exists(SLOPE_POINTS_FILE)){server.send(404,"text/plain","Noch keine Optimierungs-Messpunkte");return;}
 File f=LittleFS.open(SLOPE_POINTS_FILE,"r");
 server.sendHeader("Content-Disposition","attachment; filename=heatcontrol-slope-points.csv");
 server.streamFile(f,"text/csv; charset=utf-8");f.close();
});
server.on("/api/slope-points/analysis",HTTP_GET,[]{
 // Gemeinsame Sicht auf Historie und Langzeitpunkte. Keine doppelte Gewichtung:
 // Historie nur als Kontext; Zieltemperatur ist dort nicht historisch gespeichert.
 uint32_t historySamples=0, historyFirst=0,historyLast=0;
 double historyRoom=0,historyOutside=0,historyBoiler=0;
 for(size_t i=0;i<historyCount;i++){
  HistorySample h=historyAt(i);
  if(h.epoch<1700000000UL || !(h.flags&4))continue;
  float a=h.outside10/10.0f,r=h.room10/10.0f,k=h.boiler10/10.0f;
  if(a< -40||a>60||r<0||r>45||k<0||k>110)continue;
  if(!historyFirst||h.epoch<historyFirst)historyFirst=h.epoch;
  if(h.epoch>historyLast)historyLast=h.epoch;
  historySamples++;historyRoom+=r;historyOutside+=a;historyBoiler+=k;
 }
 uint32_t observations=0,count=0,first=0,last=0,bins=0;
 double errorSum=0,stableErrorSum=0;
 float minError=100,maxError=-100;
 uint32_t dayBuckets[32]={};
 if(historyFS){
  File f=LittleFS.open(SLOPE_POINTS_FILE,"r");
  if(f){
   while(f.available()){
    String line=f.readStringUntil('\n');
    unsigned long ts=0;char mode[16]={};
    float outside=0,room=0,target=0,boiler=0,setpoint=0,storedSlope=0,offset=0;
    if(sscanf(line.c_str(),"%lu;%15[^;];%f;%f;%f;%f;%f;%f;%f",
      &ts,mode,&outside,&room,&target,&boiler,&setpoint,&storedSlope,&offset)!=9)continue;
    if(ts<1700000000UL||!isfinite(outside)||!isfinite(room)||!isfinite(target)||
       !isfinite(boiler)||!isfinite(setpoint)||outside< -40||outside>60||
       room<0||room>45||target<10||target>35||boiler<0||boiler>110)continue;
    if(strcmp(mode,"PASSIV_BEOB")!=0 && strcmp(mode,"PASSIV_STABIL")!=0 &&
       strcmp(mode,"PASSIV")!=0)continue;
    float err=target-room;
    observations++;errorSum+=err;
    if(err<minError)minError=err;if(err>maxError)maxError=err;
    if(!first||ts<first)first=ts;if(ts>last)last=ts;
    int bucket=constrain((int)floorf((outside+30.0f)/3.0f),0,31);
    bins|=(1UL<<bucket);
    // Stabile Punkte bleiben separat erkennbar. Alte PASSIV-Punkte
    // ohne zeitliche Stabilitaetspruefung nicht nachtraeglich qualifizieren.
    if(strcmp(mode,"PASSIV_STABIL")==0 && fabsf(err)<=0.5f){
     count++;stableErrorSum+=err;
    }
   }
   f.close();
  }
 }
 uint32_t days=last>=first?(last/86400UL-first/86400UL+1):0;
 int ranges=__builtin_popcount(bins);
 // 12 Beobachtungen, 3 Temperaturbereiche, mindestens 3 Tage.
 // Noch keine mathematisch belastbare neue Steilheit: keine Rueckkopplung
 // der konfigurierten Steilheit als angeblich gemessene Empfehlung.
 bool enough=observations>=12 && ranges>=3 && days>=3;
 float avgError=observations?(float)(errorSum/observations):NAN;
 String tendency="Noch zu wenig Langzeitdaten";
 if(enough){
  if(avgError>0.3f)tendency="Raum im Mittel zu kalt; Heizkurve pruefen";
  else if(avgError< -0.3f)tendency="Raum im Mittel zu warm; Heizkurve pruefen";
  else tendency="Raumtemperatur im Mittel nahe Soll";
 }
 server.sendHeader("Cache-Control","no-store");
 server.send(200,"application/json",String("{\"count\":")+String(count)+
   ",\"observations\":"+String(observations)+
   ",\"historySamples\":"+String(historySamples)+
   ",\"historyFirst\":"+String(historyFirst)+",\"historyLast\":"+String(historyLast)+
   ",\"historyAverageRoom\":"+(historySamples?String(historyRoom/historySamples,2):String("null"))+
   ",\"historyAverageOutside\":"+(historySamples?String(historyOutside/historySamples,2):String("null"))+
   ",\"historyAverageBoiler\":"+(historySamples?String(historyBoiler/historySamples,2):String("null"))+
   ",\"averageRoomError\":"+(observations?String(avgError,2):String("null"))+
   ",\"ranges\":"+String(ranges)+",\"days\":"+String(days)+
   ",\"first\":"+String(first)+",\"last\":"+String(last)+
   ",\"median\":null,\"valid\":"+(enough?"true":"false")+
   ",\"recommendationReady\":false,\"tendency\":\""+tendency+"\"}");
});
server.on("/api/slope-points/status",HTTP_GET,[]{
 size_t bytes=0;
 if(historyFS){File f=LittleFS.open(SLOPE_POINTS_FILE,"r");if(f){bytes=f.size();f.close();}}
 server.send(200,"application/json",String("{\"storage\":\"")+(historyFS?"LittleFS":"RAM")+
 "\",\"bytes\":"+String(bytes)+",\"newPoints\":"+String(slopePointsSaved)+
 ",\"writeErrors\":"+String(slopePointsErrors)+
 ",\"passiveReason\":\""+slopePassiveReason+"\"}");
});
server.on("/api/slope-test",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",slopeTestJson());});
server.on("/api/slope-test",HTTP_POST,[]{
 String cmd=server.arg("cmd");
 if(cmd=="stop"){slopeTestStop("Manuell beendet");server.send(200,"application/json",slopeTestJson());return;}
 if(cmd!="start"){server.send(400,"text/plain","cmd=start oder stop");return;}
 if(inputMode!=1||manualMode||!automatic||!simulationRunning||!clockValid||
    !isfinite(roomTemp)||!isfinite(outsideTemp)||!isfinite(boilerTemp)||
    !sensor[0].valid||!sensor[2].valid||boilerTemp>=70.0f||
    (roomSource.source==RoomSource::WLAN&&!roomSource.available())){
   server.send(409,"text/plain","Ermittlung gesperrt: Sensoren, Uhr oder Regelung pruefen");return;
 }
 slopeTestActive=true;slopeTestOffset=0;slopeTestSteps=0;
 slopeTestStartedMs=millis();slopeTestLastStepMs=millis();
 slopeTestStartRoom=roomTemp;slopeTestStartOutside=outsideTemp;
 slopeTestStopReason="Messung laeuft";
 slopePointSave("START");
 eventLog("STEILHEIT","Gefuehrte Ermittlung gestartet; kein automatisches Speichern");
 server.send(200,"application/json",slopeTestJson());
});
server.on("/api/room-source",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",roomSource.json());});
server.on("/api/room-source",HTTP_POST,[]{
  if(!server.hasArg("source") || !server.hasArg("ip")) {server.send(400,"text/plain","source und ip erforderlich");return;}
  int nextSource=server.arg("source")=="wlan"?1:server.arg("source")=="ntc"?0:-1;
  if(!roomSource.configure(nextSource,server.arg("ip"))) {server.send(400,"text/plain","Ungueltige Quelle oder IP");return;}
  applyPotiTemperatures();
  eventLog("RAUMQUELLE",String(nextSource?"WLAN ":"NTC ")+roomSource.ip);
  server.send(200,"application/json",roomSource.json());
});
server.on("/raumquelle",HTTP_GET,[]{
  String page=R"HTML(<!doctype html><html lang="de"><meta name="viewport" content="width=device-width,initial-scale=1"><meta charset="utf-8"><title>HeatControl Raumtemperatur</title><style>body{font:16px system-ui;max-width:520px;margin:30px auto;padding:16px;background:#f4f6f8;color:#172133}main{background:white;padding:24px;border-radius:12px}input,select,button{font:inherit;padding:10px;margin:8px 0;width:100%;box-sizing:border-box}</style><main><h2>Raumtemperaturquelle</h2><form action="/api/room-source" method="post"><label>Quelle</label><select name="source"><option value="ntc" SELECT_NTC>Raum-NTC (ADS1115 A1)</option><option value="wlan" SELECT_WLAN>WLAN-Thermometer</option></select><label>IP-Adresse WLAN-Thermometer</label><input name="ip" required value="IP_VALUE"><button>Speichern</button></form><p>WLAN-Ausfall: Raumwert ungueltig, keine automatische Umschaltung auf NTC.</p><p><a href="/">Zurueck zur Uebersicht</a></p></main></html>)HTML";
  page.replace("SELECT_NTC",roomSource.source==RoomSource::NTC?"selected":"");
  page.replace("SELECT_WLAN",roomSource.source==RoomSource::WLAN?"selected":"");
  page.replace("IP_VALUE",roomSource.ip);
  server.send(200,"text/html; charset=utf-8",page);
});
server.on("/api/extensions",HTTP_GET,[]{
 server.sendHeader("Cache-Control","no-store");
 server.send(200,"application/json",extensionJson());
});
server.on("/api/extensions",HTTP_POST,[]{
 const bool hasSensors=server.hasArg("sensors"),hasMixer=server.hasArg("mixer");
 if(!hasSensors&&!hasMixer){server.send(400,"text/plain","Erweiterung fehlt");return;}
 ExtensionConfig next=extensions;
 for(const char* key:{"sensors","mixer"}){
  if(server.hasArg(key)&&server.arg(key)!="0"&&server.arg(key)!="1"){
   server.send(400,"text/plain","Nur 0 oder 1 zulaessig");return;
  }
 }
 if(hasSensors)next.setSensors(server.arg("sensors")=="1");
 if(hasMixer&&!next.setMixer(server.arg("mixer")=="1")){
  server.send(409,"text/plain","Zuerst Zusatzsensoren aktivieren");return;
 }
 if(!applyExtensions(next)){server.send(500,"text/plain","Konfiguration konnte nicht gespeichert werden");return;}
 refreshDisplay();
 server.sendHeader("Cache-Control","no-store");
 server.send(200,"application/json",extensionJson());
});
server.on("/api/mixer",HTTP_GET,[]{server.send(200,"application/json",mixerJson());});
server.on("/api/mixer",HTTP_POST,[]{
 String cmd=server.arg("cmd");const uint32_t now=millis();
 if(!extensions.mixer()&&cmd!="off"&&cmd!="stop"){server.send(409,"text/plain","Mischer-Vorschau im System deaktiviert");return;}
 if(cmd=="off")mixerStop();
 else if(cmd=="auto")mixer.setMode(MixerPreview::Mode::Auto,now);
 else if(cmd=="manual")mixer.setMode(MixerPreview::Mode::Manual,now);
 else if(cmd=="stop")mixer.stop(now);
 else if(cmd=="open"||cmd=="close"){
  if(!mixer.manual(cmd=="open"?MixerDirection::Open:MixerDirection::Close,now,mixerValid())){
   server.send(409,"text/plain","Vorschau nicht bereit: Betriebsart, Sensoren, Pumpe oder Wartezeit");return;
  }
 }else if(cmd=="settings"){
  const char* keys[]={"deadband","maxTarget","pulseMs","pauseMs"};
  float vals[4];const float lo[]={0.5f,25.f,500.f,5000.f},hi[]={5.f,70.f,5000.f,60000.f};
  for(int i=0;i<4;i++){String v=server.arg(keys[i]);char* end=nullptr;vals[i]=strtof(v.c_str(),&end);
   if(!v.length()||*end||!isfinite(vals[i])||vals[i]<lo[i]||vals[i]>hi[i]){
    server.send(400,"text/plain","Ungueltige Mischervorschau-Einstellung");return;
   }}
  mixer.stop(now);mixer.deadband=vals[0];mixer.maxTarget=vals[1];mixer.pulseMs=(uint32_t)vals[2];mixer.pauseMs=(uint32_t)vals[3];saveMixer();
 }else{server.send(400,"text/plain","Unbekannter Befehl");return;}
 server.send(200,"application/json",mixerJson());
});
server.on("/api/sensors",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",sensorJson());});
server.on("/api/health",HTTP_GET,[]{
 server.sendHeader("Cache-Control","no-store");
 String out=String("{\"version\":\"" HEATCONTROL_VERSION "\",\"git\":\"" HEATCONTROL_GIT_SHA "\",\"heapFree\":")+ESP.getFreeHeap()+",\"heapMin\":"+ESP.getMinFreeHeap()+",\"psramFree\":"+ESP.getFreePsram()+",\"lcdReady\":"+(lcdReady?"true":"false")+",\"page\":"+activeTab+"}";
 server.send(200,"application/json",out);
});
server.on("/api/status",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",json());});
server.on("/api/optimization",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",optimizationJson());});
server.on("/api/events",HTTP_GET,[]{eventSendJson();});
server.on("/api/events.csv",HTTP_GET,[]{eventSendCsv();});
 server.on("/api/events/reset",HTTP_POST,[]{
   if(historyFS){
     if(LittleFS.exists("/events.csv") && !LittleFS.remove("/events.csv")){server.send(500,"text/plain","Ereignisdatei konnte nicht geloescht werden");return;}
     if(LittleFS.exists("/events-old.csv") && !LittleFS.remove("/events-old.csv")){server.send(500,"text/plain","Alte Ereignisdatei konnte nicht geloescht werden");return;}
   }
   eventHead=0;eventCount=0;eventFileErrors=0;
   server.send(200,"application/json","{\"ok\":true}");
 });
 server.on("/api/history/reset",HTTP_POST,[]{
   if(historyFS){
     if(LittleFS.exists(HISTORY_FILE) && !LittleFS.remove(HISTORY_FILE)){server.send(500,"text/plain","Statistikdatei konnte nicht geloescht werden");return;}
     if(LittleFS.exists("/history.tmp") && !LittleFS.remove("/history.tmp")){server.send(500,"text/plain","Statistik-Zwischendatei konnte nicht geloescht werden");return;}
   }
   if(historyFS){
     File root=LittleFS.open("/");
     if(root){
       File f=root.openNextFile();
       while(f){
         String name=f.name();if(!name.startsWith("/"))name="/"+name;
         f.close();
         if((name.startsWith("/annual-")||name.startsWith("/annual2-"))&&name.endsWith(".bin")&&!LittleFS.remove(name.c_str())){
           root.close();server.send(500,"text/plain","Jahresstatistik konnte nicht geloescht werden");return;
         }
         f=root.openNextFile();
       }
       root.close();
     }
   }
   annualLast=0;annualErrors=0;annualScanned=false;
   historyHead=0;historyCount=0;historyWrites=0;historyWriteErrors=0;
   burnerStarts=0;burnerSeconds=0;pumpSeconds=0;simulationSeconds=0;
   prefs.putUInt("burnStarts",0);prefs.putUInt("burnSecs",0);
   prefs.putUInt("pumpSecs",0);prefs.putUInt("simSecs",0);
   lastHistoryMs=millis();
   server.send(200,"application/json","{\"ok\":true}");
 });
// Explicit, one-time initialization only. Never format during boot or OTA.
server.on("/api/storage/initialize",HTTP_POST,[]{
  if(historyFS){server.send(409,"application/json",R"({"ok":false,"error":"already_mounted"})");return;}
  if(!server.hasArg("confirm") || server.arg("confirm")!="INITIALIZE-LITTLEFS"){
    server.send(403,"application/json",R"({"ok":false,"error":"confirmation_required","confirm":"INITIALIZE-LITTLEFS"})");return;
  }
  const esp_partition_t* p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  if(!p || p->address!=0xC90000 || p->size!=0x360000){
    server.send(409,"application/json",R"({"ok":false,"error":"partition_layout_mismatch"})");return;
  }
  // Arduino LittleFS formats only on mount failure when explicitly requested here.
  bool mounted=LittleFS.begin(true);
  if(!mounted){server.send(500,"application/json",R"({"ok":false,"error":"initialization_failed"})");return;}
  historyFS=true;
  eventLog("STORAGE","LittleFS nach ausdruecklicher Bestaetigung initialisiert");
  server.send(200,"application/json",R"({"ok":true,"mounted":true,"note":"Previous RAM-only history was not imported"})");
});
// Exact CSV file export (not the filtered in-memory history API).
server.on("/api/storage/export",HTTP_GET,[]{
  if(!historyFS){server.send(503,"text/plain","LittleFS not mounted");return;}
  String name=server.arg("file");
  if(name!="history.csv" && name!="events.csv" && name!="events-old.csv" && name!="import-history.csv" && name!="import-events.csv"){
    server.send(400,"text/plain","invalid file");return;
  }
  String path="/"+name;
  File f=LittleFS.open(path,"r");
  if(!f){server.send(404,"text/plain","file not found");return;}
  server.sendHeader("Cache-Control","no-store");
  server.sendHeader("Content-Disposition","attachment; filename="+name);
  server.streamFile(f,"text/csv");f.close();
});
// Upload old CSVs into separate archive files, never overwrite live logs.
// Each request appends at most 1024 bytes; the offset must match the current size.
server.on("/api/storage/import-archive",HTTP_POST,[]{
  if(!historyFS){server.send(503,"text/plain","LittleFS not mounted");return;}
  String kind=server.arg("file");
  if(kind!="history" && kind!="events"){
    server.send(400,"text/plain","invalid file");return;
  }
  String raw=server.arg("offset");
  if(raw.isEmpty()||raw.length()>9){server.send(400,"text/plain","invalid offset");return;}
  for(size_t i=0;i<raw.length();i++)if(raw[i]<'0'||raw[i]>'9'){
    server.send(400,"text/plain","invalid offset");return;
  }
  String payload=server.arg("data");
  if(payload.isEmpty()||payload.length()>1024){server.send(413,"text/plain","invalid chunk size");return;}
  String path="/import-"+kind+".csv";
  File current=LittleFS.open(path,"r");
  size_t currentSize=current?current.size():0;
  if(current)current.close();
  if((size_t)strtoul(raw.c_str(),nullptr,10)!=currentSize){
    server.send(409,"text/plain",String("offset mismatch, expected ")+currentSize);return;
  }
  File f=LittleFS.open(path,"a");
  if(!f){server.send(500,"text/plain","archive open failed");return;}
  size_t written=f.write((const uint8_t*)payload.c_str(),payload.length());f.close();
  if(written!=payload.length()){server.send(500,"text/plain","archive write failed");return;}
  server.send(200,"application/json",String(R"({"ok":true,"bytes":)")+String(currentSize+written)+"}");
});
// Read-only archive preflight. Archive bytes are never modified.
server.on("/api/storage/restore-check",HTTP_GET,[]{
  if(!historyFS){server.send(503,"application/json",R"({"ok":false,"error":"littlefs_unmounted"})");return;}
  String out="{\"ok\":true,\"liveHistoryBytes\":";
  File live=LittleFS.open("/history.csv","r");out+=String(live?live.size():0);if(live)live.close();
  live=LittleFS.open("/events.csv","r");out+=",\"liveEventsBytes\":"+String(live?live.size():0);if(live)live.close();
  for(const char* kind: {"history","events"}){
    const bool isEvent=strcmp(kind,"events")==0;
    String path=String("/import-")+kind+".csv";
    File f=LittleFS.open(path,"r");
    uint32_t rows=0,invalid=0,nine=0,ten=0,eleven=0,undated=0;
    String firstRow="";
    if(f){while(f.available()){
      String line=f.readStringUntil('\n');line.trim();if(line.isEmpty())continue;
      if(firstRow.isEmpty())firstRow=line.substring(0,160);
      int fields=1;for(size_t i=0;i<line.length();i++)if(line[i]==(isEvent?';':','))fields++;
      if(isEvent ? fields!=4 : (fields!=9 && fields!=10 && fields!=11))invalid++;
      else {rows++;if(fields==9)nine++;if(fields==10)ten++;if(fields==11)eleven++;
        unsigned long ts=strtoul(line.c_str(),nullptr,10);if(ts<1577836800UL)undated++;
      }
      if((rows+invalid)%50==0)yield();
    }f.close();}
    out+=",\""+String(kind)+"\":{\"present\":"+String(LittleFS.exists(path)?"true":"false")+
      ",\"rows\":"+String(rows)+",\"invalid\":"+String(invalid)+
      ",\"nineColumns\":"+String(nine)+",\"tenColumns\":"+String(ten)+",\"elevenColumns\":"+String(eleven)+
      ",\"withoutTime\":"+String(undated)+"}";
  }
  out+=",\"liveMergeEnabled\":false,\"reason\":\"Archive schema needs verified mapping before merging\"}";
  server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",out);
});
// Read-only combined archive preview. No live file is ever replaced here.
server.on("/api/storage/recovery-preview",HTTP_GET,[]{
  if(!historyFS){server.send(503,"application/json",R"({"ok":false,"error":"littlefs_unmounted"})");return;}
  String out="{\"ok\":true,\"mode\":\"read_only\",\"files\":{";
  bool first=true;
  for(const char *name : {"history.csv","events.csv","import-history.csv","import-events.csv"}){
    if(!first)out+=",";
    first=false;
    File f=LittleFS.open(String("/")+name,"r");
    out+="\""+String(name)+"\":{\"exists\":"+String(f?"true":"false")+",\"bytes\":"+String(f?f.size():0)+"}";
    if(f)f.close();
  }
  out+="},\"activeFilesUnchanged\":true}";
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",out);
});
server.on("/api/storage/diagnostics",HTTP_GET,[]{
  // Read-only diagnostics. Never mount with auto-format or erase flash.
  const esp_partition_t* part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  String out="{\"mounted\":"+String(historyFS?"true":"false");
  out+=",\"partitionFound\":"+String(part?"true":"false");
  if(part){out+=",\"partitionAddress\":"+String(part->address)+",\"partitionSize\":"+String(part->size);}
  if(historyFS){
    out+=",\"totalBytes\":"+String(LittleFS.totalBytes())+",\"usedBytes\":"+String(LittleFS.usedBytes());
    for(const char* path : {"/history.csv","/events.csv","/events-old.csv"}){
      String key=String(path).substring(1);key.replace(".","_");key.replace("-","_");
      File f=LittleFS.open(path,"r");
      out+=",\""+key+"Exists\":"+String(f?"true":"false");
      if(f){out+=",\""+key+"Bytes\":"+String(f.size());f.close();}
    }
  }
  out+="}";
  server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",out);
});
// Read-only 1 KiB binary chunks for a full off-device filesystem backup.
// No filesystem mount, erase, write, or background scan is performed.
server.on("/api/storage/backup/info",HTTP_GET,[]{
  const esp_partition_t* p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  if(!p){server.send(404,"application/json",R"({"error":"partition_not_found"})");return;}
  String out=String(R"({"address":)")+String(p->address)+R"(,"size":)"+String(p->size)+R"(,"chunkSize":1024,"readOnly":true})";
  server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",out);
});
server.on("/api/storage/backup/chunk",HTTP_GET,[]{
  const esp_partition_t* p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  if(!p){server.send(404,"text/plain","partition not found");return;}
  String raw=server.arg("offset");
  if(!server.hasArg("offset") || raw.isEmpty()){
    server.send(400,"text/plain","missing offset");return;
  }
  for(size_t i=0;i<raw.length();i++)if(raw[i]<'0'||raw[i]>'9'){
    server.send(400,"text/plain","invalid offset");return;
  }
  uint32_t offset=(uint32_t)strtoul(raw.c_str(),nullptr,10);
  if(offset>=p->size || (offset%1024)!=0 || raw.length()>10){
    server.send(416,"text/plain","offset outside partition or unaligned");return;
  }
  uint8_t buf[1024];
  size_t n=(p->size-offset)<sizeof(buf)?(p->size-offset):sizeof(buf);
  if(esp_partition_read(p,offset,buf,n)!=ESP_OK){
    server.send(500,"text/plain","flash read failed");return;
  }
  server.sendHeader("Cache-Control","no-store");
  server.setContentLength(n);
  server.send(200,"application/octet-stream","");
  server.sendContent((const char*)buf,n);
});
server.on("/api/storage/flash-probe",HTTP_GET,[]{
  // Read-only flash inspection; never erase, write, format, or mount.
  const esp_partition_t* part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  if(!part){server.send(404,"application/json","{\"error\":\"partition_not_found\"}");return;}
  const uint32_t offsets[]={0,4096,part->size>=4096?part->size-4096:0};
  String out="{\"partitionAddress\":"+String(part->address)+",\"partitionSize\":"+String(part->size)+",\"samples\":[";
  for(size_t i=0;i<3;i++){
    if(i)out+=",";
    uint8_t data[64]={0};
    esp_err_t err=esp_partition_read(part,offsets[i],data,sizeof(data));
    out+="{\"offset\":"+String(offsets[i])+",\"readOk\":"+String(err==ESP_OK?"true":"false");
    if(err==ESP_OK){
      unsigned ff=0,zero=0;
      String hex;hex.reserve(128);
      static const char digits[]="0123456789ABCDEF";
      for(uint8_t b:data){if(b==0xFF)ff++;if(b==0)zero++;hex+=digits[b>>4];hex+=digits[b&15];}
      out+=",\"ffBytes\":"+String(ff)+",\"zeroBytes\":"+String(zero)+",\"hex64\":\""+hex+"\"";
    }
    out+="}";
  }
  out+="]}";
  server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",out);
});
server.on("/api/history/status",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",historyStatusJson());});
server.on("/api/history",HTTP_GET,[]{historySendJson();});
server.on("/api/history/annual",HTTP_GET,[]{annualSend();});
server.on("/api/history.csv",HTTP_GET,[]{historyCsv();});
 server.on("/api/oilrate",HTTP_POST,[]{
if(!server.hasArg("rate")){server.send(400,"text/plain","rate fehlt");
   return;
   }
float v=server.arg("rate").toFloat();
   if(!isfinite(v)||v<0.1f||v>20.f){server.send(400,"text/plain","Ungueltiger Durchsatz");
   return;
   }
oilLitersPerHour=v;
   prefs.putFloat("oilRate",v);
   server.send(200,"application/json",historyStatusJson());
});
server.on("/api/tank/history",HTTP_GET,[]{tankHistorySend(false);});
server.on("/api/tank/history.csv",HTTP_GET,[]{tankHistorySend(true);});
server.on("/api/tank",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",tankJson());});
 server.on("/api/tank",HTTP_POST,[]{
String action=server.arg("action"),value=server.arg("liters");
   value.trim();
if(!value.length()){server.send(400,"text/plain","Literwert fehlt");
   return;
   }
char *end=nullptr;
   float liters=strtof(value.c_str(),&end);
if(end==value.c_str() || *end!='\0' || !isfinite(liters)) {server.send(400,"text/plain","Ungueltiger Literwert");
   return;
   }
   if(action=="set"){
if(liters<0 || liters>TANK_CAPACITY_L){server.send(400,"text/plain","Bestand muss zwischen 0 und 4200 Litern liegen");
     return;
     }
float previous=tankLiters;
     bool wasKnown=tankLevelKnown;
     tankLiters=liters;
     tankLevelKnown=true;
     tankEstimatedConsumed=0.0f;
     eventLog("OELTANK",String(wasKnown?"Tankbestand korrigiert: ":"Anfangsbestand erfasst: ")+String(liters,1)+" L"+(wasKnown?String(" (vorher ")+String(previous,1)+" L)":String("")));
   }else if(action=="delivery"){
if(!tankLevelKnown){server.send(409,"text/plain","Bitte zuerst Anfangsbestand speichern");
     return;
     }
if(liters<=0 || liters>TANK_CAPACITY_L || tankLiters+liters>TANK_CAPACITY_L){server.send(400,"text/plain","Liefermenge ungueltig oder Tankkapazitaet ueberschritten");
     return;
     }
float previous=tankLiters;
     tankLiters+=liters;
     eventLog("OELLIEFERUNG",String("Heizoellieferung: +")+String(liters,1)+" L; Bestand "+String(previous,1)+" -> "+String(tankLiters,1)+" L");
     tankLastDeliveryL=liters;
     tankDeliveryCount++;
prefs.putFloat("tankLast",tankLastDeliveryL);
     prefs.putUInt("tankCount",tankDeliveryCount);
}else{server.send(400,"text/plain","Unbekannte Aktion");
   return;
   }
tankPersist();
   tankLog(action=="delivery"?"delivery":"set");
   prefs.putBool("tankKnown",tankLevelKnown);
server.send(200,"application/json",tankJson());
});
 server.on("/touch/calibrate",HTTP_GET,[]{
server.send(200,"text/html; charset=utf-8",R"HTML(<!doctype html><html lang="de"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Touch-Kalibrierung</title><body style="font:18px sans-serif;max-width:650px;margin:30px auto;padding:15px"><h2>HeatControl | Touch</h2><p>PCF8574-Relaisausgaenge sind am Niedervolt-Pruefstand automatisch freigegeben. Nach Start drei Fadenkreuze auf dem Display antippen. Jeder Punkt erfordert ein neues Antippen.</p><form action="/api/touch/start" method="post"><button style="padding:15px">Kalibrierung starten</button></form><p>Wenn die Bedienung schlechter wird:</p><form action="/api/touch/reset" method="post"><button style="padding:15px">Kalibrierung zuruecksetzen</button></form><p><a href="/">Zurueck zu HeatControl</a></p></body></html>)HTML");
});
server.on("/api/touch/start",HTTP_POST,[]{touchCalRequested=true;server.sendHeader("Location","/touch/calibrate");server.send(303,"text/plain","Kalibrierung gestartet");});
server.on("/api/touch/reset",HTTP_POST,[]{touchCalResetRequested=true;server.sendHeader("Location","/touch/calibrate");server.send(303,"text/plain","Kalibrierung zurueckgesetzt");});
server.on("/api/relay",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",relayDiagnosticJson());});
 server.on("/api/relay/test",HTTP_POST,[]{
   // Achtung: NUR Niedervolt-Testaufbau. Kein echter Brenner angeschlossen!
   if(!server.hasArg("pin") || (server.arg("pin")!="0" && server.arg("pin")!="1")){
server.send(400,"text/plain","pin=0 oder pin=1 erforderlich");
     return;
   }
   if(inputMode==0 || !relayTestStart((uint8_t)server.arg("pin").toInt())){
server.send(503,"text/plain","PCF8574 nicht bereit");
     return;
   }
server.send(200,"application/json",relayDiagnosticJson());
});
server.on("/api/relay/off",HTTP_POST,[]{relayBenchStop("Manuell AUS");relayTestStop("Manuell AUS");server.send(200,"application/json",relayDiagnosticJson());});
 server.on("/api/relay/bench/start",HTTP_POST,[]{
if(inputMode==0 || !relayBenchStart()){server.send(409,"text/plain","Nur bei aktiver Regelung, Automatikbetrieb und erkanntem PCF8574 möglich");
   return;
   }
server.send(200,"application/json",relayDiagnosticJson());
});
 server.on("/relay/test",HTTP_GET,[]{
server.send(200,"text/html; charset=utf-8",R"PAGE(<!doctype html><html lang="de"><meta name="viewport" content="width=device-width,initial-scale=1"><title>HeatControl Relaispruefstand</title><style>body{background:#142131;color:#f0f3f8;font:18px system-ui;max-width:720px;margin:35px auto;padding:16px}button{padding:15px;margin:6px;background:#284766;color:white;border:1px solid #7792aa;border-radius:8px}pre{white-space:pre-wrap;background:#24354b;padding:14px;border-radius:8px}</style><h2>HeatControl | PCF8574 Niedervolt-Pruefstand</h2><p>Nur fuer getrennten Niedervolt-Testaufbau. Keine Verbindung zur Heizung oder Netzspannung! Jeder Test dauert hoechstens zwei Sekunden. P0 und P1 schalten aktiv LOW.</p><button onclick="pulse(0)">P0 – 2 Sekunden</button><button onclick="pulse(1)">P1 – 2 Sekunden</button><button onclick="off()">Sofort AUS</button><p><button onclick="bench()">Pruefstand-Automatik dauerhaft EIN</button></p><p>Nur bei laufender Simulation und aktivierter Automatik. Nach jedem Neustart automatisch freigegeben; ohne Simulation bleiben P0/P1 AUS. Manuelles AUS bis zum naechsten Neustart.</p><pre id="diag">Lade...</pre><a style="color:#a9d5ff" href="/">Zurueck</a><script>async function post(url,body){try{const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});if(!r.ok)alert(await r.text());}catch(e){alert(e.message)}refresh()}async function pulse(n){await post('/api/relay/test','pin='+n)}async function off(){await post('/api/relay/off','')}async function bench(){await post('/api/relay/bench/start','')}async function refresh(){try{document.getElementById('diag').textContent=JSON.stringify(await(await fetch('/api/relay',{cache:'no-store'})).json(),null,2)}catch(e){document.getElementById('diag').textContent=e.message}}refresh();setInterval(refresh,600)</script></html>)PAGE");
});
 server.on("/api/inputmode",HTTP_POST,[]{
int mode=server.arg("mode").toInt();
if(mode!=0 && mode!=1){server.send(400,"text/plain","Unbekannte Betriebsart");
   return;
   }
inputMode=(uint8_t)mode;
   mixerStop();
   simulationRunning=false;
   mixerStop();
   setVirtualBurner(false);
prefs.putUChar("inputMode",inputMode);
server.send(200,"application/json",json());
});
 server.on("/api/pump",HTTP_POST,[]{
if(server.hasArg("pumpMode"))pumpMode=constrain(server.arg("pumpMode").toInt(),0,2);
if(server.hasArg("pumpOverrun"))pumpOverrunSeconds=constrain(server.arg("pumpOverrun").toInt(),0,1800);
if(server.hasArg("summerCutoff"))summerCutoffC=constrain(server.arg("summerCutoff").toFloat(),10.f,30.f);
if(server.hasArg("frostThreshold"))frostThresholdC=constrain(server.arg("frostThreshold").toFloat(),-10.f,10.f);
prefs.putUChar("pumpMode",pumpMode);
   prefs.putUInt("pumpRun",pumpOverrunSeconds);
prefs.putFloat("pumpSummer",summerCutoffC);
   prefs.putFloat("pumpFrost",frostThresholdC);
server.send(200,"application/json",json());
});
 server.on("/api/manual",HTTP_POST,[]{
String mode=server.arg("mode");
if(mode=="auto")setOperatingMode(false);
else if(mode=="manual")setOperatingMode(true);
else if(mode=="set" && manualMode){
 if(!setManualRequests(server.arg("burner")=="1",server.arg("pump")=="1")){server.send(409,"text/plain","Brenneranforderung gesperrt: Sensoren / Regelung pruefen");return;}
}
else {server.send(400,"text/plain","Ungueltiger manueller Befehl");return;}
eventLog("BETRIEB",String("Web: ")+(manualMode?"Manuelle Steuerung":"Automatik")+", Brenner "+(manualBurner?"EIN":"AUS")+", Pumpe "+(manualPump?"EIN":"AUS"));
server.send(200,"application/json",json());
});
server.on("/api/config",HTTP_POST,[]{
if(inputMode==0 && server.hasArg("outside")){virtualOutside=constrain(server.arg("outside").toFloat(),-30.f,45.f);prefs.putFloat("simOutside",virtualOutside);}
if(inputMode==0 && server.hasArg("room")){virtualRoom=constrain(server.arg("room").toFloat(),0.f,45.f);prefs.putFloat("simRoom",virtualRoom);}
if(inputMode==0 && server.hasArg("boiler")){virtualBoiler=constrain(server.arg("boiler").toFloat(),0.f,110.f);prefs.putFloat("simBoiler",virtualBoiler);}
applyPotiTemperatures();
if(server.hasArg("slope"))slope=constrain(server.arg("slope").toFloat(),0.2f,3.f);
if(server.hasArg("curveLevel"))curveLevel=constrain(server.arg("curveLevel").toFloat(),-15.0f,15.0f);
if(server.hasArg("hysteresis"))hysteresis=constrain(server.arg("hysteresis").toFloat(),2.f,15.f);
if(server.hasArg("minBurnerOn"))minBurnerOnSeconds=constrain(server.arg("minBurnerOn").toInt(),0,600);
if(server.hasArg("minBurnerOff"))minBurnerOffSeconds=constrain(server.arg("minBurnerOff").toInt(),0,600);
if(server.hasArg("targetRoom")){comfortRoom=constrain(server.arg("targetRoom").toFloat(),10.f,28.f);
   prefs.putFloat("comfort",comfortRoom);
   }
automatic=server.arg("automatic")=="1";manualMode=false;manualBurner=false;manualPump=false;
prefs.putFloat("slope",slope);
   prefs.putFloat("curveLevel",curveLevel);
   prefs.putFloat("hyst",hysteresis);
   prefs.putUInt("minOn",minBurnerOnSeconds);
   prefs.putUInt("minOff",minBurnerOffSeconds);
server.send(200,"application/json",json());
});
 server.on("/api/sim",HTTP_POST,[]{
 String cmd=server.arg("cmd");
 if(cmd!="pause"&&cmd!="stop"&&cmd!="start"){server.send(400,"text/plain","cmd=start oder stop erwartet");return;}
 String error=changeRegulation(cmd=="start");
 if(error.length()){server.send(409,"text/plain",error);return;}
 server.send(200,"application/json",json());
});
 server.on("/api/program",HTTP_GET,[]{server.send(200,"application/json",programJson());});
 server.on("/api/program",HTTP_POST,[]{
if(!server.hasArg("days")){server.send(400,"text/plain","days fehlt");
   return;
   }
   // Kompaktes JSON-Array: exakt 7 Tage x 3 Phasen x 4 Integer (alt: 3), keine externen Parser.
String raw=server.arg("days");
   int values[84],n=0;
   int pos=0;
   while(pos<(int)raw.length() && n<84){
     if(raw[pos]=='-' || isdigit((unsigned char)raw[pos])){
int next=pos+1;
       while(next<(int)raw.length()&&isdigit((unsigned char)raw[next]))next++;
values[n++]=raw.substring(pos,next).toInt();
       pos=next;
}else if(raw[pos]=='['||raw[pos]==']'||raw[pos]==','||isspace((unsigned char)raw[pos]))pos++;
else{server.send(400,"text/plain","ungueltiges JSON");
     return;
     }
   }
if(n!=63 && n!=84){server.send(400,"text/plain","erwartet 63 oder 84 Werte");
   return;
   }
Phase next[7][3];
   uint8_t nextTemps[7][3];
   int k=0;
   for(int d=0;d<7;d++)for(int i=0;i<3;i++){
int a=values[k++],b=values[k++],en=values[k++];
     if(a<0||a>1439||b<0||b>1440||(en&&a>=b)||(en!=0&&en!=1)){
server.send(400,"text/plain","ungueltige Phase");
       return;
     }
next[d][i]={(uint16_t)a,(uint16_t)b,en==1};
     int half=(n==84)?values[k++]:phaseTempHalf[d][i];
     if(half<20||half>56){server.send(400,"text/plain","Temperatur ausserhalb 10 bis 28 Grad");return;}
     nextTemps[d][i]=(uint8_t)half;
   }
memcpy(phases,next,sizeof(phases));
memcpy(phaseTempHalf,nextTemps,sizeof(phaseTempHalf));
scheduleEnabled=server.arg("enabled")=="1";
comfortRoom=constrain(server.arg("comfort").toFloat(),10.f,28.f);
reducedRoom=constrain(server.arg("reduced").toFloat(),10.f,28.f);
saveProgram();
   server.send(200,"application/json",programJson());
});
 server.on("/api/holiday",HTTP_POST,[]{
int64_t a=atoll(server.arg("start").c_str()),b=atoll(server.arg("end").c_str());
bool enabled=server.arg("enabled")=="1";
if(enabled && (a<1700000000LL||b<=a)){server.send(400,"text/plain","ungueltiger Zeitraum");
   return;
   }
holidayStart=a;
   holidayEnd=b;
   holidayEnabled=enabled;
holidayRoom=constrain(server.arg("temp").toFloat(),10.f,20.f);
saveProgram();
   server.send(200,"application/json",programJson());
});
 server.on("/api/wifi",HTTP_POST,[]{
String ssid=server.arg("ssid");
   if(ssid.length()>32){server.send(400,"text/plain","SSID zu lang");
   return;
   }
prefs.putString("ssid",ssid);
if(server.arg("password").length())prefs.putString("wifiPass",server.arg("password"));
server.send(200,"text/plain","gespeichert; bitte neu starten");
});
 server.on("/api/testclock",HTTP_POST,[]{
testClockEnabled=server.arg("enabled")=="1";
testWeekday=constrain(server.arg("day").toInt(),0,6);
testMinute=constrain(server.arg("minute").toInt(),0,1439);
server.send(200,"application/json",programJson());
});
server.begin();
Serial.printf("BOOT: HTTP gestartet | heap frei %lu\n",(unsigned long)ESP.getFreeHeap());
maintainOTA();
initDisplay();
refreshDisplay();
Serial.println("DISPLAY: setup complete");
adsInitBus();
 // Wichtig: Display vor I2C-Sensorinitialisierung
pollSensors();
 pollCircuitSensors();
 applyPotiTemperatures();
relayInit();
Serial.printf("BOOT: Hauptschleife bereit | heap frei %lu\n",(unsigned long)ESP.getFreeHeap());
 // PCF8574 erst NACH Display und ADS1115 am gemeinsamen I2C-Bus suchen
}
void loop(){
static uint32_t loopLastStart=0, loopMaxGapMs=0, loopSlowGaps=0, lastDiagEventMs=0;
const uint32_t loopStart=millis();
if(loopLastStart!=0){
  uint32_t gap=(uint32_t)(loopStart-loopLastStart);
  if(gap>loopMaxGapMs)loopMaxGapMs=gap;
  if(gap>=2000){
    loopSlowGaps++;
    if(lastDiagEventMs==0 || (uint32_t)(loopStart-lastDiagEventMs)>=60000){
      eventLog("DIAGNOSE",String("Hauptschleife Pause ")+gap+" ms; WLAN-Abfrage zuletzt "+roomSource.lastDurationMs+" ms, max "+roomSource.maxDurationMs+" ms");
      lastDiagEventMs=loopStart;
    }
  }
}
loopLastStart=loopStart;
// Abschnittsdiagnose: Dauer direkt um jeden Aufruf messen.
// Pro Schleifendurchlauf den langsamsten Abschnitt merken; erst am Ende protokollieren.
uint32_t diagSectionStart=0, diagWorstMs=0;
const char* diagWorstName="unbekannt";
auto diagBegin=[&](){diagSectionStart=millis();};
auto diagEnd=[&](const char* name){
  const uint32_t duration=(uint32_t)(millis()-diagSectionStart);
  if(duration>diagWorstMs){diagWorstMs=duration;diagWorstName=name;}
};
diagBegin();
relaySerial();
mixerTick();
relayUpdate();
diagEnd("Relais");
diagBegin();
server.handleClient();
const uint32_t webElapsedMs=(uint32_t)(millis()-diagSectionStart);
static uint32_t lastParseSeq=0, lastHandleSeq=0;
const uint32_t parseSeq=heatcontrolHttpParseSeq, handleSeq=heatcontrolHttpHandleSeq;
const uint32_t parseMs=(parseSeq!=lastParseSeq)?heatcontrolHttpParseMs:0;
const uint32_t handleMs=(handleSeq!=lastHandleSeq)?heatcontrolHttpHandleMs:0;
lastParseSeq=parseSeq;
lastHandleSeq=handleSeq;
const String webLastUri=String(heatcontrolHttpLastUri);
const int webLastMethod=(int)server.method();
diagEnd("Webserver");
diagBegin();
maintainOTA();
diagEnd("OTA");
diagBegin();
roomSource.poll();
diagEnd("WLAN-Raum");
if(millis()-lastSensorPoll>=1500){lastSensorPoll=millis();
 diagBegin();
 pollSensors();
 pollCircuitSensors();
 diagEnd("ADS1115");
 bool sensorValuesOk=applyPotiTemperatures();
 uint8_t faultMask=(!sensor[0].valid?1:0)|(!isfinite(roomTemp)?2:0)|(!sensor[2].valid?4:0);
 if(previousSensorFaultMask==255){
   eventLog("SENSOREN",faultMask==0?"Alle drei Sensoren gueltig":String("Startfehler: ")+((faultMask&1)?"A0 ":"")+((faultMask&2)?"A1 ":"")+((faultMask&4)?"A2":""));
 }else if(faultMask!=previousSensorFaultMask){
   const uint8_t failed=faultMask & ~previousSensorFaultMask;
   const uint8_t recovered=previousSensorFaultMask & ~faultMask;
   if(failed)eventLog("SENSORFEHLER",String("Ausfall: ")+((failed&1)?"A0 ":"")+((failed&2)?"A1 ":"")+((failed&4)?"A2":""));
   if(recovered)eventLog("SENSOREN",String("Wiederhergestellt: ")+((recovered&1)?"A0 ":"")+((recovered&2)?"A1 ":"")+((recovered&4)?"A2":""));
 }
 previousSensorFaultMask=faultMask;
 if(!sensorValuesOk){setVirtualBurner(false); manualBurner=false; manualPump=false; sensorFaultLatched=true; pumpDemand=false; relayUpdate();}
 }
static uint32_t prevTick=millis();
uint32_t now=millis();
lv_tick_inc(now-prevTick);
 prevTick=now;
diagBegin();
if(lcdReady){lv_timer_handler();lcdPageService();lcdIdleTick();}
diagEnd("LVGL");
diagBegin();
touchCalService();
diagEnd("Touch");
if(millis()-lastTick>=1000){lastTick=millis();
 diagBegin();
 evaluateProgram();
 diagEnd("Schaltprogramm");
 diagBegin();
 slopeTestTick();
 slopePointPassiveTick();
 diagEnd("Steilheit/LittleFS");
 float set=desiredBoiler();
bool previousDemand=burnerDemand;
   bool sensorsOk=inputMode==0 || (sensor[0].valid && sensor[2].valid && isfinite(outsideTemp) && isfinite(boilerTemp));
bool permitted=automatic && !manualMode && simulationRunning && (clockValid || (!scheduleEnabled && !holidayEnabled)) && sensorsOk && (inputMode==0 || (isfinite(rawTemperature[2]) && rawTemperature[2]<75.0f));
if(manualMode){
bool safe=simulationRunning && sensorsOk && isfinite(boilerTemp) && boilerTemp<75.0f && (inputMode==0 || (isfinite(rawTemperature[2]) && rawTemperature[2]<75.0f));
if(!safe){manualBurner=false; sensorFaultLatched=true;}
setVirtualBurner(safe && !sensorFaultLatched && manualBurner);
}else updateVirtualBurner(set,permitted);
   // Keine Temperatursimulation; Kesseltemperatur ausschliesslich ADS1115.
if(!permitted && !manualMode)setVirtualBurner(false);
if(manualMode){
bool safe=simulationRunning && sensorsOk && isfinite(boilerTemp) && boilerTemp<75.0f && (inputMode==0 || (isfinite(rawTemperature[2]) && rawTemperature[2]<75.0f));
pumpDemand=simulationRunning && (manualPump || (manualBurner && safe));
pumpHeatRequest=false;pumpFrostRequest=false;
}else updateVirtualPump(permitted);
relayUpdate();
   // Nur Zustandswechsel protokollieren, nicht jede Sekunde.
static bool logInit=false,prevPump=false,prevPermitted=false,prevSim=false;
if(!logInit){logInit=true;
   prevPump=pumpDemand;prevPermitted=permitted;prevSim=simulationRunning;
   eventLog("FREIGABE",permitted?"Automatik aktiv":"Automatik nicht freigegeben");
   eventLog("BRENNER",String("Startzustand ")+(burnerDemand?"EIN":"AUS"));
   eventLog("PUMPE",String("Startzustand ")+(pumpDemand?"EIN":"AUS"));
   }
if(prevSim!=simulationRunning){eventLog("SIMULATION",simulationRunning?"Regelung gestartet":"Regelung gestoppt");
   prevSim=simulationRunning;
   }
if(prevPermitted!=permitted){eventLog("FREIGABE",permitted?"Freigabe erteilt":"Freigabe entzogen: Betriebsart, Regelung, Uhrzeit und Sensoren prüfen");
   prevPermitted=permitted;
   }
if(previousDemand!=burnerDemand){eventLog("BRENNER",String("Anforderung ")+(burnerDemand?"EIN: Kessel unter Einschaltschwelle":"AUS: Sollgrenze erreicht oder Freigabe entzogen")+", Kessel="+String(boilerTemp,1)+", Soll="+String(set,1));
   }
if(prevPump!=pumpDemand){eventLog("PUMPE",String("Anforderung ")+(pumpDemand?"EIN":"AUS")+", Ursache="+pumpReason()+", Frost="+String(pumpFrostRequest?"ja":"nein")+", Nachlauf="+String(pumpOverrunRemaining())+"s");
   prevPump=pumpDemand;
   }
   if(simulationRunning){
simulationSeconds++;
if(burnerDemand){
 burnerSeconds++;
 if(tankLevelKnown){
  float consumed=oilLitersPerHour/3600.0f;
  tankLiters=max(0.0f,tankLiters-consumed);
  tankEstimatedConsumed+=consumed;
 }
}
if(pumpDemand)pumpSeconds++;
if(burnerDemand && !previousDemand)burnerStarts++;
   }
if(tankLevelKnown && (uint32_t)(millis()-tankLastSaveMs)>=300000UL)tankPersist();
if(lastHistoryMs==0 || (uint32_t)(millis()-lastHistoryMs)>=300000UL){lastHistoryMs=millis();
   historySample();
   tankLog("daily",true);
   }
if(lastCounterSaveMs==0 || (uint32_t)(millis()-lastCounterSaveMs)>=600000UL){lastCounterSaveMs=millis();
   prefs.putUInt("burnStarts",burnerStarts);
   prefs.putUInt("burnSecs",burnerSeconds);
   prefs.putUInt("pumpSecs",pumpSeconds);
   prefs.putUInt("simSecs",simulationSeconds);
   }
refreshDisplay();
Serial.printf("ADS1115: I2C %s, Fehler %lu, Wiederherstellungen %lu, OK-Zyklen %lu | AIN0 %.4f V, AIN1 %.4f V, AIN2 %.4f V (Poti-Test/Diagnose)\n",adsReady?"OK":"FEHLER",(unsigned long)adsErrorCount,(unsigned long)adsRecoveryCount,(unsigned long)adsGoodPolls,sensor[0].volts,sensor[1].volts,sensor[2].volts);
Serial.printf("Pumpe(sim) %s | Heizbedarf %s, Frost %s, Sommer %s, Nachlauf %lu s\n",pumpDemand?"EIN":"AUS",pumpHeatRequest?"JA":"NEIN",pumpFrostRequest?"JA":"NEIN",pumpSummerLock?"JA":"NEIN",(unsigned long)pumpOverrunRemaining());
Serial.printf("Aussen %.1f Raum %.1f Kessel %.1f Soll %.1f Brenner(sim) %s | Hyst %.1f C, Min EIN %u s, Min AUS %u s, Sperre %lu s\n",outsideTemp,roomTemp,boilerTemp,set,burnerDemand?"EIN":"AUS",hysteresis,minBurnerOnSeconds,minBurnerOffSeconds,(unsigned long)burnerLockRemaining());
 }
if(diagWorstMs>=1500){
  String detail=String("Abschnitt ")+diagWorstName+" dauerte "+diagWorstMs+" ms";
  if(strcmp(diagWorstName,"Webserver")==0){
    // WebServer::uri() is the last parsed request; for an incomplete request
    // it may be stale, so report it explicitly as a candidate, not proof.
    detail+="; letzte geparste URL="+(webLastUri.length()?webLastUri:String("(unbekannt)"));
    detail+="; Methode="+String(webLastMethod);
    detail+="; HTTP-Zeit="+String(webElapsedMs)+" ms";
    detail+="; Parser="+String(parseMs)+" ms; Handler="+String(handleMs)+" ms";
    if(parseMs>=1500)detail+="; Ursache=Parser";
    else if(handleMs>=1500)detail+="; Ursache=Antwort/Handler";
    else detail+="; Ursache=sonstige HTTP-Verarbeitung";
  }
  eventLog("DIAGNOSE",detail);
}
}
