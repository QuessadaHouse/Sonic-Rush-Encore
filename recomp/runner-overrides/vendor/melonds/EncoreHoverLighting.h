#pragma once
// Private independent integer vertex lighting. Same native register units;
// no guest/GPU mutation. Actual shade oracle required before display use.
#include <array>
#include <cstdint>
#include <algorithm>
namespace encore_hover_mesh {
inline int32_t signBits(int64_t x,unsigned b){const uint64_t mask=(uint64_t(1)<<b)-1,sign=uint64_t(1)<<(b-1);const uint64_t v=uint64_t(x)&mask;return int32_t(int64_t(v^sign)-int64_t(sign));}
inline int64_t qfloor(int64_t v,int64_t n){return v>=0?v/n:-((-v+n-1)/n);}
struct ShadeState {
 uint32_t attr=0;
 std::array<std::array<int16_t,3>,4> lightDir{};
 std::array<std::array<uint8_t,3>,4> lightColor{};
 std::array<int32_t,4> recip{};
 std::array<uint8_t,3> diff{},amb{},spec{},emit{};
 std::array<uint8_t,128> shiny{};
 bool useShiny=false;
};
inline bool shade(const ShadeState& s,const std::array<int16_t,3>& normal,const std::array<int32_t,16>& vec,std::array<uint8_t,3>& out){
 for(unsigned i=0;i<3;++i)if(normal[i]<-512||normal[i]>511||s.diff[i]>31||s.amb[i]>31||s.spec[i]>31||s.emit[i]>31)return false;
 for(auto v:vec)if(v<-(1<<26)||v>(1<<26))return false;
 std::array<int32_t,3> n{};
 for(unsigned j=0;j<3;++j){int64_t sum=0;for(unsigned k=0;k<3;++k)sum+=int64_t(normal[k])*vec[k*4+j];n[j]=signBits(qfloor(sum,4096),11);}
 uint32_t acc[3]={uint32_t(s.emit[0])<<14,uint32_t(s.emit[1])<<14,uint32_t(s.emit[2])<<14};
 for(unsigned i=0;i<4;++i){if(!(s.attr&(1u<<i)))continue;
   if(s.recip[i]<-262144||s.recip[i]>262144)return false;
   int32_t dot=0;for(unsigned j=0;j<3;++j){if(s.lightDir[i][j]<-1024||s.lightDir[i][j]>1024||s.lightColor[i][j]>31)return false;dot+=int32_t(qfloor(int64_t(s.lightDir[i][j])*n[j],512));}
   int32_t shin=0;if(dot>0){int32_t diff=signBits(dot,11);
     for(unsigned j=0;j<3;++j)acc[j]+=uint32_t(int64_t(s.diff[j])*s.lightColor[i][j]*diff)&0xfffffu;
     dot=signBits(dot+n[2],11);dot=int32_t((dot*dot>>10)&0x3ff);
     shin=int32_t(qfloor(int64_t(dot)*s.recip[i],256))-512;
     if(shin<0)shin=0;else shin=std::clamp(signBits(shin,14),0,511);
   }
   if(s.useShiny)shin=int32_t(s.shiny[unsigned(shin)>>2])<<1;
   for(unsigned j=0;j<3;++j)acc[j]+=uint32_t((s.spec[j]*shin+(s.amb[j]<<9))*s.lightColor[i][j]);
 }
 for(unsigned j=0;j<3;++j)out[j]=uint8_t(std::min(31u,acc[j]>>14));return true;
}
}
