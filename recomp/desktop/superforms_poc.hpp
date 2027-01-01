#pragma once
#include <cstdint>
#include <algorithm>

// Experimental isolated mechanics kernel. No guest-memory access here.
// Active only by explicit RUSH_SUPER_POC opt-in; not a release feature.
namespace encore_super_poc {
struct Sample {
 uint32_t actor=0, clock=0;
 unsigned stage=0, lives=0, rings=0, inv=0, boost=0, tension=0;
 bool live=false, allowed=false, paused=false, pressed=false, visualReady=true;
 bool bossTrial=false; unsigned bossRequired=0;
};
struct Edit {
 bool apply=false, changed=false, active=false;
 unsigned rings=0, inv=0, boost=0, tension=0;
 bool bossInvExpiry=false,bossBoostExpiry=false;
};
class Transform {
 bool on=false, prevPress=false, startedBossTrial=false;
 unsigned startInv=0,startBoost=0,startTension=0,drain=0,stage=0,lives=0;
 uint32_t actor=0, clock=0;
public:
 static bool ringGate(const Sample& s){
  if((s.stage>>8)==2u){
   constexpr unsigned arenaRings[]={12,12,12,15,9,15,6,9};
   const unsigned zone=s.stage&255u;
   return zone<8&&s.bossTrial&&s.bossRequired==arenaRings[zone]&&s.rings>=s.bossRequired;
  }
  return s.rings>=50;
 }
 bool active() const { return on; }
 bool canActivate(const Sample& s) const {
  return !on && s.live && s.allowed && !s.paused && s.clock && s.pressed && !prevPress && ringGate(s);
 }
 bool canCancel(const Sample& s) const {
  return on && s.live && s.allowed && !s.paused && s.clock && s.clock>=clock &&
         s.actor==actor && s.stage==stage && s.lives>=lives && s.rings>0 &&
         s.pressed && !prevPress;
 }
 Edit tick(const Sample& s) {
  Edit e{false,false,on,s.rings,s.inv,s.boost,s.tension};
  const bool edge=s.pressed&&!prevPress;prevPress=s.pressed;
  auto stop=[&](bool restore){
   if(restore){e.apply=true;e.inv=(s.inv<=2?startInv:s.inv);
    e.boost=(s.boost>=0x13e&&s.boost<=0x140?startBoost:s.boost);
    e.tension=(s.tension==4800?startTension:s.tension);
    // Direct normal boss only, same live owner and trial at an actual
    // manual/natural end. Native ARM decrement-to-zero handlers at
    // 02344688..023446c0 and 023447f0..0234482c restore palette/flags and
    // the ordinary body contact category. Writing original zero directly
    // skips those handlers and leaves the native palette tinted.
    const unsigned zone=stage&255u;
    const bool nativeBossExpiry=startedBossTrial&&s.bossTrial&&s.allowed&&!s.paused&&s.live&&
        s.actor==actor&&s.stage==stage&&s.lives>=lives&&(stage>>8)==2u&&zone<8u&&(0xfbu&(1u<<zone));
    if(nativeBossExpiry){
      if(startInv==0&&s.inv>=1&&s.inv<=2){e.inv=1;e.bossInvExpiry=true;}
      if(startBoost==0&&s.boost>=0x13eu&&s.boost<=0x140u){e.boost=1;e.bossBoostExpiry=true;}
    }
   }
   on=false;startedBossTrial=false;e.changed=true;e.active=false;drain=0;actor=0;
  };
  if(on && (!s.live||s.actor!=actor||s.stage!=stage||s.lives<lives||!s.allowed||s.clock<clock)) {
   stop(s.live&&s.actor==actor&&s.stage==stage&&s.lives>=lives);
   return e;
  }
  if(!s.live||!s.allowed||s.paused||!s.clock)return e;
  if(!on) {
   if(!edge||!ringGate(s)||!s.visualReady)return e;
   on=true;e.changed=true;e.active=true;actor=s.actor;clock=s.clock;stage=s.stage;lives=s.lives;
   startInv=s.inv;startBoost=s.boost;startTension=s.tension;drain=0;startedBossTrial=s.bossTrial;
  } else {
   // An explicit new press cancels; holding does not toggle.
   if(s.rings==0||edge){stop(true);return e;}
   const uint32_t delta=s.clock-clock;
   if(!delta)return e;
   // Never catch up missed frames: wall clock, pause and stalls do not consume rings.
   drain+=std::min(delta,1u);clock=s.clock;lives=s.lives;
   if(drain>=60){drain-=60;if(e.rings)e.rings--;}
   if(e.rings==0){stop(true); return e;}
  }
  e.apply=true;e.inv=2;e.boost=0x140;e.tension=4800;e.active=true;
  return e;
 }
};
}
