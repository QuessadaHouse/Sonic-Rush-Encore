// Touch and pen use the Windows pointer API.
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#if !defined(WINVER) || WINVER < 0x0602
#undef WINVER
#define WINVER 0x0602
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <vector>
#include <thread>

#include "gpu3d.h"
#include "melonds_compute/ComputeHost.h"
#include "margins.hpp"
#include "runner_view.hpp"
#include "story_audit.hpp"
#include "savestate.h"
#include "savestate_slots.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include "controller.hpp"
#include "display.hpp"
#include "sound.hpp"
#include "modern.hpp"
#include "input_mapping.hpp"
#include "options.hpp"
#include "rush_jp_voice.hpp"
#include "mouse.hpp"
#include "special_pad_v3.hpp"
#include "special_trick_badge.hpp"
#include "special_intro_labels.hpp"
#include "special_retry.hpp"
#include "retry_menu_sound.hpp"

// The desktop GL host finishes same-frame readback inside gpu3d.cpp.
void android_finish_scanout() {}
static unsigned cutsceneId=0,cutscenePage=0;
static bool cutsceneSelftest=false,cutsceneTriggered=false;
static bool cutsceneSession=false;
static constexpr const char* cutsceneCheckpoint="cutscene-session.checkpoint";
static const NdsSavestateIdentity cutsceneIdentity{"rush-ptbr-cutscene-session-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
static bool validCutscene(unsigned id) {
    return (id>=1&&id<=16)||(id>=21&&id<=29)||(id>=40&&id<=47)||(id>=51&&id<=57);
}
static bool readCutsceneRequest(unsigned long long& token,unsigned& id) {
    auto f=fopen("cutscene-request.txt","r");
    if(!f) return false;
    const bool ok=fscanf(f,"%llu %u",&token,&id)==2;
    fclose(f);
    return ok;
}
static StoryAudit cutsceneAudit;
extern "C" void android_map_script() {
    if(cutsceneId) {
        cutsceneAudit.chooseScript();
        if(!cutsceneTriggered) fprintf(stderr,"[cutscene] script requested: %u\n",cutsceneId);
        cutsceneTriggered=true;
    }
}
static int probeZone=-1;
static unsigned sweepEnd=0;
static bool probeSpecial=false;
extern "C" void android_story_entry(uint32_t* regs) {
    if(probeZone<0 || regs[12]!=0x0203051c || regs[0] || regs[1]!=0x0204d834) return;
    if(sweepEnd) bus_device_write32(9,0x0208fe70,12345);
    bus_device_write16(9,0x022c457c,(probeSpecial || sweepEnd?0:0x200)|probeZone);
    if(probeSpecial) {
        regs[0]=1;
        regs[1]=0x0230c9f4; // USA SpecialStage_Start, same isolated entry as Android.
    }
    probeZone=-1;
}
int nds_runner_main(int, char**);
extern "C" bool rush_hd_ost_available();
extern "C" bool rush_hd_ost_pack_present();
extern "C" void rush_hd_ost_set_enabled(bool);
extern "C" bool rush_hd_ost_set_hq_output(bool);
extern "C" void rush_hd_ost_set_context(bool);
extern "C" unsigned rush_hd_ost_read_hq(int16_t*,unsigned);
extern "C" void rush_hd_ost_report();

namespace {
using Clock = std::chrono::steady_clock;
constexpr int zoomRows[] = {192,240,288,336,384};
bool inBoss=false, zoomChanged=false;
int zoom=3, bossZoom=3, framing=0, lcdMode=1;
void cycleZoom() {
    int& preset=inBoss?bossZoom:zoom;
    preset=(preset+1)%5;
    zoomChanged=true;
}
bool quit=false, paced=false;
bool restartLanguage=false;
desktop::ControlMapping inputMapping;
bool controlsRequested=false,controlsWaitRelease=false;
constexpr UINT controlsMenuId=0x1200;
HWND window;
desktop::SpecialMouse specialMouse;
desktop::SpecialPadV2 specialPad;
desktop::SpecialIntroTap specialIntro;
int specialStickX=0;unsigned specialDigital=0;bool specialHasGamepad=false,specialPlaystation=false;
static bool specialControlsEnabled() {
    if(std::getenv("RUSH_SPECIAL_TOUCH_ONLY"))return false;
    auto* f=fopen("special-controls.cfg","r");if(!f)return true;
    char value[16]{};const bool touch=fscanf(f,"%15s",value)==1 && !strcmp(value,"touch");fclose(f);return !touch;
}
const bool specialPadEnabled=specialControlsEnabled();
UINT32 specialPointer=0;
void cancelSpecialContact() {
    specialPointer=0;
    specialMouse.cancel();
}
std::vector<uint16_t> replay;
int clientWidth=1280, clientHeight=800;
unsigned replayTick=0;
struct Probe { unsigned tick,x,y; };
std::vector<Probe> probes;
bool entered=false, finished=false;

unsigned replayInput(unsigned frame) {
    int timer=int(sonic_arm9_word(0x022c4580));
    if(!entered && timer==3) {
        const auto player=sonic_arm9_word(0x0236ac60);
        if(player==0x020907c0 || (sweepEnd && getenv("RUSH_GLIDER_QA") && player>=0x02000000 && player<0x023ff000)) {
            entered=true;fprintf(stderr,"[glider-qa] stage timer started: player=%08x\n",player);
        }
    }
    if(!entered) {
        auto tap=[frame](unsigned start){return frame-start<4;};
        return tap(330)||tap(920)?8:tap(1040)||tap(1160)?1:0;
    }
    if(finished) return 0;
    if(timer-3<int(replayTick) || timer-3>int(replayTick)+1) {
        fprintf(stderr,"clock discontinuity %u -> %d\n",replayTick,timer);
        quit=true;
        return 0;
    }
    replayTick=timer-3;
    if(sweepEnd) {
        for(auto it=probes.rbegin();it!=probes.rend();++it) {
            if(it->tick>unsigned(timer)) continue;
            if(it->x==65535 && it->y==65535) break;
            const auto player=sonic_arm9_word(0x0236ac60);
            if(player>=0x02000000 && player<0x023ff000) {
                bus_device_write16(9,player+0x3c4,2);
                bus_device_write32(9,player+16,it->x<<8);
                bus_device_write32(9,player+20,it->y<<8);
            }
            break;
        }
    }
    return replayTick<replay.size()?replay[replayTick]:0;
}

LRESULT CALLBACK messages(HWND h, UINT msg, WPARAM key, LPARAM data) {
    if(msg==WM_CLOSE) { quit=true; return 0; }
    if(msg==WM_SYSCOMMAND && (key&0xfff0)==controlsMenuId){controlsRequested=true;return 0;}
    if(msg==WM_KEYDOWN && !(data & (1<<30))) {
        if(key==VK_F1) controlsRequested=true;
        if(key==VK_F2) lcdMode=(lcdMode+1)%7;
        if(key==VK_F3) framing=(framing+1)%3;
        if(key==VK_F4) cycleZoom();
        if(key==VK_ESCAPE) quit=true;
    }
    auto resizePointer=[h]() {
        RECT rect{};
        GetClientRect(h,&rect);
        specialMouse.resizeClient(rect.right,rect.bottom);
    };
    if(msg==WM_POINTERCAPTURECHANGED) {
        if(GET_POINTERID_WPARAM(key)==specialPointer) cancelSpecialContact();
        return 0;
    }
    if(msg==WM_POINTERDOWN || msg==WM_POINTERUPDATE || msg==WM_POINTERUP) {
        const UINT32 id=GET_POINTERID_WPARAM(key);
        POINTER_INFO pointer{};
        if(!GetPointerInfo(id,&pointer)) {
            if(id==specialPointer && msg==WM_POINTERUP) cancelSpecialContact();
            return DefWindowProcW(h,msg,key,data);
        }
        if(pointer.pointerType!=PT_TOUCH && pointer.pointerType!=PT_PEN)
            return DefWindowProcW(h,msg,key,data);
        if(pointer.pointerFlags&POINTER_FLAG_CANCELED) {
            if(id==specialPointer) cancelSpecialContact();
            return 0;
        }
        POINT pt=pointer.ptPixelLocation;
        if(!ScreenToClient(h,&pt)) return 0;
        if(msg==WM_POINTERDOWN) {
            if((pointer.pointerFlags&POINTER_FLAG_INCONTACT) && !specialPointer && !specialMouse.holding()) {
                resizePointer();
                if(specialMouse.onDown(pt.x,pt.y)) specialPointer=id;
            }
        } else if(id==specialPointer) {
            if(msg==WM_POINTERUP) {
                specialPointer=0;
                specialMouse.onUp(pt.x,pt.y);
            } else if(pointer.pointerFlags&POINTER_FLAG_INCONTACT) {
                specialMouse.onMove(pt.x,pt.y);
            } else cancelSpecialContact();
        }
        // Touch and pen get implicit pointer capture until contact ends.
        // A second contact and pen hover do not move the DS stylus.
        return 0;
    }
    if(msg==WM_LBUTTONDOWN || msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) {
        // Windows may also promote a touch or pen packet to a legacy mouse
        // message. Keep a single stylus owner and avoid duplicate taps.
        constexpr ULONG_PTR penOrTouch=0xff515700u;
        if(specialPointer || (ULONG_PTR(GetMessageExtraInfo())&0xffffff00u)==penOrTouch) return 0;
        const int x=int(int16_t(data&0xffff)),y=int(int16_t((uint32_t(data)>>16)&0xffff));
        if(msg==WM_LBUTTONDOWN) {
            resizePointer();
            if(specialMouse.onDown(x,y)) SetCapture(h);
        } else if(msg==WM_MOUSEMOVE) {
            specialMouse.onMove(x,y);
        } else if(specialMouse.onUp(x,y) && GetCapture()==h) ReleaseCapture();
        return 0;
    }
    if(msg==WM_CAPTURECHANGED || msg==WM_KILLFOCUS || msg==WM_CANCELMODE ||
       (msg==WM_ACTIVATEAPP && !key)) {
        if(msg!=WM_CAPTURECHANGED || (!specialPointer && specialMouse.holding()))
            cancelSpecialContact();
        return 0;
    }
    return DefWindowProcW(h,msg,key,data);
}

unsigned buttons(int stick) {
    unsigned result=inputMapping.keyboardMask([](int k){return (GetAsyncKeyState(k)&0x8000)!=0;});
    const bool keyboardActive=result!=0;
    specialStickX=0;specialDigital=result;specialHasGamepad=false;specialPlaystation=false;
    static auto next=Clock::now();
    static desktop::Controller controller;
    static desktop::SDLGamepad sdl;
    static bool usingSDL=false,wasLeft=false,wasRight=false,previouslyConnected=false,preferPad=true;
    static int oldTrigger=0;
    desktop::PadState pad{};
    bool connected=false;
    if(Clock::now()>=next) {
        if(usingSDL) {
            connected=sdl.poll(pad);
            if(!connected){usingSDL=false;wasLeft=wasRight=false;oldTrigger=0;}
        }
        if(!connected) {
            XINPUT_STATE state{};
            if(controller.read(XInputGetState,state)) {
                const auto& raw=state.Gamepad;
                constexpr WORD masks[]={XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_BACK,XINPUT_GAMEPAD_START,
                    XINPUT_GAMEPAD_DPAD_RIGHT,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_DPAD_DOWN,
                    XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y};
                for(unsigned i=0;i<12;i++)if(raw.wButtons&masks[i])pad.physical|=1u<<i;
                pad.x=raw.sThumbLX;pad.y=raw.sThumbLY;
                pad.leftStick=(raw.wButtons&XINPUT_GAMEPAD_LEFT_THUMB)!=0;
                pad.rightStick=(raw.wButtons&XINPUT_GAMEPAD_RIGHT_THUMB)!=0;
                pad.trigger=(raw.bRightTrigger>128)-(raw.bLeftTrigger>128);
                connected=true;
            } else if(sdl.poll(pad)) {connected=true;usingSDL=true;}
        }
        if(connected) {
            result|=inputMapping.padMask(pad.physical);
            if(!previouslyConnected)preferPad=true;
            previouslyConnected=true;
            if(keyboardActive)preferPad=false;
            if(pad.physical||std::abs(pad.x)>15000||std::abs(pad.y)>15000)preferPad=true;
            specialStickX=pad.x;specialDigital=result;specialHasGamepad=preferPad;specialPlaystation=pad.ps;
            result=controller.directions(result,pad.x,pad.y,stick);
            if(!controlsWaitRelease) {
                if(pad.leftStick&&!wasLeft)framing=(framing+1)%3;
                if(pad.rightStick&&!wasRight)cycleZoom();
                if(pad.trigger&&!oldTrigger)lcdMode=(lcdMode+pad.trigger+7)%7;
            }
            oldTrigger=pad.trigger;wasLeft=pad.leftStick;wasRight=pad.rightStick;
        } else {next=Clock::now()+std::chrono::seconds(1);wasLeft=wasRight=false;oldTrigger=0;previouslyConnected=false;}
    }
    if(controlsWaitRelease){
        if(!result&&!pad.leftStick&&!pad.rightStick&&!pad.trigger) controlsWaitRelease=false;
        specialDigital=0;specialStickX=0;
        return 0;
    }
    return result;
}

// Keep buffers alive until the device returns them. Never wait on a missing device.
struct Sound {
    HWAVEOUT device=nullptr;
    struct Buffer { WAVEHDR header{}; short data[4096]; };
    Buffer queue[4]{};
    int pos=0;
    explicit Sound(unsigned rate=32824) {
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,rate,rate*4,4,16,0};
        if(waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
            device=nullptr;
            fprintf(stderr,"No Windows audio output\n");
        }
    }
    void push(const short* pcm,int frames) {
        if(!device || !frames) return;
        auto& b=queue[pos];
        auto& h=b.header;
        if(h.dwFlags&WHDR_INQUEUE) return;
        if(h.dwFlags&WHDR_PREPARED) waveOutUnprepareHeader(device,&h,sizeof(h));
        std::copy_n(pcm,frames*2,b.data);
        h={};
        h.lpData=reinterpret_cast<char*>(b.data);
        h.dwBufferLength=frames*4;
        if(waveOutPrepareHeader(device,&h,sizeof(h))==0 && waveOutWrite(device,&h,sizeof(h))==0)
            pos=(pos+1)%4;
    }
    ~Sound() {
        if(!device) return;
        waveOutReset(device);
        for(auto& b:queue) waveOutUnprepareHeader(device,&b.header,sizeof(b.header));
        waveOutClose(device);
    }
};

void present(const uint32_t* image,int cols,int rows,int w,int h) {
    BITMAPINFO info{};
    auto& header=info.bmiHeader;
    header.biSize=sizeof(header);
    header.biWidth=cols;
    header.biHeight=-rows;
    header.biPlanes=1;
    header.biBitCount=32;
    desktop::Layout layout(cols,rows,w,h,false);
    int width=layout.cw,height=layout.ch,x=layout.x(),y=layout.y();
    HDC dc=GetDC(window);
    SetStretchBltMode(dc,COLORONCOLOR);
    StretchDIBits(dc,x,y,width,height,0,0,cols,rows,image,&info,DIB_RGB_COLORS,SRCCOPY);
    if(x>0) {
        PatBlt(dc,0,0,x,h,BLACKNESS);
        PatBlt(dc,x+width,0,w-x-width,h,BLACKNESS);
    }
    if(y>0) {
        PatBlt(dc,0,0,w,y,BLACKNESS);
        PatBlt(dc,0,y+height,w,h-y-height,BLACKNESS);
    }
    ReleaseDC(window,dc);
}
}

int android_frontend() {
    SetProcessDPIAware();
    desktop::Options options;
    inputMapping.read();
    OptionsExit exitPage;
    bool menuProbe=replay.empty() && getenv("RUSH_OPTIONS_TEST")!=nullptr;
    const bool headlessMenu=menuProbe && getenv("RUSH_MENU_HEADLESS");
    const bool headlessSweep=sweepEnd && getenv("RUSH_GLIDER_QA");
    const bool autoMenu=headlessMenu && getenv("RUSH_MENU_AUTO");
    unsigned menuAge=0,menuDown=0; int lastMenuScene=-1;
    const bool captureSelection=menuProbe && getenv("RUSH_SELECTION_TEST");
    const bool captureStage=menuProbe && getenv("RUSH_STAGE_TEST");
    std::vector<unsigned short> script;
    if(menuProbe) {
        if(const char* boss=getenv("RUSH_BOSS_TEST"))
            if(*boss>='1' && *boss<='8' && !boss[1]) probeZone=*boss-'1';
        if(const char* stage=getenv("RUSH_SPECIAL_TEST"))
            if(*stage>='1' && *stage<='7' && !stage[1]) {
                probeZone=*stage-'1';
                probeSpecial=true;
            }
        auto f=fopen("options.inputs","rb");
        if(!f) return 1;
        unsigned short key;
        while(fread(&key,2,1,f)==1 && script.size()<3000) script.push_back(key);
        fclose(f);
        if(script.empty()) return 1;
    }
    if(replay.empty()) {
        options.load(lcdMode,framing,zoom,bossZoom);
        clientWidth=options.modes[options.resolution][0];
        clientHeight=options.modes[options.resolution][1];
    }
    if(!options.assets()) fprintf(stderr,"Desktop settings artwork missing\n");
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof(wc);
    wc.lpfnWndProc=messages;
    wc.hInstance=GetModuleHandle(nullptr);
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.lpszClassName=L"RushEncore";
    auto icon=[&](int x,int y) {
        return static_cast<HICON>(LoadImageW(wc.hInstance,MAKEINTRESOURCEW(1),IMAGE_ICON,
            GetSystemMetrics(x),GetSystemMetrics(y),LR_SHARED));
    };
    wc.hIcon=icon(SM_CXICON,SM_CYICON);
    wc.hIconSm=icon(SM_CXSMICON,SM_CYSMICON);
    RegisterClassExW(&wc);
    RECT bounds{0,0,clientWidth,clientHeight};
    AdjustWindowRect(&bounds,WS_OVERLAPPEDWINDOW,FALSE);
    window=CreateWindowW(wc.lpszClassName,L"Sonic Rush Encore",WS_OVERLAPPEDWINDOW|((cutsceneSelftest||headlessMenu||headlessSweep)?0:WS_VISIBLE),
                         CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,
                         nullptr,nullptr,wc.hInstance,nullptr);
    if(!window) return 1;
    if(auto sys=GetSystemMenu(window,FALSE)){
        AppendMenuW(sys,MF_SEPARATOR,0,nullptr);
        std::wstring title=desktop::controlText(options.activeLanguage,0);title+=L" (F1)";
        AppendMenuW(sys,MF_STRING,controlsMenuId,title.c_str());
    }
    if(replay.empty() && !options.fit(window)) {
        // A handheld work area can be smaller than every framed preset.
        options.mode=desktop::Options::Fullscreen;
        if(!options.fit(window)) return 1;
    }
    timeBeginPeriod(1);
    android_load_framing();
    g_sonic_pc.screen_mode=1;
    nds_gpu3d_set_threaded(true);
    nds_gpu2d_set_threaded(false,3);
    const bool perfLog=getenv("RUSH_PERF_LOG")!=nullptr;
    double perfEmu=0,perfCompose=0,perfPresent=0,perfWork=0,perfMax=0;
    // The 3D readback blocks inside the emulation window. Report it apart, so
    // a slow GPU is not mistaken for a slow CPU.
    uint64_t perfGpuLast=0;double perfGpu=0,perfGpuMax=0;
    unsigned perfCount=0,perfOverBudget=0;
    bool ordered=false;
    auto view=std::make_unique<SingleScreen>();
    std::vector<uint32_t> pauseFrame;
    // Hardware keeps the automatic policy, including its fallback when the
    // driver has no OpenGL 4.3. NDS_3D_RENDERER still overrides either choice.
    if(!getenv("NDS_3D_RENDERER")) nds_gpu3d_set_renderer_preference(
        options.activeSoftware3D?NdsGpu3dRendererPolicy::Soft:NdsGpu3dRendererPolicy::Auto);
    fprintf(stderr,"[renderer3d] setting=%s\n",options.activeSoftware3D?"software":"hardware");
    if(!nds_compute_host_start()) return 5;
    struct ComputeScope { ~ComputeScope() { nds_compute_host_stop(); } } compute;
    fprintf(stderr,"polygons=%s\n",nds_compute_host_active()?"compute":"soft");
    // Validate the user's local pack once. The ROM cue fingerprint is also checked at playback.
    options.soundtrackAvailable=rush_hd_ost_pack_present();
    options.voiceAvailable=rush_jp_voice::available();
    const char* voice_active=getenv("RUSH_VOICE_JP_ACTIVE");
    options.voiceJP=options.activeVoiceJP=voice_active&&!strcmp(voice_active,"1");
    // Vanilla does not decode/load the external tracks. Validate the pack only when selected.
    const bool useHQ=options.soundtrackHD&&options.soundtrackAvailable&&rush_hd_ost_available()&&rush_hd_ost_set_hq_output(true);
    if(options.soundtrackHD&&!useHQ)options.soundtrackAvailable=false;
    if(!useHQ)rush_hd_ost_set_hq_output(false);
    rush_hd_ost_set_enabled(useHQ);
    options.soundtrackHD=options.activeSoundtrackHD=useHQ;
    const unsigned audioRate=useHQ?44100:32824;
    fprintf(stderr,"[soundtrack] mode=%s rate=%u local_pack=%d\n",useHQ?"hd-clean":"vanilla",audioRate,int(options.soundtrackAvailable));
    struct OstReport {bool hq;~OstReport(){if(hq)rush_hd_ost_report();}} ostReport{useHQ};
    desktop::Audio audio(audioRate);
    std::unique_ptr<Sound> fallback;
    auto metrics=Clock::now(), lastSubmit=metrics;
    std::vector<double> intervals;
    if(paced) intervals.reserve(replay.size()+1);
    unsigned samples=0;
    bool measuring=false;
    unsigned late=0;
    std::unique_ptr<desktop::Display> screen;
    std::unique_ptr<desktop::Modern> modern;
    auto activate=[&](int index) {
        modern.reset();
        screen.reset();
        if(!index) {
            if(getenv("RUSH_GDI")) return false;
            screen=std::make_unique<desktop::Display>();
            if(!screen->init(window,options.vsync,options.triple)) { screen.reset(); return false; }
        } else {
            modern=std::make_unique<desktop::Modern>();
            if(!modern->init(window,options.drivers[index],options.vsync,options.triple)) {
                fprintf(stderr,"GPU init failed: %s\n",SDL_GetError());
                modern.reset();
                return false;
            }
        }
        fprintf(stderr,"display vsync=%d pending=%d\n",int(options.vsync),options.triple?2:1);
        options.backend=index;
        fprintf(stderr,"presenter=%s\n",options.drivers[index]);
        return true;
    };
    if(const char* api=getenv("RUSH_GPU"))
        options.backend=!strcmp(api,"vulkan")?2:!strcmp(api,"direct3d12")?1:0;
    if(!cutsceneSelftest && !headlessSweep && !activate(options.backend) && !activate(0)) fprintf(stderr,"presenter=GDI\n");
    auto change=[&](int delta) {
        using O=desktop::Options;
        switch(options.cursor) {
            case O::LCD: lcdMode=(lcdMode+delta+7)%7; break;
            case O::Camera: framing=(framing+delta+3)%3; break;
            case O::BossZoom: bossZoom=(bossZoom+delta+5)%5; break;
            case O::Zoom: zoom=(zoom+delta+5)%5; break;
            case O::Volume: options.volume=(options.volume+delta+6)%6; break;
            case O::Stick: options.stick=(options.stick+delta+3)%3; break;
            case O::Reticle: options.reticle^=1; break;
            case O::Language: options.language=(options.language+delta+desktop::LanguageSetting::total)%desktop::LanguageSetting::total; return;
            case O::Voice:
                if(!options.voiceAvailable){options.warn("IMPORT JAPANESE ROM FIRST");return;}
                options.voiceJP=!options.voiceJP;return;
            case O::Renderer3D: options.software3D=!options.software3D;return;
            case O::Soundtrack:
                if(!options.soundtrackAvailable) {options.warn("CD AUDIO PACK NOT AVAILABLE");return;}
                options.soundtrackHD=!options.soundtrackHD;return;
            case O::Mode: {
                int old=options.mode;
                options.mode=(old+delta+3)%3;
                if(!options.fit(window)) {
                    options.mode=old;
                    options.warn("MODE UNAVAILABLE");
                    return;
                }
                break;
            }
            case O::Resolution:
                if(options.mode==O::Fullscreen) return;
                for(int n=1;n<=O::resolutions;n++)
                    if(options.resize(window,(options.resolution+n*delta+O::resolutions)%O::resolutions)) break;
                break;
            case O::VSync:
            case O::Buffer:
            case O::Backend: {
                int old=options.backend;
                audio.pause();
                auto sync=options.vsync, triple=options.triple;
                if(options.cursor==O::VSync) options.vsync=!sync;
                if(options.cursor==O::Buffer) options.triple=!triple;
                int requested=options.cursor==O::Backend?(old+delta+3)%3:old;
                if(!activate(requested)) {
                    options.vsync=sync;
                    options.triple=triple;
                    if(!activate(old)) activate(0);
                    options.warn("DISPLAY SETTING UNAVAILABLE");
                    return;
                }
                break;
            }
        }
        options.save(lcdMode,framing,zoom,bossZoom);
    };
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,2,TIMER_ALL_ACCESS);
    const bool captureIntro=!replay.empty() && !paced && getenv("RUSH_INTRO_CAPTURE");
    const bool captureResults=!replay.empty() && !paced && getenv("RUSH_RESULTS_CAPTURE");
    const bool interactiveMouse=!menuProbe && replay.empty();
    std::vector<uint32_t> specialBadge;
    desktop::SpecialIntroLabels specialIntroLabels;
    bool leaving=false;
    unsigned resultsStart=0;
    auto deadline=Clock::now();
    bool checkpointReady=false,checkpointAttempted=false,sessionReported=false;
    unsigned checkpointFrame=0,pendingScene=0;
    unsigned long long lastRequest=0;
    unsigned initialRequest=0;
    if(cutsceneSession) readCutsceneRequest(lastRequest,initialRequest);
    auto nextRequestPoll=Clock::now();
    desktop::SpecialRetry retry;
    desktop::RetryMenuSound retryMenuSound;
    const bool retryEnabled=interactiveMouse && !cutsceneId && !cutsceneSession &&
        !menuProbe && !headlessSweep && !autoMenu && replay.empty();
    if(retryEnabled) retryMenuSound.load("game.nds");
    for(unsigned i=0;!quit;) {
        MSG msg;
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if(quit) break;
        if(cutsceneSession && Clock::now()>=nextRequestPoll) {
            nextRequestPoll=Clock::now()+std::chrono::milliseconds(75);
            unsigned long long token=0;
            unsigned requested=0;
            if(readCutsceneRequest(token,requested) && token!=lastRequest) {
                lastRequest=token;
                if(!requested && cutsceneSelftest) { quit=true; break; }
                if(validCutscene(requested)) pendingScene=requested;
            }
        }
        if(cutsceneSession && checkpointReady && pendingScene) {
            std::string error;
            const auto requested=pendingScene;
            pendingScene=0;
            if(nds_savestate_load_core(cutsceneCheckpoint,cutsceneIdentity,&error)) {
                specialPad.reset();specialIntro.reset();
                nds_savestate_reset_host_history();
                cutsceneId=requested;
                cutsceneTriggered=false;
                sessionReported=false;
                cutsceneAudit=StoryAudit{};
                cutsceneAudit.single(cutsceneId);
                view=std::make_unique<SingleScreen>();
                options.visible=false;
                audio.pause();
                fallback.reset();
                i=checkpointFrame;
                deadline=Clock::now();
                fprintf(stderr,"[session] switched scene %u\n",cutsceneId);
            } else {
                fprintf(stderr,"[session] restore failed: %s\n",error.c_str());
            }
        }
        if(cutsceneSession && cutsceneSelftest && sessionReported) { Sleep(10); continue; }
        RECT rect;
        GetClientRect(window,&rect);
        int w=rect.right,h=rect.bottom;
        if(!w || !h || (!menuProbe && !cutsceneSelftest && replay.empty() && !(cutsceneSession && !sessionReported) && (IsIconic(window) || GetForegroundWindow()!=window))) {
            specialPad.reset();specialIntro.reset();
            if(useHQ)rush_hd_ost_set_context(false);
            retryMenuSound.stop();
            audio.pause();
            if(useHQ)fallback.reset();
            Sleep(20);
            deadline=Clock::now();
            continue;
        }
        if(i==0) fprintf(stderr,"client=%dx%d\n",w,h);
        unsigned keys=menuProbe?script[i]:replay.empty()?buttons(options.stick):replayInput(i);
        if(headlessSweep && !entered) {
            keys=0;
            if(i%30==0) {
                auto sc=view->current();
                if(sc==SonicScene::MainMenu || sc==SonicScene::CharacterSelect || sc==SonicScene::ZoneMap || sc==SonicScene::ZoneDialog || sc==SonicScene::ZoneActSelect || sc==SonicScene::StageIntro || sc==SonicScene::StageReady) keys=1;
                else if(sc==SonicScene::PublisherSplash || sc==SonicScene::OpeningAnimation || sc==SonicScene::TitleScreen || sc==SonicScene::Other)keys=8;
            }
        }
        if(autoMenu) {
            const auto sc=view->current();if(int(sc)!=lastMenuScene){lastMenuScene=int(sc);menuAge=0;}else ++menuAge;
            keys=0;
            if(sc==SonicScene::MainMenu) {
                if(menuAge>=120 && menuAge%30==0 && menuDown<3){keys=128;++menuDown;}
                else if(menuDown==3&&menuAge>=240&&menuAge%60==0)keys=1;
            } else if(sc==SonicScene::PublisherSplash||sc==SonicScene::OpeningAnimation||sc==SonicScene::TitleScreen||sc==SonicScene::Other) {
                if(i%30==0)keys=8;
            }
        }
        if(cutsceneId && !cutsceneTriggered) {
            const auto scene=view->current(); keys=0;
            if(i%30==0) {
                if(scene==SonicScene::MainMenu || scene==SonicScene::CharacterSelect) keys=1;
                else if(scene==SonicScene::PublisherSplash || scene==SonicScene::OpeningAnimation || scene==SonicScene::TitleScreen || scene==SonicScene::Other) keys=8;
            }
        }
        if(cutsceneSession && cutsceneTriggered && GetForegroundWindow()!=window) keys=0;
        if(cutsceneSelftest && cutsceneTriggered) {
            keys=0;
            if(cutsceneAudit.readyFor(cutsceneId) && cutsceneAudit.currentPage()<cutscenePage && i%30==0) keys=1;
        }
        if(cutsceneId && !cutsceneTriggered && i>3000) { fprintf(stderr,"[cutscene] no map dialogue reached\n"); return 12; }
        if(zoomChanged) {
            options.save(lcdMode,framing,zoom,bossZoom);
            zoomChanged=false;
        }
        if(retryEnabled && retry.modal) {
            const unsigned before=retry.selected;
            const int choice=retry.input(keys);
            // Do not tick the guest audio engine while the retry modal freezes
            // it. One native-asset host cue on a real selection/decision edge.
            // Confirmation wins when both inputs arrive in the same frame.
            if(!headlessSweep && !menuProbe && !cutsceneSelftest) {
                const int cue=desktop::RetryMenuSound::eventCue(choice,before,retry.selected);
                if(cue>=0)retryMenuSound.play(cue==1,options.volume);
            }
            if(choice>=0) {
                auto checkpoint=retry.checkpoint;
                retry.modal=false;
                retry.waitRelease=true;
                cancelSpecialContact();
                specialPad.reset();specialIntro.reset();
                nds_set_key_mask(4095);
                nds_set_touch(128,96,false);
                if(choice==0) {
                    std::string error;
                    if(nds_savestate_restore_session_checkpoint(checkpoint,&error)) {
                        nds_savestate_reset_host_history();
                        view=std::make_unique<SingleScreen>();
                        options.visible=false;
                        if(useHQ)rush_hd_ost_set_context(false);
                        audio.pause(); fallback.reset(); deadline=Clock::now();
                        retry.onRestored();
                        fprintf(stderr,"[special-retry] restored stage=%u\n",retry.id);
                    } else {
                        fprintf(stderr,"[special-retry] restore refused: %s\n",error.c_str());
                        retry.clear();
                    }
                } else {
                    fprintf(stderr,"[special-retry] declined stage=%u\n",retry.id);
                    retry.clear();
                }
                continue;
            }
            const auto* p=retry.render(options.activeLanguage,options.font);
            if(modern && !modern->draw(p,retry.w,retry.h,w,h,true,lcdMode,false))return 5;
            if(screen && !screen->draw(p,retry.w,retry.h,w,h,true,lcdMode,false,0))screen.reset();
            if(!modern&&!screen)present(p,retry.w,retry.h,w,h);
            audio.pause();fallback.reset();Sleep(16);deadline=Clock::now();
            continue;
        }
        if(retryEnabled && retry.waitRelease) {
            if(!(keys&4095))retry.waitRelease=false;
            keys=0;
        }
        int delta=0;
        keys=options.input(keys,delta);
        if(options.controlsApply||controlsRequested) {
            options.controlsApply=false;controlsRequested=false;
            if(!menuProbe&&!headlessSweep&&!cutsceneSelftest&&replay.empty()&&!cutsceneId&&!cutsceneSession) {
                audio.pause();fallback.reset();cancelSpecialContact();
                specialPad.reset();specialIntro.reset();nds_set_key_mask(4095);nds_set_touch(128,96,false);
                desktop::ControlDialog(inputMapping,options.activeLanguage).show(window);
                controlsWaitRelease=true;options.previous=0;
                deadline=Clock::now();continue;
            }
            if(menuProbe)fprintf(stderr,"[controls] configuration requested\n");
        }
        if(options.languageApply) {
            options.languageApply=false;
            if(options.language!=options.activeLanguage) {
                const bool confirmed=menuProbe || MessageBoxW(window,desktop::locale_dialog(options.activeLanguage,false),desktop::locale_text(options.activeLanguage,7),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                if(confirmed) {
                    if(desktop::LanguageSetting::write(options.language)) {
                        fprintf(stderr,"[language] persisted %s; requesting normal restart\n",desktop::LanguageSetting::codes[options.language]);
                        restartLanguage=!menuProbe;
                        quit=true;
                        break;
                    }
                    options.warn("CANNOT SAVE SETTINGS");
                }
            }
        }
        if(options.voiceApply) {
            options.voiceApply=false;
            if(options.voiceJP!=options.activeVoiceJP) {
                if(options.voiceJP&&!rush_jp_voice::available()) {
                    options.warn("IMPORT JAPANESE ROM FIRST");options.voiceJP=false;options.voiceAvailable=false;
                } else {
                    const bool confirm=menuProbe || MessageBoxW(window,L"Apply voice language and restart to the title? Your save will be kept.",desktop::locale_text(options.activeLanguage,53),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                    if(confirm) {
                        if(desktop::VoiceSetting::write(options.voiceJP)) {
                            fprintf(stderr,"[voice] persisted %s; requesting normal restart\n",options.voiceJP?"ja":"en");
                            restartLanguage=!menuProbe;quit=true;break;
                        } else options.warn("CANNOT SAVE SETTINGS");
                    } else options.voiceJP=options.activeVoiceJP;
                }
            }
        }
        if(options.rendererApply) {
            options.rendererApply=false;
            if(options.software3D!=options.activeSoftware3D) {
                const bool confirm=menuProbe || MessageBoxW(window,desktop::renderer_dialog(options.activeLanguage),desktop::locale_text(options.activeLanguage,58),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                if(confirm) {
                    if(desktop::Renderer3DSetting::write(options.software3D)) {
                        fprintf(stderr,"[renderer3d] persisted %s; requesting normal restart\n",options.software3D?"software":"hardware");
                        restartLanguage=!menuProbe;quit=true;break;
                    }
                    options.warn("CANNOT SAVE SETTINGS");
                } else options.software3D=options.activeSoftware3D;
            }
        }
        if(options.soundtrackApply) {
            options.soundtrackApply=false;
            if(options.soundtrackHD!=options.activeSoundtrackHD) {
                if(options.soundtrackHD&&(!options.soundtrackAvailable||!rush_hd_ost_available())) {options.warn("CD AUDIO PACK NOT AVAILABLE");options.soundtrackHD=false;options.soundtrackAvailable=false;}
                else {
                    const bool confirm=menuProbe || MessageBoxW(window,desktop::soundtrack_dialog(options.activeLanguage),desktop::locale_text(options.activeLanguage,47),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                    if(confirm) {
                        if(desktop::SoundtrackSetting::write(options.soundtrackHD)) {
                            fprintf(stderr,"[soundtrack] persisted %s; requesting normal restart\n",options.soundtrackHD?"hd-clean":"vanilla");
                            restartLanguage=!menuProbe;quit=true;break;
                        }
                        options.warn("CANNOT SAVE SETTINGS");
                    } else options.soundtrackHD=options.activeSoundtrackHD;
                }
            }
        }
        if(!options.visible || options.sound>=0) pendingOptionSound=options.sound;
        if(delta) {
            change(delta);
            if(options.cursor>=desktop::Options::Resolution) deadline=Clock::now();
            GetClientRect(window,&rect);
            w=rect.right; h=rect.bottom;
        }
        android_set_reticle(options.reticle!=0);
        const auto specialScene=view->current();
        const bool specialNow=!options.visible && !leaving &&
            (specialScene==SonicScene::SpecialStageIntro ||
              (specialScene==SonicScene::SpecialStagePlay && !stage_pause_active()));
        if(interactiveMouse) {
            if(!specialNow) {
                specialPad.reset();
                cancelSpecialContact();
                if(GetCapture()==window) ReleaseCapture();
            } else {
                specialMouse.resizeClient(w,h);
                keys=specialMouse.poll(keys);
            }
        }
        // A continues the intro once. Poll after manual pointer so it wins;
        // held A is masked until released, even if the guest enters gameplay.
        keys=specialIntro.poll(keys,specialPadEnabled&&specialNow&&specialScene==SonicScene::SpecialStageIntro,
                               interactiveMouse&&specialMouse.holding());
        if(interactiveMouse&&specialNow&&specialScene==SonicScene::SpecialStagePlay&&specialPadEnabled) {
            const auto special=desktop::specialView(sonic_arm9_word,(keys&1u)||specialPad.attackPending());
            keys=specialPad.poll(keys,specialStickX,specialDigital,options.stick,
                        specialMouse.holding(),special,true,true);
        }else if(interactiveMouse) specialPad.reset();
        nds_set_key_mask(~keys&4095);
        keys=view->touch(keys);
        nds_set_touch((keys>>12)&255,(keys>>20)&255,keys&(1<<28));
        if(useHQ) {
            const auto scene=view->current();
            // Include map/transition startup so the exact whitelisted BGM can start at its cue onset.
            // Unsupported cues cannot replace guest music; explicit pause/focus loss blocks the current cue.
            const bool stageContext=view->stage()||scene==SonicScene::StageIntro||scene==SonicScene::StageReady||
                scene==SonicScene::ZoneActSelect||scene==SonicScene::ZoneDialog||scene==SonicScene::ZoneMap||scene==SonicScene::Other||scene==SonicScene::ExtraBattle||scene==SonicScene::ExtraTransition||
                scene==SonicScene::TitleScreen||scene==SonicScene::MainMenu||scene==SonicScene::CharacterSelect;
            rush_hd_ost_set_context(!options.visible&&!leaving&&stageContext&&!stage_pause_active()&&!cutsceneId);
        }
        auto perfStart=perfLog?Clock::now():Clock::time_point{};
        constexpr uint64_t period=2130ull*263;
        auto target=(scheduler_system_timestamp()/period+1)*period;
        while(scheduler_system_timestamp()<target) {
            if(scheduler_cpu_terminal_halted(0)&&scheduler_cpu_terminal_halted(1)) return 2;
            scheduler_run_round();
        }
        auto perfAfterEmu=perfLog?Clock::now():Clock::time_point{};
        short pcm[4096];
        int frames=nds_spu_read_output(pcm,2048); // always drain original guest-rate ring
        if(useHQ)frames=int(rush_hd_ost_read_hq(pcm,2048)); // never submit both rings
        if(menuProbe && options.visible && frames>0) {
            uint32_t hash=2166136261u;
            for(int j=0;j<frames*2;++j) hash=(hash^uint16_t(pcm[j]))*16777619u;
            fprintf(stderr,"options-audio frame=%u cue=%d pcm=%08x\n",i,options.sound,hash);
        }
        rush_hud::gain(pcm,frames*2,options.volume);
        if(!menuProbe && !cutsceneSelftest && !(cutsceneSession && !sessionReported) && (replay.empty() || paced)) {
            if(!fallback && !audio.push(pcm,frames,Clock::now()-deadline>std::chrono::milliseconds(13))) {
                audio.pause();
                fallback=std::make_unique<Sound>(audioRate);
                fprintf(stderr,"audio=waveOut\n");
            }
            if(fallback) fallback->push(pcm,frames);
        }
        int lcd=-1;
        const auto now=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch());
        auto columns=[&](int rows){return std::clamp((rows*w+h/2)/h,256,WorldViewport::maxWidth);};
        const int scale=std::min(w/320,h/240);
        const int grid=scale?((240<<10)|(std::min(448,w/scale)&~1)):0;
        const int cardWidth=std::min(448,columns(192));
        auto composite=view->frame(0,lcd,0,now.count(),(grid<<10)|cardWidth,zoomRows[bossZoom]);
        const auto scene=view->current();
        inBoss=scene==SonicScene::BossBattle;
        transformWork=scene==SonicScene::BossTransition && view->workAddress()>=0x02000000 &&
                      view->workAddress()<=0x023ff424?view->workAddress():0;
        const bool ready=scene==SonicScene::StageReady;
        const int rows=zoomRows[zoom];
        int request=ready||view->stage()?WorldViewport{columns(rows),rows}.packed():0;
        if(ordered!=bool(request)) {
            ordered=bool(request);
            nds_gpu2d_set_threaded(ordered,3);
        }
        int published=0;
        bool paused=false;
        auto world=android_world(request,published,framing,paused,view->guestScene()==SonicScene::StageReady);
        auto size=WorldViewport::decode(published);
        bool menu=view->wideMenuWidth()!=0;
        bool expanded=!menu && world && size.width && !ready;
        if(scene==SonicScene::BossBattle && options.ready && stage_pause_active())
            composite=view->bossHints(composite,lcd,zoomRows[bossZoom],framing,lcdMode,options.font);
        auto pixels=menu?view->wideMenu():expanded?world:composite?composite:nds_gpu2d_framebuffer(lcd==1);
        int width=menu?view->wideMenuWidth():expanded?size.width:256;
        int height=menu?view->menuHeight():expanded?size.height:192;
        if(expanded && paused && options.ready) {
            pauseFrame.assign(world,world+width*height);
            SingleScreen::pauseHints(pauseFrame.data(),width,height,0,framing,lcdMode,options.font);
            pixels=pauseFrame.data();
        }
        if(cutsceneId) {
            cutsceneAudit.sample(i,*view,lcd,composite);
            if(cutsceneSession && !checkpointAttempted && !cutsceneTriggered && scene==SonicScene::CharacterSelect) {
                checkpointAttempted=true;
                std::string error;
                checkpointReady=nds_savestate_save_core(cutsceneCheckpoint,cutsceneIdentity,&error);
                checkpointFrame=i;
                fprintf(stderr,"[session] checkpoint %s frame %u%s%s\n",checkpointReady?"ready":"failed",i,checkpointReady?"":": ",error.c_str());
            }
            if(cutsceneSession && !sessionReported && cutsceneAudit.readyFor(cutsceneId)) {
                sessionReported=true;
                fprintf(stderr,"[session] READY scene %u page %u frame %u\n",cutsceneId,cutsceneAudit.currentPage(),i);
            }
            if(cutsceneSelftest && !cutsceneSession && cutsceneAudit.readyFor(cutsceneId) && cutsceneAudit.currentPage()==cutscenePage) {
                fprintf(stderr,"[cutscene] PASS ready scene %u page %u frame %u\n",cutsceneId,cutsceneAudit.currentPage(),i);
                if(auto f=fopen("cutscene-frame.raw","wb")) { fwrite(&width,4,1,f);fwrite(&height,4,1,f);fwrite(pixels,4,width*height,f);fclose(f); }
                break;
            }
            if(cutsceneSelftest && !sessionReported && i>4000) { fprintf(stderr,"[cutscene] no ready scene\n");return 13; }
        }
        if(!menu && !expanded) {
            view->extendLoading(pixels,cardWidth);
            if(view->wideMenuWidth()) {
                width=view->wideMenuWidth();
                pixels=view->wideMenu();
            }
        }
        int exitTick=-1;
        int option=options.ready && scene==SonicScene::Options && lcd==1 ? displayOption(false,&exitTick):0;
        leaving=exitPage.draw(exitTick,options.visible?options.columns:0,options.height,
            [&](uint32_t* dst,int n){std::copy_n(options.canvas.data(),n,dst);});
        if(options.draw(option,w,h,lcdMode,framing,zoom,bossZoom)) {
            menu=true;
            pixels=options.canvas.data(); width=options.columns; height=options.height;
        }
        if(leaving) {
            menu=true;
            pixels=exitPage.frame.data(); width=exitPage.width; height=exitPage.height;
        }
        if(scene==SonicScene::SpecialStageIntro && menu && !leaving && !options.visible) {
            const bool usePad=menuProbe||specialHasGamepad;
            const auto names=inputMapping.badgeNames(!usePad,specialPlaystation);
            std::wstring confirm=names[0];
            if(usePad&&specialPlaystation) {
                switch(inputMapping.pad[0]) {
                    case 0:confirm=L"\u00d7";break;
                    case 1:confirm=L"\u25cb";break;
                    case 10:confirm=L"\u25a1";break;
                    case 11:confirm=L"\u25b3";break;
                }
            }
            pixels=specialIntroLabels.draw(pixels,width,height,options.activeLanguage,confirm,specialPadEnabled,nds_gpu2d_menu_foreground());
        } else specialIntroLabels.reset();
        if(menuProbe && (headlessMenu ? (i%60==0) : i>=1000 && (captureStage || i%10==0 || (captureSelection && scene==SonicScene::CharacterSelect)))) {
            fprintf(stderr,"option frame=%u scene=%d native=%d selected=%d row=%d client=%dx%d api=%d\n",
                i,int(scene),option,options.selected,options.cursor,w,h,options.backend);
            fprintf(stderr,"display frame=%u mode=%d caption=%d sync=%d triple=%d\n",i,options.mode,
                    int((GetWindowLongPtr(window,GWL_STYLE)&WS_CAPTION)!=0),int(options.vsync),int(options.triple));
            auto file=fopen(("option-"+std::to_string(i)+".raw").c_str(),"wb");
            if(file) {
                fwrite(&width,4,1,file); fwrite(&height,4,1,file);
                fwrite(pixels,4,width*height,file); fclose(file);
                if(probeSpecial && i%30==0) {
                    auto pair=fopen(("special-"+std::to_string(i)+".raw").c_str(),"wb");
                    if(!pair) return 1;
                    for(int screen=0;screen<2;screen++)
                        fwrite(nds_gpu2d_framebuffer(screen),4,256*192,pair);
                    fclose(pair);
                }
            }
        }
        if(menuProbe && i+1==script.size()) break;
        // The card is on the same DS pixel grid as the world it reveals.
        menu=menu && !ready;
        if(interactiveMouse) {
            const bool specialTouch=!options.visible && !leaving &&
                (scene==SonicScene::SpecialStageIntro ||
                 (scene==SonicScene::SpecialStagePlay && !stage_pause_active()));
            specialMouse.setView(specialTouch,scene==SonicScene::SpecialStageIntro,width,height,w,h,menu);
            if(!specialTouch) specialPointer=0;
        }
        if(interactiveMouse && specialPadEnabled && scene==SonicScene::SpecialStagePlay &&
           !options.visible && !leaving && !stage_pause_active() && !specialMouse.holding() && !specialPad.pointerActive()) {
            const auto special=desktop::specialView(sonic_arm9_word);
            if(special.trick.active)
                pixels=desktop::trickBadge(pixels,width,height,special.trick,specialBadge,!specialHasGamepad,inputMapping.badgeNames(!specialHasGamepad,specialPlaystation));
        }
        if(retryEnabled&&!options.visible&&!leaving) {
            const auto specialScene=view->guestScene();
            retry.observe(specialScene,sonic_arm9_word);
            if(retry.shouldOffer(specialScene,sonic_arm9_word) && pixels && width>=256 && height>=192) {
                retry.open(pixels,width,height);
                cancelSpecialContact();specialPad.reset();specialIntro.reset();
                if(useHQ)rush_hd_ost_set_context(false);
                audio.pause();fallback.reset();
                pixels=retry.render(options.activeLanguage,options.font);
                menu=true;
            }
        }
        if(headlessSweep && !entered && i%120==0 && (scene==SonicScene::ZoneMap || scene==SonicScene::ZoneDialog || scene==SonicScene::ZoneActSelect)) {
            auto path="map-qa-"+std::to_string(i)+".raw";
            if(auto f=fopen(path.c_str(),"wb")){fwrite(&width,4,1,f);fwrite(&height,4,1,f);fwrite(pixels,4,width*height,f);fclose(f);}
        }
        if(headlessSweep && entered) {
            static unsigned priorTick=~0u,priorAction=~0u;
            static bool priorExpanded=false;
            const auto player=sonic_arm9_word(0x0236ac60);
            if(player>=0x02000000 && player<0x023ff000) {
                const auto action=sonic_arm9_word(player+0x68);
                if((replayTick%60==0 && replayTick!=priorTick) ||
                   action!=priorAction || expanded!=priorExpanded) {
                    const auto* native=nds_gpu2d_framebuffer(lcd==1);
                    const bool exact=width==256 && height==192 && lcd>=0 &&
                        pixels && native && !std::memcmp(pixels,native,256*192*sizeof(uint32_t));
                    fprintf(stderr,"[glider-qa] tick=%u x=%d y=%d action=%08x screen=%d expanded=%d native_match=%d %dx%d\n",
                            replayTick,int32_t(sonic_arm9_word(player+16))>>8,
                            int32_t(sonic_arm9_word(player+20))>>8,action,lcd,
                            int(expanded),int(exact),width,height);
                    auto path="glider-"+std::to_string(i)+".raw";
                    if(auto f=fopen(path.c_str(),"wb")) {
                        fwrite(&width,4,1,f);fwrite(&height,4,1,f);
                        fwrite(pixels,4,width*height,f);fclose(f);
                    }
                    path="glider-native-"+std::to_string(i)+".raw";
                    if(auto f=fopen(path.c_str(),"wb")) {
                        int nw=256,nh=192;
                        fwrite(&nw,4,1,f);fwrite(&nh,4,1,f);
                        fwrite(native,4,nw*nh,f);fclose(f);
                    }
                    priorTick=replayTick;priorAction=action;priorExpanded=expanded;
                }
            }
        }
        auto perfBeforePresent=perfLog?Clock::now():Clock::time_point{};
        bool probe=!paced && expanded && replayTick==120;
        if(modern && !modern->draw(pixels,width,height,w,h,menu,lcdMode,probe)) {
            fprintf(stderr,"GPU draw failed: %s\\n",SDL_GetError());
            return 5;
        }
        if(captureResults && finished && !resultsStart && scene==SonicScene::Results) resultsStart=i;
        int introFrame=captureIntro && i>=1200 && i<=1610 ? i : 0;
        if(resultsStart && ((i-resultsStart>=60 && i-resultsStart<=160) || (i-resultsStart)%20==0)) introFrame=i;
        if(introFrame) fprintf(stderr,"intro %u %d %d %d %d %u\n",i,int(scene),width,height,int(menu),replayTick);
        if(screen && !screen->draw(pixels,width,height,w,h,menu,lcdMode,probe,introFrame)) {
            fprintf(stderr,"D3D11 failed, using GDI\n");
            screen.reset();
        }
        if(!cutsceneSelftest && !headlessSweep && !modern && !screen) present(pixels,width,height,w,h);
        if(perfLog) {
            const auto t=Clock::now();
            auto ms=[](auto a, auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
            perfEmu+=ms(perfStart,perfAfterEmu);
            perfCompose+=ms(perfAfterEmu,perfBeforePresent);
            perfPresent+=ms(perfBeforePresent,t);
            NdsGpu3dProfile gpu3d{};
            nds_gpu3d_profile(&gpu3d);
            const double gpuWait=double(gpu3d.compute_readback_ns-perfGpuLast)/1e6;
            perfGpuLast=gpu3d.compute_readback_ns;
            perfGpu+=gpuWait;perfGpuMax=std::max(perfGpuMax,gpuWait);
            const double work=ms(perfStart,t);
            perfWork+=work;perfMax=std::max(perfMax,work);
            ++perfCount;perfOverBudget+=work>16.74;
            if(perfCount==120){
                fprintf(stderr,"[perf] frame=%u scene=%d frames=%u emulation_ms=%.3f audio_composition_ms=%.3f present_ms=%.3f work_ms=%.3f max_ms=%.3f over16_74=%u gpu_wait_ms=%.3f gpu_wait_max_ms=%.3f\n",i,int(scene),perfCount,perfEmu/perfCount,perfCompose/perfCount,perfPresent/perfCount,perfWork/perfCount,perfMax,perfOverBudget,perfGpu/perfCount,perfGpuMax);
                perfEmu=perfCompose=perfPresent=perfWork=perfMax=perfGpu=perfGpuMax=0;perfCount=perfOverBudget=0;
            }
        }
        if(captureIntro && i==1610) break;
        if(i%120==0) fprintf(stderr,"desktop frame=%u scene=%d viewport=%dx%d\n",i,int(scene),size.width,size.height);
        if(!replay.empty()) {
            if(sweepEnd) {
                if(entered && replayTick>=sweepEnd) break;
                if(i>4000) return 3;
                ++i;
                continue;
            }
            if(!paced && (i==990 || i==1120 || (world && (replayTick==120 || replayTick==900)))) {
                std::string path=std::to_string(world?replayTick:i)+".raw";
                if(auto f=fopen(path.c_str(),"wb")) {
                    fwrite(&width,4,1,f);
                    fwrite(&height,4,1,f);
                    fwrite(pixels,4,width*height,f);
                    fclose(f);
                }
            }
            if(measuring && !finished) {
                auto submitted=Clock::now();
                intervals.push_back(std::chrono::duration<double,std::milli>(submitted-lastSubmit).count());
                lastSubmit=submitted;
            }
            if(paced && entered && !measuring) {
                audio.report("startup");
                measuring=true;
                lastSubmit=metrics=Clock::now();
            }
            if(!finished && entered && sonic_arm9_word(0x022c4580)==replay.size()+3) {
                auto player=sonic_arm9_word(0x0236ac60);
                fprintf(stderr,"finish clock=%u rings=%u\n",sonic_arm9_word(0x022c4580),sonic_arm9_word(player+0x3ae)&65535);
                finished=true;
                if(nds_compute_host_active()) {
                    NdsGpu3dProfile gpu{};
                    nds_gpu3d_profile(&gpu);
                    fprintf(stderr,"compute readbacks=%llu failed=%d\n",
                        (unsigned long long)gpu.compute_readback_calls,int(nds_gpu3d_compute_runtime_failed()));
                }
                if(paced) {
                    audio.report("stage");
                    if(intervals.empty()) return 6;
                    std::sort(intervals.begin(),intervals.end());
                    fprintf(stderr,"submit p99_ms=%.3f max_ms=%.3f over25=%zu\n",
                        intervals[intervals.size()*99/100],intervals.back(),
                        size_t(intervals.end()-std::upper_bound(intervals.begin(),intervals.end(),25.0)));
                    double sec=std::chrono::duration<double>(Clock::now()-metrics).count();
                    fprintf(stderr,"pacing fps=%.3f frames=%u late=%u\n",samples/sec,samples,late);
                }
            }
            if(finished && scene==SonicScene::Results && (!resultsStart || i==resultsStart)) {
                fprintf(stderr,"results frame=%u\n",i);
                if(!captureResults) break;
            }
            if(resultsStart && i-resultsStart>=1100) break;
            if(i>10000) return 3;
            if(!paced) { ++i; continue; }
        }
        if(measuring && !finished) {
            ++samples;
            late+=Clock::now()>deadline+std::chrono::milliseconds(17);
        }
        ++i;
        if(menuProbe || cutsceneSelftest || (cutsceneSession && !sessionReported)) continue;
        deadline+=std::chrono::nanoseconds(16666667);
        if(Clock::now()>deadline+std::chrono::milliseconds(50)) deadline=Clock::now();
        // Arm a relative high-resolution timer against the absolute guest clock.
        // Avoid the scheduler quantum lost by yielding just before a deadline.
        auto wake=deadline-std::chrono::microseconds(350);
        LARGE_INTEGER due{};
        due.QuadPart=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-wake).count()/100;
        if(due.QuadPart<0) {
            if(timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(timer,INFINITE);
            else std::this_thread::sleep_until(wake);
        }
        while(Clock::now()<deadline) YieldProcessor();
    }
    if(timer) CloseHandle(timer);
    timeEndPeriod(1);
    modern.reset();
    DestroyWindow(window);
    return 0;
}

int main(int argc,char** argv) {
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(argc>=3 && std::string(argv[1])=="--gpu") {
        std::string value=argv[2];
        if(value=="d3d12") value="direct3d12";
        if(value!="d3d11" && value!="direct3d12" && value!="vulkan") return 1;
        _putenv_s("RUSH_GPU",value.c_str());
        argv+=2;
        argc-=2;
    }
    if(argc==3 && (!strcmp(argv[1],"--cutscene") || !strcmp(argv[1],"--cutscene-test") || !strcmp(argv[1],"--cutscene-session") || !strcmp(argv[1],"--cutscene-session-test"))) {
        char* end=nullptr; const unsigned long n=strtoul(argv[2],&end,10);
        if(!end || *end || !((n>=1&&n<=16)||(n>=21&&n<=29)||(n>=40&&n<=47)||(n>=51&&n<=57))) return 14;
        cutsceneId=static_cast<unsigned>(n); cutsceneAudit.single(cutsceneId);
        cutsceneSession=!strcmp(argv[1],"--cutscene-session") || !strcmp(argv[1],"--cutscene-session-test");
        cutsceneSelftest=!strcmp(argv[1],"--cutscene-test") || !strcmp(argv[1],"--cutscene-session-test");
        if(cutsceneSelftest) {
            if(const char* requested=getenv("RUSH_CUTSCENE_PAGE")) {
                char* last=nullptr;const auto value=strtoul(requested,&last,10);
                if(!last || *last || value>254) return 14;
                cutscenePage=static_cast<unsigned>(value);
            }
        }
        // QA never reads or writes the normal cartridge save.
        argc=1;
    }
    const int selectedLanguage=desktop::LanguageSetting::read();
    const bool portuguese=selectedLanguage==desktop::LanguageSetting::total-1;
    _putenv_s("RUSH_GAME_LANGUAGE",portuguese?"en":desktop::LanguageSetting::codes[selectedLanguage]);
    // The local bank is supplied by the owner. No overlay in original languages.
    _putenv_s("RUSH_PTBR_ARCHIVE",portuguese?"talk_m_eng.ptbr.bb":"");
    _putenv_s("RUSH_VOICE_JP",desktop::VoiceSetting::read()?"1":"0");
    paced=getenv("RUSH_PACED")!=nullptr;
    freopen("desktop.log","w",stderr);
    setvbuf(stderr,nullptr,_IONBF,0);
    for(auto key:{"NDS_HOSTPROF","NDS_PROFILE_EMU","NDS_PROFILE_EMU_BUS","NDS_PROFILE_DISPATCH"})
        _putenv_s(key,"off");
    _putenv_s("NDS_GPU2D_THREADED","0");
    if(argc==5 && std::string(argv[2])=="--check-assemblies") {
        const std::string stage=argv[4];
        if(stage.size()==3 && stage[0]=='z' && stage[1]>='1' && stage[1]<='7' && (stage[2]=='1' || stage[2]=='2'))
            probeZone=(stage[1]-'1') | ((stage[2]-'1')<<8);
        else return 4;
        auto f=fopen("probe.once","r");
        if(!f) return 4;
        Probe p;
        while(fscanf(f,"%u%u%u",&p.tick,&p.x,&p.y)==3) {
            if(p.x>65535 || p.y>65535 || p.tick>4000 || probes.size()>4000) return 4;
            probes.push_back(p);
        }
        fclose(f);
        f=fopen("sweep.once","r");
        if(!f || fscanf(f,"%u",&sweepEnd)!=1 || !sweepEnd || sweepEnd>2000) return 4;
        fclose(f);
        paced=false;
    }
    if(sweepEnd || (argc==4 && std::string(argv[2])=="--check-leaf")) {
        std::string aspect(argv[3]);
        if(aspect=="4:3") { clientWidth=768; clientHeight=576; }
        else if(aspect=="16:9") { clientWidth=1024; clientHeight=576; }
        else if(aspect!="16:10") return 4;
        auto f=fopen(sweepEnd?"scenario.once":"leaf.inputs","rb");
        if(!f) return 4;
        replay.resize(sweepEnd?4096:6915);
        auto count=fread(replay.data(),1,replay.size()*2,f);
        bool valid=count && !(count&1) && (sweepEnd || count==replay.size()*2) &&
                   fgetc(f)==EOF && !ferror(f);
        replay.resize(count/2);
        fclose(f);
        if(!valid) return 4;
    }
    if(argc==2 && !strcmp(argv[1],"--soundtrack-device-test")) {
        SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
        const HRESULT co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);bool nativeOkay=false,hqOkay=false;
        {desktop::Audio native(32824);nativeOkay=native.available;}
        {desktop::Audio hq(44100);hqOkay=hq.available;}
        if(SUCCEEDED(co))CoUninitialize();
        fprintf(stderr,"[soundtrack-device] native=%d hq=%d (silent endpoint-open test)\n",nativeOkay,hqOkay);
        return nativeOkay&&hqOkay?0:45;
    }
    if(argc==2 && !strcmp(argv[1],"--soundtrack-menu-test")) {
        SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
        desktop::Options opt;if(!opt.assets()||opt.soundtrackBars.size()!=4u*opt.barSize)return 46;
        opt.visible=opt.selected=true;opt.cursor=desktop::Options::Soundtrack;int delta=0;
        opt.input(16,delta);if(delta!=1)return 47;delta=0;opt.input(0,delta);opt.input(1,delta);
        if(!opt.soundtrackApply||delta)return 48;
        bool available=rush_hd_ost_available();
        bool expected=getenv("RUSH_HD_PACK_EXPECTED")!=nullptr;if(available!=expected)return 49;
        if(!desktop::SoundtrackSetting::write(expected)||desktop::SoundtrackSetting::read()!=expected)return 50;
        if(!desktop::SoundtrackSetting::write(false)||desktop::SoundtrackSetting::read())return 51;
        fprintf(stderr,"[soundtrack-menu] PASS available=%d\n",available);return 0;
    }
    const bool languageSmoke=argc==2 && !strcmp(argv[1],"--language-smoke");
    const bool languageMenuTest=argc==2 && !strcmp(argv[1],"--language-menu-test");
    if(languageMenuTest) {
        desktop::Options opt;
        if(!opt.assets()) return 15;
        if(getenv("RUSH_MENU_DUMP")) {
            auto dump=[](const char* name,const std::vector<uint32_t>& data){
                auto f=fopen(name,"wb");if(!f)return false;
                bool ok=fwrite(data.data(),4,data.size(),f)==data.size();return fclose(f)==0&&ok;
            };
            if(!dump("qa-android-bars.raw",opt.android)||!dump("qa-desktop-bars.raw",opt.desktop)||!dump("qa-language-bars.raw",opt.languageBars))return 19;
            auto f=fopen("qa-tags.raw","wb");if(!f)return 20;
            for(auto& item:opt.tagMasks){
                const uint32_t len=(uint32_t)item.first.size(),w=(uint32_t)item.second.w,h=(uint32_t)item.second.h;
                fwrite(&len,4,1,f);fwrite(item.first.data(),1,len,f);fwrite(&w,4,1,f);fwrite(&h,4,1,f);
                fwrite(item.second.p.data(),1,item.second.p.size(),f);
            }
            fclose(f);
        }
        opt.visible=true;opt.selected=true;opt.cursor=desktop::Options::Language;
        for(int i=0;i<desktop::LanguageSetting::total;i++) {
            int delta=0; opt.input(16,delta); opt.input(0,delta);
            if(delta!=1) return 16;
            opt.language=(opt.language+delta)%desktop::LanguageSetting::total;
            if(!desktop::LanguageSetting::write(opt.language)||desktop::LanguageSetting::read()!=opt.language) return 17;
        }
        int delta=0;opt.input(1,delta);if(!opt.languageApply||delta) return 18;
        fprintf(stderr,"[language] menu input and persistence test PASS\n");return 0;
    }
    // Runtime control mode is chosen once per process. Native touch-only
    // mode retains the original SSD deadlines; controller mode permits +30%.
    _putenv_s("RUSH_QTE_ASSIST",specialPadEnabled?"1":"");
    android_set_viewport_art(true);
    std::vector<std::string> args={"rush","--interactive","--rom",argc>1?argv[1]:"game.nds",
        "--freebios","--generated-firmware","--boot","direct","--config","game.toml",
        "--save-path",sweepEnd?"qa.sav":"rush.sav","--runtime-settings-path","settings.toml","--savestate-dir","states",
        "--no-coverage-manifest","--network","off","--diagnostics","off"};
    if(languageSmoke) {
        _putenv_s("NDS_3D_RENDERER","soft");
        args={"rush","bios","3000000","--rom","game.nds","--freebios","--generated-firmware","--boot","direct","--config","game.toml","--no-save","--runtime-settings-path","settings.toml","--no-coverage-manifest","--network","off","--diagnostics","off"};
    }
    if(cutsceneId) {
        for(auto& arg:args) if(arg=="rush.sav")arg="cutscene-qa.sav";
        // This session uses only the isolated cutscene-qa.sav.
    }
    std::vector<char*> params;
    for(auto& arg:args) params.push_back(arg.data());
    params.push_back(nullptr);
    int rc=nds_runner_main(int(args.size()),params.data());
    if(!rc && restartLanguage) {
        wchar_t executable[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,executable,32768);
        if(!n || n>=32768) return 1;
        STARTUPINFOW si{}; si.cb=sizeof(si); PROCESS_INFORMATION pi{};
        if(!CreateProcessW(executable,nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) {
            MessageBoxW(nullptr,desktop::locale_dialog(selectedLanguage,true),desktop::locale_text(selectedLanguage,7),MB_OK|MB_ICONINFORMATION);
            return 1;
        }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    return rc;
}
