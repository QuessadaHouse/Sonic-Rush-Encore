#pragma once
#include <string>
#include <map>
#include <cwchar>
namespace desktop {
struct LocalizedMask { int w=0,h=0;std::vector<unsigned char> p; };

struct PixelGlyph {wchar_t ch;int w;unsigned char rows[7];};
inline const PixelGlyph* pixel_glyph(wchar_t c) {
 static constexpr PixelGlyph table[]={{65,4,{6,9,9,15,9,9,9}},{66,4,{14,9,9,14,9,9,14}},{67,4,{7,8,8,8,8,8,7}},{68,4,{14,9,9,9,9,9,14}},{69,4,{15,8,8,14,8,8,15}},{70,4,{15,8,8,14,8,8,8}},{71,4,{7,8,8,11,9,9,7}},{72,4,{9,9,9,15,9,9,9}},{73,1,{1,1,1,1,1,1,1}},{74,4,{3,1,1,1,1,9,6}},{75,4,{9,10,12,8,12,10,9}},{76,4,{8,8,8,8,8,8,15}},{77,5,{17,27,21,21,17,17,17}},{78,4,{9,13,13,11,11,9,9}},{79,4,{6,9,9,9,9,9,6}},{80,4,{14,9,9,14,8,8,8}},{81,4,{6,9,9,9,9,10,5}},{82,4,{14,9,9,14,10,9,9}},{83,4,{7,8,8,6,1,1,14}},{84,5,{31,4,4,4,4,4,4}},{85,4,{9,9,9,9,9,9,6}},{86,5,{17,17,17,10,10,4,4}},{87,5,{17,17,21,21,21,27,17}},{88,4,{9,9,6,6,6,9,9}},{89,4,{9,9,6,6,2,2,2}},{90,4,{15,1,2,2,4,8,15}},{32,2,{0,0,0,0,0,0,0}},{48,4,{6,9,9,9,9,9,6}},{49,3,{2,6,2,2,2,2,7}},{50,4,{6,9,1,2,4,8,15}},{51,4,{14,1,1,6,1,1,14}},{52,4,{9,9,9,15,1,1,1}},{53,4,{15,8,8,14,1,1,14}},{54,4,{6,8,8,14,9,9,6}},{55,4,{15,1,2,2,4,4,8}},{46,1,{0,0,0,0,0,0,1}},{47,4,{1,1,2,2,4,8,8}},{57,4,{6,9,9,7,1,1,6}},{58,1,{0,1,0,0,1,0,0}},{33,1,{1,1,1,1,1,0,1}},{40,2,{1,2,2,2,2,2,1}},{41,2,{2,1,1,1,1,1,2}},{63,4,{6,9,1,2,2,0,2}},{56,4,{6,9,9,6,9,9,6}},{45,3,{0,0,0,7,0,0,0}},{39,1,{1,1,0,0,0,0,0}},{37,5,{17,2,4,4,8,16,17}},{38,4,{6,9,10,4,10,9,7}},};
 for(const auto& g:table){if(g.ch==c)return &g;} return nullptr;
}
inline wchar_t fold_accent(wchar_t c,int& a){a=0;switch(c){case 193:a=1;return 65;case 192:a=2;return 65;case 194:a=3;return 65;case 195:a=4;return 65;case 196:a=5;return 65;case 201:a=1;return 69;case 200:a=2;return 69;case 202:a=3;return 69;case 203:a=5;return 69;case 205:a=1;return 73;case 204:a=2;return 73;case 206:a=3;return 73;case 207:a=5;return 73;case 211:a=1;return 79;case 210:a=2;return 79;case 212:a=3;return 79;case 213:a=4;return 79;case 214:a=5;return 79;case 218:a=1;return 85;case 217:a=2;return 85;case 219:a=3;return 85;case 220:a=5;return 85;case 199:a=6;return 67;case 209:a=4;return 78;case 191:a=0;return 63;case 161:a=0;return 33;default:return c;}}
inline LocalizedMask pixel_mask(const wchar_t* text,int maxW,int maxH) {
 struct Item{const PixelGlyph* g;int a;};std::vector<Item> glyphs;
 int width=0,top=0,bottom=0;
 for(auto c=text;*c;c++){int a;const auto g=pixel_glyph(fold_accent(*c,a));if(!g)return {};
   glyphs.push_back({g,a});width+=g->w+1;if(a>0&&a<6)top=2;if(a==6)bottom=1;}
 if(glyphs.empty())return {}; --width;
 int height=std::min(maxH,7+top+bottom);if(height<7)return {};
 int actualTop=std::min(top,std::max(0,height-7-bottom));
 LocalizedMask m;m.w=width;m.h=height;m.p.assign(width*height,0);
 auto put=[&](int x,int y){if(x>=0&&x<width&&y>=0&&y<height)m.p[y*width+x]=1;};
 int pen=0;
 for(auto item:glyphs){
  auto g=item.g;for(int y=0;y<7;y++)for(int x=0;x<g->w;x++)if(g->rows[y]&(1u<<(g->w-1-x)))put(pen+x,actualTop+y);
  int mid=pen+g->w/2;
  if(actualTop>0){
   if(item.a==1){put(mid,actualTop-1);put(mid+1,actualTop-2);}
   if(item.a==2){put(mid,actualTop-1);put(mid-1,actualTop-2);}
   if(item.a==3||item.a==4){put(mid-1,actualTop-1);put(mid,actualTop-2);put(mid+1,actualTop-1);}
   if(item.a==5){put(mid-1,actualTop-1);put(mid+1,actualTop-1);}
  }
  if(item.a==6)put(mid,actualTop+7);
  pen+=g->w+1;
 }
 if(m.w<=maxW)return m;
 LocalizedMask out;out.w=maxW;out.h=m.h;out.p.resize(out.w*out.h);
 for(int y=0;y<out.h;y++)for(int x=0;x<out.w;x++)out.p[y*out.w+x]=m.p[y*m.w+std::min(m.w-1,(2*x+1)*m.w/(2*out.w))];
 return out;
}

// Windows rasterizes translated labels once, at startup, including Japanese glyphs.
inline LocalizedMask localized_mask(const wchar_t* text,int maxW,int maxH) {
    auto latin=pixel_mask(text,maxW,maxH);if(latin.w)return latin;
    constexpr int W=512,H=40;
    HDC dc=CreateCompatibleDC(nullptr);if(!dc)return {};
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=W;info.bmiHeader.biHeight=-H;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bmp||!bits){if(bmp)DeleteObject(bmp);DeleteDC(dc);return {};}
    auto oldBmp=SelectObject(dc,bmp);
    HFONT font=CreateFontW(-12,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,DEFAULT_PITCH,L"MS Gothic");
    auto oldFont=SelectObject(dc,font);
    PatBlt(dc,0,0,W,H,BLACKNESS);SetTextColor(dc,RGB(255,255,255));SetBkMode(dc,TRANSPARENT);
    TextOutW(dc,1,1,text,int(wcslen(text)));GdiFlush();
    auto pixels=static_cast<uint32_t*>(bits);
    int x1=W,y1=H,x2=0,y2=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(pixels[y*W+x]&0xffffff){x1=std::min(x1,x);y1=std::min(y1,y);x2=std::max(x2,x+1);y2=std::max(y2,y+1);}
    LocalizedMask m;
    if(x2>x1&&y2>y1){
        int rw=x2-x1,rh=y2-y1;m.h=std::min(maxH,rh);m.w=std::max(1,std::min(maxW,(rw*m.h+rh/2)/rh));m.p.resize(m.w*m.h);
        for(int y=0;y<m.h;y++)for(int x=0;x<m.w;x++){
            int sx=x1+x*rw/m.w,sy=y1+y*rh/m.h;
            // Preserve thin strokes when downsampling glyphs to DS size.
            int ex=x1+std::max(x*rw/m.w+1,(x+1)*rw/m.w),ey=y1+std::max(y*rh/m.h+1,(y+1)*rh/m.h);
            int ink=0,total=0;for(int yy=sy;yy<std::min(ey,y2);yy++)for(int xx=sx;xx<std::min(ex,x2);xx++){++total;ink+=(pixels[yy*W+xx]&0xffffff)!=0;}
            m.p[y*m.w+x]=total && ink*2>=total;
        }
    }
    SelectObject(dc,oldFont);DeleteObject(font);SelectObject(dc,oldBmp);DeleteObject(bmp);DeleteDC(dc);return m;
}
inline const wchar_t* locale_text(int lang,int key) {
    // Order is exactly LanguageSetting::codes: en/fr/de/it/es/ja/pt-BR.
    static constexpr const wchar_t* t[][7]={
      {L"LCD",L"LCD",L"LCD",L"LCD",L"LCD",L"液晶",L"LCD"},
      {L"CAMERA",L"CAMÉRA",L"KAMERA",L"CAMERA",L"CÁMARA",L"カメラ",L"CÂMERA"},
      {L"ZOOM",L"ZOOM",L"ZOOM",L"ZOOM",L"ZOOM",L"ズーム",L"ZOOM"},
      {L"BOSS ZOOM",L"ZOOM BOSS",L"BOSS-ZOOM",L"ZOOM BOSS",L"ZOOM JEFE",L"ボスズーム",L"ZOOM CHEFE"},
      {L"VOLUME",L"VOLUME",L"LAUTST.",L"VOLUME",L"VOLUMEN",L"音量",L"VOLUME"},
      {L"STICK",L"STICK",L"STICK",L"STICK",L"PALANCA",L"スティック",L"ANALÓGICO"},
      {L"RETICLE",L"VISEUR",L"VISIER",L"MIRINO",L"MIRA",L"照準",L"MIRA"},
      {L"LANGUAGE",L"LANGUE",L"SPRACHE",L"LINGUA",L"IDIOMA",L"言語",L"IDIOMA"},
      {L"RESOLUTION",L"RÉSOLUTION",L"AUFLÖSUNG",L"RISOLUZ.",L"RESOLUCIÓN",L"解像度",L"RESOLUÇÃO"},
      {L"BACKEND",L"API GRAPHIQUE",L"GRAFIK-API",L"API GRAFICA",L"API GRÁFICA",L"描画API",L"API GRÁFICA"},
      {L"MODE",L"MODE",L"MODUS",L"MODALITÀ",L"MODO",L"画面モード",L"MODO"},
      {L"VSYNC",L"VSYNC",L"VSYNC",L"VSYNC",L"VSYNC",L"垂直同期",L"VSYNC"},
      {L"BUFFER",L"TAMPON",L"PUFFER",L"BUFFER",L"BÚFER",L"バッファ",L"BUFFER"},
      {L"DISPLAY",L"AFFICHAGE",L"ANZEIGE",L"SCHERMO",L"PANTALLA",L"画面設定",L"VÍDEO"},
      {L"OFF",L"NON",L"AUS",L"NO",L"NO",L"オフ",L"NÃO"},
      {L"ON",L"OUI",L"AN",L"SÌ",L"SÍ",L"オン",L"SIM"},
      {L"ADAPT",L"ADAPTÉ",L"ADAPTIV",L"ADATTA",L"ADAPT.",L"自動",L"ADAPT."},
      {L"CENTER",L"CENTRÉ",L"MITTE",L"CENTRO",L"CENTRO",L"中央",L"CENTRO"},
      {L"NORMAL",L"NORMAL",L"NORMAL",L"NORMALE",L"NORMAL",L"標準",L"NORMAL"},
      {L"LOW",L"FAIBLE",L"NIEDRIG",L"BASSO",L"BAJO",L"低",L"BAIXO"},
      {L"HIGH",L"ÉLEVÉ",L"HOCH",L"ALTO",L"ALTO",L"高",L"ALTO"},
      {L"WINDOWED",L"FENÊTRE",L"FENSTER",L"FINESTRA",L"VENTANA",L"ウィンドウ",L"JANELA"},
      {L"BORDERLESS",L"SANS BORD",L"RANDLOS",L"SENZA BORDI",L"SIN BORDES",L"枠なし",L"SEM BORDAS"},
      {L"FULLSCREEN",L"PLEIN ÉCRAN",L"VOLLBILD",L"SCHERMO INT.",L"PANTALLA COMP.",L"全画面",L"TELA CHEIA"},
      {L"DOUBLE",L"DOUBLE",L"DOPPELT",L"DOPPIO",L"DOBLE",L"ダブル",L"DUPLO"},
      {L"TRIPLE",L"TRIPLE",L"DREIFACH",L"TRIPLO",L"TRIPLE",L"トリプル",L"TRIPLO"},
      {L"OPEN",L"OUVRIR",L"ÖFFNEN",L"APRI",L"ABRIR",L"開く",L"ABRIR"},
      {L"DESKTOP",L"BUREAU",L"DESKTOP",L"DESKTOP",L"ESCRITORIO",L"デスクトップ",L"DESKTOP"},
      {L"OPTIONS",L"OPTIONS",L"OPTIONEN",L"OPZIONI",L"OPCIONES",L"オプション",L"OPÇÕES"},
      {L"CHANGE THE LCD GRID",L"RÉGLER LA GRILLE LCD",L"LCD-RASTER ÄNDERN",L"REGOLA GRIGLIA LCD",L"AJUSTAR CUADRÍCULA LCD",L"液晶の格子を変更",L"AJUSTAR GRADE LCD"},
      {L"CHANGE CAMERA FRAMING",L"RÉGLER LE CADRAGE",L"KAMERAAUSSCHNITT ÄNDERN",L"REGOLA INQUADRATURA",L"AJUSTAR ENCUADRE",L"カメラの構図を変更",L"AJUSTAR ENQUADRAMENTO"},
      {L"SHOW MORE OR LESS TERRAIN",L"VOIR PLUS OU MOINS DE TERRAIN",L"MEHR ODER WENIGER GELÄNDE",L"MOSTRA PIÙ O MENO SCENARIO",L"MOSTRAR MÁS O MENOS TERRENO",L"表示範囲を調整",L"MOSTRAR MAIS OU MENOS CENÁRIO"},
      {L"SHOW MORE OF THE BOSS ARENA",L"ÉLARGIR LA ZONE DU BOSS",L"BOSSARENA VERGRÖSSERN",L"AMPLIA ARENA BOSS",L"AMPLIAR ZONA DEL JEFE",L"ボス戦の表示範囲",L"AMPLIAR A ARENA DO CHEFE"},
      {L"SET THE GAME VOLUME",L"RÉGLER LE VOLUME",L"SPIELLAUTSTÄRKE ÄNDERN",L"REGOLA IL VOLUME",L"AJUSTAR VOLUMEN",L"ゲームの音量を調整",L"AJUSTAR VOLUME DO JOGO"},
      {L"SET THE ANALOG STICK DEAD ZONE",L"RÉGLER LA ZONE MORTE",L"STICK-TOTZONE ÄNDERN",L"REGOLA ZONA MORTA",L"AJUSTAR ZONA MUERTA",L"スティックのデッドゾーン",L"AJUSTAR ZONA MORTA DO ANALÓGICO"},
      {L"MARK HOMING ATTACK TARGETS",L"MARQUER LES CIBLES",L"ANGRIFFSZIELE MARKIEREN",L"INDICA I BERSAGLI",L"MARCAR OBJETIVOS",L"ホーミング攻撃の照準",L"MARCAR ALVOS DO HOMING ATTACK"},
      {L"PRESS A TO APPLY AND RESTART",L"A POUR APPLIQUER ET REDÉMARRER",L"A: ÜBERNEHMEN UND NEUSTART",L"A PER APPLICARE E RIAVVIARE",L"A PARA APLICAR Y REINICIAR",L"Aで適用して再起動",L"APERTE A PARA APLICAR E REINICIAR"},
      {L"FULLSCREEN USES DESKTOP SIZE",L"PLEIN ÉCRAN: TAILLE DU BUREAU",L"VOLLBILD: DESKTOPGRÖSSE",L"INTERO: DIMENSIONI DESKTOP",L"COMPLETA: TAMAÑO ESCRITORIO",L"全画面はデスクトップ解像度",L"TELA CHEIA USA A RESOLUÇÃO DO PC"},
      {L"CHANGE WINDOW SIZE",L"RÉGLER LA TAILLE DE FENÊTRE",L"FENSTERGRÖSSE ÄNDERN",L"REGOLA DIMENSIONE FINESTRA",L"AJUSTAR TAMAÑO DE VENTANA",L"ウィンドウサイズを変更",L"AJUSTAR TAMANHO DA JANELA"},
      {L"CHANGE GRAPHICS BACKEND",L"CHANGER L'API GRAPHIQUE",L"GRAFIK-API ÄNDERN",L"CAMBIA API GRAFICA",L"CAMBIAR API GRÁFICA",L"描画APIを変更",L"ALTERAR API GRÁFICA"},
      {L"CHANGE WINDOW MODE",L"CHANGER LE MODE D'AFFICHAGE",L"ANZEIGEMODUS ÄNDERN",L"CAMBIA MODALITÀ SCHERMO",L"CAMBIAR MODO DE PANTALLA",L"画面モードを変更",L"ALTERAR MODO DE JANELA"},
      {L"SYNC TO THE MONITOR",L"SYNCHRONISER À L'ÉCRAN",L"MIT MONITOR SYNCHRONISIEREN",L"SINCRONIZZA AL MONITOR",L"SINCRONIZAR CON EL MONITOR",L"モニターと同期",L"SINCRONIZAR COM O MONITOR"},
      {L"TRIPLE CAN ADD INPUT DELAY",L"TRIPLE: LATENCE POSSIBLE",L"DREIFACH: EINGABEVERZÖGERUNG",L"TRIPLO: POSSIBILE RITARDO",L"TRIPLE: POSIBLE RETARDO",L"トリプルは遅延の可能性",L"TRIPLO PODE AUMENTAR A LATÊNCIA"},
      {L"OPEN DISPLAY SETTINGS",L"OUVRIR LES PARAMÈTRES D'ÉCRAN",L"ANZEIGEOPTIONEN ÖFFNEN",L"APRI IMPOSTAZIONI SCHERMO",L"ABRIR CONFIGURACIÓN DE PANTALLA",L"画面設定を開く",L"ABRIR CONFIGURAÇÕES DE VÍDEO"},
      {L"CANNOT SAVE SETTINGS",L"IMPOSSIBLE D'ENREGISTRER",L"SPEICHERN NICHT MÖGLICH",L"IMPOSSIBILE SALVARE",L"NO SE PUDO GUARDAR",L"設定を保存できません",L"NÃO FOI POSSÍVEL SALVAR"},
      {L"MODE UNAVAILABLE",L"MODE INDISPONIBLE",L"MODUS NICHT VERFÜGBAR",L"MODALITÀ NON DISPONIBILE",L"MODO NO DISPONIBLE",L"モードを利用できません",L"MODO INDISPONÍVEL"},
      {L"DISPLAY SETTING UNAVAILABLE",L"RÉGLAGE D'ÉCRAN INDISPONIBLE",L"ANZEIGEOPTION NICHT VERFÜGBAR",L"IMPOSTAZIONE NON DISPONIBILE",L"AJUSTE DE PANTALLA NO DISPONIBLE",L"画面設定を利用できません",L"CONFIGURAÇÃO INDISPONÍVEL"},
      {L"MUSIC",L"MUSIQUE",L"MUSIK",L"MUSICA",L"MÚSICA",L"BGM",L"TRILHA"},
      {L"VANILLA",L"VANILLA",L"VANILLA",L"VANILLA",L"VANILLA",L"VANILLA",L"VANILLA"},
      {L"CD AUDIO",L"CD AUDIO",L"CD AUDIO",L"CD AUDIO",L"CD AUDIO",L"CD AUDIO",L"CD AUDIO"},
      {L"ORIGINAL OR CD AUDIO",L"MUSIQUE ORIGINALE OU CD",L"ORIGINAL ODER CD-AUDIO",L"MUSICA ORIGINALE O CD",L"MÚSICA ORIGINAL O CD",L"オリジナルBGMまたはCD音質",L"TRILHA ORIGINAL OU CD AUDIO"},
      {L"CD AUDIO PACK NOT AVAILABLE",L"PACK AUDIO CD INDISPONIBLE",L"CD-AUDIOPAKET NICHT VERFÜGBAR",L"PACCHETTO AUDIO CD NON DISPONIBILE",L"PAQUETE DE AUDIO CD NO DISPONIBLE",L"CD音源パックがありません",L"PACOTE DE AUDIO CD NÃO DISPONÍVEL"},
      {L"A TO APPLY AND RESTART",L"A POUR APPLIQUER ET REDÉMARRER",L"A: ÜBERNEHMEN & NEUSTART",L"A PER APPLICARE E RIAVVIARE",L"A PARA APLICAR Y REINICIAR",L"Aで適用して再起動",L"APERTE A PARA APLICAR E REINICIAR"},
      {L"VOICE LANGUAGE",L"VOIX",L"STIMMEN",L"VOCI",L"VOCES",L"音声言語",L"IDIOMA DE VOZ"},
      {L"ENGLISH",L"ANGLAIS",L"ENGLISCH",L"INGLESE",L"INGLÉS",L"英語",L"INGLÊS"},
      {L"JAPANESE",L"JAPONAIS",L"JAPANISCH",L"GIAPPONESE",L"JAPONÉS",L"日本語",L"JAPONÊS"},
      {L"ENGLISH OR JAPANESE VOICES",L"VOIX ANGLAISES OU JAPONAISES",L"ENGLISCHE ODER JAPANISCHE STIMMEN",L"VOCI INGLESI O GIAPPONESI",L"VOCES INGLESAS O JAPONESAS",L"英語または日本語の音声",L"VOZES EM INGLÊS OU JAPONÊS"},
      {L"IMPORT JAPANESE ROM FIRST",L"IMPORTER LA ROM JAPONAISE",L"JAPANISCHE ROM IMPORTIEREN",L"IMPORTA LA ROM GIAPPONESE",L"IMPORTAR ROM JAPONESA",L"日本語ROMを先にインポート",L"IMPORTE A ROM JAPONESA"},
      {L"3D RENDERER",L"RENDU 3D",L"3D-RENDERER",L"RENDER 3D",L"RENDER 3D",L"3D描画",L"RENDER 3D"},
      {L"HARDWARE",L"MATÉRIEL",L"HARDWARE",L"HARDWARE",L"HARDWARE",L"ハードウェア",L"HARDWARE"},
      {L"SOFTWARE",L"LOGICIEL",L"SOFTWARE",L"SOFTWARE",L"SOFTWARE",L"ソフトウェア",L"SOFTWARE"},
      {L"SOFTWARE MAY HELP SLOW GPUS",L"LOGICIEL: PEUT AIDER UN GPU LENT",L"SOFTWARE KANN LANGSAMEN GPUS HELFEN",L"SOFTWARE PUÒ AIDARE LE GPU LENTE",L"SOFTWARE PUEDE AYUDAR A GPU LENTAS",L"低速なGPUではソフトウェアも有効",L"SOFTWARE PODE AJUDAR GPUS LENTAS"},
    };return t[key][lang];
}
inline void paint_locale_mask(uint32_t* row,const LocalizedMask& m,int x,int y,uint32_t ink,uint32_t edge) {
    for(int j=0;j<m.h;j++)for(int i=0;i<m.w;i++)if(m.p[j*m.w+i])
        for(int b=-1;b<=1;b++)for(int a=-1;a<=1;a++)if(x+i+a>=0&&x+i+a<200&&y+j+b>=0&&y+j+b<22)row[(y+j+b)*200+x+i+a]=edge;
    for(int j=0;j<m.h;j++)for(int i=0;i<m.w;i++)if(m.p[j*m.w+i])row[(y+j)*200+x+i]=ink;
}
inline void localize_bar(uint32_t* row,int lang,int label,const wchar_t* value,bool active,bool extended,const uint32_t* clean) {
    for(int y=5;y<17;y++)for(int x=8;x<(extended?102:70);x++)row[y*200+x]=clean[y*200+((x<65)?54+(x&1):x)];
    auto labelMask=localized_mask(locale_text(lang,label),60,9);
    paint_locale_mask(row,labelMask,8,6,active?0xfff8f8f8:0xffb8d0d8,active?0xff000040:0xff307068);
    if(!value)return; // unchanged numeric resolution/values, preserve original glyphs.
    int lo=extended?103:113,hi=extended?177:167;
    for(int y=5;y<17;y++)for(int x=lo;x<hi;x++){
        // The sample row's short value leaves columns 120-127 clean.
        row[y*200+x]=clean[y*200+((x>=130&&x<150)?124+(x&1):x)];
    }
    auto valMask=localized_mask(value,hi-lo-4,8);
    paint_locale_mask(row,valMask,140-valMask.w/2,7,active?0xfff8f8f8:0xffb8d0d8,active?0xffa03870:0xffa06088);
}
inline const wchar_t* soundtrack_dialog(int lang) {
    static constexpr const wchar_t* prompt[]={L"Apply soundtrack mode and restart to the title? Your save will be kept.",L"Appliquer la musique et revenir au titre ? La sauvegarde sera conservée.",L"Musikmodus übernehmen und neu starten? Der Spielstand bleibt erhalten.",L"Applicare l’audio e tornare al titolo? Il salvataggio sarà conservato.",L"¿Aplicar la música y reiniciar? Se conservará la partida.",L"BGM設定を適用してタイトルに戻りますか？セーブは保持されます。",L"Aplicar a trilha e voltar ao título? Seu save será preservado."};
    return prompt[lang];
}
inline const wchar_t* renderer_dialog(int lang) {
    static constexpr const wchar_t* prompt[]={L"Apply 3D renderer and restart to the title? Your save will be kept.",L"Appliquer le rendu 3D et revenir au titre ? La sauvegarde sera conservée.",L"3D-Renderer übernehmen und neu starten? Der Spielstand bleibt erhalten.",L"Applicare il render 3D e tornare al titolo? Il salvataggio sarà conservato.",L"¿Aplicar el render 3D y reiniciar? Se conservará la partida.",L"3D描画の設定を適用してタイトルに戻りますか？セーブは保持されます。",L"Aplicar o render 3D e voltar ao título? Seu save será preservado."};
    return prompt[lang];
}
inline const wchar_t* locale_dialog(int lang,bool saved) {
    static constexpr const wchar_t* apply[]={L"Apply language and restart to the title? Your save will be kept.",L"Appliquer la langue et revenir au titre ? La sauvegarde sera conservée.",L"Sprache übernehmen und neu starten? Der Spielstand bleibt erhalten.",L"Applicare la lingua e tornare al titolo? Il salvataggio verrà conservato.",L"¿Aplicar idioma y reiniciar? Se conservará la partida.",L"言語を適用してタイトルに戻りますか？セーブデータは保持されます。",L"Aplicar idioma e voltar ao título? Seu save será preservado."};
    static constexpr const wchar_t* done[]={L"Language saved. Open the game again to apply it.",L"Langue enregistrée. Relancez le jeu.",L"Sprache gespeichert. Spiel erneut öffnen.",L"Lingua salvata. Riapri il gioco.",L"Idioma guardado. Abre el juego de nuevo.",L"言語を保存しました。ゲームを再起動してください。",L"Idioma salvo. Abra o jogo novamente para aplicar."};
    return saved?done[lang]:apply[lang];
}
}
