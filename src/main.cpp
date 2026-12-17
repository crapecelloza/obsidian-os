#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#include <Wire.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEHIDDevice.h>
#include <BLESecurity.h>
#include <Adafruit_NeoPixel.h>
#include <Adafruit_PN532.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <RadioLib.h>
#include <esp_system.h>
#include "board_pins.h"
#include "hex_state.h"

TFT_eSPI tft;
TFT_eSprite canvas(&tft);
Preferences prefs;
HexState hex;
Adafruit_NeoPixel leds(8,Board::LED,NEO_GRB+NEO_KHZ800);
Adafruit_PN532 nfc(Board::PNIRQ,Board::PNReset,&Wire);
IRrecv ir(Board::IRRx);
decode_results irResult;
SPIClass radioSPI(HSPI);
CC1101 radio = new Module(Board::RadioCS,Board::RadioGDO0,RADIOLIB_NC,Board::RadioGDO2,radioSPI);
DNSServer dns;
WebServer web(80);
const uint16_t BG=0x0842, PANEL=0x18C6, VIOLET=0xA29F, LILAC=0xDE1F, MUTED=0xA514, WHITE=0xFFFF, PINK=0xF99F;
const char* modules[]={"HEX","GHOST","SPECTRE","PHANTOM","PORTAL","SHADOW","INFERNO","PUPPET","BLACKBOX","SYSTEM"};
const char* subtitles[]={"PET","WI-FI","RADIO RSSI","BLE SCAN","LAB PORTAL","NFC","IR RX","MEDIA","EVENTS","DEVICE"};
constexpr int count=sizeof(modules)/sizeof(*modules);
enum Page {Home=-1, Pet=0, Ghost, Spectre, Phantom, Portal, Shadow, Inferno, Puppet, Blackbox, System};
int page=Home, selection=0, action=0, brightness=165;
bool portalRoutes=false;
bool russian=true, radioReady=false, radioActive=false, nfcReady=false, irRunning=false, portalActive=false, wifiScanning=false, bleReady=false, hidReady=false, hidAdvertising=false, kinConnected=false;
volatile bool mediaAuthenticated=false;
BLECharacteristic* mediaInput=nullptr;
BLEServer* bleServer=nullptr;
BLEHIDDevice* hid=nullptr;
char portalPass[9]="";
uint32_t pairPin=0, portalHits=0, portalLast=0, irCount=0, lastRf=0;
int wifiN=-1, wifiBest=-127, wifiOpen=0, bleCount=-1, nfcLen=0, radioCode=-999;
float rssi=-120; float history[80]; int hpos=0, frequency=434; uint32_t irBits=0;
uint32_t lastDraw=0,lastTick=0,lastSave=0,petBlink=0,lastPortal=0;
String events[10]; uint8_t eventPos=0,eventCount=0;
String note;
bool dirty=true;
uint8_t encPrev=0; int encSum=0;
struct Key {explicit Key(int p):pin(p){} int pin; bool raw=true, stable=true; uint32_t changed=0; bool press(){bool n=digitalRead(pin);uint32_t now=millis();if(n!=raw){raw=n;changed=now;}if(n!=stable&&now-changed>=30){stable=n;return !n;}return false;}};
Key enter{Board::EncKey}, back{Board::BackKey};

void appendEvent(const String& s){events[eventPos]=s;eventPos=(eventPos+1)%10;if(eventCount<10)eventCount++;Serial.println(s);}
void save(){prefs.putUInt("xp",hex.xp);prefs.putUChar("mood",hex.mood);prefs.putUChar("energy",hex.energy);prefs.putUChar("hunger",hex.hunger);prefs.putUChar("bright",brightness);prefs.putBool("ru",russian);lastSave=millis();}
void reward(const String& s){hex.reward();appendEvent(s);save();dirty=true;}
void setLED(uint8_t n){leds.clear();for(int i=0;i<8;i++)leds.setPixelColor(i,leds.Color(n==0?0:30,0,n==0?0:65));leds.show();}
void setBrightness(){analogWrite(Board::Backlight,brightness);}
bool probe(uint8_t addr){Wire.beginTransmission(addr);return Wire.endTransmission()==0;}
void deselect(){digitalWrite(Board::DisplayCS,HIGH);digitalWrite(Board::SDCS,HIGH);digitalWrite(Board::RadioCS,HIGH);}
void radioStop(){if(radioActive){radio.standby();radioActive=false;}deselect();}
void startRadio(){
  radioStop();deselect();
  pinMode(Board::RF1,OUTPUT);pinMode(Board::RF0,OUTPUT);
  digitalWrite(Board::RF1,frequency==868?LOW:HIGH);digitalWrite(Board::RF0,HIGH);
  radioSPI.begin(Board::SCK,Board::MISO,Board::MOSI);
  radioCode=radio.begin((float)frequency);
  radioReady=radioCode==RADIOLIB_ERR_NONE;
  if(radioReady){radioCode=radio.startReceive();radioActive=radioCode==RADIOLIB_ERR_NONE;}
  for(auto &v:history)v=-120;
  hpos=0;
  if(!radioActive){note="CC1101 ERROR "+String(radioCode);appendEvent(note);}else{note="RX ONLY";reward("SPECTRE RX");}
}
void startWifi(){
  WiFi.mode(WIFI_STA);WiFi.disconnect(false,false);wifiN=-1;wifiScanning=true;
  int ret=WiFi.scanNetworks(true,false,true,300);
  if(ret==WIFI_SCAN_FAILED){wifiScanning=false;note="SCAN ERROR";WiFi.mode(WIFI_OFF);}else note="SCANNING...";
  dirty=true;
}
void updateWifi(){
  if(!wifiScanning)return;
  int n=WiFi.scanComplete();if(n==WIFI_SCAN_RUNNING)return;
  wifiScanning=false;wifiN=n;wifiBest=-127;wifiOpen=0;
  if(n>=0){for(int i=0;i<n;i++){wifiBest=max(wifiBest,(int)WiFi.RSSI(i));if(WiFi.encryptionType(i)==WIFI_AUTH_OPEN)wifiOpen++;}reward("GHOST scan completed");note="PASSIVE SCAN";}
  else note="SCAN ERROR";
  WiFi.scanDelete();WiFi.mode(WIFI_OFF);dirty=true;
}
void initBLE(){if(!bleReady){BLEDevice::init("OBSIDIAN PUPPET");bleReady=true;}}
void scanBLE(){
  initBLE();note="PASSIVE SCAN...";dirty=true;
  BLEScan* scan=BLEDevice::getScan();scan->setActiveScan(false);scan->setInterval(160);scan->setWindow(80);
  BLEScanResults res=scan->start(3,false);
  bleCount=res.getCount();scan->clearResults();note="SCAN COMPLETE";reward("PHANTOM scan");
}
const char portalHtml[] PROGMEM=R"HTML(<!doctype html><html lang="ru"><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>OBSIDIAN LAB</title><style>body{background:#100819;color:#f4e3ff;font:18px system-ui;margin:32px auto;max-width:480px;padding:20px}button{background:#b366ff;color:#160c24;border:0;padding:16px;border-radius:12px;width:100%;font:bold 17px system-ui;margin:12px 0}p{line-height:1.55}</style><h1>PHANTOM PORTAL</h1><p>Учебная демонстрация. Здесь нет входа или запроса личных данных. Выберите заранее определённое тестовое событие.</p><form action="/demo" method="post"><button name="sample" value="alpha">Тест ALPHA</button><button name="sample" value="beta">Тест BETA</button></form></html>)HTML";
void portalStop(){
 if(!portalActive)return; dns.stop();web.stop();WiFi.softAPdisconnect(true);WiFi.mode(WIFI_OFF);portalActive=false;appendEvent("PORTAL stopped");dirty=true;
}
void portalStart(){
 if(portalActive)return;
 snprintf(portalPass,sizeof(portalPass),"%08lu",(unsigned long)(esp_random()%100000000UL));
 WiFi.mode(WIFI_AP);
 if(!WiFi.softAP("OBSIDIAN-LAB",portalPass,1,false,2)){WiFi.mode(WIFI_OFF);note="AP ERROR";return;}
 dns.start(53,"*",WiFi.softAPIP());
 if(!portalRoutes){portalRoutes=true;
 web.on("/",HTTP_GET,[]{web.send_P(200,"text/html; charset=utf-8",portalHtml);});
 web.on("/demo",HTTP_POST,[]{
   // Accept ONLY the two fixed test tokens, never log or echo arbitrary client values.
   if(web.args()!=1||!web.hasArg("sample")){web.send(400,"text/plain","Invalid demo");return;}
   String x=web.arg("sample");if(x!="alpha"&&x!="beta"){web.send(400,"text/plain","Invalid demo");return;}
   if(millis()-portalLast<1000&&portalHits){web.send(429,"text/plain","Please wait");return;}
   portalLast=millis();portalHits++;note=x=="alpha"?"DEMO ALPHA":"DEMO BETA";reward(note);
   web.send(200,"text/html; charset=utf-8","<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><h2>Тест завершён</h2><p>Демонстрационное событие принято.</p><a href='/'>Назад</a>");
 });
 web.onNotFound([]{web.sendHeader("Location","http://192.168.4.1/",true);web.send(302,"text/plain","");});
 }
 web.begin();portalActive=true;portalHits=0;lastPortal=millis();appendEvent("PORTAL started");dirty=true;
}
class SecurityCallbacks : public BLESecurityCallbacks {
 public:
 uint32_t onPassKeyRequest() override{return pairPin;}
 void onPassKeyNotify(uint32_t pin) override{pairPin=pin; dirty=true;}
 bool onConfirmPIN(uint32_t) override{return false;}
 bool onSecurityRequest() override{return page==Puppet&&hidAdvertising;}
 void onAuthenticationComplete(esp_ble_auth_cmpl_t cmpl) override{mediaAuthenticated=cmpl.success && (cmpl.auth_mode & ESP_LE_AUTH_REQ_MITM) && (cmpl.auth_mode & ESP_LE_AUTH_BOND);dirty=true;}
};
class ServerCallbacks : public BLEServerCallbacks {
 public:
 void onConnect(BLEServer*) override{kinConnected=true;mediaAuthenticated=false;dirty=true;}
 void onDisconnect(BLEServer*) override{kinConnected=false;mediaAuthenticated=false;dirty=true;}
};
static uint8_t reportMap[]={
 0x05,0x0C,0x09,0x01,0xA1,0x01,0x85,0x01,0x15,0x00,0x25,0x01,
 0x09,0xCD,0x09,0xB5,0x09,0xB6,0x09,0xE9,0x09,0xEA,
 0x75,0x01,0x95,0x05,0x81,0x02,0x75,0x03,0x95,0x01,0x81,0x03,0xC0
};
void startHID(){
 initBLE();
 if(!hidReady){
  pairPin=100000+(esp_random()%900000);
  BLEDevice::setEncryptionLevel(ESP_BLE_SEC_ENCRYPT_MITM);
  BLEDevice::setSecurityCallbacks(new SecurityCallbacks());
  BLESecurity* sec=new BLESecurity();sec->setStaticPIN(pairPin);sec->setCapability(ESP_IO_CAP_OUT);sec->setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
  bleServer=BLEDevice::createServer();bleServer->setCallbacks(new ServerCallbacks());
  hid=new BLEHIDDevice(bleServer);mediaInput=hid->inputReport(1);hid->manufacturer()->setValue("Obsidian Software Works");
  mediaInput->setAccessPermissions(ESP_GATT_PERM_READ_ENC_MITM);
  hid->pnp(0x02,0x0000,0x0001,0x0100);hid->hidInfo(0x00,0x01);hid->reportMap(reportMap,sizeof(reportMap));hid->startServices();hid->setBatteryLevel(100);
  BLEAdvertising* a=bleServer->getAdvertising();a->setAppearance(0x03C0);a->addServiceUUID(hid->hidService()->getUUID());
  hidReady=true;
 }
 hidAdvertising=true;bleServer->getAdvertising()->start();note="PAIR YOUR PHONE";dirty=true;
}
void stopHID(){if(hidAdvertising&&bleServer){hidAdvertising=false;bleServer->getAdvertising()->stop();if(kinConnected)bleServer->disconnect(bleServer->getConnId());}mediaAuthenticated=false;dirty=true;}
void mediaKey(uint8_t key){if(page!=Puppet||!kinConnected||!mediaAuthenticated||!mediaInput){note="PAIR FIRST";return;}mediaInput->setValue(&key,1);mediaInput->notify();delay(25);key=0;mediaInput->setValue(&key,1);mediaInput->notify();note="MEDIA SENT";reward("PUPPET media command");}
void scanNFC(){
 if(!nfcReady){if(!probe(0x24)){note="NFC NOT FOUND";return;}nfc.begin();nfcReady=nfc.getFirmwareVersion()!=0;if(nfcReady)nfc.SAMConfig();}
 if(!nfcReady){note="NFC INIT ERROR";return;}
 uint8_t uid[10],len=0;bool found=nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A,uid,&len,150);
 if(found){nfcLen=len;note="TAG PRESENT";reward("SHADOW tag detected");}else{nfcLen=0;note="NO TAG - RETRY";}
}
void leave(){
 if(page==Spectre)radioStop();
 if(page==Portal)portalStop();
 if(page==Inferno&&irRunning){ir.disableIRIn();irRunning=false;}
 if(page==Puppet)stopHID();
 if(page==Ghost&&wifiScanning){WiFi.scanDelete();WiFi.mode(WIFI_OFF);wifiScanning=false;}
 page=Home;save();dirty=true;note="";
}
void openPage(int p){page=p;action=0;note="";dirty=true;
 if(p==Spectre){lastRf=0;note="PRESS TO START";}
 if(p==Inferno){ir.enableIRIn();irRunning=true;note="RX ONLY";}
 if(p==Portal)note="LAB ONLY";
}
int maxAction(){switch(page){case Pet:return 3;case Spectre:return 2;case Puppet:return 7;case System:return 4;default:return 1;}}
void onEnter(){
 if(page==Home){openPage(selection);return;}
 switch(page){
 case Pet:if(action==0){hex.feed();note="YUMMY!";appendEvent("HEX fed");}else if(action==1){hex.rest();note="RESTED";appendEvent("HEX rested");}else{hex.mood=min(100,(int)hex.mood+10);note="PURRR!";appendEvent("HEX played");}save();break;
 case Ghost:if(!wifiScanning)startWifi();break;
 case Phantom:scanBLE();break;
 case Spectre:if(action==0){if(radioActive){radioStop();note="STOPPED";}else startRadio();}else{radioStop();frequency=frequency==434?868:434;note="PRESS START";}break;
 case Portal:if(portalActive)portalStop();else portalStart();break;
 case Shadow:scanNFC();break;
 case Inferno:irCount=0;irBits=0;note="RESET";break;
 case Puppet:if(action==0){if(hidAdvertising)stopHID();else startHID();}else if(action<=5)mediaKey(1<<(action-1));else stopHID();break;
 case Blackbox:eventPos=eventCount=0;note="CLEARED";break;
 case System:if(action==0){brightness=brightness>=225?65:brightness+40;setBrightness();}else if(action==1){russian=!russian;}else if(action==2){setLED(0);note="RGB OFF";}else{setLED(1);note="RGB ON";}save();break;
 default:break;
 }dirty=true;
}
// 5x7 Cyrillic uppercase bitmap glyphs. Latin uses TFT built-in font.
const uint8_t rus[32][7]={
 {14,17,17,31,17,17,17},{31,16,16,30,17,17,30},{30,17,17,30,17,17,30},{31,16,16,16,16,16,16},
 {14,10,10,10,10,31,17},{31,16,16,30,16,16,31},{21,21,14,4,14,21,21},{30,1,1,14,1,1,30},
 {17,17,19,21,25,17,17},{10,4,17,19,21,25,17},{17,18,20,24,20,18,17},{7,9,9,9,9,9,17},
 {17,27,21,21,17,17,17},{17,17,17,31,17,17,17},{14,17,17,17,17,17,14},{31,17,17,17,17,17,17},
 {30,17,17,30,16,16,16},{14,17,16,16,16,17,14},{31,4,4,4,4,4,4},{17,17,17,15,1,1,14},
 {4,14,21,21,14,4,4},{17,17,10,4,10,17,17},{18,18,18,18,18,31,1},{17,17,17,15,1,1,1},
 {21,21,21,21,21,21,31},{21,21,21,21,21,31,1},{24,8,8,14,9,9,14},{17,17,17,29,21,21,29},
 {16,16,16,30,17,17,30},{14,17,1,7,1,17,14},{18,21,21,29,21,21,18},{15,17,17,15,5,9,17}
};
void txt(const String& s,int x,int y,uint16_t c=WHITE,int z=1){
 const unsigned char* p=(const unsigned char*)s.c_str();canvas.setTextColor(c);canvas.setTextSize(z);
 while(*p){if(*p<128){canvas.drawChar(x,y,*p,c,BG,z);p++;}else if(*p==0xD0||*p==0xD1){int cp=((*p&31)<<6)|(p[1]&63);p+=2;if(cp>=0x430&&cp<=0x44F)cp-=32;if(cp==0x401||cp==0x451)cp=0x415;if(cp>=0x410&&cp<=0x42F){for(int r=0;r<7;r++)for(int col=0;col<5;col++)if(rus[cp-0x410][r]&(1<<(4-col)))canvas.fillRect(x+col*z,y+r*z,z,z,c);}}else p++;x+=6*z;}
}
String tr(const char* ru,const char* en){return russian?String(ru):String(en);}
void bar(int x,int y,int w,int v,uint16_t c){canvas.fillRoundRect(x,y,w,7,3,PANEL);canvas.fillRoundRect(x,y,max(1,w*constrain(v,0,100)/100),7,3,c);}
void cat(int x,int y,bool blink){
 canvas.fillEllipse(x+2,y+52,46,3,PANEL);for(int i=-3;i<=3;i++)canvas.drawLine(x+23,y+39+i,x+40,y+26+i,VIOLET);canvas.fillCircle(x+40,y+23,4,VIOLET);
 canvas.fillEllipse(x,y+33,25,19,VIOLET);
 canvas.fillTriangle(x-36,y-29,x-17,y-13,x-31,y+8,LILAC);canvas.fillTriangle(x+36,y-29,x+17,y-13,x+31,y+8,LILAC);
 canvas.fillTriangle(x-32,y-23,x-22,y-12,x-29,y-4,PINK);canvas.fillTriangle(x+32,y-23,x+22,y-12,x+29,y-4,PINK);
 canvas.fillEllipse(x,y+7,35,27,LILAC);
 for(int dx:{-15,15}){if(blink){canvas.drawLine(x+dx-8,y+5,x+dx+8,y+5,BG);canvas.drawLine(x+dx-8,y+6,x+dx+8,y+6,BG);}else{canvas.fillEllipse(x+dx,y+4,11,15,BG);canvas.fillEllipse(x+dx,y+8,8,10,VIOLET);canvas.fillCircle(x+dx-4,y-2,4,WHITE);canvas.fillCircle(x+dx+5,y+10,2,WHITE);}canvas.fillEllipse(x+dx*2,y+18,5,2,PINK);}
 canvas.fillTriangle(x-4,y+20,x+4,y+20,x,y+24,BG);canvas.drawLine(x,y+24,x-5,y+28,BG);canvas.drawLine(x,y+24,x+5,y+28,BG);
 canvas.fillRect(x-9,y+33,18,4,BG);canvas.fillCircle(x,y+37,3,PINK);
}
void top(const String& title){canvas.fillScreen(BG);canvas.fillRect(0,0,320,23,PANEL);txt(title,8,7,LILAC,1);txt("OSW / 0.1.0",236,7,MUTED);canvas.drawFastHLine(0,22,320,VIOLET);}
void footer(const String& s){canvas.drawFastHLine(0,148,320,PANEL);txt(s,7,157,MUTED);}
void choice(int y,int idx,const String& s,int x=9,int w=302){bool sel=action==idx;canvas.fillRoundRect(x,y,w,20,4,sel?VIOLET:PANEL);txt(s,x+7,y+6,sel?WHITE:MUTED);}
void render(){
 if(page==Home){
  top("OBSIDIAN // HEX AWAKENING");txt(tr("МОДУЛИ","MODULES"),8,30,MUTED);
  int offset=(selection/5)*5;
  for(int i=0;i<5;i++){int j=offset+i;int y=43+i*20;bool active=j==selection;canvas.fillRoundRect(7,y,202,18,3,active?VIOLET:PANEL);txt(modules[j],14,y+5,WHITE);txt(subtitles[j],112,y+5,active?WHITE:MUTED);}
  cat(265,78,(millis()%3800)<190);txt("LV "+String(hex.level()),235,133,LILAC);footer(tr("КОЛЕСО: ВЫБОР / КЛИК: ВХОД","TURN: SELECT / PRESS: ENTER")); 
 }else{
 top(String(modules[page])+" // "+subtitles[page]);
 switch(page){
 case Pet:
  cat(57,61,(millis()%3500)<180);txt("HEX LV "+String(hex.level()),18,123,LILAC);txt(tr("НАСТРОЕНИЕ","MOOD")+" "+String(hex.mood),116,29);bar(116,40,190,hex.mood,VIOLET);
  txt(tr("ЭНЕРГИЯ","ENERGY")+" "+String(hex.energy),116,53);bar(116,64,190,hex.energy,LILAC);txt(tr("ГОЛОД","HUNGER")+" "+String(hex.hunger),116,77);bar(116,88,190,hex.hunger,PINK);
  choice(106,0,tr("КОРМ","FEED"),115,60);choice(106,1,tr("СОН","REST"),180,60);choice(106,2,tr("ИГРА","PLAY"),245,65);txt(note.length()?note:"XP "+String(hex.xp),117,135,LILAC);break;
 case Ghost:
  txt(tr("ПАССИВНОЕ СКАНИРОВАНИЕ","PASSIVE WI-FI SCAN"),10,31,LILAC);txt(tr("СЕТИ","NETWORKS")+": "+(wifiN<0?String("-"):String(wifiN)),10,51,WHITE,2);txt("OPEN: "+String(wifiOpen),10,78);txt("MAX RSSI: "+String(wifiBest)+" dBm",10,95);txt(note,10,112,MUTED);choice(126,0,tr("СКАНИРОВАТЬ","SCAN"));break;
 case Spectre:
  txt(String(frequency)+" MHz / RX ONLY",10,30,LILAC);txt(String(rssi,1)+" dBm",185,30,WHITE);
  canvas.drawRect(10,44,300,62,PANEL);for(int i=1;i<80;i++){int v1=constrain((int)history[(hpos+i-1)%80],-120,-20),v2=constrain((int)history[(hpos+i)%80],-120,-20);canvas.drawLine(11+(i-1)*3,103-(v1+120)*56/100,11+i*3,103-(v2+120)*56/100,VIOLET);}txt(note,10,110,MUTED);
  choice(126,0,radioActive?"STOP":"START",10,150);choice(126,1,"BAND "+String(frequency),164,146);break;
 case Phantom:txt("BLE / PASSIVE",10,31,LILAC);txt(tr("УСТРОЙСТВА","DEVICES")+": "+(bleCount<0?String("-"):String(bleCount)),10,58,WHITE,2);txt(note,10,99,MUTED);choice(126,0,tr("СКАНИРОВАТЬ","SCAN"));break;
 case Portal:
  txt(portalActive?"OBSIDIAN-LAB":"TRAINING ONLY",10,30,LILAC,2);
  if(portalActive){txt("PIN: "+String(portalPass),10,54);txt("192.168.4.1",10,70);txt("CLIENTS: "+String(WiFi.softAPgetStationNum())+" / DEMOS: "+String(portalHits),10,90);txt(note,10,108,LILAC);}else {txt(tr("ТОЛЬКО ТЕСТОВЫЕ СОБЫТИЯ","FIXED DEMO EVENTS ONLY"),10,65);txt(tr("БЕЗ ЛОГИНОВ И ПАРОЛЕЙ","NO LOGIN OR PASSWORD"),10,86,MUTED);}
  choice(126,0,portalActive?"STOP":"START LAB");break;
 case Shadow:txt("PN532 / ISO14443A",10,30,LILAC);txt(probe(0x24)?"I2C: OK":"I2C: NOT FOUND",10,58);txt("UID LENGTH: "+String(nfcLen),10,80);txt(note,10,105,MUTED);choice(126,0,tr("ПРОВЕРИТЬ МЕТКУ","CHECK TAG"));break;
 case Inferno:txt("IR / RX ONLY",10,31,LILAC);txt(tr("СОБЫТИЯ","EVENTS")+": "+String(irCount),10,55,WHITE,2);txt("BITS: "+String(irBits),10,88);txt(note,10,108,MUTED);choice(126,0,tr("СБРОС","RESET"));break;
 case Puppet:
  txt(mediaAuthenticated?"AUTHENTICATED":kinConnected?"CONNECTED / AUTH":hidAdvertising?"PAIR ON PHONE":"DISCONNECTED",9,28,LILAC);
  if(hidAdvertising&&!mediaAuthenticated)txt("PIN: "+String(pairPin),181,40);
  choice(43,0,hidAdvertising?"STOP PAIR":"PAIR",8,99);choice(43,1,"PLAY/PAUSE",112,103);choice(43,2,"NEXT",220,92);
  choice(68,3,"PREV",8,99);choice(68,4,"VOL +",112,103);choice(68,5,"VOL -",220,92);choice(96,6,"DISCONNECT",8,155);
  txt(note,10,130,MUTED);break;
 case Blackbox:
  for(int i=0;i<min((int)eventCount,6);i++){int idx=(eventPos+9-i)%10;txt(events[idx].substring(0,48),10,31+i*14,i==0?LILAC:MUTED);}
  choice(126,0,tr("ОЧИСТИТЬ","CLEAR"));break;
 case System:
  txt("ESP32-S3  FLASH "+String(ESP.getFlashChipSize()/1048576)+"M",8,30);txt("HEAP "+String(ESP.getFreeHeap()/1024)+"K  PSRAM "+String(ESP.getPsramSize()/1048576)+"M",8,43);
  txt("PN532 "+String(probe(0x24)?"OK":"--")+"  BQ27220 "+String(probe(0x55)?"OK":"--")+"  BQ25896 "+String(probe(0x6B)?"OK":"--"),8,57,LILAC);
  choice(76,0,"BRIGHT "+String(brightness),8,148);choice(76,1,russian?"LANG RU":"LANG EN",162,150);choice(102,2,"RGB OFF",8,148);choice(102,3,"RGB ON",162,150);txt(note,10,132,MUTED);break;
 }
 footer(tr("BACK: НАЗАД / КОЛЕСО: ВЫБОР","BACK: EXIT / TURN: SELECT"));
 }
 deselect();canvas.pushSprite(0,0);dirty=false;lastDraw=millis();
}
void setup(){
 Serial.begin(115200);
 for(int pin:{Board::DisplayCS,Board::RadioCS,Board::SDCS}){pinMode(pin,OUTPUT);digitalWrite(pin,HIGH);}
 pinMode(Board::Power,OUTPUT);digitalWrite(Board::Power,HIGH);delay(50);
 pinMode(Board::EncA,INPUT_PULLUP);pinMode(Board::EncB,INPUT_PULLUP);pinMode(Board::EncKey,INPUT_PULLUP);pinMode(Board::BackKey,INPUT_PULLUP);
 encPrev=(digitalRead(Board::EncA)<<1)|digitalRead(Board::EncB);
 pinMode(Board::IRTx,OUTPUT);digitalWrite(Board::IRTx,LOW);
 pinMode(Board::Backlight,OUTPUT);tft.init();tft.setRotation(3);canvas.setColorDepth(16);if(!canvas.createSprite(320,170)){tft.fillScreen(TFT_BLACK);tft.drawString("DISPLAY RAM ERROR",4,4);while(true)delay(100);}
 Wire.begin(Board::SDA,Board::SCL);prefs.begin("obsidian",false);
 hex.xp=prefs.getUInt("xp",0);hex.mood=min(100,(int)prefs.getUChar("mood",85));hex.energy=min(100,(int)prefs.getUChar("energy",80));hex.hunger=min(100,(int)prefs.getUChar("hunger",20));brightness=constrain((int)prefs.getUChar("bright",165),65,225);russian=prefs.getBool("ru",true);
 setBrightness();leds.begin();setLED(1);WiFi.mode(WIFI_OFF);appendEvent("OBSIDIAN boot");lastTick=millis();lastSave=millis();render();
}
void loop(){
 static const int8_t delta[16]={0,-1,1,0,1,0,0,-1,-1,0,0,1,0,1,-1,0};
 uint8_t enc=(digitalRead(Board::EncA)<<1)|digitalRead(Board::EncB);if(enc!=encPrev){encSum+=delta[(encPrev<<2)|enc];encPrev=enc;if(abs(encSum)>=4){int d=encSum>0?1:-1;encSum=0;if(page==Home)selection=(selection+d+count)%count;else action=(action+d+maxAction())%maxAction();dirty=true;}}
 if(back.press()&&page!=Home)leave();if(enter.press())onEnter();
 if(page==Ghost)updateWifi();
 if(page==Spectre&&radioActive&&millis()-lastRf>100){lastRf=millis();rssi=radio.getRSSI();history[hpos]=rssi;hpos=(hpos+1)%80;dirty=true;}
 if(page==Portal&&portalActive){dns.processNextRequest();web.handleClient();if(millis()-lastPortal>300000){portalStop();note="TIMEOUT";}}
 if(page==Inferno&&irRunning&&ir.decode(&irResult)){irCount++;irBits=irResult.bits;ir.resume();note="SIGNAL";if(irCount==1)reward("INFERNO IR detected");dirty=true;}
 if(millis()-lastTick>60000){lastTick=millis();hex.tick();dirty=true;}
 if(millis()-lastSave>300000)save();
 if(dirty||((page==Home||page==Pet||page==Portal||page==Puppet)&&millis()-lastDraw>220))render();
 delay(2);
}
