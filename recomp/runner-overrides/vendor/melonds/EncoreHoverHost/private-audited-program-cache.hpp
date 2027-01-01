#pragma once
// Local private cache reader. No path/file I/O: receives exact local bytes
// from caller. EXPECTED cache digest must be generated into a PRIVATE QA build
// only after complete audit with no missing poses. Never accept a loose env,
// supplied checksum, manifest claim, or a user mod as an oracle authorization.
#include "native-live-binding.hpp"
#include <cstring>
namespace encore_hover_mesh {
using Digest256=std::array<uint8_t,32>;
inline Digest256 sha256Private(const uint8_t* data,size_t size){
 const uint32_t K[64]={0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
 uint32_t h[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
 auto rr=[](uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));};
 auto block=[&](const uint8_t* p){uint32_t w[64];for(unsigned i=0;i<16;++i)w[i]=uint32_t(p[i*4])<<24|uint32_t(p[i*4+1])<<16|uint32_t(p[i*4+2])<<8|p[i*4+3];
   for(unsigned i=16;i<64;++i){uint32_t s0=rr(w[i-15],7)^rr(w[i-15],18)^(w[i-15]>>3),s1=rr(w[i-2],17)^rr(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;}
   uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],q=h[7];for(unsigned i=0;i<64;++i){uint32_t s1=rr(e,6)^rr(e,11)^rr(e,25),ch=(e&f)^((~e)&g),t1=q+s1+ch+K[i]+w[i],s0=rr(a,2)^rr(a,13)^rr(a,22),maj=(a&b)^(a&c)^(b&c),t2=s0+maj;q=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=q;};
 if(!data&&size)return {};size_t offset=0;for(;size-offset>=64;offset+=64)block(data+offset);uint8_t end[128]={};size_t rem=size-offset;for(size_t i=0;i<rem;++i)end[i]=data[offset+i];end[rem]=0x80;unsigned n=rem<56?64:128;uint64_t bits=uint64_t(size)*8;for(unsigned i=0;i<8;++i)end[n-1-i]=uint8_t(bits>>(8*i));block(end);if(n==128)block(end+64);Digest256 out{};for(unsigned i=0;i<8;++i)for(unsigned j=0;j<4;++j)out[i*4+j]=uint8_t(h[i]>>(24-j*8));return out;
}
class Reader {const uint8_t* p;size_t n,k=0;public:Reader(const uint8_t* data,size_t size):p(data),n(size){}bool get(void* dst,size_t m){if(m>n-k)return false;std::memcpy(dst,p+k,m);k+=m;return true;}bool u8(uint8_t& x){return get(&x,1);}bool u16(uint16_t& x){uint8_t a[2];if(!get(a,2))return false;x=uint16_t(a[0]|uint16_t(a[1])<<8);return true;}bool u32(uint32_t& x){uint8_t a[4];if(!get(a,4))return false;x=uint32_t(a[0])|uint32_t(a[1])<<8|uint32_t(a[2])<<16|uint32_t(a[3])<<24;return true;}bool done()const{return k==n;}};
class PrivateAuditedProgramCache {
 struct Frame {std::vector<GXCommand> commands;std::vector<uint16_t> shapes,primitives;unsigned repetitions=0,words=0;};
 std::array<Frame,60> frames{};std::vector<StockShape> stock;unsigned character=0;bool valid=false;
public:
 void invalidate(){valid=false;stock.clear();for(auto& f:frames)f={};}
 const std::vector<StockShape>* stockShapes()const{return valid?&stock:nullptr;}
 bool view(unsigned pose,ProgramProof& out)const{out={};if(!valid||pose>=60)return false;const auto& f=frames[pose];out.commands=f.commands.data();out.commandCount=unsigned(f.commands.size());out.wordCount=f.words;out.shapeIds=f.shapes.data();out.primitiveIds=f.primitives.data();out.primitiveCount=unsigned(f.shapes.size());out.character=character;out.pose=pose;out.repetitions=f.repetitions;out.localPackExact=out.nativeProgramExact=out.projectionExact=out.lightingExact=true;return true;}
 // actualPack is the user's already validated existing local pack bytes. Both
 // expected digests below MUST be compiled from prior complete private audit.
 bool load(const uint8_t* bytes,size_t n,const uint8_t* actualPack,size_t packN,unsigned expectedChar,const Digest256& packDigest,const Digest256& cacheDigest){
  invalidate();if(!bytes||n<48||n>16*1024*1024||!actualPack||expectedChar>1||(expectedChar?124580u:114876u)!=packN||sha256Private(bytes,n)!=cacheDigest||sha256Private(actualPack,packN)!=packDigest)return false;
  Reader r(bytes,n);uint8_t magic[4];uint32_t version=0,cc=0,poses=0,shapes=0;Digest256 local{};if(!r.get(magic,4)||std::memcmp(magic,"MXP2",4)||!r.u32(version)||version!=2||!r.u32(cc)||cc!=expectedChar||!r.u32(poses)||poses!=60||!r.get(local.data(),32)||local!=packDigest||!r.u32(shapes)||shapes!=(cc?14u:11u))return false;
  character=cc;stock.reserve(shapes);
  for(unsigned i=0;i<shapes;++i){uint32_t count=0;if(!r.u32(count)||!count||count>8192){invalidate();return false;}StockShape shp;shp.words.reserve(count);bool inside=false;
   for(unsigned j=0;j<count;++j){GeometryWord w;if(!r.u32(w.op)||!r.u32(w.value)||!geometryOp(w.op)){invalidate();return false;}if(w.op==0x40){if(inside||w.value>3){invalidate();return false;}inside=true;++shp.primitives;}else if(w.op==0x41){if(!inside||w.value){invalidate();return false;}inside=false;}shp.words.push_back(w);}
   if(inside||!shp.primitives||shp.primitives>512){invalidate();return false;}stock.push_back(std::move(shp));}
  for(unsigned i=0;i<60;++i){uint32_t pose=0,reps=0,commands=0,words=0,binds=0;if(!r.u32(pose)||pose!=i||!r.u32(reps)||reps<2||!r.u32(commands)||!commands||commands>8192||!r.u32(words)||!words||words>8192||!r.u32(binds)||!binds||binds>512){invalidate();return false;}auto& f=frames[i];f.repetitions=reps;f.words=words;f.shapes.reserve(binds);f.primitives.reserve(binds);f.commands.reserve(commands);
   for(unsigned j=0;j<binds;++j){uint16_t shape=0,prim=0;if(!r.u16(shape)||!r.u16(prim)||shape>=stock.size()||prim>=stock[shape].primitives){invalidate();return false;}f.shapes.push_back(shape);f.primitives.push_back(prim);}
   unsigned sum=0,nb=0;for(unsigned j=0;j<commands;++j){GXCommand c;uint16_t reserved=0;if(!r.u8(c.op)||!r.u8(c.count)||!c.count||c.count>16||!r.u16(reserved)||reserved||sum+c.count>words){invalidate();return false;}sum+=c.count;
    if(!geometryOp(c.op)&&c.op!=0x20&&(c.op<0x10||c.op>0x1c)){invalidate();return false;}if(c.op==0x40)++nb;for(unsigned k=0;k<c.count;++k){uint32_t raw=0;if(!r.u32(raw)){invalidate();return false;}std::memcpy(&c.p[k],&raw,4);}f.commands.push_back(c);}
   if(sum!=words||nb!=binds){invalidate();return false;}}
  if(!r.done()){invalidate();return false;}valid=true;return true;
 }
};
}
