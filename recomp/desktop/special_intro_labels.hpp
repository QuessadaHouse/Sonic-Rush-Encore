#pragma once
#include <array>
#include <string>
#include <vector>
#include "localized_options.hpp"
#include "input_mapping.hpp"

namespace desktop {
// The guest's Special Stage intro is composed from two LCDs. Its 116x113
// touch panel becomes 72x65, and nearest-neighbor reduction drops pixels from
// small lettering. Leave the guest panel, blink, logo, model, and layout alone;
// rasterize only the labels at the final 192-row grid.
class SpecialIntroLabels {
    std::vector<uint32_t> frame;
    std::array<LocalizedMask,3> prompt;
    LocalizedMask ticker;
    std::array<uint32_t,72*65> blankPanel{};
    bool blankValid=false;
    int lastLanguage=-1;
    std::wstring lastButton;
    bool lastController=false,wasVisible=false;
    unsigned scroll=0;

    static bool cyan(uint32_t c) {
        const auto r=(c>>16)&255u,g=(c>>8)&255u,b=c&255u;
        return r<80&&g>80&&b>120&&b+20>=g;
    }
    static bool light(uint32_t c) {
        const auto r=(c>>16)&255u,g=(c>>8)&255u,b=c&255u;
        return r>190&&g>190&&b>190&&std::max({r,g,b})-std::min({r,g,b})<=24;
    }
    static bool dark(uint32_t c){return ((c>>16)&255u)<24&&((c>>8)&255u)<24&&(c&255u)<24;}
    static bool neutralInk(uint32_t c) {
        const auto r=(c>>16)&255u,g=(c>>8)&255u,b=c&255u;
        return std::max({r,g,b})>24&&std::max({r,g,b})-std::min({r,g,b})<=32;
    }
    static bool borderInk(uint32_t c) {
        const auto r=(c>>16)&255u,g=(c>>8)&255u,b=c&255u;
        return light(c)||dark(c)||(r<20&&g>=80&&g<=120&&b>=200);
    }
    void prepare(int lang,const std::wstring& button,bool controller) {
        if(lastLanguage==lang&&lastButton==button&&lastController==controller)return;
        lastLanguage=lang;lastButton=button;lastController=controller;
        static constexpr const wchar_t* first[]={L"TOUCH OR",L"TOUCHE OU",L"TIPPE ODER",L"TOCCA O",L"TOCA O",L"\u30bf\u30c3\u30c1\u304b",L"TOQUE OU"};
        static constexpr const wchar_t* press[]={L"PRESS ",L"PRESSE ",L"DR\u00dcCKE ",L"PREMI ",L"PULSA ",L"",L"APERTE "};
        static constexpr const wchar_t* last[]={L"TO START",L"POUR JOUER",L"ZUM START",L"PER GIOCARE",L"PARA JUGAR",L"\u3067\u30b9\u30bf\u30fc\u30c8",L"PRA SEGUIR"};
        static constexpr const wchar_t* caption[]={L"TOUCH, D-PAD OR STICK",L"TACTILE, CROIX OU STICK",L"TOUCH, KREUZ ODER STICK",L"TOCCO, CROCE O STICK",L"TOQUE, CRUCETA O PALANCA",L"\u30bf\u30c3\u30c1\u30fb\u5341\u5b57\u30ad\u30fc\u30fb\u30b9\u30c6\u30a3\u30c3\u30af\u3067\u79fb\u52d5",L"TOQUE, D-PAD OU ANAL\u00d3GICO"};
        static constexpr const wchar_t* touchFirst[]={L"TOUCH THE",L"TOUCHE",L"TIPPE AUF",L"TOCCA LO",L"TOCA LA",L"\u753b\u9762\u3092",L"TOQUE NA"};
        static constexpr const wchar_t* touchSecond[]={L"SCREEN",L"L'\u00c9CRAN",L"DEN SCHIRM",L"SCHERMO",L"PANTALLA",L"\u30bf\u30c3\u30c1",L"TELA"};
        static constexpr const wchar_t* touchCaption[]={L"TOUCH SCREEN",L"\u00c9CRAN TACTILE",L"TOUCHSCREEN",L"SCHERMO TATTILE",L"PANTALLA T\u00c1CTIL",L"\u30bf\u30c3\u30c1\u64cd\u4f5c",L"TOQUE NA TELA"};
        const std::wstring second=controller?std::wstring(press[lang])+button+(lang==5?L" \u30dc\u30bf\u30f3":L""):touchSecond[lang];
        const std::array<std::wstring,3> lines={controller?first[lang]:touchFirst[lang],second,last[lang]};
        for(unsigned i=0;i<3;i++)prompt[i]=localized_mask(lines[i].c_str(),60,9);
        ticker=localized_mask(controller?caption[lang]:touchCaption[lang],204,9);
    }
    static void paint(std::vector<uint32_t>& f,int w,int x,int y,const LocalizedMask& m) {
        if(!m.w||!m.h)return;
        // Original palette: blue outer edge, white outline, black lettering.
        for(int radius=2;radius>=0;--radius) {
            const uint32_t color=radius==2?0xff006be6u:radius==1?0xfffbfbfbu:0xff080808u;
            for(int j=0;j<m.h;j++)for(int i=0;i<m.w;i++)if(m.p[j*m.w+i])
                for(int dy=-radius;dy<=radius;dy++)for(int dx=-radius;dx<=radius;dx++)
                    if(dx*dx+dy*dy<=radius*radius+1)
                        f[(y+j+dy)*w+x+i+dx]=color;
        }
    }
public:
    void reset(){wasVisible=false;scroll=0;blankValid=false;}
    const uint32_t* draw(const uint32_t* src,int w,int h,int lang,const std::wstring& button,bool controller,const uint32_t* foreground=nullptr) {
        if(!src||h!=192||w<256||w>1024){reset();return src;}
        const int left=(w-256)/2,center=(left+126)/2,px=center-36,py=126;
        if(px<0||px+72>w){reset();return src;}
        // Recognize the actual blue panel, not loading/fade or the native
        // launch animation after it is gone.
        const bool panel=cyan(src[(py+12)*w+px+8])&&cyan(src[(py+49)*w+px+63])&&
                         cyan(src[(py+33)*w+px+7]);
        if(!panel){reset();return src;}
        if(!wasVisible){scroll=0;wasVisible=true;}
        prepare(lang>=0&&lang<7?lang:0,button,controller);
        frame.assign(src,src+w*h);
        unsigned whiteCount=0,darkCount=0;
        for(int y=py+7;y<py+59;y++)for(int x=px+6;x<px+66;x++) {
            const auto c=src[y*w+x];whiteCount+=light(c);darkCount+=dark(c);
        }
        // Only replace ink when the original text is in its blink-on phase.
        if(whiteCount<8||darkCount<4) {
            // The original blank frame is the exact panel/background without text.
            // Cache only this small area, never the model or another UI asset.
            for(int y=0;y<65;y++)std::copy_n(src+(py+y)*w+px,72,blankPanel.data()+y*72);
            blankValid=true;
        } else {
            bool coherent=blankValid;
            std::array<uint32_t,52> colors{};
            if(!blankValid){coherent=true;
            for(int y=py+7;y<py+59;++y) {
                auto c=src[y*w+px+5];
                if(!cyan(c))c=src[y*w+px+66];
                if(!cyan(c)){coherent=false;break;}
                colors[y-py-7]=c;
            }}
            if(coherent) {
                for(int y=py+7;y<py+59;++y) {
                    if(blankValid)std::copy_n(blankPanel.data()+(y-py)*72,72,frame.data()+y*w+px);
                    else {
                        std::fill_n(frame.data()+y*w+px+6,60,colors[y-py-7]);
                        // If the first visible frame already contains ink, remove
                        // residues at the curved edge without changing the border.
                        for(int j=0;j<6;++j) {
                            auto a=src[y*w+px+j],b=src[y*w+px+71-j];
                            if(borderInk(a)&&cyan(b))frame[y*w+px+j]=b;
                            if(borderInk(b)&&cyan(a))frame[y*w+px+71-j]=a;
                        }
                    }
                }
                for(int j=0;j<3;j++){
                    const auto& m=prompt[j];
                    const int x=center-m.w/2,y=py+13+j*16-m.h/2;
                    paint(frame,w,x,y,m);
                }
            }
        }
        // The native black rail is kept intact, including its striped caps.
        // Only white captured text/residue is erased; colored model pixels
        // are never overwritten. Repaint one moving 256-pixel repeat at 1x.
        auto countBlack=[&](int y){int n=0;for(int x=0;x<w;x++)n+=dark(src[y*w+x]);return n;};
        if(countBlack(20)>w*3/4&&countBlack(40)>w*3/4&&ticker.w>0) {
            const auto model=[&](int x,int y) {
                return foreground&&x>=left+126&&x<left+256&&
                    (foreground[y*256+x-left]>>24)!=0;
            };
            for(int y=20;y<=43;y++)for(int x=0;x<w;x++)
                if(!model(x,y)&&neutralInk(src[y*w+x]))frame[y*w+x]=0xff000000u;
            const int y0=31-ticker.h/2;
            const int offset=(left+(256-ticker.w)/2-int(scroll%256)+512)%256;
            for(int start=offset-256;start<w;start+=256)
                for(int j=0;j<ticker.h;j++)for(int k=0;k<ticker.w;k++) {
                    int x=start+k,y=y0+j;
                    if(x>=0&&x<w&&!model(x,y)&&ticker.p[j*ticker.w+k]&&dark(frame[y*w+x]))
                        frame[y*w+x]=0xfffbfbfbu;
                }
        }
        ++scroll;return frame.data();
    }
};
}
