#pragma once
// Independent private offscreen test adapter. No native framebuffer routing;
// source-only proposal. Same existing native identity RenderTile contract.
#include "native-program-replay.hpp"
#include "GPU3D.h"
#include "GPU3D_Soft.h"
#include <memory>
#include <new>
namespace encore_hover_mesh {
class NativeProgramSurface {
 static constexpr unsigned capacity=2048;
 std::array<melonDS::Polygon,capacity> polygons{};
 std::array<melonDS::Vertex,capacity*10> vertices{};
 std::array<melonDS::Polygon*,capacity> order{};
 std::unique_ptr<melonDS::SoftRenderer> raster;
 unsigned count=0;uint32_t token=0,clock=0,owner=0;
 std::array<uint32_t,256*192> image{};
 static bool adapt(const Polygon& p,melonDS::Polygon& dst,melonDS::Vertex* v){
  if(p.n!=3&&p.n!=4)return false;
  for(unsigned a=0;a<p.n;++a)for(unsigned b=a+1;b<p.n;++b)if(p.vertices[a].pos==p.vertices[b].pos)return false;
  dst={};dst.NumVertices=p.n;dst.WBuffer=p.wbuffer;dst.Attr=p.attr;dst.TexParam=p.tex;dst.TexPalette=p.palette;dst.FacingView=p.facing;dst.Translucent=p.translucent;dst.PerspectiveProjection=p.perspective;
  dst.Degenerate=false;dst.Type=0;dst.IsShadowMask=p.shadowMask;dst.IsShadow=p.shadow;dst.VTop=p.vtop;dst.VBottom=p.vbot;dst.YTop=p.ytop;dst.YBottom=p.ybot;dst.XTop=p.xtop;dst.XBottom=p.xbot;dst.SortKey=p.sort;
  for(unsigned i=0;i<p.n;++i){const auto& src=p.vertices[i];auto& out=v[i];out={};std::copy(src.pos.begin(),src.pos.end(),out.Position);std::copy(src.color.begin(),src.color.end(),out.Color);std::copy(src.uv.begin(),src.uv.end(),out.TexCoords);std::copy(src.screen.begin(),src.screen.end(),out.FinalPosition);std::copy(src.finalColor.begin(),src.finalColor.end(),out.FinalColor);std::copy(src.hires.begin(),src.hires.end(),out.HiresPosition);out.Clipped=false;dst.Vertices[i]=&out;dst.FinalZ[i]=p.z[i];dst.FinalW[i]=p.w[i];}
  return true;
 }
 bool clone(const melonDS::Polygon& src){
  if(count>=capacity||!src.NumVertices||src.NumVertices>10)return false;
  auto& dst=polygons[count];dst=src;
  for(unsigned j=0;j<src.NumVertices;++j){if(!src.Vertices[j])return false;auto& v=vertices[count*10+j];v=*src.Vertices[j];dst.Vertices[j]=&v;}
  for(unsigned j=src.NumVertices;j<10;++j)dst.Vertices[j]=nullptr;
  order[count]=&dst;++count;return true;
 }
 bool addGenerated(const std::vector<Polygon>& generated){
  for(const auto& q:generated){if(count>=capacity||!adapt(q,polygons[count],vertices.data()+count*10))return false;order[count]=&polygons[count];++count;}
  return true;
 }
 void sort(unsigned flush){
  auto mid=std::stable_partition(order.begin(),order.begin()+count,[](const auto* p){return !p->Translucent;});auto last=(flush&1)?mid:order.begin()+count;
  std::stable_sort(order.begin(),last,[](const auto* a,const auto* b){return a->SortKey<b->SortKey;});
 }
 void mark(const GXRoot& r){token=r.token;clock=r.clock;owner=r.owner;}
public:
 NativeProgramSurface()=default;NativeProgramSurface(const NativeProgramSurface&)=delete;NativeProgramSurface& operator=(const NativeProgramSurface&)=delete;
 void invalidate(){count=token=clock=owner=0;}
 const uint32_t* pixels()const{return image.data();}
 bool prepare(const ProgramProof& p,const CurrentProof& c,const GXRoot& r,ProgramMetrics& metrics){
  invalidate();std::vector<Polygon> generated;if(!replayProgram(p,c,r,generated,metrics)||generated.empty()||generated.size()>capacity)return false;
  if(!addGenerated(generated)){invalidate();return false;}sort(r.raster.flush);mark(r);return true;
 }
 // Reconstruct native physical submission order and exact native stable sort.
 // Same-frame identity clone must match actual native pointer order AND pixels.
 bool prepareIdentity(const GXRoot& r,const melonDS::Polygon* original,melonDS::Polygon* const* sorted,unsigned n){
  invalidate();if(!original||!sorted||!n||n>capacity)return false;
  for(unsigned i=0;i<n;++i)if(!clone(original[i])){invalidate();return false;}
  sort(r.raster.flush);
  for(unsigned i=0;i<n;++i){const auto index=order[i]-polygons.data();if(index<0||unsigned(index)>=n||original+index!=sorted[i]){invalidate();return false;}}
  mark(r);return true;
 }
 bool prepareMixed(const ProgramProof& p,const CurrentProof& c,const GXRoot& r,ProgramMetrics& metrics,const melonDS::Polygon* original,unsigned total,unsigned first,unsigned body){
  invalidate();if(!original||!body||first>total||body>total-first||total>capacity||body==total)return false;
  std::vector<Polygon> generated;if(!replayProgram(p,c,r,generated,metrics)||generated.empty()||generated.size()>capacity-(total-body))return false;
  // Alternate body must be strictly inside the center raster. Native other polygons may cross edges, but are copied verbatim.
  for(const auto& p:generated)for(unsigned i=0;i<p.n;++i){const auto& xy=p.vertices[i].screen;if(xy[0]<2||xy[0]>253||xy[1]<2||xy[1]>189)return false;}
  for(unsigned i=0;i<first;++i)if(!clone(original[i])){invalidate();return false;}
  if(!addGenerated(generated)){invalidate();return false;}
  for(unsigned i=first+body;i<total;++i)if(!clone(original[i])){invalidate();return false;}
  sort(r.raster.flush);mark(r);return true;
 }
 // Offscreen digest only, one-use latch. Native GPU render state and VRAM
 // are read-only inputs; no capture path, native line or world composition.
 bool render(melonDS::GPU& gpu,uint32_t t,uint32_t c,uint32_t a,uint32_t& colorDigest){
  if(!count||!t||token!=t||clock!=c||owner!=a){invalidate();return false;}
  token=clock=owner=0;
  if(!raster){raster.reset(new(std::nothrow) melonDS::SoftRenderer());if(!raster){invalidate();return false;}raster->Reset(gpu);}
  raster->SetRenderWidth(256);raster->RenderTile(gpu,order.data(),count);
  colorDigest=2166136261u;for(unsigned y=0;y<192;++y){const auto* line=raster->GetLine(y);if(!line){invalidate();return false;}std::copy_n(line,256,image.begin()+256*y);const auto* b=reinterpret_cast<const uint8_t*>(line);for(unsigned i=0;i<256*4;++i)colorDigest=(colorDigest^b[i])*16777619u;}
  count=0;return true;
 }
};
}
