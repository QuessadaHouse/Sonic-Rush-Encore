#pragma once
// Private opt-in native QoL adapter. Default all OFF; no position/save/score
// writes, injected assets, boss targets, active-hover or trick input interruption.
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "state.h"
#include "viewport.hpp"
#include "enhanced_moves_policy.hpp"
#include "stomp_fx.hpp"

namespace encore_qol_native {
enum class HomingMode : uint8_t { Original=0, Rush=1, Enhanced=2 };
struct Preferences {
    bool stomp=false, airBoost=false;
    HomingMode homing=HomingMode::Original;
    bool extendedAirBoost=false; // Independently verified native Blaze post-hover context.
    bool extendedTrickAirBoost=false; // Private gate tests both characters.
    bool verifiedSonicTrickAirBoost=false; // Real native Sonic trick route verified; Blaze pending.
    bool extendedStompHover=false,extendedStompTrick=false; // private, unverified
    bool extendedStompFall=false,extendedStompActiveTrick=false,extendedStompSuper=false; // independent private gates
    bool extendedStompRebound=false; // private, exact witnessed native Homing contact only
    bool extendedStompActiveHover=false; // private deliberate active-R release experiment
    bool verifiedSonicStompRoute7=false,verifiedBlazeStompFall=false; // actual configured, narrow witnessed contexts
    bool afterLaunch=false; // springs, ramps and free fall: every native in-air pose the player controls
    bool extendedHomingHover=false; // private QA; no public gate before actual target contact
    constexpr bool any()const{return stomp||airBoost||homing!=HomingMode::Original;}
};
class Moves {
    using Action=encore_enhanced_moves::Action;
    using Request=encore_enhanced_moves::Request;
    using Sample=encore_enhanced_moves::Sample;
    using Policy=encore_enhanced_moves::Policy;
    using Mask=encore_enhanced_moves::Mask;
    static constexpr uint32_t ActorGlobal=0x0236ac60u, StageGlobal=0x022c457cu, ModeGlobal=0x022c4570u, ClockGlobal=0x022c4580u;
    static constexpr uint32_t InAir=0x0234a288u,UpdateBoost=0x023466e8u,NativeHoming=0x02348ca8u,NativeDash=0x0234a878u,NativeHover=0x02348974u;
    static constexpr uint32_t RegistryCount=0x022c5679u,RegistryRects=0x022c5a3cu;
    // Explicit no-target action token, never interpreted as a guest pointer.
    static constexpr uint64_t AirDashToken=0xffffffffffffffffull;
    Preferences prefs{};
    Policy policy{};
    Request pending{};
    uint32_t owner=0,stage=0,clock=0,prevLife=0;
    uint64_t epoch=0;
    bool ownerLive=false,superNow=false,eligibleScene=false,hoverWitness=false;
    bool emptyDashUsed=false; // Once per genuine airborne interval; real targets remain valid.
    encore_enhanced_moves::AChord aChord{}; // fresh logical A selects Stomp or Homing
    bool superStompPermit=false; // authoritative Super movement arbitration from host
    struct SpinArm {uint32_t actor=0,stage=0,clock=0;uint64_t epoch=0;bool preserveContact100=false;};
    SpinArm spinArm{};
    encore_stomp_fx::Witness stompFx{};
    static bool privateStompFx(){static const bool on=[](){const char* e=std::getenv("RUSH_QOL_QA_STOMP_FX");return e&&e[0]=='1'&&!e[1];}();return on;}
    void noteStompFx(){
        if(!privateStompFx()||!prefs.stomp||!eligibleScene||!ownerLive||!liveActor(owner))return;
        // Transformed Stomp is already guarded by authorized ordinary native
        // spin ownership. Palette derives from actual character and actual
        // active Super state, not a texture guess or selected menu language.
        if(superNow&&!superStompPermit)return;
        const bool blaze=r8(owner+0x324)==1;
        const auto style=blaze?(superNow?encore_stomp_fx::Style::BurningBlaze:encore_stomp_fx::Style::Blaze):
            (superNow?encore_stomp_fx::Style::SuperSonic:encore_stomp_fx::Style::Sonic);
        stompFx.begin(owner,stage,epoch,r32(ClockGlobal),style,r32(owner+0x3dc),s16(owner+0x350));
    }

    struct ReboundWatch {uint32_t actor=0,stage=0,clock=0,target=0;uint64_t epoch=0;int gauge=0;bool witnessed=false;};
    ReboundWatch rebound{};
    struct HoverTicket {uint32_t actor=0,stage=0,clock=0;uint64_t epoch=0;unsigned phase=0;};
    HoverTicket hoverTicket{}; // 1 wait observed native release; 2 ready; 3 proposed
    uint32_t hoverInputActor=0,hoverInputStage=0;uint64_t hoverInputEpoch=0;
    bool hoverInputSampled=false,hoverLastA=false,hoverLastR=false,hoverMaskA=false,hoverMaskR=false;

    static constexpr uint32_t NativeJump=0x0234ac58u;
    static bool span(uint32_t a,uint32_t n){return a>=0x02000000u&&a<=0x02400000u&&n<=0x02400000u-a;}
    static bool aligned(uint32_t a){return !(a&3u);}
    static uint32_t r32(uint32_t a){return bus_device_read32(9,a);}
    static uint16_t r16(uint32_t a){return uint16_t(bus_debug_read8(9,a)|(uint16_t(bus_debug_read8(9,a+1))<<8));}
    static int16_t s16(uint32_t a){return int16_t(r16(a));}
    static uint8_t r8(uint32_t a){return bus_debug_read8(9,a);}
    static void w16(uint32_t a,int n){bus_device_write16(9,a,uint16_t(int16_t(n)));}
    static bool storyStage(uint32_t st){return (st&255u)<7u&&(st>>8)<2u;}
    static bool liveActor(uint32_t actor){
        return aligned(actor)&&span(actor,0x424)&&r32(ActorGlobal)==actor&&
               r8(actor+0x324)<=1&&r8(actor+0x324)==r8(0x022c4560u)&&
               r32(actor+0x68)>=0x02340000u&&r32(actor+0x68)<0x02360000u&&
               !(r32(actor+0x54)&4u);
    }
    static bool actionAir(uint32_t a){
        // Native ordinary jump selects spin animation 0x30 (0234AC60),
        // then writes InAir at 0234ACB4. Homing also uses 0x30, but has
        // distinct callback 02348B28/status 0x40; launcher 023547F0
        // has status trick bit 2. Keep these, hover and attached excluded.
        const unsigned id=r16(a+0x328);
        return r32(a+0x68)==InAir&&r32(InAir)==0xe92d4070u&&
               // 0x18 rises off a ramp or dash and 0x19 is its own fall: same
               // callback, same native R/A/B handling as 0x13..0x17.
               ((id>=0x13u&&id<=0x19u)||id==0x30u)&&
               (r32(a+0x58)&0x11u)==0x10u&&
               !(r32(a+0x32c)&(0x2u|0x40u|0x400u|0x100000u|0x200000u|0x1000000u))&&
               !(r32(a+0x330)&0x1000u)&&
               !r32(a+0x3e8)&&!(r16(a+0x62)&15u)&&!r8(a+0x325);
    }
    static bool ground(uint32_t a){
        const auto cb=r32(a+0x68),fl=r32(a+0x58);
        return (cb==0x0234bfa0u||cb==0x0234aec8u||cb==0x02348350u)&&
               (fl&0x11u)==1u&&!r32(a+0x3e8)&&
               !(r32(a+0x32c)&(0x2u|0x40u|0x400u|0x100000u|0x200000u|0x1000000u))&&
               !(r32(a+0x330)&0x1000u);
    }
    // Native ordinary spin-jump only: no forcing unrelated animation,
    // damage category, trick/attack state, pointer or asset. Both Sonic and
    // Blaze initialize this same rectangle in 0234AC58..0234ADB8. A live
    // collision replay is still required; this is a private QA gate.
    static bool stompReady(uint32_t a){
        return actionAir(a)&&r16(a+0x328)==0x30u&&
               r32(a+0x2e4)==a&&r32(a+0x2ec)==0x13u&&
               r32(a+0x2f0)==0u&&!(r16(a+0x2d6)&0x3600u);
    }
    static bool nativeAirCore(uint32_t a) {
        // Same shared exact ARM InAir callback/flags as ordinary boost;
        // allow only the native trick flag separately, not attached/lock
        // states, damage/launcher transition callbacks, hover, or gimmicks.
        return r32(a+0x68)==InAir && r32(InAir)==0xe92d4070u &&
               (r32(a+0x58)&0x11u)==0x10u &&
               !(r32(a+0x32c)&(0x40u|0x400u|0x100000u|0x200000u|0x1000000u)) &&
               !(r32(a+0x330)&0x1000u)&&!r32(a+0x3e8)&&!(r16(a+0x62)&15u)&&!r8(a+0x325);
    }
    // A plain spring leaves the native trick flag (2) set for the whole flight
    // and walks the poses 0x13 (rise) -> 0x14 -> 0x15 -> 0x19 (fall). The
    // player already steers and tricks there. Busy trick animation (4),
    // finisher (8), boost (0x80), buffered input and the scripted locks
    // rejected by nativeAirCore stay native.
    static bool launchedAir(uint32_t a){
        const auto id=r16(a+0x328);
        return nativeAirCore(a)&&(r32(a+0x32c)&0x8eu)==2u&&!r32(a+8)&&
               ((id>=0x13u&&id<=0x19u)||id==0x30u||(id>=0x38u&&id<=0x3au));
    }
    // Pose 2: falling after an enemy bounce or off a ledge, no flag owned.
    static bool looseFall(uint32_t a){
        return nativeAirCore(a)&&!(r32(a+0x32c)&0x8eu)&&!r32(a+8)&&r16(a+0x328)==2u;
    }
    bool reboundReady(uint32_t a)const {
        return prefs.extendedStompRebound&&rebound.witnessed&&rebound.actor==a&&
            rebound.stage==stage&&rebound.epoch==epoch&&r8(a+0x324)==0&&
            nativeAirCore(a)&&r16(a+0x328)==2u&&!(r32(a+0x32c)&0x8eu)&&
            r32(a+0x2e4)==a&&r16(a+0x2d6)==0x0125u&&r32(a+0x2ec)==0x13u&&r32(a+0x2f0)==0u;
    }
    void clearHoverInput(){hoverTicket={};hoverInputActor=hoverInputStage=0;hoverInputEpoch=0;
        hoverInputSampled=hoverLastA=hoverLastR=hoverMaskA=hoverMaskR=false;}
    bool activeHoverExact(uint32_t a)const {
        return liveActor(a)&&r8(a+0x324)==1&&r32(a+0x68)==NativeHover&&r16(a+0x328)==52u&&
            r32(NativeHover)==0xe92d4010u&&r32(0x023489d4u)==0xe2100c01u&&
            r32(0x023489ecu)==0xe1a00004u&&r32(0x0234c644u)==0xe92d4ff0u&&
            r32(0x0234ab34u)==0xe92d4030u&&(r32(a+0x58)&0x11u)==0x10u&&
            !(r32(a+0x32c)&(0x2u|0x4u|0x8u|0x40u|0x80u|0x400u|0x100000u|0x200000u|0x1000000u))&&
            !(r32(a+0x330)&0x1000u)&&!r32(a+0x3e8)&&!(r16(a+0x62)&15u)&&!r8(a+0x325)&&
            !r32(a+8)&&s16(a+0x3e0)>0&&r32(a+0x340)==NativeJump&&r32(NativeJump)==0xe92d4010u;
    }
    bool hoverTicketCurrent(uint32_t a,unsigned phase)const {
        return prefs.extendedStompActiveHover&&hoverTicket.phase==phase&&hoverTicket.actor==a&&
            hoverTicket.stage==stage&&hoverTicket.epoch==epoch&&ownerLive&&eligibleScene&&!superNow&&
            r32(ClockGlobal)>=hoverTicket.clock&&r32(ClockGlobal)-hoverTicket.clock<=3u&&
            storyStage(stage)&&r32(ModeGlobal)==0&&liveActor(a);
    }
    bool extendedStompContext(uint32_t a)const{
        if(!prefs.stomp||(!prefs.extendedStompHover&&!prefs.extendedStompTrick&&!prefs.extendedStompFall&&!prefs.extendedStompActiveTrick&&!prefs.extendedStompRebound&&!prefs.verifiedSonicStompRoute7&&!prefs.verifiedBlazeStompFall&&!prefs.afterLaunch)||
           !nativeAirCore(a)||r32(a+0x340)!=NativeJump||r32(NativeJump)!=0xe92d4010u||
           r32(0x0234ac60u)!=0xe3a01030u||r32(0x0234adb8u)!=0xebf48d3du||
           r32(0x0206e2b4u)!=0xe5801020u||r32(a+8))return false;
        const auto st=r32(a+0x32c);const auto id=r16(a+0x328);
        if(st&(0x80u|0x8u))return false; // native boost / trick finisher always wins
        if(st&2u){
            if(r32(0x0234a6d8u)!=0xe2110002u)return false;
            // Bit4 is native final-chain lock (not generic active animation);
            // retain only the previous hidden experiment, never configured.
            // Standard A/B trick action57/status2 can be actively animating.
            // Buffered input (+8), finisher, attachment remain excluded.
            if(st&4u)return prefs.extendedStompActiveTrick&&id>=0x38u&&id<=0x3au;
            // Actual configured gates only the witnessed Sonic descending
            // native spring (20) and standard B trick (57), not broad IDs.
            return (prefs.afterLaunch&&launchedAir(a))||
                (prefs.verifiedSonicStompRoute7&&r8(a+0x324)==0&&(id==20u||id==57u))||
                (prefs.extendedStompTrick&&((id>=0x13u&&id<=0x18u)||id==0x30u||(id>=0x38u&&id<=0x3au)));
        }
        if(st&4u)return false;
        // Native actual Homing contact witness only. Preserve 0x100 in
        // the attack rectangle; stock jump initialization clears 0x200/0x400
        // but deliberately does not clear native collision bookkeeping 0x100.
        if(reboundReady(a))return true;
        // Controllable native fall after ledge/rebound/spring handoff. The
        // original non-attacking rectangle must be positively disarmed;
        // use stock jump re-entry to initialize real spin attack. Do not
        // interrupt a native AirDash (0x18) or any alternate launcher state.
        if(((prefs.verifiedBlazeStompFall&&r8(a+0x324)==1&&id==2u)||
            (prefs.afterLaunch&&(id==2u||(id>=0x13u&&id<=0x17u)||id==0x19u))||
            (prefs.extendedStompFall&&(id==2u||(id>=0x13u&&id<=0x17u))))&&
           r32(a+0x2e4)==a&&r32(a+0x2ec)==0u&&r32(a+0x2f0)==0u)return true;
        // Real native hover release explicitly disarms rect; stock jump must
        // initialize it, never host-write a damage category or animation.
        return prefs.extendedStompHover&&hoverWitness&&r8(a+0x324)==1&&id==2u&&
            r32(NativeHover)==0xe92d4010u&&r32(0x0234ab34u)==0xe92d4030u&&
            r32(a+0x2e4)==a&&r32(a+0x2ec)==0u&&r32(a+0x2f0)==0u;
    }
    // Read-only private diagnostic at the requested fresh physical Down+A
    // and rejected native hook. Never changes movement policy or guest RAM.
    void stompDiagnostic(uint32_t a,const char* phase,unsigned keys,const Sample* sample=nullptr)const {
        if(!std::getenv("RUSH_QOL_QA_STOMP_DIAG")||!liveActor(a))return;
        const uint32_t st=r32(a+0x32c),fl=r32(a+0x58),cb=r32(a+0x68);
        const unsigned id=r16(a+0x328),rectFlags=r16(a+0x2d6);
        const uint32_t rectOwner=r32(a+0x2e4),rect20=r32(a+0x2ec),rect24=r32(a+0x2f0);
        unsigned fail=0; // bit mask exactly mirrors the common re-entry predicates.
        if(cb!=InAir)fail|=1u<<0;
        if(r32(InAir)!=0xe92d4070u)fail|=1u<<1;
        if((fl&0x11u)!=0x10u)fail|=1u<<2;
        if(st&(0x40u|0x400u|0x100000u|0x200000u|0x1000000u))fail|=1u<<3;
        if(r32(a+0x330)&0x1000u)fail|=1u<<4;
        if(r32(a+0x3e8))fail|=1u<<5;
        if(r16(a+0x62)&15u)fail|=1u<<6;
        if(r8(a+0x325))fail|=1u<<7;
        if(r32(a+0x340)!=NativeJump)fail|=1u<<8;
        if(r32(NativeJump)!=0xe92d4010u)fail|=1u<<9;
        if(r32(0x0234ac60u)!=0xe3a01030u)fail|=1u<<10;
        if(r32(0x0234adb8u)!=0xebf48d3du)fail|=1u<<11;
        if(r32(0x0206e2b4u)!=0xe5801020u)fail|=1u<<12;
        if(r32(a+8))fail|=1u<<13;
        if(st&(0x80u|8u))fail|=1u<<14;
        if((st&2u)&&r32(0x0234a6d8u)!=0xe2110002u)fail|=1u<<15;
        const bool fallRect=rectOwner==a&&!rect20&&!rect24;
        std::fprintf(stderr,"[QOL_STOMP_DIAG] phase=%s tick=%u actor=%08x key=%04x cb=%08x id=%u fl=%08x st=%08x commonFail=%04x parent=%08x lock=%04x attach=%08x side=%08x byte325=%u buffered=%08x animTimer=%u rectOwner=%08x rectFlags=%04x rect20=%08x rect24=%08x fallRect=%d core=%d ext=%d spin=%d charge=%d super=%d permit=%d hoverWitness=%d gates=%d%d%d%d%d sampleBusy=%d sampleClaims=%u nativeTrick=%d nativeHover=%d proposed=%d\n",
            phase,r32(ClockGlobal),a,keys,cb,id,fl,st,fail,r32(a+0x340),unsigned(r16(a+0x62)),r32(a+0x3e8),r32(a+0x330),unsigned(r8(a+0x325)),r32(a+8),unsigned(r16(a+0x32a)),rectOwner,rectFlags,rect20,rect24,int(fallRect),int(nativeAirCore(a)),int(extendedStompContext(a)),int(stompReady(a)),int(policy.stompAvailable()),int(superNow),int(superStompPermit),int(hoverWitness),int(prefs.extendedStompFall),int(prefs.extendedStompTrick),int(prefs.extendedStompActiveTrick),int(prefs.extendedStompHover),int(prefs.extendedStompSuper),sample?int(sample->nativeBusy):-1,sample?unsigned(sample->nativeClaims):0u,sample?int(sample->nativeTrick):-1,sample?int(sample->nativeHover):-1,int(bool(pending)));
    }
    bool spinArmValid()const{
        if(!spinArm.actor||!prefs.stomp||!eligibleScene||superNow||!ownerLive||
           spinArm.actor!=owner||spinArm.stage!=stage||spinArm.epoch!=epoch||
           !storyStage(stage)||(r32(StageGlobal)&0xffffu)!=stage||r32(ModeGlobal)!=0||
           !liveActor(owner))return false;
        const uint32_t now=r32(ClockGlobal);
        return now>=spinArm.clock&&now-spinArm.clock<=1u;
    }
    bool extendedHomingContext(uint32_t a)const{
        // Same InAir callback whose native R starts this very action.
        if(prefs.afterLaunch&&prefs.homing==HomingMode::Rush&&(launchedAir(a)||looseFall(a)))return true;
        // Native Blaze hover is a distinct callback. A same-lifetime
        // witness must reach its original cleanup action2, not arbitrary
        // recoil/damage action2, and never interrupt active hover or tricks.
        return prefs.extendedHomingHover&&prefs.homing==HomingMode::Rush&&hoverWitness&&
               r8(a+0x324)==1&&r16(a+0x328)==2u&&nativeAirCore(a)&&
               !(r32(a+0x32c)&(0x2u|0x4u|0x8u|0x80u))&&!r32(a+8)&&
               r32(NativeHover)==0xe92d4010u&&r32(0x02348a54u)==0xe92d4010u&&
               r32(0x0234ab34u)==0xe92d4030u&&
               r32(a+0x2e4)==a&&r32(a+0x2ec)==0u&&r32(a+0x2f0)==0u;
    }
    bool extendedBoostContext(uint32_t a)const{
        if((!prefs.extendedAirBoost&&!prefs.extendedTrickAirBoost&&!prefs.verifiedSonicTrickAirBoost)||!nativeAirCore(a))return false;
        if(prefs.afterLaunch&&((launchedAir(a)&&r32(0x0234a6d8u)==0xe2110002u)||looseFall(a)))return true;
        const uint32_t st=r32(a+0x32c);const auto id=r16(a+0x328);
        // Positive original trick path: 0234A6D4 branches on bit 2;
        // 0234A700-0234A7F8 keeps R and buffered A/B entirely native.
        // Do not boost into pending trick combo, finisher or lock phases;
        // accepted X/Y-only use is safe to test in stable native in-air.
        if(st&2u) {
            if(!prefs.extendedTrickAirBoost&&!(prefs.verifiedSonicTrickAirBoost&&r8(a+0x324)==0))return false;
            // Standard A/B trick animations 0x38..0x3a use bit 4 while
            // actually animating; native 02349B64 clears consumed input.
            // Boost during that animation without replacing its action.
            if(r32(0x0234a6d8u)!=0xe2110002u||
               r32(0x02349b64u)!=0xe5841008u||(st&8u)||r32(a+8))return false;
            if(st&4u)return id>=0x38u&&id<=0x3au;
            return (id>=0x13u&&id<=0x18u)||id==0x30u||
                   (id>=0x38u&&id<=0x3au);
        }
        // Hover release/timer native cleanup 023489EC->0234AB34 selects
        // action2 and restores InAir callback. Require same-lifetime actual
        // hover witness; never treat arbitrary native action2 as safe.
        return prefs.extendedAirBoost&&hoverWitness&&r8(a+0x324)==1&&id==2u&&
               r32(NativeHover)==0xe92d4010u&&r32(0x02348a54u)==0xe92d4010u&&
               r32(0x0234ab34u)==0xe92d4030u;
    }
    bool boostReady(uint32_t a)const{
        const bool ordinary=actionAir(a);
        if(!ordinary && !extendedBoostContext(a))return false;
        // Native StartBoost spends at 02346CCC only when super/instant
        // boost timer +3b6 is zero. Preserve existing ordinary behavior;
        // new contexts require actual native cost path, never free charge.
        if(!ordinary && s16(a+0x3b6)!=0)return false;
        return r32(UpdateBoost)==0xe92d4030u&&r32(0x02346b10u)==0xe92d4010u&&
               !(r32(a+0x32c)&0x80u)&&!r8(a+0x3ce)&&s16(a+0x350)>=0x50;
    }
    static bool validRect(uint32_t actor,uint32_t rect,uint32_t& target,int64_t& dist){
        if(!aligned(rect)||!span(rect,0x28)||(r16(rect+0xa)&0x1000u))return false;
        target=r32(rect+0x18);
        if(target==actor||!aligned(target)||!span(target,0x154)||r8(target)!=2||(r32(target+0x54)&4u))return false;
        const int64_t x=(int64_t(int32_t(r32(target+0x10)))-int32_t(r32(actor+0x10)))>>8;
        const int64_t y=(int64_t(int32_t(r32(target+0x14)))-int32_t(r32(actor+0x14)))>>8;
        if(x<=-182||x>=182||y<=-182||y>=182)return false;
        dist=x*x+y*y;
        // Native action does its own exact angle+range recheck.
        return rush_hud::inRange(int(x),int(y),r8(actor+5));
    }
    // Read-only exact native contact observation, private experiment. Never
    // derive a witness from position/velocity alone or a synthetic target.
    bool witnessedRegistryTarget(uint32_t a,uint32_t wanted)const {
        if(!wanted||r8(RegistryCount)>48)return false;
        for(unsigned i=0;i<r8(RegistryCount);++i){
            uint32_t t=0;int64_t dist=0;
            if(validRect(a,r32(RegistryRects+4*i),t,dist)&&t==wanted)return true;
        }
        return false;
    }
    void updateReboundWatch(uint32_t a,uint32_t tick) {
        if(!prefs.extendedStompRebound||!eligibleScene||superNow||!ownerLive||
           !storyStage(stage)||r32(ModeGlobal)!=0||r8(a+0x324)!=0||ground(a)) {rebound={};return;}
        if(rebound.actor&&(rebound.actor!=a||rebound.stage!=stage||rebound.epoch!=epoch||tick<rebound.clock))rebound={};
        const uint32_t cb=r32(a+0x68),st=r32(a+0x32c),nativeTarget=r32(a+0x3dc);
        if(cb==0x02348b28u && std::getenv("RUSH_QOL_QA_TRACE"))std::fprintf(stderr,"[QOL_REBOUND_PROBE] tick=%u op=%08x id=%u st=%08x attach=%08x lock=%x flag325=%u rectOwner=%08x attack=%08x defense=%08x target=%08x registry=%d\n",tick,r32(cb),unsigned(r16(a+0x328)),st,r32(a+0x3e8),unsigned(r16(a+0x62)&15u),unsigned(r8(a+0x325)),r32(a+0x2e4),r32(a+0x2ec),r32(a+0x2f0),nativeTarget,int(witnessedRegistryTarget(a,nativeTarget)));
        // Only freshly observed, real native Homing callback against a live
        // registry enemy. Native Dash/Other rebound are not equivalent.
        if(cb==0x02348b28u&&r32(cb)==0xe92d4010u&&r16(a+0x328)==0x30u&&
           (st&0x40u)&&!r32(a+0x3e8)&&!(r16(a+0x62)&15u)&&!r8(a+0x325)&&
           r32(a+0x2e4)==a&&r32(a+0x2ec)==0x13u&&r32(a+0x2f0)==0u&&
           witnessedRegistryTarget(a,nativeTarget)){
            rebound={a,stage,tick,nativeTarget,epoch,int(s16(a+0x350)),false};return;
        }
        if(rebound.actor&&!rebound.witnessed&&tick==rebound.clock+1u&&std::getenv("RUSH_QOL_QA_TRACE"))
            std::fprintf(stderr,"[QOL_REBOUND_POST] tick=%u cb=%08x id=%u core=%d st=%08x vy=%d gauge=%d prev=%d old=%08x new=%08x owner=%08x rect=%04x atk=%08x def=%08x\n",tick,cb,unsigned(r16(a+0x328)),int(nativeAirCore(a)),st,int(s16(a+0x30)),int(s16(a+0x350)),rebound.gauge,rebound.target,nativeTarget,r32(a+0x2e4),unsigned(r16(a+0x2d6)),r32(a+0x2ec),r32(a+0x2f0));
        // Contact proof comes from the original Homing callback, real reward,
        // exact native bounce and changed target. Rect initialization can settle
        // later; *dispatch* still requires the exact owned 0x0125 native rect.
        if(rebound.actor&&!rebound.witnessed&&tick==rebound.clock+1u&&
           cb==InAir&&r16(a+0x328)==2u&&nativeAirCore(a)&&!(st&0x8eu)&&
           s16(a+0x30)==-726&&s16(a+0x350)==rebound.gauge+400&&
           nativeTarget!=rebound.target&&r32(a+0x2e4)==a){
            rebound.witnessed=true;rebound.clock=tick;
            if(std::getenv("RUSH_QOL_QA_TRACE"))std::fprintf(stderr,"[QOL_STOMP_REBOUND_WITNESS] actor=%08x tick=%u oldTarget=%08x newTarget=%08x rectFlags=%04x\n",a,tick,rebound.target,nativeTarget,unsigned(r16(a+0x2d6)));
            return;
        }
        if(rebound.witnessed&&reboundReady(a))return;
        if(rebound.witnessed&&tick>=rebound.clock&&tick-rebound.clock<=2u&&cb==InAir&&r16(a+0x328)==2u&&nativeAirCore(a)&&!(st&0x8eu))return;
        if(rebound.actor&&tick==rebound.clock)return; // repeated render sample cannot create a new witness
        rebound={};
    }
    static uint64_t token(uint32_t rect,uint32_t target){return (uint64_t(rect)<<32)|target;}
    uint64_t target(uint32_t actor)const{
        const bool ordinary=actionAir(actor);
        if(prefs.homing==HomingMode::Original||(!ordinary&&!extendedHomingContext(actor)))return 0;
        if(r32(NativeHoming)!=0xe92d4070u||r32(NativeDash)!=0xe92d4030u||
           r32(0x02346e38u)!=0xe92d41f0u||r32(0x0206de54u)!=0xe92d4000u)return 0;
        // Exact native mask2 iterates the second 48-entry rectangle group.
        // Always validate membership and parent type. No guessed map objects.
        const unsigned n=r8(RegistryCount);if(n>48)return 0;
        const uint32_t native=r32(actor+0x3dc);
        int64_t best=INT64_MAX;uint64_t choice=0;
        for(unsigned i=0;i<n;++i){
            const uint32_t rect=r32(RegistryRects+4*i);uint32_t candidate=0;int64_t d=0;
            if(!validRect(actor,rect,candidate,d))continue;
            if(prefs.homing==HomingMode::Rush){
                if(candidate==native)return token(rect,candidate);
            }else if(d<best){best=d;choice=token(rect,candidate);}
        }
        // Unlike a genuine target, an empty-space dash must not be
        // repeated indefinitely during one airborne interval. Native R
        // already rejects action 0x18; preserve that restriction for A/B.
        if(choice)return choice;
        // In trick-capable air A without a target stays the native trick.
        return ((ordinary||(prefs.afterLaunch&&looseFall(actor)))&&!emptyDashUsed&&r16(actor+0x328)!=0x18u)?AirDashToken:0;
    }
    bool nowEligible(uint32_t actor,Action action)const{
        const uint32_t now=r32(ClockGlobal);
        const bool superAllowed=!superNow||(action==Action::Stomp&&prefs.extendedStompSuper&&superStompPermit&&liveActor(actor)&&stompReady(actor));
        return prefs.any()&&eligibleScene&&superAllowed&&ownerLive&&actor==owner&&
               storyStage(stage)&&(r32(StageGlobal)&0xffffu)==stage&&r32(ModeGlobal)==0&&
               now>=clock&&now-clock<=1&&liveActor(actor)&&
               (actionAir(actor)||(action==Action::AirBoost&&extendedBoostContext(actor))||
                (action==Action::Stomp&&extendedStompContext(actor))||
                (action==Action::Homing&&extendedHomingContext(actor)))&&
               !(r16(actor+0x420)&0x100u);
    }
    unsigned finish(bool accepted,unsigned result){
        const auto req=pending;pending={};
        if(!policy.commit(req,accepted))return 0;
        if(req.action==Action::Stomp&&result==0u)noteStompFx(); // committed direct impulse, never speculative route7
        if(std::getenv("RUSH_QOL_QA_TRACE"))
            std::fprintf(stderr,"[QOL_MOVE] accepted action=%u actor=%08x clock=%u target=%08x nativeRoute=%u\n",unsigned(req.action),owner,r32(ClockGlobal),unsigned(req.targetToken),result);
        return result;
    }
public:
    void configure(Preferences next){
        if(!next.stomp||next.extendedStompHover!=prefs.extendedStompHover||
           next.extendedStompTrick!=prefs.extendedStompTrick||next.extendedStompFall!=prefs.extendedStompFall||
           next.extendedStompActiveTrick!=prefs.extendedStompActiveTrick||next.extendedStompSuper!=prefs.extendedStompSuper||
           next.verifiedSonicStompRoute7!=prefs.verifiedSonicStompRoute7||next.verifiedBlazeStompFall!=prefs.verifiedBlazeStompFall||next.extendedStompRebound!=prefs.extendedStompRebound||next.extendedStompActiveHover!=prefs.extendedStompActiveHover)spinArm={};
        if(next.extendedStompRebound!=prefs.extendedStompRebound||!next.stomp)rebound={};
        if(!next.stomp||next.extendedStompActiveHover!=prefs.extendedStompActiveHover)clearHoverInput();
        if(!prefs.any()&&next.any()){policy=Policy{};aChord={};} // first sample binds held levels without action
        prefs=next;if(!prefs.stomp)stompFx.reset();
        if(!prefs.any()){pending={};hoverWitness=false;spinArm={};}
    }
    bool enabled()const{return prefs.any();}
    void suspendStompPresentation(){if(stompFx.active())stompFx.reset();}
    // Presentation-only reader after native emulation. Exact witnessed
    // descent, ground or real enemy bounce/reward; never writes guest state.
    void updateStompPresentation(bool visible,bool superActive){
        if(!stompFx.active())return;
        if(!visible||!privateStompFx()||!prefs.stomp||!eligibleScene||!ownerLive||!liveActor(owner)||
           (r32(StageGlobal)&0xffffu)!=stage||!storyStage(stage)||r32(ModeGlobal)!=0||
           encore_stomp_fx::transformed(stompFx.style())!=superActive){stompFx.reset();return;}
        const auto cb=r32(owner+0x68),flags=r32(owner+0x58),status=r32(owner+0x32c);const auto id=r16(owner+0x328);const int vy=s16(owner+0x30);
        const bool clean=!(status&(0x2u|0x4u|0x8u|0x40u|0x80u|0x400u|0x100000u|0x200000u|0x1000000u))&&
            !r32(owner+0x3e8)&&!(r32(owner+0x330)&0x1000u)&&!(r16(owner+0x62)&15u)&&!r8(owner+0x325);
        encore_stomp_fx::Observation o{};o.owner=owner;o.stage=stage;o.epoch=epoch;o.tick=r32(ClockGlobal);
        o.rawX=int32_t(r32(owner+0x10));o.rawY=int32_t(r32(owner+0x14));o.target=r32(owner+0x3dc);o.gauge=s16(owner+0x350);o.valid=clean;
        o.descending=clean&&stompReady(owner)&&vy>0;
        o.ground=clean&&ground(owner);
        // Actual stock landing may have contact+air flags set at once one
        // tick before the native ground callback. Inert until *real* ground.
        o.landingGap=clean&&((cb==InAir&&id==0x30u&&((flags&0x11u)==0x11u||(flags&0x11u)==1u)&&vy==0)||
          ((flags&0x11u)==0u&&(cb==0x0234bfa0u||cb==0x0234aec8u||cb==0x02348350u)));
        o.enemyBounce=clean&&cb==InAir&&id==2u&&vy==-726;
        stompFx.observe(o);
    }
    const encore_stomp_fx::Witness& stompPresentation()const{return stompFx;}
    bool dispatchPending()const{return prefs.any()&&(bool(pending)||spinArm.actor!=0u);}
    // Private test settings; later integration supplies localized preferences.
    static Preferences privateOptions(){
        auto on=[](const char* n){const auto* x=std::getenv(n);return x&&x[0]=='1'&&!x[1];};
        Preferences p;p.stomp=on("RUSH_QOL_QA_STOMP");p.airBoost=on("RUSH_QOL_QA_AIRBOOST");
        p.extendedAirBoost=on("RUSH_QOL_QA_AIRBOOST_EXTENDED");
        p.extendedTrickAirBoost=on("RUSH_QOL_QA_AIRBOOST_TRICK");
        p.afterLaunch=on("RUSH_QOL_QA_AFTER_LAUNCH");
        p.extendedStompActiveHover=p.stomp&&on("RUSH_QOL_QA_STOMP_ACTIVE_HOVER");
        p.extendedStompHover=p.stomp&&(on("RUSH_QOL_QA_STOMP_POSTHOVER")||p.extendedStompActiveHover);
        p.extendedStompTrick=p.stomp&&on("RUSH_QOL_QA_STOMP_TRICK");
        p.extendedStompFall=p.stomp&&on("RUSH_QOL_QA_STOMP_FALL");
        p.extendedStompActiveTrick=p.stomp&&on("RUSH_QOL_QA_STOMP_ACTIVE_TRICK");
        p.extendedStompSuper=p.stomp&&on("RUSH_QOL_QA_STOMP_SUPER");
        p.extendedStompRebound=p.stomp&&on("RUSH_QOL_QA_STOMP_REBOUND");
        if(on("RUSH_QOL_QA_HOMING"))p.homing=HomingMode::Rush; // Enhanced hidden until reticle proven.
        p.extendedHomingHover=on("RUSH_QOL_QA_HOMING_POSTHOVER");
        return p;
    }
    // Host input ownership only on a deliberate fresh Down+A while a
    // previously witnessed native Blaze hover continues with R already held.
    // Release R through the real native callback, not by forcing guest state.
    // Mask owned R/A until their real releases to avoid synthetic re-hover/A.
    void suspendActiveHoverInput(){if(prefs.extendedStompActiveHover)clearHoverInput();}
    void prepareActiveHoverInput(uint32_t actor,uint32_t zone,bool gameplay,bool paused,bool superActive,unsigned& keys){
        if(!prefs.extendedStompActiveHover){return;}
        const uint32_t tick=r32(ClockGlobal);
        if(!prefs.stomp||!gameplay||paused||superActive||!ownerLive||actor!=owner||zone!=stage||
           tick<clock||tick-clock>1||r32(ModeGlobal)!=0||!storyStage(zone)||!liveActor(actor)){
            clearHoverInput();return;
        }
        if(hoverInputActor!=actor||hoverInputStage!=zone||hoverInputEpoch!=epoch){
            clearHoverInput();hoverInputActor=actor;hoverInputStage=zone;hoverInputEpoch=epoch;
        }
        const bool rawA=(keys&1u)!=0,rawR=(keys&0x100u)!=0;
        const bool freshA=hoverInputSampled&&rawA&&!hoverLastA;
        const bool freshR=hoverInputSampled&&rawR&&!hoverLastR;
        const bool priorR=hoverInputSampled&&hoverLastR;
        hoverInputSampled=true;hoverLastA=rawA;hoverLastR=rawR;
        if(!rawA)hoverMaskA=false;if(!rawR)hoverMaskR=false;
        // A second explicit input or a different native action cancels the
        // pending release; never synthesize a R press when prior R still held.
        if(hoverTicket.phase){
            if(hoverTicket.actor!=actor||hoverTicket.stage!=zone||hoverTicket.epoch!=epoch||
               tick<hoverTicket.clock||tick-hoverTicket.clock>2||freshR||freshA||(keys&0xc02u))hoverTicket={};
            else if(hoverTicket.phase==1&&tick>hoverTicket.clock){
                if(nativeAirCore(actor)&&r16(actor+0x328)==2u&&hoverWitness&&extendedStompContext(actor)&&
                   r32(actor+0x2e4)==actor&&r32(actor+0x2ec)==0u&&r32(actor+0x2f0)==0u){
                    hoverTicket.phase=2;
                    if(std::getenv("RUSH_QOL_QA_TRACE"))std::fprintf(stderr,"[QOL_STOMP_HOVER_RELEASE] verified actor=%08x tick=%u\n",actor,tick);
                }else if(!activeHoverExact(actor))hoverTicket={};
            }else if(hoverTicket.phase==3)hoverTicket={}; // no repeated offers
        }
        if(!hoverTicket.phase&&!hoverMaskA&&!hoverMaskR&&freshA&&rawR&&priorR&&!freshR&&
           (keys&0x80u)&&!(keys&0xc02u)&&hoverWitness&&policy.stompAvailable()&&
           activeHoverExact(actor)&&(r16(actor+0x420)&0x100u)){
            hoverTicket={actor,zone,tick,epoch,1};hoverMaskA=hoverMaskR=true;
            if(std::getenv("RUSH_QOL_QA_TRACE"))std::fprintf(stderr,"[QOL_STOMP_HOVER_RELEASE] captured physical chord actor=%08x tick=%u\n",actor,tick);
        }
        if(hoverMaskA)keys&=~1u;if(hoverMaskR)keys&=~0x100u;
    }
    void publish(uint32_t actor,uint32_t zone,bool gameplay,bool paused,bool superActive,unsigned keys,
                 bool authoritativeSuperStomp=false){
        superStompPermit=authoritativeSuperStomp;
        if(!prefs.any()){pending={};spinArm={};rebound={};stompFx.reset();return;}
        const bool live=liveActor(actor);
        const uint32_t tick=r32(ClockGlobal);const unsigned lives=r8(0x022c45a4u);
        if(!live||!ownerLive||actor!=owner||zone!=stage||lives<prevLife||tick<clock){if(++epoch==0)++epoch;hoverWitness=false;emptyDashUsed=false;spinArm={};rebound={};clearHoverInput();stompFx.reset();}
        owner=actor;stage=zone;clock=tick;prevLife=lives;ownerLive=live;superNow=superActive;
        eligibleScene=gameplay&&!paused;
        if(!eligibleScene)stompFx.reset();
        if(prefs.extendedStompRebound){if(live)updateReboundWatch(actor,tick);else rebound={};}
        if(spinArm.actor&&!spinArmValid())spinArm={};
        Sample s{};s.ownerEpoch=live?epoch:0;s.frame=tick;s.zoneAct=uint16_t(zone);
        const bool freshStomp=(keys&0x81u)==0x81u&&!aChord.held;
        s.mode=uint8_t(r32(ModeGlobal));s.rawPressed=encore_enhanced_moves::faceLevels(keys,aChord.update(keys));
        s.live=live;s.gameplay=gameplay;s.paused=paused;s.superActive=superActive;
        if(live){
            const auto fl=r32(actor+0x58),st=r32(actor+0x32c),cb=r32(actor+0x68);
            s.airborne=(fl&0x10u)!=0;s.confirmedGroundContact=(fl&1u)&&!(fl&0x10u);
            if(gameplay&&!paused&&!superActive&&ground(actor))emptyDashUsed=false;
            s.ordinaryAir=actionAir(actor);s.nativeTrick=(st&2u)!=0;s.nativeHover=cb==NativeHover;
            if(!gameplay||paused||superActive||ground(actor)) {
                // Pausing must not grant a hover witness. Keep it only
                // during paused same-lifetime active hover/verified release.
                if(!paused||!gameplay||superActive||ground(actor))hoverWitness=false;
            }else if(s.nativeHover&&r8(actor+0x324)==1&&
                     r32(NativeHover)==0xe92d4010u&&(fl&0x11u)==0x10u)
                hoverWitness=true;
            else if(cb!=InAir||r16(actor+0x328)!=2u)
                hoverWitness=false;
            s.nativeBoostAir=extendedBoostContext(actor);
            s.nativeStompAir=!superActive&&extendedStompContext(actor);
            // Ordinary transformed spin only: never redirect stock Super
            // callbacks through route7 until visual/native transition proven.
            s.nativeSuperStomp=superActive&&prefs.extendedStompSuper&&superStompPermit&&stompReady(actor);
            s.nativeHomingAir=extendedHomingContext(actor);
            s.nativeTrickHoming=s.nativeHomingAir&&s.nativeTrick&&prefs.afterLaunch&&launchedAir(actor);
            s.nativeBusy=!s.ordinaryAir&&!s.nativeBoostAir&&!s.nativeStompAir&&!s.nativeHomingAir&&!ground(actor);
            s.nativeClaims=encore_enhanced_moves::faceClaims(keys,s.nativeBoostAir);
            if(spinArm.actor||(st&0x80u))s.nativeClaims=encore_enhanced_moves::All;
            s.stompHookReady=stompReady(actor)||s.nativeStompAir;s.boostHookReady=boostReady(actor);
            if(prefs.homing!=HomingMode::Original&&(s.ordinaryAir||s.nativeHomingAir)&&(s.rawPressed&encore_enhanced_moves::bit(Action::Homing))){
                s.homingTargetToken=target(actor);s.homingHookReady=s.homingTargetToken!=0;
            }
        }
        // Deferred action is the previously captured physical chord token,
        // never an invented guest A/R. Offer once after actual native release.
        const bool offerHover=hoverTicketCurrent(actor,2)&&s.nativeStompAir&&s.airborne&&
            !s.nativeHover&&!s.nativeTrick&&!spinArm.actor&&!(keys&0xd03u);
        if(offerHover){s.rawPressed|=encore_enhanced_moves::bit(Action::Stomp);
            s.nativeClaims&=~encore_enhanced_moves::bit(Action::Stomp);hoverTicket.phase=3;}
        encore_enhanced_moves::Options p{prefs.stomp,prefs.airBoost,prefs.homing!=HomingMode::Original};
        pending=policy.tick(p,s);
        if(offerHover&&(!pending||pending.action!=Action::Stomp))hoverTicket={};
        if(freshStomp&&prefs.stomp&&live)stompDiagnostic(actor,"publish",keys,&s);
        if(live&&std::getenv("RUSH_QOL_QA_TRACE"))
            std::fprintf(stderr,"[QOL_STATE] tick=%u actor=%08x cb=%08x action=%u flags=%08x status=%08x x=%d y=%d vx=%d vy=%d gauge=%d charge=%d ordinary=%d ground=%d target=%08x\n",
                tick,actor,r32(actor+0x68),unsigned(r16(actor+0x328)),r32(actor+0x58),r32(actor+0x32c),
                int32_t(r32(actor+0x10)),int32_t(r32(actor+0x14)),int(s16(actor+0x2e)),int(s16(actor+0x30)),
                int(s16(actor+0x350)),int(policy.airBoostCharged()),int(s.ordinaryAir),int(s.confirmedGroundContact),r32(actor+0x3dc));
        if(pending&&std::getenv("RUSH_QOL_QA_TRACE"))
            std::fprintf(stderr,"[QOL_MOVE] proposed action=%u owner=%08x clock=%u stage=%04x charged=%d\n",unsigned(pending.action),owner,tick,stage,int(policy.airBoostCharged()));
    }
    // Existing runtime redirect 2 is native StartBoost. New routes 5/6
    // select the validated native Homing/AirDash functions; 0 continues stock.
    unsigned dispatch(uint32_t pc,uint32_t* regs){
        // Route7 initializes genuine native jump/spin asynchronously. Apply
        // exactly one downward impulse at the next verified InAir callback.
        // Never forge a rectangle/pose, and never use a stale owner or time.
        if(spinArm.actor&&pc==InAir&&regs&&regs[0]==spinArm.actor){
            const bool ok=spinArmValid()&&stompReady(owner)&&!(r32(owner+0x32c)&0x80u)&&
                          !(r16(owner+0x420)&0xd02u)&&
                          (!spinArm.preserveContact100||(r16(owner+0x2d6)&0x100u));
            if(!ok&&std::getenv("RUSH_QOL_QA_STOMP_DIAG")&&liveActor(owner))stompDiagnostic(owner,"spin-denied",r16(owner+0x420));
            spinArm={};
            if(!ok)return 0;
            const int terminal=s16(owner+0x42),speed=s16(owner+0x368);
            if(terminal<0x600||terminal>0x1000||speed<0x400||speed>0x1000)return 0;
            w16(owner+0x2e,0);w16(owner+0x30,std::min(terminal,speed));
            noteStompFx(); // only completed stock route7 spin + actual impulse
            if(std::getenv("RUSH_QOL_QA_TRACE"))
                std::fprintf(stderr,"[QOL_STOMP_REENTRY] impulse owner=%08x clock=%u pose=%u rectflags=%04x\n",owner,r32(ClockGlobal),unsigned(r16(owner+0x328)),unsigned(r16(owner+0x2d6)));
            return 0; // resume native InAir
        }
        if(!pending||!regs||regs[0]!=owner)return 0;
        const auto action=pending.action;
        if((action==Action::AirBoost&&pc!=UpdateBoost)||(action!=Action::AirBoost&&pc!=InAir))return 0;
        if(!nowEligible(owner,action)){
            if(action==Action::Stomp&&std::getenv("RUSH_QOL_QA_STOMP_DIAG")&&liveActor(owner))stompDiagnostic(owner,"hook-denied",r16(owner+0x420));
            return finish(false,0);
        }
        const unsigned pressed=r16(owner+0x422),held=r16(owner+0x420);
        if(action==Action::AirBoost){
            if(!encore_enhanced_moves::airBoostInput(held,pressed,!actionAir(owner))||!boostReady(owner))return finish(false,0);
            if(!actionAir(owner)) {
                if(!extendedBoostContext(owner))
                    return finish(false,0);
                if(std::getenv("RUSH_QOL_QA_TRACE"))
                    std::fprintf(stderr,"[QOL_BOOST_CONTEXT] owner=%08x clock=%u trick=%d postHover=%d action=%u status=%08x gauge=%d timer=%d charge=%d\n",
                        owner,r32(ClockGlobal),int((r32(owner+0x32c)&2u)!=0),int(hoverWitness),
                        unsigned(r16(owner+0x328)),r32(owner+0x32c),int(s16(owner+0x350)),
                        int(s16(owner+0x3b6)),int(policy.airBoostCharged()));
            }
            // This routine itself creates audio/aura and spends native gauge;
            // never replenish, write tension or use Super invincibility.
            return finish(true,2);
        }
        if(action==Action::Stomp){
            // Actual fresh guest A+Down OR exact privately captured physical
            // active-hover chord after native release. No fabricated guest A/R.
            const bool deferredHover=hoverTicketCurrent(owner,3)&&extendedStompContext(owner)&&
                r16(owner+0x328)==2u&&!((held|pressed)&0xd03u);
            if((!encore_enhanced_moves::stompInput(held,pressed)&&!deferredHover)||
               (r32(owner+0x32c)&0x80u))return finish(false,0);
            if(!stompReady(owner)) {
                // A deliberate fresh Down+A in the narrowly verified native
                // context re-enters stock jump. Charge consumed at exact
                // redirect, then next native spin callback completes Stomp.
                if(superNow||!extendedStompContext(owner)||((held|pressed)&0xd02u)||spinArm.actor)
                    return finish(false,0);
                const bool preservingRebound=reboundReady(owner);
                const unsigned route=finish(true,7);
                if(route){spinArm={owner,stage,r32(ClockGlobal),epoch,preservingRebound};rebound={};if(deferredHover)hoverTicket={};}
                return route;
            }
            const int terminal=s16(owner+0x42),speed=s16(owner+0x368);
            if(terminal<0x600||terminal>0x1000||speed<0x400||speed>0x1000)return finish(false,0);
            // One downward impulse through ordinary native InAir. Preserve
            // native landing, hitboxes, damage and gravity. No false pose or
            // screen-shake claim; those require an independently proven action.
            if(std::getenv("RUSH_QOL_QA_TRACE"))
                std::fprintf(stderr,"[QOL_STOMP_SPIN] owner=%08x clock=%u pose=%u rectflags=%04x rect20=%08x rect24=%08x charge=%d\n",
                    owner,r32(ClockGlobal),unsigned(r16(owner+0x328)),unsigned(r16(owner+0x2d6)),r32(owner+0x2ec),r32(owner+0x2f0),int(policy.stompAvailable()));
            w16(owner+0x2e,0);w16(owner+0x30,std::min(terminal,speed));
            return finish(true,0);
        }
        if(!encore_enhanced_moves::homingInput(held,pressed)||(r32(owner+0x32c)&0x80u))return finish(false,0);
        if(!actionAir(owner)&&!extendedHomingContext(owner))
            return finish(false,0);
        // Recompute verified target at the actual native hook. No stale
        // ticket can point at a destroyed or newly recycled actor.
        const uint64_t current=target(owner);
        if(!current||current!=pending.targetToken)return finish(false,0);
        if(current==AirDashToken){
            const auto route=finish(true,6);
            if(route==6)emptyDashUsed=true;
            return route;
        }
        const uint32_t chosen=uint32_t(current);
        if(!actionAir(owner)&&std::getenv("RUSH_QOL_QA_TRACE"))
            std::fprintf(stderr,"[QOL_HOMING_CONTEXT] owner=%08x clock=%u postHover=1 action=%u target=%08x\n",
                         owner,r32(ClockGlobal),unsigned(r16(owner+0x328)),chosen);
        if(prefs.homing==HomingMode::Enhanced&&r32(owner+0x3dc)!=chosen)
            bus_device_write32(9,owner+0x3dc,chosen);
        // Native homing action checks angle/distance again and owns the
        // target pointer through its original homing state and cleanup.
        return finish(true,5);
    }
};
}
