#pragma once
// Private stock body matcher. Accept only actual current tagged native draw;
// compare exact original local shape word streams, never hash-only patterns.
// Raw native material/light snapshots are copied at each actual BEGIN.
#include "native-program-replay.hpp"
#include <vector>
namespace encore_hover_mesh {
struct GeometryWord {uint32_t op=0,value=0;bool operator==(const GeometryWord& r)const{return op==r.op&&value==r.value;}};
inline bool geometryOp(uint32_t op){return op==0x21||op==0x22||(op>=0x23&&op<=0x28)||op==0x40||op==0x41;}
struct StockShape {std::vector<GeometryWord> words;unsigned primitives=0;};
struct NativeWord {uint32_t reading=0,op=0,value=0;};
struct NativeBegin {uint32_t reading=0;NativeBinding state{};};
struct NativeLatch {GXRoot root{};uint32_t owner=0,clock=0,token=0;uint16_t stage=0;unsigned character=0,queued=0,read=0,submitted=0,accepted=0,nativeRenderPolys=0,nativeTaggedPolys=0,rootCount=0;
 bool closed=false,valid=false,mixed=false,aborted=false,captureAbsent=false;};
// Output storage owns all live bindings until caller consumes this generation.
class LiveBindingSet {
 std::vector<NativeBinding> bindings;CurrentProof proof{};
public:
 void invalidate(){bindings.clear();proof={};}
 // Calibration only: match exact actual native alternate program AFTER
 // verified slot0 root. It has the same pose/root as our host raster.
 bool matchAlternate(const NativeLatch& l,const NativeWord* ws,unsigned n,const NativeBegin* bs,unsigned b,unsigned rootRead,const ProgramProof& p){
  invalidate();const auto& r=l.root;
  if(!p.localPackExact||!p.nativeProgramExact||!p.projectionExact||!p.lightingExact||p.repetitions<2||p.character!=l.character||!l.token||!l.owner||!l.clock||!l.closed||!l.valid||l.mixed||l.aborted||!l.captureAbsent||l.rootCount!=1||l.accepted!=l.nativeRenderPolys||l.accepted!=l.nativeTaggedPolys||!l.accepted||l.accepted>l.submitted||r.token!=l.token||r.owner!=l.owner||r.clock!=l.clock||r.stage!=l.stage||!ws||n!=l.queued||n!=l.read||n>8192||!bs||b!=p.primitiveCount||!rootRead||rootRead>=n||ws[rootRead-1].op!=0x13||ws[rootRead-1].value)return false;
  unsigned pi=0,bi=0;bool inside=false;std::vector<NativeBinding> out;out.reserve(b);
  for(unsigned i=rootRead;i<n;){
    unsigned op=ws[i].op,num=1;
    switch(op){case 0x16:case 0x18:num=16;break;case 0x17:case 0x19:num=12;break;case 0x1a:num=9;break;case 0x1b:case 0x1c:num=3;break;case 0x23:num=2;break;case 0x34:num=32;break;}
    if(num>n-i)return false;for(unsigned j=0;j<num;++j)if(ws[i+j].reading!=i+j+1||ws[i+j].op!=op)return false;
    bool extracted=(op>=0x10&&op<=0x1c)||geometryOp(op)||(op==0x20&&inside);
    if(extracted){if(pi>=p.commandCount)return false;const auto& cmd=p.commands[pi++];if(cmd.op!=op||cmd.count!=num)return false;
      for(unsigned j=0;j<num;++j)if(uint32_t(cmd.p[j])!=(op==0x41?0u:ws[i+j].value))return false;
    }else if(op!=0&&op!=0x20&&op!=0x29&&op!=0x2a&&op!=0x2b&&(op<0x30||op>0x34))return false;
    if(op==0x40){if(inside||bi>=b||bs[bi].reading!=i+num)return false;inside=true;NativeBinding x=bs[bi].state;x.shape=p.shapeIds[bi];x.primitive=p.primitiveIds[bi++];if(x.tex>>30||x.attr!=x.shade.attr)return false;out.push_back(x);}
    if(op==0x41){if(!inside)return false;inside=false;}
    i+=num;
  }
  if(inside||pi!=p.commandCount||bi!=b)return false;bindings=std::move(out);proof.bindings=bindings.data();proof.primitiveCount=b;proof.character=l.character;proof.token=l.token;proof.clock=l.clock;proof.owner=l.owner;proof.stage=l.stage;proof.allNativeBody=proof.rootExact=proof.shapeExact=proof.materialsLive=proof.guestCaptureAbsent=true;return true;
 }

 const CurrentProof* view()const{return proof.token?&proof:nullptr;}
 bool match(const NativeLatch& l,const NativeWord* words,unsigned n,const NativeBegin* begins,unsigned b,const std::vector<StockShape>& sourceShapes,bool localPackDigestVerified){
  invalidate();const GXRoot& r=l.root;
  if(!localPackDigestVerified||!l.token||!l.owner||!l.clock||l.character>1||(l.stage&255u)>=7u||(l.stage>>8)>1u||
   r.token!=l.token||r.owner!=l.owner||r.clock!=l.clock||r.stage!=l.stage||r.raster.width!=256||r.raster.guestWide||r.raster.viewport[4]!=256||r.raster.viewport[5]!=192||
   !l.closed||!l.valid||l.mixed||l.aborted||!l.captureAbsent||l.rootCount!=1||!l.submitted||!l.accepted||l.accepted>l.submitted||l.accepted!=l.nativeRenderPolys||l.accepted!=l.nativeTaggedPolys||
   !words||n!=l.queued||n!=l.read||n>8192||!n||!begins||!b||b>512||sourceShapes.empty()||sourceShapes.size()>32)return false;
  std::vector<GeometryWord> geometry;std::vector<unsigned> reads;geometry.reserve(n);reads.reserve(n);
  for(unsigned i=0;i<n;++i){const auto& w=words[i];if(w.reading!=i+1)return false;if(geometryOp(w.op)){geometry.push_back({w.op,w.op==0x41?0u:w.value});reads.push_back(w.reading);}}
  if(geometry.empty())return false;
  unsigned i=0,bi=0;std::vector<NativeBinding> result;result.reserve(b);
  while(i<geometry.size()){
   unsigned longest=0,matched=0,id=0;
   for(unsigned j=0;j<sourceShapes.size();++j){const auto& pattern=sourceShapes[j].words;unsigned m=unsigned(pattern.size());if(!m||m>geometry.size()-i||!std::equal(pattern.begin(),pattern.end(),geometry.begin()+i))continue;
    if(m>longest){longest=m;matched=1;id=j;}else if(m==longest)++matched;}
   if(!longest||matched!=1)return false;
   unsigned ordinal=0;bool inside=false;
   for(unsigned k=i;k<i+longest;++k){const auto& w=geometry[k];if(w.op==0x40){if(inside||bi>=b||begins[bi].reading!=reads[k])return false;inside=true;NativeBinding bind=begins[bi++].state;
      if(bind.tex>>30||bind.attr!=bind.shade.attr)return false;bind.shape=uint16_t(id);bind.primitive=uint16_t(ordinal++);result.push_back(bind);
    }else if(w.op==0x41){if(!inside)return false;inside=false;}}
   if(inside||ordinal!=sourceShapes[id].primitives)return false;i+=longest;
  }
  if(bi!=b||result.size()!=b)return false;bindings=std::move(result);proof.bindings=bindings.data();proof.primitiveCount=unsigned(bindings.size());proof.character=l.character;proof.token=l.token;proof.clock=l.clock;proof.owner=l.owner;proof.stage=l.stage;
  proof.allNativeBody=proof.rootExact=proof.shapeExact=proof.materialsLive=proof.guestCaptureAbsent=true;return true;
 }
};
}
