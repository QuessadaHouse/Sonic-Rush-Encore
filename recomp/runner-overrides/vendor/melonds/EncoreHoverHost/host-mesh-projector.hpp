#pragma once
#include "host-poly-builder.hpp"
#include <array>
#include <cstdint>
namespace encore_hover_mesh {
using Matrix=std::array<int32_t,16>;
inline int64_t floorQ(int64_t x,int64_t unit){return x>=0?x/unit:-((-x+unit-1)/unit);}
inline bool checked(int64_t x,int32_t& out){if(x<-(1ll<<26)||x>(1ll<<26))return false;out=int32_t(x);return true;}
inline bool matrixMul(const Matrix& a,const Matrix& b,Matrix& out){for(auto x:a)if(x<-(1<<26)||x>(1<<26))return false;for(auto x:b)if(x<-(1<<26)||x>(1<<26))return false;Matrix m{};for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){int64_t sum=0;for(unsigned k=0;k<4;++k)sum+=int64_t(a[i*4+k])*b[k*4+j];if(!checked(floorQ(sum,4096),m[i*4+j]))return false;}out=m;return true;}
struct LocalVertex {unsigned joint=0;std::array<int32_t,3> xyz{};std::array<int16_t,3> normal{};std::array<int16_t,2> uv{};std::array<uint8_t,3> color{};bool shadeValid=false;};
struct ModelContext {Context raster{};std::array<Matrix,36> clip{},vec{};std::array<bool,36> valid{};uint32_t stageInvX=0x10000,stageInvY=0x10000;bool rootVerified=false;};
inline bool bindNode(ModelContext& c,unsigned node,const Matrix& world,const Matrix& rootPos,const Matrix& rootVec,const Matrix& projection){if(node>=36||!c.rootVerified)return false;Matrix pos{};if(!matrixMul(world,rootPos,pos)||!matrixMul(pos,projection,c.clip[node]))return false;Matrix rot=world;rot[12]=rot[13]=rot[14]=0;rot[3]=rot[7]=rot[11]=0;rot[15]=4096;if(!matrixMul(rot,rootVec,c.vec[node]))return false;c.valid[node]=true;return true;}
inline bool project(const ModelContext& c,const LocalVertex& v,InputVertex& out,std::array<int32_t,3>* cameraNormal=nullptr){
 if(!c.rootVerified||v.joint>=36||!c.valid[v.joint]||!v.shadeValid)return false;for(auto x:v.xyz)if(x<-32768||x>32767)return false;
 std::array<int32_t,4> p={v.xyz[0],v.xyz[1],v.xyz[2],4096};const Matrix& mat=c.clip[v.joint];for(unsigned j=0;j<4;++j){int64_t sum=0;for(unsigned k=0;k<4;++k)sum+=int64_t(p[k])*mat[k*4+j];if(!checked(floorQ(sum,4096),out.clip[j]))return false;}
 if(c.stageInvX>0x80000||c.stageInvY>0x80000)return false;const auto& vp=c.raster.viewport;
 // Exact ordinary-stage ProjectStageVertex and ExpandClipX, no Extra/boss/sky special paths.
 if((c.stageInvX!=0x10000||c.stageInvY!=0x10000)&&vp[0]==0&&vp[3]==0&&vp[4]>=256&&vp[5]>=191){const int64_t w=out.clip[3];if(!checked(floorQ((int64_t(out.clip[0])+w)*c.stageInvX,65536)-w,out.clip[0])||!checked(floorQ((int64_t(out.clip[1])-w)*c.stageInvY,65536)+w,out.clip[1]))return false;}
 if(!c.raster.guestWide&&c.raster.width>256&&vp[0]==0&&vp[4]==256)out.clip[0]=int32_t(int64_t(out.clip[0])*256/c.raster.width);
 out.uv=v.uv;out.color=v.color;for(auto x:v.color)if(x>31)return false;
 if(cameraNormal){for(auto x:v.normal)if(x<-512||x>511)return false;const auto& m=c.vec[v.joint];for(unsigned j=0;j<3;++j){int64_t sum=0;for(unsigned k=0;k<3;++k)sum+=int64_t(v.normal[k])*m[k*4+j];if(!checked(floorQ(sum,4096),(*cameraNormal)[j]))return false;}}
 return true;
}
inline Result projectPolygon(const ModelContext& c,const LocalVertex* v,unsigned n,uint32_t attr,uint32_t tex,uint32_t pal,Polygon& p){if(!v||(n!=3&&n!=4)||tex>>30)return Result::Fallback;InputVertex in[4];for(unsigned i=0;i<n;++i)if(!project(c,v[i],in[i]))return Result::Fallback;return build(c.raster,in,n,attr,tex,pal,p);}
}
