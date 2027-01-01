#pragma once
// PRIVATE QA ONLY: validated Leaf Storm Act 1 Sonic checkpoint, not a release feature.
// Retargeted models produced locally using MIT SanicSlopball/SonicRushTrilogy.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <array>
#include <cstdlib>
#include "state.h"
#include "vram.h"
#include "rush_mod_skin.hpp"
bool rush_super_shadow_qa(const uint8_t*, size_t, const uint8_t*, size_t);
bool rush_super_stage_draw_shadow_qa(const uint8_t*, size_t, const uint8_t*, size_t, uint32_t);
bool rush_super_hover_shadow_qa(const uint8_t*,size_t,const uint8_t*,size_t);
bool rush_super_hover_joint_shadow_qa(const uint8_t*,size_t);
extern "C" uint32_t rush_hover_prov_begin_qa(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern "C" uint32_t rush_hover_prov_alt_begin_qa(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern "C" void rush_hover_prov_end_qa(uint32_t,bool);
extern "C" uint32_t rush_super_boss_fx_begin_qa(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
namespace encore_super_poc {
class Visual {
 struct Patch { unsigned bank, off; uint32_t address; bool palette; uint8_t cnt; std::vector<uint8_t> before, after; };
 std::vector<Patch> patches;
 std::vector<uint8_t> backup;
 uint32_t object=0,model=0,record=0,anim=0,originalSize=0,owner=0;
 uint32_t nativeMaterials=0,spinOffset=0,resourceFileSize=0,shadowRecord=0;
 uint8_t character=0;
 // Private normal boss: substitute only renderer-owned flattened texture snapshots.
 bool bossOverlayOnly=false;
 // Native RenderObj remains stock. The shadow clone belongs only to one
 // exact inner NNS draw and is immutable until that draw returns, even if
 // the scheduler yields between host video frames.
 static constexpr uint32_t drawClone=0x0e00f000u;
 uint32_t pendingBase=0,pendingActor=0,pendingModel=0;
 std::vector<uint32_t> materialSources;
 unsigned drawn=0;
 bool spinPatchesReady=false;
 // Opt-in private render-only hover. Never alter the native player action,
 // joint resource, transform state, velocity, collision or result animation.
 bool hoverReady=false,hoverWalking=false;
 uint32_t hoverStart=0,hoverClock=0;
 unsigned hoverDraws=0;
 // Private experiment: alternate draw is permitted only after the ordinary
 // native joint evaluator completed in this exact stage tick/owner/frame.
 // If the game has one draw per tick, this fails closed (no visual override).
 bool hoverFreshOnly=false,hoverFreshTrace=false;
 bool hoverProbeReady=false;uint32_t hoverProbeToken=0;
 struct NativeDrawStamp {
  std::array<uint32_t,9> key{};
  bool valid=false;
  bool operator==(const NativeDrawStamp& r)const{return valid&&r.valid&&key==r.key;}
 } nativeDrawStamp{},pendingNativeStamp{};
 unsigned hoverEligibleDraws=0,hoverNativeDraws=0,hoverFreshDraws=0;
 uint32_t hoverLastDrawClock=0;

 std::array<uint8_t,6*48> hoverSigs{};
 static constexpr uint32_t hoverModel=0x0e010000u,hoverAnim=0x0e019000u,hoverJoint=0x0e01e000u;
 struct Profile {
  uint32_t fileSize,bodySize,spinOffset,spinSize,spinNodes,stockMats,firstMat,blobSize,bodyBytes,superMats,copyCount,shadowRecord;
  const char* blob;
 };
 static constexpr Profile Sonic{121080,68072,68168,11288,21,6,0x8c8,114876,29920,7,7,0x0e008000u,"sr_super_son.bin"};
 static constexpr Profile Blaze{129908,73208,73304,8172,7,9,0x95c,124580,34840,10,5,0x0e00a000u,"sr_super_blz.bin"};
 static uint32_t read(uint32_t a){return bus_device_read32(9,a);}
 static void write(uint32_t a,uint32_t v){bus_device_write32(9,a,v);}
 static bool range(uint32_t a,uint32_t n){return a>=0x02000000u && a<=0x02400000u && n<=0x02400000u-a;}
 static uint32_t get(const std::vector<uint8_t>& b,size_t p){uint32_t v;std::memcpy(&v,&b[p],4);return v;}
 static void put(std::vector<uint8_t>& b,size_t p,uint32_t v){std::memcpy(&b[p],&v,4);}
 static uint32_t crc(const uint8_t* p,size_t n){
  uint32_t c=~0u;
  for(size_t i=0;i<n;++i){c^=p[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1)?0xedb88320u:0u);}
  return ~c;
 }
 bool prepareHover(const std::vector<uint8_t>& b,size_t p,const std::vector<uint32_t>& sources,uint8_t selected,uint32_t file,bool probeOnly=false){
  if(!probeOnly&&!std::getenv("RUSH_SUPER_QA_HOVER"))return false;
  if(p+8>b.size()||get(b,p)!=0x314d4e41u||get(b,p+4)!=19096)return false;
  p+=8;
  if(p+19096+4+hoverSigs.size()>b.size()||crc(b.data()+p,19096)!=0xe805f3b5u||get(b,p)!=0x4341004au||get(b,p+4)!=0x0024003cu)return false;
  const auto* animData=b.data()+p;p=(p+19096+3)&~size_t(3);
  if(get(b,p)!=6)return false;p+=4;
  if(crc(b.data()+p,hoverSigs.size())!=(selected?0x6d38317cu:0x8ada7a98u))return false;
  std::copy_n(b.data()+p,hoverSigs.size(),hoverSigs.data());p+=hoverSigs.size();
  const uint32_t modelSize=selected?34912u:29968u;
  if(p+8+modelSize+4+sources.size()*8>b.size()||get(b,p)!=0x324c444du||get(b,p+4)!=modelSize)return false;
  p+=8;
  if(crc(b.data()+p,modelSize)!=(selected?0x367a684au:0xf096256fu))return false;
  std::vector<uint8_t> body(b.begin()+p,b.begin()+p+modelSize);p=(p+modelSize+3)&~size_t(3);
  if(get(body,0)!=modelSize||body[23]!=36||body[24]!=sources.size()||get(b,p)!=sources.size())return false;p+=4;
  const auto& spec=selected?Blaze:Sonic;
  for(auto source:sources){
   const uint32_t to=get(b,p),from=get(b,p+4);p+=8;
   if(source>=spec.stockMats||to>modelSize-36||from!=spec.firstMat+44u*source)return false;
   const uint32_t alpha=(selected==1&&from==0xa0cu)?0x20000000u:0u;
   put(body,to+20,read(file+from+20)|alpha);put(body,to+24,read(file+from+24));
   put(body,to+28,(get(body,to+28)&0xffff0000u)|(read(file+from+28)&0xffffu));
   put(body,to+32,read(file+from+32));
  }
  if(probeOnly)return true; // validated private resource, no alternate shadow installed
  return rush_super_hover_shadow_qa(body.data(),body.size(),animData,19096);
 }
 NativeDrawStamp stampNativeDraw(uint32_t base)const{
  NativeDrawStamp stamp;
  const uint32_t j=read(base+0x10),cache=read(base+0x34);
  if(!range(j,0x64)||(j&3u)||!range(cache,36*0x58)||(cache&3u))return stamp;
  stamp.key={owner,read(0x022c4580u),read(0x022c457cu),base,model,j,read(j),read(j+8),cache};
  stamp.valid=true;return stamp;
 }
 static bool boostFlightOnly(){const char* p=std::getenv("RUSH_SUPER_QA_HOVER_HOST_BOOST_ONLY");return p&&p[0]=='1'&&!p[1];}
 bool boostFlightEligible(unsigned gait)const{
  // The original Extra flight loop is a presentation replacement only for
  // actual top-speed ground Super Boost. Ordinary walk/idle, spin, airborne
  // dash, tricks, stomp, damage, gimmicks and result use native animation.
  const uint32_t stage=read(0x022c457cu),flags=read(owner+0x58),status=read(owner+0x32c);
  return gait>=5&&gait<=6&&read(0x022c4570u)==0u&&(stage&255u)<7u&&((stage>>8)&255u)<2u&&
   read(0x0236ac60u)==owner&&bus_debug_read8(9,owner)==1u&&bus_debug_read8(9,owner+0x324)==character&&
   read(owner+0x68)==0x0234aec8u&&!(flags&0x10u)&&(status&0x80u)&&
   !(status&(0x2u|0x40u|0x400u|0x100000u|0x200000u|0x1000000u))&&
   !read(owner+0x3e8)&&!(read(owner+0x60u)&0x000f0000u)&&!(read(owner+0x330u)&0x1000u)&&!(read(owner+0x54u)&4u);
 }
 uint32_t nativeWalkJoint(uint32_t base,unsigned* gait=nullptr)const{
  const uint32_t j=read(base+0x10),archive=read(owner+0x270);
  if(!range(j,0x64)||(j&3u))return 0;
  const uint32_t resource=read(j+8);
  if(!range(archive,349432)||read(archive)!=0x30414342u||read(archive+8)!=349432||
     !range(resource,48)||resource<archive||resource-archive>349432-48||
     read(j+0xc)!=0x020278a8u||read(j+0x10)||read(j+0x14)||(read(j+0x18)&0xffffu)!=0x247fu)return 0;
  std::array<uint8_t,48> sig{};if(!bus_debug_copy(9,resource,sig.data(),48))return 0;
  bool match=false;for(unsigned i=0;i<6;++i)if(!std::memcmp(sig.data(),hoverSigs.data()+i*48,48)){match=true;if(gait)*gait=i+1;break;}
  if(!match)return 0;
  for(unsigned i=0;i<36;++i){const uint32_t a=j+0x1a+2*i;
   const uint32_t v=(read(a&~3u)>>((a&2u)*8))&0xffffu;if(v!=0x100u+i)return 0;}
  return j;
 }
 bool drawHover(std::vector<uint8_t>& ro,uint32_t base,uint32_t& selectedFrame,bool& started){
  if(!hoverReady)return false;
  const auto reject=[&](){hoverWalking=false;return false;};
  const uint32_t j=nativeWalkJoint(base);if(!j)return reject();
  std::vector<uint8_t> joint(0x64);if(!bus_debug_copy(9,j,joint.data(),uint32_t(joint.size())))return reject();
  // Use the native stage clock; unchanged while paused; restart the visual
  // loop only when entering a verified walking animation or after reset.
  const bool first=!hoverWalking||hoverClock<hoverStart;
  const uint32_t start=first?hoverClock:hoverStart;
  const uint32_t frame=(hoverClock-start)%60u;
  put(joint,0,frame<<12);put(joint,8,hoverAnim);
  if(!rush_super_hover_joint_shadow_qa(joint.data(),joint.size()))return reject();
  put(ro,4,hoverModel);put(ro,0x10,hoverJoint);
  // Native NNS node handler 02024104 uses pJntAnmResult+0x58*node if
  // non-null; its supported NULL branch 0202412C uses context+0x12c scratch.
  // Force the latter for the visual-only alternate animation, never overwrite
  // the guest's native matrix cache used by other action processing.
  put(ro,0x34,0);
  hoverWalking=true;hoverStart=start;selectedFrame=frame;started=first;return true;
 }
 static std::vector<uint8_t> snapshot(uint32_t a,size_t n){
  std::vector<uint8_t> r(n); for(size_t i=0;i<n;++i)r[i]=bus_debug_read8(9,a+uint32_t(i));return r;
 }
 static void copy(uint32_t a,const std::vector<uint8_t>& b){
  for(size_t i=0;i+4<=b.size();i+=4)write(a+uint32_t(i),get(b,i));
 }
 static bool mapping(bool pal,uint32_t adr,uint32_t size,unsigned& bank,unsigned& off){
  unsigned hits=0;
  for(unsigned i=pal?4:0;i<(pal?7:4);++i){
   unsigned c=nds_vramcnt(i);if((c&0x87)!=0x83)continue;
   unsigned base=0,cap=0;
   if(!pal){base=((c>>3)&3)*0x20000u;cap=0x20000u;}
   else if(i==4){cap=0x10000u;}
   else{unsigned ofs=(c>>3)&7;base=((ofs&1)+((ofs&2)<<1))*0x4000u;cap=0x4000u;}
   if(adr>=base && adr-base<cap && size<=cap-(adr-base)){++hits;bank=i;off=adr-base;}
  }return hits==1;
 }
 bool plan(bool pal,uint32_t a,const std::vector<uint8_t>& b){
  if(b.empty())return true;
  unsigned bank=0,off=0;if(!mapping(pal,a,uint32_t(b.size()),bank,off))return false;
  for(auto& x:patches)if(x.bank==bank && off<x.off+x.after.size() && x.off<off+b.size())return false;
  auto* ptr=nds_vram_bank_data(bank);if(!ptr)return false;
  patches.push_back({bank,off,a,pal,nds_vramcnt(bank),std::vector<uint8_t>(ptr+off,ptr+off+b.size()),b});
  return true;
 }
 // Match the three spin palette rows to their precise native allocations.
 // Keep spin00, existing fire colours, texels, alpha and all whites unchanged.
 // The replacement reds/pinks are sampled from the original Extra body.
 bool planBlazeSpin(uint32_t file) {
  const size_t start=patches.size();
  const auto fail=[&](){patches.resize(start);return false;};
  struct Row { uint32_t mat,fmt,palette;std::array<uint16_t,16> stock;std::array<uint16_t,16> mapped; };
  static constexpr Row rows[]={
   {0x12210u,1u,1u,{0x4415,0x580e,0x6fdf,0x439f,0x033f,0x53bf,0x0b7f,0x379f,0x3fbf,0x029f,0x01bf,0x001d,0x7fff,0x7fff,0x7fff,0x7fff},
    {0x35be,0x0010,0x6fdf,0x439f,0x033f,0x53bf,0x0b7f,0x379f,0x3fbf,0x029f,0x01bf,0x001d,0x7fff,0x7fff,0x7fff,0x7fff}},
   {0x12268u,3u,2u,{0x001d,0x011f,0x01bf,0x029f,0x273f,0x281a,0x3fbf,0x4415,0x481a,0x580e,0x5bdf,0x7fff,0x7fff,0x7fff,0x7fff,0x7fff},
    {0x001d,0x011f,0x01bf,0x029f,0x273f,0x281a,0x3fbf,0x35be,0x421e,0x0010,0x5bdf,0x7fff,0x7fff,0x7fff,0x7fff,0x7fff}},
   {0x1223cu,1u,3u,{0x4415,0x580e,0x1dbf,0x06bf,0x0c7f,0x1dbf,0x08bb,0x00ff,0x4019,0x4019,0x0c7f,0x7fff,0x7fff,0x7fff,0x7fff,0x7fff},
    {0x35be,0x0010,0x1dbf,0x06bf,0x0c7f,0x1dbf,0x08bb,0x00ff,0x421e,0x421e,0x0c7f,0x7fff,0x7fff,0x7fff,0x7fff,0x7fff}}
  };
  for(const auto& row:rows) {
   const uint32_t tx=read(file+row.mat+20), adr=(read(file+row.mat+28)&0xffffu)*16u;
   unsigned bank=0,off=0;
   if(((tx>>26)&7)!=row.fmt || !mapping(true,adr,32,bank,off)) return fail();
   const auto* raw=nds_vram_bank_data(bank);if(!raw)return fail();
   // Native Night Carnival lighting observed from all 48 stock colors:
   // identity, RGB555 +4,+2,-2, or saturated red and +8,-8. All mapped
   // replacement reds also saturate in that last proven variant. Preserve bit15.
   auto tint=[](uint16_t c,unsigned style){if(!style)return c;
      const int r=style==2?31:std::clamp(int(c&31)+4,0,31);
      const int g=std::clamp(int((c>>5)&31)+(style==2?8:2),0,31);
      const int b=std::clamp(int((c>>10)&31)-(style==2?8:2),0,31);
      return uint16_t((c&0x8000u)|r|(g<<5)|(b<<10));};
   std::array<uint16_t,16> expectedStock{},replacement{};bool exact=false;unsigned style=0;
   for(;style<3;++style){
    for(unsigned j=0;j<16;++j){
     // Exact native original row corresponds to Blaze spin01/02/03. Only a
     // successfully verified data-only skin's committed RGB rule can change
     // the expected ordinary source; the Burning replacement remains original.
     expectedStock[j]=tint(rush_mod_skin::authorizedBlazeSpinColor(row.palette,j,row.stock[j]),style);
     replacement[j]=tint(row.mapped[j],style);
    }
    if(!std::memcmp(raw+off,expectedStock.data(),32)||!std::memcmp(raw+off,replacement.data(),32)){exact=true;break;}
   }
   if(!exact)return fail();
   std::vector<uint8_t> next(32);std::memcpy(next.data(),replacement.data(),32);
   if(!plan(true,adr,next))return fail();
   // Fully recognized retained transformed rows restore only their exact stock
   // counterpart. No partial matches, guesses, or edits to other palette data.
   std::memcpy(patches.back().before.data(),expectedStock.data(),32);
   if(style){static bool noted[3]={};if(!noted[style]){noted[style]=true;fprintf(stderr,"[SUPER_VISUAL] verified native Blaze spin tint style=%u\n",style);}}
  }
  return true;
 }
 bool resourceOwner(uint32_t actor)const{
  if(owner!=actor||!range(object,0x38)||!range(actor,0x420)||read(0x0236ac60u)!=actor||
     bus_debug_read8(9,0x022c4560u)!=character||bus_debug_read8(9,actor+0x324u)!=character||
     read(actor+0x26c)!=model-96||read(model)!=originalSize||
     !range(model-96,resourceFileSize)||read(model-96+8)!=resourceFileSize)return false;
  const auto current=read(object);
  return current==model||current==model-96u+spinOffset;
 }
 bool stillOwner(uint32_t actor)const{return resourceOwner(actor)&&read(object)==model;}
public:
 bool active()const{return owner!=0;}
 bool drawPending()const{return pendingBase!=0;}
 bool ownsStageActor(uint32_t actor)const{return resourceOwner(actor);}
 bool begin(uint32_t actor,bool bossOverlay=false){
  if(active() || drawPending() || !range(actor,0x400) || read(actor+0x68)<0x02340000u || read(actor+0x68)>=0x02360000u)return false;
  const uint8_t selected=bus_debug_read8(9,0x022c4560u);
  if(selected>1 || read(0x0236ac60u)!=actor || bus_debug_read8(9,actor+0x324u)!=selected)return false;
  const auto& spec=selected==1?Blaze:Sonic;
  // The native action can be using the ball's distinct MDL at the time
  // Select is pressed. The actual stock BMD owner remains actor+26c.
  const uint32_t ro=actor+0x1c8,file=read(actor+0x26c),md=file+96,spin=file+spec.spinOffset;
  if(!range(file,spec.fileSize)||read(file)!=0x30444d42u||read(file+8)!=spec.fileSize||
     read(md)!=spec.bodySize||bus_debug_read8(9,md+23)!=36||bus_debug_read8(9,md+24)!=spec.stockMats||
     read(spin)!=spec.spinSize||bus_debug_read8(9,spin+23)!=spec.spinNodes||bus_debug_read8(9,spin+24)!=4||
     bus_debug_read8(9,spin+25)!=5)return false;
  const uint32_t nativeModel=read(ro);const bool ball=nativeModel==spin;
  if(nativeModel!=md&&!ball)return false;
  const uint32_t rm=read(ro+0x34),an=read(ro+4);
  // Never read a body-sized cache from the ball's four-material allocation.
  // The draw hook obtains the fresh body records when the native body returns.
  if(!range(rm,(ball?4u:spec.stockMats)*56u)||!range(md,spec.bodySize))return false;
  FILE* f=fopen(spec.blob,"rb");if(!f)return false;
  std::vector<uint8_t> b(spec.blobSize); const bool ok=fread(b.data(),1,b.size(),f)==b.size() && fgetc(f)==EOF;fclose(f);
  if(!ok||get(b,0)!=0x4d535253u||get(b,4)!=1||get(b,8)!=96||get(b,12)!=spec.bodyBytes)return false;
  std::vector<uint8_t> next(b.begin()+16,b.begin()+16+spec.bodyBytes);
  if(get(next,0)!=spec.bodyBytes||next[23]!=36||next[24]!=spec.superMats)return false;
  size_t p=16+spec.bodyBytes; const unsigned count=get(b,p);p+=4; std::vector<uint8_t> records(2048,0);
  if(count!=spec.superMats)return false;
  std::vector<uint32_t> sources;
  for(unsigned i=0;i<count;++i){
   const uint32_t to=get(b,p),from=get(b,p+4);p+=8;
   if(to>next.size()-36 || from<spec.firstMat || from+36>=spec.bodySize+96)return false;
   const unsigned originalIndex=(from-spec.firstMat)/44u;
   if(originalIndex>=spec.stockMats||from!=spec.firstMat+44u*originalIndex)return false;
   sources.push_back(originalIndex);
   if(!ball){const auto nativeRecord=snapshot(rm+56u*originalIndex,56u);
    std::copy(nativeRecord.begin(),nativeRecord.end(),records.begin()+56u*i);}
   // Extra Burning Blaze eye/flame atlas declares colour index 0 transparent.
   // Native stage Blaze eye does not; retain the exact Extra alpha bit in
   // both the shadow material and its remapped 56-byte cache record.
   const uint32_t extraAlpha=(selected==1 && from==0xa0cu)?0x20000000u:0u;
   put(next,to+20,read(file+from+20)|extraAlpha);put(next,to+24,read(file+from+24));
   if(extraAlpha)put(records,56u*i+0x10u,get(records,56u*i+0x10u)|extraAlpha);
   const uint32_t flags=(get(next,to+28)&0xffff0000u)|(read(file+from+28)&0xffffu);
   put(next,to+28,flags);put(next,to+32,read(file+from+32));
  }
  patches.clear();const unsigned nc=get(b,p);p+=4;
  if(nc!=spec.copyCount)return false;
  for(unsigned i=0;i<nc;++i){
   if(p+16>b.size())return false;
   const uint32_t mat=get(b,p),fmt=get(b,p+4),nt=get(b,p+8),np=get(b,p+12);p+=16;
   if(mat>spec.fileSize-36 || nt>b.size()-p||np>b.size()-p-nt)return false;
   if(selected==1){
    // Each exact Blaze body copy must fit its original TEX0 index/palette slot.
    const uint32_t bodyMat[]={0x9e0u,0x988u,0xa0cu,0xa90u,0x95cu};
    const uint32_t texBytes[]={8192u,2048u,8192u,8192u,8192u};
    const uint32_t palBytes[]={32u,16u,32u,16u,32u};
    if(i>=5 || mat!=bodyMat[i] || fmt!=3 || nt!=texBytes[i] || np!=palBytes[i])return false;
   }
   const uint32_t tx=read(file+mat+20),pl=read(file+mat+28)&0xffffu;
   if(((tx>>26)&7)!=fmt)return false;
   const std::vector<uint8_t> tex(b.begin()+p,b.begin()+p+nt);p+=nt;
   const std::vector<uint8_t> pal(b.begin()+p,b.begin()+p+np);p=(p+np+3)&~size_t(3);
   if(!plan(false,(tx&0xffffu)*8,tex)||!plan(true,pl*(fmt==2?8u:16u),pal)){
    patches.clear();fprintf(stderr,"[SUPER_VISUAL] VRAM binding refused mat=%x fmt=%u tx=%x pl=%x\n",mat,fmt,tx,pl);return false;
   }
  }
  spinPatchesReady=selected!=1||planBlazeSpin(file);
  if(!spinPatchesReady)fprintf(stderr,"[SUPER_VISUAL] Blaze spin palette deferred (body ready)\n");
  // Dedicated private shadow resource: keep the original BMD0 and all native
  // references intact rather than substituting data in the guest heap.
  
  if(!rush_super_shadow_qa(next.data(),next.size(),records.data(),records.size()))return false;
  const char* probeValue=std::getenv("RUSH_SUPER_QA_HOVER_PROVENANCE");const bool probe=probeValue&&probeValue[0]=='1'&&probeValue[1]==0;
  hoverProbeReady=probe&&prepareHover(b,p,sources,selected,file,true);hoverProbeToken=0;
  hoverReady=!probe&&prepareHover(b,p,sources,selected,file);hoverWalking=false;hoverStart=hoverClock=hoverDraws=0;
  hoverFreshOnly=hoverReady&&std::getenv("RUSH_SUPER_QA_HOVER_FRESH_CACHE");
  hoverFreshTrace=hoverReady&&std::getenv("RUSH_SUPER_QA_HOVER_FRESH_TRACE");
  nativeDrawStamp={};pendingNativeStamp={};hoverEligibleDraws=hoverNativeDraws=hoverFreshDraws=hoverLastDrawClock=0;
  materialSources=std::move(sources);drawn=0;
  // Never change the stock render object here: a video-frame boundary can
  // interrupt native NNS draw-context construction or SBC execution.
  bossOverlayOnly=bossOverlay;
  if(!bossOverlayOnly)for(auto& x:patches)std::memcpy(nds_vram_bank_data(x.bank)+x.off,x.after.data(),x.after.size());
  if(!bossOverlayOnly)nds_vram_note_capture_write();
  owner=actor;object=ro;model=md;record=rm;anim=an;originalSize=spec.bodySize;
  nativeMaterials=spec.stockMats;spinOffset=spec.spinOffset;resourceFileSize=spec.fileSize;shadowRecord=spec.shadowRecord;character=selected;
  if(bossOverlayOnly){nds_vram_note_capture_write();fprintf(stderr,"[SUPER_BOSS_VISUAL] native VRAM untouched; renderer overlay only\n");}
  fprintf(stderr,"[SUPER_VISUAL] activated model=%08x char=%u materials=%u patches=%zu spin=%u\n",md,unsigned(character),spec.superMats,patches.size(),unsigned(ball));return true;
 }
 // Native draw hook at 02024E70, before setup reads model dictionaries.
 // R1 is the actual render object (actor+1c4), not the outer AnimatorMDL.
 bool draw(unsigned* regs,uint32_t bossFxSerial=0){
  if(!active()||drawPending()||!regs||(regs[14]!=0x02024dc0u&&regs[14]!=0x02024ddcu))return false;
  const uint32_t base=regs[1];
  if(base!=owner+0x1c4u||!stillOwner(owner)||read(base+4)!=model||
     read(base+0x20)||read(base+0x28)||read(base+0x30))return false;
  const uint32_t nativeRecord=read(base+0x38);
  if(!range(nativeRecord,nativeMaterials*56)||materialSources.size()!=(character?Blaze.superMats:Sonic.superMats))return false;
  std::vector<uint8_t> ro(0x54),records(materialSources.size()*56);
  if(!bus_debug_copy(9,base,ro.data(),uint32_t(ro.size())))return false;
  for(size_t i=0;i<materialSources.size();++i){
   const uint32_t source=materialSources[i];if(source>=nativeMaterials)return false;
   if(!bus_debug_copy(9,nativeRecord+56*source,records.data()+56*i,56))return false;
   if(character==1&&source==4)put(records,56*i+0x10,get(records,56*i+0x10)|0x20000000u);
  }
  put(ro,4,0x0e000000u);put(ro,8,0);put(ro,0x38,shadowRecord);
  uint32_t hoverFrame=0;bool hoverStarted=false,hoverChosen=false;
  NativeDrawStamp thisStamp{};
  if(hoverReady){
   hoverClock=read(0x022c4580u);
   if(hoverFreshOnly||hoverFreshTrace)thisStamp=stampNativeDraw(base);
   const bool fresh=thisStamp==nativeDrawStamp;
   ++hoverEligibleDraws;
   if(!hoverFreshOnly||fresh){
    if(hoverFreshOnly&&hoverWalking&&hoverClock!=hoverLastDrawClock&&hoverClock-hoverLastDrawClock>1u)hoverWalking=false;
    hoverChosen=drawHover(ro,base,hoverFrame,hoverStarted);
    if(hoverChosen){hoverLastDrawClock=hoverClock;if(fresh)++hoverFreshDraws;}
   }
   if(hoverFreshTrace&&thisStamp.valid&&(fresh||hoverEligibleDraws<20))
    std::fprintf(stderr,"[SUPER_HOVER_FRESH] actor=%08x clock=%u joint=%08x frame=%08x resource=%08x cache=%08x fresh=%u alternate=%u\n",owner,hoverClock,thisStamp.key[5],thisStamp.key[6],thisStamp.key[7],thisStamp.key[8],unsigned(fresh),unsigned(hoverChosen));
  }
  if(!rush_super_stage_draw_shadow_qa(ro.data(),ro.size(),records.data(),records.size(),shadowRecord)){
   if(hoverChosen)hoverWalking=false;return false;
  }
  pendingNativeStamp=hoverReady&&!hoverChosen?thisStamp:NativeDrawStamp{};
  pendingBase=base;pendingActor=owner;pendingModel=model;regs[1]=drawClone;
  if(bossOverlayOnly&&bossFxSerial){
   hoverProbeToken=rush_super_boss_fx_begin_qa(owner,read(0x022c4580u),read(0x022c457cu)&0xffffu,character,model,bossFxSerial);
  }else if(!bossOverlayOnly&&hoverProbeReady&&!hoverChosen){
   unsigned gait=0;const uint32_t j=nativeWalkJoint(base,&gait);
   const bool boostOnly=boostFlightOnly(),eligible=j&&(!boostOnly||boostFlightEligible(gait));
   if(eligible){hoverProbeToken=rush_hover_prov_begin_qa(owner,read(0x022c4580u),read(0x022c457cu),character,read(j+8),model);
    if(boostOnly&&hoverProbeToken)std::fprintf(stderr,"[HOVER_BOOST_ELIGIBLE] t=%u char=%u gait=%u owner=%08x clock=%u flags=%08x status=%08x cb=%08x\n",hoverProbeToken,unsigned(character),gait,owner,read(0x022c4580u),read(owner+0x58),read(owner+0x32c),read(owner+0x68));
   }
  }
  if(hoverChosen){const char* matrixOracle=std::getenv("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE");if(matrixOracle&&matrixOracle[0]=='1'&&matrixOracle[1]==0)hoverProbeToken=rush_hover_prov_alt_begin_qa(owner,read(0x022c4580u),read(0x022c457cu),character,hoverAnim,hoverModel,hoverFrame);
   if(hoverStarted||hoverDraws==0)std::fprintf(stderr,"[SUPER_HOVER_DRAW] verified walk actor=%08x char=%u frame=%u\n",owner,unsigned(character),hoverFrame);++hoverDraws;}
  if(drawn++==0)std::fprintf(stderr,"[SUPER_DRAW] immutable native draw clone actor=%08x char=%u\n",owner,unsigned(character));
  return true;
 }
 // Native inner draw's final STR R0,[R4] must clear bit0 on the actual
 // render object, not our private clone. Do not release clone until here.
 void finishDraw(unsigned* regs){
  if(!regs||!pendingBase||regs[4]!=drawClone)return;
  const bool validated=range(pendingBase,0x54)&&pendingBase==pendingActor+0x1c4u&&
     read(0x0236ac60u)==pendingActor&&read(pendingBase+4)==pendingModel;
  if(hoverProbeToken){rush_hover_prov_end_qa(hoverProbeToken,validated&&pendingActor==owner);hoverProbeToken=0;}
  if(validated){
   regs[4]=pendingBase;regs[0]=read(pendingBase)&~1u;
   if(hoverReady&&pendingNativeStamp.valid&&pendingActor==owner&&pendingNativeStamp==stampNativeDraw(pendingBase)){
    nativeDrawStamp=pendingNativeStamp;++hoverNativeDraws;
   }
  }else nativeDrawStamp={};
  pendingNativeStamp={};pendingBase=pendingActor=pendingModel=0;
 }
 void refresh(uint32_t actor){
  if(!resourceOwner(actor))return;
  if(hoverReady&&read(object)!=model)hoverWalking=false;
  // A native lighting/animation palette may be temporarily unknown. Keep the
  // body transformation active and leave those three ball rows entirely stock
  // until all known exact signatures become available together.
  if(character==1&&!spinPatchesReady&&planBlazeSpin(model-96u)){
   spinPatchesReady=true;fprintf(stderr,"[SUPER_VISUAL] deferred Blaze spin palette ready\n");
   if(bossOverlayOnly)nds_vram_note_capture_write();
  }
  if(bossOverlayOnly)return;
  bool changed=false; for(auto& x:patches){if(nds_vramcnt(x.bank)!=x.cnt)continue;auto* q=nds_vram_bank_data(x.bank)+x.off;if(memcmp(q,x.after.data(),x.after.size())){memcpy(q,x.after.data(),x.after.size());changed=true;}}if(changed)nds_vram_note_capture_write();}
  // Video snapshots may be taken during native palette DMA, before a desktop
 // frame starts. Substitute only the precise verified owner-bound texture
 // ranges in the renderer copy, never overwrite another guest allocation.
 void overlay(bool pal,uint8_t* dst)const {
  if(!active()||read(0x0236ac60)!=owner||!resourceOwner(owner))return;
  for(const auto& x:patches){
   if(x.palette!=pal)continue;
   unsigned bank=0,off=0;
   if(!mapping(pal,x.address,uint32_t(x.after.size()),bank,off)||bank!=x.bank||off!=x.off)continue;
   std::memcpy(dst+x.address,x.after.data(),x.after.size());
  }
 }
 void end(uint32_t actor){
  if(!active())return;
  const bool restore=stillOwner(actor);
  // Do NOT unmount the hover memory here: an in-flight draw clone may still
  // refer to it across a frame/cancel/goal boundary. Next validated activation
  // cannot mount until drawPending() becomes false at the native exit hook.
  if(hoverFreshTrace)std::fprintf(stderr,"[SUPER_HOVER_FRESH_TOTAL] actor=%08x attempted=%u native=%u freshAlternate=%u allAlternate=%u\n",owner,hoverEligibleDraws,hoverNativeDraws,hoverFreshDraws,hoverDraws);
  if(hoverProbeToken){rush_hover_prov_end_qa(hoverProbeToken,false);hoverProbeToken=0;}
  hoverProbeReady=false;
  hoverReady=hoverWalking=hoverFreshOnly=hoverFreshTrace=false;hoverClock=hoverStart=hoverDraws=0;
  nativeDrawStamp={};pendingNativeStamp={};hoverEligibleDraws=hoverNativeDraws=hoverFreshDraws=hoverLastDrawClock=0;
  // Render object was never changed; an in-flight clone retains its immutable storage.
  // Restore only bytes still matching our own replacement, and never a bank
  // whose mapping changed during a native transition.
  if(!bossOverlayOnly)for(auto& x:patches){
   if(nds_vramcnt(x.bank)!=x.cnt)continue;
   auto* q=nds_vram_bank_data(x.bank)+x.off;
   if(!memcmp(q,x.after.data(),x.after.size()))memcpy(q,x.before.data(),x.before.size());
  }
  const bool wasBossOverlay=bossOverlayOnly;
  bossOverlayOnly=false;
  if(!wasBossOverlay)nds_vram_note_capture_write();patches.clear();backup.clear();materialSources.clear();spinPatchesReady=false;owner=object=model=record=anim=originalSize=nativeMaterials=spinOffset=resourceFileSize=shadowRecord=0;character=0;
  if(wasBossOverlay){nds_vram_note_capture_write();fprintf(stderr,"[SUPER_BOSS_VISUAL] native VRAM never modified; renderer overlay released\n");}
  fprintf(stderr,"[SUPER_VISUAL] reverted owner=%d\n",int(restore));
 }
};
}
