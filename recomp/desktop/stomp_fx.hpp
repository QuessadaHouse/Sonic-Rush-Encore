#pragma once
// Original host-only pixel-art Stomp animation, private QA gate. No copied
// assets/music/audio, guest state, hitboxes, physics or camera modifications.
#include <cstdint>
#include <algorithm>
#include <array>
#include <initializer_list>
#include <cstdlib>
namespace encore_stomp_fx {
enum class Phase:uint8_t {None,Descending,Landing,EnemyPending,EnemyImpact};
enum class Style:uint8_t {Sonic,SuperSonic,Blaze,BurningBlaze};
inline bool transformed(Style s){return s==Style::SuperSonic||s==Style::BurningBlaze;}
inline bool flaming(Style s){return s==Style::Blaze||s==Style::BurningBlaze;}
struct Sample {Phase phase=Phase::None;Style style=Style::Sonic;unsigned age=0;int x=0,y=0;};
struct Observation {
 uint32_t owner=0,stage=0,tick=0,target=0;uint64_t epoch=0;int32_t rawX=0,rawY=0;int gauge=0;
 bool valid=false,descending=false,ground=false,landingGap=false,enemyBounce=false;
};
class Witness {
 struct Snapshot {uint32_t tick=0;Phase phase=Phase::None;unsigned age=0;int32_t x=0,y=0;bool valid=false;};
 std::array<Snapshot,4> history_{};
 uint32_t owner_=0,stage_=0,start_=0,last_=0,phaseStart_=0,lastDescent_=0,lastTarget_=0,impactTarget_=0;
 uint64_t epoch_=0;int32_t impactX_=0,impactY_=0,gapX_=0,gapY_=0;uint32_t gapTick_=0;int lastGauge_=0;
 Phase phase_=Phase::None;Style style_=Style::Sonic;bool witnessed_=false,gap_=false;
 static bool close(int32_t a,int32_t b,int limit){const int64_t d=int64_t(a)-b;return d>=-limit&&d<=limit;}
 void remember(uint32_t t,Phase p,unsigned age,int32_t x,int32_t y){history_[t%history_.size()]={t,p,age,x,y,true};}
 void impact(const Observation& o,Phase p){
  phase_=p;phaseStart_=o.tick;impactX_=o.rawX;impactY_=o.rawY;
  // The gap by itself is not a landing. Only after the next real grounded
  // callback confirms it may its nearby, earlier contact point be used.
  if(p==Phase::Landing&&gap_&&o.tick-gapTick_==1u&&close(o.rawX,gapX_,10*256)&&close(o.rawY,gapY_,10*256)){
   impactX_=gapX_;impactY_=gapY_;
  }
  gap_=false;remember(o.tick,p,0,o.rawX,o.rawY);
 }
public:
 bool active()const{return phase_!=Phase::None;}uint32_t owner()const{return owner_;} uint32_t stage()const{return stage_;}Style style()const{return style_;}
 Phase phase()const{return phase_;}uint32_t lastTick()const{return last_;}
 void reset(){*this={};}
 // ONLY after a committed native spin Stomp impulse. Native animation/state
 // stays stock; host presentation follows the actual submitted projection.
 void begin(uint32_t owner,uint32_t stage,uint64_t epoch,uint32_t tick,Style style,uint32_t target,int gauge){
  reset();if(!owner||!epoch||(stage&255u)>=7u||(stage>>8)>=2u)return;
  owner_=owner;stage_=stage;epoch_=epoch;start_=last_=phaseStart_=lastDescent_=tick;style_=style;phase_=Phase::Descending;lastTarget_=target;lastGauge_=gauge;
 }
 void observe(const Observation& o){
  if(!active())return;
  if(!o.valid||o.owner!=owner_||o.stage!=stage_||o.epoch!=epoch_||o.tick<last_||o.tick-last_>2u){reset();return;}
  last_=o.tick;
  if(phase_==Phase::Descending){
   if(o.tick-start_>48u){reset();return;}
   if(o.descending){witnessed_=true;lastDescent_=o.tick;gap_=false;lastTarget_=o.target;lastGauge_=o.gauge;remember(o.tick,Phase::Descending,o.tick-start_,o.rawX,o.rawY);return;}
   // A true native enemy bounce after witnessed descent and native +400
   // reward, not a fabricated ground impact. Target removal may be one tick later.
   if(o.enemyBounce&&lastTarget_&&o.gauge==lastGauge_+400&&(witnessed_||o.tick-start_<=1u)&&o.tick-lastDescent_<=2u){
    impactTarget_=lastTarget_;impactX_=o.rawX;impactY_=o.rawY;phaseStart_=o.tick;gap_=false;
    if(o.target!=impactTarget_){phase_=Phase::EnemyImpact;remember(o.tick,phase_,0,impactX_,impactY_);}else phase_=Phase::EnemyPending;return;
   }
   // Native landing callback can precede contact flag by one tick.
   if(o.landingGap&&witnessed_&&o.tick-lastDescent_<=1u){gap_=true;gapTick_=o.tick;gapX_=o.rawX;gapY_=o.rawY;return;}
   // An impulse may reach the ground in the very first advancing tick.
   // Genuine grounded callback + accepted airborne impulse are sufficient.
   if(o.ground&&(witnessed_||o.tick-start_<=1u)&&o.tick-lastDescent_<=2u){impact(o,Phase::Landing);return;}
   reset();return;
  }
  if(phase_==Phase::EnemyPending){
   if(o.tick-phaseStart_>2u||!close(o.rawX,impactX_,10*256)||!close(o.rawY,impactY_,10*256)){reset();return;}
   if(o.target!=impactTarget_){phase_=Phase::EnemyImpact;remember(o.tick,phase_,o.tick-phaseStart_,o.rawX,o.rawY);}return;
  }
  const bool landed=phase_==Phase::Landing;
  // The immutable contact point is a world effect, not part of the actor.
  // A6BA Blaze fall native 961->962 moves +3679 (14.37px), instantly
  // invalidating the former 10px limit before the one-tick-lagged pose
  // could show the impact. Keep authentic per-pose actor history while
  // projecting the separate witnessed contact; only the root camera
  // submission proves where the impact is drawn. A later step or edge
  // departure is not a second contact, and never extends the effect.
  const int xLimit=(landed?96:10)*256,yLimit=(landed?64:10)*256;
  if(o.tick-phaseStart_>(landed?11u:7u)||!close(o.rawX,impactX_,xLimit)||!close(o.rawY,impactY_,yLimit)){reset();return;}
  remember(o.tick,phase_,o.tick-phaseStart_,o.rawX,o.rawY);
 }
 bool sample(uint32_t worldClock,uint32_t poseClock,int sx,int sy,int32_t drawnX,int32_t drawnY,Sample& out)const{
  // The exact front world and actual submitted pose clock are passed by
  // renderer. Match a recorded native observation; never infer a stale pose
  // from live actor coordinates or wall time. Bounded history only.
  if(!active()||gap_||phase_==Phase::EnemyPending||poseClock>worldClock||worldClock-poseClock>2u||poseClock>last_||last_-poseClock>3u)return false;
  const auto& hit=history_[poseClock%history_.size()];if(!hit.valid||hit.tick!=poseClock||hit.phase==Phase::None)return false;
  if(!close(drawnX,hit.x,10*256)||!close(drawnY,hit.y,10*256))return false;
  if(hit.phase!=Phase::Descending){
   // Validate the pose against the actor history above, not against the
   // impact coordinates. Translate the frozen contact using the exact
   // submitted camera/pose; it does not slide as the actor runs away.
   sx+=int((int64_t(impactX_)-drawnX)/256);sy+=int((int64_t(impactY_)-drawnY)/256);
  }
  out={hit.phase,style_,hit.age,sx,sy};return true;
 }
};
struct Palette {uint32_t edge,main,hot,white;};
inline Palette palette(Style s){
 switch(s){
 case Style::SuperSonic:return {0xffd88a08u,0xffffd72bu,0xfffff294u,0xfffffff1u};
 case Style::Blaze:return {0xffbf3829u,0xffff8035u,0xffffcc79u,0xfffff1cdu};
 case Style::BurningBlaze:return {0xffb01c63u,0xffff55a6u,0xffffb45du,0xffffecf7u};
 default:return {0xff1765d9u,0xff32c5ffu,0xffa9efffu,0xfff4ffffu};
 }
}
inline uint32_t mix(uint32_t old,uint32_t col,unsigned a){
 unsigned r=((old>>16&255)*(255-a)+(col>>16&255)*a+127)/255;
 unsigned g=((old>>8&255)*(255-a)+(col>>8&255)*a+127)/255;
 unsigned b=((old&255)*(255-a)+(col&255)*a+127)/255;
 return (old&0xff000000u)|(r<<16)|(g<<8)|b;
}
// Native DS texels, animated on simulation ticks. Only BG1 backdrop pixels;
// native character, terrain, 3D, HUD, OBJ, menu and camera are never overwritten.
// Tail points UP because the player travels DOWN; centered in exact submitted
// native world projection, not stretched/rotated from an unrelated boost sprite.
inline unsigned draw(uint32_t* dst,const uint8_t* layers,int w,int h,const Sample& s){
 if(!dst||!layers||w<256||w>896||h<192||h>448||s.phase==Phase::None||s.phase==Phase::EnemyPending||s.x<0||s.x>=w||s.y<0||s.y>=h)return 0;
 if((s.phase==Phase::Descending&&s.age>48u)||(s.phase==Phase::Landing&&s.age>11u)||(s.phase==Phase::EnemyImpact&&s.age>7u))return 0;
 const auto p=palette(s.style);const bool flame=flaming(s.style),super=transformed(s.style);unsigned writes=0;
 auto pixel=[&](int x,int y,uint32_t c,unsigned a){
  // Clip outer display area and upper/lower HUD bands even if its color was
  // composited without an OBJ tag. Allow center to be cropped at native edges.
  if(x<14||x>=w-14||y<32||y>=h-22)return;
  int at=y*w+x;if((layers[at]&31u)!=2u)return;
  uint32_t next=mix(dst[at],c,std::min(255u,a));if(next!=dst[at]){dst[at]=next;++writes;}
 };
 if(s.phase==Phase::Descending){
  // Near-opaque continuous boost column. Core never dithers into dots;
  // modulation is confined to the silhouette and secondary speed streaks.
  const int length=(super?53:46)+(int(s.age%3)-1)*2,base=super?14:12;
  for(int i=3;i<length;++i){
   const int remain=length-i;
   const int radius=std::max(1,(remain*base+length/2)/length);
   const int sway=flame?((int(s.age*3)+i*2)%7-3)*(i/15+1)/3:((i+int(s.age*4))%7-3)/5;
   const unsigned opacity=unsigned(std::max(105,255-i*3));
   const int cy=s.y-5-i;
   for(int dx=-radius-2;dx<=radius+2;++dx){
    const int a=std::abs(dx);const int rel=a-radius;
    if(rel>0){
     // Soft 1-2 pixel colored fringe, optional flame tips only.
     if(rel==2&&((i+dx+int(s.age))%3==0))continue;
     pixel(s.x+sway+dx,cy,p.edge,opacity/(rel+3));continue;
    }
    if(a==radius&&flame&&i>length*2/3&&((i+dx+int(s.age))%5==0))continue;
    const uint32_t c=a==radius?p.edge:(a*3>=radius*2?p.main:(a<=std::max(1,radius/4)?p.white:p.hot));
    const unsigned v=a==radius?opacity*3/4:(a<=std::max(1,radius/4)?std::min(255u,opacity+35):opacity);
    pixel(s.x+sway+dx,cy,c,v);
   }
  }
  // Streaks outside the solid plume amplify its downward direction,
  // preserving the game's real actor and attack sprites in front of it.
  for(int side:{-1,1})for(unsigned k=0;k<5;k++){
   const int off=int((s.age*5+k*11)%42u),x=s.x+side*(11+int(k)*2+(flame?int((s.age+k)%3):0)),y=s.y-7-off;
   const int n=flame?4+int(k%3):7+int(k%3);
   for(int j=0;j<n;++j)pixel(x+side*(flame?j/4:0),y-j,j<2?p.white:p.main,unsigned(std::max(55,235-j*22)));
  }
 }else{
  const bool ground=s.phase==Phase::Landing;const int age=int(s.age);
  const int radius=(ground?(super?13:11):7)+age*3;
  const int cy=s.y+(ground?8:0);
  const unsigned alpha=unsigned(std::max(40,255-age*(ground?18:26)));
  // Flattened shockwave with a solid colored rim and hot inner line.
  // Its upper half rises above the contact plane, so terrain-masked
  // landing pixels do not erase the visible splash in dense scenes.
  const int arcHeight=std::max(5,radius/3);
  for(int x=-radius;x<=radius;++x){
   const int dy=-(radius*radius-x*x)*arcHeight/(radius*radius);
   pixel(s.x+x,cy+dy,p.edge,alpha);
   pixel(s.x+x,cy+dy-1,p.main,alpha);
   pixel(s.x+x,cy+dy-2,p.hot,alpha);
   if(age<5)pixel(s.x+x,cy+dy-3,p.white,alpha*3/4);
   if(!ground)pixel(s.x+x,cy-dy,p.main,alpha*2/3);
  }
  // Short central contact flash and two upward dust/energy banks.
  // Strictly backdrop-only; no halo on the player, HUD, or metatiles.
  if(age<4){
   for(int y=0;y<7-age;++y)for(int dx=-(8-age*2-y/2);dx<=8-age*2-y/2;++dx)
    pixel(s.x+dx,cy-y-6,p.hot,alpha*3/4);
  }
  for(int side:{-1,1})for(int k=0;k<5;++k){
   const int x=s.x+side*(6+k*4+age*(2+k%2));
   const int y=cy-5-k*3-age*(flame?2:1);
   const int rw=std::max(1,4-int(k/2)-age/5),rh=std::max(1,3-age/6);
   for(int dy=-rh;dy<=rh;++dy)for(int dx=-rw;dx<=rw;++dx){
    if(dx*dx*rh*rh+dy*dy*rw*rw>rw*rw*rh*rh)continue;
    const auto c=(dy<0&&std::abs(dx)<=1)?p.hot:p.main;
    pixel(x+dx,y+dy,c,alpha*(ground?3:2)/4);
   }
   pixel(x+side*(2+age/3),y-3,p.white,alpha);
  }
 }
 return writes;
}
}
