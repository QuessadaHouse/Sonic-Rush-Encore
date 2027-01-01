#pragma once
#include "localized_options.hpp"
#include "input_mapping.hpp"
#include "qol_settings.hpp"

namespace desktop {
struct LanguageSetting {
    // Appended last so every earlier index, saved code and artwork strip is unchanged.
    static constexpr const char* codes[]={"en","fr","de","it","es","ja","pt-BR","en-jp"};
    static constexpr int total=8,packaged=7,Portuguese=6,JapaneseScript=7;
    // The Japanese script is English everywhere except in what the characters say.
    static constexpr int ui(int index) { return index==JapaneseScript?0:index; }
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
// How many samples the hardware renderer takes per DS pixel along each axis.
// Purely visual: 1 is the original picture and stays the default.
struct Resolution3DSetting {
    static int read() {
        auto f=fopen("resolution3d.cfg","r");if(!f)return 1;
        int n=1;const bool ok=fscanf(f,"%dx",&n)==1;fclose(f);
        return ok && n>=1 && n<=4?n:1;
    }
    static bool write(int n) {
        auto f=fopen("resolution3d.cfg.tmp","w");if(!f)return false;
        const int bytes=fprintf(f,"%dx\n",n);
        return fclose(f)==0 && bytes>0 && MoveFileExA("resolution3d.cfg.tmp","resolution3d.cfg",MOVEFILE_REPLACE_EXISTING);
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
struct QoLSetting {
    static QoLPreferences read(QoLFeatures features=verifiedQoLFeatures) {
        QoLPreferences value{};char data[64]{};
        FILE* f=fopen("qol.cfg","rb");if(!f)return value;
        const size_t n=fread(data,1,sizeof(data),f);
        const bool ok=!ferror(f) && n<sizeof(data) && fgetc(f)==EOF;fclose(f);
        if(ok)parseQoL(std::string_view(data,n),value,features);
        return value;
    }
    static bool write(const QoLPreferences& value,QoLFeatures features=verifiedQoLFeatures) {
        // Only confirmed Air Boost is persisted; unproven movement flags stay OFF.
        if(!(value==gateQoL(value,features)))return false;
        FILE* f=fopen("qol.cfg.tmp","wb");if(!f)return false;
        const int n=fprintf(f,"v3 %d %d %d %d %d %d %d %d %d\n",int(value.superForms),int(value.retrySpecial),int(value.stomp),int(value.airBoost),int(value.homing),int(value.twoDigitLives),int(value.superHover),int(value.restartAct),int(value.restartSpecial));
        const bool closed=fclose(f)==0;
        return n>0&&closed&&MoveFileExA("qol.cfg.tmp","qol.cfg",MOVEFILE_REPLACE_EXISTING);
    }
};
struct LowSpecSetting {
    static bool read() {auto f=fopen("low-spec.cfg","r");if(!f)return false; char v[8]{};const bool on=fscanf(f,"%7s",v)==1&&!strcmp(v,"on");fclose(f);return on;}
    static bool write(bool on) {auto f=fopen("low-spec.cfg.tmp","w");if(!f)return false;const int n=fprintf(f,"%s\n",on?"on":"off");return fclose(f)==0&&n>0&&MoveFileExA("low-spec.cfg.tmp","low-spec.cfg",MOVEFILE_REPLACE_EXISTING);}
};
struct Options {
    enum { LCD, Camera, Zoom, BossZoom, Volume, Stick, Reticle, Language, Soundtrack, Voice, Controls, QoL, Resolution, Backend, Mode, VSync, Buffer, Renderer3D, Resolution3D, LowSpec, DetectSettings, Count };
    static constexpr int modes[][2]={
#include "resolutions.inc"
    };
    static constexpr int resolutions=sizeof(modes)/sizeof(modes[0]);
    static constexpr int counts[]={7,3,5,5,6,3,2,7,2,2,1,1,resolutions,3,3,2,2,2,4,2,1};
    static constexpr const char* drivers[]={"D3D11","direct3d12","vulkan"};
    enum { Windowed, Borderless, Fullscreen };
    static constexpr int displayBar=resolutions+3+3+2+2;
    static constexpr int desktopSizeBar=displayBar+1, desktopBars=desktopSizeBar+1;
    bool displayPage=false, consumeBack=false,controlsApply=false;
    bool qolPage=false,qolSuperAvailable=false; QoLFeatures qolFeatures=verifiedQoLFeatures;
    QoLDraft qol{QoLSetting::read()};
    int qolSteps[QoLDraft::Count]{};
    int volume=5,stick=0,reticle=0;
    int language=LanguageSetting::read(),activeSetting=language,activeLanguage=LanguageSetting::ui(language); bool languageApply=false;
    bool soundtrackHD=SoundtrackSetting::read(),activeSoundtrackHD=soundtrackHD,soundtrackAvailable=false,soundtrackApply=false;
    bool voiceJP=VoiceSetting::read(),activeVoiceJP=voiceJP,voiceAvailable=false,voiceTitleReady=false,voiceApply=false;
    bool software3D=Renderer3DSetting::read(),activeSoftware3D=software3D,rendererApply=false;
    int resolution3D=Resolution3DSetting::read();
    bool lowSpecPreference=LowSpecSetting::read(),activeLowSpec=lowSpecPreference,lowSpecApply=false;
    bool detectAvailable=false,detectApply=false;
    static constexpr int commonBars=7+3+5+5+6+3+2;
    static constexpr const char* resolution3DHelp[]={"3D AT 1X","3D AT 2X","3D AT 3X","3D AT 4X"};
    int resolution=3,backend=0,mode=Windowed;
    bool vsync=false,triple=false;
    int cursor=0,age=0,previous=0,notice=0;
    int steps[Count]{};
    int reveal=32;
    bool selected=false,visible=false,ready=false;
    std::vector<uint32_t> canvas,android,desktop,languageBars,soundtrackBars,voiceBars,controlsBars,rendererBars,resolution3DBars,lowSpecBars,detectBars,qolCategoryBars,qolBars;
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
              load("desktop-bars.bin",desktop,desktopBars,false) && load("language-bars.bin",languageBars,LanguageSetting::packaged,false);
        if(ready) {
            // The packaged strip holds seven languages per state; add the eighth to each.
            for(int active=1;active>=0;--active) {
                const auto* clean=desktop.data()+(active*desktopBars+resolutions+6)*barSize;
                std::vector<uint32_t> bar(clean,clean+barSize);
                localize_bar(bar.data(),activeLanguage,7,L"ENGLISH (JP)",active,true,clean);
                const auto first=languageBars.begin()+active*LanguageSetting::packaged*barSize;
                // English keeps the original artwork's caption, like its other seven bars.
                if(activeLanguage==0) for(int y=0;y<22;y++) std::copy_n(first+y*200,102,bar.begin()+y*200);
                languageBars.insert(first+LanguageSetting::packaged*barSize,bar.begin(),bar.end());
            }
            tagMasks["JAPANESE SCRIPT CREDIT"]=localized_mask(L"TRANSLATED FROM JAPANESE BY WINDII GAYLORD",280,9);
            tagMasks["APPLY JAPANESE SCRIPT"]=localized_mask(L"ENGLISH (JAPANESE SCRIPT) - A TO APPLY",280,9);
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
            qolCategoryBars.resize(2*barSize);qolBars.resize(40*barSize);
            for(int active=0;active<2;++active) {
                const auto* clean=desktop.data()+(active*desktopBars+resolutions+6)*barSize;
                auto make=[&](uint32_t* dst,int label,int value) {
                    std::copy_n(clean,barSize,dst);
                    localize_bar(dst,activeLanguage,label,locale_text(activeLanguage,value),active,true,clean);
                };
                make(qolCategoryBars.data()+active*barSize,63,69);
                for(int v=0;v<2;++v) {
                    make(qolBars.data()+(active*20+v)*barSize,64,66+v);
                    make(qolBars.data()+(active*20+2+v)*barSize,65,66+v);
                    make(qolBars.data()+(active*20+4+v)*barSize,76,66+v);
                    make(qolBars.data()+(active*20+6+v)*barSize,78,66+v);
                    make(qolBars.data()+(active*20+8+v)*barSize,80,66+v);
                    make(qolBars.data()+(active*20+13+v)*barSize,85,66+v);
                    make(qolBars.data()+(active*20+15+v)*barSize,86,66+v);
                    make(qolBars.data()+(active*20+17+v)*barSize,87,66+v);
                }
                for(int v=0;v<3;++v)make(qolBars.data()+(active*20+10+v)*barSize,81,82+v);
                make(qolBars.data()+(active*20+19)*barSize,68,75);
            }
            tagMasks["QUALITY OF LIFE"]=localized_mask(locale_text(activeLanguage,70),280,9);
            tagMasks["OPEN OPTIONAL IMPROVEMENTS"]=localized_mask(locale_text(activeLanguage,71),280,9);
            tagMasks["AVAILABLE AFTER EXTRA ZONE"]=localized_mask(locale_text(activeLanguage,72),280,9);
            tagMasks["RETRY A FAILED SPECIAL STAGE"]=localized_mask(locale_text(activeLanguage,73),280,9);
            tagMasks["A SAVE / B CANCEL"]=localized_mask(locale_text(activeLanguage,74),280,9);
            tagMasks["ONE AIR BOOST PER JUMP"]=localized_mask(locale_text(activeLanguage,77),280,9);
            tagMasks["SHOW LIVES UP TO 99"]=localized_mask(locale_text(activeLanguage,79),280,9);
            tagMasks["ONE STOMP PER JUMP"]=localized_mask(locale_text(activeLanguage,88),280,9);
            tagMasks["CHOOSE HOMING STYLE"]=localized_mask(locale_text(activeLanguage,89),280,9);
            tagMasks["SUPER FORM FLIGHT"]=localized_mask(locale_text(activeLanguage,90),280,9);
            tagMasks["RESTART ACT FROM PAUSE"]=localized_mask(locale_text(activeLanguage,91),280,9);
            tagMasks["RESTART SPECIAL FROM PAUSE"]=localized_mask(locale_text(activeLanguage,92),280,9);
            tagMasks["CANNOT SAVE SETTINGS"]=localized_mask(locale_text(activeLanguage,44),280,9);
            tagMasks["CONFIGURE CONTROLS"]=localized_mask(controlText(activeLanguage,1),280,9);
            soundtrackBars.resize(4*barSize);
            voiceBars.resize(4*barSize);
            rendererBars.resize(4*barSize);
            resolution3DBars.resize(8*barSize);
            lowSpecBars.resize(4*barSize);detectBars.resize(2*barSize);
            for(int active=0;active<2;++active) {
                const auto* clean=desktop.data()+(active*desktopBars+resolutions+6)*barSize;
                auto* detect=detectBars.data()+active*barSize;std::copy_n(clean,barSize,detect);
                localize_bar(detect,activeLanguage,102,locale_text(activeLanguage,103),active,true,clean);
                for(int v=0;v<4;++v) {
                    static constexpr const wchar_t* names[]={L"1X",L"2X",L"3X",L"4X"};
                    auto* dst=resolution3DBars.data()+(active*4+v)*barSize;
                    std::copy_n(clean,barSize,dst);
                    localize_bar(dst,activeLanguage,93,names[v],active,true,clean);
                }
                for(int v=0;v<2;++v){auto* dst=soundtrackBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,dst);
                    localize_bar(dst,activeLanguage,47,locale_text(activeLanguage,48+v),active,true,clean);
                    auto* voice=voiceBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,voice);
                    localize_bar(voice,activeLanguage,53,locale_text(activeLanguage,54+v),active,true,clean);
                    auto* renderer=rendererBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,renderer);
                    localize_bar(renderer,activeLanguage,58,locale_text(activeLanguage,59+v),active,true,clean);
                    auto* low=lowSpecBars.data()+(active*2+v)*barSize;
                    std::copy_n(clean,barSize,low);
                    localize_bar(low,activeLanguage,99,locale_text(activeLanguage,66+v),active,true,clean);
                }
            }
            tagMasks["ENGLISH OR JAPANESE VOICES"]=localized_mask(locale_text(activeLanguage,56),280,9);
            tagMasks["IMPORT JAPANESE ROM FIRST"]=localized_mask(locale_text(activeLanguage,57),280,9);
            tagMasks["REIMPORT JAPANESE ROM FOR TITLE"]=localized_mask(locale_text(activeLanguage,62),280,9);
            tagMasks["SOFTWARE MAY HELP SLOW GPUS"]=localized_mask(locale_text(activeLanguage,61),280,9);
            for(int v=0;v<4;++v) tagMasks[resolution3DHelp[v]]=localized_mask(locale_text(activeLanguage,94+v),280,9);
            tagMasks["NEEDS HARDWARE RENDERER"]=localized_mask(locale_text(activeLanguage,98),280,9);
            tagMasks["KEEP GAME SPEED ON SLOW PCS"]=localized_mask(locale_text(activeLanguage,100),280,9);
            tagMasks["LOW SPEC: USE 1X FOR FRAME SKIP"]=localized_mask(locale_text(activeLanguage,101),280,9);
            tagMasks["A: TEST BEST GRAPHICS SETTINGS"]=localized_mask(locale_text(activeLanguage,104),280,9);
            tagMasks["OPEN VIA ENCORE LAUNCHER"]=localized_mask(locale_text(activeLanguage,105),280,9);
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
                for(int v=0;v<LanguageSetting::packaged;v++)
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
        if(qolPage && (pressed&2)) {
            qol.cancel();qolPage=false;consumeBack=true;sound=1;cursor=QoL;notice=0;
        }
        if(displayPage && (pressed&2)) {
            displayPage=false;
            consumeBack=true;
            sound=1;
            cursor=Resolution;
            software3D=activeSoftware3D; lowSpecPreference=activeLowSpec;
            notice=0;
        }
        if(consumeBack) return keys&~(2|1|192|48);
        if(qolPage) {
            const int vertical=keys&192;
            if(!vertical||(pressed&192))age=0;
            if(vertical) {
                const int tick=age++;
                if(!tick || (tick>=18 && !((tick-18)%6))){
                    qol.move(vertical&64?-1:1);sound=4;notice=0;
                }
                return keys&~(192|49|2);
            }
            if(pressed&49) {
                if(qol.row==QoLDraft::Apply) {
                    if(pressed&1){
                        if(qol.active==qol.draft||QoLSetting::write(qol.draft,qolFeatures)){
                            qol.accept();qolPage=false;cursor=QoL;notice=0;sound=0;
                        }else warn("CANNOT SAVE SETTINGS");
                    }
                }else if(qol.toggle((pressed&32)?-1:1)){sound=(pressed&1)?0:4;notice=0;}
            }
            return keys&~(192|49|2);
        }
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
        if(!displayPage && cursor==QoL) {
            if(pressed&49){qol.begin(qolSuperAvailable,qolFeatures);qolPage=true;notice=0;sound=0;std::fill_n(qolSteps,QoLDraft::Count,0);}
            return keys&~49;
        }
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
        if(displayPage && cursor==LowSpec && (pressed&1)) {lowSpecApply=true;sound=0;return keys&~49;}
        if(displayPage && cursor==DetectSettings) {
            if(pressed&1){if(detectAvailable){detectApply=true;sound=0;}else{warn("OPEN VIA ENCORE LAUNCHER");sound=1;}}
            return keys&~49;
        }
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
        if(!selected) {displayPage=false;qolPage=false;qol.cancel();}
        if(!visible) { language=activeSetting; soundtrackHD=activeSoundtrackHD; voiceJP=activeVoiceJP; software3D=activeSoftware3D; cursor=0; std::fill_n(steps,Count,0); return false; }
        const auto* src=nds_gpu2d_framebuffer(1);
        const bool entering=option&2;
        if(entering) reveal=0;
        else if(reveal<40) ++reveal;
        const int guest=(((option>>2)&255)==144)?5:4;
        columns=std::clamp((w*height/h)&~1,320,640);
        canvas.resize(columns*height);
        int extension=std::min(96,columns-256),shift=(columns-256-extension)/2;
        const int scroll=qolPage?0:displayPage?guest+Resolution:selected?std::max(0,cursor-4):0;
        const int rows=qolPage?qol.rows():displayPage?Count-Resolution:guest+5;
        const int pitch=qolPage?(rows>4?26:rows>3?30:34):displayPage?26:guest==5?24:26;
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
        int values[]={lcd,camera,(zoom+4)%5,(bossZoom+4)%5,volume,stick,reticle,language,int(soundtrackHD),int(voiceJP),0,0,resolution,backend,mode,vsync,triple,int(software3D),0,int(lowSpecPreference),0};
        constexpr int slide[]={64,61,58,57,56};
        for(int index=scroll;index<scroll+rows;index++) {
            // Only Player Data has a complete source during the unfold.
            // The last stacked scanout trails the guest task by two frames.
            const int age=qolPage?12:index==0 ? (entering?progress/2:12) :
                displayPage?12:reveal-2-(index-1)*2;
            if(age<=0) continue;
            int sy=24+index*24,left=54,row=index-guest;
            const uint32_t* bar=nullptr;
            if(qolPage) {
                const int qr=qol.at(index);const bool active=qol.row==qr;
                auto& step=qolSteps[qr];step=std::clamp(step+(active?1:-1),0,4);
                left=slide[step];
                int offset=qr==QoLDraft::SuperForms?int(qol.draft.superForms):qr==QoLDraft::RetrySpecial?2+int(qol.draft.retrySpecial):qr==QoLDraft::AirBoost?4+int(qol.draft.airBoost):qr==QoLDraft::TwoDigitLives?6+int(qol.draft.twoDigitLives):qr==QoLDraft::Stomp?8+int(qol.draft.stomp):qr==QoLDraft::Homing?10+int(qol.draft.homing):qr==QoLDraft::SuperHover?13+int(qol.draft.superHover):qr==QoLDraft::RestartAct?15+int(qol.draft.restartAct):qr==QoLDraft::RestartSpecial?17+int(qol.draft.restartSpecial):19;
                if(active)offset+=20;
                bar=qolBars.data()+offset*barSize;
            } else if(row<0) {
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
                if(row==Resolution3D) offset=activeSoftware3D?0:resolution3D-1;
                if(row==LowSpec) offset=int(lowSpecPreference);
                if(row==DetectSettings) offset=0;
                if(row==Controls || row==QoL) offset=0;
                if(row==Resolution && !displayPage) offset=displayBar;
                else if(row==Resolution && mode==Fullscreen) offset=desktopSizeBar;
                if(active) offset+=row==Language?LanguageSetting::total:(row==Soundtrack||row==Voice||row==Renderer3D||row==LowSpec)?2:(row==Controls||row==QoL||row==DetectSettings)?1:row==Resolution3D?4:(row<Resolution?commonBars:desktopBars);
                bar=(row==Language?languageBars:row==Soundtrack?soundtrackBars:row==Voice?voiceBars:row==Controls?controlsBars:row==QoL?qolCategoryBars:row==Renderer3D?rendererBars:row==Resolution3D?resolution3DBars:row==LowSpec?lowSpecBars:row==DetectSettings?detectBars:(row<Resolution?android:desktop)).data()+offset*barSize;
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
        tag(7,qolPage?"QUALITY OF LIFE":displayPage?"DISPLAY":"OPTIONS");
        const int tagGap=qolPage?std::min(columns/2-20,std::max(25,tagMasks["QUALITY OF LIFE"].w/2+4)):25;
        for(int y=0;y<14;y++) {
            int reach=8-std::abs(2*y-13)/2;
            auto line=canvas.data()+(7+y)*columns;
            for(int d=0;d<reach+10;d++) {
                if(d==reach || d==reach+4 || d==reach+8) continue;
                line[columns/2-tagGap-d]=line[columns/2+tagGap-1+d]=
                    d<reach?0xff081031:d<reach+4?0xff0052bd:0xff00d8f8;
            }
        }
        const char* help[]={"CHANGE THE LCD GRID","CHANGE CAMERA FRAMING","SHOW MORE OR LESS TERRAIN","SHOW MORE OF THE BOSS ARENA",
                            "SET THE GAME VOLUME","SET THE ANALOG STICK DEAD ZONE","MARK HOMING ATTACK TARGETS",
                            language!=LanguageSetting::JapaneseScript?"PRESS A TO APPLY AND RESTART":language!=activeSetting?"APPLY JAPANESE SCRIPT":"JAPANESE SCRIPT CREDIT",
                            soundtrackAvailable?(soundtrackHD!=activeSoundtrackHD?"A TO APPLY AND RESTART":"ORIGINAL OR CD AUDIO"):"CD AUDIO PACK NOT AVAILABLE",
                            voiceAvailable?(voiceJP!=activeVoiceJP?"A TO APPLY AND RESTART":(voiceJP&&!voiceTitleReady?"REIMPORT JAPANESE ROM FOR TITLE":"ENGLISH OR JAPANESE VOICES")):"IMPORT JAPANESE ROM FIRST",
                            "CONFIGURE CONTROLS",
                            "OPEN OPTIONAL IMPROVEMENTS",
                            mode==Fullscreen?"FULLSCREEN USES DESKTOP SIZE":"CHANGE WINDOW SIZE",
                            "CHANGE GRAPHICS BACKEND","CHANGE WINDOW MODE",
                            "SYNC TO THE MONITOR","TRIPLE CAN ADD INPUT DELAY",
                            software3D!=activeSoftware3D?"A TO APPLY AND RESTART":"SOFTWARE MAY HELP SLOW GPUS",
                            activeSoftware3D?"NEEDS HARDWARE RENDERER":resolution3DHelp[resolution3D-1],
                            lowSpecPreference!=activeLowSpec?"PRESS A TO APPLY AND RESTART":lowSpecPreference&&resolution3D>1?"LOW SPEC: USE 1X FOR FRAME SKIP":"KEEP GAME SPEED ON SLOW PCS",
                            detectAvailable?"A: TEST BEST GRAPHICS SETTINGS":"OPEN VIA ENCORE LAUNCHER"};
        if(notice>0) { --notice; tag(height-21,message); }
        else if(qolPage) {
            const char* qhelp=qol.row==QoLDraft::SuperForms?"AVAILABLE AFTER EXTRA ZONE":qol.row==QoLDraft::RetrySpecial?"RETRY A FAILED SPECIAL STAGE":qol.row==QoLDraft::AirBoost?"ONE AIR BOOST PER JUMP":qol.row==QoLDraft::TwoDigitLives?"SHOW LIVES UP TO 99":qol.row==QoLDraft::Stomp?"ONE STOMP PER JUMP":qol.row==QoLDraft::Homing?"CHOOSE HOMING STYLE":qol.row==QoLDraft::SuperHover?"SUPER FORM FLIGHT":qol.row==QoLDraft::RestartAct?"RESTART ACT FROM PAUSE":qol.row==QoLDraft::RestartSpecial?"RESTART SPECIAL FROM PAUSE":"A SAVE / B CANCEL";
            tag(height-21,qhelp);
        } else if(selected && !entering) tag(height-21,!displayPage && cursor==Resolution?"OPEN DISPLAY SETTINGS":help[cursor]);
        return true;
    }
};
}
