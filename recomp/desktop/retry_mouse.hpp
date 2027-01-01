#pragma once
#include "layout.hpp"
#include <cmath>
namespace desktop {
// Shared geometry for the original retry card, and the modal-only click ruler.
struct RetryButtonGeometry {
    static constexpr int panelWidth=184,panelHeight=96;
    static constexpr int top(int h) {return (h-panelHeight)/2+13;}
    static constexpr int cx(int w,int i){return w/2+(i?38:-38);}
    static constexpr int cy(int h){return top(h)+70;}
    static constexpr bool inside(int x,int y,int w,int h,int cut) {
        if(x<0||y<0||x>=w||y>=h)return false;
        const int inset=std::max({0,cut-y,cut-(h-1-y)});
        return x>=inset&&x<w-inset;
    }
    static constexpr int hit(int x,int y,int w,int h,unsigned selected){
        for(int i=0;i<2;++i){
            const bool active=i==int(selected);
            const int bw=active?72:62,bh=active?32:24,cut=active?6:4;
            if(inside(x-(cx(w,i)-bw/2),y-(cy(h)-bh/2),bw,bh,cut))return i;
        }
        return -1;
    }
};
class RetryMouse {
    int cols_=0,rows_=0,pressed_=-1,pending_=-1;
    unsigned selected_=0;
    bool enabled_=false,menu_=true;
    int hit(int x,int y,int w,int h)const {
        if(!enabled_||cols_<=0||rows_<=0||w<=0||h<=0)return -1;
        const Layout l(cols_,rows_,w,h,menu_);
        if(l.cw<=0||l.ch<=0)return -1;
        const int rx=x-l.x(),ry=y-l.y();
        if(rx<0||ry<0||rx>=l.cw||ry>=l.ch)return -1;
        return RetryButtonGeometry::hit(int((double(rx)+.5)*cols_/l.cw),int((double(ry)+.5)*rows_/l.ch),cols_,rows_,selected_);
    }
public:
    bool active()const{return enabled_;}
    bool holding()const{return pressed_>=0;}
    void begin(int cols,int rows,unsigned selected,bool menu){cancel();enabled_=true;update(cols,rows,selected,menu);}
    void update(int cols,int rows,unsigned selected,bool menu){cols_=cols;rows_=rows;selected_=selected;menu_=menu;}
    void cancel(){pressed_=pending_=-1;}
    void end(){cancel();enabled_=false;}
    bool down(int x,int y,int w,int h){
        if(!enabled_||pending_>=0)return false;
        pressed_=hit(x,y,w,h);return holding();
    }
    bool up(int x,int y,int w,int h){
        if(!enabled_)return false;
        const bool captured=holding();
        if(captured&&pressed_==hit(x,y,w,h)&&pending_<0)pending_=pressed_;
        pressed_=-1;return captured;
    }
    int take(){const int choice=pending_;pending_=-1;return choice;}
};
}
