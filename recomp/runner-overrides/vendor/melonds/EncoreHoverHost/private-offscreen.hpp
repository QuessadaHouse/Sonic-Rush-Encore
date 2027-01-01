#pragma once
// Private gated test ONLY. No file IO unless exact opt-in AND compiled pins.
#include "native-program-collector.hpp"
#include "native-program-surface.hpp"
#include "private-offscreen-pins.hpp"
#include <fstream>
#include <cstdlib>
namespace encore_hover_mesh {
inline bool exactHostEnv(const char* key){const char* s=std::getenv(key);return s&&s[0]=='1'&&!s[1];}
inline bool calibrationEnabled(){static bool yes=exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_CALIBRATION")&&exactHostEnv("RUSH_SUPER_QA_HOVER")&&exactHostEnv("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_PRESENT_IDENTITY")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_PRESENT");return yes;}
inline bool presentationEnabled(){
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
 static bool yes=exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_PRESENT")&&exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_OFFSCREEN")&&!calibrationEnabled();
 return yes;
#else
 return false;
#endif
}
inline bool offscreenEnabled(){static bool enabled=exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_OFFSCREEN")&&exactHostEnv("RUSH_SUPER_QA_HOVER_PROVENANCE")&&!exactHostEnv("RUSH_SUPER_QA_HOVER")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE_STOCK")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_PRESENT_IDENTITY");return enabled||calibrationEnabled();}
// Private playable opt-in requires the complete narrow, already audited
// ground-Boost presentation configuration. No legacy ROM-side alternative,
// calibration, stress, diagnostic stock or unrestricted walk mode.
inline bool playableEnabled(){
 static const bool yes=exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_PLAYABLE")&&presentationEnabled()&&offscreenEnabled()&&exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_BOOST_ONLY")&&exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_MIXED_NATIVE")&&!exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_STRESS")&&!calibrationEnabled();
 return yes;
}
inline bool quietPlayable(){return playableEnabled()&&!exactHostEnv("RUSH_SUPER_QA_HOVER_PLAYABLE_TRACE");}
struct Offscreen {
 NativeProgramCollector collector;NativeProgramSurface surface,identitySurface;PrivateAuditedProgramCache cache[2];
 bool attempted[2]={};unsigned flush=0,runs=0,rejects=0;bool latchedCaptureAbsent=false;
 uint32_t readyToken=0,readyClock=0,readyOwner=0,readyStage=0,readyPose=0,readyChar=0;
 unsigned calY=0,calDiff=0,calAlphaDiff=0;uint32_t calNative=2166136261u,calHost=0;
 struct IdentityProof {uint32_t token=0,clock=0,owner=0,stage=0;bool required=false,exact=false;};
 std::array<IdentityProof,8> identityProofs{};IdentityProof pendingIdentity{};
 unsigned mixY=0,mixDiff=0,mixAlphaDiff=0;bool readyMixed=false;
 bool requiresIdentity(uint32_t t,uint32_t c,uint32_t a,uint32_t z)const{
  const auto& x=identityProofs[t%identityProofs.size()];return x.required&&x.token==t&&x.clock==c&&x.owner==a&&x.stage==z;
 }
 bool identityExact(uint32_t t,uint32_t c,uint32_t a,uint32_t z)const{
  const auto& x=identityProofs[t%identityProofs.size()];return requiresIdentity(t,c,a,z)&&x.exact;
 }
 void beginIdentity(uint32_t t,uint32_t c,uint32_t a,uint32_t z){
  pendingIdentity={t,c,a,z,true,false};identityProofs[t%identityProofs.size()]=pendingIdentity;mixY=mixDiff=mixAlphaDiff=0;
 }
 void compareIdentity(const uint32_t* line,unsigned width,unsigned y){
  if(!pendingIdentity.token)return;
  if(!line||width!=256||y!=mixY||y>=192){pendingIdentity={};return;}
  const auto* expected=identitySurface.pixels()+y*256;
  for(unsigned x=0;x<256;++x){mixDiff+=line[x]!=expected[x];mixAlphaDiff+=bool((line[x]^expected[x])&0x1f000000u);}
  if(++mixY==192){auto& q=identityProofs[pendingIdentity.token%identityProofs.size()];if(q.token==pendingIdentity.token&&q.clock==pendingIdentity.clock){q.exact=!mixDiff&&!mixAlphaDiff;
    if(!quietPlayable()||q.clock%60u==0)std::fprintf(stderr,"[HOVER_MIXED_NATIVE_IDENTITY] t=%u clock=%u diff=%u alphaDiff=%u exact=%u\n",q.token,q.clock,mixDiff,mixAlphaDiff,unsigned(q.exact));}
    pendingIdentity={};
  }
 }
 void invalidateImage(){readyMixed=false;readyToken=readyClock=readyOwner=readyStage=0;calY=calDiff=calAlphaDiff=0;calNative=2166136261u;calHost=0;}
 void mark(uint32_t token,uint32_t clock,uint32_t owner,uint32_t stage,unsigned pose,unsigned character,uint32_t digest){invalidateImage();readyToken=token;readyClock=clock;readyOwner=owner;readyStage=stage;readyPose=pose;readyChar=character;calHost=digest;}
 void compare(const uint32_t* line,unsigned width,unsigned y){
  if(!calibrationEnabled()||!readyToken)return;if(!line||width!=256||y!=calY||y>=192){invalidateImage();return;}
  const auto* alt=surface.pixels()+256*y;
  for(unsigned x=0;x<256;++x){uint32_t n=line[x];if(n!=alt[x])++calDiff;if(((n^alt[x])&0x1f000000u)!=0)++calAlphaDiff;for(unsigned i=0;i<4;++i){calNative=(calNative^(n&255u))*16777619u;n>>=8;}}
  if(++calY==192){std::fprintf(stderr,"[HOVER_NATIVE_RASTER_CAL] t=%u char=%u pose=%u clock=%u native=%08x host=%08x diff=%u alphaDiff=%u exact=%u\n",readyToken,readyChar,readyPose,readyClock,calNative,calHost,calDiff,calAlphaDiff,unsigned(!calDiff&&calNative==calHost));invalidateImage();}
 }

 void reset(){collector.reset();surface.invalidate();identitySurface.invalidate();identityProofs.fill(IdentityProof{});pendingIdentity={};invalidateImage();latchedCaptureAbsent=false;flush=0;runs=rejects=0;}
 static bool bytes(const char* file,std::vector<uint8_t>& data,size_t max){
   std::ifstream in(file,std::ios::binary|std::ios::ate);if(!in)return false;const auto end=in.tellg();if(end<=0||uint64_t(end)>max)return false;data.resize(size_t(end));in.seekg(0);return bool(in.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size())));
 }
 bool load(unsigned c){
  if(c>1)return false;if(attempted[c])return cache[c].stockShapes()!=nullptr;attempted[c]=true;
  std::vector<uint8_t> pack,program;
  return bytes(c?"sr_super_blz.bin":"sr_super_son.bin",pack,128*1024)&&bytes(c?"blaze.private-mxp":"sonic.private-mxp",program,16*1024*1024)&&cache[c].load(program.data(),program.size(),pack.data(),pack.size(),c,kPrivatePackPins[c],kPrivateProgramPins[c]);
 }
};
inline Offscreen& offscreen(){static Offscreen o;return o;}
}
