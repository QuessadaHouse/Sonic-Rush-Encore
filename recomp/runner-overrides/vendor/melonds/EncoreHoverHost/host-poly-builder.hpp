#pragma once
// Standalone pure presentation polygon helper (no guest/GPU state access).
// First prototype only fully in-frustum triangles/quads. Any unsupported input
// rejects the entire alternate frame; native rendering remains untouched.
#include <array>
#include <algorithm>
#include <cstdint>
#include <limits>
namespace encore_hover_mesh {
struct InputVertex {std::array<int32_t,4> clip{};std::array<uint8_t,3> color{};std::array<int16_t,2> uv{};};
struct Vertex {std::array<int32_t,4> pos{};std::array<int32_t,3> color{},finalColor{};std::array<int16_t,2> uv{};std::array<int32_t,2> screen{},hires{};};
struct Polygon {std::array<Vertex,4> vertices{};std::array<int32_t,4> z{},w{};unsigned n=0,vtop=0,vbot=0;int ytop=192,ybot=0,xtop=0,xbot=0;uint32_t sort=0,attr=0,tex=0,palette=0;bool wbuffer=false,facing=false,translucent=false,shadowMask=false,shadow=false,perspective=false;};
struct Context {unsigned width=256;std::array<uint32_t,6> viewport{};bool guestWide=false,perspective=false;uint32_t flush=0,zeroDotLimit=0xffffff;};
enum class Result {Draw,Culled,Fallback};
inline Result build(const Context& c,const InputVertex* in,unsigned n,uint32_t attr,uint32_t tex,uint32_t pal,Polygon& p){
 if(!in||(n!=3&&n!=4)||c.width<256||c.width>448||c.viewport[4]==0||c.viewport[5]==0||c.viewport[4]>256||c.viewport[5]>192)return Result::Fallback;
 for(unsigned i=0;i<n;++i){const int64_t w=in[i].clip[3];if(w<=0||w>0xffffff)return Result::Fallback;for(unsigned k=0;k<3;++k)if(in[i].clip[k]<-w||in[i].clip[k]>w||in[i].color[k]>31)return Result::Fallback;}
 auto&a=in[0].clip;auto&b=in[1].clip;auto&d=in[2].clip;int64_t nx=int64_t(a[1]-b[1])*(d[3]-b[3])-int64_t(a[3]-b[3])*(d[1]-b[1]);int64_t ny=int64_t(a[3]-b[3])*(d[0]-b[0])-int64_t(a[0]-b[0])*(d[3]-b[3]);int64_t nz=int64_t(a[0]-b[0])*(d[1]-b[1])-int64_t(a[1]-b[1])*(d[0]-b[0]);
 while(nx<std::numeric_limits<int32_t>::min()||nx>std::numeric_limits<int32_t>::max()||ny<std::numeric_limits<int32_t>::min()||ny>std::numeric_limits<int32_t>::max()||nz<std::numeric_limits<int32_t>::min()||nz>std::numeric_limits<int32_t>::max()){nx>>=4;ny>>=4;nz>>=4;}
 const int64_t dot=int64_t(b[0])*nx+int64_t(b[1])*ny+int64_t(b[3])*nz;if((dot<0&&!(attr&(1u<<7)))||(dot>0&&!(attr&(1u<<6))))return Result::Culled;
 p={};p.n=n;p.facing=dot<=0;p.attr=attr;p.tex=tex;p.palette=pal;p.perspective=c.perspective;p.wbuffer=(c.flush&2)!=0;uint32_t fmt=(tex>>26)&7,alpha=(attr>>16)&31;p.translucent=((fmt==1||fmt==6)&&!(attr&0x10))||(alpha>0&&alpha<31);p.shadowMask=(attr&0x3f000030)==0x00000030;p.shadow=(attr&0x30)==0x30&&!p.shadowMask;
 if(p.shadowMask||p.shadow)return Result::Fallback; // first actor-only body prototype, never approximate shadows
 uint32_t vx,vw;if(c.guestWide){vx=c.viewport[0]*c.width/256;vw=((c.viewport[0]+c.viewport[4])*c.width/256)-vx;}else{const bool full=c.width>256&&c.viewport[0]==0&&c.viewport[4]==256;vw=full?c.width:c.viewport[4];vx=full?0:c.viewport[0]+(c.width-256)/2;}
 p.xtop=int(c.width);unsigned wsize=0;bool same=true,allbehind=true;
 for(unsigned i=0;i<n;++i){auto& v=p.vertices[i];v.pos=in[i].clip;v.uv=in[i].uv;for(unsigned k=0;k<3;++k){v.color[k]=(int32_t(in[i].color[k])<<12)+0xfff;v.finalColor[k]=in[i].color[k]?((int32_t(in[i].color[k])<<4)+15):0;}
  uint32_t w=uint32_t(v.pos[3]),den=w,px=uint32_t(v.pos[0]+int32_t(w)),py=uint32_t(-v.pos[1]+int32_t(w));if(w>0xffff){px>>=1;py>>=1;den>>=1;}den<<=1;
  const uint64_t nxp=uint64_t(px)*vw,nyp=uint64_t(py)*c.viewport[5];if(nxp>0xffffffffu||nyp>0xffffffffu)return Result::Fallback; // native 32-bit viewport multiply, avoid unsupported wrap
  uint32_t x=uint32_t(nxp/den)+vx,y=uint32_t(nyp/den)+c.viewport[3];if(x>=c.width||y>=192)return Result::Fallback;
  v.screen={int32_t(x&0x1ff),int32_t(y&0xff)};v.hires={int32_t((((int64_t(v.pos[0])+w)*vw<<4)/(int64_t(w)<<1))+(vx<<4))&0x1fff,int32_t((((int64_t(-v.pos[1])+w)*c.viewport[5]<<4)/(int64_t(w)<<1))+(c.viewport[3]<<4))&0xfff};
  if(i&&v.screen!=p.vertices[0].screen)same=false;
  if(w<=c.zeroDotLimit)allbehind=false;
  if(v.screen[1]<p.ytop){p.xtop=v.screen[0];p.ytop=v.screen[1];p.vtop=i;}if(v.screen[1]>p.ybot||(v.screen[1]==p.ybot&&v.screen[0]>p.xbot)){p.xbot=v.screen[0];p.ybot=v.screen[1];p.vbot=i;}
  while(wsize<32&&(w>>wsize))wsize+=4;
 }
 if(!(attr&(1u<<13))&&same&&allbehind)return Result::Culled;
 p.sort=uint32_t(p.ybot<<8)|uint32_t(p.ytop)|(p.translucent?0x10000u:0u);
 for(unsigned i=0;i<n;++i){int32_t w=p.vertices[i].pos[3],norm,roundW;if(wsize<16){norm=w<<(16-wsize);roundW=norm>>(16-wsize);}else{norm=w>>(wsize-16);roundW=norm<<(wsize-16);}int64_t z=p.wbuffer?roundW:((int64_t(p.vertices[i].pos[2])*0x4000/w)+0x3fff)*0x200;p.z[i]=int32_t(std::clamp<int64_t>(z,0,0xffffff));p.w[i]=norm;}
 return Result::Draw;
}
}

