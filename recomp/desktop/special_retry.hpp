#pragma once
#include "session_checkpoint.h"
#include "localized_options.hpp"
#include "retry_mouse.hpp"
namespace desktop {
struct SpecialRetry {
    NdsSessionCheckpointPtr checkpoint;
    unsigned id=~0u, introTicks=0, missingTicks=0;
    enum Prompt { Failure, RestartAct, RestartSpecial };
    Prompt prompt=Failure;
    bool modal=false, armed=false, waitRelease=false;
    unsigned selected=0,last=0;
    int w=0,h=0;
    std::vector<uint32_t> base,frame;
    int renderedLang=-1,renderedChoice=-1;
    const unsigned char* renderedFont=nullptr;
    static bool valid(uint32_t p,uint32_t last=0x023fffe0u) {
        return p>=0x02000000u && p<=last && !(p&3u);
    }
    void clear() {checkpoint.reset();armed=false;id=~0u;introTicks=missingTicks=0;modal=false;}
    void onRestored(){armed=false;introTicks=missingTicks=0;modal=false;}
    template<class Read> void observe(SonicScene scene,Read read) {
        const auto work=read(0x0231f5c0u);
        const auto current=valid(work)?read(work+4):~0u;
        if(scene==SonicScene::SpecialStageIntro&&current<7) {
            missingTicks=0;
            if(id!=current){clear();id=current;}
            ++introTicks;
            if(!checkpoint&&introTicks%6==1) {
                std::string error;
                checkpoint=nds_savestate_capture_session_checkpoint(&error);
                if(checkpoint)fprintf(stderr,"[special-retry] checkpoint stage=%u\n",id);
            }
        } else if(scene==SonicScene::SpecialStagePlay&&checkpoint&&current==id) {
            missingTicks=0;armed=true;
        } else if(scene==SonicScene::SpecialStageEmeralds) {
            clear(); // never offer retry after a successful result
        } else {
            if(++missingTicks>12)clear();
        }
    }
    template<class Read> bool shouldOffer(SonicScene scene,Read read) {
        if(!armed||!checkpoint||scene!=SonicScene::SpecialStagePlay)return false;
        const auto work=read(0x0231f5c0u), result=read(0x0231f5bcu);
        if(!valid(work)||read(work+4)!=id||!valid(result,0x023ff428u))return false;
        // Overlay 1: result+BD0 is the native failure timer. 02308D64
        // counts it to 200 and calls 0230C0E0(0); success uses BD4.
        const auto fail=read(result+0xbd0u),success=read(result+0xbd4u);
        return fail>=120&&fail<180&&success==~0u;
    }
    template<class Read> bool canPauseRestart(SonicScene scene,Read read) const {
        if(!armed||!checkpoint||scene!=SonicScene::SpecialStagePlay)return false;
        const auto work=read(0x0231f5c0u),result=read(0x0231f5bcu);
        if(!valid(work)||read(work+4)!=id||!valid(result,0x023ff428u))return false;
        // No failure/success animation, reward or transition can be active.
        // Before dynamic proof, only the exact idle sentinel is accepted.
        return read(result+0xbd0u)==~0u&&read(result+0xbd4u)==~0u;
    }
    void open(const uint32_t* p,int width,int height,Prompt kind=Failure) {
        prompt=kind;
        w=width;h=height;base.assign(p,p+w*h);
        renderedLang=renderedChoice=-1; renderedFont=nullptr;
        modal=true;selected=kind==Failure?0u:1u;last=~0u;armed=false;
        if(kind==Failure)fprintf(stderr,"[special-retry] offered stage=%u\n",id);
        else fprintf(stderr,"[restart-pause] confirmation kind=%d\n",int(kind));
    }
    // 0 retry, 1 native continuation, -1 waiting for a decision.
    int input(unsigned k) {
        k&=4095;
        if(last==~0u){if(!k)last=0;return -1;}
        unsigned edge=k&~last;last=k;
        if(edge&(16|32|64|128))selected^=1;
        if(edge&(2|8))return 1;
        return edge&1?int(selected):-1;
    }
    // Read native 8-row glyphs already loaded by Options from the user's
    // lcd-font.bin. No new game texture/resource is bundled. Missing Latin
    // glyphs/punctuation and Japanese use the existing localized pixel mask.
    static LocalizedMask dialogMask(const wchar_t* text,const unsigned char* font,
                                    int maxW,int targetH) {
        if(!font || !font[0]) return localized_mask(text,maxW,targetH);
        const char* alphabet="ABCDEFGHIJKLMNOPRSTUVWXYZ0123456789";
        struct Glyph { unsigned char rows[8]{}; int w=0,accent=0; };
        std::vector<Glyph> glyphs;int total=0,top=0,bottom=0;
        for(const wchar_t* p=text;*p;++p) {
            int a=0;wchar_t c=fold_accent(*p,a); Glyph g;g.accent=a;
            if(c==L' ')g.w=3;
            else if(c>=0x20&&c<128) {
                const char* q=strchr(alphabet,char(c));
                if(q){for(int y=0;y<8;++y){g.rows[y]=font[(q-alphabet)*8+y];for(int x=0;x<8;++x)if(g.rows[y]&(1u<<x))g.w=std::max(g.w,x+1);}}
                else if(const auto* f=pixel_glyph(c)){g.w=f->w;const bool invert=*p==0xbf||*p==0xa1;for(int y=0;y<7;++y){for(int x=0;x<f->w;++x)if(f->rows[invert?6-y:y]&(1u<<(invert?x:f->w-1-x)))g.rows[y+1]|=1u<<x;}}
                else return localized_mask(text,maxW,targetH);
            } else return localized_mask(text,maxW,targetH);
            if(!g.w)return localized_mask(text,maxW,targetH);
            if(a>0&&a<6)top=2;
            if(a==6)bottom=1;
            glyphs.push_back(g);total+=g.w+1;
        }
        if(glyphs.empty())return {};
        --total;
        const int sourceH=8+top+bottom;
        LocalizedMask raster;raster.w=total;raster.h=sourceH;raster.p.assign(total*sourceH,0);
        auto set=[&](int x,int y){if(x>=0&&x<total&&y>=0&&y<sourceH)raster.p[y*total+x]=1;};
        int pen=0;
        for(const auto& g:glyphs){
            for(int y=0;y<8;++y)for(int x=0;x<g.w;++x)if(g.rows[y]&(1u<<x))set(pen+x,top+y);
            const int mid=pen+g.w/2;
            if(g.accent==1){set(mid,top-1);set(mid+1,top-2);}
            if(g.accent==2){set(mid,top-1);set(mid-1,top-2);}
            if(g.accent==3||g.accent==4){set(mid-1,top-1);set(mid,top-2);set(mid+1,top-1);}
            if(g.accent==5){set(mid-1,top-1);set(mid+1,top-1);}
            if(g.accent==6)set(mid,top+8);
            pen+=g.w+1;
        }
        LocalizedMask m;m.w=std::min(total,maxW);m.h=targetH;m.p.resize(m.w*m.h);
        for(int y=0;y<m.h;++y)for(int x=0;x<m.w;++x)
            m.p[y*m.w+x]=raster.p[std::min(sourceH-1,(2*y+1)*sourceH/(2*m.h))*total+
                std::min(total-1,(2*x+1)*total/(2*m.w))];
        return m;
    }
    const uint32_t* render(int lang,const unsigned char* font=nullptr) {
        static constexpr const wchar_t* line1[]={L"RETRY THIS",L"RECOMMENCER",L"SPEZIALSTAGE",L"RIPROVARE",L"\u00bfREINTENTAR",L"\u30b9\u30da\u30b7\u30e3\u30eb\u30b9\u30c6\u30fc\u30b8\u3092",L"TENTAR A FASE"};
        static constexpr const wchar_t* line2[]={L"SPECIAL STAGE?",L"LE D\u00c9FI ?",L"WIEDERHOLEN?",L"LA ZONA SPECIALE?",L"LA FASE ESPECIAL?",L"\u3082\u3046\u4e00\u5ea6\uff1f",L"ESPECIAL DE NOVO?"};
        static constexpr const wchar_t* yes[]={L"RETRY",L"REJOUER",L"NEUSTART",L"RIPROVA",L"REINTENTAR",L"\u30ea\u30c8\u30e9\u30a4",L"TENTAR"};
        static constexpr const wchar_t* no[]={L"EXIT",L"QUITTER",L"VERLASSEN",L"ESCI",L"SALIR",L"\u3084\u3081\u308b",L"SAIR"};
        static constexpr const wchar_t* act1[]={L"RESTART",L"RECOMMENCER",L"AKT",L"RICOMINCIARE",L"¿REINICIAR",L"アクトを",L"REINICIAR"};
        static constexpr const wchar_t* act2[]={L"THIS ACT?",L"CET ACTE ?",L"NEU STARTEN?",L"L'ATTO?",L"EL ACTO?",L"やり直す？",L"ESTE ATO?"};
        static constexpr const wchar_t* restartSpecial1[]={L"RESTART THIS",L"RECOMMENCER",L"SPEZIALSTAGE",L"RICOMINCIARE",L"\u00bfREINICIAR",L"\u30b9\u30da\u30b7\u30e3\u30eb\u30b9\u30c6\u30fc\u30b8\u3092",L"REINICIAR A"};
        static constexpr const wchar_t* restartSpecial2[]={L"SPECIAL STAGE?",L"LE D\u00c9FI ?",L"NEU STARTEN?",L"LA ZONA SPECIALE?",L"LA FASE ESPECIAL?",L"\u3084\u308a\u76f4\u3059\uff1f",L"FASE ESPECIAL?"};
        static constexpr const wchar_t* restartYes[]={L"RESTART",L"RELANCER",L"NEUSTART",L"RIAVVIA",L"REINICIAR",L"\u3084\u308a\u76f4\u3059",L"REINICIAR"};
        static constexpr const wchar_t* cancel[]={L"CANCEL",L"ANNULER",L"ABBRUCH",L"ANNULLA",L"CANCELAR",L"キャンセル",L"CANCELAR"};
        lang=std::clamp(lang,0,6);
        if(renderedLang==lang && renderedChoice==int(selected) && renderedFont==font && !frame.empty())return frame.data();
        renderedLang=lang;renderedChoice=int(selected);renderedFont=font;
        frame=base;
        // Fixed DS pixel grid, like the original confirmation box. Match its
        // stepped monochrome frame, two-row gold stripes, bright jewel-blue
        // raised selection and shaded cyan inactive button without stretching.
        constexpr int pw=RetryButtonGeometry::panelWidth,ph=RetryButtonGeometry::panelHeight;
        const int x=(w-pw)/2,y=RetryButtonGeometry::top(h);
        auto pixel=[&](int xx,int yy,uint32_t color){
            if(xx>=0&&xx<w&&yy>=0&&yy<h)frame[yy*w+xx]=color;
        };
        auto shape=[&](int xx,int yy,int ww,int hh,int cut,uint32_t col){
            for(int j=0;j<hh;++j){int inset=std::max({0,cut-j,cut-(hh-1-j)});
                for(int i=inset;i<ww-inset;++i)pixel(xx+i,yy+j,col);}
        };
        auto stripes=[&](int xx,int yy,int ww,int hh,int cut){
            for(int j=0;j<hh;++j){int inset=std::max({0,cut-j,cut-(hh-1-j)});
                uint32_t color=(j&2)?0xfffbfb00u:0xfffbe300u;
                for(int i=inset;i<ww-inset;++i)pixel(xx+i,yy+j,color);}
        };
        auto label=[&](const wchar_t* str,int cx,int cy,int maxW,int h,uint32_t ink,uint32_t edge,bool shadow){
            auto m=dialogMask(str,font,maxW,h);if(!m.w||!m.h)return;
            int xx=cx-m.w/2,yy=cy-m.h/2;
            if(shadow)for(int j=0;j<m.h;++j)for(int i=0;i<m.w;++i)if(m.p[j*m.w+i])
                for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)pixel(xx+i+dx,yy+j+dy+2,0xfffba230u);
            for(int j=0;j<m.h;++j)for(int i=0;i<m.w;++i)if(m.p[j*m.w+i])
                for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)pixel(xx+i+dx,yy+j+dy,edge);
            for(int j=0;j<m.h;++j)for(int i=0;i<m.w;++i)if(m.p[j*m.w+i])pixel(xx+i,yy+j,ink);
        };
        shape(x,y,pw,ph,8,0xff000000u);
        shape(x+2,y+2,pw-4,ph-4,7,0xffbababau);
        shape(x+3,y+3,pw-6,ph-6,6,0xfffbfbfbu);
        stripes(x+8,y+8,pw-16,ph-16,4);
        label((prompt==RestartAct?act1:prompt==RestartSpecial?restartSpecial1:line1)[lang],w/2,y+25,162,10,0xff000000u,0xfffbfbfbu,true);
        label((prompt==RestartAct?act2:prompt==RestartSpecial?restartSpecial2:line2)[lang],w/2,y+41,162,10,0xff000000u,0xfffbfbfbu,true);
        for(int i=0;i<2;++i) {
            const bool active=i==int(selected);
            const int cx=RetryButtonGeometry::cx(w,i),cy=RetryButtonGeometry::cy(h);
            if(active){
                shape(cx-36,cy-16,72,32,6,0xff009afbu);
                shape(cx-34,cy-14,68,28,5,0xff000082u);
                shape(cx-33,cy-13,66,26,4,0xfffbfb00u);
                shape(cx-32,cy-12,64,24,4,0xff000000u);
                shape(cx-30,cy-11,60,22,3,0xff0049fbu);
                shape(cx-29,cy-10,58,20,3,0xff00e3fbu);
                shape(cx-27,cy-8,54,16,2,0xff009afbu);
                shape(cx-26,cy-6,52,13,1,0xff10aafbu);
                for(int j=cy+5;j<cy+8;++j)for(int k=cx-26;k<cx+26;++k)pixel(k,j,0xff0065e3u);
            }else{
                shape(cx-31,cy-12,62,24,4,0xff10698au);
                shape(cx-29,cy-10,58,20,3,0xffa2e3f3u);
                shape(cx-27,cy-8,54,16,2,0xff41d3f3u);
                shape(cx-26,cy-6,52,14,1,0xff20bafbu);
                for(int j=cy+6;j<cy+9;++j)for(int k=cx-26;k<cx+26;++k)pixel(k,j,0xff38a2cbu);
            }
            label(i?(prompt==Failure?no[lang]:cancel[lang]):(prompt==Failure?yes[lang]:restartYes[lang]),cx,cy,50,9,0xfffbfbfbu,active?0xff000082u:0xff10698au,false);
        }
        return frame.data();
    }
};
}
