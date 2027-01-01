#pragma once
// Private host world composite ONLY. No guest framebuffer or capture writes.
// One alternate per actual 256-wide native 3D generation. Existing world row
// fences cover identical projected/engine rows; scheduler owns start/commit.
extern "C" bool rush_hover_host_take_qa(uint32_t*,uint32_t,uint32_t,unsigned,uint32_t*,bool*);
extern "C" bool rush_hover_playable_qa();
extern "C" bool rush_hover_mixed_identity_exact_qa(uint32_t,uint32_t,uint32_t,unsigned,bool);
extern "C" bool rush_hover_capture_absent_qa();
struct HoverWorldComposite {
 std::vector<uint32_t> pixels;std::vector<uint8_t> layers;
 std::array<uint32_t,256*192> raster{};
 std::array<std::array<uint32_t,256*192>,2> lcd{};
 uint8_t mask[2][192][256]{};
 std::array<uint8_t,192> rows{};
 uint32_t token=0,owner=0,clock=0;unsigned stage=0;
 int width=0,height=0;bool active=false,committed=false,mixed=false;
};
static HoverWorldComposite hoverWorlds[2];
static bool hoverWorldRequested(){
 static const bool yes=[](){auto* v=std::getenv("RUSH_SUPER_QA_HOVER_HOST_PRESENT");return v&&v[0]=='1'&&!v[1];}();
 return yes;
}
static void hoverWorldBegin(const LineJob& job,bool inline_world){
 auto& h=hoverWorlds[job.buffer];h.active=h.committed=h.mixed=false;h.token=0;h.rows.fill(0);
 if(!hoverWorldRequested()||!inline_world||effect_mode||g_direct_frame_active||job.cap||!rush_hover_capture_absent_qa()||margins::replacementCenter)return;
 const auto& w=worlds[job.buffer];if(!w.width||!w.height||!w.hoverOwner||!w.hoverPoseClock||w.pauseHud||w.pauseSprites||w.fadeBlack||w.flightWhite||w.openingAlpha||w.cartRide||!w.projected3D||!w.traceOwners.empty())return;
 if(!rush_hover_host_take_qa(h.raster.data(),w.hoverOwner,w.hoverPoseClock,w.hoverStage,&h.token,&h.mixed)){
   if(std::getenv("RUSH_SUPER_QA_HOVER_HOST_STRESS"))std::fprintf(stderr,"[HOVER_WORLD_NO_CURRENT_SURFACE] clock=%u owner=%08x stage=%u\n",w.hoverPoseClock,w.hoverOwner,w.hoverStage);
   return;
 }
 h.owner=w.hoverOwner;h.clock=w.hoverPoseClock;h.stage=w.hoverStage;h.width=w.width;h.height=w.height;
 h.pixels.assign(w.pixels,w.pixels+w.width*w.height);h.layers.assign(w.layers,w.layers+w.width*w.height);std::memcpy(h.mask,w.mask,sizeof h.mask);h.active=true;
}
static void hoverWorldCompose(const LineJob& job,LineScratch& sc){
 auto& h=hoverWorlds[job.buffer];auto& w=worlds[job.buffer];if(!h.active)return;
 const int y=job.y;
 // Reject complete alternate if even one native row could not be composed.
 // Never let alternate affect native scanout or capture, even on late capture.
 if(unsigned(y)>=192||job.cap||job.capture_count||!job.bg0_3d||!job.line3d||job.pc_raster||job.sonic_wide_width||job.menu_foreground_layers||job.sonic_world_map_hud||w.openingAlpha||w.flightWhite||w.fadeBlack||job.screen[0]>1||job.screen[1]>1||job.screen[0]==job.screen[1]||w.width!=h.width||w.height!=h.height)return;
 for(int engine=0;engine<2;++engine){
   if(!job.engine_active[engine]||line_forceblank(job,engine)||!job.vram[engine]||((job.unit[engine].dispcnt>>16)&(engine?1u:3u))!=1u)return;
 }
 // The same world projection, existing priority/alpha composition and native
 // OBJ/BG decoder as stock, except source BG0 uses current alternate image.
 const auto* alt=h.raster.data()+y*256;
 const int row3d=y+w.projectionY;
 if(unsigned(row3d)<unsigned(w.height)){
   for(int x=std::max(0,-w.projectionX);x<std::min(256,w.width-w.projectionX);++x){
     // Match original paintProjectedLine: native opaque guard-band
     // sample already composed at the outermost row/column is authoritative.
     if((x==0||x==255||y==0||y==191)&&(h.layers[row3d*w.width+x+w.projectionX]&31)==1)continue;
     w.compose3DPixel(job.unit[0],x+w.projectionX,row3d,alt[x],h.pixels.data(),h.layers.data());
   }
 }
 for(int engine=0;engine<2;++engine){
   const int lcd=job.screen[engine],row=y+w.dy[engine];
   sc.actor=h.mask[lcd][y];sc.worldRow=unsigned(row)<unsigned(w.height)?h.pixels.data()+row*w.width:nullptr;
   sc.worldX=w.dx[engine];sc.worldWidth=w.width;sc.pauseHud=false;sc.projected3D=true;
   sc.worldLayers=sc.worldRow?h.layers.data()+row*w.width:nullptr;sc.managed=w.stableDecorations?w.nativeSkip[engine]:nullptr;
   sc.traceOwners=nullptr;sc.demoRow=false;sc.command=sc.aux=nullptr;
   const auto& u=job.unit[engine];
   compose_line6(engine,y,u,job.palette[engine],job.oam[engine],*job.vram[engine],engine?nullptr:alt,!engine,sc.comp6.data(),sc,nullptr,nullptr,0,256,false,NdsSonicPanorama::None,false,256,nullptr,nullptr,16,&job.normal_lives[engine]);
   present_line6(h.lcd[lcd].data()+y*256,sc.comp6.data(),256,u.master_bright>>14,std::min<uint32_t>(16,u.master_bright&31u));
 }
 h.rows[y]=1;
}
static HoverWorldComposite* hoverWorldCommit(WorldFrame& w,unsigned buffer){
 auto& h=hoverWorlds[buffer];if(!h.active||!h.token)return nullptr;
 if(h.committed)return &h;
 // android_world follows scanout drain. Complete all native rows or none.
 if(w.width!=h.width||w.height!=h.height||w.hoverOwner!=h.owner||w.hoverPoseClock!=h.clock||w.hoverStage!=h.stage||w.pauseHud||w.pauseSprites||w.fadeBlack||w.flightWhite||w.openingAlpha||effect_mode||g_present_capture_active||!rush_hover_capture_absent_qa()||(!std::all_of(h.rows.begin(),h.rows.end(),[](uint8_t v){return v==1;})||!rush_hover_mixed_identity_exact_qa(h.token,h.clock,h.owner,h.stage,h.mixed))){
   if(!rush_hover_playable_qa()||h.clock%60u==0)std::fprintf(stderr,"[HOVER_WORLD_FALLBACK] t=%u clock=%u rows=%u\n",h.token,h.clock,unsigned(std::count(h.rows.begin(),h.rows.end(),1)));h.active=false;return nullptr;
 }
 unsigned changed=0;for(size_t i=0;i<h.pixels.size();++i)changed+=h.pixels[i]!=w.pixels[i];
 if(!changed){h.active=false;return nullptr;}
 std::copy(h.pixels.begin(),h.pixels.end(),w.pixels);std::copy(h.layers.begin(),h.layers.end(),w.layers);std::memcpy(w.mask,h.mask,sizeof h.mask);h.committed=true;
 static unsigned commits=0;++commits;if(!rush_hover_playable_qa()||commits%60u==1u)std::fprintf(stderr,"[HOVER_WORLD_PRESENT] t=%u clock=%u owner=%08x stage=%u rows=192 changed=%u width=%d height=%d\n",h.token,h.clock,h.owner,h.stage,changed,w.width,w.height);
 return &h;
}
