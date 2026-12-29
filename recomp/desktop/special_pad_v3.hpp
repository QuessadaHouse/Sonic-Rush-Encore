#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cmath>
namespace desktop {
struct TrickState {
    bool active=false;
    unsigned pattern=0, step=0, count=0, elapsed=0, deadline=0;
    struct Point {int x=0,y=0;};
    std::array<Point,8> points{};
};
struct SpecialTarget { int x=0,y=0; std::int32_t z=0; std::uint32_t object=0; };
struct SpecialView {bool valid=false,nativeTrick=false;int cx=128,cy=45,angle=0;std::uint32_t player=0,action=0;TrickState trick; std::array<SpecialTarget,32> targets{}; unsigned targetCount=0; int playerScreenX=128,playerScreenY=140;};
// Exact local USA overlay1. Independent read-only state; never writes guest progress.
inline bool guestPointer(std::uint32_t p,std::uint32_t size){return p>=0x02000000u&&p<=0x02400000u-size&&!(p&3u);}
// NNS world-to-touch projection used by original hit-test (020254d4).
// Read the same view/projection matrices and viewport, never write guest state.
template<class Read> bool specialProject(Read read,std::uint32_t pos,int& x,int& y){
    if(!guestPointer(pos,12))return false;
    std::array<double,3> v{},p{};
    for(unsigned i=0;i<3;++i){v[i]=int32_t(read(pos+4*i))/4096.0;if(std::abs(v[i])>8192)return false;}
    for(unsigned j=0;j<3;++j){
        p[j]=int32_t(read(0x02084d84u+36+4*j))/4096.0;
        for(unsigned i=0;i<3;++i)p[j]+=v[i]*(int32_t(read(0x02084d84u+4*(3*i+j)))/4096.0);
    }
    std::array<double,4> q{};
    for(unsigned j=0;j<4;++j){
        q[j]=int32_t(read(0x02084d40u+48+4*j))/4096.0;
        for(unsigned i=0;i<3;++i)q[j]+=p[i]*(int32_t(read(0x02084d40u+4*(4*i+j)))/4096.0);
        if(!std::isfinite(q[j])||std::abs(q[j])>1e7)return false;
    }
    if(q[3]<=0.001)return false;
    const double nx=(1.0+q[0]/q[3])*0.5,ny=(1.0+q[1]/q[3])*0.5;
    if(nx<0||nx>1||ny<0||ny>1)return false;
    const auto vp=read(0x02084dd8u);int x1=vp&255,y1=(vp>>8)&255,x2=(vp>>16)&255,y2=vp>>24;
    if(x2<=x1||y2<=y1||y2>191)return false;
    x=x1+int(std::lround((x2-x1)*nx));y=191-y1-int(std::lround((y2-y1)*ny));
    return x>=1&&x<=254&&y>=1&&y<=190;
}
template<class Read> SpecialView specialView(Read read,bool targetSearch=false){
    SpecialView out{};
    const auto work=read(0x0231f5c0u);if(!guestPointer(work,0x20))return out;
    out.player=read(work+0x18);if(!guestPointer(out.player,0x230))return out;
    out.cx=int32_t(read(0x0231eeb4u))>>12;out.cy=int32_t(read(0x0231eeb8u))>>12;
    if(out.cx<0||out.cx>255||out.cy<0||out.cy>191)return out;
    out.valid=true;
    // player action callback 023115A4 is the native timed balloon validator.
    out.action=read(out.player+0x22c);
    out.angle=int16_t(read(out.player+0x14)>>16);
    if(targetSearch&&(out.action==0x02311bccu||out.action==0x0231184cu)){
        specialProject(read,out.player+0x20,out.playerScreenX,out.playerScreenY);
        const auto lp=read(work+0x1c);const auto list=guestPointer(lp,4)?read(lp):0u;
        if(guestPointer(list,0xf8))for(unsigned object=read(list+0xec),n=0;
          guestPointer(object,0xe0)&&object!=list+0xf4&&n<256&&out.targetCount<out.targets.size();object=read(object+0xdc),++n){
            const auto flags=read(object+0x60)&0xffffu,shape=read(object+0xc4);
            if(flags&0x109u||!guestPointer(shape,12))continue;
            const int32_t wx=read(object+0x20),wy=read(object+0x24),wz=read(object+0x28);
            if(wx< -0x1e000||wx>0x1e000||wy< -0x19000||wz< -0x82000||wz> -0xa000)continue;
            int x=0,y=0;if(!specialProject(read,object+0x20,x,y))continue;
            const auto ox=int32_t(read(shape)),oy=int32_t(read(shape+4)),radius=int32_t(read(shape+8));
            if(radius<4096||radius>128*4096||std::abs(int64_t(ox))>128*4096||std::abs(int64_t(oy))>128*4096)continue;
            x+=int(std::lround(ox/4096.0));y+=int(std::lround(oy/4096.0));if(x<1||x>254||y<1||y>190)continue;
            out.targets[out.targetCount++]={x,y,wz,object};
        }
    }
    if(out.action!=0x023115a4u)return out;out.nativeTrick=true;
    const auto res=read(0x0231f5c4u);if(!guestPointer(res,0x30))return out;
    const auto data=read(res+0x2c);if(!guestPointer(data,16))return out;
    if(read(data)!=0x20445353u||read(data+4)!=0x20202020u)return out;
    const auto offset=read(data+8),count=read(data+12);
    if((offset!=16u&&offset!=data+16u)||count!=26u||!guestPointer(data,16u+40u*count))return out;
    const auto state=read(0x0231f6a0u);if(!guestPointer(state,0x114)||read(state+0x10c)!=data+16u||read(state+0x110)!=count)return out;
    const auto packed=read(out.player+0x14c),idx=read(out.player+0x150)&0xffffu;
    const unsigned progress=packed&0xffffu,elapsed=packed>>16;
    if(idx>=count)return out;
    const auto p=data+16u+40u*idx;const auto timing=read(p+32),limit=timing&0xffffu,n=timing>>16;
    if(n<3||n>8||(limit!=60&&limit!=120&&limit!=180&&limit!=78&&limit!=156&&limit!=234)||progress>=n||elapsed>limit)return out;
    TrickState t;t.active=true;t.pattern=idx;t.step=progress;t.count=n;t.elapsed=elapsed;t.deadline=limit;
    for(unsigned i=0;i<n;i++){const auto z=read(p+4u*i);const int x=z&0xffffu,y=z>>16;if(x<1||x>254||y<1||y>190)return out;t.points[i]={x,y};}
    out.trick=t;return out;
}
// Intro A is one native center-touch contact, followed by release.
// Track the raw A edge across scenes so it cannot become an attack when
// SpecialStagePlay starts. Native pointer input always has priority.
class SpecialIntroTap {
    static constexpr unsigned touchBit=1u<<28;
    bool initialized_=false,wasIntro_=false,previousA_=false,blockA_=false,sent_=false;
    int remaining_=0;
public:
    void reset(){initialized_=false;wasIntro_=previousA_=blockA_=sent_=false;remaining_=0;}
    unsigned poll(unsigned keys,bool intro,bool pointerOwns){
        const bool a=bool(keys&1u);
        if(!initialized_){initialized_=true;previousA_=a;}
        const bool rising=a&&!previousA_;previousA_=a;
        if(!intro){
            if(wasIntro_&&a)blockA_=true;
            wasIntro_=false;remaining_=0;sent_=false;
            if(blockA_){if(!a)blockA_=false;return keys&~1u;}
            return keys;
        }
        wasIntro_=true;blockA_=a;
        if(pointerOwns||(keys&touchBit)){
            remaining_=0;const bool release=sent_;sent_=false;
            return release?(keys&4095u&~1u):(keys&~1u);
        }
        if(rising)remaining_=3; // same native tap length as quick mouse press
        if(remaining_>0){--remaining_;sent_=true;return (keys&4095u&~1u)|touchBit|(128u<<12)|(96u<<20);}
        sent_=false;
        return keys&~1u;
    }
};
class SpecialPadV2 {
    static constexpr unsigned touchBit=1u<<28, qteFaceMask=1u|2u|1024u|2048u, faceMask=qteFaceMask|256u|512u;
    bool controller_=false, down_=false, qte_=false;
    int pointerCooldown_=0;unsigned previousFace_=0,qtePending_=0,qtePattern_=~0u;double steering_=0;bool attackPending_=false,attackTap_=false;int attackSide_=0;std::uint32_t previousAction_=0;
    static unsigned point(unsigned keys,int x,int y){return(keys&4095u)|touchBit|(unsigned(std::clamp(x,1,254))<<12)|(unsigned(std::clamp(y,1,190))<<20);}
public:
    void reset(){controller_=down_=qte_=attackPending_=attackTap_=false;pointerCooldown_=0;previousFace_=previousAction_=qtePending_=0;qtePattern_=~0u;steering_=0;attackSide_=0;}
    bool attackPending()const{return attackPending_;}
    bool pointerActive()const{return pointerCooldown_>0;}
    static double axis(int raw,int deadzone){raw=std::clamp(raw,-32767,32767);deadzone=std::clamp(deadzone,0,32766);const int mag=std::abs(raw);return mag<=deadzone?0.0:(raw<0?-1.0:1.0)*double(mag-deadzone)/double(32767-deadzone);}
    // Four face buttons: nearest cardinal direction from native screen center.
    // Central targets use A. Keep every original target and its ordered slot,
    // including consecutive targets assigned to the same physical button.
    static unsigned button(TrickState::Point pt){
        const int dx=pt.x-128,dy=pt.y-96;
        if(std::abs(dx)<=20&&std::abs(dy)<=24)return 1u;
        if(std::abs(dx)>std::abs(dy))return dx<0?1024u:2u;
        return dy<0?2048u:1u;
    }
    static char label(unsigned b){return b==1?'A':b==2?'B':b==1024?'X':'Y';}
    unsigned poll(unsigned keys,int rawX,unsigned digital,int stick,bool pointerOwns,const SpecialView& scene,bool experimentalJump,bool qteEnabled){
        const unsigned face=keys&qteFaceMask,pressed=face&~previousFace_;previousFace_=face;
        const unsigned singlePress=pressed&&!(pressed&(pressed-1))?pressed:0u;
        if(pointerOwns||keys&touchBit){controller_=false;attackPending_=attackTap_=false;qtePending_=0;qtePattern_=~0u;pointerCooldown_=3;const bool wasDown=down_;down_=false;qte_=scene.nativeTrick;return wasDown?(keys&4095u):keys;}
        if(pointerCooldown_>0){--pointerCooldown_;return keys;}
        if(!scene.valid){controller_=down_=qte_=false;attackPending_=attackTap_=false;qtePending_=0;qtePattern_=~0u;return keys;}
        if(scene.nativeTrick&&(!scene.trick.active||!qteEnabled)){controller_=false;attackPending_=attackTap_=false;qtePending_=0;qtePattern_=~0u;const bool release=down_;down_=false;qte_=true;return release?(keys&4095u):keys;}
        if(scene.trick.active&&qteEnabled){
            const auto& t=scene.trick;
            if(!qte_||qtePattern_!=t.pattern){
                qte_=true;qtePattern_=t.pattern;controller_=false;attackPending_=attackTap_=false;qtePending_=0;
                const bool wasDown=down_;down_=false;
                if(wasDown){qtePending_=singlePress;return keys&4095u&~faceMask;}
            }
            // Native stylus needs a release frame between contacts. Buffer at
            // most one distinct physical edge arriving during that frame, so
            // a fast correct press is not dropped. A held button never repeats.
            if(down_){down_=false;if(!qtePending_)qtePending_=singlePress;return keys&4095u&~faceMask;}
            unsigned next=qtePending_?qtePending_:singlePress;
            qtePending_=(qtePending_&&singlePress)?singlePress:0u;
            if(!next)return keys&4095u&~faceMask;
            // Prefer current target; a mapped future target is still a genuine
            // wrong-order tap subject to the native failure rule.
            for(unsigned i=t.step;i<t.count;i++)if(button(t.points[i])==next){down_=true;return point(keys&~faceMask,t.points[i].x,t.points[i].y);}
            return keys&4095u&~faceMask;
        }
        if(qte_){qte_=down_=controller_=false;attackPending_=attackTap_=false;qtePending_=0;qtePattern_=~0u;return keys&4095u;}
        if(scene.trick.active)return keys; // no steering/launch during native QTE if disabled
        const int dz=stick==1?8192:stick==2?21299:15000;
        double x=axis(rawX,dz);if(digital&48)x=(digital&16?1.0:0.0)-(digital&32?1.0:0.0);
        const bool ground=scene.action==0x02311bccu,air=scene.action==0x0231184cu;
        if(!controller_||scene.action!=previousAction_){steering_=std::clamp(scene.angle/16384.0,-1.0,1.0);}
        previousAction_=scene.action;
        if(attackTap_){attackTap_=false;down_=false;return keys&4095u&~1u;} // release native tap
        if(experimentalJump&&(pressed&1)&&(ground||air)){
            attackSide_=x<-.20?-1:x>.20?1:0;
            if(scene.targetCount){attackPending_=true;controller_=true;if(down_){down_=false;return keys&4095u&~1u;}}
        }
        if(attackPending_){
            attackPending_=false;int best=-1;double bestScore=1e9;
            if(ground||air)for(unsigned i=0;i<scene.targetCount;++i){
                const auto &t=scene.targets[i];const int dx=t.x-scene.playerScreenX,dy=t.y-scene.playerScreenY;
                if(attackSide_&&dx*attackSide_<-6)continue;
                const double score=double(dx*dx+dy*dy)+double(-t.z)/4096.0*8;
                if(score<bestScore){bestScore=score;best=int(i);}
            }
            if(best>=0){const auto &t=scene.targets[best];down_=attackTap_=true;return point(keys&~1u,t.x,t.y);}
        }
        if(x!=0)controller_=true;if(!controller_)return keys;
        // Incremental, proportional steering. Neutral maintains lane; no jump to center.
        // Keep the low-input response of V5. Add a smooth 24% increase only
        // near full deflection: normal center->rim ~21 frames (was 25).
        // Existing stick/deadzone levels and D-pad behavior are preserved.
        const double rate=stick==1?0.052:stick==2?0.032:0.040;
        const double gain=1.0+0.24*x*x;
        if(ground||air)steering_=std::clamp(steering_+x*rate*gain,-1.0,1.0);
        const double angle=steering_*1.57079632679489661923;
        down_=true;
        // Holding toward the wall after reaching its angular endpoint emulates
        // dragging upward past the rim. Native code triggers launch only when ready.
        if(ground&&std::abs(steering_)>=.999&&std::abs(x)>.20&&x*steering_>0)
            return point(keys&~1u,scene.cx+(steering_>0?96:-96),std::max(1,scene.cy-10));
        return point(keys&~1u,scene.cx+int(std::lround(90*std::sin(angle))),scene.cy+std::max(3,int(std::lround(90*std::cos(angle)))));
    }
};
}



