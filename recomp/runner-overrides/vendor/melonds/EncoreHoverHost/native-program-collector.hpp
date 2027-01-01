#pragma once
// Host-only, bounded fresh-token capture assembly. Intended for private
// offscreen GPU3D hook only. Call from the SAME native FIFO/execute/VBlank
// thread as the existing provenance observer; no guest access or worker race.
#include "private-audited-program-cache.hpp"
namespace encore_hover_mesh {
class NativeProgramCollector {
 struct Slot {std::vector<NativeWord> words;std::vector<NativeBegin> begins;GXRoot root{};uint32_t token=0,owner=0,clock=0;uint16_t stage=0;unsigned character=0,pose=0,roots=0,vertices=0,rootRead=0;bool failed=false,perspective=false;};
 std::array<Slot,8> slots{};LiveBindingSet current{};uint32_t walkOwner=0,walkClock=0,walkStart=0;uint16_t walkStage=0;unsigned walkChar=0;bool walking=false;
 Slot* find(uint32_t t){if(!t)return nullptr;auto& s=slots[t%slots.size()];return s.token==t?&s:nullptr;}
 void clearSlot(Slot& s){s.words.clear();s.begins.clear();s.root={};s.token=s.owner=s.clock=0;s.stage=0;s.character=s.pose=s.roots=s.vertices=s.rootRead=0;s.failed=s.perspective=false;}
public:
 // The caller must reset on renderer reset, state load, scene/owner cancel,
 // transformation loss, pause, and native walk becoming ineligible.
 void reset(){for(auto& s:slots)clearSlot(s);current.invalidate();walkOwner=walkClock=walkStart=0;walkStage=0;walkChar=0;walking=false;}
 bool start(uint32_t t,uint32_t owner,uint32_t clock,uint16_t stage,unsigned character){
  if(!t||!owner||!clock||character>1||(stage&255u)>=7u||(stage>>8)>1u){reset();return false;}
  const bool newWalk=!walking||walkOwner!=owner||walkStage!=stage||walkChar!=character||clock<walkClock||clock-walkClock>1;
  if(newWalk){reset();walkStart=clock;walking=true;walkOwner=owner;walkStage=stage;walkChar=character;}walkClock=clock;
  auto& s=slots[t%slots.size()];clearSlot(s);s.token=t;s.owner=owner;s.clock=clock;s.stage=stage;s.character=character;s.pose=(clock-walkStart)%60u;s.words.reserve(8192);s.begins.reserve(512);return true;
 }
 // FIFO write observer: use actual per-token native queued index.
 void word(uint32_t t,uint32_t reading,uint32_t op,uint32_t value){auto* s=find(t);if(!s||s->failed)return;if(reading!=s->words.size()+1||reading>8192){s->failed=true;return;}s->words.push_back({reading,op,value});}
 // Actual native slot0 matrix store: context copied by value, exactly once
 // before any submitted tagged vertex. Native projection/viewport read live.
 void setPose(uint32_t t,unsigned pose){auto* s=find(t);if(s&&pose<60)s->pose=pose;}
 void root(uint32_t t,const GXRoot& r,unsigned reading){auto* s=find(t);if(!s||s->failed)return;++s->roots;if(s->roots!=1||s->vertices||r.token!=t||r.owner!=s->owner||r.clock!=s->clock||r.stage!=s->stage||r.raster.width!=256||r.raster.guestWide||r.raster.viewport[4]!=256||r.raster.viewport[5]!=192){s->failed=true;return;}s->root=r;s->rootRead=reading;}
 // Actual native BEGIN after polygon attribute latch, with immutable current
 // shade/light/texture snapshots. No guessed texture/palette locations.
 void begin(uint32_t t,uint32_t reading,const NativeBinding& value){auto* s=find(t);if(!s||s->failed)return;if(!reading||reading>s->words.size()||s->words[reading-1].op!=0x40||s->begins.size()>=512||(!s->begins.empty()&&reading<=s->begins.back().reading)||value.tex>>30||value.shade.attr!=value.attr){s->failed=true;return;}s->begins.push_back({reading,value});}
 // Verify native camera/frustum/mode has not drifted inside this draw. Caller
 // passes real per-submission state; constant perspective required for this
 // prototype. Vertex geometry/lighting exactness comes from native oracle.
 void vertex(uint32_t t,const Matrix& projection,const std::array<uint32_t,6>& viewport,uint32_t ix,uint32_t iy,unsigned width,bool wide,bool perspective){auto* s=find(t);if(!s||s->failed)return;
  if(s->roots!=1||s->vertices>=8192||projection!=s->root.projection||viewport!=s->root.raster.viewport||ix!=s->root.inverseX||iy!=s->root.inverseY||width!=s->root.raster.width||wide!=s->root.raster.guestWide||(s->vertices&&perspective!=s->perspective)){s->failed=true;return;}s->perspective=perspective;++s->vertices;}
 bool active(uint32_t t){auto* s=find(t);return s&&!s->failed;}
 // The caller supplies exact independent VBlank provenance. The collector
 // never guesses latches or supplies caller flags itself. Single-use: invalid
 // or consumed token cannot produce another frame. Current binding lifetime
 // is valid until next consume/reset; call surface.prepare synchronously.
 bool consume(NativeLatch l,unsigned flush,unsigned zeroDot,uint32_t nativeVertices,PrivateAuditedProgramCache& cache,ProgramProof& program,CurrentProof& proof,GXRoot& root,bool calibration=false){
  program={};proof={};root={};current.invalidate();auto* s=find(l.token);if(!s)return false;
  const uint32_t t=s->token;s->token=0; // consume even on rejection
  if(s->failed||!t||s->owner!=l.owner||s->clock!=l.clock||s->stage!=l.stage||s->character!=l.character||s->roots!=l.rootCount||s->vertices!=nativeVertices||!nativeVertices||flush>3||zeroDot!=s->root.raster.zeroDotLimit)return false;
  l.root=s->root;l.root.raster.flush=flush;l.root.raster.perspective=s->perspective;
  auto* shapes=cache.stockShapes();if(!shapes||!cache.view(s->pose,program)||program.character!=l.character||!(calibration?current.matchAlternate(l,s->words.data(),unsigned(s->words.size()),s->begins.data(),unsigned(s->begins.size()),s->rootRead,program):current.match(l,s->words.data(),unsigned(s->words.size()),s->begins.data(),unsigned(s->begins.size()),*shapes,true))){program={};return false;}
  const CurrentProof* live=current.view();if(!live){program={};return false;}proof=*live;root=l.root;return true;
 }
};
}
