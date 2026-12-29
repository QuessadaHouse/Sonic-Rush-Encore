#pragma once
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cmath>

namespace rush_context {
struct Rect {
    int l=0,t=0,r=0,b=0;
    int w() const { return r-l; }
    int h() const { return b-t; }
    bool valid() const { return r>l && b>t; }
    bool contains(int x,int y) const { return x>=l && x<r && y>=t && y<b; }
    bool contains(Rect q) const { return q.valid() && q.l>=l && q.r<=r && q.t>=t && q.b<=b; }
};
inline Rect join(Rect a,Rect b) {
    if(!a.valid()) return b;
    if(!b.valid()) return a;
    return {std::min(a.l,b.l),std::min(a.t,b.t),std::max(a.r,b.r),std::max(a.b,b.b)};
}
inline Rect clip(Rect a,Rect b) { return {std::max(a.l,b.l),std::max(a.t,b.t),std::min(a.r,b.r),std::min(a.b,b.b)}; }
inline Rect inflate(Rect a,int p) { return {a.l-p,a.t-p,a.r+p,a.b+p}; }
inline int columns(int baseW,int baseH,int h) {return std::clamp((baseW*h+baseH/2)/baseH,256,896);}
inline int fitRows(Rect need,int baseW,int baseH,int limit=384) {
    if(!need.valid()) return baseH;
    for(int h=baseH;h<=limit;++h) {
        // Never trade aspect ratio for a taller view on ultrawide displays.
        if((baseW*h+baseH/2)/baseH>896) break;
        if(h>=need.h() && columns(baseW,baseH,h)>=need.w())return h;
    }
    return 0;
}
// Families selected from the local US ROM inventory; no placement coordinates
// or hidden trigger data enter the camera. Only real native submissions count.
inline bool danger(unsigned type) { return type==0x92; }
// Rocket/Cannon are large native transport landmarks; the actual DS can
// show their centers slightly farther laterally across the vertical gap.
inline int lookaheadX(unsigned type) { return danger(type)?112:(type==0x93 || type==0x95)?144:96; }
inline bool navigation(unsigned type) {
    switch(type) {
    case 0x55: case 0x56: case 0x57: case 0x58: case 0x67:
    case 0x78: case 0x79: case 0x7a: case 0x82: case 0x85:
    case 0x90: case 0x91: case 0x93: case 0x95: case 0x96:
    case 0xa7: case 0xa8: case 0xae: case 0xb3: case 0xb4:
    case 0xbb: case 0xbc: case 0xbd: return true;
    default:return false;
    }
}
inline bool ride(unsigned type) {
    // Attached player owner, not merely an authored spawn near the route.
    return navigation(type) || type==0x8a || type==0x8b;
}
struct Cue { int engine=0,x=0,y=0,w=0,h=0;uint16_t type=0,a=0,b=0,c=0; };
inline bool nativeMatch(Cue cue,uint16_t a,uint16_t b,uint16_t c) {
    if((a&0x300)==0x200)return false;
    const uint16_t bmask=(a&0x100)?0xc1ff:0xffff;
    return a==uint16_t((cue.a&0xff00)|(cue.y&255)) &&
           (b&bmask)==(uint16_t((cue.b&0xfe00)|(cue.x&511))&bmask) && c==cue.c;
}
struct Selection {
    Rect needed{};
    int rows=0;
    bool active=false;
    // A candidate that does not fit the supported aperture must not eject
    // the player nor introduce a synthetic trajectory or an extra screen.
    bool add(Rect cue,Rect world,int w,int h,int limit=384) {
        cue=clip(cue,world); if(!cue.valid())return false;
        const auto combined=join(needed,cue);
        const int fit=fitRows(combined,w,h,limit);
        if(!fit)return false;
        needed=combined;rows=fit;active=true;return true;
    }
};
inline int toward(int x,int target,int step) {return x+std::clamp(target-x,-step,step);}
inline int coverOrigin(int preferred,int span,int extent,int l,int r) {
    const int low=std::max(0,r-span),high=std::min(l,std::max(0,extent-span));
    return low<=high?std::clamp(preferred,low,high):std::clamp(preferred,0,std::max(0,extent-span));
}
struct Camera {
    int extra=0,offX=0,offY=0,lastW=0,lastH=0,stage=-1;
    unsigned tick=0;
    void reset() {extra=offX=offY=lastW=lastH=0;stage=-1;tick=0;}
    void apply(int key,unsigned now,bool allowed,bool frozen,Selection sel,
               int px,int py,int extentX,int extentY,int& width,int& height,int& left,int& top) {
        if(!allowed) {reset();return;}
        if(key!=stage || now<tick || now>tick+4 || lastW!=width || lastH!=height) {
            reset();stage=key;
        }
        const bool advance=now!=tick || !lastW;
        const int baseW=width,baseH=height;
        lastW=baseW;lastH=baseH;tick=now;
        const auto normal=Rect{left,top,left+baseW,top+baseH};
        if(!sel.active || normal.contains(sel.needed)) sel.active=false;
        const int targetExtra=sel.active?std::max(0,sel.rows-baseH):0;
        if(!frozen && advance) extra=toward(extra,targetExtra,sel.active?24:8);
        height=baseH+extra;width=columns(baseW,baseH,height);
        // Keep the ordinary frame's center fixed when changing magnification.
        const int midL=left-(width-baseW)/2,midT=top-(height-baseH)/2;
        int wantX=0,wantY=0;
        if(sel.active) {
            wantX=coverOrigin(midL,width,extentX,sel.needed.l,sel.needed.r)-midL;
            wantY=coverOrigin(midT,height,extentY,sel.needed.t,sel.needed.b)-midT;
            // While easing into a larger aperture, at least lean toward the
            // actual native cue; coverOrigin falls back if full fit is pending.
            if(sel.needed.w()>width)wantX=(sel.needed.l+sel.needed.r-width)/2-midL;
            if(sel.needed.h()>height)wantY=(sel.needed.t+sel.needed.b-height)/2-midT;
        }
        if(!frozen && advance) {
            offX=toward(offX,wantX,sel.active?24:8);
            offY=toward(offY,wantY,sel.active?24:8);
        }
        if(!extra && !offX && !offY) {width=baseW;height=baseH;return;}
        // Never lose the player during camera transitions / bound clamping.
        left=coverOrigin(midL+offX,width,extentX,std::max(0,px-32),std::min(extentX,px+33));
        top=coverOrigin(midT+offY,height,extentY,std::max(0,py-32),std::min(extentY,py+33));
    }
};
// A distinct controller for the Mirage table: native upper-screen hazards
// arrive in bursts, but the original DS kept both screens stable throughout.
// The latched view follows the real submitted deck, not individual actors.
struct CartCamera {
    bool latched=false;
    int stage=-1,lastW=0,lastH=0,grace=0;
    unsigned tick=0;
    float extra=0,offX=0,offY=0,vH=0,vX=0,vY=0;
    void reset() {latched=false;stage=-1;lastW=lastH=grace=0;tick=0;extra=offX=offY=vH=vX=vY=0;}
    static int limitRows(int w,int h,int cap) {
        int n=h;while(n<cap && (w*(n+1)+h/2)/h<=896)++n;return n;
    }
    static void ease(float& p,float& v,float t,float maxV,float a) {
        const float d=t-p;
        if(std::abs(d)<0.5f && std::abs(v)<0.5f){p=t;v=0;return;}
        const float want=std::clamp(d*0.18f,-maxV,maxV);
        v+=std::clamp(want-v,-a,a);
        if((d>0 && v>d)||(d<0 && v<d)){p=t;v=0;}else p+=v;
    }
    bool apply(int key,unsigned now,bool allowed,bool frozen,bool attached,bool nearby,
               bool cue,Rect player,Rect deck,Rect upper,int extentX,int extentY,int cap,
               int& width,int& height,int& left,int& top) {
        if(!allowed){reset();return false;}
        if(key!=stage || now<tick || now>tick+4){reset();stage=key;}
        const bool advance=now!=tick || !lastW;
        const int baseW=width,baseH=height,baseL=left,baseT=top;
        if(lastW!=baseW || lastH!=baseH) extra=offX=offY=vH=vX=vY=0;
        lastW=baseW;lastH=baseH;tick=now;
        if(!frozen && advance) {
            if(attached && cue)latched=true;
            if(attached || (latched&&nearby))grace=24;
            else if(grace>0)--grace;
            if(!attached && !nearby && !grace)latched=false;
        }
        const bool deckRelevant=(attached || (latched&&nearby))&&deck.valid();
        Rect essential=deckRelevant?join(player,deck):player;
        const Rect world{0,0,extentX,extentY};essential=clip(essential,world);upper=clip(upper,world);
        const int maxRows=limitRows(baseW,baseH,cap);
        int minimum=fitRows(essential,baseW,baseH,maxRows);
        // Sonic always wins even if an exceptional jump is taller than the
        // complete deck plus the maximum aspect-safe aperture.
        if(!minimum){essential=clip(player,world);minimum=fitRows(essential,baseW,baseH,maxRows);}
        const int target=latched?maxRows:std::max(baseH,minimum);
        if(!frozen&&advance)ease(extra,vH,float(target-baseH),6.f,1.25f);
        extra=std::clamp(extra,float(std::max(0,minimum-baseH)),float(maxRows-baseH));
        height=baseH+int(extra+0.5f);width=columns(baseW,baseH,height);
        const int midL=baseL-(width-baseW)/2,midT=baseT-(height-baseH)/2;
        const Rect wanted=latched&&upper.valid()?join(essential,upper):essential;
        // First fit the real player+deck; reveal as much of the actual upper
        // LCD as fits, preferentially above deck. Never pan beyond the stage.
        int goalL=midL,goalT=midT;
        if(wanted.w()<=width)goalL=coverOrigin(midL,width,extentX,wanted.l,wanted.r);
        else if(latched && upper.valid())goalL=upper.l<essential.l?essential.r-width:essential.l;
        if(wanted.h()<=height)goalT=coverOrigin(midT,height,extentY,wanted.t,wanted.b);
        else if(latched && upper.valid())goalT=upper.t<essential.t?essential.b-height:essential.t;
        goalL=coverOrigin(goalL,width,extentX,essential.l,essential.r);
        goalT=coverOrigin(goalT,height,extentY,essential.t,essential.b);
        if(!frozen&&advance){ease(offX,vX,float(goalL-baseL),7.f,1.5f);ease(offY,vY,float(goalT-baseT),8.f,1.5f);}
        // A hard safety clamp is the only exception to the smooth rates, so
        // the complete deck and projected player cannot slip below the image.
        const int proposedL=baseL+int(std::round(offX)),proposedT=baseT+int(std::round(offY));
        left=coverOrigin(proposedL,width,extentX,essential.l,essential.r);
        top=coverOrigin(proposedT,height,extentY,essential.t,essential.b);
        if(left!=proposedL){offX=float(left-baseL);vX=0;}
        if(top!=proposedT){offY=float(top-baseT);vY=0;}
        if(!latched && !deckRelevant && !extra && std::abs(offX)<0.5f && std::abs(offY)<0.5f) {
            width=baseW;height=baseH;left=baseL;top=baseT;return false;
        }
        return latched || width!=baseW || height!=baseH || left!=baseL || top!=baseT;
    }
};

// Dedicated screen framing for fast Dead Line transport animations.
// Do not choose the opposite physical LCD unconditionally: on Act 1 it
// is often below the character while the on-screen ride travels upward.
struct RideCamera {
    bool latched=false;
    int stage=-1,lastW=0,lastH=0,grace=0,lastX=0,lastY=0,downTicks=0,upTicks=0;
    unsigned tick=0;
    float extra=0,anchorX=.5f,anchorY=.72f,smoothX=0,smoothY=0;
    bool descending=false;
    void reset(){*this=RideCamera{};}
    static float step(float v,float t,float n){return v+std::clamp(t-v,-n,n);}
    bool apply(int key,unsigned now,bool allowed,bool frozen,bool attached,bool nearby,
               Rect player,Rect deck,int extentX,int extentY,int cap,
               int& width,int& height,int& left,int& top) {
        if(!allowed){reset();return false;}
        if(key!=stage || now<tick || now>tick+4){reset();stage=key;}
        const int baseW=width,baseH=height,baseL=left,baseT=top;
        const int mx=(player.l+player.r)/2,my=(player.t+player.b)/2;
        const bool fresh=!lastW,advance=fresh||now!=tick;
        if(fresh){lastX=mx;lastY=my;}
        const bool engaged=attached||nearby;
        if(!frozen && advance) {
            if(engaged){latched=true;grace=attached?60:std::max(grace,18);}
            else if(grace>0)--grace;
            if(!engaged && !grace) latched=false;
            if(attached) {
                smoothX=.75f*smoothX+.25f*float(std::clamp(mx-lastX,-24,24));
                smoothY=.75f*smoothY+.25f*float(std::clamp(my-lastY,-24,24));
                downTicks=smoothY>3.f?downTicks+1:0;
                upTicks=smoothY<-2.f?upTicks+1:0;
                if(downTicks>=12) descending=true;
                if(upTicks>=5) descending=false;
                anchorX=step(anchorX,.5f-std::clamp(smoothX*.012f,-.15f,.15f),.018f);
                anchorY=step(anchorY,descending?.38f:.72f,.018f);
            } else if(!latched) {
                anchorX=step(anchorX,.5f,.018f);anchorY=step(anchorY,.72f,.018f);
                smoothX=smoothY=0;downTicks=upTicks=0;descending=false;
            }
            lastX=mx;lastY=my;
        }
        lastW=baseW;lastH=baseH;tick=now;
        const int maxRows=CartCamera::limitRows(baseW,baseH,cap);
        const float maxExtra=float(std::max(0,maxRows-baseH));
        if(!frozen&&advance)extra=step(extra,latched?maxExtra:0.f,latched?16.f:4.f);
        const Rect world{0,0,extentX,extentY};
        Rect need=clip(attached&&deck.valid()?join(player,deck):player,world);
        int minimum=fitRows(need,baseW,baseH,maxRows);
        if(!minimum){need=clip(player,world);minimum=fitRows(need,baseW,baseH,maxRows);}
        extra=std::clamp(extra,float(std::max(0,minimum-baseH)),maxExtra);
        if(!latched && extra<.5f)return false;
        height=baseH+int(extra+.5f);width=columns(baseW,baseH,height);
        // Start from the normal viewport and smoothly blend toward a
        // scene-relative visual anchor; do not alter any actor movement.
        const float blend=maxExtra>0?extra/maxExtra:1.f;
        const int midL=baseL-(width-baseW)/2,midT=baseT-(height-baseH)/2;
        const int goalL=int(std::round(float(mx)-anchorX*width));
        const int goalT=int(std::round(float(my)-anchorY*height));
        left=coverOrigin(int(std::round(midL+blend*(goalL-midL))),width,extentX,need.l,need.r);
        top=coverOrigin(int(std::round(midT+blend*(goalT-midT))),height,extentY,need.t,need.b);
        return latched||extra>.5f;
    }
};
}
