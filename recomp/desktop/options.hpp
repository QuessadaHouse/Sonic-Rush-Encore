#pragma once
#include "localized_options.hpp"
#include "input_mapping.hpp"

namespace desktop {
struct LanguageSetting {
    static constexpr const char* codes[]={"en","fr","de","it","es","ja","pt-BR"};
    static constexpr int total=7;
    static int read() {
        auto f=fopen("language.cfg","r"); if(!f) return 0;
        char code[16]{}; int n=fscanf(f,"%15s",code); fclose(f);
        if(n==1) for(int i=0;i<total;i++) if(!strcmp(code,codes[i])) return i;
        return 0;
    }
    static bool write(int index) {
        if(index<0 || index>=total) return false;
        auto f=fopen("language.cfg.tmp","w"); if(!f) return false;
        int bytes=fprintf(f,"%s\n",codes[index]);
        return fclose(f)==0 && bytes>0 && MoveFileExA("language.cfg.tmp","language.cfg",MOVEFILE_REPLACE_EXISTING);
    }
};
struct SoundtrackSetting {
    static bool read() {
        auto f=fopen("soundtrack.cfg","r");if(!f)return false;
        char value[16]{};const int n=fscanf(f,"%15s",value);fclose(f);
        return n==1 && !strcmp(value,"hd-clean");
    }
    static bool write(bool hd) {
        auto f=fopen("soundtrack.cfg.tmp","w");if(!f)return false;
        const int n=fprintf(f,"%s\n",hd?"hd-clean":"vanilla");
        return fclose(f)==0 && n>0 && MoveFileExA("soundtrack.cfg.tmp","soundtrack.cfg",MOVEFILE_REPLACE_EXISTING);
    }
};
struct VoiceSetting {
    static bool read() {
        auto f=fopen("voice.cfg","r");if(!f)return false;
        char v[16]{};int n=fscanf(f,"%15s",v);fclose(f);
        return n==1&&!strcmp(v,"ja");
    }
    static bool write(bool ja) {
        auto f=fopen("voice.cfg.tmp","w");if(!f)return false;
        int n=fprintf(f,"%s\n",ja?"ja":"en");
        return fclose(f)==0&&n>0&&MoveFileExA("voice.cfg.tmp","voice.cfg",MOVEFILE_REPLACE_EXISTING);
    }
};
// The guest's polygon layer: OpenGL 4.3 compute (hardware) or the threaded CPU
// rasterizer (software). Anything but an explicit "software" keeps hardware.
struct Renderer3DSetting {
    static bool read() {
        auto f=fopen("renderer3d.cfg","r");if(!f)return false;
        char v[16]{};const int n=fscanf(f,"%15s",v);fclose(f);
        return n==1 && !strcmp(v,"software");
    }
    static bool write(bool software) {
        auto f=fopen("renderer3d.cfg.tmp","w");if(!f)return false;
        const int n=fprintf(f,"%s\n",software?"software":"hardware");
        return fclose(f)==0 && n>0 && MoveFileExA("renderer3d.cfg.tmp","renderer3d.cfg",MOVEFILE_REPLACE_EXISTING);
    }
};
struct Options {
    enum { LCD, Camera, Zoom, BossZoom, Volume, Stick, Reticle, Language, Soundtrack, Voice, Controls, Resolution, Backend, Mode, VSync, Buffer, Renderer3D, Count };
    static constexpr int modes[][2]={
#include "resolutions.inc"
    };
    static constexpr int resolutions=sizeof(modes)/sizeof(modes[0]);
    static constexpr int counts[]={7,3,5,5,6,3,2,7,2,2,1,resolutions,3,3,2,2,2};
    static constexpr const char* drivers[]={"D3D11","direct3d12","vulkan"};
    enum { Windowed, Borderless, Fullscreen };
    static constexpr int displayBar=resolutions+3+3+2+2;
    static constexpr int desktopSizeBar=displayBar+1, desktopBars=desktopSizeBar+1;
    bool displayPage=false, consumeBack=false,controlsApply=false;
    int volume=5,stick=0,reticle=0;
    int language=LanguageSetting::read(),activeLanguage=language; bool languageApply=false;
    bool soundtrackHD=SoundtrackSetting::read(),activeSoundtrackHD=soundtrackHD,soundtrackAvailable=false,soundtrackApply=false;
    bool voiceJP=VoiceSetting::read(),activeVoiceJP=voiceJP,voiceAvailable=false,voiceApply=false;
    bool software3D=Renderer3DSetting::read(),activeSoftware3D=software3D,rendererApply=false;
    static constexpr int commonBars=7+3+5+5+6+3+2;
    int resolution=3,backend=0,mode=Windowed;
    bool vsync=false,triple=false;
    int cursor=0,age=0,previous=0,notice=0;
    int steps[Count]{};
    int reveal=32;
    bool selected=false,visible=false,ready=false;
    std::vector<uint32_t> canvas,android,desktop,languageBars,soundtrackBars,voiceBars,controlsBars,rendererBars;
    unsigned char font[35*8]{}; std::map<std::string,LocalizedMask> tagMasks;
    static constexpr int height=288,barSize=200*22;
    int columns=0;
    const char* message=nullptr;

    bool resize(HWND window,int index) {
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        if(!GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info)) return false;
        RECT area=info.rcWork,screen=info.rcMonitor;
        int width=modes[index][0],height=modes[index][1];
        const bool borderless=mode!=Windowed;
        if(borderless) area=screen;
        if(mode==Fullscreen) {
            width=area.right-area.left;
            height=area.bottom-area.top;
        } else if(!borderless) {
            RECT frame{0,0,width,height};
            AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,FALSE);
            width=frame.right-frame.left;
            height=frame.bottom-frame.top;
        }
        if(width>area.right-area.left || height>area.bottom-area.top) return false;
        if(IsZoomed(window)) ShowWindow(window,SW_RESTORE);
        auto old=GetWindowLongPtr(window,GWL_STYLE);
        SetWindowLongPtr(window,GWL_STYLE,(old&~(WS_POPUP|WS_OVERLAPPEDWINDOW)) |
                         (borderless?WS_POPUP:WS_OVERLAPPEDWINDOW));
        if(!SetWindowPos(window,nullptr,(area.left+area.right-width)/2,(area.top+area.bottom-height)/2,
                         width,height,SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOACTIVATE)) {
            SetWindowLongPtr(window,GWL_STYLE,old);
            return false;
        }
        resolution=index;
        return true;
    }

    bool fit(HWND window) {
        if(resize(window,resolution)) return true;
        for(int n=resolutions-1;n>=0;--n)
            if(n!=resolution && resize(window,n)) return true;
        return false;
    }

    bool assets() {
        auto load=[&](const char* name,std::vector<uint32_t>& dst,int total,bool glyphs) {
            auto f=fopen(name,"rb");
            if(!f) return false;
            dst.resize(total*2*barSize);
            bool ok=(!glyphs || fread(font,1,sizeof(font),f)==sizeof(font)) &&
                fread(dst.data(),4,dst.size(),f)==dst.size() && fgetc(f)==EOF;
            fclose(f);
            if(ok) for(auto& pixel:dst) pixel=__builtin_bswap32(pixel);
            return ok;
        };
        ready=load("lcd-font.bin",android,commonBars,true) &&
              load("desktop-bars.bin",desktop,desktopBars,false) && load("language-bars.bin",languageBars,LanguageSetting::total,false);
        if(ready) {
            controlsBars.resize(2*barSize);
            for(int active=0;active<2;active++){
                const auto* clean=desktop.data()+(active*desktopBars+resolutions+6)*barSize;
                auto* dst=controlsBars.data()+active*barSize;
                std::copy_n(clean,barSize,dst);
                localize_bar(dst,activeLanguage,7,controlText(activeLanguage,1),active,true,clean);
                for(int y=5;y<17;y++)for(int x=8;x<102;x++)dst[y*200+x]=clean[y*200+((x<65)?54+(x&1):x)];
                auto cap=localized_mask(controlText(activeLanguage,0),60,9);
                paint_locale_mask(dst,cap,8,6,active?0xfff8f8f8:0xffb8d0d8,active?0xff000040:0xff307068);
            }
            tagMasks["CONFIGURE CONTROLS"]=localized_mask(controlText(activeLanguage,1),280,9);
            soundtrackBars.resize(4*barSize);
            voiceBars.resize(4*barSize);
            rendererBars.resize(4*barSize);
            for(int active=0;active<2;++active) {
                const auto* clean=desktop.data()+(active*desktopBars+resolutions+6)*barSize;
                for(int v=0;v<2;++v){auto* dst=soundtrackBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,dst);
                    localize_bar(dst,activeLanguage,47,locale_text(activeLanguage,48+v),active,true,clean);
                    auto* voice=voiceBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,voice);
                    localize_bar(voice,activeLanguage,53,locale_text(activeLanguage,54+v),active,true,clean);
                    auto* renderer=rendererBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,renderer);
                    localize_bar(renderer,activeLanguage,58,locale_text(activeLanguage,59+v),active,true,clean);
                }
            }
            tagMasks["ENGLISH OR JAPANESE VOICES"]=localized_mask(locale_text(activeLanguage,56),280,9);
            tagMasks["IMPORT JAPANESE ROM FIRST"]=localized_mask(locale_text(activeLanguage,57),280,9);
            tagMasks["SOFTWARE MAY HELP SLOW GPUS"]=localized_mask(locale_text(activeLanguage,61),280,9);
            tagMasks["ORIGINAL OR CD AUDIO"]=localized_mask(locale_text(activeLanguage,50),280,9);
            tagMasks["CD AUDIO PACK NOT AVAILABLE"]=localized_mask(locale_text(activeLanguage,51),280,9);
            tagMasks["A TO APPLY AND RESTART"]=localized_mask(locale_text(activeLanguage,52),280,9);
        }
        if(ready && activeLanguage!=0) {
            const int lang=activeLanguage;
            static constexpr const wchar_t* names[]={L"ENGLISH",L"FRANÇAIS",L"DEUTSCH",L"ITALIANO",L"ESPAÑOL",L"日本語",L"PORTUGUÊS"};
            const int captions[]={0,1,2,3,4,5,6};
            const int values[][7]={{14,16,-1,-1,-1,-1,-1},{16,-1,17,-1,-1,-1,-1},{-1,-1,-1,-1,-1,-1,-1},{-1,-1,-1,-1,-1,-1,-1},{14,-1,-1,-1,-1,-1,-1},{18,19,20,-1,-1,-1,-1},{14,15,-1,-1,-1,-1,-1}};
            for(int active=0;active<2;active++){
                // Short OFF/ON value bar stays available as a clean source.
                std::vector<uint32_t> clean(android.begin()+(active*commonBars)*barSize,android.begin()+(active*commonBars+1)*barSize);
                int index=0;
                for(int group=0;group<7;group++)for(int v=0;v<counts[group];v++,index++){
                    int key=values[group][v];localize_bar(android.data()+(active*commonBars+index)*barSize,lang,captions[group],key<0?nullptr:locale_text(lang,key),active,false,clean.data());
                }
                std::vector<uint32_t> cleanDesktop(desktop.begin()+(active*desktopBars+resolutions+6)*barSize,desktop.begin()+(active*desktopBars+resolutions+7)*barSize);
                for(int v=0;v<desktopBars;v++){
                    int cap=8,key=-1;
                    if(v>=resolutions && v<resolutions+3)cap=9;
                    else if(v>=resolutions+3 && v<resolutions+6){cap=10;key=21+v-resolutions-3;}
                    else if(v>=resolutions+6&&v<resolutions+8){cap=11;key=14+v-resolutions-6;}
                    else if(v>=resolutions+8&&v<resolutions+10){cap=12;key=24+v-resolutions-8;}
                    else if(v==displayBar){cap=13;key=26;}
                    else if(v==desktopSizeBar){cap=8;key=27;}
                    localize_bar(desktop.data()+(active*desktopBars+v)*barSize,lang,cap,key<0?nullptr:locale_text(lang,key),active,true,cleanDesktop.data());
                }
                for(int v=0;v<LanguageSetting::total;v++)
                    localize_bar(languageBars.data()+(active*LanguageSetting::total+v)*barSize,lang,7,names[v],active,true,cleanDesktop.data());
            }
            static constexpr const char* keys[]={"DISPLAY","OPTIONS","CHANGE THE LCD GRID","CHANGE CAMERA FRAMING","SHOW MORE OR LESS TERRAIN","SHOW MORE OF THE BOSS ARENA","SET THE GAME VOLUME","SET THE ANALOG STICK DEAD ZONE","MARK HOMING ATTACK TARGETS","PRESS A TO APPLY AND RESTART","FULLSCREEN USES DESKTOP SIZE","CHANGE WINDOW SIZE","CHANGE GRAPHICS BACKEND","CHANGE WINDOW MODE","SYNC TO THE MONITOR","TRIPLE CAN ADD INPUT DELAY","OPEN DISPLAY SETTINGS","CANNOT SAVE SETTINGS","MODE UNAVAILABLE","DISPLAY SETTING UNAVAILABLE"};
            for(int k=0;k<20;k++)tagMasks[keys[k]]=localized_mask(locale_text(lang,k==0?13:27+k),280,9);
        }
        return ready;
    }

    void load(int& lcd,int& camera,int& zoom,int& bossZoom) {
        auto f=fopen("display.cfg","r");
        if(!f) return;
        int r,b,l,c,z;
        // The original five values stay readable in either version.
        if(fscanf(f,"v1 %d %d %d %d %d",&r,&b,&l,&c,&z)==5 &&
           unsigned(r)<resolutions && unsigned(b)<3 && unsigned(l)<7 &&
           unsigned(c)<3 && unsigned(z)<5) {
            int m,v,t;
            if(fscanf(f," %d %d %d",&m,&v,&t)==3 && unsigned(m)<3 && unsigned(v)<2 && unsigned(t)<2) {
                mode=m; vsync=v; triple=t;
            }
            resolution=r; backend=b; lcd=l; camera=c; zoom=z;
            int savedBoss;
            bossZoom=fscanf(f," %d",&savedBoss)==1 && unsigned(savedBoss)<5?savedBoss:z;
            int level,deadzone,mark;
            if(fscanf(f," %d %d %d",&level,&deadzone,&mark)==3 &&
               unsigned(level)<6 && unsigned(deadzone)<3 && unsigned(mark)<2) {
                volume=level; stick=deadzone; reticle=mark;
            }
        }
        fclose(f);
    }
    void warn(const char* text) { notice=120; message=text; }
    void save(int lcd,int camera,int zoom,int bossZoom) {
        auto f=fopen("display.cfg.tmp","w");
        if(!f) { warn("CANNOT SAVE SETTINGS"); return; }
        int bytes=fprintf(f,"v1 %d %d %d %d %d %d %d %d %d %d %d %d\n",resolution,backend,lcd,camera,zoom,mode,int(vsync),int(triple),bossZoom,volume,stick,reticle);
        if(fclose(f) || bytes<0 || !MoveFileExA("display.cfg.tmp","display.cfg",MOVEFILE_REPLACE_EXISTING))
            warn("CANNOT SAVE SETTINGS");
    }

    // Borrow the hidden Download Demo slot. The guest manages every original
    // row and submenu. Only consume pulses while traversing the new rows.
    int sound=-1;
    unsigned input(unsigned keys,int& delta) {
        sound=-1;
        int pressed=keys&~previous;
        previous=keys;
        if(!visible) { age=0; return keys; }
        if(!(keys&2)) consumeBack=false;
        if(displayPage && (pressed&2)) {
            displayPage=false;
            consumeBack=true;
            sound=1;
            cursor=Resolution;
            software3D=activeSoftware3D;
            notice=0;
        }
        if(consumeBack) return keys&~(2|1|192|48);
        int vertical=keys&192;
        if(!vertical || (pressed&192)) age=0;
        if(vertical) {
            int tick=age++;
            keys&=~(192|1);
            if(tick && (tick<18 || (tick-18)%6)) return keys;
            bool up=vertical&64;
            int next=cursor+(up?-1:1);
            if(displayPage) {
                sound=4;
                cursor=next<Resolution?Count-1:next==Count?Resolution:next;
                return keys;
            }
            if(!selected) cursor=up?Resolution:0;
            else if(next>=0 && next<=Resolution) {
                cursor=next;
                sound=4;
                return keys;
            }
            return keys|(up?64:128);
        }
        if(!selected) return keys;
        if(!displayPage && cursor==Resolution) {
            if(pressed&49) { displayPage=true; sound=0; }
            return keys&~49;
        }
        if(!displayPage && cursor==Controls) {
            if(pressed&1) { controlsApply=true;sound=0; }
            return keys&~49;
        }
        if(!displayPage && cursor==Soundtrack && (pressed&1)) {
            soundtrackApply=true; sound=0; return keys&~49;
        }
        if(!displayPage && cursor==Voice && (pressed&1)) {voiceApply=true;sound=0;return keys&~49;}
        if(displayPage && cursor==Renderer3D && (pressed&1)) {rendererApply=true;sound=0;return keys&~49;}
        if(!displayPage && cursor==Language && (pressed&1)) {
            languageApply=true; sound=0; return keys&~49;
        }
        if(pressed&49) {
            delta=(pressed&32)?-1:1;
            sound=(pressed&1)?0:4;
        }
        return keys&~49;
    }

    static int advance(char c) {
        switch(c) {
            case 'I':return 3;
            case ' ':case '1':return 4;
            case 'C':case 'E':case 'F':return 6;
            case 'M':case 'W':return 9;
            default:return 7;
        }
    }
    void tag(int y,const char* text) {
        auto it=tagMasks.find(text);
        if(it!=tagMasks.end() && it->second.w>0){
            auto& m=it->second;int width=m.w+6;
            for(int j=0;j<14;j++){
                auto line=&canvas[(y+j)*columns+(columns-width)/2];int inset=(j==0||j==13)?2:0;
                std::fill(line+inset,line+width-inset,0xff081031);
                int sy=j-(14-m.h)/2;
                if(sy>=0&&sy<m.h)for(int x=0;x<m.w;x++)if(m.p[sy*m.w+x])line[3+x]=0xffffffff;
            }
            return;
        }
        int width=5;
        for(auto p=text;*p;p++) width+=advance(*p);
        const char* letters="ABCDEFGHIJKLMNOPRSTUVWXYZ0123456789";
        for(int j=0;j<14;j++) {
            auto line=&canvas[(y+j)*columns+(columns-width)/2];
            int inset=(j==0 || j==13)?2:0;
            std::fill(line+inset,line+width-inset,0xff081031);
            if(j<3 || j>=11) continue;
            int pen=3;
            for(auto p=text;*p;p++) {
                auto glyph=strchr(letters,*p);
                int mask=glyph?font[(glyph-letters)*8+j-3]:0;
                for(int bit=0;bit<8;bit++) if(mask&(1<<bit))
                    line[pen+bit-(*p=='1')]=0xffffffff;
                pen+=advance(*p);
            }
        }
    }
    bool draw(int option,int w,int h,int lcd,int camera,int zoom,int bossZoom) {
        visible=ready && option>0;
        selected=visible && (option&1);
        if(!selected) displayPage=false;
        if(!visible) { language=activeLanguage; soundtrackHD=activeSoundtrackHD; voiceJP=activeVoiceJP; software3D=activeSoftware3D; cursor=0; std::fill_n(steps,Count,0); return false; }
        const auto* src=nds_gpu2d_framebuffer(1);
        const bool entering=option&2;
        if(entering) reveal=0;
        else if(reveal<40) ++reveal;
        const int guest=(((option>>2)&255)==144)?5:4;
        columns=std::clamp((w*height/h)&~1,320,640);
        canvas.resize(columns*height);
        int extension=std::min(96,columns-256),shift=(columns-256-extension)/2;
        const int scroll=displayPage?guest+Resolution:selected?std::max(0,cursor-4):0;
        const int rows=displayPage?Count-Resolution:guest+5;
        const int pitch=displayPage?34:guest==5?24:26;
        const int first=(height-(rows-1)*pitch-22)/2;
        auto background=[](int y){return (144+((y-144)&31))*256;};
        for(int y=0;y<height;y++) for(int x=0;x<columns;x++) {
            int u=x%480;
            canvas[y*columns+x]=src[background(y)+(u<240?u:479-u)];
        }
        for(int y=72;y<120;y++) for(int x=8;x<52;x++) {
            auto c=src[y*256+x];
            if(c!=src[background(y)+x]) canvas[(y+48)*columns+x+shift/2]=c;
        }
        // The native rail shares scanlines with the moving highlights.
        // Rebuild its two-pixel outline and diagonal caps on the menu grid.
        const int progress=entering?std::clamp((option>>10)-24,0,guest*24):guest*24;
        const int bottom=first+(progress?22+(height-2*first-22)*progress/(guest*24):0);
        for(int y=first-10;bottom>first && y<bottom+10;y++) {
            const int inset=std::max({0,first-y-1,y-bottom});
            for(int x=inset;x<10;x++)
                canvas[(y+1)*columns-10+x]=x<inset+2?0xff000000:0xfffbfbfb;
        }
        int values[]={lcd,camera,(zoom+4)%5,(bossZoom+4)%5,volume,stick,reticle,language,int(soundtrackHD),int(voiceJP),0,resolution,backend,mode,vsync,triple,int(software3D)};
        constexpr int slide[]={64,61,58,57,56};
        for(int index=scroll;index<scroll+rows;index++) {
            // Only Player Data has a complete source during the unfold.
            // The last stacked scanout trails the guest task by two frames.
            const int age=index==0 ? (entering?progress/2:12) :
                displayPage?12:reveal-2-(index-1)*2;
            if(age<=0) continue;
            int sy=24+index*24,left=54,row=index-guest;
            const uint32_t* bar=nullptr;
            if(row<0) {
                while(left<246 && src[(sy+10)*256+left]==src[background(sy+10)+left]) ++left;
            } else {
                bool active=selected && cursor==row;
                steps[row]=std::clamp(steps[row]+(active?1:-1),0,4);
                left=slide[steps[row]];
                int offset=values[row];
                for(int n=row<Resolution?0:Resolution;n<row;n++) offset+=counts[n];
                if(row==Language) offset=language;
                if(row==Soundtrack) offset=int(soundtrackHD);
                if(row==Voice) offset=int(voiceJP);
                if(row==Renderer3D) offset=int(software3D);
                if(row==Controls) offset=0;
                if(row==Resolution && !displayPage) offset=displayBar;
                else if(row==Resolution && mode==Fullscreen) offset=desktopSizeBar;
                if(active) offset+=row==Language?LanguageSetting::total:(row==Soundtrack||row==Voice||row==Renderer3D)?2:row==Controls?1:(row<Resolution?commonBars:desktopBars);
                bar=(row==Language?languageBars:row==Soundtrack?soundtrackBars:row==Voice?voiceBars:row==Controls?controlsBars:row==Renderer3D?rendererBars:(row<Resolution?android:desktop)).data()+offset*barSize;
            }
            if(left>=246) continue;
            const int remaining=std::max(0,12-age);
            const int offset=(columns-10-shift-left)*remaining*remaining/144;
            for(int j=0;j<22;j++) {
                auto line=canvas.data()+(first+(index-scroll)*pitch+j)*columns;
                const int end=std::min(246+extension,columns-10-shift-offset);
                for(int x=left;x<end;x++) {
                    int u=x<left+100?x:x<left+100+extension?left+100+(x-left)%2:x-extension;
                    if(u>=246 || u-left>=200) break;
                    auto c=bar?bar[j*200+u-left]:src[(sy+j)*256+u];
                    if(bar?c!=0:c!=src[background(sy+j)+u]) line[shift+offset+x]=c;
                }
                if(end>left && shift+offset+end<columns-10)
                    std::fill(line+shift+offset+end,line+columns-10,line[shift+offset+end-1]);
            }
        }
        tag(7,displayPage?"DISPLAY":"OPTIONS");
        for(int y=0;y<14;y++) {
            int reach=8-std::abs(2*y-13)/2;
            auto line=canvas.data()+(7+y)*columns;
            for(int d=0;d<reach+10;d++) {
                if(d==reach || d==reach+4 || d==reach+8) continue;
                line[columns/2-25-d]=line[columns/2+24+d]=
                    d<reach?0xff081031:d<reach+4?0xff0052bd:0xff00d8f8;
            }
        }
        const char* help[]={"CHANGE THE LCD GRID","CHANGE CAMERA FRAMING","SHOW MORE OR LESS TERRAIN","SHOW MORE OF THE BOSS ARENA",
                            "SET THE GAME VOLUME","SET THE ANALOG STICK DEAD ZONE","MARK HOMING ATTACK TARGETS","PRESS A TO APPLY AND RESTART",
                            soundtrackAvailable?(soundtrackHD!=activeSoundtrackHD?"A TO APPLY AND RESTART":"ORIGINAL OR CD AUDIO"):"CD AUDIO PACK NOT AVAILABLE",
                            voiceAvailable?(voiceJP!=activeVoiceJP?"A TO APPLY AND RESTART":"ENGLISH OR JAPANESE VOICES"):"IMPORT JAPANESE ROM FIRST",
                            "CONFIGURE CONTROLS",
                            mode==Fullscreen?"FULLSCREEN USES DESKTOP SIZE":"CHANGE WINDOW SIZE",
                            "CHANGE GRAPHICS BACKEND","CHANGE WINDOW MODE",
                            "SYNC TO THE MONITOR","TRIPLE CAN ADD INPUT DELAY",
                            software3D!=activeSoftware3D?"A TO APPLY AND RESTART":"SOFTWARE MAY HELP SLOW GPUS"};
        if(notice>0) { --notice; tag(height-21,message); }
        else if(selected && !entering) tag(height-21,!displayPage && cursor==Resolution?"OPEN DISPLAY SETTINGS":help[cursor]);
        return true;
    }
};
}
