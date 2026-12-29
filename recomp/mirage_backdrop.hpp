#pragma once
#include <algorithm>
namespace rush_mirage {
// z31/z32 share a 512x512 source atlas: desert, roof cap, then interior.
// Follow ordinary-view parallax phase, stretching the *whole background*
// uniformly to the context frame; never stitch independent LCD phases.
struct Backdrop {
    int first=0,rows=0,columns=0,x=0,w=0,h=0;
    static Backdrop phase(int baseL,int baseT,int baseW,int baseH,
                          int w,int h,int extentY,int sourceH) {
        const int rows=std::min(sourceH,baseH);
        const int first=std::clamp(baseT*(sourceH-rows)/std::max(1,extentY-baseH),0,sourceH-rows);
        const int columns=std::clamp((w*rows+h/2)/h,1,896);
        const int overscan=baseW/2-128;
        const int x=(baseL+overscan)/8-overscan;
        return {first,rows,columns,x,w,h};
    }
    int row(int y)const{return first+std::min(rows-1,y*rows/h);}
    int column(int x)const{return std::min(columns-1,x*columns/w);}
};
}
