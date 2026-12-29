#pragma once
#include <algorithm>
#include <cstdint>

// A native status-LCD crop, not a generated caption. Geometry comes from
// the nontransparent pixels of USA Rev0 bg2/navi/b_bal.bbg (ID 1096).
// Both partners use this mask with their own native palettes and text bank.
// Preserve original HP art at 1:1. Keep the clock band clear at narrow widths.
namespace boss_hud {
constexpr int w=98,h=47;
struct Rect { int x,y; };
inline constexpr Rect layout(int width,bool opening) {
    const int x=width-w-3;
    // Fixed anchor: narrow screens put the panel just below the clock,
    // with a one-pixel right margin for the central GO card to stay clear.
    (void)opening;
    return x>=width/2+47 ? Rect{x,3} : Rect{width-w-1,22};
}
inline constexpr bool overlaps(int x,int y,int bw,int bh,Rect r) {
    return x<r.x+w && x+bw>r.x && y<r.y+h && y+bh>r.y;
}
}
namespace boss_speech {
constexpr int lcdW=256, lcdH=192;
constexpr int srcLeft=6, srcRight=186, srcTop=6, srcBottom=54;
struct Span { int left, right; }; // exclusive right
struct Box { int x=0,y=0,width=0,height=0,cut=154; bool shown=false; };
constexpr uint32_t tailsBorder=0xff494949u, tailsFill=0xff92fbebu;
constexpr uint32_t creamBorder=0xff690800u, creamFill=0xfffbdbaau;
constexpr uint32_t white=0xfffbfbfbu;

inline constexpr Span mask(int y) {
    if (y>=6 && y<=13) return {20-y,172+y};
    if (y>=14 && y<=33) return {6,186};
    if (y>=34 && y<=41) return {y-27,219-y};
    if (y>=42 && y<=53) return {154+2*(y-42),std::min(178,173+(y-41)/2)};
    return {0,0};
}
inline uint32_t fill(const uint32_t* status) {
    if (!status) return 0;
    const auto at=[&](int x,int y){return status[y*lcdW+x];};
    const auto border=at(14,6);
    const auto bg=border==tailsBorder?tailsFill:border==creamBorder?creamFill:0u;
    // Shape and palette anchors lie outside every language's text art.
    // Existing showBossPanel() also validates the entire native status HUD.
    if (!bg || at(177,6)!=border || at(6,20)!=border || at(185,20)!=border ||
        at(16,8)!=white || at(175,8)!=white || at(8,20)!=white || at(183,20)!=white ||
        at(10,16)!=bg || at(181,16)!=bg || at(14,41)!=border || at(177,53)!=border)
        return 0;
    return bg;
}
inline Box layout(const uint32_t* status,int width,bool opening,bool hp=true) {
    Box out;
    if (width<lcdW || width>448) return out;
    const auto bg=fill(status);
    if (!bg) return out;
    // The native line is 144x16, placed at (16,16). Keep every actual glyph
    // pixel (incl. Japanese multicolour antialias) at 1:1. Remove only blank
    // interior columns before the original tail. The right cap/tail move as
    // one intact piece; no resizing or resampling of letters or artwork.
    int lastInk=23; bool hasInk=false;
    for(int y=16;y<32;++y) for(int x=16;x<160;++x) {
        if(status[y*lcdW+x]!=bg) {lastInk=std::max(lastInk,x);hasInk=true;}
    }
    if(!hasInk) return out;
    out.cut=std::clamp(lastInk+8,106,154);
    // Verify the seam is completely empty over the interior, not just the
    // measured text line. Fall back to the full native width on any anomaly.
    for(int y=14;y<=33;++y) for(int x=out.cut;x<154;++x)
        if(status[y*lcdW+x]!=bg) out.cut=154;
    out.width=srcRight-srcLeft-(154-out.cut);
    out.height=srcBottom-srcTop;
    out.x=4;
    out.y=21; // native ring/time HUD ends above this row
    // At 4:3, an unusually long line can enter the existing HP area.
    if(hp && out.x+out.width>width-80) out.y=41;
    // During the native GO card, ensure the bubble doesn't cover the centre
    // lettering; move under the announcement for these opening scanouts only.
    if(opening && out.x+out.width>(width-76)/2) out.y=71;
#ifdef _WIN32
    // The 1:1 PC HP panel must not overwrite the native speech glyphs.
    if(hp) {
        const auto r=boss_hud::layout(width,opening);
        if(boss_hud::overlaps(out.x,out.y,out.width,out.height,r))
            out.y=r.y+boss_hud::h+2;
    }
#endif
    out.shown=true;
    return out;
}
inline bool draw(const uint32_t* status,uint32_t* output,int width,bool opening,bool hp=true) {
    if(!output) return false;
    const auto b=layout(status,width,opening,hp);
    if(!b.shown) return false;
    for(int y=srcTop;y<srcBottom;++y) {
        const auto span=mask(y);
        for(int x=span.left;x<span.right;++x) {
            if(x>=b.cut && x<154) continue;
            const int dx=b.x+x-srcLeft-(x>=154?154-b.cut:0);
            output[(b.y+y-srcTop)*width+dx]=status[y*lcdW+x];
        }
    }
    return true;
}
}
