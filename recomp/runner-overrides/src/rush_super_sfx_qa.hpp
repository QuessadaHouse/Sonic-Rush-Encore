#pragma once
// Private Super Sonic SFX test: reuses the verified local cartridge's native
// Extra Zone sound effect sequences only. Nothing is extracted to disk.
#include "rush_jp_voice.hpp"
namespace rush_super_sfx_qa {
using namespace rush_jp_voice;
inline Bytes subfile(const Bytes& d,unsigned id) {
 require(magic(d,0,"SDAT"));const auto fat=u32(d,32);
 require(magic(d,fat,"FAT ")&&id<u32(d,fat+8));
 const auto a=u32(d,fat+12+16*id),n=u32(d,fat+16+16*id);
 return part(d,a,size_t(a)+n);
}
inline Bytes recover(const Bytes& dest,const Bytes& ex) {
 auto a=subfile(dest,4);const auto e=subfile(ex,4);
 require(magic(a,0,"SSAR")&&magic(e,0,"SSAR")&&magic(a,16,"DATA")&&magic(e,16,"DATA"));
 require(u32(a,8)==a.size()&&u32(e,8)==e.size()&&u32(a,28)==237&&u32(e,28)==237);
 const auto base=u32(a,24),eb=u32(e,24);
 require(base>=32+237*12&&base<=a.size()&&eb>=32+237*12&&eb<=e.size());
 for(unsigned cue:{166u,174u,187u}){
  const auto old=u32(a,32+12*cue),src=u32(e,32+12*cue);
  require(old<a.size()-base&&src<e.size()-eb&&old+3<=a.size()-base);
  require(a[base+old]==0x81&&a[base+old+2]==0xff&&e[eb+src]==0x81&&a[base+old+1]==e[eb+src+1]);
  size_t end=e.size()-eb;for(unsigned j=0;j<237;++j){const auto z=u32(e,32+12*j);if(z>src&&z<end)end=z;}
  require(end>src&&end-src<=64&&end-src>=4&&e[eb+end-1]==0xff);
  put(a,32+12*cue,uint32_t(a.size()-base));
  a.insert(a.end(),e.begin()+eb+src,e.begin()+eb+end);
 }
 put(a,8,uint32_t(a.size()));put(a,20,uint32_t(a.size()-16));
 const auto fat=u32(dest,32),fio=u32(dest,40),n=u32(dest,fat+8);
 require(magic(dest,fat,"FAT ")&&magic(dest,fio,"FILE")&&n>4&&n<100000);
 const auto first=u32(dest,fat+12);require(first%32==0&&first>=fio+12);
 Bytes out=part(dest,0,first);size_t prev=first;
 for(unsigned j=0;j<n;++j){
  const auto slot=fat+12+16*j,at=u32(dest,slot),len=u32(dest,slot+4);
  require(at>=prev&&at%32==0&&size_t(at)+len<=dest.size());prev=size_t(at)+len;
  align(out,32);put(out,slot,uint32_t(out.size()));
  if(j==4){put(out,slot+4,uint32_t(a.size()));out.insert(out.end(),a.begin(),a.end());}
  else out.insert(out.end(),dest.begin()+at,dest.begin()+at+len);
 }
 align(out,32);put(out,8,uint32_t(out.size()));put(out,44,uint32_t(out.size()-fio));put(out,fio+4,uint32_t(out.size()-fio));
 return out;
}
inline bool apply(Bytes& rom,const std::string& identity,std::string& error) {
 try{
  require(identity=="bc617530bb9b6e4179f2e54d7816c38676812dde");
  const auto fat=u32(rom,0x48),nf=u32(rom,0x4c)/8;require(nf>1995&&fat+8ull*nf<=rom.size());
  auto file=[&](unsigned id){return part(rom,u32(rom,fat+8*id),u32(rom,fat+8*id+4));};
  auto ex=file(1995);
  struct Patch{unsigned id;size_t start;Bytes bytes;};
  std::vector<Patch> changes;
  for(unsigned id:{1978u,1994u}){
   const auto at=u32(rom,fat+8*id),end=u32(rom,fat+8*id+4);
   auto b=recover(file(id),ex);require(b.size()>=end-at&&b.size()-(end-at)<=128&&at+b.size()<=rom.size());
   for(unsigned j=0;j<nf;++j)if(j!=id){const auto s=u32(rom,fat+8*j),z=u32(rom,fat+8*j+4);require(s<=z&&(s==z||z<=at||s>=at+b.size()));}
   changes.push_back({id,at,std::move(b)});
  }
  for(auto& c:changes){std::copy(c.bytes.begin(),c.bytes.end(),rom.begin()+c.start);put(rom,fat+8*c.id+4,uint32_t(c.start+c.bytes.size()));}
  return true;
 }catch(const std::exception& e){error=e.what();return false;}
}
}
