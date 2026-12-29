#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include "certified_cues.hpp"

// Host-only prototype. This cue whitelist is for the exact local USA ROM SDAT.
// No ROM or soundtrack content is included, only nonreversible fingerprints.
namespace hd_ost {
constexpr uint32_t exBase=0x0380828c, exStride=0x54;
constexpr uint32_t trackBase=0x03808a0c, trackStride=0x40, numTracks=32;
constexpr unsigned invalidCue=~0u;
constexpr unsigned nativeRate=32824, sourceRate=44100;

constexpr unsigned phaseCount=256,taps=24;
using Read=bool(*)(int,uint32_t,uint8_t*,uint32_t);
inline uint64_t hash(const uint8_t* data,unsigned n){
    uint64_t h=0xcbf29ce484222325ull; for(unsigned i=0;i<n;i++){h^=data[i];h*=0x100000001b3ull;}return h;
}
inline uint32_t word(const uint8_t* a){uint32_t x=0;std::memcpy(&x,a,4);return x;}
struct ChannelInfo { bool on,key; uint32_t source,cnt; };
struct Host {
    bool enabled=false,loaded=false,context=false,wasCue=false,started=false,blocked=false;
    bool soundStateInvalidated=false, uncertain=false, presented=false;
    unsigned stable=0,uncertainCount=0,ramp=0;
    uint32_t verifiedBase=0;
    unsigned verifiedCue=invalidCue,activeIndex=invalidCue;
    bool tried=false;
    std::array<std::vector<int16_t>,cueCount> packs;
    uint16_t mask=0;
    std::array<uint32_t,16> rememberedSrc{};
    std::array<uint8_t,16> rememberedFormat{};
    std::array<int8_t,16> owner{};

    std::array<std::array<double,taps>,phaseCount> filter{};
    double cursor=0;
    uint64_t hdFrames=0,blockedFrames=0,refreshes=0,unknownFrames=0,fadeFrames=0,cueFrames=0;
    uint32_t priorLeadPc=0;
    void resetTracking(bool invalidate=false) {
        mask=0;wasCue=started=blocked=false;verifiedBase=0;verifiedCue=activeIndex=invalidCue;
        uncertain=presented=false;stable=uncertainCount=ramp=0;cueFrames=0;priorLeadPc=0;
        soundStateInvalidated=invalidate;
        rememberedSrc.fill(0);rememberedFormat.fill(255);owner.fill(0);cursor=0;
    }
    bool load() {
        if(tried)return loaded;
        tried=true;
        for(unsigned i=0;i<cueCount;i++){
            const auto& e=certified[i];
            if(e.pcmBytes%4||e.loopStart<e.start||e.loopEnd>e.pcmBytes/4||
                e.loopStart+e.seam>=e.loopEnd||e.loopEnd-e.seam<=e.loopStart||e.gain<=0||e.gain>1)continue;
            auto f=fopen(e.filename,"rb");if(!f)continue;
            auto& pcm=packs[i];pcm.resize(e.pcmBytes/2);
            const auto n=fread(pcm.data(),1,e.pcmBytes,f);const int tail=fgetc(f);fclose(f);
            if(n!=e.pcmBytes||tail!=EOF||hash(reinterpret_cast<const uint8_t*>(pcm.data()),e.pcmBytes)!=e.pcmHash){
                pcm.clear();continue;
            }
            loaded=true;
        }
        if(!loaded)return false;
        // Band-limited native-rate presentation prototype (no synthesized music).
        const double cutoff=double(nativeRate)/sourceRate*0.94;
        constexpr double pi=3.14159265358979323846;
        for(unsigned p=0;p<phaseCount;p++){
            double sum=0,frac=double(p)/phaseCount;
            for(unsigned j=0;j<taps;j++){
                double x=double(int(j)-int(taps/2-1))-frac;
                double sx=pi*x;
                double w=0.5+0.5*std::cos(std::min(1.0,std::abs(x)/(taps/2.0))*pi);
                double v=std::abs(sx)<1e-9?cutoff:std::sin(cutoff*sx)/sx;
                filter[p][j]=v*w;sum+=v*w;
            }
            for(auto& v:filter[p])v/=sum;
        }
        loaded=true;return true;
    }
    unsigned cue(Read read,uint32_t ptr) {
        if(ptr<0x0200001c||ptr>0x023fe000)return invalidCue;
        std::array<uint8_t,92> hdr{};
        if(!read(7,ptr-28,hdr.data(),hdr.size())||std::memcmp(hdr.data(),"SSEQ",4)||word(hdr.data()+24)!=28)return invalidCue;
        const uint64_t head=hash(hdr.data()+28,64);
        unsigned idx=invalidCue;
        for(unsigned i=0;i<cueCount;i++)
            if(word(hdr.data()+8)==certified[i].seqBytes&&head==certified[i].seqHead){idx=i;break;}
        if(idx==invalidCue)return idx;
        if(verifiedBase!=ptr||verifiedCue!=idx){
            std::array<uint8_t,65536> all{};const auto& e=certified[idx];
            if(e.seqBytes>all.size()||!read(7,ptr-28,all.data(),e.seqBytes)||hash(all.data(),e.seqBytes)!=e.seqFull)return invalidCue;
            verifiedBase=ptr;verifiedCue=idx;
        }
        return idx;
    }
    bool isSequence(Read read,uint32_t ptr) {
        if(ptr<0x0200001c||ptr>0x023ffff0)return false;
        uint8_t h[28]{};
        return read(7,ptr-28,h,sizeof h)&&!std::memcmp(h,"SSEQ",4)&&word(h+24)==28;
    }
    void refresh(Read read,const std::array<ChannelInfo,16>& ch) {
        ++refreshes;
        std::array<uint8_t,trackStride*numTracks> tracks{};
        std::array<uint8_t,exStride*16> ex{};
        if(!read(7,trackBase,tracks.data(),tracks.size())||!read(7,exBase,ex.data(),ex.size())){
            if(wasCue)blocked=true;mask=0;return;
        }
        // Nitro's active flag bit0 is observed in all active z3 tracks; stopped SFX bit0=0.
        bool active=false,foreign=false;uint32_t seq=0;unsigned cueIndex=invalidCue;
        for(unsigned i=0;i<numTracks;i++){
            auto* t=tracks.data()+i*trackStride;
            if(!(t[0]&1))continue;
            const auto base=word(t+0x24),pc=word(t+0x28);
            const auto idx=cue(read,base);
            if(idx!=invalidCue){
                if(pc>=base&&pc<base+certified[idx].seqBytes-28){
                    if(active&&(cueIndex!=idx||seq!=base))foreign=true;
                    else {active=true;seq=base;cueIndex=idx;}
                }
            }
            else if(isSequence(read,base)) foreign=true;
        }
        if(!active){
            resetTracking(false);return;
        }
        if(!wasCue||activeIndex!=cueIndex){
            resetTracking(soundStateInvalidated);
            activeIndex=cueIndex;wasCue=true;started=false;blocked=soundStateInvalidated||!enabled||!loaded||!context||packs[cueIndex].empty();
            fprintf(stderr,"[hd-probe] cue=%s base=%08x foreign=%d initialBlocked=%d\n",certified[cueIndex].id,seq,int(foreign),int(blocked));
        }
        if(!enabled||!loaded||!context||(foreign&&presented))blocked=true;
        uncertain=foreign;mask=0;
        for(unsigned i=0;i<16;i++){
            if(!ch[i].on){owner[i]=0;rememberedSrc[i]=0;rememberedFormat[i]=255;continue;}
            const auto* e=ex.data()+i*exStride;
            const auto tptr=word(e+0x4c),srcPtr=word(e+0x44);
            const unsigned format=(ch[i].cnt>>29)&3u;
            // PSG has no PCM source. SDK stores duty in its source union;
            // hardware SAD can retain an unrelated earlier sample address.
            // Noise ch14/15 has no PCM, but its source union and stale SAD agree
            // for the verified key-on owner; require the equality and track identity.
            const bool sourceMatches=format<3?srcPtr==ch[i].source:
                (i>=8&&i<14&&srcPtr==((ch[i].cnt>>24)&7u)) ||
                (i>=14&&srcPtr==ch[i].source);
            bool valid=e[0]==i&&sourceMatches&&tptr>=trackBase&&tptr<trackBase+tracks.size()&&
                        ((tptr-trackBase)%trackStride)==0;
            int8_t kind=0;
            if(valid){
                auto* t=tracks.data()+tptr-trackBase;
                auto base=word(t+0x24),pc=word(t+0x28);
                if(base==seq&&pc>=base&&pc<base+certified[cueIndex].seqBytes-28)kind=1;
                else if(base>=0x02000000&&base<0x02400000)kind=2; // proven non-whitelisted owner
            }
            // Release tails retain the proven key-on owner while source is unchanged.
            if(!kind&&!ch[i].key&&rememberedSrc[i]==ch[i].source&&rememberedFormat[i]==format)kind=owner[i];
            if(!kind){uncertain=true;++unknownFrames;}
            rememberedSrc[i]=ch[i].source;rememberedFormat[i]=format;owner[i]=kind;
            if(kind==1)mask|=1u<<i;
        }
        if(!started&&mask&&!blocked){started=true;cursor=certified[cueIndex].start;fprintf(stderr,"[hd-probe] cue timeline started\n");}
        if(uncertain){stable=0;ramp=0;if(++uncertainCount>128)blocked=true;}
        else {uncertainCount=0;if(stable<2)++stable;}
    }
    bool active()const{return loaded&&enabled&&context&&started&&!blocked&&!uncertain&&stable>=2;}
    double gainFor(unsigned cueIndex)const{return cueIndex<cueCount?certified[cueIndex].gain:0.0;}
    int32_t sample44100(unsigned cueIndex,uint64_t index,unsigned channel)const {
        if(cueIndex>=cueCount||packs[cueIndex].empty())return 0;
        const auto& src=packs[cueIndex];const auto& e=certified[cueIndex];
        const unsigned n=e.loopEnd,loop=e.loopStart+e.seam;
        if(index>=n)index=loop+(index-n)%(n-loop);
        if(index>=n-e.seam) {
            const unsigned i=unsigned(index-(n-e.seam)), w=i+1;
            return (int32_t(src[2*index+channel])*int(e.seam+1-w)+int32_t(src[2*(e.loopStart+i)+channel])*int(w))/int(e.seam+1);
        }
        return src[2*index+channel];
    }
    int32_t pcm(unsigned channel)const{
        unsigned index=unsigned(cursor); unsigned phase=unsigned((cursor-index)*phaseCount);
        double v=0;
        for(unsigned j=0;j<taps;j++){
            int pos=int(index)+int(j)-int(taps/2-1);
            if(pos>=0)v+=sample44100(activeIndex,unsigned(pos),channel)*filter[phase][j];
        }
        return int32_t(std::lround(v*gainFor(activeIndex)));
    }
    // Exact local album sample range, three-millisecond crossfade at the verified z3 seam.
    // No extension, reconstructed material, or forced tempo change.
    void advance(bool active){
        if(!started||blocked)return;
        ++cueFrames;if(active){++hdFrames;presented=true;if(ramp<164)++ramp;}
        else ramp=0;
        cursor+=double(sourceRate)/nativeRate;
        if(activeIndex<cueCount){const auto& e=certified[activeIndex];if(cursor>=e.loopEnd){fprintf(stderr,"[hd-loop] cue=%s album seam at cueFrames=%llu\n",e.id,(unsigned long long)cueFrames);cursor=e.loopStart+e.seam+(cursor-e.loopEnd);}}
    }
};
}

