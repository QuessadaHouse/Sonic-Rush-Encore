#pragma once
// Private host-only program replay proposal. Operates on existing native GX
// words proved by the actual local alternate matrix oracle. Never executes
// guest instructions, invokes GPU FIFO, uses animation cache RAM or mutates
// native matrices. This header alone DOES NOT grant permission to display.
#include "host-mesh-projector.hpp"
#include "../EncoreHoverLighting.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
namespace encore_hover_mesh {
struct GXCommand { uint8_t op=0,count=0; std::array<int32_t,16> p{}; };
struct GXRoot {
 Matrix position{},vector{},projection{};Context raster{};
 uint32_t inverseX=0x10000,inverseY=0x10000;uint8_t mode=0;
 uint32_t token=0,clock=0,owner=0;uint16_t stage=0;
};
struct NativeBinding {uint16_t shape=0,primitive=0; uint32_t attr=0,tex=0,palette=0; ShadeState shade{};};
struct ProgramProof {
 // Constructed only by internal verification of local pack + exact complete
 // two native repetitions per each of 60 poses; never copy trust from a file.
 const GXCommand* commands=nullptr;unsigned commandCount=0,wordCount=0;
 const uint16_t* shapeIds=nullptr;const uint16_t* primitiveIds=nullptr;unsigned primitiveCount=0;
 unsigned character=0,pose=0,repetitions=0;
 bool localPackExact=false,nativeProgramExact=false,projectionExact=false,lightingExact=false;
};
struct CurrentProof {
 // Set only by current token's native stock exact match; runtime must consume
 // this once and invalidate on frame/owner/lifetime/capture mismatch.
 const NativeBinding* bindings=nullptr;unsigned primitiveCount=0,character=0;
 uint32_t token=0,clock=0,owner=0;uint16_t stage=0;
 bool allNativeBody=false,rootExact=false,shapeExact=false,materialsLive=false,guestCaptureAbsent=false;
};
inline Matrix identityMatrix(){Matrix m{};for(unsigned i=0;i<4;++i)m[i*5]=4096;return m;}
inline bool boundedMatrix(const Matrix& m){for(auto x:m)if(x<-(1<<26)||x>(1<<26))return false;return true;}
inline bool matrixLoad(const GXCommand& c,Matrix& m){
 if(c.count==16){m=c.p;return boundedMatrix(m);}m=identityMatrix();
 if(c.count==12){for(unsigned i=0;i<4;++i)for(unsigned j=0;j<3;++j)m[i*4+j]=c.p[i*3+j];return boundedMatrix(m);}
 if(c.count==9){for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)m[i*4+j]=c.p[i*3+j];return boundedMatrix(m);}
 return false;
}
inline bool matrixScaleGX(Matrix& m,const GXCommand& c){for(unsigned i=0;i<12;++i){int32_t v;if(!checked(floorQ(int64_t(m[i])*c.p[i/4],4096),v))return false;m[i]=v;}return true;}
inline bool matrixTranslateGX(Matrix& m,const GXCommand& c){for(unsigned j=0;j<4;++j){int64_t sum=0;for(unsigned i=0;i<3;++i)sum+=int64_t(c.p[i])*m[i*4+j];int32_t v;if(!checked(int64_t(m[12+j])+floorQ(sum,4096),v))return false;m[12+j]=v;}return true;}
class MatrixMachine {
 struct Slot{Matrix p{},v{};bool valid=false;};std::array<Slot,31> slots{};unsigned mode=0;
public:
 Matrix pos{},vec{},projection{};bool ready=false;
 explicit MatrixMachine(const GXRoot& r){mode=r.mode;pos=r.position;vec=r.vector;projection=r.projection;ready=(mode==1||mode==2)&&boundedMatrix(pos)&&boundedMatrix(vec)&&boundedMatrix(projection);if(ready)slots[0]={pos,vec,true};}
 bool apply(const GXCommand& c){if(!ready)return false;
  switch(c.op){
   case 0x10:if(c.count!=1||(c.p[0]&~3)||((c.p[0]&3)!=1&&(c.p[0]&3)!=2))return false;mode=unsigned(c.p[0]);return true;
   case 0x13:{if(c.count!=1)return false;uint32_t n=uint32_t(c.p[0]);if(n==0||n>=slots.size())return false;slots[n]={pos,vec,true};return true;}
   case 0x14:{if(c.count!=1)return false;uint32_t n=uint32_t(c.p[0]);if(n>=slots.size()||!slots[n].valid)return false;pos=slots[n].p;vec=slots[n].v;return true;}
   case 0x15:if(c.count!=1||c.p[0])return false;pos=identityMatrix();if(mode==2)vec=pos;return true;
   case 0x1b:return c.count==3&&matrixScaleGX(pos,c); // vector intentionally unchanged
   case 0x1c:return c.count==3&&matrixTranslateGX(pos,c)&&(mode!=2||matrixTranslateGX(vec,c));
   case 0x16:case 0x17:case 0x18:case 0x19:case 0x1a:{unsigned need=(c.op==0x16||c.op==0x18)?16:(c.op==0x17||c.op==0x19)?12:9;Matrix m{},n{};if(c.count!=need||!matrixLoad(c,m))return false;
    if(c.op<=0x17){pos=m;if(mode==2)vec=m;return true;}
    if(!matrixMul(m,pos,n))return false;pos=n;if(mode==2){if(!matrixMul(m,vec,n))return false;vec=n;}return true;}
   default:return false; // stack push/pop or unknown mode not proven by root capture
  }
 }
 bool point(const GXRoot& r,const std::array<int32_t,3>& raw,InputVertex& out)const{
  Matrix clip{};if(!ready||!matrixMul(pos,projection,clip))return false;
  for(unsigned j=0;j<4;++j){int64_t sum=int64_t(4096)*clip[12+j];for(unsigned k=0;k<3;++k)sum+=int64_t(raw[k])*clip[k*4+j];if(!checked(floorQ(sum,4096),out.clip[j]))return false;}
  if(r.raster.width!=256||r.raster.guestWide||r.inverseX>0x80000||r.inverseY>0x80000)return false;
  const auto& vp=r.raster.viewport;
  if((r.inverseX!=0x10000||r.inverseY!=0x10000)&&vp[0]==0&&vp[3]==0&&vp[4]>=256&&vp[5]>=191){const int64_t w=out.clip[3];if(!checked(floorQ((int64_t(out.clip[0])+w)*r.inverseX,65536)-w,out.clip[0])||!checked(floorQ((int64_t(out.clip[1])-w)*r.inverseY,65536)+w,out.clip[1]))return false;}
  return true;
 }
};
struct ProgramMetrics{unsigned vertices=0,polygons=0,culled=0,primitives=0;};
// Callback-free all-or-nothing producer. All data remains private; no I/O,
// no runtime device calls, no frame publication. Current live material and
// light state binds by independently matched local shape + primitive IDs.
inline bool replayProgram(const ProgramProof& p,const CurrentProof& c,const GXRoot& root,std::vector<Polygon>& output,ProgramMetrics& stats){
 output.clear();stats={};
 if(!p.localPackExact||!p.nativeProgramExact||!p.projectionExact||!p.lightingExact||p.character>1||p.pose>=60||p.repetitions<2||
   !p.commands||!p.commandCount||p.commandCount>8192||!p.wordCount||p.wordCount>8192||!p.shapeIds||!p.primitiveIds||!p.primitiveCount||p.primitiveCount>512||
   !c.allNativeBody||!c.rootExact||!c.shapeExact||!c.materialsLive||!c.guestCaptureAbsent||c.character!=p.character||c.primitiveCount!=p.primitiveCount||!c.bindings||
   !root.token||!root.owner||!root.clock||root.token!=c.token||root.clock!=c.clock||root.owner!=c.owner||root.stage!=c.stage||(root.stage&255u)>=7u||(root.stage>>8)>1u||
   root.raster.width!=256||root.raster.guestWide||root.raster.viewport[4]!=256||root.raster.viewport[5]!=192)return false;
 MatrixMachine matrix(root);if(!matrix.ready)return false;
 std::vector<Polygon> result;result.reserve(1024);std::vector<InputVertex> strip;strip.reserve(256);
 std::array<int32_t,3> raw{};bool rawSet=false,colorSet=false,uvSet=false;std::array<int16_t,2> uv{};std::array<uint8_t,3> color{};int mode=-1;unsigned words=0,primitive=0;
 const NativeBinding* bind=nullptr;
 auto poly=[&](std::array<unsigned,4> idx,unsigned n){InputVertex vs[4]{};for(unsigned i=0;i<n;++i){if(idx[i]>=strip.size())return false;vs[i]=strip[idx[i]];}Polygon q{};auto status=build(root.raster,vs,n,bind->attr,bind->tex,bind->palette,q);if(status==Result::Fallback)return false;
  ++stats.polygons;if(status==Result::Culled){++stats.culled;return true;}if(result.size()>=2048)return false;result.push_back(q);return true;};
 auto finish=[&](){if(strip.empty())return false;unsigned n=unsigned(strip.size());
  switch(mode){
   case 0:if(n%3)return false;for(unsigned i=0;i<n;i+=3)if(!poly({i,i+1,i+2,0},3))return false;break;
   case 1:if(n%4)return false;for(unsigned i=0;i<n;i+=4)if(!poly({i,i+1,i+2,i+3},4))return false;break;
   case 2:if(n<3)return false;for(unsigned i=2;i<n;++i)if(!poly(i%2?std::array<unsigned,4>{i-1,i-2,i,0}:std::array<unsigned,4>{i-2,i-1,i,0},3))return false;break;
   case 3:if(n<4||n%2)return false;for(unsigned i=3;i<n;i+=2)if(!poly({i-3,i-2,i,i-1},4))return false;break;
   default:return false;
  }return true;};
 for(unsigned i=0;i<p.commandCount;++i){const auto& cmd=p.commands[i];if(!cmd.count||cmd.count>16||words+cmd.count>8192)return false;words+=cmd.count;
  if(cmd.op>=0x10&&cmd.op<=0x1c){if(!matrix.apply(cmd))return false;continue;}
  if(cmd.op!=0x23&&cmd.count!=1)return false;uint32_t u=uint32_t(cmd.p[0]);
  if(cmd.op==0x40){if(mode!=-1||u>3||primitive>=p.primitiveCount)return false;bind=&c.bindings[primitive];if(bind->shape!=p.shapeIds[primitive]||bind->primitive!=p.primitiveIds[primitive]||bind->tex>>30||bind->shade.attr!=bind->attr)return false;mode=int(u);strip.clear();colorSet=uvSet=false;++primitive;continue;}
  if(cmd.op==0x41){if(mode<0||!bind||!finish())return false;mode=-1;bind=nullptr;++stats.primitives;continue;}
  if(cmd.op==0x20){if(mode<0)return false;for(unsigned j=0;j<3;++j)color[j]=uint8_t((u>>(5*j))&31);colorSet=true;continue;}
  if(cmd.op==0x21){if(mode<0||!bind)return false;std::array<int16_t,3> n{};for(unsigned j=0;j<3;++j)n[j]=int16_t(signBits(u>>(10*j),10));if(!shade(bind->shade,n,matrix.vec,color))return false;colorSet=true;continue;}
  if(cmd.op==0x22){if(mode<0)return false;uv={int16_t(signBits(u,16)),int16_t(signBits(u>>16,16))};uvSet=true;continue;}
  switch(cmd.op){
    case 0x23:if(cmd.count!=2)return false;raw={signBits(u,16),signBits(u>>16,16),signBits(cmd.p[1],16)};rawSet=true;break;
    case 0x24:for(unsigned j=0;j<3;++j)raw[j]=signBits(u>>(10*j),10)*64;rawSet=true;break;
    case 0x25:if(!rawSet)return false;raw[0]=signBits(u,16);raw[1]=signBits(u>>16,16);break;
    case 0x26:if(!rawSet)return false;raw[0]=signBits(u,16);raw[2]=signBits(u>>16,16);break;
    case 0x27:if(!rawSet)return false;raw[1]=signBits(u,16);raw[2]=signBits(u>>16,16);break;
    case 0x28:if(!rawSet)return false;for(unsigned j=0;j<3;++j)raw[j]=signBits(raw[j]+signBits(u>>(10*j),10),16);break;
    default:return false; // no cached texture/light addresses or unknown opcodes
  }
  if(mode<0||!bind||!rawSet||!colorSet||!uvSet||strip.size()>=8192||++stats.vertices>8192)return false;
  InputVertex v{};if(!matrix.point(root,raw,v))return false;v.color=color;v.uv=uv;strip.push_back(v);
 }
 if(words!=p.wordCount||mode!=-1||primitive!=p.primitiveCount||result.empty()||stats.polygons>2048)return false;
 output=std::move(result);return true;
}
}
