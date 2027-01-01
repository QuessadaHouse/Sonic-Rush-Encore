#pragma once
// Private Encore Super Sonic mechanics candidate. No position writes; native
// boost, collision and jump are retained. Tested USA revision 0 only.
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <array>
#include "state.h"
#include "vram.h"
namespace encore_super_poc {
class Moves {
 uint32_t owner=0,stage=0,requestAge=0;
 bool lastBoost=false,pending=false,jumpRequested=false,redirected=false,airDashUsed=false;
 int dx=0,dy=0,dashVx=0,dashVy=0; unsigned dashFrames=0;
 unsigned shieldHits=0,paletteSlot=16,paletteWork=0,lastShieldClock=0; bool dashSoundPlayed=false; bool probeDone=false;
 std::array<uint16_t,32> paletteStock{},paletteGold{};
 bool paletteOn=false; std::array<uint32_t,8> trailWorks{};
 static bool span(uint32_t a,uint32_t bytes){return a>=0x02000000u&&a<=0x02400000u&&bytes<=0x02400000u-a;}
 static uint32_t r32(uint32_t a){return bus_device_read32(9,a);}
 static uint16_t r16(uint32_t a){return uint16_t(bus_debug_read8(9,a)|(unsigned(bus_debug_read8(9,a+1))<<8));}
 static void w16(uint32_t a,uint16_t v){bus_device_write16(9,a,v);}
 static uint32_t paletteAddr(unsigned screen,unsigned slot,unsigned i){return 0x05000200u+screen*0x400u+slot*32u+i*2u;}
 static uint16_t tint(uint16_t v) {
  const int r=v&31,g=(v>>5)&31,b=(v>>10)&31;
  const int hi=std::max({r,g,b});
  if(hi<=2)return v;
  // Blue and white aura texels both need a warm highlight; a pure
  // white texel otherwise blends with the blue level background.
  const int rr=hi,gg=(hi*25+15)/31,bb=(hi*5+15)/31;
  return uint16_t((v&0x8000u)|rr|(gg<<5)|(bb<<10));
 }
 bool validOwner()const {
  return owner&&span(owner,0x424)&&r32(0x0236ac60)==owner&&(r32(0x022c457c)&0xffffu)==stage;
 }

 // Private speed lease, valid only for exact USA native per-character caps.
 // No position/velocity write: stock acceleration/collision remains authoritative.
 uint32_t capOwner=0,capStage=0,capClock=0,capGroundClock=0,capGroundCb=0;
 uint8_t capChar=0xff;
 uint16_t capOld=0,capNew=0;
 bool powerActive=false;
 static bool liveOrdinaryStoryActor(uint32_t a,uint32_t z){
   return span(a,0x424)&&r32(0x0236ac60u)==a&&(r32(0x022c457cu)&0xffffu)==z&&
       r32(0x022c4570u)==0u&&(z&255u)<7u&&(z>>8)<2u&&
       bus_debug_read8(9,a)==1u&&bus_debug_read8(9,a+0x324u)<=1u&&!(r32(a+0x54)&4u);
 }
 bool normalStory()const{return validOwner()&&liveOrdinaryStoryActor(owner,stage);}

 void restoreCap(){
   if(capOwner&&normalStory()&&owner==capOwner&&stage==capStage&&
      bus_debug_read8(9,owner+0x324)==capChar&&r16(owner+0x368)==capNew){
     const uint32_t now=r32(0x022c4580u);
     if(now>=capClock&&now-capClock<=2u){w16(owner+0x368,capOld);fprintf(stderr,"[SUPER_POWER_CAP] restore actor=%08x clock=%u cap=%04x\n",owner,now,unsigned(capOld));}
   }
   capOwner=capStage=capClock=capGroundClock=capGroundCb=0;capOld=capNew=0;capChar=0xff;
 }
 void refreshCap(unsigned keys){
   static const bool fastGround=[](){const auto e=std::getenv("RUSH_SUPER_QA_FASTBOOST");return e&&e[0]=='1'&&!e[1];}();
   if(!fastGround||!powerActive||!normalStory()){restoreCap();return;}
   const auto cb=r32(owner+0x68);
   const auto flags=r32(owner+0x58),status=r32(owner+0x32c);
   const bool safeGroundCallback=!(flags&0x10u)&&(cb==0x0234bfa0u||cb==0x0234aec8u||cb==0x02348350u)
      &&!r32(owner+0x3e8)&&!(r16(owner+0x62)&15u)&&!(r32(owner+0x330)&0x1000u)
      &&!(status&(0x2u|0x40u|0x400u|0x100000u|0x200000u|0x1000000u));
   const bool confirmedGround=safeGroundCallback&&(flags&1u);
   // Native ground collision can miss the contact bit for several ticks on
   // slopes without switching callback or setting InAir. Only an existing
   // lease may survive that gap; a new lease still requires real contact.
   const auto now=r32(0x022c4580u);
   const bool retainedGround=safeGroundCallback&&capOwner==owner&&capGroundCb==cb&&
       (status&0x80u)&&now>=capGroundClock&&now-capGroundClock<=8u;
   if((!confirmedGround&&!retainedGround)||!(keys&0xc00u)||(keys&3u)){restoreCap();return;}
   const auto ch=bus_debug_read8(9,owner+0x324);
   const uint16_t stock=ch?0x0a80u:0x0c00u, fast=ch?0x0d20u:0x0f00u;
   if(capOwner){
     if(owner==capOwner&&stage==capStage&&ch==capChar&&r16(owner+0x368)==fast&&
        now>=capClock&&now-capClock<=2u){
       capClock=now;
       if(confirmedGround){capGroundClock=now;capGroundCb=cb;}
       return;
     }
     restoreCap();return;
   }
   if(!confirmedGround||r16(owner+0x368)!=stock)return;
   capOwner=owner;capStage=stage;capClock=capGroundClock=now;capGroundCb=cb;capChar=ch;capOld=stock;capNew=fast;
   w16(owner+0x368,fast);
   fprintf(stderr,"[SUPER_POWER_CAP] leased actor=%08x clock=%u char=%u stock=%04x cap=%04x\n",owner,now,unsigned(ch),unsigned(stock),unsigned(fast));
 }
 struct PowerPair {uint32_t actor=0,stage=0,clock=0,src=0,dst=0,enemy=0,event=0; unsigned ch=0,id=0;} powerPair, classTracePair;
 static bool normalPawnId(unsigned id){
   switch(id){case 0:case 1:case 3:case 7:case 8:case 9:case 0xa:case 0xd:case 0xf:case 0x14:case 0x15:return true;default:return false;}
 }
 bool identifyPawn(uint32_t actor,uint32_t dst,uint32_t &enemy,uint32_t &ev,unsigned &id)const{
   if(!span(dst,0x2c))return false;
   enemy=r32(dst+0x18);
   if(!span(enemy,0x200)||dst!=enemy+0x134||enemy==actor||bus_debug_read8(9,enemy)!=2||
      (r32(enemy+0x54)&4u)||r32(dst+0x1c)!=0x022fb3d8u||r16(dst+0x28)!=0x12u||
      (r16(dst+0x0a)&0x1004u)!=4u||r16(enemy+0x1f0)!=0u||(r32(enemy+0x1f4)&0x20u))return false;
   ev=r32(enemy+0x1e0);
   if(!span(ev,12)||bus_debug_read8(9,ev+9)!=0u)return false;
   id=r16(ev+2);
   return normalPawnId(id)&&(r32(actor+0x18)&~0x3ffu)==(r32(enemy+0x18)&~0x3ffu);
 }
 bool ordinary() const {
  if(!validOwner())return false;
  const uint32_t cb=r32(owner+0x68);
  // Only normal air and ordinary walking/running. Do not hijack gimmicks,
  // tricks, launchers, vehicles, bosses or Special Stages.
  return (cb==0x0234a288u||cb==0x02348350u)&&r32(owner+0x3e8)==0&&
     !(r16(owner+0x62)&15u)&&!(r32(owner+0x32c)&(0x100000u|0x400u|0x2u));
 }
 void restorePalette() {
  if(!paletteOn)return;
  for(unsigned e=0;e<2;++e)for(unsigned i=1;i<16;++i){
   const unsigned j=16*e+i;auto a=paletteAddr(e,paletteSlot,i);
   if(r16(a)==paletteGold[j])w16(a,paletteStock[j]);
  }
  paletteOn=false;paletteSlot=16;paletteWork=0;
 }
 static constexpr uint16_t NativeTrail=0x7ca5u, SuperTrail=0x073fu;
 bool validTrail(uint32_t work)const {
  return owner&&span(work,0x2c0)&&bus_debug_read8(9,work)==5&&
    r32(work+0x88)==owner&&r32(work+0x134)==owner&&
    r32(work+0x70)==0x02326744u&&!(r32(work+0x54)&4u);
 }
 void restoreTrails(){
  for(auto& w:trailWorks){
   if(w&&validTrail(w)){
    if(r16(w+0x2a8)==SuperTrail)w16(w+0x2a8,NativeTrail);
    if(r16(w+0x2aa)==SuperTrail)w16(w+0x2aa,NativeTrail);
   } w=0;
  }
 }
 void refreshTrail() {
  if(!validOwner()){restoreTrails();return;}
  for(auto& w:trailWorks)if(w&&!validTrail(w))w=0;
  // Native StartBoost supplies the same blue RGB555 endpoint twice.
  // Confirm exact effect type, parent, draw callback and colors before
  // changing the two endpoints. No global 3D color or palette changes.
  if(!(r32(owner+0x32c)&0x80u))return;
  for(unsigned t=0;t<256;++t){
   const auto a=0x022b49a8u+28u*t;if(r32(a+0x14)&1u)continue;
   const uint32_t w=r32(a+0x10);
   if(!validTrail(w)||r16(w+0x2a8)!=NativeTrail||r16(w+0x2aa)!=NativeTrail)continue;
   auto it=std::find(trailWorks.begin(),trailWorks.end(),0u);if(it==trailWorks.end())break;
   *it=w;w16(w+0x2a8,SuperTrail);w16(w+0x2aa,SuperTrail);
   fprintf(stderr,"[SUPER_MOVES] 3D boost trail gold work=%08x\n",w);
  }
 }
 void refreshPalette() {
  if(!validOwner()||!(r32(owner+0x32c)&0x80u)){restorePalette();return;}
  uint32_t aura=0;
  const auto validAura=[&](uint32_t w){return span(w,0x124)&&r32(w+0x68)==0x02331d44u&&r32(w+0x88)==owner&&!(r32(w+0x54)&4u);};
  if(paletteWork&&validAura(paletteWork)) aura=paletteWork;
  else for(unsigned t=0;t<256;++t){
   const uint32_t task=0x022b49a8u+28u*t;
   if(r32(task+0x14)&1u)continue;
   const uint32_t w=r32(task+0x10u);
   if(validAura(w)){aura=w;break;}
  }
  if(!aura){restorePalette();return;}
  const unsigned slot=r16(aura+0xd8);
  if(slot>=16||r16(aura+0x120)!=slot){restorePalette();return;}
  if(paletteOn&&paletteSlot!=slot)restorePalette();
  if(paletteOn){
   // If the native palette allocator replaced the row, never overwrite
   // a newly assigned unrelated palette; re-identify only the live aura.
   bool own=true;
   for(unsigned e=0;e<2;++e)for(unsigned i=1;i<16;++i){unsigned j=e*16+i;uint16_t v=r16(paletteAddr(e,slot,i));if(v!=paletteGold[j]&&v!=paletteStock[j])own=false;}
   if(!own){restorePalette();return;}
   for(unsigned e=0;e<2;++e)for(unsigned i=1;i<16;++i){unsigned j=e*16+i;if(r16(paletteAddr(e,slot,i))==paletteStock[j])w16(paletteAddr(e,slot,i),paletteGold[j]);}
   paletteWork=aura;return;
  }
  unsigned changes=0;
  for(unsigned e=0;e<2;++e)for(unsigned i=0;i<16;++i){
   unsigned j=e*16+i;paletteStock[j]=r16(paletteAddr(e,slot,i));paletteGold[j]=i?tint(paletteStock[j]):paletteStock[j];if(paletteStock[j]!=paletteGold[j])++changes;
  }
  if(changes<2)return;
  paletteSlot=slot;paletteWork=aura;paletteOn=true;
  for(unsigned e=0;e<2;++e)for(unsigned i=1;i<16;++i)w16(paletteAddr(e,slot,i),paletteGold[16*e+i]);
  fprintf(stderr,"[SUPER_MOVES] golden aura slot=%u colors=%u owner=%08x\n",slot,changes,owner);
 }
public:
 // Authoritative ownership query, side-effect-free. QoL Super Stomp is
 // only an experiment in ordinary Story spin, never during directional dash.
 bool permitsStomp(uint32_t actor,uint32_t sceneStage,unsigned guestKeys)const{
  return actor==owner&&sceneStage==stage&&validOwner()&&ordinary()&&
      !pending&&!redirected&&!jumpRequested&&!dashFrames&&!(guestKeys&0xd02u)&&
      !(r32(owner+0x32c)&0x80u)&&r32(owner+0x68)==0x0234a288u;
 }
 void publish(bool active,uint32_t actor,uint32_t sceneStage,bool paused,unsigned &keys) {
  const bool held=(keys&0xc00u)!=0;
  powerActive=active&&actor&&!paused;powerPair={};
  if(!active||!actor||paused){
   restoreCap();
   if(!active){restorePalette();restoreTrails();owner=0;pending=false;redirected=false;jumpRequested=false;airDashUsed=false;dashFrames=0;}
   lastBoost=held;return;
  }
  if(owner!=actor||stage!=sceneStage){restoreCap();restorePalette();restoreTrails();pending=false;redirected=false;jumpRequested=false;owner=actor;stage=sceneStage;lastShieldClock=0;dashSoundPlayed=false;lastBoost=held;airDashUsed=false;dashFrames=0;}
  if(!validOwner()){restoreCap();owner=0;pending=false;lastBoost=held;return;}
  refreshCap(keys);
  // Burning Blaze retains her native fire; the gold recolor is Sonic-only.
  if(bus_debug_read8(9,owner+0x324u)==0){refreshPalette();refreshTrail();}
  else {restorePalette();restoreTrails();}
  const bool edge=held&&!lastBoost;lastBoost=held;
  const bool airborne=(r32(owner+0x58)&0x10u)!=0;
  // Recharge after native ground contact. Ordinary ground boost never
  // spends the aerial charge. A jump+turbo pressed together is buffered.
  if(!airborne && !pending && airDashUsed){airDashUsed=false;dashFrames=0;fprintf(stderr,"[SUPER_MOVES] aerial dash recharged on native landing\n");}
  // A single short burst makes the dash a perceptible action rather than
  // a one-frame impulse that the native acceleration immediately cancels.
  // Never write position; abort if the native callback leaves ordinary air.
  if(dashFrames){
   if(!airborne||!ordinary()||r32(owner+0x68)!=0x0234a288u){dashFrames=0;}
   else{
    const int vx=int16_t(r16(owner+0x2e)),vy=int16_t(r16(owner+0x30));
    const bool collision=(dashVx && vx*dashVx<=0)||(dashVy && vy*dashVy<=0);
    if(collision)dashFrames=0;
    else{
     w16(owner+0x2e,uint16_t(int16_t(dashVx)));w16(owner+0x30,uint16_t(int16_t(dashVy)));
     --dashFrames;
    }
   }
  }
  if(edge&&airborne&&airDashUsed){
   fprintf(stderr,"[SUPER_MOVES] repeated aerial dash ignored until landing\n");
   keys&=~0xc00u;return;
  }
  if(airborne&&airDashUsed && !(r32(owner+0x32c)&0x80u))keys&=~0xc00u;
  // Ground turbo is the original infinite boost, not a dash. An air
  // press or a simultaneous jump+turbo reserves the one aerial action.
  if(edge&&!airDashUsed&&(airborne||(keys&3u))){
   if(ordinary()){
    dx=int((keys&0x10u)!=0)-int((keys&0x20u)!=0);
    dy=int((keys&0x80u)!=0)-int((keys&0x40u)!=0);
    if(!dx&&!dy)dx=(r16(owner+0x5c)&1u)?-1:1;
    pending=true;redirected=false;dashSoundPlayed=false;jumpRequested=!airborne;requestAge=0;
    fprintf(stderr,"[SUPER_MOVES] dash requested dx=%d dy=%d flags=%08x state=%08x\n",dx,dy,r32(owner+0x58),r32(owner+0x68));
   }else{
    fprintf(stderr,"[SUPER_MOVES] air press deferred: state=%08x flags=%08x status=%08x lock=%04x parent=%08x\n",r32(owner+0x68),r32(owner+0x58),r32(owner+0x32c),r16(owner+0x62),r32(owner+0x3e8));
   }
  }
  if(!pending)return;
  if(!ordinary()||++requestAge>12){pending=false;return;}
  const uint32_t flags=r32(owner+0x58),state=r32(owner+0x68);
  const bool air=(flags&0x10u)&&state==0x0234a288u;
  if(!air)return;
  if(!(r32(owner+0x32c)&0x80u))return;
  // Native StartBoost has already created the attack hitbox and aura.
  // Adjust velocities only once; native collision and gravity stay in charge.
  const int speed=std::clamp<int>(r16(owner+0x368),0x400,0xc00);
  int vx=dx*speed,vy=dy*speed;
  if(dx&&dy){vx=vx*181/256;vy=vy*181/256;}
  if(air){ airDashUsed=true;dashVx=vx;dashVy=vy;dashFrames=6;
   w16(owner+0x2e,uint16_t(int16_t(vx)));w16(owner+0x30,uint16_t(int16_t(vy)));
   // Prevent ordinary short-jump release from immediately clipping upward dash.
   bus_device_write32(9,owner+0x32c,r32(owner+0x32c)|1u);
   if(dx){auto f=r16(owner+0x5c);w16(owner+0x5c,uint16_t(dx<0?f|1u:f&~1u));}
  }
  fprintf(stderr,"[SUPER_MOVES] dash applied vx=%d vy=%d airborne=%d boost=%08x\n",vx,air?vy:0,int(air),r32(owner+0x32c));
  pending=false;jumpRequested=false;redirected=false;
 }

 // Exact native collision comparator/callback, optional and default-OFF.
 // mode 1 = trace only, 2 = mutate only for authoritative transformed actor;
 // mode 3 = trace + mutate. Never change hitboxes, positions, HP or cycles.
 unsigned powerTracePre=0,powerTraceCallback=0;
 void powerContact(uint32_t pc,uint32_t* regs,unsigned mode){
   if(pc==0x0206d960u){powerPair={};classTracePair={};}
   if(!regs||!mode)return;
   const bool trace=(mode&1u)!=0;
   uint32_t actor=r32(0x0236ac60u),z=r32(0x022c457cu)&0xffffu;
   if(!liveOrdinaryStoryActor(actor,z))return;
   // Only active Super via publish() may change any register. Native stock
   // trace is independent of our owner lease and does not set it.
   const bool transformed=powerActive&&actor==owner&&z==stage&&normalStory();
   const bool modify=(mode&2u)&&transformed;
   if(!trace&&!modify)return;
   const auto clock=r32(0x022c4580u);
   const unsigned ch=bus_debug_read8(9,actor+0x324u);
   if(pc==0x0206d960u){
     if(r32(pc)!=0xeb000063u)return; // BL 0206DAF4, exact native opcode
     const uint32_t src=regs[6],dst=regs[5];uint32_t enemy=0,ev=0;unsigned id=0;
     if(!span(src,0x2c)||!span(dst,0x2c)||r32(src+0x18)!=actor)return;
     const auto candidate=r32(dst+0x18);
     if(!span(candidate,0x200)||bus_debug_read8(9,candidate)!=2u)return;
     const bool identified=identifyPawn(actor,dst,enemy,ev,id);
     const bool body=src==actor+0x2a0u&&regs[0]==0xau&&r16(src+0x28)==0x21u;
     const bool strike=src==actor+0x2ccu&&regs[0]==0x13u;
     const bool preciseSource=(r16(src+0x0a)&0x1004u)==4u&&
        r32(src+0x20)==regs[0]&&r32(dst+0x24)==regs[1]&&(body||strike);
     const bool exact=identified&&preciseSource&&regs[1]==0xau;
     // Observation only: maintain a separate read-only native pair witness
     // for previously excluded classes. It NEVER drives register edits.
     const auto event=r32(candidate+0x1e0);
     const unsigned rawId=span(event,12)?unsigned(r16(event+2)):0xffffu;
     const bool observedClass=(rawId==2u||rawId==4u||rawId==5u||rawId==6u||rawId==0xbu||rawId==0xcu||
       rawId==0xdu||rawId==0xeu||rawId==0x10u||rawId==0x11u||rawId==0x12u);
     const bool primaryCandidate=observedClass&&dst==candidate+0x134u&&r32(dst+0x1c)==0x022fb3d8u&&preciseSource&&
       regs[1]==0xau&&r16(dst+0x28)==0x12u&&(r16(dst+0x0a)&0x1004u)==4u&&
       !(r32(candidate+0x54)&0xeu)&&r16(candidate+0x1f0)==0u&&
       (r32(actor+0x18)&~0x3ffu)==(r32(candidate+0x18)&~0x3ffu);
     if(trace&&primaryCandidate){classTracePair={actor,z,clock,src,dst,candidate,event,ch,rawId};}
     if(trace&&powerTracePre++<128u){
       fprintf(stderr,"[SUPER_POWER_PRE] clock=%u z=%04x char=%u transformed=%u mutate=%u actor=%08x enemy=%08x src=%08x dst=%08x a=%08x d=%08x sf=%04x df=%04x sg=%04x dg=%04x cb=%08x id=%04x exact=%u\n",
         clock,z,ch,unsigned(transformed),unsigned(modify),actor,candidate,src,dst,regs[0],regs[1],unsigned(r16(src+0x0a)),unsigned(r16(dst+0x0a)),
         unsigned(r16(src+0x28)),unsigned(r16(dst+0x28)),r32(dst+0x1c),span(event,12)?unsigned(r16(event+2)):0xffffu,unsigned(exact));
     }
     if(trace&&observedClass&&powerTracePre<=128u){
       fprintf(stderr,"[SUPER_POWER_CLASS_PRE] clock=%u id=%02x actor=%08x enemy=%08x dst=%08x primary=%u stateCB=%08x EF=%08x flags=%08x phase=%08x hp=%u inv=%u eventFlag=%04x script=%u primaryCB=%08x detectionCB=%08x kuragenDetectCB=%08x\n",
          clock,rawId,actor,candidate,dst,unsigned(primaryCandidate),r32(candidate+0x68),r32(candidate+0x1f4),
          r32(candidate+0x54),(rawId==5u||rawId==6u)&&span(candidate,0x240)?r32(candidate+0x238):0u,
          unsigned(bus_debug_read8(9,candidate+0x1e5)),unsigned(r16(candidate+0x1f0)),unsigned(r16(event+4)),unsigned(bus_debug_read8(9,event+9)),
          r32(candidate+0x150),r32(candidate+0x1a8),(rawId==5u||rawId==6u)&&span(candidate,0x240)?r32(candidate+0x228):0u);
     }
     if(!exact)return;
     powerPair={actor,z,clock,src,dst,enemy,ev,ch,id};
     // Preserve the native comparator and geometry; only substitute the
     // original invincibility attack category for a native body overlap.
     if(modify&&body){regs[0]=0x1fu;if(trace)fprintf(stderr,"[SUPER_POWER_BODY] clock=%u actor=%08x enemy=%08x id=%02x\n",clock,actor,enemy,id);}
   }else if(pc==0x022fb3fcu){
     auto pair=powerPair;powerPair={};auto classPair=classTracePair;classTracePair={};
     if(r32(pc)!=0xe3520000u||regs[14]!=0x0206da88u||regs[5]!=actor)return;
     uint32_t enemy=0,ev=0;unsigned id=0;
     if(!span(regs[6],0x200)||!span(regs[7],0x2c)||!span(regs[8],0x2c))return;
     const bool identified=identifyPawn(actor,regs[8],enemy,ev,id);
     const bool matched=pair.actor==actor&&pair.stage==z&&pair.clock==clock&&pair.ch==ch&&
        regs[8]==pair.dst&&regs[7]==pair.src&&regs[6]==pair.enemy&&identified&&
        enemy==pair.enemy&&ev==pair.event&&id==pair.id;
     const auto event=r32(regs[6]+0x1e0);
     const unsigned extra=bus_debug_read8(9,regs[6]+0x1e5),prior=span(event,12)?bus_debug_read8(9,event+0xb):0xffu;
     if(trace&&powerTraceCallback++<128u){
       fprintf(stderr,"[SUPER_POWER_CALLBACK] clock=%u z=%04x char=%u transformed=%u mutate=%u actor=%08x enemy=%08x ownRect=%08x other=%08x lr=%08x id=%04x r2=%u extra=%u prior=%u matched=%u identified=%u\n",
          clock,z,ch,unsigned(transformed),unsigned(modify),actor,regs[6],regs[8],regs[7],regs[14],span(event,12)?unsigned(r16(event+2)):0xffffu,regs[2],extra,prior,unsigned(matched),unsigned(identified));
     }
     if(trace&&classPair.actor==actor&&classPair.stage==z&&classPair.clock==clock&&classPair.ch==ch&&
        regs[8]==classPair.dst&&regs[7]==classPair.src&&regs[6]==classPair.enemy&&
        event==classPair.event&&span(event,12)&&r16(event+2)==classPair.id&&r32(regs[8]+0x1c)==0x022fb3d8u){
       fprintf(stderr,"[SUPER_POWER_CLASS_CALLBACK] clock=%u id=%02x actor=%08x enemy=%08x primary=%08x source=%08x count=%u prior=%u EF=%08x stateCB=%08x\n",
         clock,classPair.id,actor,regs[6],regs[8],regs[7],extra,prior,r32(regs[6]+0x1f4),r32(regs[6]+0x68));
     }
     // Only known ordinary 3-hit Egg Hammer reaches this recognized nonzero
     // count. All other common enemies keep their native lethal path. Do not
     // modify armored/unknown IDs, bosses or temporary invulnerability.
     if(!modify||!matched||id!=8u||prior>2u||extra!=2u-prior||regs[2]!=extra||extra==0u)return;
     const unsigned remaining=extra+1u;
     if(remaining<=3u){regs[2]=0u;fprintf(stderr,"[SUPER_POWER_LETHAL] clock=%u actor=%08x enemy=%08x remaining=%u\n",clock,actor,enemy,remaining);}
   }
 }
 unsigned dispatch(uint32_t pc,uint32_t* regs) {
  if(!validOwner())return 0;
  const char* sfxReady=std::getenv("RUSH_SUPER_SFX_READY");
  const bool extraSfx=sfxReady&&sfxReady[0]=='1';
  if(extraSfx&&pc==0x0204b7ecu&&r32(pc)==0xe92d4070u&&regs[14]==0x02346b8cu&&
      regs[0]==owner+0x384u&&regs[1]==0u&&regs[2]==10u){
   const bool aerial=pending&&(r32(owner+0x58)&0x10u);
   regs[2]=aerial?174u:166u;
   if(aerial)dashSoundPlayed=true;
   fprintf(stderr,"[SUPER_SFX] native boost effect replaced cue=%u aerial=%d\n",regs[2],int(aerial));
   return 0;
  }
  if(pc==0x023492f0u && r32(pc)==0xe92d4070u && r32(pc+4)==0xe5904018u){
   if(!span(regs[0],0x1c)||!span(regs[1],0x24)||r32(regs[0]+0x18)!=owner)return 0;
   // Death-flag collisions (crushing etc.) retain original game semantics.
   if(r32(regs[1]+0x20)&0x20u)return 0;
   if(++shieldHits<=32)fprintf(stderr,"[SUPER_MOVES] native damage blocked count=%u actor=%08x\n",shieldHits,owner);
   if(extraSfx){
    const auto now=r32(0x022c4580);
    if((!lastShieldClock||now-lastShieldClock>=30u)&&!(r32(owner+0x32c)&0x80u)){
      lastShieldClock=now;regs[0]=0;regs[1]=0;regs[2]=187;
      fprintf(stderr,"[SUPER_SFX] original Extra deflect cue=187\n");return 4;
    }
   }
   return 1;
  }
  // If the regular boost was already playing before the jump, the new
  // dash still gets its own native sound. Replace one UpdateBoost call
  // only after the verified aerial dash was actually applied.
  if(extraSfx&&pc==0x023466e8u&&regs[0]==owner&&dashFrames&&airDashUsed&&!dashSoundPlayed&&ordinary()){
    dashSoundPlayed=true;regs[0]=owner+0x384u;regs[1]=0;regs[2]=174;
    fprintf(stderr,"[SUPER_SFX] active-boost aerial dash cue=174\n");return 4;
  }
  // Explicit private test only: substitute one normal native UpdateBoost
  // invocation with the native hurt callback, using two known player rects.
  // This exercises the real dispatch guard and native return path, rather
  // than falsely claiming a natural enemy collision.
  if(pc==0x023466e8u && !probeDone && std::getenv("RUSH_SUPER_QA_HURT_PROBE") &&
     regs[0]==owner && r32(0x022c4580)>650u && r32(owner+0x2a0+0x18)==owner &&
     r32(owner+0x2cc+0x18)==owner && !(r32(owner+0x2cc+0x20)&0x20u)){
    probeDone=true;regs[0]=owner+0x2a0;regs[1]=owner+0x2cc;
    fprintf(stderr,"[SUPER_MOVES] explicit QA native damage callback probe\n");return 3;
  }
  if(pc==0x023466e8u&&r32(pc)==0xe92d4030u&&pending&&!redirected&&regs[0]==owner&&ordinary()&&
      (r32(owner+0x58)&0x10u)&&!(r32(owner+0x32c)&0x80u)){
   redirected=true;fprintf(stderr,"[SUPER_MOVES] native airborne boost entry\n");return 2;
  }
  return 0;
 }
};
}
