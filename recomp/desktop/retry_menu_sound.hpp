#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>
#include <windows.h>
#include <mmsystem.h>

namespace desktop {

// The retry dialog freezes both guest CPUs. Calling the guest sequencer here
// would require advancing them, including the countdown we are preserving.
// Read only the user's verified USA ROM UI effects instead: ARC_MENU
// SE_M_Cursol/SE_T_Decide, their original instrument records and ADPCM waves.
// No sample data is embedded in the executable or written to disk.
class RetryMenuSound {
    static constexpr unsigned rate=32824;
    struct Region { uint32_t at,bytes,fnv; };
    struct Cue { Region wave,sequence,instrument,info; unsigned program; };
    static constexpr Cue move{{0x177d354,4824,0xeec89e41},
                              {0x173b083,6,0x102d0d7},
                              {0x173cd4c,10,0x51c5244c},
                              {0x173afbc,12,0xfcc28429},22};
    static constexpr Cue decide{{0x178027c,2388,0x7be00fee},
                                {0x173b010,14,0x9f007cb6},
                                {0x173cd56,10,0x85372695},
                                {0x173af80,12,0x4bc9b2d7},40};
    static uint16_t le16(const unsigned char* p) {
        return uint16_t(unsigned(p[0])|unsigned(p[1])<<8);
    }
    static uint32_t le32(const unsigned char* p) {
        return uint32_t(le16(p))|uint32_t(le16(p+2))<<16;
    }
    static std::vector<unsigned char> region(std::ifstream& file,Region r) {
        if(r.bytes>65536 || uint64_t(r.at)+r.bytes>67108864)return {};
        file.clear();
        file.seekg(r.at,std::ios::beg);
        std::vector<unsigned char> result(r.bytes);
        if(!file.read(reinterpret_cast<char*>(result.data()),r.bytes))return {};
        uint32_t hash=2166136261u;
        for(auto b:result)hash=(hash^b)*16777619u;
        if(hash!=r.fnv)return {};
        return result;
    }
    static std::vector<short> decode(const std::vector<unsigned char>& w) {
        if(w.size()<16 || w[0]!=2 || w[1]!=0 ||
            uint64_t(le16(w.data()+6)+uint64_t(le32(w.data()+8)))*4+12!=w.size())return {};
        static constexpr int steps[89]={
            7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,
            34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,
            157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,
            724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,
            3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,
            12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767
        };
        static constexpr int adjust[8]={-1,-1,-1,-1,2,4,6,8};
        int sample=int16_t(le16(w.data()+12)),index=std::min(88,int(w[14]&127));
        std::vector<short> pcm;
        pcm.reserve((w.size()-16)*2+1);pcm.push_back(short(sample));
        for(size_t i=16;i<w.size();++i)for(int shift=0;shift<=4;shift+=4) {
            const int n=(w[i]>>shift)&15,step=steps[index];
            int diff=step>>3;
            if(n&1)diff+=step>>2;
            if(n&2)diff+=step>>1;
            if(n&4)diff+=step;
            sample=std::clamp(sample+(n&8?-diff:diff),-32767,32767);
            index=std::clamp(index+adjust[n&7],0,88);
            pcm.push_back(short(sample));
        }
        return pcm;
    }
    static std::vector<short> clip(std::ifstream& file,const Cue& c) {
        const auto w=region(file,c.wave),seq=region(file,c.sequence);
        const auto inst=region(file,c.instrument),info=region(file,c.info);
        if(w.empty()||seq.size()<6||inst.size()!=10||info.size()!=12 ||
           seq[0]!=0x81||seq[1]!=c.program||seq.back()!=0xff)return {};
        const auto pcm=decode(w);
        if(pcm.empty())return {};
        const auto sourceRate=le16(w.data()+2);
        if(sourceRate<8000||sourceRate>48000||inst[4]>127||info[6]>127)return {};
        const double sequenceVolume=double(info[6])/127.;
        // The two bounded, non-looping UI sequences use the default 120 BPM,
        // 48 ticks/quarter. Read their original note, velocity and tick lengths,
        // never arbitrary SSEQ opcodes or music. Use the native sample/note
        // pitch; the host envelope is deliberately conservative and click-free.
        size_t pos=2;
        if(pos+2<seq.size()&&seq[pos]==0xca)pos+=2; // native pitch-modulation depth (short cue)
        std::vector<short> out;
        unsigned tick=0;
        while(pos<seq.size()-1) {
            if(pos+3>seq.size()-1)return {};
            unsigned note=seq[pos++],velocity=seq[pos++],duration=seq[pos++];
            if(note>=128||velocity>=128||!duration||duration>=128||tick+duration>100)return {};
            const unsigned start=(tick*rate+48)/96;
            tick+=duration;
            const unsigned end=(tick*rate+48)/96;
            const double step=double(sourceRate)/rate*std::pow(2.,(double(note)-inst[4])/12.);
            const unsigned count=std::min(end-start,unsigned(pcm.size()/step));
            if(!count)return {};
            out.resize(size_t(end)*2,0);
            const double nativeVelocity=double(velocity)/127.;
            const double gain=0.75*sequenceVolume*nativeVelocity*nativeVelocity;
            for(unsigned j=0;j<count;++j) {
                const double sampleIndex=j*step;
                const auto i=std::min<size_t>(size_t(sampleIndex),pcm.size()-1);
                const double frac=sampleIndex-i;
                const double sample=pcm[i]+(pcm[std::min(i+1,pcm.size()-1)]-pcm[i])*frac;
                double edge=std::min({1.,double(j+1)/12.,double(count-j)/12.});
                if(inst[6]<127 && !inst[7])
                    edge*=std::max(0.,1.-0.40*double(j)/std::max(1u,count-1));
                const short v=short(std::clamp(std::lround(sample*gain*edge),-32767L,32767L));
                out[2*(start+j)]=out[2*(start+j)+1]=v;
            }
        }
        if(pos!=seq.size()-1||out.empty())return {};
        // Trim trailing silence but preserve native inter-note gaps.
        while(out.size()>2 && !out[out.size()-1] && !out[out.size()-2])out.resize(out.size()-2);
        return out;
    }
    std::array<std::vector<short>,2> cues;
    std::vector<short> active;
    HWAVEOUT device=nullptr;
    WAVEHDR header{};
public:
    RetryMenuSound()=default;
    RetryMenuSound(const RetryMenuSound&)=delete;
    RetryMenuSound& operator=(const RetryMenuSound&)=delete;
    bool load(const char* path) {
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file||file.tellg()!=std::streamoff(67108864)) {
            fprintf(stderr,"[retry-menu-sfx] local ROM unavailable\n");return false;
        }
        cues[0]=clip(file,move);cues[1]=clip(file,decide);
        if(cues[0].empty()||cues[1].empty()) {
            cues={};fprintf(stderr,"[retry-menu-sfx] local ROM cues not recognized\n");return false;
        }
        fprintf(stderr,"[retry-menu-sfx] verified native cursor/decide assets (%zu/%zu frames)\n",
            cues[0].size()/2,cues[1].size()/2);return true;
    }
    // Kept separately from the silenced game stream. Confirmation survives
    // checkpoint restore or native continuation; losing focus cancels it.
    bool stop() {
        if(!device||!(header.dwFlags&WHDR_PREPARED))return true;
        if((header.dwFlags&WHDR_INQUEUE) && waveOutReset(device)!=MMSYSERR_NOERROR)return false;
        if(waveOutUnprepareHeader(device,&header,sizeof(header))!=MMSYSERR_NOERROR)return false;
        header={};return true;
    }
    static int eventCue(int decision,unsigned before,unsigned after) {
        return decision>=0?1:before!=after?0:-1;
    }
    static short scaleSample(short sample,int volume) {
        return short(int(sample)*std::clamp(volume,0,5)/5);
    }
    void play(bool confirm,int volume) {
        volume=std::clamp(volume,0,5);
        if(!stop()||volume==0||cues[confirm].empty())return;
        if(!device) {
            WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,rate,rate*4,4,16,0};
            if(waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
                device=nullptr;return;
            }
        }
        active=cues[confirm];
        for(short& s:active)s=scaleSample(s,volume); // exactly the guest volume slider's gain
        header={};header.lpData=reinterpret_cast<char*>(active.data());
        header.dwBufferLength=DWORD(active.size()*sizeof(short));
        if(waveOutPrepareHeader(device,&header,sizeof(header))!=MMSYSERR_NOERROR)return;
        if(waveOutWrite(device,&header,sizeof(header))!=MMSYSERR_NOERROR)stop();
    }
    size_t frames(bool confirm) const {return cues[confirm].size()/2;}
    // Read-only PCM view for static QA; not used to play/export assets.
    const std::vector<short>& samples(bool confirm) const {return cues[confirm];}
    ~RetryMenuSound() {
        stop();
        if(device)waveOutClose(device);
    }
};

}
