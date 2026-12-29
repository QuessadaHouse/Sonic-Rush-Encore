#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <cstring>
namespace hd_ost {
struct HQ {
    static constexpr unsigned rate=44100, from=32824, taps=32, phases=256;
    static constexpr unsigned historySize=64, queueSize=16384;
    struct NativeFrame { int16_t van[2]{},dry[2]{}; double album=0; unsigned gate=0,master=128,cueIndex=~0u; };
    std::array<NativeFrame,historySize> history{};
    std::array<std::array<float,taps>,phases> filter{};
    std::array<int16_t,queueSize*2> queue{};
    uint64_t input=0,output=0,overflows=0,clipped=0;
    unsigned rd=0,wr=0,count=0;
    bool selected=false,prepared=false;
    void reset(){input=output=overflows=clipped=0;rd=wr=count=0;history.fill({});}
    void prepare(){
        if(prepared)return;
        constexpr double pi=3.14159265358979323846;
        for(unsigned p=0;p<phases;p++){
            double frac=double(p)/phases,sum=0;
            for(unsigned j=0;j<taps;j++){
                double x=double(int(j)-int(taps/2-1))-frac;
                double sinc=std::abs(x)<1e-10?0.94:std::sin(pi*0.94*x)/(pi*x);
                double w=0.5+0.5*std::cos(pi*std::min(1.0,std::abs(x)/(taps/2.0)));
                filter[p][j]=float(sinc*w);sum+=sinc*w;
            }
            for(auto& v:filter[p])v=float(v/sum);
        }
        prepared=true;
    }
    NativeFrame get(int64_t index)const{
        if(index<0||uint64_t(index)>=input||input-uint64_t(index)>historySize)return {};
        return history[uint64_t(index)%historySize];
    }
    template<class Album>
    void push(const NativeFrame& f,const Album& album){
        if(!selected)return;
        history[input%historySize]=f;++input;
        for(;;){
            // Exact rational 32824?44100 clock. Only the original DS signal is
            // interpolated; external album samples remain at their source rate.
            uint64_t t=output*from, n=t/rate, rem=t%rate;
            if(n+taps/2>=input)break;
            auto meta=get(n);double frac=double(rem)/rate;
            unsigned phase=unsigned(rem*phases/rate);
            float native[2]{},dry[2]{};
            for(unsigned j=0;j<taps;j++){
                const auto h=get(int64_t(n)+int(j)-int(taps/2-1));
                float w=filter[phase][j];
                for(int c=0;c<2;c++){native[c]+=w*h.van[c];dry[c]+=w*h.dry[c];}
            }
            for(unsigned c=0;c<2;c++){
                double v=native[c];
                if(meta.gate){
                    uint64_t index=uint64_t(std::llround(meta.album+frac*double(rate)/from));
                    // Original local PCM samples, not interpolated/downsampled.
                    double ext=album.sample44100(meta.cueIndex,index,c)*album.gainFor(meta.cueIndex)*meta.master/128.0;
                    double w=std::min(1.0,double(meta.gate)/164.0);
                    v=(1.0-w)*native[c]+w*(dry[c]+ext);
                }
                auto x=std::lround(v);
                if(x<-32768||x>32767)++clipped;
                queue[2*wr+c]=static_cast<int16_t>(std::clamp(x,-32768l,32767l));
            }
            wr=(wr+1)%queueSize;
            if(count==queueSize){rd=(rd+1)%queueSize;++overflows;}else ++count;
            ++output;
        }
    }
    unsigned read(int16_t* dst,unsigned max){
        const unsigned n=std::min(max,count);
        for(unsigned j=0;j<n;j++){
            dst[2*j]=queue[2*rd];dst[2*j+1]=queue[2*rd+1];rd=(rd+1)%queueSize;
        }
        count-=n;return n;
    }
};
}
