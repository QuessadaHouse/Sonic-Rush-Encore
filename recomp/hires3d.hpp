#pragma once
// Internal 3D resolution for the desktop presenter.
//
// The DS picture is always composed at its native size, exactly as at 1x. When
// a higher 3D resolution is selected, this pass enlarges that finished picture
// and puts the renderer's extra samples back where a 3D pixel is actually what
// the player sees. It decides that by comparing the finished picture with the
// native 3D raster: a pixel covered by 2D art, a menu, a HUD, a translucent
// effect or a fade no longer matches and simply keeps its native colour.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace encore {
class Hires3D {
    std::vector<uint32_t> out;
    std::vector<uint8_t> state;            // one per picture pixel, with a border
    uint32_t tone[256]{};
    int tonedFor=-1;
    enum : uint8_t { Flat=0, Solid=1, Edge=2 };

    // 6-bit DS channel -> 8 bits, through the frame's master brightness.
    void setTone(int bright) {
        if(bright==tonedFor) return;
        tonedFor=bright;
        const int mode=bright>>14,f=std::min(16,bright&31);
        for(int v=0;v<256;++v) {
            int c=(v*63+127)/255;
            if(mode==1) c=std::min(63,c+(((63-c)*f)>>4));
            if(mode==2) c-=(c*f+15)>>4;
            tone[v]=uint32_t(c<<2|c>>4);
        }
    }
    uint32_t color(uint32_t c) const {
        return tone[c&255]|tone[c>>8&255]<<8|tone[c>>16&255]<<16|0xff000000u;
    }
    static uint32_t mix(uint32_t a,uint32_t b,uint32_t t) { // t: 0..255 of a
        const uint32_t rb=((a&0xff00ffu)*t+(b&0xff00ffu)*(255-t))>>8&0xff00ffu;
        const uint32_t g=((a&0x00ff00u)*t+(b&0x00ff00u)*(255-t))>>8&0x00ff00u;
        return rb|g|0xff000000u;
    }

public:
    int width=0,height=0,replaced=0,opaque=0;

    // image: cols x rows picture. raster: (rw*n) x (192*n) texels whose native
    // pixel (0,0) lies at (ox,oy) of the picture. Returns null if nothing in
    // this frame can gain from it.
    const uint32_t* compose(const uint32_t* image,int cols,int rows,
                            const uint32_t* raster,int rw,int n,int bright,int ox,int oy) {
        const int x0=std::max(0,ox),x1=std::min(cols,ox+rw),y0=std::max(0,oy),y1=std::min(rows,oy+192);
        if(n<2 || x0>=x1 || y0>=y1) return nullptr;
        setTone(bright);
        const int stride=cols+2,pitch=rw*n;
        state.assign(size_t(stride)*(rows+2),Flat);
        auto at=[&](int x,int y)->uint8_t& { return state[size_t(y+1)*stride+x+1]; };
        replaced=opaque=0;
        for(int y=y0;y<y1;++y) {
            const auto* src=raster+size_t(y-oy)*n*pitch;
            for(int x=x0;x<x1;++x) {
                const uint32_t c=src[(x-ox)*n];
                if((c>>24)!=255) continue;
                ++opaque;
                if(!((image[y*cols+x]^color(c))&0xffffffu)) { at(x,y)=Solid; ++replaced; }
            }
        }
        // A raster the game is not showing still matches here and there by chance.
        if(replaced*4<opaque || !replaced) return nullptr;
        // A silhouette can cross a native pixel whose own sample missed it.
        // Only follow it from a pixel that is visibly 3D.
        for(int y=y0;y<y1;++y) {
            const auto* src=raster+size_t(y-oy)*n*pitch;
            for(int x=x0;x<x1;++x) if(at(x,y)==Flat && (src[(x-ox)*n]>>24)!=255 &&
                (at(x-1,y)==Solid || at(x+1,y)==Solid || at(x,y-1)==Solid || at(x,y+1)==Solid)) at(x,y)=Edge;
        }
        width=cols*n; height=rows*n;
        out.resize(size_t(width)*height);
        for(int y=0;y<rows;++y) {
            const auto* in=image+size_t(y)*cols;
            auto* row=out.data()+size_t(y)*n*width;
            for(int x=0;x<cols;++x) std::fill_n(row+x*n,n,in[x]);
            for(int j=1;j<n;++j) std::memcpy(row+j*width,row,size_t(width)*4);
            if(y<y0 || y>=y1) continue;
            const auto* line=&at(0,y);
            for(int x=x0;x<x1;++x) {
                if(line[x]==Flat) continue;
                const auto* src=raster+size_t(y-oy)*n*pitch+(x-ox)*n;
                for(int j=0;j<n;++j) for(int i=0;i<n;++i) {
                    const uint32_t c=src[j*pitch+i],a=c>>24;
                    auto& pixel=row[j*width+x*n+i];
                    if(a==255) { pixel=color(c); continue; }
                    // The 3D ends inside this pixel: show what lies beside it.
                    uint32_t under=in[x];
                    if(line[x]==Solid) {
                        const int dx=2*i<n?-1:1,dy=2*j<n?-1:1;
                        if(x+dx>=0 && x+dx<cols && line[x+dx]!=Solid) under=in[x+dx];
                        else if(y+dy>=0 && y+dy<rows && at(x,y+dy)!=Solid) under=image[size_t(y+dy)*cols+x];
                        else if(x-dx>=0 && x-dx<cols && line[x-dx]!=Solid) under=in[x-dx];
                        else if(y-dy>=0 && y-dy<rows && at(x,y-dy)!=Solid) under=image[size_t(y-dy)*cols+x];
                    }
                    pixel=a?mix(color(c),under,a):under;
                }
            }
        }
        return out.data();
    }
};
}
