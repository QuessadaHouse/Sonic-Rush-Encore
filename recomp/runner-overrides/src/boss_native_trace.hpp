#pragma once
// Private Boss 1 trial plus read-only diagnostics for every native boss.
// No guest HP, save, ring grant, phase or collision writes. Only an accepted
// direct native SUB may use a guarded immediate; default remains stock.
#include "boss_ring_policy.hpp"
#include "manual_super_qa.hpp"
#include "state.h"
#include <cstdio>
#include <cstdlib>
namespace encore_boss_private {
inline bool span(uint32_t p,unsigned bytes){return p>=0x02000000u&&p<=0x02400000u&&bytes<=0x02400000u-p;}
inline unsigned b(uint32_t p){return bus_debug_read8(9,p);}
inline unsigned h(uint32_t p){return b(p)|(b(p+1)<<8);}
inline uint32_t w(uint32_t p){return h(p)|(uint32_t(h(p+2))<<16);}
constexpr uint32_t bossGlobal=0x02369ac0u;
struct HitSpec { unsigned zone, entry, entryOp, sub, subOp, post, postOp, hpRegister, threshold, thresholdOp; };
constexpr HitSpec hits[]={
 {0,0x022c6bc0,0xe92d4070,0x022c6be8,0xe2411001,0x022c6bf0,0xe1d000b8,1,0x022c6cfc,0xe3a0000b},
 {1,0x022cd880,0xe92d43f0,0x022cd8b8,0xe24c0001,0x022cd8c0,0xe2881a01,12,0x022cdad4,0xe3a0000b},
 {1,0x022cdbb0,0xe92d41f0,0x022cdbe8,0xe24e0001,0x022cdbf0,0xe2871c0f,14,0x022cdd58,0xe3a0000b},
 {2,0x022d8db0,0xe92d4010,0x022d8e24,0xe2411001,0x022d8e2c,0xe1d000b8,1,0x022d8f58,0xe3a0000b},
 {3,0x022ded44,0xe92d4010,0x022ded90,0xe2422001,0x022ded98,0xe591221c,2,0x022dedd8,0xe3a0000b},
 {5,0x022e0c94,0xe92d4070,0x022e0cb8,0xe2400001,0x022e0cc4,0xe3a02000,0,0x022e0d98,0xe3a0000b},
 {5,0x022e0e7c,0xe92d4070,0x022e0ea0,0xe2400001,0x022e0eac,0xe3a02000,0,0x022e0f94,0xe3a0000b},
 {6,0x022eb5fc,0xe92d4070,0x022eb7d4,0xe2430001,0x022eb7dc,0xe1d200b8,3,0x022eb7e8,0xe59f0170},
 {7,0x022f50b0,0xe92d40f0,0x022f50ec,0xe2420001,0x022f50f4,0xe1d300b8,2,0,0},
 {7,0x022f50b0,0xe92d40f0,0x022f51a0,0xe242c001,0x022f51b0,0xebf50567,2,0,0}};
struct Session {
 Book book{};
 uint32_t task=0,work=0,owner=0,clock=0;
 unsigned z=0,life=0; bool invalid=false,saw2=false,sawFinal1=false;
 struct Ring {uint32_t owner=0,slot=0,event=0,clock=0,x=0,y=0;unsigned old=0,total=0;} pending;
 struct Hit {uint32_t entry=0,own=0,other=0,attacker=0,target=0,clock=0,phase=0;unsigned hp=0,caller=0,category=0,sourceFlags=0;bool exact=false;} hit;
 uint32_t awaitingPost=0; unsigned preHp=0,expectedDamage=1;
 // Active lease is separate from the per-frame damage permission, so pause
 // keeps legitimate ownership but disables enhanced damage during that frame.
 bool trialLease=false,trialOffer=false,trialDamage=false,trialFault=false;
 uint32_t trialActor=0,trialClock=0,lastMutationClock=0;
 unsigned trialStage=0,trialCharacter=0xffu;
 // This mask is a maintenance proof gate, not a player option or an env
 // override. Keep only Boss 1 private trial enabled until native direct hit,
 // full ring/clear, both characters and phase controls pass for each entry.
 static constexpr unsigned verifiedTrialMask=1u;
 // Private manual QA selection only. Never treat these speculative direct
 // handlers as production-verified and never enable reflected Boss3/Extra.
 static constexpr unsigned directTrialMask(){
#if defined(ENCORE_QA_BOSS_DIRECT_MANUAL) && ENCORE_QA_BOSS_DIRECT_MANUAL == 1
  return 0xfbu;
#else
  return verifiedTrialMask;
#endif
 }
 static constexpr bool supportedTrial(unsigned stage){
  const unsigned zone=stage&255u;
  return (stage>>8)==2u&&zone<8&&zone!=2u&&(directTrialMask()&(1u<<zone));
 }
 void clearTrial(){trialLease=trialOffer=trialDamage=false;trialActor=trialClock=0;trialStage=0;trialCharacter=0xffu;}
 unsigned prepareTrial(bool enabled,bool gameplay,unsigned stage,uint32_t actor,bool alreadyActive){
  trialDamage=false;trialOffer=false;
  if(!enabled||!gameplay||!supportedTrial(stage)||!scope()||trialFault||z!=stage||owner!=actor||!owner||!trialEligibility()||b(owner+0x324)!=b(0x022c4560)){
   clearTrial();return 0;
  }
  const unsigned hp=h(bossGlobal+8),max=h(bossGlobal+10),rings=h(owner+0x3ae);
  if((max!=6&&max!=8)||!hp||hp>max){clearTrial();return 0;}
  if(alreadyActive){
   if(!trialLease||trialActor!=actor||trialStage!=stage||trialCharacter!=b(owner+0x324)){clearTrial();return 0;}
   return counts[z&255];
  }
  if(trialLease)clearTrial();
  trialOffer=book.ready(rings,trialEligibility());
  return trialOffer?counts[z&255]:0;
 }
 void publishTrial(bool enabled,bool active,bool paused,unsigned stage,uint32_t actor){
  trialDamage=false;
  if(!enabled||!active||!supportedTrial(stage)||!scope()||trialFault||owner!=actor||z!=stage||!trialEligibility()){
   clearTrial();return;
  }
  if(!trialLease){
   if(!trialOffer||!book.ready(h(owner+0x3ae),trialEligibility())){clearTrial();return;}
   trialLease=true;trialActor=actor;trialStage=stage;trialCharacter=b(owner+0x324);lastMutationClock=0;
#if defined(ENCORE_QA_BOSS_DIRECT_MANUAL) && ENCORE_QA_BOSS_DIRECT_MANUAL == 1
   if((z&255u)!=0u)std::fprintf(stderr,"[SUPER_BOSS_MANUAL_QA] z=%04x caveat=unverified-direct-handler nativeClear=%d\n",z,int(unlocked()));
#endif
#if defined(ENCORE_QA_MANUAL_ELIGIBILITY) && ENCORE_QA_MANUAL_ELIGIBILITY == 1
   if(encore_manual_qa::enabled())std::fprintf(stderr,"[SUPER_BOSS_MANUAL_ELIGIBILITY] z=%04x nativeClear=%d artificialEligibility=%d realMask=%04x rings=%u\n",z,int(unlocked()),int(!unlocked()),book.mask,h(actor+0x3ae));
#endif
   std::fprintf(stderr,"[SUPER_BOSS_TRIAL_BEGIN] z=%04x clock=%u actor=%08x ringMask=%04x rings=%u\n",z,clock,actor,book.mask,h(actor+0x3ae));
  }
  if(trialActor!=actor||trialStage!=stage||trialCharacter!=b(owner+0x324)||trialCharacter!=b(0x022c4560)){clearTrial();return;}
  trialOffer=false;trialClock=clock;trialDamage=!paused&&h(owner+0x3ae)>0;
 }
 bool activeTrialDamage()const{
  return trialLease&&trialDamage&&!trialFault&&owner==trialActor&&z==trialStage&&supportedTrial(z)&&
         clock>=trialClock&&clock-trialClock<=2u&&trialEligibility()&&trialCharacter==b(owner+0x324)&&trialCharacter==b(0x022c4560)&&book.mask==fullMask(z&255)&&h(owner+0x3ae)>0;
 }
 // Static native ownership proofs below are necessary, not sufficient:
 // runtime accepted hits remain required to establish per-boss support.
 bool exactNativeTarget(const HitSpec& site)const{
  if(!span(hit.own,0x2c)||!span(hit.target,0x68)||w(hit.own+0x18)!=hit.target||
     w(hit.own+0x1c)!=site.entry||(w(hit.target+0x54)&4u))return false;
  const unsigned zone=z&255u;
  switch(zone){
  case 0:case 4: // both native constructors 022CCE24; vulnerable subobject ctor 022CC904/9A8/A30.
   return site.entry==0x022c6bc0&&span(hit.target,0x444)&&hit.own==hit.target+0x20c&&
      span(w(0x02369ad8),0x20)&&w(hit.target+0x300)==w(0x02369ad8);
  case 1:{ // Main 022D4EB0/ED4; 10 primary and cloned rects native 022D4F94→50E4.
   if(!span(hit.target,0x1478)||hit.target!=w(0x02369ae0))return false;
   const unsigned off=hit.own-hit.target;
   // Callback table 0236521C indices 4 & 5 -> CDBB0/CD880; stride2C.
   return (site.entry==0x022cdbb0&&(off==0x1034||off==0x11ec))||
          (site.entry==0x022cd880&&(off==0x1060||off==0x1218));
  }
  case 2:return false; // Reflected/gimmick only. Never promote, no direct proof.
  case 3:{ // 022DE96C/974 loads active sub-object; 9BC/9C4 installs callback at +134.
   const auto main=w(0x02369b2c);
   return site.entry==0x022ded44&&span(main,0x210)&&hit.target==w(main+0x20c)&&
      span(hit.target,0x160)&&hit.own==hit.target+0x134;
  }
  case 5:{ // Main 022E6C68/C8C; 022E6FFC/7000 builds active rects D60/D8C.
   if(!span(hit.target,0x1130)||hit.target!=w(0x02369b4c))return false;
   const unsigned off=hit.own-hit.target;
   return (site.entry==0x022e0e7c&&off==0xd60)||(site.entry==0x022e0c94&&off==0xd8c);
  }
  case 6:{ // 022EE958/960 main, 9B0 stores target+214; EC8C/CE8 owner +378.
   const uint32_t main=w(0x02369b78);
   return site.entry==0x022eb5fc&&span(main,0x218)&&span(hit.target,0x4d8)&&
      hit.target==w(main+0x214)&&hit.own==hit.target+0x378;
  }
  case 7: // 022FA164/168 alloc 5A8; A1DC/E0/F0 associates native model parent.
   return site.entry==0x022f50b0&&span(hit.target,0x5a8)&&hit.own==hit.target+0x20c&&
      span(w(0x02369b84),0x68)&&span(w(0x02369b8c),0x20)&&w(hit.target+0x468)==w(0x02369b8c);
  default:return false;
  }
 }
 bool exactNativeSub(const HitSpec& site,const uint32_t* r,unsigned phase)const{
  if(!exactNativeTarget(site)||!exactPlayerAttack())return false;
  // Each native register identity below was observed at the exact accepted
  // ARM SUB; don't infer direct ownership from an arbitrary boss HP write.
  switch(site.sub){
  case 0x022c6be8:return r[5]==owner&&r[6]==hit.other&&r[0]==bossGlobal;
  case 0x022cd8b8:return r[8]==hit.target&&r[9]==hit.other&&r[2]==bossGlobal;
  case 0x022cdbe8:return r[7]==hit.target&&r[8]==hit.other&&r[12]==bossGlobal;
  case 0x022ded90:return r[4]==owner&&r[0]==bossGlobal&&r[1]==w(0x02369b2c)&&h(owner+0x328)==0x30u;
  case 0x022e0cb8:case 0x022e0ea0:return r[5]==hit.target&&r[6]==hit.other&&r[2]==bossGlobal;
  case 0x022eb7d4:return r[4]==owner&&r[5]==hit.target&&r[6]==hit.other&&r[2]==bossGlobal&&phase!=0x28u&&phase!=0x29u&&
     (h(owner+0x328)==0x30u||h(owner+0x328)==0x31u);
  case 0x022f50ec:return phase==0x38u&&sawFinal1&&r[5]==owner&&r[4]==hit.target&&r[6]==hit.other&&r[7]==hit.own&&r[3]==bossGlobal;
  case 0x022f51a0:return phase!=0x38u&&r[5]==owner&&r[4]==hit.target&&r[6]==hit.other&&r[7]==hit.own&&r[3]==bossGlobal&&h(owner+0x328)==0x30u;
  default:return false; // notably reflected boss 3 SUB at 022D8E24
  }
 }
 bool exactPlayerAttack()const{
  if(!owner||hit.attacker!=owner||!span(hit.other,0x2c)||w(hit.other+0x18)!=owner||hit.caller!=0x0206da88u)return false;
  if((hit.sourceFlags&0x1004u)!=4u)return false;
  return (hit.other==owner+0x2ccu&&hit.category==0x13u)||
         (hit.other==owner+0x2a0u&&(hit.category==0x0au||hit.category==0x1fu));
 }
 void reset(){*this=Session{};}
 bool scope(){
  const unsigned stage=h(0x022c457c),zone=stage&255u;
  if((stage>>8)!=2||zone>=8||w(0x022c4570)!=0){reset();return false;}
  const uint32_t t=w(0x0236ac80),m=span(t,28)?w(t+16):0;
  if(!span(m,0x9d8)||w(t+8)!=0x0235bd10||w(t+12)!=0x0235c168||(w(t+20)&1)){reset();return false;}
  const uint32_t a=w(0x0236ac60),now=w(0x022c4580);const unsigned lives=b(0x022c45a4);
  const bool live=span(a,0x424)&&b(a)==1&&b(a+0x324)<=1&&!(w(a+0x54)&4)&&w(a+0x68)!=0x02348f58;
  if(task!=t||work!=m||z!=stage){reset();task=t;work=m;z=stage;book.reset(zone);life=lives;std::fprintf(stderr,"[SUPER_BOSS_SESSION] z=%04x task=%08x work=%08x clock=%u\n",z,t,m,now);}
  if((owner&&(!live||a!=owner||lives<life))||now<clock){invalid=true;book.reset(zone);pending={};hit={};awaitingPost=0;saw2=sawFinal1=false;clearTrial();}
  if(live&&!owner){owner=a;life=lives;}
  clock=now;return !invalid;
 }
 int slot(uint32_t p)const{
  const uint32_t base=work+0x1a0;
  if(p<base||p-base>=64u*0x1c||((p-base)%0x1c))return -1;
  return int((p-base)/0x1c);
 }
 bool unlocked()const{return (w(0x022c4688)&0x1000u)!=0;}
 bool trialEligibility()const{
  const bool genuine=supportedTrial(z)&&owner&&!invalid&&!trialFault&&w(0x022c4570)==0&&
      book.mask==fullMask(z&255u);
  return encore_manual_qa::readEligibility(unlocked(),encore_manual_qa::enabled(),!encore_manual_qa::conflict(),genuine);
 }
 void ring(unsigned pc,const uint32_t* r){
  if(!scope())return;
  if(pc==0x0235b140){
   const int k=slot(r[4]);const uint32_t event=r[0],x=r[1],y=r[2];
   if(k<0||r[5]!=work||r[3]!=255||!span(event,2)||b(event)==255||b(event)!=(x>>8&255u)||b(event+1)!=(y>>8&255u)||x%256||y%256||w(r[4])!=x||w(r[4]+4)!=y||h(r[4]+0x10)!=0x80||h(r[4]+0x12)!=0x620)return;
   const bool ok=book.begin(k,event,x>>8,y>>8);
   std::fprintf(stderr,"[SUPER_BOSS_RING_SPAWN] z=%04x clock=%u slot=%d event=%08x x=%u y=%u id=%d ok=%d\n",z,clock,k,event,x>>8,y>>8,pointId(z&255,x>>8,y>>8),int(ok));return;
  }
  if(pc==0x0235bf20){
   const int k=slot(r[9]);if(k>=0&&r[10]==work&&r[1]&&r[1]==w(r[9]+0x18)){
    book.discard(k);std::fprintf(stderr,"[SUPER_BOSS_RING_OFFSCREEN] z=%04x clock=%u slot=%d event=%08x\n",z,clock,k,r[1]);}return;
  }
  if(pc==0x0235bfcc){
   pending={};const int k=slot(r[9]);if(k<0||r[10]!=work||r[0]!=owner||!owner||r[1]!=1)return;
   const auto event=w(r[9]+0x18);pending={owner,r[9],event,clock,w(r[9]),w(r[9]+4),h(owner+0x3ae),h(owner+0x3b0)};return;
  }
  if(pc==0x0235bfd0){
   const auto t=pending;pending={};const int k=slot(t.slot);
   if(k<0||t.owner!=owner||r[9]!=t.slot||r[10]!=work||clock!=t.clock||w(t.slot+0x18)!=t.event)return;
   const unsigned nr=h(owner+0x3ae),total=h(owner+0x3b0);
   const bool increment=nr==t.old+1&&total==t.total+1; // saturated / no actual increment fails closed
   const bool original=t.event&&span(t.event,2)&&b(t.event)==255&&t.x%256==0&&t.y%256==0&&w(t.slot)==t.x&&w(t.slot+4)==t.y;
   const bool unique=book.collected(k,original?t.event:0,t.x>>8,t.y>>8,increment);
   std::fprintf(stderr,"[SUPER_BOSS_RING_PICK] z=%04x clock=%u slot=%d event=%08x x=%u y=%u old=%u now=%u total=%u->%u increment=%d unique=%d mask=%04x all=%04x readyPotential=%d\n",z,clock,k,t.event,t.x>>8,t.y>>8,t.old,nr,t.total,total,int(increment),int(unique),book.mask,fullMask(z&255),int(book.ready(nr,unlocked())));
  }
 }
 bool zoneMatches(unsigned x)const{return (z&255)==x||((z&255)==4&&x==0);}
 unsigned tier(unsigned pc,unsigned op,const uint32_t* r){
  if(pc==0x0235c168&&op==0xe92d4010){if(task&&task==r[0]){std::fprintf(stderr,"[SUPER_BOSS_SESSION_END] z=%04x task=%08x mask=%04x\n",z,task,book.mask);reset();}return op;}
  const HitSpec* site=nullptr;
  for(const auto& s:hits)if((pc==s.entry&&op==s.entryOp)||(pc==s.sub&&op==s.subOp)||(pc==s.post&&op==s.postOp)||(pc==s.threshold&&op==s.thresholdOp)){site=&s;break;}
  if(!site||!scope()||!zoneMatches(site->zone))return op;
  const unsigned hp=h(bossGlobal+8),max=h(bossGlobal+10),phase=w(bossGlobal+4);
  if(pc==site->entry){
   if(awaitingPost&&expectedDamage>1){trialFault=true;clearTrial();std::fprintf(stderr,"[SUPER_BOSS_TRIAL_FAULT] callback reentry before native post\n");}
   hit={};awaitingPost=0;expectedDamage=1;
   if(!span(r[0],0x2c)||!span(r[1],0x2c))return op;
   const uint32_t target=w(r[0]+0x18),attacker=w(r[1]+0x18);
   hit={pc,r[0],r[1],attacker,target,clock,phase,hp,r[14],w(r[1]+0x20),h(r[1]+0xa),span(target,0x68)&&span(attacker,0x68)&&w(r[0]+0x1c)==pc};return op;
  }
  if(pc==site->sub){
   const bool matched=hit.exact&&hit.entry==site->entry&&hit.clock==clock&&hit.phase==phase&&hit.hp==hp&&r[site->hpRegister]==hp&&hp&&hp<=max&&max<=8;
   const bool direct=matched&&hit.attacker==owner&&owner&&b(owner)==1;
   HitGate future{direct,true,matched,true,true,true,saw2,sawFinal1};
   const unsigned hypothetical=suggestedDamage(z&255,hp,phase,future);
   const bool exactTarget=exactNativeTarget(*site),exactSub=exactNativeSub(*site,r,phase);
   const bool exactTrial=activeTrialDamage()&&direct&&exactSub&&(max==6||max==8)&&
       op==site->subOp&&(op&0xffu)==1u&&lastMutationClock!=clock;
   HitGate trial{direct,exactTrial,matched,hit.phase==phase,exactTrial,trialLease,saw2,sawFinal1};
   unsigned amount=exactTrial?suggestedDamage(z&255,hp,phase,trial):1u;
   if(amount<1||amount>3||amount>hp)amount=1;
   awaitingPost=site->post;preHp=hp;expectedDamage=amount;
   std::fprintf(stderr,"[SUPER_BOSS_HIT_PRE] z=%04x clock=%u pc=%08x phase=%x hp=%u max=%u own=%08x other=%08x target=%08x attacker=%08x player=%08x nativeReg=%u matched=%d direct=%d floor2Seen=%d final1Seen=%d candidateIfVerified=%u nativeDamage=%u caller=%08x category=%x sourceFlags=%04x trial=%d exactTarget=%d exactAttack=%d exactSub=%d\n",z,clock,pc,phase,hp,max,hit.own,hit.other,hit.target,hit.attacker,owner,r[site->hpRegister],int(matched),int(direct),int(saw2),int(sawFinal1),hypothetical,amount,hit.caller,hit.category,hit.sourceFlags,int(exactTrial),int(exactTarget),int(exactPlayerAttack()),int(exactSub));
   if(amount>1){lastMutationClock=clock;std::fprintf(stderr,"[SUPER_BOSS_TRIAL_DAMAGE] z=%04x old=%u amount=%u expected=%u\n",z,hp,amount,hp-amount);return (op&~0xffu)|amount;}
   return op;
  }
  if(pc==site->post){
   const bool paired=awaitingPost==pc&&preHp>=expectedDamage&&hp+expectedDamage==preHp;
   std::fprintf(stderr,"[SUPER_BOSS_HIT_POST] z=%04x clock=%u pc=%08x phase=%x old=%u new=%u paired=%d expectedDamage=%u\n",z,clock,pc,phase,preHp,hp,int(paired),expectedDamage);
   if(expectedDamage>1&&!paired){trialFault=true;clearTrial();std::fprintf(stderr,"[SUPER_BOSS_TRIAL_FAULT] native post mismatch; disabled for this encounter\n");}
   awaitingPost=0;expectedDamage=1;
   if((z&255)==7&&pc==0x022f51b0&&phase!=0x38&&hp==1&&paired)sawFinal1=true;
   return op;
  }
  if(pc==site->threshold){if((z&255)<6&&hp==2)saw2=true;std::fprintf(stderr,"[SUPER_BOSS_MILESTONE] z=%04x clock=%u pc=%08x phase=%x hp=%u\n",z,clock,pc,phase,hp);}
  return op;
 }

};
static_assert(Session::supportedTrial(0x0200u));
static_assert(!Session::supportedTrial(0x0202u)&&!Session::supportedTrial(0x0100u)&&!Session::supportedTrial(0x0300u));
#if defined(ENCORE_QA_BOSS_DIRECT_MANUAL) && ENCORE_QA_BOSS_DIRECT_MANUAL == 1
static_assert(Session::supportedTrial(0x0201u)&&Session::supportedTrial(0x0203u)&&Session::supportedTrial(0x0204u)&&Session::supportedTrial(0x0205u)&&Session::supportedTrial(0x0206u)&&Session::supportedTrial(0x0207u));
#else
static_assert(!Session::supportedTrial(0x0201u)&&!Session::supportedTrial(0x0203u)&&!Session::supportedTrial(0x0204u)&&!Session::supportedTrial(0x0205u)&&!Session::supportedTrial(0x0206u)&&!Session::supportedTrial(0x0207u));
#endif
}
