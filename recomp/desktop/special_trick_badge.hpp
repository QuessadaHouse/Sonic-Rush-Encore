#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include <array>
#include <limits>
#include "special_pad_v3.hpp"
#include "localized_options.hpp"
namespace desktop {
struct TrickBadgeRect {int x=0,y=0,w=0,h=0;bool valid=false;};
inline bool overlaps(TrickBadgeRect a,TrickBadgeRect b,int pad=0){
    return a.valid&&b.valid&&a.x<b.x+b.w+pad&&a.x+a.w+pad>b.x&&a.y<b.y+b.h+pad&&a.y+a.h+pad>b.y;
}
inline std::array<TrickBadgeRect,8> trickBadgeLayout(int width,const TrickState& t,bool /*keyboard*/,int badgeWidth=18){
    std::array<TrickBadgeRect,8> placed{};
    const int shift=(width-256)/2;
    const unsigned count=std::min<unsigned>(t.count,8);
    // Lay out all native target positions, even completed ones, so remaining labels never jump.
    for(unsigned i=0;i<count;++i){
        const int w=badgeWidth,h=20;
        const int px=shift+t.points[i].x,py=t.points[i].y;
        int best=std::numeric_limits<int>::max();
        for(int cy=30;cy<=158;cy+=2)for(int cx=w/2+1;cx<width-w/2;cx+=2){
            TrickBadgeRect a{cx-w/2,cy-h/2,w,h,true};
            if(a.x<2||a.x+w>width-2||a.y<20||a.y+h>169)continue;
            bool occupied=false;
            for(unsigned j=0;j<count;++j){
                const int qx=shift+t.points[j].x,qy=t.points[j].y;
                const int dx=std::max({a.x-qx,qx-(a.x+w-1),0}),dy=std::max({a.y-qy,qy-(a.y+h-1),0});
                if(dx*dx+dy*dy<18*18){occupied=true;break;}
            }
            for(unsigned j=0;j<i;++j)if(overlaps(a,placed[j],2)){occupied=true;break;}
            if(occupied)continue;
            const int dx=cx-px,dy=cy-py;
            // Prefer beside the balloon, not over the avatar or native HUD.
            const int cost=dx*dx+dy*dy+2*dy*dy+(dx<0?1:0);
            if(cost<best){best=cost;placed[i]=a;}
        }
    }
    return placed;
}
inline const uint32_t* trickBadge(const uint32_t* source,int width,int height,const TrickState& t,std::vector<uint32_t>& out,bool keyboard=false,const std::array<std::wstring,4>& names={}){
    if(!source||width<256||width>1024||height!=192||!t.active||t.step>=t.count||t.count>8)return source;
    out.assign(source,source+width*height);
    // A/B/X/Y and native keyboard labels Z/X/A/S; 2x pixel-art glyphs.
    static constexpr uint8_t glyph[6][7]={
      {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},
      {31,1,2,4,8,16,31},{15,16,16,14,1,1,30}};
        // Coordinates do not change within a native pattern. Cache the placement;
    // progress/timer changes affect only coloring and which badges are painted.
    int badgeWidth=18;for(auto& name:names)if(name.size()>1)badgeWidth=26;
    struct Cache {int width=0,badgeWidth=0;bool keyboard=false;unsigned count=0;std::array<TrickState::Point,8> points{};std::array<TrickBadgeRect,8> rects{};};
    static thread_local Cache cache;
    bool same=cache.width==width&&cache.badgeWidth==badgeWidth&&cache.keyboard==keyboard&&cache.count==t.count;
    for(unsigned j=0;same&&j<t.count;++j)same=cache.points[j].x==t.points[j].x&&cache.points[j].y==t.points[j].y;
    if(!same){cache.width=width;cache.badgeWidth=badgeWidth;cache.keyboard=keyboard;cache.count=t.count;cache.points=t.points;cache.rects=trickBadgeLayout(width,t,keyboard,badgeWidth);}
    const auto& placed=cache.rects;
    for(unsigned i=t.step;i<t.count;++i){
        const auto a=placed[i];if(!a.valid)continue;
        const auto b=SpecialPadV2::button(t.points[i]);const bool active=i==t.step;
        const uint32_t color=b==1?0xff218b3bu:b==2?0xffc73d36u:b==1024?0xff225cadu:0xffc18b0au;
        const uint32_t fill=active?color:0xff303949u;
        for(int y=0;y<a.h;++y)for(int x=0;x<a.w;++x){
            if((x==0||x==a.w-1)&&(y==0||y==a.h-1))continue;
            const bool edge=x==0||x==a.w-1||y==0||y==a.h-1;
            const bool inner=x==1||x==a.w-2||y==1||y==a.h-2;
            out[(a.y+y)*width+a.x+x]=edge?0xff111827u:inner?(active?0xffffefadu:0xff667184u):fill;
        }
        unsigned gi=keyboard?(b==1?4:b==2?2:b==1024?0:5):(b==1?0:b==2?1:b==1024?2:3);
        const auto& name=names[b==1?0:b==2?1:b==1024?2:3];
        if(!name.empty()){
            const wchar_t basic[]=L"ABXYZS";
            const wchar_t* found=name.size()==1?wcschr(basic,name[0]):nullptr;
            if(found&&*found)gi=unsigned(found-basic);
            else {
                // The same physical key displayed by the Controls dialog.
                auto mask=pixel_mask(name.c_str(),a.w-4,9);
                if(mask.w>0){
                   const int scale=mask.w*2<=a.w-4?2:1;
                   const int x0=a.x+(a.w-mask.w*scale)/2,y0=a.y+(a.h-mask.h*scale)/2;
                   for(int y=0;y<mask.h;y++)for(int x=0;x<mask.w;x++)if(mask.p[y*mask.w+x])
                       for(int yy=0;yy<scale;yy++)for(int xx=0;xx<scale;xx++)
                           out[(y0+y*scale+yy)*width+x0+x*scale+xx]=active?0xffffffffu:0xffa8b3c4u;
                   continue;
                }
            }
        }
        for(int y=0;y<7;++y)for(int x=0;x<5;++x)if(glyph[gi][y]&(1u<<(4-x)))
            for(int yy=0;yy<2;++yy)for(int xx=0;xx<2;++xx)
                out[(a.y+3+2*y+yy)*width+a.x+(a.w-10)/2+x*2+xx]=active?0xffffffffu:0xffa8b3c4u;
    }
    return out.data();
}
}
