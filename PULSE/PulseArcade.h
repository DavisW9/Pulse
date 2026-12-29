#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <math.h>
#include <string.h>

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
  Preferences prefs;
  bool prefsReady=false, initialized=false;
  uint32_t best[GAME_COUNT]={};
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
  bool newHigh=false;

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
  void key(char* buf,int i) {snprintf(buf,8,"best%d",i);}
  void initScores() {
    if(initialized) return;
    initialized=true;prefsReady=prefs.begin("pulse-games",false);
    if(prefsReady) for(int i=0;i<GAME_COUNT;i++) {char k[8];key(k,i);best[i]=prefs.getUInt(k,0);}
  }
  void endGame() {
    screen=OVER;newHigh=score>best[chosen];
    if(newHigh) {
      best[chosen]=score;
      if(prefsReady) {char k[8];key(k,chosen);prefs.putUInt(k,score);}
    }
  }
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
    score=0;newHigh=false;screen=PLAY;nextFrame=now+30;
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
    initScores();screen=MENU;armed=false;exitRequest=false;held=IDLE;rawPress=stablePress=false;longFired=true;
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
      text(d,0,35,String("Best: ")+String(best[chosen]));
      text(d,0,45,String("Level: ")+(difficulty==0?"Easy":difficulty==1?"Normal":"Hard"));
      bottom(d,"^v level OK play");return;
    }
    if(screen==PAUSED) {
      bar(d,"PAUSED");text(d,10,23,"RESUME?",2);text(d,0,44,"Hold OK to pause");
      bottom(d,"OK resume < menu");return;
    }
    if(screen==OVER) {
      bar(d,newHigh?"NEW HIGH SCORE":"ROUND COMPLETE");
      text(d,4,17,String(score),2);text(d,0,37,String("Best: ")+String(best[chosen]));
      if(!prefsReady)text(d,0,45,"Scores RAM only");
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
