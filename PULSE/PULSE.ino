// PULSE 3.4-dev — pocket wireless diagnostics
// ESP32-S3 + SSD1306 128x64 + analog joystick + IR receiver.
// Arduino-ESP32 3.x, Adafruit GFX, Adafruit SSD1306, IRremote 4.6.1 or later.
// Wi-Fi/BLE scans and monitor are passive; IR is receive-only.
// Public edition: aggregate network diagnostics and local Bluetooth text only.
#define DECODE_NEC
#define DECODE_SONY
#define DECODE_SAMSUNG
#define DECODE_RC5
#define DECODE_RC6
#define DECODE_JVC
#define DECODE_PANASONIC
#define DECODE_DENON
#define DECODE_LG
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <atomic>
#define RAW_BUFFER_LENGTH 200
#include <IRremote.hpp>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>

// Original monochrome mini-games designed for PULSE's 128 x 64 display.
// No external devices, network access, scripts, or extra game assets.
class PulseArcade {
  enum Game { COIL, RELAY, CIRCUIT, LABYRINTH, ORBIT, REFLEX, GAME_COUNT };
  enum Screen { MENU, READY, PLAY, PAUSED, OVER };
  enum Dir { IDLE, NORTH, SOUTH, WEST, EAST };
  struct Cell { int8_t x,y; };
  struct Rock { float x,y; };
  struct Shot { float x,y; bool live; };
  const char* const titles[GAME_COUNT]={"Coil Courier","Rebound Relay","Circuit Run","Labyrinth","Orbit Guard","Pulse Reflex"};
  const char* const hints[GAME_COUNT]={"Turn / collect","Move paddle","UP or OK jump","Find the exit","UP or OK fire","Match direction"};
  const char* const details[GAME_COUNT]={"Wrap around edges","Clear all targets","Avoid tall gates","New maze each run","Protect the base","3 reaction rounds"};
  Screen screen=MENU;
  int chosen=0, difficulty=1;
  uint32_t score=0,nextFrame=0,pauseAt=0;
  bool armed=false,exitRequest=false,rawPress=false,stablePress=false,longFired=false;
  uint32_t rawChanged=0,pressAt=0,nextRepeat=0;
  Dir held=IDLE;
  int axisX=0,axisY=0;
  bool shortPress=false,longPress=false;
  Dir edge=IDLE,repeat=IDLE;
  // Coil: wrap-around trail; one charged node at a time.
  static constexpr int CW=24,CH=10,MAX_COIL=36;
  Cell coil[MAX_COIL],node;
  int coilLen=4;
  Dir coilDir=EAST,queuedDir=EAST;
  // Rebound: paddle versus a field of eight targets.
  float paddle=49,ballX=64,ballY=36,ballVX=1.1f,ballVY=-1.35f;
  bool targets[8]={};
  // Circuit: procedurally generated gates and a jumping courier.
  float runnerY=0,runnerV=0,gateX=124;
  int gateH=14;
  // Labyrinth: procedurally generated spanning tree.
  static constexpr int MW=15,MH=7;
  uint8_t maze[MH][MW]={};
  int mazeX=1,mazeY=1,mazeSteps=0;
  // Orbit: a moving defender, incoming rocks, projectiles and lives.
  float shipX=64;
  Rock rocks[5];
  Shot shots[3];
  int lives=3;
  uint32_t nextRock=0,nextFire=0;
  // Reflex: wait, react to a random direction, then see feedback.
  enum ReflexState { WAITING, PROMPT, FEEDBACK };
  ReflexState reflex=WAITING;
  uint32_t reactionAt=0,promptAt=0,reactionMs=0;
  int rounds=0;
  Dir prompt=NORTH;

  static bool due(uint32_t now,uint32_t deadline) { return (int32_t)(now-deadline)>=0; }
  static int clamp(int n,int a,int b){return n<a?a:n>b?b:n;}
  static float limit(float n,float a,float b){return n<a?a:n>b?b:n;}
  static bool same(Cell a,Cell b){return a.x==b.x && a.y==b.y;}
  static bool opposite(Dir a,Dir b) {
    return (a==NORTH && b==SOUTH)||(a==SOUTH && b==NORTH)||(a==WEST && b==EAST)||(a==EAST && b==WEST);
  }
  static const char* dirName(Dir dir) {
    switch(dir){case NORTH:return "UP";case SOUTH:return "DOWN";case WEST:return "LEFT";case EAST:return "RIGHT";default:return "";}
  }
  void text(Adafruit_SSD1306& d,int x,int y,const String& value,uint8_t size=1,uint16_t color=SSD1306_WHITE) {
    d.setTextSize(size);d.setTextColor(color);d.setCursor(x,y);d.print(value);
  }
  void bar(Adafruit_SSD1306& d,const char* label) {
    text(d,0,0,label);d.drawFastHLine(0,9,128,SSD1306_WHITE);
  }
  void bottom(Adafruit_SSD1306& d,const char* label) {
    d.drawFastHLine(0,53,128,SSD1306_WHITE);text(d,0,56,label);
  }
  void gameHeader(Adafruit_SSD1306& d) {
    text(d,0,0,titles[chosen]);
    String value=String(score);
    text(d,128-value.length()*6,0,value);
    d.drawFastHLine(0,9,128,SSD1306_WHITE);
  }
  void endGame() { screen=OVER; }
  bool onCoil(Cell c) {
    for(int i=0;i<coilLen;i++) if(same(c,coil[i])) return true;
    return false;
  }
  void placeNode() {
    for(int i=0;i<CW*CH;i++) {
      Cell c={(int8_t)random(CW),(int8_t)random(CH)};
      if(!onCoil(c)) {node=c;return;}
    }
    for(int y=0;y<CH;y++) for(int x=0;x<CW;x++) {
      Cell c={(int8_t)x,(int8_t)y};if(!onCoil(c)){node=c;return;}
    }
  }
  void resetTargets() { for(bool& t:targets) t=true; }
  void generateMaze() {
    memset(maze,1,sizeof(maze));
    Cell stack[MW*MH];int depth=1;
    stack[0]={1,1};maze[1][1]=0;
    const int vx[]={2,-2,0,0},vy[]={0,0,2,-2};
    while(depth) {
      Cell c=stack[depth-1];
      int options[4],n=0;
      for(int i=0;i<4;i++) {
        int x=c.x+vx[i],y=c.y+vy[i];
        if(x>0 && x<MW-1 && y>0 && y<MH-1 && maze[y][x]) options[n++]=i;
      }
      if(!n){depth--;continue;}
      int j=options[random(n)],x=c.x+vx[j],y=c.y+vy[j];
      maze[c.y+vy[j]/2][c.x+vx[j]/2]=0;maze[y][x]=0;
      stack[depth++]={(int8_t)x,(int8_t)y};
    }
    mazeX=mazeY=1;mazeSteps=0;
  }
  void resetReflex(uint32_t now) {
    reflex=WAITING;reactionAt=now+random(1200,3500);prompt=NORTH;reactionMs=0;
  }
  void start(uint32_t now) {
    score=0;screen=PLAY;nextFrame=now+30;
    switch(chosen) {
      case COIL:
        coilLen=4;coilDir=queuedDir=EAST;
        for(int i=0;i<coilLen;i++) coil[i]={(int8_t)(10-i),5};
        placeNode();break;
      case RELAY:
        paddle=49;ballX=64;ballY=37;ballVX=1.1f+0.25f*difficulty;ballVY=-1.35f-0.15f*difficulty;resetTargets();break;
      case CIRCUIT:runnerY=runnerV=0;gateX=124;gateH=14;break;
      case LABYRINTH:generateMaze();break;
      case ORBIT:
        shipX=64;lives=3;nextRock=now+700;nextFire=now;for(auto& r:rocks)r.y=-99;for(auto& s:shots)s.live=false;break;
      case REFLEX:rounds=0;resetReflex(now);break;
    }
  }
  uint32_t interval() {
    if(chosen==COIL) return 175-25*difficulty-clamp((int)score,0,40);
    if(chosen==LABYRINTH || chosen==REFLEX) return 20;
    return 25;
  }
  void coilTick() {
    coilDir=queuedDir;
    Cell head=coil[0];
    if(coilDir==NORTH)head.y--;else if(coilDir==SOUTH)head.y++;
    else if(coilDir==WEST)head.x--;else head.x++;
    head.x=(head.x+CW)%CW;head.y=(head.y+CH)%CH;
    bool collect=same(head,node),grow=collect&&coilLen<MAX_COIL;
    int inspected=coilLen-(grow?0:1);
    for(int i=0;i<inspected;i++) if(same(head,coil[i])) {endGame();return;}
    if(grow) coilLen++;
    for(int i=coilLen-1;i>0;i--)coil[i]=coil[i-1];
    coil[0]=head;
    if(collect){score+=10;placeNode();}
  }
  void relayTick() {
    paddle=limit(paddle+axisX*(2.8f+0.35f*difficulty),1,97);
    ballX+=ballVX;ballY+=ballVY;
    if(ballX<2){ballX=2;ballVX=fabsf(ballVX);}if(ballX>125){ballX=125;ballVX=-fabsf(ballVX);}
    if(ballY<12){ballY=12;ballVY=fabsf(ballVY);}
    if(ballVY<0 && ballY>=13 && ballY<=20) {
      int k=(int)(ballX-8)/14;
      if(ballX>=8 && k>=0 && k<8 && targets[k] && ballX<=8+k*14+11) {
        targets[k]=false;score+=10;ballY=21;ballVY=fabsf(ballVY);
        bool remaining=false;for(bool t:targets)if(t)remaining=true;
        if(!remaining){score+=25;resetTargets();ballVY=limit(ballVY+0.2f,1.3f,3.5f);}
      }
    }
    if(ballVY>0 && ballY>=54 && ballY<=59 && ballX>=paddle-1 && ballX<=paddle+30) {
      ballY=53;ballVY=-fabsf(ballVY);
      ballVX=limit((ballX-(paddle+15))/6.5f,-2.8f,2.8f);
      if(fabsf(ballVX)<0.3f) ballVX=0.5f;
    }
    if(ballY>63)endGame();
  }
  void circuitTick() {
    runnerY+=runnerV;runnerV-=0.32f;
    if(runnerY<=0){runnerY=0;runnerV=0;}
    gateX-=1.45f+0.35f*difficulty+min((uint32_t)30,score)*0.025f;
    if(gateX+7<0){score++;gateX=128+random(4,40);gateH=10+random(8)+difficulty;}
    if(gateX<25 && gateX+7>16 && runnerY<gateH-1){endGame();}
  }
  void mazeMove(Dir d) {
    if(d==IDLE)return;
    int x=mazeX+(d==EAST?1:d==WEST?-1:0),y=mazeY+(d==SOUTH?1:d==NORTH?-1:0);
    if(x<0 || x>=MW || y<0 || y>=MH || maze[y][x])return;
    mazeX=x;mazeY=y;mazeSteps++;
    if(x==MW-2 && y==MH-2){score=(uint32_t)max(1,1000-mazeSteps*5);endGame();}
  }
  void fire(uint32_t now) {
    if(!due(now,nextFire))return;
    for(auto& shot:shots)if(!shot.live){shot={shipX,52,true};nextFire=now+175;return;}
  }
  void orbitTick(uint32_t now) {
    shipX=limit(shipX+axisX*2.5f,5,122);
    if(due(now,nextRock)) {
      for(auto& r:rocks)if(r.y<-10){r={(float)random(5,123),12};break;}
      nextRock=now+(1100-difficulty*150)-min((uint32_t)400,score*4);
    }
    for(auto& shot:shots)if(shot.live){shot.y-=4;if(shot.y<11)shot.live=false;}
    for(auto& rock:rocks)if(rock.y>=-10) {
      rock.y+=0.8f+difficulty*0.25f+min((uint32_t)50,score)*0.005f;
      for(auto& shot:shots)if(shot.live && fabsf(shot.x-rock.x)<4 && fabsf(shot.y-rock.y)<5){
        rock.y=-99;shot.live=false;score+=10;break;
      }
      if(rock.y>62 || (rock.y>=52 && fabsf(rock.x-shipX)<7)) {
        rock.y=-99;if(--lives<=0){endGame();return;}
      }
    }
  }
  void reflexTick(uint32_t now) {
    if(reflex==WAITING) {
      if(edge!=IDLE || shortPress){endGame();return;}
      if(due(now,reactionAt)){
        prompt=(Dir)random((long)NORTH,(long)EAST+1);
        reflex=PROMPT;promptAt=now;
      }
    } else if(reflex==PROMPT) {
      if(edge!=IDLE || shortPress) {
        if(edge!=prompt){endGame();return;}
        reactionMs=now-promptAt;
        score+=max(1,1000-(int)reactionMs);
        rounds++;reflex=FEEDBACK;reactionAt=now+800;
      } else if(now-promptAt>(uint32_t)(2600-difficulty*350))endGame();
    } else if(due(now,reactionAt)) {
      if(rounds>=3)endGame();else resetReflex(now);
    }
  }
  void input(int dx,int dy,bool pressed,uint32_t now) {
    axisX=dx>650?1:dx<-650?-1:0;axisY=dy>650?1:dy<-650?-1:0;
    Dir dir=IDLE;if(axisX||axisY)dir=abs(dx)>abs(dy)?(axisX>0?EAST:WEST):(axisY>0?SOUTH:NORTH);
    edge=repeat=IDLE;
    if(dir!=held){held=dir;edge=repeat=dir;nextRepeat=now+220;}
    else if(dir!=IDLE && due(now,nextRepeat)){repeat=dir;nextRepeat=now+140;}
    shortPress=longPress=false;
    if(rawPress!=pressed){rawPress=pressed;rawChanged=now;}
    if(stablePress!=rawPress && now-rawChanged>=25) {
      stablePress=rawPress;
      if(stablePress){pressAt=now;longFired=false;}
      else if(!longFired)shortPress=true;
    }
    if(stablePress&&!longFired&&now-pressAt>=800){longFired=true;longPress=true;}
  }
public:
  void open() {
    screen=MENU;armed=false;exitRequest=false;held=IDLE;rawPress=stablePress=false;longFired=true;
  }
  bool tick(int dx,int dy,bool pressed,uint32_t now) {
    if(!armed) {
      if(abs(dx)<500 && abs(dy)<500 && !pressed) {
        armed=true;held=IDLE;rawPress=stablePress=false;
      }
      return false;
    }
    input(dx,dy,pressed,now);
    if(screen==MENU) {
      if(repeat==NORTH)chosen=(chosen+GAME_COUNT-1)%GAME_COUNT;
      else if(repeat==SOUTH)chosen=(chosen+1)%GAME_COUNT;
      else if(shortPress||edge==EAST)screen=READY;
      else if(edge==WEST)exitRequest=true;
    } else if(screen==READY) {
      if(edge==WEST)screen=MENU;
      else if(repeat==NORTH)difficulty=(difficulty+2)%3;
      else if(repeat==SOUTH)difficulty=(difficulty+1)%3;
      else if(shortPress||edge==EAST)start(now);
    } else if(screen==PAUSED) {
      if(edge==WEST)screen=MENU;
      else if(shortPress||longPress) {
        uint32_t delta=now-pauseAt;
        nextFrame=now+interval();nextRock+=delta;nextFire+=delta;
        reactionAt+=delta;promptAt+=delta;
        screen=PLAY;
      }
    } else if(screen==OVER) {
      if(edge==WEST)screen=MENU;
      else if(shortPress||edge==EAST)start(now);
    } else {
      if(longPress){screen=PAUSED;pauseAt=now;return false;}
      if(chosen==COIL && edge!=IDLE && !opposite(edge,coilDir))queuedDir=edge;
      if(chosen==CIRCUIT && (shortPress||edge==NORTH) && runnerY==0)runnerV=4.1f;
      if(chosen==LABYRINTH)mazeMove(repeat);
      if(chosen==ORBIT && (shortPress||repeat==NORTH))fire(now);
      if(chosen==REFLEX)reflexTick(now);
      if(screen==PLAY && due(now,nextFrame)) {
        nextFrame=now+interval();
        switch(chosen){case COIL:coilTick();break;case RELAY:relayTick();break;case CIRCUIT:circuitTick();break;case ORBIT:orbitTick(now);break;default:break;}
      }
    }
    return exitRequest;
  }
  void draw(Adafruit_SSD1306& d) {
    constexpr uint16_t W=SSD1306_WHITE,B=SSD1306_BLACK;
    if(screen==MENU) {
      bar(d,"PULSE / ARCADE");int first=clamp(chosen-1,0,GAME_COUNT-4);
      for(int i=0;i<4;i++){
        int idx=first+i,y=14+9*i;bool sel=idx==chosen;
        if(sel)d.fillRoundRect(0,y,128,9,2,W);
        text(d,3,y+1,titles[idx],1,sel?B:W);
      }
      bottom(d,"^v browse OK open");return;
    }
    if(screen==READY) {
      bar(d,titles[chosen]);text(d,0,15,hints[chosen]);text(d,0,25,details[chosen]);
      text(d,0,39,String("Level: ")+(difficulty==0?"Easy":difficulty==1?"Normal":"Hard"));
      bottom(d,"^v level OK play");return;
    }
    if(screen==PAUSED) {
      bar(d,"PAUSED");text(d,10,23,"RESUME?",2);text(d,0,44,"Hold OK to pause");
      bottom(d,"OK resume < menu");return;
    }
    if(screen==OVER) {
      bar(d,"ROUND COMPLETE");
      text(d,4,17,String(score),2);text(d,0,39,"Round score");
      bottom(d,"OK retry < menu");return;
    }
    gameHeader(d);
    if(chosen==COIL) {
      d.drawRect(2,10,124,54,W);
      for(int i=0;i<coilLen;i++)d.fillRect(4+coil[i].x*5,12+coil[i].y*5,4,4,W);
      d.drawRect(4+node.x*5,12+node.y*5,4,4,W);
    } else if(chosen==RELAY) {
      for(int i=0;i<8;i++)if(targets[i])d.drawRect(8+i*14,13,12,6,W);
      d.fillRoundRect((int)paddle,57,30,4,1,W);d.fillCircle((int)ballX,(int)ballY,1,W);
    } else if(chosen==CIRCUIT) {
      d.drawFastHLine(0,57,128,W);
      int y=49-(int)runnerY;
      d.drawRoundRect(17,y,8,8,2,W);d.fillCircle(22,y+2,1,W);
      d.fillRect((int)gateX,57-gateH,7,gateH,W);
    } else if(chosen==LABYRINTH) {
      for(int y=0;y<MH;y++)for(int x=0;x<MW;x++)if(maze[y][x])d.fillRect(1+x*7,13+y*7,7,7,W);
      d.fillCircle(4+mazeX*7,16+mazeY*7,2,W);
      d.drawRect(1+(MW-2)*7+1,13+(MH-2)*7+1,5,5,W);
      text(d,109,16,"MOV");text(d,109,27,String(mazeSteps));text(d,109,45,"EXIT");
    } else if(chosen==ORBIT) {
      for(auto& r:rocks)if(r.y>=-10){d.drawCircle((int)r.x,(int)r.y,3,W);d.drawPixel((int)r.x-1,(int)r.y-1,W);}
      for(auto& s:shots)if(s.live)d.drawFastVLine((int)s.x,(int)s.y,3,W);
      d.drawTriangle((int)shipX,52,(int)shipX-5,60,(int)shipX+5,60,W);
      for(int i=0;i<lives;i++)d.fillRect(2+6*i,60,4,3,W);
    } else {
      if(reflex==WAITING){text(d,14,29,"WAIT...",2);text(d,0,49,String("Round ")+String(rounds+1)+"/3");}
      else if(reflex==PROMPT){text(d,18,20,dirName(prompt),2);text(d,0,48,"MOVE STICK NOW");}
      else {text(d,4,19,String(reactionMs)+"ms",2);text(d,0,46,"Correct!");}
    }
  }
};


constexpr uint8_t SDA_PIN=8, SCL_PIN=9, JOY_X=4, JOY_Y=5, JOY_SW=6, IR_PIN=11;
constexpr uint8_t OLED_ADDR=0x3C;
constexpr bool INVERT_X=false, INVERT_Y=false; // Change if joystick is reversed.
constexpr int DEADZONE=650, MAX_RESULTS=40;
constexpr uint16_t W=128, H=64;
Adafruit_SSD1306 oled(W,H,&Wire,-1);
PulseArcade arcade;
bool gameExitGate=false;
constexpr uint16_t ON=SSD1306_WHITE, OFF=SSD1306_BLACK;

enum App : int { BLE=0, WIFI, INFRARED, SIGNAL, INFO, MONITOR, CHANNELS, GRAPH, TERMINAL, SETTINGS, GAMES, APP_COUNT };
enum Action : int { NONE=0, UP, DOWN, LEFT, RIGHT, CLICK };
const char* appName[]={"Bluetooth LE","Wi-Fi","Infrared","Signal meter","Device info","Packet monitor","Channel scan","Signal graph","BLE terminal","Settings","Games"};
const char* appDesc[]={"Nearby devices","Nearby Wi-Fi","IR toolkit","Wi-Fi RSSI","About PULSE","Live RX stats","2.4 GHz activity","Live Wi-Fi RSSI","Bluetooth text","Display & control","Six original games"};
struct ScanRow { char name[40]; int rssi; int channel; uint8_t bssid[6]; };
struct ScanDone { int count; bool error; };
ScanRow rows[MAX_RESULTS];
QueueHandle_t jobs=nullptr, done=nullptr;

int page=-1, item=0, count=0;
int centerX=2048, centerY=2048;
bool busy=false, scanError=false, dimmed=false;
int scanType=-1, resultsType=-1;
uint32_t scanStarted=0, lastInput=0, lastFrame=0;
bool irSeen=false;
uint32_t irCount=0, irLast=0;
uint8_t previous[W*H/8], target[W*H/8], lastSent[W*H/8];
bool haveSent=false, cardSlide=false;
bool animating=false;
int slideDir=1;
uint32_t animStart=0;
constexpr uint32_t ANIM_MS=240;
bool bleReady=false;
struct UiSettings { uint8_t brightness, timeoutIndex, animate, invert, flipX, flipY; };
UiSettings ui={2,2,1,0,0,0};
constexpr uint32_t dimTimeouts[]={0,15000,30000,60000};
Preferences uiPrefs;
bool uiPrefsReady=false;
void applyDisplay();
void openGraph();
void graphView();
void handleGraph(Action a);
void pollGraph();
void graphSample();
void pollTerminal();
void terminalView();
void handleTerminal(Action a);
void stopTerminal();
void terminalSerial(const char* command);
void settingsView();
void handleSettings(Action a);
void pollSettings();
void loadUI();
Action getAction();
void handle(Action a);

void txt(int x,int y,const String& s,uint8_t size=1,uint16_t color=ON) {
  oled.setTextSize(size);
  oled.setTextColor(color);
  oled.setCursor(x,y);
  oled.print(s);
}
String clipped(const String& s,int n) {
  if ((int)s.length()<=n) return s;
  return n>1 ? s.substring(0,n-1)+"~" : s.substring(0,n);
}
void transition(int direction) {
  if(!ui.animate) {animating=false;cardSlide=false;return;}
  memcpy(previous,oled.getBuffer(),sizeof(previous));
  slideDir=direction>=0?1:-1;
  animStart=millis();
  animating=true;cardSlide=false;
}
void cardTransition(int direction) { transition(direction); cardSlide=true; }
void header(const String& title) {
  txt(0,0,title);
  oled.drawFastHLine(0,10,W,ON);
}
void footer(const String& line) {
  oled.drawFastHLine(0,53,W,ON);
  txt(0,56,line);
}
void signalBars(int x,int y,int rssi) {
  int levels=constrain(map(rssi,-100,-40,0,5),0,5);
  for (int i=0;i<5;i++) {
    int h=4+i*3;
    if (i<levels) oled.fillRect(x+i*5,y-h,3,h,ON);
    else oled.drawRect(x+i*5,y-h,3,h,ON);
  }
}
void icon(int a,int x,int y) {
  if(a==BLE) {
    oled.drawLine(x+13,y+2,x+13,y+28,ON);
    oled.drawLine(x+13,y+2,x+22,y+10,ON);
    oled.drawLine(x+22,y+10,x+5,y+24,ON);
    oled.drawLine(x+13,y+28,x+22,y+20,ON);
    oled.drawLine(x+22,y+20,x+5,y+6,ON);
  } else if(a==WIFI) {
    for(int r=6;r<=22;r+=8)
      for(int d=215;d<=325;d+=5) {
        float rad=d*0.0174532925f;
        oled.drawPixel(x+15+(int)roundf(cosf(rad)*r),y+26+(int)roundf(sinf(rad)*r),ON);
      }
    oled.fillCircle(x+15,y+26,2,ON);
  } else if(a==INFRARED) {
    oled.fillRoundRect(x+2,y+8,9,17,2,ON);
    for(int r=7;r<=19;r+=6) {
      oled.drawLine(x+10+r,y+5,x+13+r/2,y+10,ON);
      oled.drawLine(x+13+r/2,y+10,x+13+r/2,y+23,ON);
      oled.drawLine(x+13+r/2,y+23,x+10+r,y+28,ON);
    }
  } else if(a==SIGNAL) {
    for(int i=0;i<4;i++) oled.fillRect(x+2+i*7,y+28-(7+i*6),5,7+i*6,ON);
  } else {
    oled.drawRoundRect(x+5,y+5,22,22,3,ON);
    oled.drawRect(x+10,y+10,12,12,ON);
    for(int i=0;i<4;i++) {
      oled.drawFastVLine(x+8+i*5,y+1,3,ON);
      oled.drawFastVLine(x+8+i*5,y+28,3,ON);
      oled.drawFastHLine(x+1,y+8+i*5,3,ON);
      oled.drawFastHLine(x+28,y+8+i*5,3,ON);
    }
  }
}
void splash() {
  uint32_t start=millis();
  while(millis()-start<1050) {
    uint32_t e=millis()-start;
    oled.clearDisplay();
    int pts[][2]={{9,20},{40,20},{47,8},{55,34},{64,12},{72,20},{119,20}};
    int progress=constrain((int)(e/80),0,6);
    for(int i=0;i<progress;i++)
      oled.drawLine(pts[i][0],pts[i][1],pts[i+1][0],pts[i+1][1],ON);
    if(progress<6) {
      int f=e%80;
      int x=pts[progress][0]+(pts[progress+1][0]-pts[progress][0])*f/80;
      int y=pts[progress][1]+(pts[progress+1][1]-pts[progress][1])*f/80;
      oled.drawLine(pts[progress][0],pts[progress][1],x,y,ON);
    }
    if(e>240) txt(34,38,"PULSE",2);
    if(e>600) txt(16,56,"WIRELESS 3.4 DEV");
    oled.display();
    delay(2);
  }
}
// The launcher groups tools by purpose; IR and Games already have menus.
const int wifiMenu[]={WIFI,SIGNAL,GRAPH,CHANNELS,MONITOR};
const int bleMenu[]={BLE,TERMINAL};
const int irMenu[]={INFRARED};
const int gameMenu[]={GAMES};
const int systemMenu[]={SETTINGS,INFO};
struct MenuGroup {
  const char* name;
  const int* apps;
  uint8_t size;
  bool direct;
};
const MenuGroup menuGroups[]={
  {"Wi-Fi",wifiMenu,5,false},
  {"Bluetooth",bleMenu,2,false},
  {"Infrared",irMenu,1,true},
  {"Games",gameMenu,1,true},
  {"System",systemMenu,2,false}
};
const int GROUP_COUNT=sizeof(menuGroups)/sizeof(menuGroups[0]);
static_assert(sizeof(wifiMenu)/sizeof(int)+sizeof(bleMenu)/sizeof(int)+
              sizeof(irMenu)/sizeof(int)+sizeof(gameMenu)/sizeof(int)+
              sizeof(systemMenu)/sizeof(int)==APP_COUNT,"Every app needs a menu entry");
int activeGroup=-1, groupChoice=0, toolChoice=0;
String menuToolName(int app) {
  if(app==WIFI) return "Network scanner";
  if(app==BLE) return "Device scanner";
  return appName[app];
}
void home() {
  bool root=activeGroup<0;
  int rows=root?GROUP_COUNT:menuGroups[activeGroup].size;
  int choice=root?groupChoice:toolChoice;
  header(root?String("PULSE"):String(menuGroups[activeGroup].name));
  if(root) txt(86,0,"3.4 DEV");
  else txt(104,0,String(choice+1)+"/"+String(rows));
  for(int i=0;i<rows;i++) {
    int y=12+8*i;
    if(i==choice) oled.fillRect(0,y-1,W,8,ON);
    uint16_t ink=i==choice?SSD1306_BLACK:ON;
    String label=root?String(menuGroups[i].name):menuToolName(menuGroups[activeGroup].apps[i]);
    txt(3,y,clipped(label,19),1,ink);
    txt(120,y,">",1,ink);
  }
  footer(root?"UP/DN     OK: Open":"LEFT: Back   OK: Open");
}
void scanView() {
  header(scanType==BLE?"BLE / scanning":"Wi-Fi / scanning");
  uint32_t t=millis()-scanStarted;
  for(int i=0;i<12;i++) {
    float a=i*0.5235988f;
    int x=21+(int)roundf(12*cosf(a));
    int y=31+(int)roundf(12*sinf(a));
    if(i==(int)((t/85)%12)) oled.fillCircle(x,y,3,ON);
    else oled.drawPixel(x,y,ON);
  }
  txt(40,23,"Listening...");
  txt(40,36,String(t/1000)+"s");
  footer("LEFT: back");
}
void resultsView() {
  static float meter=0;
  bool signal=page==SIGNAL;
  header(page==BLE?"BLE / results":signal?"Wi-Fi / signal":"Wi-Fi / results");
  if(busy) { meter=0;scanView(); return; }
  if(resultsType!=(page==BLE?BLE:WIFI) || scanError || count==0) {
    txt(1,23,scanError?"Scan unavailable":"No results");
    txt(1,35,"Click to scan");
    footer("LEFT: back");
    return;
  }
  ScanRow& r=rows[item];
  txt(0,15,clipped(String(r.name),21));
  if(signal) {
    txt(0,26,String(r.rssi)+" dBm");
    oled.drawRoundRect(0,38,128,11,2,ON);
    int bars=constrain(map(r.rssi,-100,-30,0,122),0,122);
    meter+=(bars-meter)*0.24f;
    if(fabsf(bars-meter)<0.5f) meter=bars;
    if(meter>=1) oled.fillRect(3,41,(int)roundf(meter),5,ON);
  } else {
    txt(0,27,String(r.rssi)+" dBm");
    signalBars(102,48,r.rssi);
    if(page==WIFI) txt(0,39,"CH "+String(r.channel));
    else txt(0,39,"BLE advertisement");
  }
  footer(String(item+1)+"/"+String(count)+"  ^v  OK:scan");
}
// ----- Infrared tools (receive only) -----
constexpr int IR_PULSES=160, IR_SLOTS=12, IR_HISTORY=8, IR_CONTROLS=5;
enum IrScreen { IR_MENU, IR_LIVE, IR_WAVE, IR_LIBRARY, IR_RECENT, IR_REMOTE, IR_TEST };
struct IrRecord {
  uint16_t id,address,command,bits,pulseCount;
  char protocol[16],name[20];
  uint16_t us[IR_PULSES];
};
struct RemoteKey { uint16_t id,address,command; bool used; };
struct RemoteConfig { uint32_t magic; RemoteKey keys[IR_CONTROLS]; bool enabled; };
struct SavedIR { uint32_t magic; uint8_t count; IrRecord records[IR_SLOTS]; };
Preferences irPrefs;
SavedIR irLibrary={};
RemoteConfig remoteConfig={};
IrRecord lastIR={}, historyIR[IR_HISTORY]={};
int historyCount=0, historyIndex=0, libIndex=0;
IrScreen irScreen=IR_MENU;
int irSelection=0, teachStep=-1;
bool irDetail=false, irDeleteConfirm=false, flashOK=false;
RemoteKey teachKeys[IR_CONTROLS]={};
const Action remoteActions[]={UP,DOWN,LEFT,RIGHT,CLICK};
const char* remoteLabels[]={"UP","DOWN","LEFT","RIGHT","SELECT"};
const char* irMenuNames[]={"Live decoder","Waveform","Saved remotes","Signal history","Remote control","Remote tester"};
const IrScreen irMenuPages[]={IR_LIVE,IR_WAVE,IR_LIBRARY,IR_RECENT,IR_REMOTE,IR_TEST};
char irNotice[22]="";
uint32_t noticeUntil=0, lastRemoteAction=0;
Action pendingRemote=NONE;
int waveZoom=0;
float irHighlight=14.0f;
// Explicit declarations for the Arduino sketch preprocessor.
bool sameIR(const IrRecord& a,const IrRecord& b);
bool keyMatches(const RemoteKey& key,const IrRecord& rec);
void saveRecord(const IrRecord& rec);
const IrRecord& historyAt(int i);
void irRecordView(const IrRecord& r);
void drawWave(const IrRecord& rec);
bool handleIR(Action a);
void setNotice(const char* value) {
  snprintf(irNotice,sizeof(irNotice),"%s",value);
  noticeUntil=millis()+1400;
}
bool noticeActive() { return (int32_t)(noticeUntil-millis())>0; }
bool storeLibrary() {
  return flashOK && irPrefs.putBytes("library",&irLibrary,sizeof(irLibrary))==sizeof(irLibrary);
}
bool storeRemote() {
  return flashOK && irPrefs.putBytes("remote",&remoteConfig,sizeof(remoteConfig))==sizeof(remoteConfig);
}
void loadIR() {
  flashOK=irPrefs.begin("pulseir",false);
  if(!flashOK || irPrefs.getBytesLength("library")!=sizeof(irLibrary) ||
     irPrefs.getBytes("library",&irLibrary,sizeof(irLibrary))!=sizeof(irLibrary) ||
     irLibrary.magic!=0x49523331 || irLibrary.count>IR_SLOTS) {
    memset(&irLibrary,0,sizeof(irLibrary));irLibrary.magic=0x49523331;
  }
  for(int i=0;i<irLibrary.count;i++) {
    auto& r=irLibrary.records[i];
    r.protocol[sizeof(r.protocol)-1]=0;r.name[sizeof(r.name)-1]=0;
    r.pulseCount=min((int)r.pulseCount,IR_PULSES);
  }
  if(!flashOK || irPrefs.getBytesLength("remote")!=sizeof(remoteConfig) ||
     irPrefs.getBytes("remote",&remoteConfig,sizeof(remoteConfig))!=sizeof(remoteConfig) ||
     remoteConfig.magic!=0x52433331) {
    memset(&remoteConfig,0,sizeof(remoteConfig));remoteConfig.magic=0x52433331;
  }
}
bool sameIR(const IrRecord& a,const IrRecord& b) {
  return a.id!=UNKNOWN && a.id==b.id && a.address==b.address && a.command==b.command;
}
bool keyMatches(const RemoteKey& key,const IrRecord& rec) {
  return key.used && key.id==rec.id && key.address==rec.address && key.command==rec.command;
}
void saveRecord(const IrRecord& rec) {
  if(!rec.pulseCount && !rec.bits) {setNotice("No signal yet");return;}
  for(int i=0;i<irLibrary.count;i++) {
    if(sameIR(rec,irLibrary.records[i])) {setNotice("Already saved");return;}
  }
  if(irLibrary.count>=IR_SLOTS) {setNotice("Library full");return;}
  auto& slot=irLibrary.records[irLibrary.count];
  slot=rec;snprintf(slot.name,sizeof(slot.name),"IR %02d",irLibrary.count+1);
  irLibrary.count++;
  if(!storeLibrary()) {irLibrary.count--;setNotice("Flash save failed");return;}
  libIndex=irLibrary.count-1;setNotice("Saved to flash");
}
void deleteSelectedIR() {
  if(libIndex<0 || libIndex>=irLibrary.count) return;
  IrRecord backup=irLibrary.records[libIndex];
  for(int i=libIndex;i+1<irLibrary.count;i++) irLibrary.records[i]=irLibrary.records[i+1];
  irLibrary.count--;
  if(!storeLibrary()) {
    for(int i=irLibrary.count;i>libIndex;i--) irLibrary.records[i]=irLibrary.records[i-1];
    irLibrary.records[libIndex]=backup;irLibrary.count++;
    setNotice("Delete failed");return;
  }
  libIndex=constrain(libIndex,0,max(0,(int)irLibrary.count-1));
  irDetail=false;setNotice("Deleted");
}
const IrRecord& historyAt(int i) {return historyIR[constrain(i,0,IR_HISTORY-1)];}
void irFooter(const String& normal) {
  if(noticeActive()) {
    oled.fillRect(0,53,128,11,ON);
    txt(2,56,irNotice,1,OFF);
  } else footer(normal);
}
void rxBadge() {
  if(irSeen && millis()-irLast<500) {
    int r=2+(millis()-irLast)/120;
    oled.drawCircle(122,5,r,ON);
    oled.fillCircle(122,5,1,ON);
  }
}
void irWaiting(const String& title) {
  uint32_t phase=(millis()/100)%12;
  for(int i=0;i<12;i++) {
    float a=i*0.52359878f;
    int x=19+(int)roundf(cosf(a)*10),y=32+(int)roundf(sinf(a)*10);
    if(i==phase) oled.fillCircle(x,y,2,ON);else oled.drawPixel(x,y,ON);
  }
  txt(40,23,title);
  txt(40,36,"Aim your remote");
}
void irRecordView(const IrRecord& r) {
  txt(0,15,clipped(String(r.protocol),20));
  txt(0,25,"ADDR 0x"+String(r.address,HEX));
  txt(0,35,"CMD  0x"+String(r.command,HEX));
  txt(0,45,String(r.bits)+" bits / "+String(r.pulseCount)+" pulses");
}
void drawWave(const IrRecord& rec) {
  uint32_t total=0;
  for(int i=0;i<rec.pulseCount;i++) total+=rec.us[i];
  if(!total) {irWaiting("Waiting...");return;}
  // Zoom into the start of the captured envelope; never imply carrier measurement.
  uint32_t span=max((uint32_t)1,total/(1u<<waveZoom));
  const int x0=3,x1=124,yHigh=24,yLow=40;
  for(int x=x0;x<=x1;x+=15) oled.drawPixel(x,45,ON);
  uint32_t revealAge=millis()-irLast;
  int visible=x0+min(121,(int)(revealAge/2));
  int prevX=x0,prevY=yHigh;
  uint32_t sum=0;
  for(int i=0;i<rec.pulseCount && sum<span;i++) {
    int y=i%2?yLow:yHigh;
    if(prevX<=visible) oled.drawLine(prevX,prevY,prevX,y,ON);
    sum+=rec.us[i];
    int x=x0+(int)((uint64_t)min(sum,span)*(x1-x0)/span);
    if(prevX<=visible) oled.drawLine(prevX,y,min(x,visible),y,ON);
    if(x>visible || x>=x1) break;
    prevX=x;prevY=y;
  }
  txt(0,15,clipped(String(rec.protocol),12));
  txt(78,15,String(span/1000)+"ms");
  txt(0,45,String(rec.pulseCount)+" pulses  "+String(1<<waveZoom)+"x");
}
void irView() {
  if(irScreen==IR_MENU) {
    header("INFRARED");rxBadge();
    int first=constrain(irSelection-1,0,2);
    float yGoal=14+(irSelection-first)*9;
    irHighlight+=(yGoal-irHighlight)*0.42f;
    if(fabsf(yGoal-irHighlight)<0.55f) irHighlight=yGoal;
    int hy=(int)roundf(irHighlight);
    oled.fillRoundRect(0,hy,124,9,2,ON);
    for(int row=0;row<4;row++) {
      int idx=first+row,y=14+row*9;
      bool covered=abs(y-hy)<=4;
      txt(3,y+1,irMenuNames[idx],1,covered?OFF:ON);
    }
    oled.drawFastVLine(126,14,36,ON);
    oled.fillRect(125,14+first*6,3,22,ON);
    irFooter("^v browse  OK open");return;
  }
  if(irScreen==IR_LIVE) {
    header("IR / live decoder");rxBadge();
    if(!irSeen) irWaiting("Listening...");
    else irRecordView(lastIR);
    irFooter("OK save  LEFT back");
  } else if(irScreen==IR_WAVE) {
    header("IR / waveform");rxBadge();
    if(!irSeen) irWaiting("Listening...");
    else drawWave(lastIR);
    irFooter("^v zoom  OK save");
  } else if(irScreen==IR_LIBRARY || irScreen==IR_RECENT) {
    bool saved=irScreen==IR_LIBRARY;
    int n=saved?irLibrary.count:historyCount;
    int index=saved?libIndex:historyIndex;
    header(saved?"IR / saved library":"IR / recent signals");
    if(!n) {
      txt(2,23,saved?"No saved signals":"No signals yet");
      txt(2,35,saved?"Use Live > OK":"Aim your remote");
      irFooter("LEFT back");return;
    }
    const IrRecord& r=saved?irLibrary.records[index]:historyAt(index);
    if(irDeleteConfirm) {
      txt(0,18,"Delete this signal?");
      txt(0,32,clipped(String(r.name),20));
      irFooter("OK delete  LEFT no");return;
    }
    if(irDetail) {
      if(saved) {oled.fillRect(0,0,128,9,OFF);txt(0,0,clipped(String(r.name),20));}
      irRecordView(r);
      irFooter(saved?"OK delete  LEFT back":"OK save  LEFT back");return;
    }
    oled.fillRect(0,0,128,9,OFF);
    txt(0,0,String(saved?"SAVED ":"HISTORY ")+String(index+1)+"/"+String(n));
    int first=constrain(index-1,0,max(0,n-3));
    for(int j=0;j<3 && first+j<n;j++) {
      int k=first+j,y=15+j*12;
      const auto& entry=saved?irLibrary.records[k]:historyAt(k);
      String line=saved?String(entry.name):String(entry.protocol)+"  "+String(entry.command,HEX);
      if(k==index) {oled.fillRoundRect(0,y,128,11,2,ON);txt(3,y+2,clipped(line,20),1,OFF);}
      else txt(3,y+2,clipped(line,20));
    }
    irFooter("^v browse  OK open");
  } else if(irScreen==IR_REMOTE) {
    header("IR / remote setup");
    if(teachStep>=0) {
      txt(0,15,"Press remote key:");
      txt(4,26,remoteLabels[teachStep],2);
      oled.drawRoundRect(0,45,128,7,2,ON);
      if(teachStep) oled.fillRect(2,47,124*teachStep/IR_CONTROLS,3,ON);
      irFooter("LEFT cancel");
    } else {
      txt(0,16,remoteConfig.enabled?"Remote: ON":"Remote: OFF");
      txt(0,28,"OK learn 5 buttons");
      txt(0,40,"RIGHT toggle");
      irFooter("LEFT back");
    }
  } else {
    header("IR / remote tester");
    bool active=irSeen && millis()-irLast<650;
    int r=active?9+(int)((millis()-irLast)/100):9;
    oled.drawCircle(19,33,r,ON);
    if(active) {oled.drawLine(13,33,17,37,ON);oled.drawLine(17,37,25,28,ON);}
    else oled.drawCircle(19,33,2,ON);
    txt(40,23,active?"SIGNAL RX":"Waiting...");
    txt(40,36,"Total "+String(irCount));
    irFooter("OK reset  LEFT back");
  }
}
bool handleIR(Action a) {
  if(irScreen==IR_MENU) {
    if(a==LEFT) return false;
    if(a==UP || a==DOWN) irSelection=(irSelection+(a==DOWN?1:5))%6;
    else if(a==CLICK || a==RIGHT) {
      transition(1);irScreen=irMenuPages[irSelection];
      irDetail=false;irDeleteConfirm=false;teachStep=-1;
    }
    return true;
  }
  if(a==LEFT) {
    if(teachStep>=0) teachStep=-1;
    else if(irDeleteConfirm) irDeleteConfirm=false;
    else if(irDetail) irDetail=false;
    else {transition(-1);irScreen=IR_MENU;}
    return true;
  }
  if(irScreen==IR_LIVE || irScreen==IR_WAVE) {
    if(irScreen==IR_WAVE && (a==UP || a==DOWN)) waveZoom=constrain(waveZoom+(a==UP?1:-1),0,3);
    else if(a==CLICK && irSeen) saveRecord(lastIR);
  } else if(irScreen==IR_LIBRARY || irScreen==IR_RECENT) {
    bool saved=irScreen==IR_LIBRARY;int& index=saved?libIndex:historyIndex;
    int n=saved?irLibrary.count:historyCount;
    if(n && !irDetail && (a==UP || a==DOWN)) index=(index+(a==DOWN?1:n-1))%n;
    if(n && (a==CLICK || a==RIGHT)) {
      if(irDeleteConfirm && a==CLICK) {deleteSelectedIR();irDeleteConfirm=false;}
      else if(!irDetail) irDetail=true;
      else if(a==CLICK && saved) irDeleteConfirm=true;
      else if(a==CLICK) saveRecord(historyAt(index));
    }
  } else if(irScreen==IR_REMOTE && teachStep<0) {
    if(a==CLICK) {memset(teachKeys,0,sizeof(teachKeys));teachStep=0;lastRemoteAction=millis();}
    else if(a==RIGHT) {
      bool ready=true;for(auto& k:remoteConfig.keys) if(!k.used) ready=false;
      if(!ready) setNotice("Learn keys first");
      else {
        bool old=remoteConfig.enabled;remoteConfig.enabled=!old;
        if(!storeRemote()) {remoteConfig.enabled=old;setNotice("Flash save failed");}
      }
    }
  } else if(irScreen==IR_TEST && a==CLICK) {irCount=0;irSeen=false;}
  return true;
}
void irSerial(const char* command) {
  if(strcmp(command,"IRLIST")==0) {
    for(int i=0;i<irLibrary.count;i++) {
      auto& r=irLibrary.records[i];
      Serial.printf("%d: %s %s %04x %04x\n",i+1,r.name,r.protocol,r.address,r.command);
    }
  } else if(strncmp(command,"IRNAME ",7)==0) {
    char* end=nullptr;long slot=strtol(command+7,&end,10);
    while(end && *end==' ') end++;
    if(slot<1 || slot>irLibrary.count || !end || !*end) {Serial.println("IRNAME <slot> <name>");return;}
    auto& r=irLibrary.records[slot-1];char old[sizeof(r.name)];memcpy(old,r.name,sizeof(old));
    snprintf(r.name,sizeof(r.name),"%s",end);
    if(!storeLibrary()) {memcpy(r.name,old,sizeof(old));Serial.println("Save failed");}
    else Serial.println("Renamed");
  } else if(strncmp(command,"IRRAW",5)==0) {
    int slot=atoi(command+5);
    if(slot<0 || slot>irLibrary.count) {Serial.println("Invalid slot");return;}
    const auto& r=slot?irLibrary.records[slot-1]:lastIR;
    Serial.printf("%s address=%04x command=%04x bits=%u, envelope us:\n",r.protocol,r.address,r.command,r.bits);
    for(int i=0;i<r.pulseCount;i++) Serial.printf("%s%u",i?",":"",r.us[i]);
    Serial.println();
  }
}
void pollIR() {
  if(!IrReceiver.decode()) return;
  auto& d=IrReceiver.decodedIRData;
  if(!(d.flags & IRDATA_FLAGS_IS_REPEAT) && !(d.flags & IRDATA_FLAGS_WAS_OVERFLOW)) {
    lastIR={};
    lastIR.id=(uint16_t)d.protocol;lastIR.address=d.address;lastIR.command=d.command;
    lastIR.bits=d.numberOfBits;
    const char* name=getProtocolString(d.protocol);
    snprintf(lastIR.protocol,sizeof(lastIR.protocol),"%s",name?name:"Unknown");
    // IRremote 4.6.1+: rawbuf[1] begins with a mark; index 0 is skipped.
    int len=min((int)IrReceiver.irparams.rawlen-1,IR_PULSES);
    lastIR.pulseCount=max(0,len);
    for(int i=0;i<lastIR.pulseCount;i++) {
      uint32_t value=(uint32_t)IrReceiver.irparams.rawbuf[i+1]*MICROS_PER_TICK;
      lastIR.us[i]=min((uint32_t)65535,value);
    }
    irCount++;irSeen=true;irLast=millis();
    if(page==INFRARED) lastInput=millis();
    // RAM history (most recent at index zero).
    if(!historyCount || !sameIR(lastIR,historyIR[0])) {
      for(int i=min(historyCount,IR_HISTORY-1);i>0;i--) historyIR[i]=historyIR[i-1];
      historyIR[0]=lastIR;historyCount=min(historyCount+1,IR_HISTORY);
      historyIndex=constrain(historyIndex,0,historyCount-1);
    }
    if(page==INFRARED && irScreen==IR_REMOTE && teachStep>=0) {
      if(lastIR.id==UNKNOWN) setNotice("Unknown protocol");
      else if(millis()-lastRemoteAction>=250) {
        bool duplicate=false;for(int i=0;i<teachStep;i++) if(keyMatches(teachKeys[i],lastIR)) duplicate=true;
        if(duplicate) setNotice("Use a different key");
        else {
          teachKeys[teachStep++]={lastIR.id,lastIR.address,lastIR.command,true};
          lastRemoteAction=millis();
          if(teachStep==IR_CONTROLS) {
            RemoteConfig backup=remoteConfig;
            memcpy(remoteConfig.keys,teachKeys,sizeof(teachKeys));remoteConfig.enabled=true;
            teachStep=-1;
            if(storeRemote()) setNotice("Remote ready");
            else {remoteConfig=backup;setNotice("Flash save failed");}
          }
        }
      }
    } else if(remoteConfig.enabled && (page!=INFRARED || irScreen==IR_MENU) &&
              millis()-lastRemoteAction>=180) {
      for(int i=0;i<IR_CONTROLS;i++) if(keyMatches(remoteConfig.keys[i],lastIR)) {
        pendingRemote=remoteActions[i];lastRemoteAction=millis();break;
      }
    }
  }
  IrReceiver.resume();
}

void infoView() {
  header("PULSE / system");
  txt(0,15,"ESP32-S3  "+String(ESP.getCpuFreqMHz())+" MHz");
  txt(0,26,"Flash "+String(ESP.getFlashChipSize()/1048576)+" MB");
  txt(0,37,"Heap  "+String(ESP.getFreeHeap()/1024)+" KB");
  txt(0,45,"IR RX  /  2.4 GHz");
  footer("LEFT: back");
}
// ----- Aggregate Wi-Fi activity monitor -----
struct Traffic { uint32_t management,data,control,total; };
Traffic traffic={};
portMUX_TYPE monitorMux=portMUX_INITIALIZER_UNLOCKED;
volatile bool monitorRunning=false;
int monitorChannel=1;
uint32_t channelActivity[11]={};
uint32_t dwellStart=0,sampleStart=0,lastTotal=0,packetRate=0;
bool monitorError=false;

Traffic trafficSnapshot();
Traffic trafficSnapshot() {
  portENTER_CRITICAL(&monitorMux);
  Traffic t=traffic;
  portEXIT_CRITICAL(&monitorMux);
  return t;
}
void rxMonitor(void* buf,wifi_promiscuous_pkt_type_t type) {
  if(!buf || type==WIFI_PKT_MISC) return;
  auto* packet=(wifi_promiscuous_pkt_t*)buf;
  if(packet->rx_ctrl.rx_state!=0 || packet->rx_ctrl.sig_len<4) return;
  portENTER_CRITICAL(&monitorMux);
  if(monitorRunning) {
    traffic.total++;
    if(type==WIFI_PKT_MGMT) traffic.management++;
    else if(type==WIFI_PKT_DATA) traffic.data++;
    else if(type==WIFI_PKT_CTRL) traffic.control++;
  }
  portEXIT_CRITICAL(&monitorMux);
}
void stopMonitor() {
  portENTER_CRITICAL(&monitorMux);
  monitorRunning=false;
  portEXIT_CRITICAL(&monitorMux);
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_OFF);
}
bool startMonitor(int channel) {
  if(busy) return false;
  monitorError=false;
  if(!WiFi.mode(WIFI_STA)) {monitorError=true;return false;}
  // Prevent automatic association; this tool only listens.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false,false);
  wifi_promiscuous_filter_t filter={};
  filter.filter_mask=WIFI_PROMIS_FILTER_MASK_MGMT|WIFI_PROMIS_FILTER_MASK_DATA|WIFI_PROMIS_FILTER_MASK_CTRL;
  if(esp_wifi_set_promiscuous_filter(&filter)!=ESP_OK ||
     esp_wifi_set_promiscuous_rx_cb(rxMonitor)!=ESP_OK ||
     esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK) {
    monitorError=true;stopMonitor();return false;
  }
  monitorChannel=channel;
  portENTER_CRITICAL(&monitorMux);
  traffic={};
  monitorRunning=true;
  portEXIT_CRITICAL(&monitorMux);
  if(esp_wifi_set_promiscuous(true)!=ESP_OK) {
    monitorError=true;stopMonitor();return false;
  }
  memset(channelActivity,0,sizeof(channelActivity));
  dwellStart=sampleStart=millis();lastTotal=packetRate=0;
  return true;
}
void setMonitorChannel(int next) {
  if(esp_wifi_set_channel(next,WIFI_SECOND_CHAN_NONE)==ESP_OK) monitorChannel=next;
  else monitorError=true;
}
void pollMonitor() {
  if(!monitorRunning) return;
  uint32_t now=millis();
  Traffic t=trafficSnapshot();
  if(page==CHANNELS && now-dwellStart>=500) {
    channelActivity[monitorChannel-1]=(t.total-lastTotal)*1000/(now-dwellStart);
    setMonitorChannel(monitorChannel%11+1);
    dwellStart=now;lastTotal=t.total;
  } else if(page==MONITOR && now-sampleStart>=1000) {
    packetRate=(t.total-lastTotal)*1000/(now-sampleStart);
    sampleStart=now;lastTotal=t.total;
  }
}
void monitorView() {
  header(page==CHANNELS?"CHANNEL ACTIVITY":"PACKET MONITOR");
  if(monitorError || !monitorRunning) {
    txt(2,23,"Monitor stopped");
    txt(2,35,"Click to start");
    footer("LEFT: back");return;
  }
  Traffic t=trafficSnapshot();
  if(page==MONITOR) {
    txt(0,14,"CH "+String(monitorChannel)+"   "+String(packetRate)+"/s");
    txt(0,25,"MGMT "+String(t.management));
    txt(0,35,"DATA "+String(t.data));
    txt(0,45,"CTRL "+String(t.control));
    footer("^v channel  OK stop");
  } else {
    uint32_t maximum=0;
    for(int i=0;i<11;i++) if(channelActivity[i]>maximum) maximum=channelActivity[i];
    for(int i=0;i<11;i++) {
      int h=channelActivity[i]?max(1,(int)((uint64_t)channelActivity[i]*26/max((uint32_t)1,maximum))):0;
      if(h) oled.fillRect(2+i*11,45-h,8,h,ON);
      if(i+1==monitorChannel) oled.drawFastHLine(2+i*11,48,8,ON);
    }
    txt(0,14,"Peak "+String(maximum)+"/s");
    footer("CH1-11   OK stop");
  }
}
// ----- Software-only 3.2 tools -----

// Graph data is volatile and tracks one selected local Wi-Fi access point.
constexpr int GRAPH_POINTS=60;
int16_t graphSamples[GRAPH_POINTS];
int graphUsed=0;
bool graphSelected=false, graphPaused=false;
uint8_t graphTarget[6]={};
char graphName[40]={};
uint32_t nextGraphScan=0;
bool startScan(int type);
void graphAppend(int rssi) {
  if(graphUsed<GRAPH_POINTS) graphSamples[graphUsed++]=rssi;
  else {
    memmove(graphSamples,graphSamples+1,(GRAPH_POINTS-1)*sizeof(graphSamples[0]));
    graphSamples[GRAPH_POINTS-1]=rssi;
  }
}
void openGraph() {
  graphSelected=false;graphPaused=false;graphUsed=0;item=0;
  startScan(WIFI);
}
void graphSample() {
  if(page!=GRAPH || !graphSelected) return;
  int rssi=-127; // Missing observation: draw a gap, not a fake signal.
  for(int i=0;i<count;i++) {
    if(memcmp(rows[i].bssid,graphTarget,6)==0) {rssi=rows[i].rssi;break;}
  }
  graphAppend(rssi);nextGraphScan=millis()+2500;
}
void pollGraph() {
  if(page==GRAPH && graphSelected && !graphPaused && !busy &&
     (int32_t)(millis()-nextGraphScan)>=0) {
    if(!startScan(WIFI)) nextGraphScan=millis()+2500;
  }
}
void handleGraph(Action a) {
  if(!graphSelected) {
    if(busy) return;
    if(count && (a==UP || a==DOWN)) item=(item+(a==DOWN?1:count-1))%count;
    else if(a==CLICK || a==RIGHT) {
      if(!count || scanError) {startScan(WIFI);return;}
      memcpy(graphTarget,rows[item].bssid,6);
      snprintf(graphName,sizeof(graphName),"%s",rows[item].name);
      graphUsed=0;graphAppend(rows[item].rssi);
      graphSelected=true;graphPaused=false;nextGraphScan=millis()+2500;
      transition(1);
    }
  } else if(a==CLICK || a==RIGHT) {
    graphPaused=!graphPaused;nextGraphScan=millis();
  }
}
void graphView() {
  header("WI-FI / LIVE RSSI");
  if(!graphSelected) {
    if(busy) {scanView();return;}
    if(!count || scanError) {
      txt(1,23,"No results");footer("OK scan  LEFT back");return;
    }
    txt(1,15,"Select your AP");
    txt(1,28,clipped(String(rows[item].name),21));
    txt(1,40,String(rows[item].rssi)+" dBm   "+String(item+1)+"/"+String(count));
    footer("^v browse  OK track");return;
  }
  txt(1,14,clipped(String(graphName),15));
  if(graphUsed && graphSamples[graphUsed-1]!=-127)
    txt(94,14,String(graphSamples[graphUsed-1]));
  else txt(99,14,"--");
  for(int y=24;y<=48;y+=6) for(int x=2;x<126;x+=7) oled.drawPixel(x,y,ON);
  int px=-1,py=0;
  for(int i=0;i<graphUsed;i++) {
    int x=3+(GRAPH_POINTS-graphUsed+i)*2;
    if(graphSamples[i]==-127) {px=-1;continue;}
    int y=constrain(map(graphSamples[i],-100,-30,48,23),23,48);
    if(px>=0) oled.drawLine(px,py,x,y,ON);
    else oled.drawPixel(x,y,ON);
    px=x;py=y;
  }
  if(busy && !graphPaused) oled.fillCircle(125,5,1,ON);
  footer(graphPaused?"Paused  OK resume":"dBm  OK pause <back");
}

// Bluetooth text terminal, a local Nordic UART GATT *peripheral*.
// Explicit activation only. Incoming bytes are displayed as text, never executed.
static const char* UART_SERVICE="6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
static const char* UART_RX="6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
static const char* UART_TX="6E400003-B5A3-F393-E0A9-E50E24DCCA9E";
BLEServer* termServer=nullptr;
BLECharacteristic* termTx=nullptr;
QueueHandle_t termInbox=nullptr;
struct TerminalMessage {char line[21];};
std::atomic<bool> termActive{false},termConnected{false},termRestart{false};
char termLine[21]="";
char termStatus[22]="";
int termPreset=0;
const char* termPresets[]={"Hello from PULSE","PING","READY","Thank you"};
constexpr int TERM_PRESETS=4;
class PulseServerCallbacks:public BLEServerCallbacks {
  void onConnect(BLEServer* server) override {
    if(!termActive.load()) {server->disconnect(server->getConnId());return;}
    termConnected.store(true);termRestart.store(false);
  }
  void onDisconnect(BLEServer*) override {
    termConnected.store(false);
    if(termActive.load()) termRestart.store(true);
  }
};
class PulseRxCallbacks:public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* characteristic) override {
    if(!termActive.load() || !termInbox) return;
    auto value=characteristic->getValue();
    TerminalMessage m={};
    int n=min((int)value.length(),20);
    for(int i=0;i<n;i++) {
      unsigned char c=value[i];
      m.line[i]=(c>=32 && c<127)?(char)c:' ';
    }
    xQueueOverwrite(termInbox,&m);
  }
};
PulseServerCallbacks termServerCallbacks;
PulseRxCallbacks termRxCallbacks;
bool startTerminal() {
  if(busy) return false;
  if(!termInbox) termInbox=xQueueCreate(1,sizeof(TerminalMessage));
  if(!termInbox) {snprintf(termStatus,sizeof(termStatus),"Queue unavailable");return false;}
  if(!bleReady) {BLEDevice::init("PULSE");bleReady=true;}
  if(!termServer) {
    termServer=BLEDevice::createServer();
    if(!termServer) return false;
    termServer->setCallbacks(&termServerCallbacks);
    BLEService* service=termServer->createService(UART_SERVICE);
    termTx=service->createCharacteristic(UART_TX,BLECharacteristic::PROPERTY_NOTIFY);
    termTx->addDescriptor(new BLE2902());
    BLECharacteristic* rx=service->createCharacteristic(UART_RX,BLECharacteristic::PROPERTY_WRITE|BLECharacteristic::PROPERTY_WRITE_NR);
    rx->setCallbacks(&termRxCallbacks);
    service->start();
    BLEDevice::getAdvertising()->addServiceUUID(UART_SERVICE);
  }
  if(!termTx) return false;
  xQueueReset(termInbox);termLine[0]=0;termStatus[0]=0;
  termRestart.store(false);termActive.store(true);
  BLEDevice::getAdvertising()->start();
  return true;
}
void stopTerminal() {
  termActive.store(false);termRestart.store(false);
  if(bleReady && termServer) {
    BLEDevice::getAdvertising()->stop();
    if(termConnected.load()) termServer->disconnect(termServer->getConnId());
  }
  termConnected.store(false);termLine[0]=0;
}
void terminalSend(const char* input) {
  if(!termActive.load() || !termConnected.load() || !termTx) {
    snprintf(termStatus,sizeof(termStatus),"No client");return;
  }
  char line[21]={};
  size_t n=min(strlen(input),(size_t)20);
  for(size_t i=0;i<n;i++) {
    unsigned char c=input[i];line[i]=(c>=32 && c<127)?(char)c:' ';
  }
  if(n) {
    termTx->setValue((uint8_t*)line,n);termTx->notify();
    snprintf(termStatus,sizeof(termStatus),"Sent %u bytes",(unsigned)n);
  }
}
void terminalSerial(const char* command) {
  if(page==TERMINAL && strncmp(command,"BLETEXT ",8)==0) terminalSend(command+8);
}
void pollTerminal() {
  if(page!=TERMINAL || !termActive.load()) return;
  if(termRestart.exchange(false) && !termConnected.load()) BLEDevice::getAdvertising()->start();
  TerminalMessage m;
  if(termInbox && xQueueReceive(termInbox,&m,0)==pdTRUE) {
    snprintf(termLine,sizeof(termLine),"%s",m.line);
    Serial.print("BLE RX: ");Serial.println(termLine);
    lastInput=millis();
  }
}
void terminalView() {
  header("BLE / TEXT UART");
  if(!termActive.load()) {
    txt(1,16,"Local text only");
    txt(1,28,"Not a secure channel");
    txt(1,40,termStatus[0]?termStatus:"OK enable NUS");
    footer("LEFT: back");return;
  }
  if(!termConnected.load()) {
    txt(1,17,"Waiting for client");
    txt(1,29,"Device: PULSE");
    txt(1,41,"Nordic UART");
    footer("OK stop  LEFT back");return;
  }
  txt(1,14,termLine[0]?clipped(String(termLine),20):"RX: waiting");
  txt(1,27,"> "+String(termPresets[termPreset]));
  txt(1,40,termStatus[0]?termStatus:"USB: BLETEXT ...");
  footer("^v text  OK send");
}
void handleTerminal(Action a) {
  if(a==UP || a==DOWN) termPreset=(termPreset+(a==DOWN?1:TERM_PRESETS-1))%TERM_PRESETS;
  else if(a==CLICK) {
    if(!termActive.load()) {
      if(!startTerminal()) snprintf(termStatus,sizeof(termStatus),"BLE unavailable");
    } else if(!termConnected.load()) stopTerminal();
    else terminalSend(termPresets[termPreset]);
  }
}

// Display and joystick preferences are saved locally, with no extra hardware.
int settingsIndex=0;
const char* settingNames[]={"Brightness","Dim timer","Animations","Invert OLED","Flip X","Flip Y","Calibrate"};
constexpr int SETTINGS_COUNT=7;
uint32_t calibrationAt=0,settingsNoticeUntil=0;
char settingsNotice[22]="";
void settingsMessage(const char* m) {
  snprintf(settingsNotice,sizeof(settingsNotice),"%s",m);
  settingsNoticeUntil=millis()+1500;
}
void loadUI() {
  uiPrefsReady=uiPrefs.begin("pulse-ui",false);
  if(uiPrefsReady && uiPrefs.getBytesLength("v1")==sizeof(ui)) {
    UiSettings candidate;
    if(uiPrefs.getBytes("v1",&candidate,sizeof(candidate))==sizeof(candidate) &&
       candidate.brightness<4 && candidate.timeoutIndex<4 &&
       candidate.animate<2 && candidate.invert<2 && candidate.flipX<2 && candidate.flipY<2) ui=candidate;
  }
}
void saveUI() {
  if(!uiPrefsReady || uiPrefs.putBytes("v1",&ui,sizeof(ui))!=sizeof(ui))
    settingsMessage("Not saved to flash");
  else settingsMessage("Saved");
}
void applyDisplay() {
  const uint8_t levels[]={32,96,160,255};
  oled.ssd1306_command(SSD1306_SETCONTRAST);
  oled.ssd1306_command(dimmed?0:levels[ui.brightness]);
  oled.invertDisplay(ui.invert!=0);
}
String settingValue(int i) {
  switch(i) {
    case 0:return String((ui.brightness+1)*25)+"%";
    case 1:return ui.timeoutIndex?String(dimTimeouts[ui.timeoutIndex]/1000)+"s":"Off";
    case 2:return ui.animate?"On":"Off";
    case 3:return ui.invert?"On":"Off";
    case 4:return ui.flipX?"On":"Off";
    case 5:return ui.flipY?"On":"Off";
    default:return "Run";
  }
}
void settingsView() {
  header("PULSE / SETTINGS");
  int start=constrain(settingsIndex-1,0,SETTINGS_COUNT-4);
  for(int i=0;i<4;i++) {
    int index=start+i,y=14+9*i;bool active=index==settingsIndex;
    if(active) oled.fillRoundRect(0,y,128,9,2,ON);
    uint16_t color=active?OFF:ON;
    txt(3,y+1,settingNames[index],1,color);
    String v=settingValue(index);txt(126-v.length()*6,y+1,v,1,color);
  }
  if(calibrationAt) footer("Release joystick...");
  else if((int32_t)(settingsNoticeUntil-millis())>0) footer(settingsNotice);
  else footer("^v browse  OK change");
}
void handleSettings(Action a) {
  if(a==UP || a==DOWN) settingsIndex=(settingsIndex+(a==DOWN?1:SETTINGS_COUNT-1))%SETTINGS_COUNT;
  else if(a==CLICK || a==RIGHT) {
    switch(settingsIndex) {
      case 0:ui.brightness=(ui.brightness+1)%4;break;
      case 1:ui.timeoutIndex=(ui.timeoutIndex+1)%4;break;
      case 2:ui.animate^=1;break;
      case 3:ui.invert^=1;break;
      case 4:ui.flipX^=1;break;
      case 5:ui.flipY^=1;break;
      case 6:calibrationAt=millis()+900;return;
    }
    applyDisplay();saveUI();
  }
}
void pollSettings() {
  if(calibrationAt && (int32_t)(millis()-calibrationAt)>=0) {
    int32_t sx=0,sy=0;
    for(int i=0;i<16;i++) {sx+=analogRead(JOY_X);sy+=analogRead(JOY_Y);}
    centerX=sx/16;centerY=sy/16;calibrationAt=0;
    settingsMessage("Recalibrated");
  }
}

void pollSerial() {
  static char command[64];static int used=0;
  while(Serial.available()) {
    char c=Serial.read();
    if(c=='\r' || c=='\n') {
      command[used]=0;
      if(strncmp(command,"BLETEXT ",8)==0) terminalSerial(command);
      else irSerial(command);
      used=0;
    } else if(used<(int)sizeof(command)-1) command[used++]=c;
  }
}

void render() {
  oled.clearDisplay();
  oled.setTextWrap(false);
  if(page<0) home();
  else if(page==INFRARED) irView();
  else if(page==INFO) infoView();
  else if(page==MONITOR || page==CHANNELS) monitorView();
  else if(page==GRAPH) graphView();
  else if(page==TERMINAL) terminalView();
  else if(page==SETTINGS) settingsView();
  else if(page==GAMES) arcade.draw(oled);
  else resultsView();

  // Horizontal smoothstep slide: both old and new screens are retained as
  // native page-major SSD1306 bitmaps. No extra I2C transfers per frame.
  if(animating) {
    uint32_t elapsed=millis()-animStart;
    if(elapsed>=ANIM_MS) animating=false;
    else {
      float t=(float)elapsed/ANIM_MS;
      float ease=t*t*(3.0f-2.0f*t);
      int margin=cardSlide?3:0, span=W-2*margin;
      int shift=constrain((int)(span*ease),0,span);
      memcpy(target,oled.getBuffer(),sizeof(target));
      uint8_t* out=oled.getBuffer();
      for(int p=0;p<H/8;p++) {
        if(cardSlide && (p<2 || p>5)) continue;
        int base=p*W+margin;
        if(slideDir>0) {
          memcpy(out+base,previous+base+shift,span-shift);
          memcpy(out+base+span-shift,target+base,shift);
        } else {
          memcpy(out+base,target+base+span-shift,shift);
          memcpy(out+base+shift,previous+base,span-shift);
        }
      }
      if(cardSlide) oled.drawRoundRect(0,14,128,37,5,ON);
    }
  }
  if(!haveSent || memcmp(lastSent,oled.getBuffer(),sizeof(lastSent))!=0) {
    memcpy(lastSent,oled.getBuffer(),sizeof(lastSent));haveSent=true;
    oled.display();
  }
}
void putRow(int index,const String& name,int rssi,int channel) {
  name.toCharArray(rows[index].name,sizeof(rows[index].name));
  rows[index].rssi=rssi;
  rows[index].channel=channel;
  memset(rows[index].bssid,0,6);
}
// Radio task owns the scan data while the UI shows an animated progress screen.
// Completion queue synchronizes access before the UI reads the array.
void radioWorker(void*) {
  for(;;) {
    int type;
    if(xQueueReceive(jobs,&type,portMAX_DELAY)!=pdTRUE) continue;
    ScanDone response={0,false};
    if(type==BLE) {
      if(!bleReady) { BLEDevice::init("PULSE"); bleReady=true; }
      BLEScan* scanner=BLEDevice::getScan();
      if(scanner) {
        scanner->setActiveScan(false);
        scanner->setInterval(100);
        scanner->setWindow(80);
        scanner->clearResults();
        BLEScanResults* found=scanner->start(4,false);
        if(found) {
          response.count=min((int)found->getCount(),MAX_RESULTS);
          for(int i=0;i<response.count;i++) {
            BLEAdvertisedDevice d=found->getDevice(i);
            String name=d.haveName()?String(d.getName().c_str()):String(d.getAddress().toString().c_str());
            putRow(i,name,d.getRSSI(),0);
          }
        } else response.error=true;
        scanner->clearResults();
      } else response.error=true;
    } else {
      WiFi.mode(WIFI_STA);
      // Passive network discovery only (no probe requests).
      int n=WiFi.scanNetworks(false,true,true,250);
      if(n<0) response.error=true;
      else {
        response.count=min(n,MAX_RESULTS);
        for(int i=0;i<response.count;i++) {
          String name=WiFi.SSID(i);
          putRow(i,name.length()?name:"(hidden network)",WiFi.RSSI(i),WiFi.channel(i));
          const uint8_t* address=WiFi.BSSID(i);
          if(address) memcpy(rows[i].bssid,address,6);
        }
      }
      WiFi.scanDelete();
      WiFi.mode(WIFI_OFF);
    }
    // Sort strongest first, without retaining a scan history.
    for(int i=1;i<response.count;i++) {
      ScanRow key=rows[i];
      int j=i-1;
      while(j>=0 && rows[j].rssi<key.rssi) {rows[j+1]=rows[j];j--;}
      rows[j+1]=key;
    }
    xQueueSend(done,&response,portMAX_DELAY);
  }
}
bool startScan(int type) {
  if(busy) return false;
  count=0; item=0; scanError=false;
  scanType=type; resultsType=type; scanStarted=millis();
  if(!jobs || !done || xQueueSend(jobs,&type,0)!=pdTRUE) {
    scanError=true; return false;
  }
  busy=true;
  return true;
}
void pollScan() {
  ScanDone r;
  if(busy && xQueueReceive(done,&r,0)==pdTRUE) {
    busy=false;
    count=r.count;
    item=0;
    scanError=r.error;
    if(page==GRAPH && graphSelected) graphSample();
    lastInput=millis();
  }
}
Action getAction() {
  static bool rawClick=false, stableClick=false;
  static uint32_t clickChanged=0;
  static Action held=NONE;
  static uint32_t nextRepeat=0;
  uint32_t now=millis();
  bool c=digitalRead(JOY_SW)==LOW;
  if(c!=rawClick) {rawClick=c;clickChanged=now;}
  if(rawClick!=stableClick && now-clickChanged>=25) {
    stableClick=rawClick;
    if(stableClick) return CLICK;
  }
  static int sx=centerX,sy=centerY;
  sx=(sx+analogRead(JOY_X))/2;sy=(sy+analogRead(JOY_Y))/2;
  int dx=(sx-centerX)*((INVERT_X^bool(ui.flipX))?-1:1);
  int dy=(sy-centerY)*((INVERT_Y^bool(ui.flipY))?-1:1);
  Action a=NONE;
  int threshold=held==NONE?DEADZONE:DEADZONE-150;
  if(abs(dx)>threshold || abs(dy)>threshold) {
    if(abs(dx)>abs(dy)) a=dx<0?LEFT:RIGHT;
    else a=dy<0?UP:DOWN;
  }
  // Release to center before repeating horizontal actions, so RIGHT opens
  // an app only once. Vertical navigation supports hold-to-scroll.
  if(a!=held) {
    held=a; nextRepeat=now+340;
    return a;
  }
  if((a==UP || a==DOWN) && (int32_t)(now-nextRepeat)>=0) {
    nextRepeat=now+240;return a;
  }
  return NONE;
}
void handle(Action a) {
  if(a==NONE) return;
  lastInput=millis();
  if(dimmed) {dimmed=false;applyDisplay();}
  if(page==INFRARED && handleIR(a)) return;
  if(page<0) {
    bool root=activeGroup<0;
    int rows=root?GROUP_COUNT:menuGroups[activeGroup].size;
    int& choice=root?groupChoice:toolChoice;
    if(a==UP || a==DOWN) {
      choice=(choice+(a==DOWN?1:rows-1))%rows;
    } else if(a==LEFT && !root) {
      transition(-1);activeGroup=-1;
    } else if(a==CLICK || a==RIGHT) {
      if(root && !menuGroups[groupChoice].direct) {
        transition(1);activeGroup=groupChoice;toolChoice=0;
        return;
      }
      int app=root?menuGroups[groupChoice].apps[0]:menuGroups[activeGroup].apps[toolChoice];
      if(busy && app!=INFO && app!=INFRARED && app!=SETTINGS && app!=GAMES) return;
      transition(1);
      page=app;item=0;
      if(page==INFRARED) {irScreen=IR_MENU;irDetail=false;irDeleteConfirm=false;teachStep=-1;}
      if(page==BLE || page==WIFI || page==SIGNAL) startScan(page==BLE?BLE:WIFI);
      else if(page==MONITOR || page==CHANNELS) startMonitor(1);
      else if(page==GRAPH) openGraph();
      else if(page==GAMES) arcade.open();
    }
  } else if(a==LEFT) {
    if(monitorRunning) stopMonitor();
    if(page==TERMINAL) stopTerminal();
    if(page==SETTINGS) calibrationAt=0;
    transition(-1);page=-1;
  } else if(page==GRAPH) {handleGraph(a);
  } else if(page==TERMINAL) {handleTerminal(a);
  } else if(page==SETTINGS) {handleSettings(a);
  } else if(page==MONITOR || page==CHANNELS) {
    if(a==CLICK) {
      if(monitorRunning) stopMonitor();
      else startMonitor(page==CHANNELS?1:monitorChannel);
    } else if(page==MONITOR && monitorRunning && (a==UP || a==DOWN)) {
      setMonitorChannel((monitorChannel-1+(a==UP?10:1))%11+1);
    }
  } else if(page==BLE || page==WIFI || page==SIGNAL) {
    if(!busy && (a==CLICK || a==RIGHT)) startScan(page==BLE?BLE:WIFI);
    else if(!busy && count>0 && (a==UP || a==DOWN)) {
      transition(a==DOWN?1:-1);
      item=(item+(a==DOWN?1:count-1))%count;
    }
  }
}
void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN,SCL_PIN);
  if(!oled.begin(SSD1306_SWITCHCAPVCC,OLED_ADDR,false,false)) {
    Serial.println("OLED allocation/initialization failed");
    while(true) delay(1000);
  }
  oled.setTextWrap(false);
  pinMode(JOY_SW,INPUT_PULLUP);
  analogReadResolution(12);
  // Hold joystick at rest while booting.
  delay(160);
  int32_t sx=0,sy=0;
  for(int i=0;i<32;i++){sx+=analogRead(JOY_X);sy+=analogRead(JOY_Y);delay(4);}
  centerX=sx/32;centerY=sy/32;
  IrReceiver.begin(IR_PIN,DISABLE_LED_FEEDBACK);
  loadIR();
  loadUI();applyDisplay();
  jobs=xQueueCreate(1,sizeof(int));
  done=xQueueCreate(1,sizeof(ScanDone));
  if(jobs && done && xTaskCreate(radioWorker,"pulse-radio",8192,nullptr,1,nullptr)!=pdPASS) {
    vQueueDelete(jobs);vQueueDelete(done);jobs=nullptr;done=nullptr;
  }
  splash();
  lastInput=millis();
  render();
}
void loop() {
  pollIR();
  pollScan();
  pollMonitor();
  pollGraph();pollTerminal();pollSettings();
  pollSerial();
  Action a=NONE;
  if(page==GAMES) {
    // Arcade owns all five joystick controls while playing. Left is used by
    // games; hold select to pause, then left exits to the arcade menu.
    lastInput=millis();
    int dx=(analogRead(JOY_X)-centerX)*((INVERT_X^bool(ui.flipX))?-1:1);
    int dy=(analogRead(JOY_Y)-centerY)*((INVERT_Y^bool(ui.flipY))?-1:1);
    if(arcade.tick(dx,dy,digitalRead(JOY_SW)==LOW,millis())) {
      transition(-1);page=-1;gameExitGate=true;
    }
    pendingRemote=NONE;
  } else {
    a=getAction();
    if(gameExitGate) {
      if(abs(analogRead(JOY_X)-centerX)<500 && abs(analogRead(JOY_Y)-centerY)<500 &&
         digitalRead(JOY_SW)==HIGH)gameExitGate=false;
      a=NONE;pendingRemote=NONE;
    } else if(a==NONE && pendingRemote!=NONE) a=pendingRemote;
    pendingRemote=NONE;
    if(a!=NONE)handle(a);
  }
  uint32_t dimAfter=dimTimeouts[ui.timeoutIndex];
  if(!dimmed && dimAfter && !busy && !monitorRunning && millis()-lastInput>dimAfter) {
    dimmed=true;applyDisplay();
  }
  if(dimmed && (!dimAfter || millis()-lastInput<dimAfter)) {dimmed=false;applyDisplay();}
  if(a!=NONE || millis()-lastFrame>=(dimmed?100:26)) {
    lastFrame=millis();
    render();
  }
  delay(2);
}


