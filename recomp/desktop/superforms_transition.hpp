#pragma once
// Explicitly opt-in private transformation effect, no guest-memory writes.
#include <vector>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "superforms_poc.hpp"

namespace encore_super_poc {
class TransformVisual {
    static constexpr unsigned views=8, side=20, stones=14, ticks=36;
    static constexpr size_t gemBytes=stones*views*side*side*4, sparkBytes=64*64;
    std::vector<uint8_t> atlas;
    std::vector<uint32_t> frame;
    bool attempted=false, ready=false, running=false, revealed=false;
    uint32_t actor=0, stage=0, requestClock=0, start=0, serial=0;
    unsigned character=0;
    static uint32_t crc(const uint8_t* p,size_t n){
        uint32_t c=~0u;
        for(size_t i=0;i<n;++i){c^=p[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1)?0xedb88320u:0);}
        return ~c;
    }
    bool prepare(){
        if(attempted) return ready;
        attempted=true;
        if(!std::getenv("RUSH_SUPER_QA_TRANSITION")||!std::getenv("RUSH_SUPER_POC"))return false;
        FILE* f=std::fopen("sr_super_transform.bin","rb");if(!f)return false;
        uint32_t h[6]{};
        bool ok=std::fread(h,4,6,f)==6 && h[0]==0x58545253u && h[1]==2 && h[2]==stones&&h[3]==views&&h[4]==side&&h[5]==0x21c62fbau;
        if(ok){
            atlas.resize(gemBytes+sparkBytes);
            ok=std::fread(atlas.data(),1,atlas.size(),f)==atlas.size()&&std::fgetc(f)==EOF&&crc(atlas.data(),atlas.size())==h[5];
        }
        std::fclose(f);ready=ok;
        if(!ready)atlas.clear();
        return ready;
    }
    static void mix(uint32_t& dst,uint32_t src,unsigned alpha){
        if(alpha==0)return;
        if(alpha>=255){dst=0xff000000u|(src&0xffffffu);return;}
        uint32_t out=0xff000000u;
        for(unsigned shift:{0u,8u,16u}){
            const unsigned a=(src>>shift)&255u,b=(dst>>shift)&255u;
            out|=((a*alpha+b*(255-alpha)+127)/255)<<shift;
        }
        dst=out;
    }
    void dot(int w,int h,int x,int y,uint32_t rgba,unsigned a){
        if(unsigned(x)<unsigned(w)&&unsigned(y)<unsigned(h))mix(frame[y*w+x],rgba,a);
    }
    void gem(int w,int h,int x,int y,unsigned color,unsigned v,int scale,unsigned opacity){
        if(scale<=0||!opacity)return;
        const size_t base=((character*7+color)*views+(v%views))*side*side*4;
        for(int j=0;j<scale;++j)for(int i=0;i<scale;++i){
            const size_t at=base+4*((j*side/scale)*side+i*side/scale);
            uint32_t src=0;std::memcpy(&src,atlas.data()+at,4);
            if(src>>24)dot(w,h,x+i-scale/2,y+j-scale/2,src,((src>>24)*opacity+127)/255);
        }
    }
    void sparkle(int w,int h,int x,int y,int diameter,unsigned opacity,uint32_t tint){
        if(diameter<=0||!opacity)return;
        for(int j=0;j<diameter;++j)for(int i=0;i<diameter;++i){
            const unsigned a=atlas[gemBytes+(j*64/diameter)*64+i*64/diameter];
            dot(w,h,x+i-diameter/2,y+j-diameter/2,tint,(a*opacity+127)/255);
        }
    }
    void flash(int w,int h,int x,int y,int rx,int ry,unsigned opacity,uint32_t tint){
        if(!opacity||rx<=0||ry<=0)return;
        for(int j=-ry;j<=ry;++j)for(int i=-rx;i<=rx;++i){
            const float d=float(i*i)/float(rx*rx)+float(j*j)/float(ry*ry);
            if(d>=1.f)continue;
            // The first presentation of the new model is hidden by a single
            // short white core, with a soft coloured edge (not a full-screen flash).
            const float weight=d<.52f?1.f:(1.f-d)/.48f;
            dot(w,h,x+i,y+j,d<.52f?0xffffffffu:tint,unsigned(opacity*weight));
        }
    }
public:
    void update(const Sample& s,const Edit& edit,uint8_t selected){
        if(s.allowed&&!attempted)prepare();
        if(!ready)return;
        if(running&&(!edit.active||!s.live||!s.allowed||s.actor!=actor||s.stage!=stage||s.clock<requestClock)){
            running=revealed=false;return;
        }
        if(edit.changed&&edit.active&&edit.apply&&s.live&&s.allowed&&!s.paused&&selected<2){
            actor=s.actor;stage=s.stage;requestClock=s.clock;start=0;character=selected;
            if(++serial==0)++serial;
            revealed=false;running=true;
        }
        // Stage time drives both the original simulation and our presentation.
        // A duplicate frozen frame must not advance this effect.
        if(running&&(stage>>8)==2u&&!revealed&&s.clock-requestClock>12u)running=revealed=false;
        if(running&&revealed&&s.clock>=start+ticks+4)running=revealed=false;
    }
    bool active()const{return running;}
    bool awaiting()const{return running&&!revealed;}
    uint32_t token()const{return serial;}
    uint32_t request()const{return requestClock;}
    uint32_t owner()const{return actor;}
    unsigned zone()const{return stage;}
    const uint32_t* draw(const uint32_t* src,int w,int h,int x,int y,uint32_t frameClock,uint32_t drawToken,uint32_t drawClock){
        if(!running||!ready||!src||w<256||w>896||h<192||h>448)return src;
        const int cy=y-10;
        if(x<-25||x>w+25||cy<-35||cy>h+35)return src;
        // No orbit or countdown until the validated Super geometry is in
        // the actual submitted frame. The first genuinely visible frame
        // establishes t=0; the flash cannot finish before a deferred swap.
        if(!revealed){
            if(drawToken!=serial||drawClock<requestClock||frameClock<requestClock||
               (drawClock>frameClock ? drawClock-frameClock : frameClock-drawClock)>2u)return src;
            start=frameClock;revealed=true;
        }
        if(frameClock<start||frameClock-start>=ticks)return src;
        // Our copy is presentation-only. Never paint the renderer's buffer in
        // place, nor create new game actors, change camera or use host wall time.
        const unsigned t=frameClock-start;

        frame.assign(src,src+size_t(w)*h);
        const uint32_t tint=character?0xffffb7e9u:0xffffe46du;
        const float u=float(t)/float(ticks-1),angle=float(t)*.19f;
        // Brief first flash conceals the instantaneous safe native model swap.
        // Seven real gems remain visible around the character, rotate, then
        // converge and dissolve in one final small halo.
        const float orbit= u<.68f?1.f:std::max(.15f,(1.f-u)/.32f);
        const int rx=int(30*orbit),ry=int(18*orbit);
        const unsigned fade=t<28?255u:unsigned((ticks-t)*255u/8u);
        sparkle(w,h,x,cy,58+int(t)*1/2,t<6?unsigned((6-t)*26):fade/2,tint);
        for(int pass=0;pass<2;++pass)for(unsigned i=0;i<7;++i){
            const float a=angle+float(i)*.897597901f,z=std::sin(a);
            if((z>=0.f)!=(pass!=0))continue;
            const int gx=x+int(std::cos(a)*rx),gy=cy+int(z*ry);
            const unsigned spin=(t+i*2)/3;
            const int scale=std::max(6,int((11.f+2.f*z)*orbit));
            gem(w,h,gx,gy,i,spin,scale,pass?fade:fade*3/4);
        }
        if(t<6)flash(w,h,x,cy,19+int(t)*3,25+int(t)*2,(t<=2?255u:unsigned((6-t)*255/4)),tint);
        else if(t>=30)flash(w,h,x,cy,11,15,unsigned((ticks-t)*70/6),tint);
        return frame.data();
    }
};
}

