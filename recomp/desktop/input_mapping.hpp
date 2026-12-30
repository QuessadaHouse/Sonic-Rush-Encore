#pragma once
#include <array>
#include <string>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <windows.h>
#include <xinput.h>
#include <SDL3/SDL.h>

namespace desktop {
struct ControlMapping {
    static constexpr unsigned count=12;
    inline static constexpr std::array<int,count> defaultKeys={'Z','X',VK_BACK,VK_RETURN,VK_RIGHT,VK_LEFT,VK_UP,VK_DOWN,'W','Q','A','S'};
    inline static constexpr std::array<int,count> defaultPad={0,1,2,3,4,5,6,7,8,9,10,11};
    inline static constexpr const wchar_t* logical[]={L"A",L"B",L"SELECT",L"START",L"RIGHT",L"LEFT",L"UP",L"DOWN",L"R",L"L",L"X",L"Y"};
    inline static constexpr const wchar_t* physical[]={L"A / Cross",L"B / Circle",L"Back / Share",L"Start / Options",L"D-pad Right",L"D-pad Left",L"D-pad Up",L"D-pad Down",L"RB / R1",L"LB / L1",L"X / Square",L"Y / Triangle"};
    inline static constexpr const wchar_t* padShort[]={L"A",L"B",L"SEL",L"STA",L"RT",L"LT",L"UP",L"DN",L"RB",L"LB",L"X",L"Y"};
    inline static constexpr const wchar_t* psShort[]={L"CR",L"CI",L"SH",L"OPT",L"RT",L"LT",L"UP",L"DN",L"R1",L"L1",L"SQ",L"TR"};
    std::array<int,count> keys=defaultKeys, pad=defaultPad;
    static bool allowedKey(int key) {
        return (key>='A' && key<='Z') || (key>='0' && key<='9') ||
            key==VK_BACK || key==VK_RETURN || key==VK_SPACE || key==VK_TAB ||
            (key>=VK_LEFT && key<=VK_DOWN) || (key>=VK_NUMPAD0 && key<=VK_NUMPAD9);
    }
    template<class Values> static bool unique(const Values& values) {
        for(unsigned i=0;i<count;i++) for(unsigned j=0;j<i;j++) if(values[i]==values[j])return false;
        return true;
    }
    bool valid() const {
        if(!unique(keys)||!unique(pad))return false;
        for(int k:keys) if(!allowedKey(k))return false;
        for(int p:pad) if(p<0||p>=int(count))return false;
        return true;
    }
    static std::wstring keyName(int k,bool brief=false) {
        if((k>='A'&&k<='Z')||(k>='0'&&k<='9'))return std::wstring(1,wchar_t(k));
        if(k>=VK_NUMPAD0&&k<=VK_NUMPAD9)return (brief?L"N":L"Numpad ")+std::to_wstring(k-VK_NUMPAD0);
        switch(k){
            case VK_BACK:return brief?L"BK":L"Backspace";
            case VK_RETURN:return brief?L"ENT":L"Enter";
            case VK_SPACE:return brief?L"SPC":L"Space";
            case VK_TAB:return L"TAB";
            case VK_LEFT:return brief?L"LT":L"Left";
            case VK_RIGHT:return brief?L"RT":L"Right";
            case VK_UP:return brief?L"UP":L"Up";
            case VK_DOWN:return brief?L"DN":L"Down";
            default:return L"?";
        }
    }
    bool read(const char* path="controls.cfg") {
        auto* f=fopen(path,"r");if(!f)return false;
        ControlMapping parsed;
        char magic[8]{};
        bool ok=fscanf(f,"%7s",magic)==1 && !strcmp(magic,"v1");
        for(auto& k:parsed.keys)ok=ok&&fscanf(f,"%d",&k)==1;
        for(auto& p:parsed.pad)ok=ok&&fscanf(f,"%d",&p)==1;
        char extra;ok=ok&&fscanf(f," %c",&extra)==EOF&&parsed.valid();
        fclose(f);
        if(ok)*this=parsed;
        return ok;
    }
    bool write(const char* path="controls.cfg") const {
        if(!valid())return false;
        const std::string tmp=std::string(path)+".tmp";
        auto* f=fopen(tmp.c_str(),"w");if(!f)return false;
        bool ok=fprintf(f,"v1\n")>0;
        for(int k:keys)ok=(fprintf(f,"%d ",k)>0)&&ok;
        ok=(fprintf(f,"\n")>0)&&ok;
        for(int p:pad)ok=(fprintf(f,"%d ",p)>0)&&ok;
        ok=(fprintf(f,"\n")>0)&&ok;
        const bool closed=fclose(f)==0;
        if(ok&&closed&&MoveFileExA(tmp.c_str(),path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileA(tmp.c_str());
        return false;
    }
    template<class KeyDown> unsigned keyboardMask(KeyDown down) const {
        unsigned result=0;
        for(unsigned i=0;i<count;i++)if(down(keys[i]))result|=1u<<i;
        return result;
    }
    unsigned padMask(unsigned physicalBits) const {
        unsigned result=0;
        for(unsigned i=0;i<count;i++)if(physicalBits&(1u<<pad[i]))result|=1u<<i;
        return result;
    }
    std::array<std::wstring,4> badgeNames(bool keyboard,bool ps) const {
        std::array<std::wstring,4> labels;
        static constexpr int face[]={0,1,10,11};
        for(unsigned i=0;i<4;i++)labels[i]=keyboard?keyName(keys[face[i]],true):(ps?psShort:padShort)[pad[face[i]]];
        return labels;
    }
};
// SDL uses positional buttons independently of the controller's artwork.
// Keep the direct XInput path for an already selected Xbox-compatible pad,
// and use SDL for native non-XInput pads (e.g. mapped PlayStation gamepads).
struct PadState {
    unsigned physical=0;
    int x=0,y=0,trigger=0;
    bool leftStick=false,rightStick=false,ps=false;
};
struct SDLGamepad {
    SDL_Gamepad* pad=nullptr;
    bool attempted=false,initialized=false;
    ~SDLGamepad(){if(pad)SDL_CloseGamepad(pad);if(initialized)SDL_QuitSubSystem(SDL_INIT_GAMEPAD);}
    bool poll(PadState& out) {
        if(!attempted){
            attempted=true;
            // Win32 owns the visible HWND (not always an SDL window). The host
            // main loop has its own foreground gate, so poll SDL in that window.
            SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
            initialized=SDL_InitSubSystem(SDL_INIT_GAMEPAD);
            if(initialized){SDL_SetGamepadEventsEnabled(false);SDL_SetJoystickEventsEnabled(false);}
            else fprintf(stderr,"[input] SDL gamepad init unavailable: %s\n",SDL_GetError());
        }
        if(!initialized)return false;
        SDL_UpdateGamepads();
        if(pad&&!SDL_GamepadConnected(pad)){SDL_CloseGamepad(pad);pad=nullptr;}
        if(!pad) {
            int count=0;SDL_JoystickID* ids=SDL_GetGamepads(&count);
            for(int i=0;ids&&i<count&&!pad;i++)pad=SDL_OpenGamepad(ids[i]);
            SDL_free(ids);
            if(pad)fprintf(stderr,"[input] SDL controller: %s\n",SDL_GetGamepadName(pad)?SDL_GetGamepadName(pad):"unknown");
        }
        if(!pad)return false;
        static constexpr SDL_GamepadButton order[]={SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_BACK,SDL_GAMEPAD_BUTTON_START,
          SDL_GAMEPAD_BUTTON_DPAD_RIGHT,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,
          SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_NORTH};
        out={};
        for(unsigned i=0;i<12;i++)if(SDL_GetGamepadButton(pad,order[i]))out.physical|=1u<<i;
        out.x=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTX);
        out.y=-int(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTY)); // XInput Y is inverted relative to SDL.
        out.leftStick=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_LEFT_STICK);
        out.rightStick=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_RIGHT_STICK);
        out.trigger=(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)>16384)-(SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)>16384);
        const auto type=SDL_GetGamepadType(pad);
        out.ps=type==SDL_GAMEPAD_TYPE_PS3||type==SDL_GAMEPAD_TYPE_PS4||type==SDL_GAMEPAD_TYPE_PS5;
        return true;
    }
};
inline const wchar_t* controlText(int lang,int line){
    static constexpr const wchar_t* text[][7]={
      {L"CONTROLS",L"COMMANDES",L"STEUERUNG",L"COMANDI",L"CONTROLES",L"\u64cd\u4f5c",L"CONTROLES"},
      {L"CONFIGURE",L"CONFIGURER",L"EINSTELLEN",L"CONFIGURA",L"CONFIGURAR",L"\u8a2d\u5b9a",L"CONFIGURAR"},
      {L"Keyboard",L"Clavier",L"Tastatur",L"Tastiera",L"Teclado",L"\u30ad\u30fc\u30dc\u30fc\u30c9",L"Teclado"},
      {L"Controller",L"Manette",L"Controller",L"Controller",L"Mando",L"\u30b3\u30f3\u30c8\u30ed\u30fc\u30e9\u30fc",L"Controle"},
      {L"Save",L"Enregistrer",L"Speichern",L"Salva",L"Guardar",L"\u4fdd\u5b58",L"Salvar"},
      {L"Reset defaults",L"Par d\u00e9faut",L"Standard",L"Ripristina",L"Restablecer",L"\u521d\u671f\u8a2d\u5b9a",L"Restaurar padr\u00e3o"},
      {L"Cancel",L"Annuler",L"Abbrechen",L"Annulla",L"Cancelar",L"\u30ad\u30e3\u30f3\u30bb\u30eb",L"Cancelar"},
      {L"Each key and controller button must be used only once.",L"Chaque touche ou bouton doit \u00eatre unique.",L"Jede Taste darf nur einmal belegt sein.",L"Ogni tasto deve essere unico.",L"Cada tecla y bot\u00f3n debe ser \u00fanico.",L"\u30ad\u30fc\u3084\u30dc\u30bf\u30f3\u306f\u91cd\u8907\u3067\u304d\u307e\u305b\u3093\u3002",L"Cada tecla e bot\u00e3o deve ser usado apenas uma vez."},
      {L"Could not save controls.cfg.",L"Impossible d'enregistrer controls.cfg.",L"controls.cfg konnte nicht gespeichert werden.",L"Impossibile salvare controls.cfg.",L"No se pudo guardar controls.cfg.",L"controls.cfg \u3092\u4fdd\u5b58\u3067\u304d\u307e\u305b\u3093\u3002",L"N\u00e3o foi poss\u00edvel salvar controls.cfg."},
      {L"Left stick: movement. Triggers/stick clicks and F1-F4 stay fixed.",L"Stick gauche : d\u00e9placement. G\u00e2chettes, clics et F1-F4 fixes.",L"Linker Stick: Bewegung. Trigger, Stick-Klicks und F1-F4 bleiben fest.",L"Stick sinistro: movimento. Grilletti, clic e F1-F4 fissi.",L"Palanca izquierda: movimiento. Gatillos, clics y F1-F4 fijos.",L"\u5de6\u30b9\u30c6\u30a3\u30c3\u30af\uff1a\u79fb\u52d5\u3002\u30c8\u30ea\u30ac\u30fc\u3001\u30af\u30ea\u30c3\u30af\u3001F1-F4\u56fa\u5b9a\u3002",L"Anal\u00f3gico esquerdo: movimento. Gatilhos, cliques e F1-F4 fixos."}
    };
    return text[line][lang>=0&&lang<7?lang:0];
}
class ControlDialog {
    static constexpr int saveId=101,resetId=102,cancelId=103;
    ControlMapping& current;
    ControlMapping staged;
    int lang;
    HWND hwnd=nullptr;
    std::array<HWND,12> keyCombos{},padCombos{};
    bool changed=false;
    static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
        auto* self=reinterpret_cast<ControlDialog*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            self=static_cast<ControlDialog*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->hwnd=h;
        }
        if(!self)return DefWindowProcW(h,m,w,l);
        if(m==WM_COMMAND&&HIWORD(w)==BN_CLICKED){
            switch(LOWORD(w)){
                case saveId:self->save(); return 0;
                case resetId:self->staged=ControlMapping{};self->select();return 0;
                case cancelId:DestroyWindow(h);return 0;
            }
        }
        if(m==WM_CLOSE){DestroyWindow(h);return 0;}
        if(m==WM_DESTROY){self->hwnd=nullptr;return 0;}
        return DefWindowProcW(h,m,w,l);
    }
    HWND add(const wchar_t* name,const wchar_t* cls,DWORD style,int x,int y,int w,int h,int id=0){
        HWND c=CreateWindowExW(0,cls,name,WS_CHILD|WS_VISIBLE|style,x,y,w,h,hwnd,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        if(c)SendMessageW(c,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
        return c;
    }
    void fill(HWND combo,const std::wstring& label,int value){
        auto n=SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if(n!=CB_ERR&&n!=CB_ERRSPACE)SendMessageW(combo,CB_SETITEMDATA,n,value);
    }
    void choose(HWND combo,int value){
        const auto total=SendMessageW(combo,CB_GETCOUNT,0,0);
        for(int n=0;n<total;n++)if(SendMessageW(combo,CB_GETITEMDATA,n,0)==value){SendMessageW(combo,CB_SETCURSEL,n,0);break;}
    }
    void select(){for(unsigned i=0;i<12;i++){choose(keyCombos[i],staged.keys[i]);choose(padCombos[i],staged.pad[i]);}}
    void save(){
        for(unsigned i=0;i<12;i++){
            staged.keys[i]=int(SendMessageW(keyCombos[i],CB_GETITEMDATA,SendMessageW(keyCombos[i],CB_GETCURSEL,0,0),0));
            staged.pad[i]=int(SendMessageW(padCombos[i],CB_GETITEMDATA,SendMessageW(padCombos[i],CB_GETCURSEL,0,0),0));
        }
        if(!staged.valid()){MessageBoxW(hwnd,controlText(lang,7),controlText(lang,0),MB_OK|MB_ICONWARNING);return;}
        if(!staged.write()){MessageBoxW(hwnd,controlText(lang,8),controlText(lang,0),MB_OK|MB_ICONERROR);return;}
        current=staged;changed=true;DestroyWindow(hwnd);
    }
public:
    ControlDialog(ControlMapping& settings,int language):current(settings),staged(settings),lang(language){}
    bool show(HWND owner){
        WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);
        wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));wc.hbrBackground=HBRUSH(COLOR_BTNFACE+1);wc.lpszClassName=L"EncoreControls";
        if(!RegisterClassExW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
        constexpr int width=530,height=480;
        RECT rect{0,0,width,height};AdjustWindowRectEx(&rect,WS_CAPTION|WS_SYSMENU,FALSE,WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT);
        RECT r{};GetWindowRect(owner,&r);
        int ww=rect.right-rect.left,hh=rect.bottom-rect.top;
        MONITORINFO mon{};mon.cbSize=sizeof(mon);
        GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mon);
        int x=std::max(mon.rcWork.left,std::min(mon.rcWork.right-ww,(r.left+r.right-ww)/2));
        int y=std::max(mon.rcWork.top,std::min(mon.rcWork.bottom-hh,(r.top+r.bottom-hh)/2));
        hwnd=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,wc.lpszClassName,controlText(lang,0),WS_POPUP|WS_CAPTION|WS_SYSMENU,
              x,y,ww,hh,owner,nullptr,wc.hInstance,this);
        if(!hwnd)return false;
        add(controlText(lang,2),L"STATIC",0,125,9,139,22);
        add(controlText(lang,3),L"STATIC",0,288,9,205,22);
        for(unsigned i=0;i<12;i++){
            int y=30+int(i)*32;
            add(ControlMapping::logical[i],L"STATIC",0,12,y+4,105,23);
            keyCombos[i]=add(L"",L"COMBOBOX",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL,125,y,145,200);
            padCombos[i]=add(L"",L"COMBOBOX",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL,288,y,225,200);
            for(int k=1;k<256;k++)if(ControlMapping::allowedKey(k))fill(keyCombos[i],ControlMapping::keyName(k),k);
            for(unsigned j=0;j<12;j++)fill(padCombos[i],ControlMapping::physical[j],int(j));
        }
        add(controlText(lang,9),L"STATIC",0,12,419,506,23);
        add(controlText(lang,4),L"BUTTON",BS_DEFPUSHBUTTON|WS_TABSTOP,12,448,115,27,saveId);
        add(controlText(lang,5),L"BUTTON",BS_PUSHBUTTON|WS_TABSTOP,139,448,195,27,resetId);
        add(controlText(lang,6),L"BUTTON",BS_PUSHBUTTON|WS_TABSTOP,347,448,166,27,cancelId);
        select();EnableWindow(owner,FALSE);ShowWindow(hwnd,SW_SHOW);SetFocus(keyCombos[0]);
        MSG msg{};
        while(hwnd){
            const int ret=GetMessageW(&msg,nullptr,0,0);
            if(ret<=0){DestroyWindow(hwnd);if(ret==0)PostQuitMessage(int(msg.wParam));break;}
            if(msg.message==WM_KEYDOWN && msg.wParam==VK_ESCAPE){DestroyWindow(hwnd);break;}
            if(!IsDialogMessageW(hwnd,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        EnableWindow(owner,TRUE);SetForegroundWindow(owner);SetFocus(owner);
        return changed;
    }
};
}
