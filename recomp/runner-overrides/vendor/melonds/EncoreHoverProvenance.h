#pragma once
// Private QA metadata only. Never serialized, never read by guest GPU state.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "EncoreHoverLighting.h"
#include "EncoreHoverMatrixBinary.h"
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
#include "EncoreHoverHost/private-offscreen.hpp"
#endif
namespace encore_hover_probe {
using U=uint32_t;
inline bool exactOptIn(const char* key){const char* v=std::getenv(key);return v&&v[0]=='1'&&v[1]=='\0';}
inline bool matrixOracle(){static const bool yes=exactOptIn("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE");return yes;}
inline bool matrixStock(){static const bool yes=exactOptIn("RUSH_SUPER_QA_HOVER_MATRIX_ORACLE_STOCK");return yes;}
inline bool traceWords(){static const bool yes=exactOptIn("RUSH_SUPER_QA_HOVER_PROVENANCE_WORDS");return yes;}
inline bool playableMode(){
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
 return encore_hover_mesh::playableEnabled();
#else
 return false;
#endif
}
inline unsigned playableEpochLimit(){return exactOptIn("RUSH_SUPER_QA_HOVER_PLAYABLE_SHORT_EPOCH")?32u:2048u;}
inline U hash(U h,U v){for(unsigned i=0;i<4;++i){h=(h^(v&255u))*16777619u;v>>=8;}return h;}
struct Probe {
 struct Entry {U token=0,cmd=0,param=0;bool known=false;};
 struct Stats {U owner=0,clock=0,resource=0,model=0,stage=0,character=0,queued=0,read=0,vertices=0,submitted=0,accepted=0,mixed=0,begin=0,end=0,cmdhash=2166136261u,polyhash=2166136261u,slots=0,firstpos=0,firstproj=0,firstclip=0;U rootCount=0,rootMode=0,rootWord=0,matrixSample=0,poseFrame=0xffffffffu,bossFxSerial=0;std::array<int32_t,16> rootPos{},rootVec{},rootProj{};std::array<U,6> rootViewport{};bool closed=false,valid=false,reported=false;};
 static constexpr unsigned Q=512,MAX=4096;
 std::array<Entry,Q> fifo{};std::array<Stats,MAX+1> stats{};std::array<U,4> verts{};std::array<U,2048> polyTags{};
 std::array<uint8_t,120> matrixAttempts{},matrixValid{};MatrixBinaryCapture matrixBinary;
 unsigned head=0,len=0;U next=0,active=0,packet=0,retired=0,command=0,group=0,primitive=0,slot=0xff,frame=0,presentToken=0,presentPolys=0;
 unsigned presentTotal=0,presentFirst=0,presentBank=0,reportedThrough=0;bool bad=false,primitiveOpen=false;
 void fail(const char* why){if(!bad)std::fprintf(stderr,"[HOVER_PROV_ERROR] %s frame=%u queue=%u\n",why,frame,len);bad=true;active=packet=retired=command=group=primitive=presentToken=presentPolys=0;primitiveOpen=false;verts.fill(0);polyTags.fill(0);}
 void reset(unsigned pending=0){
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
 encore_hover_mesh::offscreen().reset();
#endif
head=len=0;reportedThrough=presentTotal=presentFirst=presentBank=0;next=active=packet=retired=command=group=primitive=frame=presentToken=presentPolys=0;slot=0xff;bad=primitiveOpen=false;verts.fill(0);polyTags.fill(0);stats.fill(Stats{});matrixAttempts.fill(0);matrixValid.fill(0);matrixBinary.reset();if(pending>Q){fail("loaded queue overflow");return;}while(len<pending)fifo[len++]=Entry{};}
 // Stop tagging new draws at the bounded generation limit. Native rendering
 // continues normally until exact native FIFO/assembler idle at a VBlank.
 bool retirePlayableEpoch(bool nativeIdle){
  if(!playableMode()||bad||next<playableEpochLimit()||!nativeIdle||len||active||primitiveOpen||reportedThrough!=next)return false;
  std::fprintf(stderr,"[HOVER_PLAYABLE_EPOCH] retired=%u fallback=1\n",next);
  reset(); // one frame native fallback, authenticated caches remain resident
  return true;
 }
 U start(U owner,U clock,U stage,U character,U resource,U model,U bossFxSerial=0){if(bad)return 0;if(active){fail("nested draw");return 0;}if(playableMode()&&next>=playableEpochLimit())return 0;if(next==MAX){fail("token limit");return 0;}const U t=++next;auto& s=stats[t];s.owner=owner;s.clock=clock;s.stage=stage;s.character=character;s.resource=resource;s.model=model;s.bossFxSerial=bossFxSerial;active=t;
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
 if(!bossFxSerial&&encore_hover_mesh::offscreenEnabled())encore_hover_mesh::offscreen().collector.start(t,owner,clock,uint16_t(stage),character);
#endif
 if(!bossFxSerial&&matrixStock()&&!matrixOracle()&&t<=4){s.matrixSample=1;matrixBinary.start(t);}if(!playableMode())std::fprintf(stderr,"[HOVER_PROV_BEGIN] t=%u actor=%08x clock=%u stage=%08x char=%u res=%08x model=%08x\n",t,owner,clock,stage,character,resource,model);return t;}
 U startAlternate(U owner,U clock,U stage,U character,U resource,U model,U poseFrame){
  if(!matrixOracle()||character>1||poseFrame>=60||resource!=0x0e019000u||model!=0x0e010000u||(stage&255u)>=7u||((stage>>8)&255u)>1u)return 0;
  const U t=start(owner,clock,stage,character,resource,model);if(!t)return 0;
  const unsigned i=character*60u+poseFrame;auto& s=stats[t];s.poseFrame=poseFrame;
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
  if(encore_hover_mesh::calibrationEnabled())encore_hover_mesh::offscreen().collector.setPose(t,poseFrame);
#endif
  if(matrixValid[i]<2&&matrixAttempts[i]<4){++matrixAttempts[i];s.matrixSample=2;matrixBinary.start(t);std::fprintf(stderr,"[HOVER_MATRIX_ORACLE_BEGIN] t=%u kind=alt char=%u pose=%u clock=%u attempt=%u\n",t,character,poseFrame,clock,matrixAttempts[i]);}
  return t;
 }
 void close(U t,bool valid){if(!t)return;if(bad)return;if(t!=active||t>next){fail("draw close owner mismatch");return;}stats[t].closed=true;stats[t].valid=valid;active=0;}
 void packStart(){packet=active;}
 U packTag(){if(packet!=active)packet=0;return packet;}
 void write(U cmd,U param,U t){if(bad)return;if(len==Q||t>next){fail("external queue overflow or invalid token");return;}fifo[(head+len++)%Q]={t,cmd,param,true};if(t){auto& s=stats[t];++s.queued;
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
 if(!s.bossFxSerial&&encore_hover_mesh::offscreenEnabled())encore_hover_mesh::offscreen().collector.word(t,s.queued,cmd,param);
#endif
 s.cmdhash=hash(hash(s.cmdhash,cmd),param);if(s.matrixSample&&s.queued<=8192)matrixBinary.append(t,1,{s.queued,cmd,param});else if(!s.matrixSample&&t<=2&&traceWords()&&s.queued<=8192)std::fprintf(stderr,"[HOVER_PROV_WORD] t=%u n=%u cmd=%02x param=%08x\n",t,s.queued,cmd,param);}}
 void read(U cmd,U param){retired=0;if(bad)return;if(!len){fail("external/dequeue underflow");return;}const auto e=fifo[head];head=(head+1)%Q;--len;if(e.known&&(e.cmd!=cmd||e.param!=param)){fail("external/dequeue word mismatch");return;}retired=e.token;if(retired)++stats[retired].read;}
 void exec(U cmd,unsigned count,unsigned partial,U param){if(bad)return;if(count<=1)command=retired;else{if(!partial)group=retired;else if(group!=retired)group=0;command=group;}if(cmd==0x14u)slot=param&31u;}
 void rootStore(unsigned mode,unsigned address,const int32_t* pos,const int32_t* vec,const int32_t* proj,const U* viewport){
  if(bad||!command||address!=0||(mode!=1&&mode!=2))return;
  auto& s=stats[command];++s.rootCount;if(s.rootCount!=1||s.vertices)return;
  s.rootMode=mode;s.rootWord=s.read;for(unsigned i=0;i<16;++i){s.rootPos[i]=pos[i];s.rootVec[i]=vec[i];s.rootProj[i]=proj[i];}for(unsigned i=0;i<6;++i)s.rootViewport[i]=viewport[i];
  if(s.matrixSample){std::array<U,56> z{};unsigned n=0;z[n++]=s.rootWord;z[n++]=mode;for(unsigned i=0;i<16;++i)z[n++]=U(pos[i]);for(unsigned i=0;i<16;++i)z[n++]=U(vec[i]);for(unsigned i=0;i<16;++i)z[n++]=U(proj[i]);for(unsigned i=0;i<6;++i)z[n++]=viewport[i];matrixBinary.append(command,2,z.data(),n);}
  else if(command<=2&&!playableMode()){std::fprintf(stderr,"[HOVER_PRESENT_ROOT] t=%u word=%u mode=%u pos=",command,s.rootWord,mode);for(unsigned i=0;i<16;++i)std::fprintf(stderr,"%08x%s",U(pos[i]),i==15?" vec=":",");for(unsigned i=0;i<16;++i)std::fprintf(stderr,"%08x%s",U(vec[i]),i==15?" proj=":",");for(unsigned i=0;i<16;++i)std::fprintf(stderr,"%08x%s",U(proj[i]),i==15?" viewport=":",");for(unsigned i=0;i<6;++i)std::fprintf(stderr,"%08x%s",viewport[i],i==5?"\n":",");}
 }
 void matrixBegin(U attr,U tex,U palette,U mode,const encore_hover_mesh::ShadeState& shade){
  if(bad||!command||!stats[command].matrixSample)return;auto& s=stats[command];if(s.read>8192u)return;
  std::array<U,78> z{};unsigned n=0;z[n++]=s.read;z[n++]=mode;z[n++]=attr;z[n++]=tex;z[n++]=palette;z[n++]=U(shade.useShiny);
  auto put3=[&](const auto& a){for(unsigned i=0;i<3;++i)z[n++]=U(int32_t(a[i]));};put3(shade.diff);put3(shade.amb);put3(shade.spec);put3(shade.emit);
  for(unsigned i=0;i<4;++i)put3(shade.lightDir[i]);for(unsigned i=0;i<4;++i)put3(shade.lightColor[i]);for(unsigned i=0;i<4;++i)z[n++]=U(shade.recip[i]);
  for(unsigned i=0;i<128;i+=4)z[n++]=U(shade.shiny[i])|(U(shade.shiny[i+1])<<8)|(U(shade.shiny[i+2])<<16)|(U(shade.shiny[i+3])<<24);
  matrixBinary.append(command,3,z.data(),n);
 }
 template<class V> void matrixVertex(const int16_t* raw,const int32_t* pos,const int32_t* vec,const int32_t* proj,const int32_t* clip,const U* vp,U ix,U iy,U width,bool wide,U attr,U tex,U pal,const V& out,const uint8_t* color){
  if(bad||!command||!stats[command].matrixSample)return;auto& s=stats[command];if(s.read>8192u||s.vertices>8192u)return;
  auto mh=[](const int32_t* m){U h=2166136261u;for(unsigned i=0;i<16;++i)h=hash(h,U(m[i]));return h;};
  std::array<U,32> z{};unsigned n=0;z[n++]=s.vertices;z[n++]=s.read;z[n++]=slot;z[n++]=mh(pos);z[n++]=mh(vec);z[n++]=mh(proj);z[n++]=mh(clip);
  for(unsigned i=0;i<3;++i)z[n++]=U(int32_t(raw[i]));for(unsigned i=0;i<4;++i)z[n++]=U(out.Position[i]);for(unsigned i=0;i<6;++i)z[n++]=vp[i];
  z[n++]=ix;z[n++]=iy;z[n++]=width;z[n++]=U(wide);z[n++]=attr;z[n++]=tex;z[n++]=pal;for(unsigned i=0;i<3;++i)z[n++]=U(color[i]);for(unsigned i=0;i<2;++i)z[n++]=U(int32_t(out.TexCoords[i]));matrixBinary.append(command,4,z.data(),n);
 }
 void beginPrimitive(){primitive=command;primitiveOpen=true;verts.fill(0);if(primitive)++stats[primitive].begin;}
 void endPrimitive(){if(primitive&&primitive==command)++stats[primitive].end;else if(primitive)++stats[primitive].mixed;primitive=0;primitiveOpen=false;verts.fill(0);}
 void vertex(unsigned i,const int32_t* pos,const int32_t* proj,const int32_t* clip,const uint32_t* viewport){if(bad||i>=verts.size())return;verts[i]=command;if(!command)return;auto& s=stats[command];++s.vertices;if(!primitiveOpen||primitive!=command)++s.mixed;if(slot<32)s.slots|=1u<<slot;if(s.vertices==1){U ph=2166136261u,qh=ph,ch=ph;for(unsigned k=0;k<16;++k){ph=hash(ph,U(pos[k]));qh=hash(qh,U(proj[k]));ch=hash(ch,U(clip[k]));}s.firstpos=ph;s.firstproj=qh;s.firstclip=ch;if(!s.matrixSample&&command<=6&&!playableMode()){std::fprintf(stderr,"[HOVER_PROV_MATRIX] t=%u slot=%u viewport=",command,slot);for(unsigned k=0;k<6;++k)std::fprintf(stderr,"%08x%s",viewport[k],k==5?" pos=":",");for(unsigned k=0;k<16;++k)std::fprintf(stderr,"%08x%s",U(pos[k]),k==15?" proj=":",");for(unsigned k=0;k<16;++k)std::fprintf(stderr,"%08x%s",U(proj[k]),k==15?"\n":",");}}}
 U polygon(unsigned n){if(bad||n<3||n>4)return 0;U t=verts[0];bool match=t&&primitiveOpen&&primitive==t;for(unsigned i=1;i<n;++i)match=match&&verts[i]==t;if(!match){for(unsigned i=0;i<n;++i)if(verts[i])++stats[verts[i]].mixed;if(primitive)++stats[primitive].mixed;return 0;}++stats[t].submitted;return t;}
 void accepted(U t,unsigned bank,unsigned index,U attr,U tex,U palette){if(bad)return;if(index>=polyTags.size()){fail("polygon index overflow");return;}polyTags[index]=t;if(t){auto& s=stats[t];++s.accepted;s.polyhash=hash(hash(hash(hash(hash(s.polyhash,bank),index),attr),tex),palette);if(t<=2&&traceWords())std::fprintf(stderr,"[HOVER_PROV_POLY] t=%u bank=%u index=%u attr=%08x tex=%08x pal=%08x\n",t,bank,index,attr,tex,palette);}}
 void swapVerts(unsigned a,unsigned b){if(a<verts.size()&&b<verts.size()){auto t=verts[a];verts[a]=verts[b];verts[b]=t;}}
 void copyVert(unsigned to,unsigned from){if(to<verts.size()&&from<verts.size())verts[to]=verts[from];}
 void latch(unsigned bank,unsigned polys){presentToken=presentPolys=presentTotal=presentFirst=presentBank=0;if(bad)return;if(polys>polyTags.size()){fail("latch polygon count overflow");return;}++frame;unsigned tagged=0,invalid=0;U digest=2166136261u;for(unsigned i=0;i<polys;++i){const U t=polyTags[i];if(!t)continue;++tagged;const auto& s=stats[t];if(!s.closed||!s.valid||s.mixed||s.queued!=s.read)++invalid;digest=hash(hash(digest,i),t);}if(tagged&&invalid==0&&(tagged==polys
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
     ||encore_hover_mesh::exactHostEnv("RUSH_SUPER_QA_HOVER_HOST_MIXED_NATIVE")
#endif
    )){
   unsigned first=0;while(first<polys&&!polyTags[first])++first;
   const U t=polyTags[first];const auto& s=stats[t];bool one=t&&!s.bossFxSerial&&s.rootCount==1&&s.rootWord&&s.rootMode&&s.accepted==tagged&&s.begin==s.end&&bank<=1;
   // The token must own one complete contiguous submission interval. Native
   // other polygons stay in their exact original order outside this interval.
   for(unsigned i=0;i<polys;++i)one=one&&(polyTags[i]==(i>=first&&i<first+tagged?t:0u));
   if(one){presentToken=t;presentPolys=tagged;presentTotal=polys;presentFirst=first;presentBank=bank;}
  }
  if(tagged&&!playableMode())std::fprintf(stderr,"[HOVER_PROV_LATCH] frame=%u bank=%u polys=%u tagged=%u invalid=%u digest=%08x pending=%u\n",frame,bank,polys,tagged,invalid,digest,len);polyTags.fill(0);
  // In playable mode there are no matrix/oracle captures. FIFO order means
  // later tokens cannot finish before an earlier unretired native token.
  // Advance a bounded sequential cursor instead of scanning every prior
  // token on every rendered frame. Keep Stats until the safe epoch barrier.
  if(playableMode()){
   while(reportedThrough<next){auto& q=stats[reportedThrough+1];if(!q.closed||q.queued!=q.read)break;q.reported=true;++reportedThrough;}
   return;
  }
  for(U t=1;t<=next;++t){auto& s=stats[t];if(s.reported||!s.closed||s.queued!=s.read)continue;s.reported=true;if(s.matrixSample){const bool ok=s.valid&&!s.mixed&&s.rootCount==1&&s.rootWord&&s.rootMode&&s.queued<=8192u&&s.vertices&&s.vertices<=8192u&&s.begin&&s.begin==s.end;const bool stored=matrixBinary.finish(t,s,ok);if(ok&&stored&&s.matrixSample==2&&s.character<=1&&s.poseFrame<60)++matrixValid[s.character*60u+s.poseFrame];std::fprintf(stderr,"[HOVER_MATRIX_ORACLE_END] t=%u kind=%u char=%u pose=%u ok=%u words=%u vertices=%u\n",t,s.matrixSample,s.character,s.poseFrame,unsigned(ok),s.queued,s.vertices);}std::fprintf(stderr,"[HOVER_PROV_TOKEN] t=%u clock=%u char=%u valid=%u q=%u read=%u v=%u submitted=%u accepted=%u mixed=%u begin=%u end=%u cmds=%08x polys=%08x slots=%08x pos=%08x proj=%08x clip=%08x\n",t,s.clock,s.character,unsigned(s.valid),s.queued,s.read,s.vertices,s.submitted,s.accepted,s.mixed,s.begin,s.end,s.cmdhash,s.polyhash,s.slots,s.firstpos,s.firstproj,s.firstclip);}}
};
inline Probe probe{};
inline bool enabled(){static const bool yes=exactOptIn("RUSH_SUPER_QA_HOVER_PROVENANCE")||matrixOracle();return yes;}
}


