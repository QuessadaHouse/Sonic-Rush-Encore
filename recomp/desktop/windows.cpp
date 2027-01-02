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
#include "gpu2d.h"
#include "tier3.h"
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
#include "../hires3d.hpp"
#include "superforms_poc.hpp"
#include "superforms_access.hpp"
#include "manual_super_qa.hpp"
#include "boot_guard.hpp"
#include "superforms_visual.hpp"
#include "superforms_transition.hpp"
#include "superforms_moves.hpp"
#include "qol_native_moves.hpp"
extern "C" unsigned rush_super_boss_prepare_trial(unsigned,unsigned,unsigned,unsigned,unsigned);
extern "C" void rush_super_boss_publish_trial(unsigned,unsigned,unsigned,unsigned,unsigned);
static encore_super_poc::Moves g_super_moves_qa;
static encore_qol_native::Moves g_qol_moves_qa;
static encore_super_poc::Visual g_super_visual_qa;
static encore_super_poc::TransformVisual g_super_transition_qa;
bool android_super_fx_anchor(const uint32_t*,uint32_t,unsigned,int&,int&,uint32_t&,uint32_t&,uint32_t&);
bool android_qol_stomp_fx_anchor(const uint32_t*,uint32_t,unsigned,int,int,int&,int&,int32_t&,int32_t&,uint32_t&,uint32_t&,const uint8_t*&);
// Call only after the native body render hook has selected the genuine
// transformed model/cache (never on a speculative activation or spin draw).
void rush_super_mark_draw_qa(uint32_t actor){
    if(!g_super_transition_qa.awaiting()||actor!=g_super_transition_qa.owner())return;
    const uint32_t stage=sonic_arm9_word(0x022c457cu)&0xffffu;
    const uint32_t tick=sonic_arm9_word(0x022c4580u);
    if(stage!=g_super_transition_qa.zone()||tick<g_super_transition_qa.request()||
       actor!=sonic_arm9_word(0x0236ac60u))return;
    margins::submittedSuperDraw={actor,stage,g_super_transition_qa.token(),tick};
}
void rush_super_texture_overlay_qa(bool pal, uint8_t* dst){g_super_visual_qa.overlay(pal,dst);}
bool android_boss_super_fx_anchor(int,unsigned,uint32_t,unsigned,uint32_t,int&,int&,uint32_t&);
const uint32_t* rush_boss_super_fx_qa(const uint32_t* src,int lcd,unsigned width){
    auto& fx=g_super_transition_qa;
    const unsigned stage=fx.zone();
    if(!fx.active()||(stage>>8)!=2u||(stage&255u)>=8u||!(0xfbu&(1u<<(stage&255u)))||
       !g_super_visual_qa.ownsStageActor(fx.owner())||stage_pause_active()||sonic_current_scene()!=SonicScene::BossBattle)return src;
    int x=0,y=0;uint32_t clock=0;
    if(!android_boss_super_fx_anchor(lcd,width,fx.owner(),stage,fx.token(),x,y,clock))return src;
    if(std::getenv("RUSH_SUPER_TRANSITION_TRACE"))std::fprintf(stderr,"[SUPER_BOSS_FX] stage=%04x token=%u clock=%u center=%d,%d width=%u\n",stage,fx.token(),clock,x,y,width);
    return fx.draw(src,int(width),192,x,y+10,clock,fx.token(),clock);
}
extern "C" bool rush_qol_moves_pending(){return g_qol_moves_qa.dispatchPending();}
// Private native power hook. Generated banks check the mode before calling;
// zero is the normal no-overhead branch, without per-contact getenv or RAM reads.
extern "C" {
unsigned rush_super_power_hook_mode=[](){
    auto exact=[](const char* key){const char* e=std::getenv(key);return e&&e[0]=='1'&&!e[1];};
    return unsigned(exact("RUSH_SUPER_QA_CONTACT_TRACE"))|(unsigned(exact("RUSH_SUPER_QA_CONTACT"))<<1u);
}();
void rush_super_power_contact_qa(unsigned pc,unsigned* regs){
    g_super_moves_qa.powerContact(pc,regs,rush_super_power_hook_mode);
}
}

extern "C" unsigned rush_super_dispatch_qa(unsigned pc,unsigned* regs){
    const unsigned nativeSuper=g_super_moves_qa.dispatch(pc,regs);
    return nativeSuper?nativeSuper:g_qol_moves_qa.dispatch(pc,regs);
}
static uint32_t g_super_pending_reveal_actor=0;
extern "C" void rush_super_begin_draw_qa(unsigned* regs){
    const uint32_t base=regs?regs[1]:0;
    const uint32_t bossSerial=g_super_transition_qa.active()&&(g_super_transition_qa.zone()>>8)==2u&&base==g_super_transition_qa.owner()+0x1c4u ? g_super_transition_qa.token() : 0u;
    if(g_super_visual_qa.draw(regs,bossSerial)&&g_super_transition_qa.awaiting())
        g_super_pending_reveal_actor=base-0x1c4u;
}
extern "C" void rush_super_finish_draw_qa(unsigned* regs){
    // Only a completed, matching immutable Super draw may arm the visible
    // tag. A slice yield between the draw start and its finish is not enough.
    const bool mark=g_super_pending_reveal_actor&&regs&&regs[4]==0x0e00f000u&&g_super_visual_qa.drawPending();
    g_super_visual_qa.finishDraw(regs);
    if(mark&&!g_super_visual_qa.drawPending()){
        const uint32_t actor=g_super_pending_reveal_actor;
        g_super_pending_reveal_actor=0;
        rush_super_mark_draw_qa(actor);
    }
}
#include "rush_jp_voice.hpp"
#include "mouse.hpp"
#include "special_pad_v3.hpp"
#include "special_trick_badge.hpp"
#include "special_intro_labels.hpp"
#include "special_retry.hpp"
#include "restart_pause.hpp"
static encore_restart::Act g_restart_act;
extern "C" unsigned rush_restart_pause_accept(const unsigned* regs){return g_restart_act.accept(regs);}
extern "C" unsigned rush_restart_pause_row(const unsigned* regs,unsigned value){return g_restart_act.row(regs,value);}
extern "C" unsigned rush_restart_pause_callback(const unsigned* regs,unsigned value){return g_restart_act.callback(regs,value);}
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
static bool probePinned=false; // bench: a regular act with a fixed seed
extern "C" void android_story_entry(uint32_t* regs) {
    if(probeZone<0 || regs[12]!=0x0203051c || regs[0] || regs[1]!=0x0204d834) return;
    if(sweepEnd || probePinned) bus_device_write32(9,0x0208fe70,12345);
    bus_device_write16(9,0x022c457c,(probeSpecial || sweepEnd || probePinned?0:0x200)|probeZone);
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

#include "bench.hpp"
#include "low_spec.hpp"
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
static bool requestDetector=false;
static bool managedLauncher(){const char* p=getenv("RUSH_LAUNCHER_MANAGED");return p&&p[0]=='1'&&!p[1];}
desktop::ControlMapping inputMapping;
bool controlsRequested=false,controlsWaitRelease=false;
constexpr UINT controlsMenuId=0x1200;
HWND window;
desktop::SpecialMouse specialMouse;
desktop::RetryMouse retryMouse;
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
// Window messages normally carry the stylus. If a press never arrives as one
// (an overlay, a driver or a toolkit took it), read the button itself. Two
// frames of delay leave the message path, when it works, the only owner.
void pollSpecialButton(HWND h,bool live) {
    static bool armed=false,owned=false,told=false; static int missed=0;
    const bool down=(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON)&0x8000)!=0;
    POINT pt{};
    const bool inside=GetForegroundWindow()==h && GetCursorPos(&pt) && WindowFromPoint(pt)==h && ScreenToClient(h,&pt);
    if(!live || !down || specialPointer) {
        if(owned && specialMouse.holding() && !specialPointer) {
            if(inside) specialMouse.onMove(pt.x,pt.y);
            specialMouse.onUp(pt.x,pt.y);
        }
        owned=false; missed=0; armed=live && !down;
        return;
    }
    if(owned) { if(GetCursorPos(&pt) && ScreenToClient(h,&pt)) specialMouse.onMove(pt.x,pt.y); return; }
    if(specialMouse.holding()) { missed=0; return; }
    if(!inside) { armed=false; return; }
    if(armed && ++missed>=2 && specialMouse.onDown(pt.x,pt.y)) {
        owned=true;
        if(!told) { told=true; fprintf(stderr,"[special-mouse] press read directly, no window message arrived\n"); }
    }
}
std::vector<uint16_t> replay;
int clientWidth=1280, clientHeight=800;
unsigned replayTick=0;
static bool restartableScene(SonicScene s) { return s==SonicScene::Gameplay || s==SonicScene::BossBattle; }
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
        if(retryMouse.active()) {
            RECT r{};GetClientRect(h,&r);
            if(msg==WM_LBUTTONDOWN) {
                if(retryMouse.down(x,y,r.right,r.bottom))SetCapture(h);
            } else if(msg==WM_LBUTTONUP) {
                if(retryMouse.up(x,y,r.right,r.bottom)&&GetCapture()==h)ReleaseCapture();
            }
            return 0; // Never forward modal clicks to the native stylus.
        }
        if(msg==WM_LBUTTONDOWN) {
            resizePointer();
            if(specialMouse.onDown(x,y)) SetCapture(h);
        } else if(msg==WM_MOUSEMOVE) {
            specialMouse.onMove(x,y);
        } else if(specialMouse.onUp(x,y) && GetCapture()==h) ReleaseCapture();
        return 0;
    }
    // Taking a capture this window already holds reports the window to itself.
    // That is not a loss: the press that asked for it must stay alive.
    if(msg==WM_CAPTURECHANGED && reinterpret_cast<HWND>(data)==h) return 0;
    if(msg==WM_CAPTURECHANGED || msg==WM_KILLFOCUS || msg==WM_CANCELMODE ||
       (msg==WM_ACTIVATEAPP && !key)) {
        if(msg!=WM_CAPTURECHANGED || retryMouse.holding())retryMouse.cancel();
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

void present(const uint32_t* image,int cols,int rows,int w,int h,int density=1) {
    BITMAPINFO info{};
    auto& header=info.bmiHeader;
    header.biSize=sizeof(header);
    header.biWidth=cols*density;
    header.biHeight=-rows*density;
    header.biPlanes=1;
    header.biBitCount=32;
    desktop::Layout layout(cols,rows,w,h,false);
    int width=layout.cw,height=layout.ch,x=layout.x(),y=layout.y();
    HDC dc=GetDC(window);
    SetStretchBltMode(dc,COLORONCOLOR);
    StretchDIBits(dc,x,y,width,height,0,0,cols*density,rows*density,image,&info,DIB_RGB_COLORS,SRCCOPY);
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
    options.detectAvailable=managedLauncher();
    inputMapping.read();
    OptionsExit exitPage;
    bool menuProbe=replay.empty() && getenv("RUSH_OPTIONS_TEST")!=nullptr;
    const bool headlessMenu=menuProbe && getenv("RUSH_MENU_HEADLESS");
    // Private fixture capture is independent of whether FX is ON. A bounded
    // explicit frame interval (start:end, inclusive, maximum 64 frames)
    // enables exact per-frame OFF/ON image comparison without dumping every
    // frame of a long replay or adding disk activity to real play.
    unsigned stompCaptureFirst=1,stompCaptureLast=0;
    if(headlessMenu){
        const char* c=getenv("RUSH_QOL_QA_STOMP_FX_CAPTURE");
        if(c){
            auto number=[](const char*& text,unsigned& n){
                n=0;const char* start=text;
                while(*text>='0'&&*text<='9'){
                    const unsigned d=unsigned(*text-'0');
                    if(n>(120000u-d)/10u)return false;
                    n=n*10u+d;++text;
                }
                return text!=start;
            };
            unsigned first=0,last=0;
            if(number(c,first)&&*c==':'){
                ++c;
                if(number(c,last)&&!*c&&last>=first&&last-first<64u){
                    stompCaptureFirst=first;stompCaptureLast=last;
                }
            }
        }
    }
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
        const size_t limit = getenv("RUSH_EXTRA_TRACE") ? 30000u : 3000u; while(fread(&key,2,1,f)==1 && script.size()<limit) script.push_back(key);
        fclose(f);
        if(script.empty()) return 1;
    }
    if(replay.empty()) {
        options.load(lcdMode,framing,zoom,bossZoom);
        clientWidth=options.modes[options.resolution][0];
        clientHeight=options.modes[options.resolution][1];
    }
    if(!options.assets()) fprintf(stderr,"Desktop settings artwork missing\n");
    desktop::BootGuard bootGuard;
    if(replay.empty() && !menuProbe && !bench::on && !cutsceneSelftest && !cutsceneSession && !headlessSweep) {
        if(bootGuard.failedLast()) {
            fprintf(stderr,"[boot-guard] previous start did not reach a steady picture\n");
            if(MessageBoxW(nullptr,desktop::safe_graphics_dialog(options.activeLanguage),L"Sonic Rush Encore",MB_YESNO|MB_ICONWARNING|MB_SETFOREGROUND)==IDYES) {
                options.backend=0; options.triple=false; options.mode=desktop::Options::Windowed;
                options.software3D=options.activeSoftware3D=true; options.resolution3D=1;
                options.save(lcdMode,framing,zoom,bossZoom);
                const bool kept=desktop::Renderer3DSetting::write(true) && desktop::Resolution3DSetting::write(1);
                fprintf(stderr,"[boot-guard] safe graphics accepted, saved=%d\n",int(kept));
            } else fprintf(stderr,"[boot-guard] kept the current settings\n");
        }
        bootGuard.arm();
    }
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
    desktop::LowSpec lowSpec;
    options.activeLowSpec=options.lowSpecPreference=lowSpec.enabled();
    // One line-drawing thread beats three where there are few cores to share.
    const unsigned lineWorkers=lowSpec.enabled()?1:3;
    nds_gpu2d_set_threaded(false,lineWorkers);
    const bool perfLog=getenv("RUSH_PERF_LOG")!=nullptr;
    double perfEmu=0,perfCompose=0,perfPresent=0,perfWork=0,perfMax=0;
    // The 3D readback blocks inside the emulation window. Report it apart, so
    // a slow GPU is not mistaken for a slow CPU.
    uint64_t perfGpuLast=0;double perfGpu=0,perfGpuMax=0;
    unsigned perfCount=0,perfOverBudget=0;
    bool ordered=false;
    auto view=std::make_unique<SingleScreen>();
    std::vector<uint32_t> pauseFrame;
    std::vector<uint32_t> stompFxFrame; // reused copy only during witnessed optional effect
    // Hardware keeps the automatic policy, including its fallback when the
    // driver has no OpenGL 4.3. NDS_3D_RENDERER still overrides either choice.
    if(!getenv("NDS_3D_RENDERER")) nds_gpu3d_set_renderer_preference(
        options.activeSoftware3D?NdsGpu3dRendererPolicy::Soft:NdsGpu3dRendererPolicy::Auto);
    fprintf(stderr,"[renderer3d] setting=%s\n",options.activeSoftware3D?"software":"hardware");
    if(const char* forced=getenv("RUSH_3D_SCALE")) options.resolution3D=std::clamp(atoi(forced),1,4);
    if(!options.activeSoftware3D) nds_gpu3d_set_internal_scale(uint8_t(options.resolution3D));
    fprintf(stderr,"[resolution3d] setting=%dx\n",options.resolution3D);
    encore::Hires3D hires3d;
    static const bool hiresTrace=getenv("RUSH_3D_SCALE_TRACE")!=nullptr;
    if(!nds_compute_host_start()) return 5;
    struct ComputeScope { ~ComputeScope() { nds_compute_host_stop(); } } compute;
    fprintf(stderr,"polygons=%s\n",nds_compute_host_active()?"compute":"soft");
    // Validate the user's local pack once. The ROM cue fingerprint is also checked at playback.
    options.soundtrackAvailable=rush_hd_ost_pack_present();
    const auto voiceRefs=rush_jp_voice::reference_count();
    options.voiceAvailable=voiceRefs!=0;
    options.voiceTitleReady=voiceRefs==rush_jp_voice::title_count;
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
    // A lost device or driver reset must not close the game: fall back to
    // Direct3D 11, then GDI, for this session. The saved choice is untouched.
    auto presenterLost=[&]() {
        fprintf(stderr,"[presenter] %s failed: %s; falling back\n",options.drivers[options.backend],SDL_GetError());
        const int saved=options.backend;
        if(!activate(0)) fprintf(stderr,"presenter=GDI\n");
        options.backend=saved;
    };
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
            case O::LowSpec: options.lowSpecPreference=!options.lowSpecPreference;return;
            case O::Resolution3D: {
                // Rebuilds only the renderer, so it takes effect at once.
                if(!nds_compute_host_active()) {options.warn("NEEDS HARDWARE RENDERER");return;}
                const int next=(options.resolution3D-1+delta+4)%4+1;
                audio.pause();
                const bool applied=nds_gpu3d_set_runtime_internal_scale(uint8_t(next));
                if(!applied) {options.warn("DISPLAY SETTING UNAVAILABLE");return;}
                options.resolution3D=next;
                if(!desktop::Resolution3DSetting::write(next)) options.warn("CANNOT SAVE SETTINGS");
                fprintf(stderr,"[resolution3d] %dx\n",next);
                return;
            }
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
    bool superStageSaved=false;
    bool superResultSaved=false; unsigned superResultAge=0;
    bool superResultPending=false; uint32_t superResultStage=0; bool superResultSeen=false; uint8_t superResultCharacter=0;
    const bool superGoalCleanupEnabled=getenv("RUSH_SUPER_POC")!=nullptr;
    unsigned resultsStart=0;
    auto deadline=Clock::now();
    bool checkpointReady=false,checkpointAttempted=false,sessionReported=false;
    unsigned checkpointFrame=0,pendingScene=0;
    unsigned long long lastRequest=0;
    unsigned initialRequest=0;
    if(cutsceneSession) readCutsceneRequest(lastRequest,initialRequest);
    auto nextRequestPoll=Clock::now();
    desktop::SpecialRetry retry;
    // Normal act restart verified; Special restart remains a private QA gate.
    const bool restartActScope=(interactiveMouse||headlessMenu)&&!cutsceneId&&!cutsceneSession; const char* const restartActQA=getenv("RUSH_QOL_RESTART_ACT_QA");
    const bool restartSpecialEnabled=getenv("RUSH_QOL_RESTART_SPECIAL_QA")&&(interactiveMouse||headlessMenu)&&!cutsceneId&&!cutsceneSession;
    desktop::SpecialRetry restartPrompt;
    std::vector<uint32_t> restartHint;
    int restartHintW=0,restartHintH=0,restartHintKind=0;
    unsigned restartPrior=0;
    desktop::RetryMenuSound retryMenuSound;
    const bool retryEnabled=interactiveMouse && !cutsceneId && !cutsceneSession &&
        !menuProbe && !headlessSweep && !autoMenu && replay.empty();
    if(retryEnabled) retryMenuSound.load("game.nds");
    // Local-only QA checkpoint avoids replaying the 4-minute Extra prologue.
    const NdsSavestateIdentity extraIdentity{"rush-encore-extra-qa-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
    const bool extraSave = headlessMenu && getenv("RUSH_EXTRA_TRACE") && getenv("RUSH_EXTRA_QA_SAVE");
    const bool extraLoad = getenv("RUSH_EXTRA_QA_LOAD") != nullptr;
    const bool extraLiveProbe = extraLoad && getenv("RUSH_EXTRA_LIVE_PROBE");
    bool extraLiveStrikeSaved=false; unsigned extraLiveStrikeAge=0;
    std::unique_ptr<FILE,decltype(&fclose)> extraLiveInputs(extraLiveProbe?fopen("extra-live-inputs.bin","wb"):nullptr,&fclose);
    bool extraSaved = false;
    bool extraHitPrepared=false, extraBlazeSaved=false, extraSeekDone=false, extraReadySaved=false;
    std::array<bool,5> extraSeekPhases{};
    unsigned lastFinaleScene=~0u,lastFinaleUpdate=~0u,lastFinalePhase=~0u,lastFinaleRoute=~0u;
    if(extraLoad) {
        std::string error;
        if(!nds_savestate_load_core("extra-battle.qa-state", extraIdentity, &error)) {
            fprintf(stderr,"[EXTRA_QA] load failed: %s\n",error.c_str()); return 1;
        }
        specialPad.reset(); specialIntro.reset(); nds_savestate_reset_host_history();
        view=std::make_unique<SingleScreen>(); options.visible=false;
        fprintf(stderr,"[EXTRA_QA] battle checkpoint loaded\n");
    }
    const bool superLoad=getenv("RUSH_SUPER_STAGE_LOAD")!=nullptr;
    // Only existing private, explicitly authorized Super runtime can expose
    // the option. Confirm exact local model packs, never ship copied assets.
    auto superPackValid=[](const char* name,size_t expected,uint32_t expectedCrc) {
        FILE* f=fopen(name,"rb");if(!f)return false;
        std::vector<uint8_t> bytes(expected);
        const bool valid=fread(bytes.data(),1,bytes.size(),f)==bytes.size()&&fgetc(f)==EOF&&!ferror(f);
        fclose(f);if(!valid)return false;
        uint32_t crc=0xffffffffu;
        for(uint8_t v:bytes){crc^=v;for(int n=0;n<8;++n)crc=(crc>>1)^((crc&1u)?0xedb88320u:0u);}
        return ~crc==expectedCrc;
    };
    options.qolSuperAvailable=getenv("RUSH_SUPER_POC")&&getenv("RUSH_SUPER_QA_GENERAL")&&
        getenv("RUSH_SUPER_QA_MOVES")&&superPackValid("sr_super_son.bin",114876,0x9d3650c9u)&&
        superPackValid("sr_super_blz.bin",124580,0x1718ef38u)&&
        (!getenv("RUSH_SUPER_QA_TRANSITION")||superPackValid("sr_super_transform.bin",183320,0x80c52b24u));
    // Maintain explicitly authorized deterministic test/replay fixtures.
    // Normal interactive QA play is now user-selectable and requires native Extra clear.
    const bool superQaFixture=superLoad||headlessMenu||headlessSweep||getenv("RUSH_SUPER_QA_RINGS");
    // Explicit private interactive unlock: still requires real QoL selection,
    // validated model packs and existing Super QA authorization. This must not
    // change fixture mode, ring injection, saves, or native progression.
    const char* superTestUnlockFlag=getenv("RUSH_SUPER_QA_TEST_UNLOCK");
    const bool superTestUnlock=options.qolSuperAvailable&&superTestUnlockFlag&&
        superTestUnlockFlag[0]=='1'&&superTestUnlockFlag[1]=='\0';
    const bool superResultLoad=headlessMenu&&superGoalCleanupEnabled&&getenv("RUSH_SUPER_RESULT_LOAD");
    if(superLoad) {
        std::string error;
        const NdsSavestateIdentity id{"rush-encore-super-stage-qa-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
        if(!nds_savestate_load_core("super-stage.qa-state",id,&error)){
            fprintf(stderr,"[SUPER_STAGE_QA] load failed %s\n",error.c_str());return 1;
        }
        specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();nds_savestate_reset_host_history();
        view=std::make_unique<SingleScreen>();options.visible=false;
        fprintf(stderr,"[SUPER_STAGE_QA] stock checkpoint loaded\n");
    }
    if(superResultLoad) {
        std::string error;
        const NdsSavestateIdentity id{"rush-encore-result-qa-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
        if(!nds_savestate_load_core("super-result.qa-state",id,&error)){
            fprintf(stderr,"[SUPER_RESULT_QA] load failed %s\n",error.c_str());return 1;
        }
        specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();nds_savestate_reset_host_history();
        view=std::make_unique<SingleScreen>();options.visible=false;
        fprintf(stderr,"[SUPER_RESULT_QA] stock native result checkpoint loaded\n");
    }

    bool livePicture=false; auto lastPictureScene=SonicScene::Other;
    for(unsigned i=0;!quit;) {
        const auto benchTop=Clock::now();
        const bool restartActEnabled=restartActScope&&((restartActQA&&restartActQA[0]=='1'&&restartActQA[1]==0)||(desktop::verifiedQoLFeatures.restartAct&&options.qol.active.restartAct));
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
                specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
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
        if(!w || !h || (!menuProbe && !cutsceneSelftest && replay.empty() && !bench::on && !(cutsceneSession && !sessionReported) && (IsIconic(window) || GetForegroundWindow()!=window))) {
            specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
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
        if(bench::on) {
            // Reach the stage from a cold boot with no save, then run the fixed route.
            const auto sc=view->current(); static int was=-1; static unsigned since=0;
            if(int(sc)!=was) { was=int(sc); since=0; } else ++since;
            if(!bench::running) {
                keys=0; ++bench::boot;
                if(i%30==0) {
                    if(sc==SonicScene::MainMenu || sc==SonicScene::CharacterSelect || sc==SonicScene::ZoneMap || sc==SonicScene::ZoneDialog || sc==SonicScene::ZoneActSelect || sc==SonicScene::StageIntro || sc==SonicScene::StageReady) keys=1;
                    else if(sc==SonicScene::PublisherSplash || sc==SonicScene::OpeningAnimation || sc==SonicScene::TitleScreen || sc==SonicScene::Other) keys=8;
                }
                if(sc==SonicScene::SpecialStageIntro) keys=since%40<6?(128u<<12)|(96u<<20)|(1u<<28):0;
                const auto player=sonic_arm9_word(0x0236ac60);
                const bool live=bench::special?sc==SonicScene::SpecialStagePlay:
                    sonic_arm9_word(0x022c4580)==3 && player>=0x02000000 && player<0x023ff000;
                if(live) {
                    bench::running=true; audio.report("boot"); bench::cpuStart=bench::cpuTime();
                    deadline=Clock::now(); bench::top=bench::last=deadline;
                } else if(bench::boot>9000) return 61;
            } else if(++bench::age>=bench::frames) {
                std::vector<uint32_t> ram(1u<<20);
                for(unsigned n=0;n<ram.size();n++) ram[n]=sonic_arm9_word(0x02000000+4*n);
                bench::finish(audio.counters(),audioRate,nds_compute_host_active(),lowSpec.enabled(),bench::hash(ram.data(),ram.size()*4),w,h);
                break;
            }
            if(bench::running) keys=bench::keys();
        }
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
            const auto scene=view->current();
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
        // A separate pause shortcut; native Continue/Go Back rows and their
        // selected index are untouched. Only presented actions can open it.
        const unsigned restartEdges=keys&~restartPrior;restartPrior=keys;
        if(!restartPrompt.modal&&!retry.modal&&!options.visible&&!leaving&&
           !g_restart_act.busy()&&!restartPrompt.waitRelease&&(restartEdges&1024u)&&
           restartHintKind&&!restartHint.empty()){
            encore_restart::Ticket ticket;
            const bool special=restartHintKind==2;
            const bool eligible=encore_restart::findPause(ticket,special)&&
                (special?(restartSpecialEnabled&&retry.canPauseRestart(sonic_current_scene(),sonic_arm9_word)):
                    restartActEnabled&&restartableScene(sonic_current_scene())&&!g_super_visual_qa.active()&&!g_super_transition_qa.active());
            if(eligible){
                restartPrompt.open(restartHint.data(),restartHintW,restartHintH,
                    special?desktop::SpecialRetry::RestartSpecial:desktop::SpecialRetry::RestartAct);
                cancelSpecialContact();specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
                if(GetCapture()==window)ReleaseCapture();
                retryMouse.begin(restartHintW,restartHintH,restartPrompt.selected,bool(modern||screen));
                if(useHQ)rush_hd_ost_set_context(false);
                audio.pause();fallback.reset();
            }
        }
        if(restartPrompt.modal){
            int choice=restartPrompt.input(keys);
            const int click=retryMouse.take();
            if(choice<0&&restartPrompt.last!=~0u&&!(keys&4095u)&&click>=0){restartPrompt.selected=unsigned(click);choice=click;}
            if(choice>=0){
                const bool special=restartPrompt.prompt==desktop::SpecialRetry::RestartSpecial;
                restartPrompt.modal=false;restartPrompt.waitRelease=true;
                retryMouse.end();if(GetCapture()==window)ReleaseCapture();
                cancelSpecialContact();specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
                nds_set_key_mask(4095);nds_set_touch(128,96,false);
                if(choice==0){
                    encore_restart::Ticket ticket;
                    if(encore_restart::findPause(ticket,special)){
                        if(special&&restartSpecialEnabled&&retry.canPauseRestart(sonic_current_scene(),sonic_arm9_word)){
                            std::string error;
                            if(nds_savestate_restore_session_checkpoint(retry.checkpoint,&error)){
                                nds_savestate_reset_host_history();view=std::make_unique<SingleScreen>();
                                options.visible=false;if(useHQ)rush_hd_ost_set_context(false);
                                audio.pause();fallback.reset();deadline=Clock::now();retry.onRestored();
                                fprintf(stderr,"[restart-special] restored stage=%u, persistent storage unchanged\n",retry.id);
                            }else fprintf(stderr,"[restart-special] refused: %s\n",error.c_str());
                        }else if(!special&&restartActEnabled&&restartableScene(sonic_current_scene())&&
                                 !g_super_visual_qa.active()&&!g_super_transition_qa.active()){
                            // Verify canonical idle persistence before arming a
                            // native restart. No state is retained or restored.
                            std::string error;
                            auto idle=nds_savestate_capture_session_checkpoint(&error);
                            if(idle)g_restart_act.arm(ticket);
                            else fprintf(stderr,"[restart-act] persistent-state guard refused: %s\n",error.c_str());
                        }
                    }
                }
                restartHintKind=0;
            }else{
                const auto* p=restartPrompt.render(options.activeLanguage,options.font);
                if(modern&&!modern->draw(p,restartPrompt.w,restartPrompt.h,w,h,true,lcdMode,false))presenterLost();
                if(screen&&!screen->draw(p,restartPrompt.w,restartPrompt.h,w,h,true,lcdMode,false,0))screen.reset();
                retryMouse.update(restartPrompt.w,restartPrompt.h,restartPrompt.selected,bool(modern||screen));
                if(!modern&&!screen&&!headlessMenu)present(p,restartPrompt.w,restartPrompt.h,w,h);
                if(headlessMenu){
                    if(auto f=fopen(("restart-modal-"+std::to_string(i)+".raw").c_str(),"wb")){
                        fwrite(&restartPrompt.w,4,1,f);fwrite(&restartPrompt.h,4,1,f);fwrite(p,4,restartPrompt.w*restartPrompt.h,f);fclose(f);
                    }
                }
                audio.pause();fallback.reset();if(!headlessMenu)Sleep(16);deadline=Clock::now();
            }
            // QA input scripts advance while the host-only dialog freezes guest time.
            if(headlessMenu){if(i+1>=script.size())break;++i;}
            continue;
        }
        g_restart_act.tick();
        if(restartPrompt.waitRelease){if(!(keys&4095u))restartPrompt.waitRelease=false;keys=0;}
        if(g_restart_act.busy())keys=0;
        if(retryEnabled && retry.modal) {
            const unsigned before=retry.selected;
            int choice=retry.input(keys);
            // Existing keyboard/controller decision wins if both arrive together.
            // A complete down/up click is consumed once, never sent as DS A/touch.
            const int click=retryMouse.take();
            if(choice<0&&retry.last!=~0u&&!(keys&4095u)&&click>=0){retry.selected=unsigned(click);choice=click;}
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
                retryMouse.end();
                if(GetCapture()==window)ReleaseCapture();
                retry.waitRelease=true;
                cancelSpecialContact();
                specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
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
            if(modern && !modern->draw(p,retry.w,retry.h,w,h,true,lcdMode,false))presenterLost();
            if(screen && !screen->draw(p,retry.w,retry.h,w,h,true,lcdMode,false,0))screen.reset();
            retryMouse.update(retry.w,retry.h,retry.selected,bool(modern||screen));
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
                specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();nds_set_key_mask(4095);nds_set_touch(128,96,false);
                desktop::ControlDialog(inputMapping,options.activeLanguage).show(window);
                controlsWaitRelease=true;options.previous=0;g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
                deadline=Clock::now();continue;
            }
            if(menuProbe)fprintf(stderr,"[controls] configuration requested\n");
        }
        if(options.languageApply) {
            options.languageApply=false;
            if(options.language!=options.activeSetting) {
                std::wstring prompt=desktop::locale_dialog(options.activeLanguage,false);
                if(options.language==desktop::LanguageSetting::JapaneseScript)
                    prompt+=L"\n\nEnglish (Japanese Script)\nTranslated from the Japanese script by Windii Gaylord\nyoutube.com/@WindiiGitlord\nbrowniehideout.wordpress.com";
                const bool confirmed=menuProbe || MessageBoxW(window,prompt.c_str(),desktop::locale_text(options.activeLanguage,7),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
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
        if(options.detectApply) {
            options.detectApply=false;
            if(options.detectAvailable){
                const bool confirm=menuProbe || MessageBoxW(window,desktop::detect_dialog(options.activeLanguage),desktop::locale_text(options.activeLanguage,102),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                if(confirm){fprintf(stderr,"[performance-detector] confirmed; requesting launcher calibration\n");requestDetector=true;quit=true;break;}
            }
        }
        if(options.lowSpecApply) {
            options.lowSpecApply=false;
            if(options.lowSpecPreference!=options.activeLowSpec) {
                const bool confirm=menuProbe || MessageBoxW(window,desktop::lowspec_dialog(options.activeLanguage),desktop::locale_text(options.activeLanguage,99),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
                if(confirm) {
                    if(desktop::LowSpecSetting::write(options.lowSpecPreference)) {
                        fprintf(stderr,"[low-spec] persisted %s; requesting normal restart\n",options.lowSpecPreference?"on":"off");
                        restartLanguage=!menuProbe;quit=true;break;
                    }
                    options.warn("CANNOT SAVE SETTINGS");
                } else options.lowSpecPreference=options.activeLowSpec;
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
                pollSpecialButton(window,false);
                cancelSpecialContact();
                if(GetCapture()==window) ReleaseCapture();
            } else {
                specialMouse.resizeClient(w,h);
                pollSpecialButton(window,true);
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
        // Local checkpoint-only Super Sonic dynamics; never in release.
        if((superLoad||getenv("RUSH_SUPER_QA_GENERAL")) && getenv("RUSH_SUPER_POC")) {
            static encore_super_poc::Transform super;
            static encore_super_poc::InputOwnership superInput;
            struct BossNativeExpiryWitness{uint32_t actor=0,stage=0,clock=0;unsigned flags=0,lives=0;};
            static BossNativeExpiryWitness expiryWitness;
            auto &visual=g_super_visual_qa;
            encore_super_poc::Sample s{};
            s.actor=sonic_arm9_word(0x0236ac60);
            s.stage=sonic_arm9_word(0x022c457c)&0xffffu;
            const bool bossStage=(s.stage>>8)==2u&&(s.stage&255u)<8u;
            // Trial never trusts the ordinary private fixture bypass. Even a
            // previous synthetic ring grant in this process disqualifies it.
            const bool bossSafeTrial=options.qolSuperAvailable&&options.qol.active.superForms&&
                !superTestUnlock&&!superLoad&&!superResultLoad&&!extraLoad&&!headlessSweep&&
                !getenv("RUSH_SUPER_QA_TEST_UNLOCK")&&!getenv("RUSH_SUPER_STAGE_LOAD")&&!getenv("RUSH_SUPER_RESULT_LOAD")&&!getenv("RUSH_EXTRA_QA_LOAD")&&
                !getenv("RUSH_SUPER_QA_RINGS")&&!getenv("RUSH_SUPER_QA_AUTO")&&!getenv("RUSH_SUPER_QA_HURT_PROBE")&&
                !getenv("RUSH_QA_BOSS")&&!getenv("RUSH_QA_SPECIAL")&&!getenv("RUSH_EXTRA_QA_SAVE");
            const bool manualEligibility=encore_manual_qa::enabled()&&bossSafeTrial;
            const bool ordinaryEligibility=encore_manual_qa::requested()?manualEligibility:
                ((superQaFixture&&!getenv("RUSH_SUPER_QA_RESPECT_QOL"))||(options.qolSuperAvailable&&options.qol.active.superForms));
            const bool ordinaryOverride=encore_manual_qa::requested()?manualEligibility:
                ((superQaFixture||(superTestUnlock&&options.qol.active.superForms))&&!getenv("RUSH_SUPER_QA_REQUIRE_CLEAR"));
            s.allowed=ordinaryEligibility&&
                encore_super_poc::stageAccess(sonic_current_scene()==SonicScene::Gameplay,uint16_t(s.stage),sonic_arm9_word(0x022c4570u),sonic_arm9_word(0x022c4688u),bus_debug_read8(9,0x022c4560u),ordinaryOverride);
            s.paused=stage_pause_active()||options.visible||leaving;
            s.clock=sonic_arm9_word(0x022c4580);
            s.lives=bus_debug_read8(9,0x022c45a4);
            s.pressed=(keys&4u)!=0;
            const bool actorValid=s.actor>=0x02000000u&&s.actor<=0x023ff000u; const uint32_t cb=actorValid?sonic_arm9_word(s.actor+0x68):0; s.live=actorValid && cb>=0x02340000u && cb<0x02360000u && cb!=0x02348f58u;
            if(bossStage){
                s.allowed=false;
                s.bossRequired=rush_super_boss_prepare_trial(bossSafeTrial&&s.live,
                    sonic_current_scene()==SonicScene::BossBattle&&!leaving,s.stage,s.actor,super.active());
                s.bossTrial=s.bossRequired!=0;s.allowed=s.bossTrial;
            }
            if(s.live){
                if(!bossStage&&!encore_manual_qa::requested()){if(getenv("RUSH_SUPER_QA_RINGS")&&i==1)bus_device_write16(9,s.actor+0x3ae,100); if((headlessMenu&&getenv("RUSH_SUPER_QA_AUTO")&&i==20)||(headlessSweep&&getenv("RUSH_SUPER_QA_GENERAL")&&s.allowed&&s.clock==20)){bus_device_write16(9,s.actor+0x3ae,50);s.pressed=true;}
                if((headlessMenu&&getenv("RUSH_SUPER_QA_AUTO")&&i==(getenv("RUSH_SUPER_QA_MOVES_TEST")?310u:105u))||(headlessSweep&&getenv("RUSH_SUPER_QA_GENERAL")&&s.allowed&&s.clock==105)){bus_device_write16(9,s.actor+0x3ae,1);}}
                s.rings=sonic_arm9_word(s.actor+0x3ae)&0xffffu;
                s.inv=sonic_arm9_word(s.actor+0x3b4)&0xffffu;
                s.boost=sonic_arm9_word(s.actor+0x3b6)&0xffffu;
                s.tension=sonic_arm9_word(s.actor+0x350)&0xffffu;
            }
            // Read-only next native tick witness. Never seed a second timer;
            // if a life/scene/owner changes, just retire the witness.
            if(expiryWitness.actor){
                if(!s.live||s.actor!=expiryWitness.actor||s.stage!=expiryWitness.stage||s.lives!=expiryWitness.lives||
                   sonic_current_scene()!=SonicScene::BossBattle||s.clock<expiryWitness.clock)expiryWitness={};
                else if(s.clock>expiryWitness.clock){
                    fprintf(stderr,"[SUPER_BOSS_NATIVE_EXPIRY_POST] z=%04x actor=%08x clock=%u flags=%u inv=%u boost=%u attack=%08x defense=%08x drawFlags=%04x\n",
                      unsigned(s.stage),s.actor,s.clock,expiryWitness.flags,s.inv,s.boost,
                      sonic_arm9_word(s.actor+0x2c0u),sonic_arm9_word(s.actor+0x2c4u),sonic_arm9_word(s.actor+0x5cu)&0xffffu);
                    expiryWitness={};
                }
            }
            // Release stage Super visuals immediately after a genuine native Goal Ring.
            // Both characters then use the original animated native results,
            // including normal model, animation, time, rings, score and rank.
            if(superGoalCleanupEnabled && !superResultPending && super.active() && s.live && s.allowed &&
               visual.ownsStageActor(s.actor) && bus_debug_read8(9,0x022c4560u)<=1 &&
               (sonic_arm9_word(s.actor+0x32cu)&0x200000u)) {
                const uint32_t goal=sonic_arm9_word(s.actor+0x3e8u);
                if(goal>=0x02000000u&&goal<=0x023ffdf0u&&!(goal&3u)&&sonic_arm9_word(goal+0x150u)==0x0230ac58u) {
                    const uint32_t event=sonic_arm9_word(goal+0x1e0u);
                    if(event>=0x02000000u&&event<=0x023ffff4u&&(sonic_arm9_word(event)&0xffff0000u)==0x00710000u) {
                        for(unsigned j=0;j<256;++j){const uint32_t t=0x022b49a8u+28u*j;
                            if(sonic_arm9_word(t+8u)==0x0206c3d0u&&sonic_arm9_word(t+0xcu)==0x022fb9c8u&&
                               !(sonic_arm9_word(t+0x14u)&1u)&&sonic_arm9_word(t+0x10u)==goal){
                                superResultPending=true;superResultStage=s.stage;superResultCharacter=bus_debug_read8(9,0x022c4560u);visual.end(s.actor);
                                fprintf(stderr,"[SUPER_GOAL_CLEANUP] native goal; stage Super visuals released\n");break;
                            }
                        }
                    }
                }
            }
            if(superResultPending&&superResultStage==s.stage)s.allowed=false;
            if(super.canActivate(s)&&!visual.active()){
                if(!visual.begin(s.actor,s.bossTrial)) fprintf(stderr,"[SUPER_VISUAL] validation failed\n");
            }
            s.visualReady=visual.active();
            const bool manualCancel=super.canCancel(s);
            const auto edit=super.tick(s);
            if(edit.changed&&edit.active&&manualEligibility)fprintf(stderr,"[SUPER_MANUAL_QA] activated stage=%04x nativeClear=%d artificialEligibility=%d rings=%u\n",unsigned(s.stage),int((sonic_arm9_word(0x022c4688u)&0x1000u)!=0),int((sonic_arm9_word(0x022c4688u)&0x1000u)==0),s.rings);
            g_super_transition_qa.update(s,edit,bus_debug_read8(9,0x022c4560u));
            if(edit.changed&&!edit.active)visual.end(s.actor); else if(edit.active)visual.refresh(s.actor);
            if(edit.apply&&s.live){
                if(edit.bossInvExpiry||edit.bossBoostExpiry){
                    expiryWitness={s.actor,s.stage,s.clock,unsigned(edit.bossInvExpiry)|(unsigned(edit.bossBoostExpiry)<<1),s.lives};
                    fprintf(stderr,"[SUPER_BOSS_NATIVE_EXPIRY_RELEASE] z=%04x actor=%08x clock=%u flags=%u inv=%u->%u boost=%u->%u rings=%u\n",
                      unsigned(s.stage),s.actor,s.clock,expiryWitness.flags,s.inv,edit.inv,s.boost,edit.boost,edit.rings);
                }
                bus_device_write16(9,s.actor+0x3ae,edit.rings);
                if(bossStage||!getenv("RUSH_SUPER_QA_MOVES"))bus_device_write16(9,s.actor+0x3b4,edit.inv);
                bus_device_write16(9,s.actor+0x3b6,edit.boost);
                bus_device_write16(9,s.actor+0x350,edit.tension);
            }
            if(edit.changed||i%10==0)fprintf(stderr,"[SUPER-POC] frame=%u active=%d live=%d allowed=%d timer=%u rings=%u actor=%08x cb=%08x\n",i,int(edit.active),int(s.live),int(s.allowed),s.clock,edit.rings,s.actor,cb);
            // No ordinary cap/dash/shield dispatch in boss trials; retain native combat and attack geometry.
            if(getenv("RUSH_SUPER_QA_MOVES"))g_super_moves_qa.publish(!bossStage&&edit.active&&s.live&&s.allowed,s.actor,s.stage,s.paused,keys);
            rush_super_boss_publish_trial(bossStage&&bossSafeTrial&&s.allowed&&s.live,
                 edit.active&&visual.ownsStageActor(s.actor),s.paused,s.stage,s.actor);
            if(superInput.update((keys&4u)!=0,s.live&&s.allowed&&!s.paused,s.actor,uint16_t(s.stage),edit.changed&&(edit.active||manualCancel)))keys&=~4u;
        }

        if(superGoalCleanupEnabled&&superResultPending) {
            const auto rs=sonic_current_scene();
            const uint32_t za=sonic_arm9_word(0x022c457cu)&0xffffu;
            if(rs==SonicScene::Results&&za==superResultStage&&bus_debug_read8(9,0x022c4560u)==superResultCharacter) {
                if(!superResultSeen)fprintf(stderr,"[SUPER_GOAL_CLEANUP] native animated results retained\n");
                superResultSeen=true;
            } else if(superResultSeen||za!=superResultStage||bus_debug_read8(9,0x022c4560u)!=superResultCharacter||
                (rs!=SonicScene::Other&&rs!=SonicScene::Gameplay)) {
                superResultPending=false;superResultSeen=false;
            }
        }

        // One explicit QoL setting controls the native Extra glyphs and the host-only normal HUD.
        nds_gpu2d_set_normal_two_digit_lives(options.qol.active.twoDigitLives);
        tier3_set_extra_two_digit_lives(options.qol.active.twoDigitLives);
        // Only verified Air Boost is enabled by player-facing preferences;
        // explicit private QA flags remain independent for native test routes.
        static const auto nativeQoLQA=encore_qol_native::Moves::privateOptions();
        auto effectiveQoL=nativeQoLQA;
        effectiveQoL.airBoost=effectiveQoL.airBoost||options.qol.active.airBoost;
        // Explicit verified options, with private experimental gates independent.
        const bool configuredStomp=desktop::verifiedQoLFeatures.stomp&&options.qol.active.stomp;
        effectiveQoL.stomp=effectiveQoL.stomp||configuredStomp;
        // Actual configured Stomp: only native contexts independently witnessed
        // for collision/recharge and exact OFF/no-chord parity. No broad gate.
        effectiveQoL.verifiedSonicStompRoute7=configuredStomp;
        effectiveQoL.verifiedBlazeStompFall=configuredStomp;
        effectiveQoL.extendedStompHover=effectiveQoL.extendedStompHover||configuredStomp;
        // Native active Blaze hover release + actual enemy contact verified in CE.
        effectiveQoL.extendedStompActiveHover=effectiveQoL.extendedStompActiveHover||configuredStomp;
        // OPTIONAL PRIVATE TEST ONLY: transformed ordinary mechanics validated
        // with artificial rings, natural >50 transformation still unverified.
        effectiveQoL.extendedStompSuper=effectiveQoL.extendedStompSuper||
            (configuredStomp&&options.qolSuperAvailable&&options.qol.active.superForms);
        if(desktop::verifiedQoLFeatures.homingRush&&options.qol.active.homing==1u){
            effectiveQoL.homing=encore_qol_native::HomingMode::Rush;
            // Actual native Blaze hover release -> action2 -> eligible real target
            // validated on exact 0D. Existing adapter rejects empty fallback.
            effectiveQoL.extendedHomingHover=true;
        }
        // Genuine Blaze hover-release and Sonic actual trick route; keep Blaze trick private.
        effectiveQoL.extendedAirBoost=effectiveQoL.extendedAirBoost||options.qol.active.airBoost;
        effectiveQoL.verifiedSonicTrickAirBoost=options.qol.active.airBoost;
        // All three moves also answer after springs, ramps and in free fall.
        effectiveQoL.afterLaunch=!getenv("RUSH_QOL_BEFORE_LAUNCH_FIX")&&(configuredStomp||options.qol.active.airBoost||options.qol.active.homing==1u);
        static bool qolConfigured=false;
        static encore_qol_native::Preferences configured{};
        if(!qolConfigured||configured.stomp!=effectiveQoL.stomp||configured.airBoost!=effectiveQoL.airBoost||
           configured.homing!=effectiveQoL.homing||configured.extendedAirBoost!=effectiveQoL.extendedAirBoost||
           configured.extendedTrickAirBoost!=effectiveQoL.extendedTrickAirBoost||
           configured.afterLaunch!=effectiveQoL.afterLaunch||
           configured.verifiedSonicTrickAirBoost!=effectiveQoL.verifiedSonicTrickAirBoost||
           configured.extendedStompHover!=effectiveQoL.extendedStompHover||
           configured.extendedStompTrick!=effectiveQoL.extendedStompTrick||
           configured.extendedStompFall!=effectiveQoL.extendedStompFall||
           configured.extendedStompActiveTrick!=effectiveQoL.extendedStompActiveTrick||
           configured.extendedStompSuper!=effectiveQoL.extendedStompSuper||
           configured.extendedStompRebound!=effectiveQoL.extendedStompRebound||
           configured.extendedStompActiveHover!=effectiveQoL.extendedStompActiveHover||
           configured.verifiedSonicStompRoute7!=effectiveQoL.verifiedSonicStompRoute7||
           configured.verifiedBlazeStompFall!=effectiveQoL.verifiedBlazeStompFall||
           configured.extendedHomingHover!=effectiveQoL.extendedHomingHover){
            g_qol_moves_qa.configure(effectiveQoL);configured=effectiveQoL;qolConfigured=true;
        }
        if(g_qol_moves_qa.enabled()){
            const auto actor=sonic_arm9_word(0x0236ac60u);
            const auto stage=sonic_arm9_word(0x022c457cu)&0xffffu;
            const bool qolGameplay=sonic_current_scene()==SonicScene::Gameplay;
            const bool qolPaused=stage_pause_active()||options.visible||leaving;
            g_qol_moves_qa.prepareActiveHoverInput(actor,stage,qolGameplay,qolPaused,g_super_visual_qa.active(),keys);
            g_qol_moves_qa.publish(actor,stage,qolGameplay,qolPaused,g_super_visual_qa.active(),keys,
                g_super_visual_qa.active()&&!g_super_transition_qa.active()&&g_super_moves_qa.permitsStomp(actor,stage,keys));
        }
        if(extraLiveInputs){const uint16_t k=uint16_t(keys);fwrite(&k,2,1,extraLiveInputs.get());}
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
        // QA-only native routing transition: emulate the LCD route change,
        // not character or boss state. Only on an isolated checkpoint run.
        if(headlessMenu && extraLoad && getenv("RUSH_EXTRA_QA_ROUTE_PROBE") &&
           sonic_current_scene()==SonicScene::ExtraBattle) {
            const uint16_t power=nds_powercontrol9();
            const uint16_t route=i>=180 && i<360 ? 0u : 0x8000u;
            bus_device_write16(9,0x04000304u,uint16_t((power&0x7fffu)|route));
        }
        // Private QA fixture: exact USA Extra controller HP is decremented by
        // native Super Sonic reflected-projectile callback 0x022eee68.
        // Set it to one only after native battle initialization. The player
        // must still land a real hit and native transition logic must run.
        if(headlessMenu && extraLoad && (getenv("RUSH_EXTRA_QA_ONE_HIT") || getenv("RUSH_EXTRA_QA_PHASE4_ONE_HIT")) && !extraHitPrepared &&
           sonic_current_scene()==SonicScene::ExtraBattle) {
            const uint32_t ex=sonic_arm9_word(0x0231f52cu);
            if(ex>=0x02000000u && ex<=0x023ff000u && sonic_arm9_word(ex+0x40u)==(getenv("RUSH_EXTRA_QA_PHASE4_ONE_HIT")?4u:0u)) {
                const unsigned hp=sonic_arm9_word(ex+0x308u);
                if(hp>1u && hp<=12u) {
                    bus_device_write32(9,ex+0x308u,1u); extraHitPrepared=true;
                    fprintf(stderr,"[EXTRA_QA] HP %u -> 1 at frame %u\n",hp,i);
                }
            }
        }
        // QA-only seek to the exact native defeated-boss animation used by
        // 0x022eee68 after its HP decrement. Never part of a release build.
        if(headlessMenu && extraLoad && (getenv("RUSH_EXTRA_QA_SEEK_BLAZE") || getenv("RUSH_EXTRA_QA_SEEK_SONIC") || getenv("RUSH_EXTRA_QA_SEEK_FINALE")) &&
           (!extraSeekDone || getenv("RUSH_EXTRA_QA_SEEK_FINALE")) &&
           sonic_current_scene()==SonicScene::ExtraBattle) {
            const uint32_t ex=sonic_arm9_word(0x0231f52cu);
            const bool finaleSeek=getenv("RUSH_EXTRA_QA_SEEK_FINALE")!=nullptr;
            const unsigned phase=(ex>=0x02000000u&&ex<=0x023ff000u)?sonic_arm9_word(ex+0x40u):~0u;
            const unsigned actor=(ex>=0x02000000u&&ex<=0x023ff000u)?sonic_arm9_word(ex+0x3cu):~0u;
            const bool reverse=finaleSeek?actor==1u:getenv("RUSH_EXTRA_QA_SEEK_SONIC")!=nullptr;
            if(ex>=0x02000000u && ex<=0x023ff000u &&
               ((!finaleSeek&&phase==(reverse?1u:0u))||(finaleSeek&&phase<5u&&actor<2u&&!extraSeekPhases[phase])) &&
               sonic_arm9_word(ex+0x308u)>0u && sonic_arm9_word(ex+0x308u)<=12u) {
                if(!extraReadySaved) {
                    std::string error;
                    extraReadySaved=nds_savestate_save_core("extra-boss-ready.qa-state",extraIdentity,&error);
                    fprintf(stderr,"[EXTRA_QA] ready checkpoint %s: %s\n",extraReadySaved?"ok":"failed",error.c_str());
                    for(unsigned k=0;k<256;k++) {
                        const uint32_t t=0x022b49a8u+28u*k;
                        if(sonic_arm9_word(t+0x14u)&1u) continue;
                        const uint32_t w=sonic_arm9_word(t+0x10u),cb=sonic_arm9_word(t+8u);
                        if(w<0x02000000u || w>0x023ffe00u || cb<0x022c5c80u || cb>0x0231c040u) continue;
                        fprintf(stderr,"[EXTRA_OBJECT] t=%u cb=%08x w=%08x state=%08x collision=%08x sub=%08x\n",k,cb,w,sonic_arm9_word(w+0x74u),sonic_arm9_word(w+0xb4u),sonic_arm9_word(w+0x1dcu));
                    }
                }
                for(unsigned t=0;t<256;++t) {
                    const uint32_t task=0x022b49a8u+28u*t;
                    if(sonic_arm9_word(task+8u)!=0x02300ac8u || (sonic_arm9_word(task+0x14u)&1u)) continue;
                    const uint32_t w=sonic_arm9_word(task+0x10u);
                    if(w<0x02000000u || w>0x023ffe00u || sonic_arm9_word(w+0xb4u)!=(reverse?0x022eee68u:0x022f3c60u)) continue;
                    const uint32_t animator=sonic_arm9_word(w+0x84u), sub=sonic_arm9_word(w+0x1dcu);
                    if(animator<0x02000000u || animator>0x023fff00u || sub<0x02000000u || sub>0x023fff00u) continue;
                    if(finaleSeek&&phase==4u){
                        std::string e;
                        const bool saved=nds_savestate_save_core("extra-finale-ready.qa-state",extraIdentity,&e);
                        fprintf(stderr,"[EXTRA_QA] phase4 checkpoint saved=%d %s\n",int(saved),e.c_str());
                    }
                    bus_device_write32(9,ex+0x308u,0u);
                    // SONIC half uses damage handler 0x022f3c60, not the
                    // adjacent Blaze variant. Reproduce its post-hit flags
                    // and let the real native defeat callback animate.
                    bus_device_write32(9,w+0xb8u,sonic_arm9_word(w+0xb8u)|0x200u);
                    bus_device_write32(9,w+0xf0u,sonic_arm9_word(w+0xf0u)|0x200u);
                    bus_device_write32(9,sub+0xcu,0u);
                    if(reverse) {
                        bus_device_write32(9,w+0x128u,sonic_arm9_word(w+0x128u)|0x200u);
                        bus_device_write32(9,w+0x160u,sonic_arm9_word(w+0x160u)|0x200u);
                        const uint32_t other=sonic_arm9_word(sub+0x18u);
                        if(other>=0x02000000u && other<=0x023ffe80u) {
                            bus_device_write32(9,other+0x160u,sonic_arm9_word(other+0x160u)|0x200u);
                            bus_device_write32(9,other+0x128u,sonic_arm9_word(other+0x128u)|0x200u);
                        }
                        bus_device_write16(9,sub+0x16u,0u);
                        bus_device_write32(9,sub+0x1c0u,0u);
                    } else bus_device_write32(9,sub+0x164u,0u);
                    bus_device_write32(9,w+0x74u,reverse?0x022ef6c4u:0x022f47d4u);
                    extraSeekDone=true;
                    if(finaleSeek&&phase<extraSeekPhases.size()){
                        extraSeekPhases[phase]=true;
                        fprintf(stderr,"[EXTRA_QA] finale seek phase=%u actor=%u frame=%u\n",phase,actor,i);
                    }
                    fprintf(stderr,"[EXTRA_QA] explicit native defeated-boss seek f=%u work=%08x\n",i,w);
                    break;
                }
            }
        }
        if(nds_gpu3d_compute_runtime_failed() && nds_compute_host_active()) {
            // The video driver stopped answering. Keep playing with the software
            // renderer for this session; the saved preference is not changed.
            nds_compute_host_stop();
            audio.pause();
            deadline=Clock::now();
            fprintf(stderr,"[renderer3d] hardware renderer lost; continuing in software\n");
        }
        lowSpec.begin(std::chrono::duration<double,std::milli>(Clock::now()-deadline).count(),livePicture && nds_gpu3d_internal_scale()==1 && !headlessMenu && !headlessSweep && !menuProbe);
        auto perfStart=perfLog||bench::on?Clock::now():Clock::time_point{};
        constexpr uint64_t period=2130ull*263;
        auto target=(scheduler_system_timestamp()/period+1)*period;
        while(scheduler_system_timestamp()<target) {
            if(scheduler_cpu_terminal_halted(0)&&scheduler_cpu_terminal_halted(1)) return 2;
            scheduler_run_round();
        }
        auto perfAfterEmu=perfLog||bench::on?Clock::now():Clock::time_point{};
        // Private headless AB trace only: no guest writes, native gameplay and
        // matrix-cache evidence compared independently from frame pixels.
        if(headlessMenu&&superLoad&&getenv("RUSH_SUPER_HOVER_QA_TRACE")){
            auto range=[](uint32_t a,uint32_t n){return a>=0x02000000u&&a<=0x02400000u&&n<=0x02400000u-a;};
            auto digest=[&](uint32_t a,uint32_t n){if(!range(a,n))return 0u;std::vector<uint8_t> data(n);
                if(!bus_debug_copy(9,a,data.data(),n))return 0u;uint32_t h=2166136261u;for(auto b:data)h=(h^b)*16777619u;return h;};
            const auto u16=[](uint32_t p){return unsigned(bus_debug_read8(9,p))|(unsigned(bus_debug_read8(9,p+1))<<8);};
            const uint32_t a=sonic_arm9_word(0x0236ac60u),za=sonic_arm9_word(0x022c457cu)&0xffffu,clk=sonic_arm9_word(0x022c4580u);
            const auto sc=sonic_current_scene();
            const bool live=range(a,0x420)&&sc==SonicScene::Gameplay;
            if(live){
                const uint32_t file=sonic_arm9_word(a+0x26c),model=sonic_arm9_word(a+0x1c8),j=sonic_arm9_word(a+0x1d4),cache=sonic_arm9_word(a+0x1f8);
                const bool body=range(file,96)&&model==file+96&&range(model,36)&&bus_debug_read8(9,model+23)==36;
                fprintf(stderr,"[SUPER_HOVER_STATE] f=%u scene=%u stage=%04x clock=%u char=%u actor=%08x cb=%08x x=%08x y=%08x z=%08x vx=%04x vy=%04x flags=%08x flags2=%08x lock=%08x action=%08x parent=%08x player1=%08x player2=%08x rings=%04x inv=%04x boost=%04x tension=%04x model=%08x jframe=%08x jres=%08x phys=%08x gameplay=%08x actorcrc=%08x cachecrc=%08x\n",
                    i,unsigned(sc),za,clk,unsigned(bus_debug_read8(9,0x022c4560u)),a,sonic_arm9_word(a+0x68),sonic_arm9_word(a+0x10),sonic_arm9_word(a+0x14),sonic_arm9_word(a+0x18),u16(a+0x2e),u16(a+0x30),sonic_arm9_word(a+0x58),sonic_arm9_word(a+0x5c),u16(a+0x62),sonic_arm9_word(a+0x32c),sonic_arm9_word(a+0x3e8),sonic_arm9_word(a+0x334),sonic_arm9_word(a+0x338),u16(a+0x3ae),u16(a+0x3b4),u16(a+0x3b6),u16(a+0x350),model,range(j,0x64)?sonic_arm9_word(j):0u,range(j,0x64)?sonic_arm9_word(j+8):0u,digest(a+0x10,0x128),digest(a+0x324,0xfc),digest(a,0x420),body?digest(cache,36*0x58):0u);
            }else fprintf(stderr,"[SUPER_HOVER_STATE] f=%u scene=%u stage=%04x clock=%u actor=%08x live=0\n",i,unsigned(sc),za,clk,a);
        }
        short pcm[4096];
        int frames=nds_spu_read_output(pcm,2048); // always drain original guest-rate ring
        if(useHQ)frames=int(rush_hd_ost_read_hq(pcm,2048)); // never submit both rings
        if(headlessMenu && std::getenv("RUSH_SUPER_SFX_TRACE") && frames>0) {
            uint32_t hash=2166136261u;
            for(int j=0;j<frames*2;++j) hash=(hash^uint16_t(pcm[j]))*16777619u;
            fprintf(stderr,"[SUPER_SFX_PCM] frame=%u n=%d hash=%08x\n",i,frames,hash);
        }
        if(menuProbe && options.visible && frames>0) {
            uint32_t hash=2166136261u;
            for(int j=0;j<frames*2;++j) hash=(hash^uint16_t(pcm[j]))*16777619u;
            fprintf(stderr,"options-audio frame=%u cue=%d pcm=%08x\n",i,options.sound,hash);
        }
        if(bench::running) bench::pcm=bench::hash(pcm,frames*4,bench::pcm);
        rush_hud::gain(pcm,frames*2,options.volume);
        if(!menuProbe && !cutsceneSelftest && !(cutsceneSession && !sessionReported) && (replay.empty() || paced) && (!bench::on || bench::running)) {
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
        if(headlessMenu && extraLoad && getenv("RUSH_EXTRA_TEAM_PROBE") && (scene==SonicScene::ExtraFinale || scene==SonicScene::ExtraTeamAttack) &&
           (i==2160 || i==2280 || i==2400 || i==2520 || i==2640 || i==2760 || i==2880 || i==3000 || i==3120 || i==3240 || i==3360)){
            const auto name="extra-team-"+std::to_string(i)+".qa-state";
            std::string error;
            const bool saved=nds_savestate_save_core(name,extraIdentity,&error);
            fprintf(stderr,"[EXTRA_TEAM] checkpoint f=%u ok=%d %s\n",i,int(saved),error.c_str());
        } keys=0;
            if(i%30==0) {
                if(scene==SonicScene::MainMenu || scene==SonicScene::CharacterSelect) keys=1;
                else if(scene==SonicScene::PublisherSplash || scene==SonicScene::OpeningAnimation || scene==SonicScene::TitleScreen || scene==SonicScene::Other) keys=8;
            }
        if(extraLiveProbe||(headlessMenu&&extraLoad&&(getenv("RUSH_EXTRA_QA_SEEK_FINALE")||getenv("RUSH_EXTRA_QA_PHASE4_ONE_HIT")))){
            const auto za=sonic_arm9_word(0x022c457c)&0xffffu;
            const auto ex=sonic_arm9_word(0x0231f52cu);
            const bool exValid=ex>=0x02000000u&&ex<=0x023ff000u;
            const auto task=exValid?sonic_arm9_word(ex+8u):0u;
            const bool validTask=task>=0x022b49a8u&&task<0x022b49a8u+256*28u&&(task-0x022b49a8u)%28u==0u;
            const auto cb=validTask?sonic_arm9_word(task+8u):0u;
            const auto phase=exValid?sonic_arm9_word(ex+0x40u):~0u;
            const auto actor=exValid?sonic_arm9_word(ex+0x3cu):~0u;
            const auto hp=exValid?sonic_arm9_word(ex+0x308u):~0u;
            if(extraLiveProbe && exValid && phase==4u && hp==0u && validTask && cb==0x022ff008u){
                if(!extraLiveStrikeSaved){
                    std::string e;
                    extraLiveStrikeSaved=nds_savestate_save_core("extra-natural-strike.qa-state",extraIdentity,&e);
                    if(extraLiveInputs)fflush(extraLiveInputs.get());
                    fprintf(stderr,"[EXTRA_LIVE] natural strike checkpoint=%d at f=%u %s\n",int(extraLiveStrikeSaved),i,e.c_str());
                }
            }
            if(extraLiveStrikeSaved && extraLiveStrikeAge<10000) ++extraLiveStrikeAge;
            const unsigned route=nds_gpu2d_presented_main_screen();
            const bool changed=lastFinaleScene!=unsigned(scene)||lastFinaleUpdate!=cb||lastFinalePhase!=phase||lastFinaleRoute!=route;
            if(changed||i%120==0||(extraLiveProbe&&i%3==0&&scene==SonicScene::ExtraBattle)){
                fprintf(stderr,"[EXTRA_FINALE_TRACE] f=%u za=%04x scene=%u work=%08x task=%08x cb=%08x destroy=%08x flags=%08x phase=%u actor=%u hp=%u prop=%08x state=%08x route=%u selected=%d wide=%d raster=%d pow=%04x dispa=%08x dispb=%08x\n",i,za,unsigned(scene),ex,task,cb,validTask?sonic_arm9_word(task+12):0u,validTask?sonic_arm9_word(task+20):0u,phase,actor,hp,exValid?sonic_arm9_word(ex+0x44):0u,exValid?sonic_arm9_word(ex+0x4c):0u,route,lcd,view->wideMenuWidth(),nds_gpu3d_output_width(),nds_powercontrol9(),nds_gpu2d_read(0x04000000u,4),nds_gpu2d_read(0x04001000u,4));
                if(changed){
                    for(unsigned t=0;t<256;++t){
                        const auto q=0x022b49a8u+28u*t, flags=sonic_arm9_word(q+20u),update=sonic_arm9_word(q+8u),work=sonic_arm9_word(q+16u);
                        if((flags&1u)||!update||(work&&(work<0x02000000u||work>0x023ffff0u)))continue;
                        fprintf(stderr,"[EXTRA_FINALE_TASK] f=%u t=%u cb=%08x dtor=%08x flags=%08x w=%08x\n",i,t,update,sonic_arm9_word(q+12u),flags,work);
                    }
                }
                lastFinaleScene=unsigned(scene);lastFinaleUpdate=cb;lastFinalePhase=phase;lastFinaleRoute=route;
            }
        }
        if(headlessMenu && getenv("RUSH_SUPER_STAGE_SNAPSHOT") && !superStageSaved && i>=1850 && scene==SonicScene::Gameplay) {
            std::string error;
            const NdsSavestateIdentity id{"rush-encore-super-stage-qa-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
            superStageSaved=nds_savestate_save_core("super-stage.qa-state",id,&error);
            fprintf(stderr,"[SUPER_STAGE_QA] snapshot %s: %s\n",superStageSaved?"ok":"failed",error.c_str());
        }
        // Private, opt-in capture of the actual result model and animation
        // after sliding into place. Never alter campaign state or saves.
        if(getenv("RUSH_SUPER_RESULT_PROBE")&&scene==SonicScene::Results){
            if(++superResultAge>=120&&!superResultSaved){
                std::string error;
                const NdsSavestateIdentity id{"rush-encore-result-qa-v1","bc617530bb9b6e4179f2e54d7816c38676812dde"};
                const auto work=view->workAddress();
                superResultSaved=nds_savestate_save_core("super-result.qa-state",id,&error);
                fprintf(stderr,"[SUPER_RESULT_QA] work=%08x snapshot=%d %s\n",work,int(superResultSaved),error.c_str());
            }
        }else superResultAge=0;
        inBoss=scene==SonicScene::BossBattle;
        transformWork=scene==SonicScene::BossTransition && view->workAddress()>=0x02000000 &&
                      view->workAddress()<=0x023ff424?view->workAddress():0;
        const bool ready=scene==SonicScene::StageReady;
        const int rows=zoomRows[zoom];
        int request=ready||view->stage()?WorldViewport{columns(rows),rows}.packed():0;
        if(ordered!=bool(request)) {
            ordered=bool(request);
            nds_gpu2d_set_threaded(ordered,lineWorkers);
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
        if(g_super_transition_qa.active()&&scene==SonicScene::Gameplay&&expanded&&!paused&&
           !stage_pause_active()&&!menu&&!options.visible&&!leaving&&pixels==world){
            int fxX=0,fxY=0;uint32_t fxClock=0,fxDrawToken=0,fxDrawClock=0;
            if(android_super_fx_anchor(pixels,g_super_transition_qa.owner(),g_super_transition_qa.zone(),fxX,fxY,fxClock,fxDrawToken,fxDrawClock))
                {
                    if(headlessMenu&&getenv("RUSH_SUPER_TRANSITION_TRACE"))fprintf(stderr,"[SUPER_TRANSITION] frame=%u clock=%u center=%d,%d viewport=%dx%d drawToken=%u drawClock=%u awaiting=%d\n",i,fxClock,fxX,fxY,width,height,fxDrawToken,fxDrawClock,int(g_super_transition_qa.awaiting()));
                pixels=g_super_transition_qa.draw(pixels,width,height,fxX,fxY,fxClock,fxDrawToken,fxDrawClock);
                }
        }
        const bool stompFxVisible=scene==SonicScene::Gameplay&&expanded&&!paused&&!stage_pause_active()&&
            !menu&&!options.visible&&!leaving&&!g_super_transition_qa.active()&&pixels==world;
        const auto beforeStompFx=g_qol_moves_qa.stompPresentation().phase();
        g_qol_moves_qa.updateStompPresentation(stompFxVisible,g_super_visual_qa.active());
        const auto& stompFx=g_qol_moves_qa.stompPresentation();
        if(headlessMenu&&getenv("RUSH_QOL_QA_TRACE")&&beforeStompFx!=stompFx.phase())
            fprintf(stderr,"[QOL_STOMP_FX_STATE] frame=%u last=%u from=%u to=%u visible=%d\n",
                    i,stompFx.lastTick(),unsigned(beforeStompFx),unsigned(stompFx.phase()),int(stompFxVisible));
        if(stompFxVisible&&stompFx.active()){
            int fxX=0,fxY=0;int32_t rawX=0,rawY=0;uint32_t worldClock=0,poseClock=0;const uint8_t* layers=nullptr;
            encore_stomp_fx::Sample sample{};
            const bool fxAnchored=android_qol_stomp_fx_anchor(pixels,stompFx.owner(),stompFx.stage(),width,height,fxX,fxY,rawX,rawY,worldClock,poseClock,layers);
            const bool fxSampled=fxAnchored&&stompFx.sample(worldClock,poseClock,fxX,fxY,rawX,rawY,sample);
            if(headlessMenu&&getenv("RUSH_QOL_QA_TRACE")&&stompFx.phase()==encore_stomp_fx::Phase::Landing)
                fprintf(stderr,"[QOL_STOMP_FX_LANDING] frame=%u last=%u anchor=%d sample=%d world=%u pose=%u pos=%d,%d\n",
                        i,stompFx.lastTick(),int(fxAnchored),int(fxSampled),worldClock,poseClock,sample.x,sample.y);
            if(fxSampled){
                // Never mutate native cached world, layer map or camera. Draw
                // DS-texel effect before the existing presentation scaling.
                stompFxFrame.resize(size_t(width)*height);
                std::copy_n(pixels,stompFxFrame.size(),stompFxFrame.data());
                const unsigned written=encore_stomp_fx::draw(stompFxFrame.data(),layers,width,height,sample);
                if(headlessMenu&&getenv("RUSH_QOL_QA_TRACE")&&sample.phase==encore_stomp_fx::Phase::Landing&&!written)
                    fprintf(stderr,"[QOL_STOMP_FX_LANDING_MASK] frame=%u world=%u pose=%u center=%d,%d writes=0\n",i,worldClock,poseClock,sample.x,sample.y);
                if(written){pixels=stompFxFrame.data();if(headlessMenu&&getenv("RUSH_QOL_QA_TRACE"))
                    fprintf(stderr,"[QOL_STOMP_FX] frame=%u world=%u pose=%u phase=%u age=%u center=%d,%d writes=%u style=%u\n",i,worldClock,poseClock,unsigned(sample.phase),sample.age,sample.x,sample.y,written,unsigned(sample.style));}
            }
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
        if(headlessMenu&&i>=stompCaptureFirst&&i<=stompCaptureLast&&scene==SonicScene::Gameplay&&
           pixels&&width>0&&width<=896&&height>0&&height<=448){
            const auto path="stomp-"+std::to_string(i)+".raw";
            if(auto* file=fopen(path.c_str(),"wb")){
                fwrite(&width,4,1,file);fwrite(&height,4,1,file);fwrite(pixels,4,size_t(width)*height,file);fclose(file);
                fprintf(stderr,"[QOL_STOMP_FX_CAPTURE] frame=%u size=%dx%d\n",i,width,height);
            }
        }
        if((extraLiveProbe && i%6==0 && (scene==SonicScene::ExtraBattle || (scene==SonicScene::ExtraFinale && extraLiveStrikeAge<300))) || (menuProbe && (headlessMenu ? (i%60==0 || ((superLoad||superResultLoad) && (i%10==0||(getenv("RUSH_SUPER_TRANSITION_TRACE")&&i>=16&&i<100)))) : i>=1000 && (captureStage || i%10==0 || (captureSelection && scene==SonicScene::CharacterSelect))))) {
            fprintf(stderr,"option frame=%u scene=%d native=%d selected=%d row=%d client=%dx%d api=%d\n",
                i,int(scene),option,options.selected,options.cursor,w,h,options.backend);
            fprintf(stderr,"display frame=%u mode=%d caption=%d sync=%d triple=%d\n",i,options.mode,
                    int((GetWindowLongPtr(window,GWL_STYLE)&WS_CAPTION)!=0),int(options.vsync),int(options.triple));
            auto file=fopen(("option-"+std::to_string(i)+".raw").c_str(),"wb");
            if(file) {
                fwrite(&width,4,1,file); fwrite(&height,4,1,file);
                fwrite(pixels,4,width*height,file); fclose(file);
                if((extraLiveProbe||getenv("RUSH_EXTRA_TRACE")) && (sonic_arm9_word(0x022c457c)&65535u)==0x0208u) {
                    const unsigned ex=sonic_arm9_word(0x0231f52c);
                    const unsigned task=ex>=0x02000000u && ex<0x023ff000u ? sonic_arm9_word(ex+8):0;
                    const unsigned update=task>=0x02000000u && task<0x023ffff0u ? sonic_arm9_word(task+8):0;
                    const unsigned prop=ex>=0x02000000u && ex<0x023ff000u ? sonic_arm9_word(ex+0x44):0;
                    const unsigned state=ex>=0x02000000u && ex<0x023ff000u ? sonic_arm9_word(ex+0x4c):0;
                    fprintf(stderr,"[EXTRA_TRACE] f=%u scene=%d routed=%d selected=%d extra=%08x task=%08x update=%08x prop=%08x state=%08x paused=%d\n",i,int(scene),nds_gpu2d_presented_main_screen(),lcd,ex,task,update,prop,state,int(stage_pause_active()));
                    if(extraSave && !extraSaved && update==0x022ff008u && i>=14460) {
                        std::string error;
                        extraSaved=nds_savestate_save_core("extra-battle.qa-state",extraIdentity,&error);
                        fprintf(stderr,"[EXTRA_QA] save %s: %s\n",extraSaved?"ok":"failed",error.c_str());
                    }
                    if(update==0x022ff008u && ex>=0x02000000u && ex<=0x023ff000u) {
                        const unsigned phase=sonic_arm9_word(ex+0x40u), actor=sonic_arm9_word(ex+0x3cu), hp=sonic_arm9_word(ex+0x308u);
                        fprintf(stderr,"[EXTRA_PHASE] f=%u phase=%u actor=%u hp=%u\n",i,phase,actor,hp);
                        if(getenv("RUSH_EXTRA_QA_SAVE_BLAZE") && !extraBlazeSaved && phase==1u && actor==1u && lcd==1) {
                            std::string error;
                            extraBlazeSaved=nds_savestate_save_core("extra-blaze.qa-state",extraIdentity,&error);
                            fprintf(stderr,"[EXTRA_QA] blaze checkpoint %s: %s\n",extraBlazeSaved?"ok":"failed",error.c_str());
                        }
                    }
                    for(int screen=0;screen<2;++screen) {
                        const auto name="extra-native-"+std::to_string(i)+"-"+std::to_string(screen)+".raw";
                        if(auto f=fopen(name.c_str(),"wb")) {
                            const int nw=256,nh=192; fwrite(&nw,4,1,f);fwrite(&nh,4,1,f);
                            fwrite(nds_gpu2d_framebuffer(screen),4,256*192,f);fclose(f);
                        }
                    }
                }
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
        if(!options.qol.active.retrySpecial&&!restartSpecialEnabled&&retry.checkpoint&&!retry.modal)retry.clear();
        if(((retryEnabled&&options.qol.active.retrySpecial)||restartSpecialEnabled)&&!options.visible&&!leaving) {
            const auto specialScene=view->guestScene();
            retry.observe(specialScene,sonic_arm9_word);
            if(retryEnabled&&options.qol.active.retrySpecial&&retry.shouldOffer(specialScene,sonic_arm9_word) && pixels && width>=256 && height>=192) {
                retry.open(pixels,width,height);
                cancelSpecialContact();specialPad.reset();specialIntro.reset();g_qol_moves_qa.suspendActiveHoverInput();g_qol_moves_qa.suspendStompPresentation();
                if(GetCapture()==window)ReleaseCapture();
                retryMouse.begin(width,height,retry.selected,bool(modern||screen));
                if(useHQ)rush_hd_ost_set_context(false);
                audio.pause();fallback.reset();
                pixels=retry.render(options.activeLanguage,options.font);
                menu=true;
            }
        }
        if(headlessMenu&&getenv("RUSH_QOL_RESTART_TRACE")&&(restartActEnabled||restartSpecialEnabled)&&i%30==0){
            const auto actor=sonic_arm9_word(0x0236ac60u);
            const auto zone=sonic_arm9_word(0x022c457cu)&65535u;
            const auto result=sonic_arm9_word(0x0231f5bcu);
            const bool special=scene==SonicScene::SpecialStagePlay;
            encore_restart::Ticket pause;
            const bool eligible=encore_restart::findPause(pause,special);
            fprintf(stderr,"[restart-trace] f=%u scene=%d zone=%04x mode=%u char=%u lives=%u clock=%u actor=%08x x=%d y=%d rings=%u chk24=%08x chk40=%08x pause=%d task=%08x work=%08x fail=%u success=%u cp=%d armed=%d\n",
                i,int(scene),zone,sonic_arm9_word(0x022c4570u),sonic_arm9_word(0x022c4560u)&255u,
                sonic_arm9_word(0x022c45a4u)&255u,sonic_arm9_word(0x022c4580u),actor,
                encore_restart::mem(actor,0x023ffc50u)?int(sonic_arm9_word(actor+16u)):0,
                encore_restart::mem(actor,0x023ffc50u)?int(sonic_arm9_word(actor+20u)):0,
                encore_restart::mem(actor,0x023ffc50u)?sonic_arm9_word(actor+0x3aeu)&65535u:0u,
                sonic_arm9_word(0x022c45b4u),sonic_arm9_word(0x022c45d0u),int(eligible),pause.task,pause.work,
                special&&encore_restart::mem(result,0x023ff428u)?sonic_arm9_word(result+0xbd0u):~0u,
                special&&encore_restart::mem(result,0x023ff428u)?sonic_arm9_word(result+0xbd4u):~0u,
                int(bool(retry.checkpoint)),int(retry.armed));
        }
        restartHintKind=0;
        if((restartActEnabled||restartSpecialEnabled)&&!options.visible&&!leaving&&!retry.modal&&
           !restartPrompt.modal&&!g_restart_act.busy()&&pixels&&width>=256&&height>=192&&stage_pause_active()){
            encore_restart::Ticket ticket;
            const bool special=scene==SonicScene::SpecialStagePlay;
            const bool eligible=encore_restart::findPause(ticket,special)&&
                (special?(restartSpecialEnabled&&retry.canPauseRestart(scene,sonic_arm9_word)):
                    restartActEnabled&&restartableScene(scene)&&!g_super_visual_qa.active()&&!g_super_transition_qa.active());
            if(eligible){
                static constexpr const wchar_t* actLabel[]={L"RESTART ACT",L"RECOMMENCER",L"AKT NEU STARTEN",L"RICOMINCIA ATTO",L"REINICIAR ACTO",L"アクトやり直し",L"REINICIAR ATO"};
                static constexpr const wchar_t* specialLabel[]={L"RESTART SPECIAL",L"RECOMMENCER DÉFI",L"SPEZIALSTAGE NEU",L"RIPROVA SPECIALE",L"REINICIAR ESPECIAL",L"スペシャルやり直し",L"REINICIAR ESPECIAL"};
                const auto names=inputMapping.badgeNames(!specialHasGamepad,specialPlaystation);
                const std::wstring caption=names[2]+L" "+(special?specialLabel:actLabel)[std::clamp(options.activeLanguage,0,6)];
                const auto mask=desktop::SpecialRetry::dialogMask(caption.c_str(),options.font,std::min(width-12,170),9);
                if(mask.w>0&&mask.h>0){
                    restartHint.assign(pixels,pixels+width*height);
                    const int x=(width-mask.w)/2,y=height-15;
                    for(int j=-2;j<mask.h+2;++j)for(int k=-3;k<mask.w+3;++k)restartHint[(y+j)*width+x+k]=0xff081031u;
                    for(int j=0;j<mask.h;++j)for(int k=0;k<mask.w;++k)if(mask.p[j*mask.w+k])restartHint[(y+j)*width+x+k]=0xffffffffu;
                    restartHintW=width;restartHintH=height;restartHintKind=special?2:1;
                    pixels=restartHint.data();
                }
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
        // Everything above drew the native picture. Give its visible 3D pixels
        // the renderer's extra samples only now, for the presenter alone.
        const bool hidden=lowSpec.hidden();
        livePicture=((expanded && !menu) || scene==SonicScene::BossBattle || scene==SonicScene::SpecialStagePlay) &&
                    !paused && !leaving && !options.visible && !stage_pause_active() && scene==lastPictureScene;
        lastPictureScene=scene;
        const uint32_t* shown=pixels;
        int density=1;
        if(!hidden && nds_gpu3d_internal_scale()>1) {
            int hx=0,hy=0;
            const auto hires=android_hires(expanded,hx,hy);
            if(hires.pixels) {
                if(!expanded) {
                    if(menu && view->carousel3D(hx,hy)) hx-=(hires.width-256)/2;
                    else { hx=(width-hires.width)/2; hy=(height-192)/2; }
                }
                if(const auto* fine=hires3d.compose(pixels,width,height,hires.pixels,hires.width,hires.scale,hires.master_bright,hx,hy)) {
                    shown=fine; density=hires.scale;
                }
            }
            if(hiresTrace && (i%60==0)) {
                fprintf(stderr,"[hires] f=%u scene=%d %dx%d raster=%d scale=%d opaque=%d shown=%d at=%d,%d\n",i,int(scene),width,height,hires.width,hires.scale,hires3d.opaque,hires3d.replaced,hx,hy);
                if(auto* f=fopen(("hires-"+std::to_string(i)+".raw").c_str(),"wb")) {
                    const int fw=width*density,fh=height*density;fwrite(&fw,4,1,f);fwrite(&fh,4,1,f);fwrite(shown,4,size_t(fw)*fh,f);fclose(f);
                }
            }
        }
        auto perfBeforePresent=perfLog||bench::on?Clock::now():Clock::time_point{};
        bool probe=!paced && expanded && replayTick==120;
        if(!hidden && modern && !modern->draw(shown,width,height,w,h,menu,lcdMode,probe,density)) presenterLost();
        if(captureResults && finished && !resultsStart && scene==SonicScene::Results) resultsStart=i;
        int introFrame=captureIntro && i>=1200 && i<=1610 ? i : 0;
        if(resultsStart && ((i-resultsStart>=60 && i-resultsStart<=160) || (i-resultsStart)%20==0)) introFrame=i;
        if(introFrame) fprintf(stderr,"intro %u %d %d %d %d %u\n",i,int(scene),width,height,int(menu),replayTick);
        if(!hidden && screen && !screen->draw(shown,width,height,w,h,menu,lcdMode,probe,introFrame,density)) {
            fprintf(stderr,"D3D11 failed, using GDI\n");
            screen.reset();
        }
        if(retry.modal)retryMouse.update(width,height,retry.selected,bool(modern||screen));
        if(!cutsceneSelftest && !headlessSweep && !hidden && !modern && !screen) present(shown,width,height,w,h,density);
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
        bootGuard.drew(i);
        if(bench::on && !bench::running) continue;
        if(bench::on) {
            const auto t=Clock::now();
            auto ms=[](auto a,auto b){return std::chrono::duration<float,std::milli>(b-a).count();};
            NdsGpu3dProfile gpu{}; nds_gpu3d_profile(&gpu); static uint64_t gpuLast=gpu.compute_readback_ns;
            bench::rows.push_back({ms(benchTop,t),ms(bench::last,t),ms(perfStart,perfAfterEmu),float(double(gpu.compute_readback_ns-gpuLast)/1e6),
                ms(perfAfterEmu,perfBeforePresent),ms(perfBeforePresent,t),uint8_t(!lowSpec.hidden())});
            gpuLast=gpu.compute_readback_ns; bench::last=t;
            if(static FILE* pictures=getenv("RUSH_BENCH_PICTURES")?fopen(getenv("RUSH_BENCH_PICTURES"),"w"):nullptr; pictures && !lowSpec.hidden())
                fprintf(pictures,"%u %dx%d %016llx\n",bench::age,width,height,(unsigned long long)bench::hash(pixels,size_t(width)*height*4));
        }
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
    bootGuard.done();
    if(timer) CloseHandle(timer);
    timeEndPeriod(1);
    modern.reset();
    DestroyWindow(window);
    return 0;
}

int main(int argc,char** argv) {
    if(encore_manual_qa::requested()){
        const char* conflict=encore_manual_qa::conflict();
        if(conflict||!(argc==1||(argc==2&&std::strcmp(argv[1],"game.nds")==0))){
            std::fprintf(stderr,"[SUPER_MANUAL_QA] refused incompatible fixture/arguments: %s\n",conflict?conflict:"not a normal game.nds launch");return 14;
        }
    }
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
    const bool portuguese=selectedLanguage==desktop::LanguageSetting::Portuguese;
    const bool japaneseScript=selectedLanguage==desktop::LanguageSetting::JapaneseScript;
    _putenv_s("RUSH_GAME_LANGUAGE",portuguese||japaneseScript?"en":desktop::LanguageSetting::codes[selectedLanguage]);
    _putenv_s("RUSH_JP_SCRIPT",japaneseScript?"1":"");
    // The local bank is supplied by the owner. No overlay in original languages.
    _putenv_s("RUSH_PTBR_ARCHIVE",portuguese?"talk_m_eng.ptbr.bb":"");
    _putenv_s("RUSH_VOICE_JP",desktop::VoiceSetting::read()?"1":"0");
    if(bench::parse(argc,argv)) {
        probeZone=bench::zone; probeSpecial=bench::special; probePinned=!bench::boss && !bench::special; argc=1;
    }
    paced=getenv("RUSH_PACED")!=nullptr;
    freopen("desktop.log","w",stderr);
    setvbuf(stderr,nullptr,_IONBF,0);
    if(encore_manual_qa::enabled())fprintf(stderr,"[SUPER_MANUAL_QA] private read-only eligibility; native progress is never set; real rings required\n");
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
    if(bench::on) { auto at=std::find(args.begin(),args.end(),"--save-path"); if(at!=args.end()) { if(std::next(at)==args.end()) return 62; at=args.erase(at); *at="--no-save"; } else if(std::find(args.begin(),args.end(),"--no-save")==args.end()) args.push_back("--no-save"); }
    if(cutsceneId) {
        for(auto& arg:args) if(arg=="rush.sav")arg="cutscene-qa.sav";
        // This session uses only the isolated cutscene-qa.sav.
    }
    std::vector<char*> params;
    for(auto& arg:args) params.push_back(arg.data());
    params.push_back(nullptr);
    int rc=nds_runner_main(int(args.size()),params.data());
    if(!rc && requestDetector && managedLauncher()) return 73;
    if(!rc && restartLanguage && managedLauncher()) return 74;
    if(!rc && restartLanguage) {
        wchar_t executable[32768]{};
        DWORD n=GetModuleFileNameW(nullptr,executable,32768);
        if(!n || n>=32768) return 1;
        STARTUPINFOW si{}; si.cb=sizeof(si); PROCESS_INFORMATION pi{};
        if(!CreateProcessW(executable,nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) {
            MessageBoxW(nullptr,desktop::locale_dialog(desktop::LanguageSetting::ui(selectedLanguage),true),desktop::locale_text(desktop::LanguageSetting::ui(selectedLanguage),7),MB_OK|MB_ICONINFORMATION);
            return 1;
        }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    return rc;
}
