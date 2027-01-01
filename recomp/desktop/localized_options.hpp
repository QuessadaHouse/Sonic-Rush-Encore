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
      {L"REIMPORT JAPANESE ROM FOR TITLE",L"R\u00c9IMPORTER ROM JP POUR TITRE",L"JP-ROM F\u00dcR TITEL NEU IMPORTIEREN",L"REIMPORTA ROM JP PER IL TITOLO",L"REIMPORTAR ROM JP PARA T\u00cdTULO",L"\u30bf\u30a4\u30c8\u30eb\u97f3\u58f0\u306fJP ROM\u3092\u518d\u30a4\u30f3\u30dd\u30fc\u30c8",L"REIMPORTE ROM JP PARA O T\u00cdTULO"},
      {L"QoL",L"CONFORT",L"KOMFORT",L"COMODITÀ",L"CONFORT",L"便利機能",L"QUAL. VIDA"},
      {L"SUPER FORMS",L"SUPER FORMES",L"SUPERFORMEN",L"SUPER FORME",L"SUPER FORMAS",L"スーパー化",L"SUPER FORMAS"},
      {L"RETRY SPECIAL",L"REJOUER SPÉC.",L"SPEZIAL NEU",L"RIPROVA SPEC.",L"REPETIR ESPEC.",L"スペシャル再挑戦",L"REPETIR ESPECIAL"},
      {L"OFF",L"NON",L"AUS",L"NO",L"NO",L"オフ",L"NÃO"},
      {L"ON",L"OUI",L"AN",L"SÌ",L"SÍ",L"オン",L"SIM"},
      {L"APPLY",L"APPLIQUER",L"ÜBERNEHMEN",L"APPLICA",L"APLICAR",L"適用",L"APLICAR"},
      {L"OPEN",L"OUVRIR",L"ÖFFNEN",L"APRI",L"ABRIR",L"開く",L"ABRIR"},
      {L"QUALITY OF LIFE",L"QUALITÉ DE VIE",L"KOMFORT",L"QUALITÀ DELLA VITA",L"CALIDAD DE VIDA",L"便利機能",L"QUALIDADE DE VIDA"},
      {L"OPEN OPTIONAL IMPROVEMENTS",L"OUVRIR LES AMÉLIORATIONS",L"OPTIONALE VERBESSERUNGEN",L"APRI MIGLIORAMENTI OPZIONALI",L"ABRIR MEJORAS OPCIONALES",L"追加機能の設定",L"ABRIR MELHORIAS OPCIONAIS"},
      {L"AVAILABLE AFTER EXTRA ZONE",L"APRÈS LA ZONE EXTRA",L"NACH DER EXTRA-ZONE",L"DOPO LA ZONA EXTRA",L"TRAS LA ZONA EXTRA",L"EXTRAクリア後に使用可能",L"DISPONÍVEL APÓS A ZONA EXTRA"},
      {L"RETRY A FAILED SPECIAL STAGE",L"RELANCER UN STAGE SPÉCIAL",L"SPECIAL STAGE NEU VERSUCHEN",L"RIPROVA UNO SPECIAL STAGE",L"REINTENTAR SPECIAL STAGE",L"スペシャルステージ再挑戦",L"REPETIR ESPECIAL SE FALHAR"},
      {L"A SAVE / B CANCEL",L"A VALIDER / B ANNULER",L"A SPEICHERN / B ABBRUCH",L"A SALVA / B ANNULLA",L"A GUARDAR / B CANCELAR",L"A 保存 / B キャンセル",L"A SALVAR / B CANCELAR"},
      {L"A",L"A",L"A",L"A",L"A",L"A",L"A"},
      {L"AIR BOOST",L"BOOST AÉRIEN",L"LUFTBOOST",L"BOOST AEREO",L"TURBO AÉREO",L"空中ブースト",L"BOOST AÉREO"},
      {L"ONE AIR BOOST PER JUMP",L"UN BOOST AÉRIEN PAR SAUT",L"EIN LUFTBOOST PRO SPRUNG",L"UN BOOST AEREO PER SALTO",L"UN TURBO AÉREO POR SALTO",L"ジャンプ中に一度だけ使える",L"UM BOOST AÉREO POR SALTO"},
      {L"TWO-DIGIT LIVES",L"VIES À 2 CHIFFRES",L"LEBEN 2-STELLIG",L"VITE A 2 CIFRE",L"VIDAS DE 2 CIFRAS",L"残機の2桁表示",L"VIDAS EM 2 DÍGITOS"},
      {L"SHOW LIVES UP TO 99",L"JUSQU'À 99 VIES",L"BIS ZU 99 LEBEN ANZEIGEN",L"MOSTRA FINO A 99 VITE",L"MOSTRAR HASTA 99 VIDAS",L"残機を99まで表示",L"MOSTRAR ATÉ 99 VIDAS"},
      {L"STOMP",L"PIQU\u00c9",L"STAMPFER",L"SCHIANTO",L"GOLPE",L"\u30b9\u30c8\u30f3\u30d7",L"STOMP"},
      {L"HOMING ATTACK",L"ATTAQUE T\u00c9L\u00c9G.",L"ZIELANGRIFF",L"ATTACCO MIRATO",L"ATAQUE GUIADO",L"\u30db\u30fc\u30df\u30f3\u30b0",L"HOMING ATTACK"},
      {L"ORIGINAL",L"ORIGINAL",L"ORIGINAL",L"ORIGINALE",L"ORIGINAL",L"\u30aa\u30ea\u30b8\u30ca\u30eb",L"ORIGINAL"},
      {L"RUSH",L"RUSH",L"RUSH",L"RUSH",L"RUSH",L"\u30e9\u30c3\u30b7\u30e5",L"RUSH"},
      {L"ENHANCED",L"AM\u00c9LIOR\u00c9",L"ERWEITERT",L"AVANZATO",L"MEJORADO",L"\u5f37\u5316",L"APRIMORADO"},
      {L"SUPER FLIGHT",L"VOL SUPER",L"SUPERFLUG",L"VOLO SUPER",L"VUELO SUPER",L"\u30b9\u30fc\u30d1\u30fc\u98db\u884c",L"VOO SUPER"},
      {L"RESTART ACT",L"REJOUER ACTE",L"AKT NEU STARTEN",L"RIAVVIA ATTO",L"REINICIAR ACTO",L"\u30a2\u30af\u30c8\u518d\u958b",L"REINICIAR ATO"},
      {L"RESTART SPECIAL",L"REJOUER SP\u00c9C.",L"SPEZIAL NEU",L"RIAVVIA SPEC.",L"REINICIAR ESPEC.",L"\u30b9\u30da\u30b7\u30e3\u30eb\u518d\u958b",L"REINICIAR ESPECIAL"},
      {L"ONE STOMP PER JUMP",L"UN PIQU\u00c9 PAR SAUT",L"EIN STAMPFER PRO SPRUNG",L"UNO SCHIANTO PER SALTO",L"UN GOLPE POR SALTO",L"\u30b8\u30e3\u30f3\u30d7\u4e2d\u306b\u4e00\u5ea6\u30b9\u30c8\u30f3\u30d7",L"UM STOMP POR SALTO"},
      {L"CHOOSE HOMING STYLE",L"CHOISIR L'ATTAQUE",L"ZIELANGRIFF W\u00c4HLEN",L"SCEGLI ATTACCO MIRATO",L"ELIGE TIPO DE ATAQUE",L"\u30db\u30fc\u30df\u30f3\u30b0\u306e\u7a2e\u985e",L"ESCOLHA O HOMING"},
      {L"SUPER FORM FLIGHT",L"VOL EN FORME SUPER",L"FLUG IN SUPERFORM",L"VOLO IN FORMA SUPER",L"VUELO EN FORMA SUPER",L"\u30b9\u30fc\u30d1\u30fc\u5f62\u614b\u306e\u98db\u884c",L"VOO NA FORMA SUPER"},
      {L"RESTART ACT FROM PAUSE",L"REJOUER ACTE EN PAUSE",L"AKT IM PAUSENMEN\u00dc NEU",L"RIAVVIA ATTO IN PAUSA",L"REINICIA ACTO EN PAUSA",L"\u30dd\u30fc\u30ba\u304b\u3089\u30a2\u30af\u30c8\u518d\u958b",L"REINICIE ATO NA PAUSA"},
      {L"RESTART SPECIAL FROM PAUSE",L"REJOUER SP\u00c9C. EN PAUSE",L"SPEZIAL IM PAUSENMEN\u00dc NEU",L"RIAVVIA SPEC. IN PAUSA",L"REINICIA ESPEC. EN PAUSA",L"\u30dd\u30fc\u30ba\u304b\u3089\u30b9\u30da\u30b7\u30e3\u30eb\u518d\u958b",L"REINICIE ESPECIAL NA PAUSA"},
      {L"3D RESOLUTION",L"RÉSOL. 3D",L"3D-AUFLÖSUNG",L"RISOLUZ. 3D",L"RESOLUC. 3D",L"3D解像度",L"RESOLUÇÃO 3D"},
      {L"1X: ORIGINAL LOOK - LIGHTEST",L"1X: ASPECT D'ORIGINE - LE PLUS LÉGER",L"1X: ORIGINAL - AM SCHNELLSTEN",L"1X: ORIGINALE - IL PIÙ LEGGERO",L"1X: ORIGINAL - EL MÁS LIGERO",L"1X: オリジナル・最も軽い",L"1X: VISUAL ORIGINAL - O MAIS LEVE"},
      {L"2X: SHARPER 3D",L"2X: 3D PLUS NET",L"2X: SCHÄRFERES 3D",L"2X: 3D PIÙ NITIDO",L"2X: 3D MÁS NÍTIDO",L"2X: 3Dがよりきれい",L"2X: 3D MAIS NÍTIDO"},
      {L"3X: BEAUTIFUL 3D - HEAVIER",L"3X: TRÈS BEAU - PLUS LOURD",L"3X: SEHR SCHÖN - LANGSAMER",L"3X: MOLTO BELLO - PIÙ PESANTE",L"3X: MUY BONITO - MÁS PESADO",L"3X: とてもきれい・重め",L"3X: BONITO - MAS PESA MAIS"},
      {L"4X: SHARPEST 3D - HEAVIEST",L"4X: LE PLUS NET - LE PLUS LOURD",L"4X: AM SCHÄRFSTEN - AM LANGSAMSTEN",L"4X: IL PIÙ NITIDO E PESANTE",L"4X: EL MÁS NÍTIDO Y PESADO",L"4X: 最もきれい・最も重い",L"4X: O MAIS NÍTIDO E PESADO"},
      {L"NEEDS THE HARDWARE 3D RENDERER",L"NÉCESSITE LE RENDU 3D MATÉRIEL",L"BENÖTIGT 3D-RENDERER: HARDWARE",L"RICHIEDE RENDER 3D: HARDWARE",L"REQUIERE RENDER 3D: HARDWARE",L"3D描画をハードウェアに設定",L"USE O RENDER 3D EM HARDWARE"},
      {L"LOW SPEC",L"MODE LÉGER",L"SPARMODUS",L"MODO LEGGERO",L"MODO LIGERO",L"\u8efd\u91cf\u30e2\u30fc\u30c9",L"MODO LEVE"},
      {L"KEEP GAME SPEED ON SLOW PCS",L"GARDE LA VITESSE DU JEU",L"SPIELTEMPO BEI LANGSAMEN PCS",L"MANTIENE LA VELOCITÀ DEL GIOCO",L"MANTIENE LA VELOCIDAD",L"\u4f4e\u30b9\u30da\u30c3\u30afPC\u3067\u901f\u5ea6\u3092\u7dad\u6301",L"MANTÉM A VELOCIDADE DO JOGO"},
      {L"LOW SPEC: USE 1X FOR FRAME SKIP",L"MODE LÉGER: UTILISER 1X",L"SPARMODUS: 1X VERWENDEN",L"MODO LEGGERO: USA 1X",L"MODO LIGERO: USA 1X",L"\u8efd\u91cf\u30e2\u30fc\u30c9: 1X\u3092\u4f7f\u7528",L"MODO LEVE: USE 1X"},
      {L"AUTO DETECT",L"DÉTECTION AUTO",L"AUTOM. TEST",L"RILEVA AUTO",L"DETECTAR AUTO",L"\u81ea\u52d5\u691c\u6e2c",L"DETECTAR AUTO"},
      {L"TEST",L"TEST",L"TEST",L"TEST",L"PRUEBA",L"\u30c6\u30b9\u30c8",L"TESTAR"},
      {L"A: TEST BEST GRAPHICS SETTINGS",L"A: TESTER LES RÉGLAGES",L"A: BESTE GRAFIK EINSTELLEN",L"A: TESTA GRAFICA",L"A: PROBAR AJUSTES GRÁFICOS",L"A: \u6700\u9069\u8a2d\u5b9a\u3092\u30c6\u30b9\u30c8",L"A: TESTAR MELHORES GRÁFICOS"},
      {L"OPEN VIA ENCORE LAUNCHER",L"OUVRIR VIA LE LANCEUR ENCORE",L"ENCORE-LAUNCHER VERWENDEN",L"USA IL LAUNCHER ENCORE",L"ABRIR CON EL LAUNCHER ENCORE",L"ENCORE\u30e9\u30f3\u30c1\u30e3\u30fc\u304b\u3089\u958b\u304f",L"ABRA PELO LAUNCHER ENCORE"},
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
inline const wchar_t* safe_graphics_dialog(int lang) {
    static constexpr const wchar_t* prompt[]={L"The game did not finish opening last time.\n\nUse safe graphics settings? (Software 3D, 1x, Direct3D 11, window)\nYour save will be kept. You can change them later in Options > Display.",
        L"Le jeu ne s'est pas ouvert correctement la dernière fois.\n\nUtiliser des réglages graphiques sûrs ? (3D logicielle, 1x, Direct3D 11, fenêtre)\nLa sauvegarde sera conservée. Modifiable ensuite dans Options.",
        L"Das Spiel wurde beim letzten Mal nicht vollständig gestartet.\n\nSichere Grafikeinstellungen verwenden? (Software-3D, 1x, Direct3D 11, Fenster)\nDer Spielstand bleibt erhalten. Später in den Optionen änderbar.",
        L"L'ultima volta il gioco non si è aperto completamente.\n\nUsare impostazioni grafiche sicure? (3D software, 1x, Direct3D 11, finestra)\nIl salvataggio sarà conservato. Modificabili poi nelle Opzioni.",
        L"La última vez el juego no terminó de abrirse.\n\n¿Usar ajustes gráficos seguros? (3D por software, 1x, Direct3D 11, ventana)\nSe conservará la partida. Podrás cambiarlos en Opciones.",
        L"\u524d\u56de\u30b2\u30fc\u30e0\u304c\u6b63\u5e38\u306b\u8d77\u52d5\u3057\u307e\u305b\u3093\u3067\u3057\u305f\u3002\n\n\u5b89\u5168\u306a\u30b0\u30e9\u30d5\u30a3\u30c3\u30af\u8a2d\u5b9a\u3092\u4f7f\u7528\u3057\u307e\u3059\u304b\uff1f\n\u30bb\u30fc\u30d6\u306f\u4fdd\u6301\u3055\u308c\u307e\u3059\u3002",
        L"O jogo não terminou de abrir da última vez.\n\nUsar configurações gráficas seguras? (3D por software, 1x, Direct3D 11, janela)\nSeu save será preservado. Dá para mudar depois em Opções > Vídeo."};
    return prompt[lang];
}
inline const wchar_t* detect_dialog(int lang) {
    static constexpr const wchar_t* prompt[]={L"Run a silent graphics test? Return to the title when finished. Your save will be kept.",L"Lancer un test graphique silencieux ? Retour au titre ensuite. Sauvegarde conservée.",L"Stillen Grafiktest starten? Danach zurück zum Titel. Spielstand bleibt erhalten.",L"Avviare un test grafico silenzioso? Poi torna al titolo. Salvataggio conservato.",L"¿Ejecutar una prueba gráfica silenciosa? Volverás al título. Se conservará la partida.",L"\u7121\u97f3\u3067\u30b0\u30e9\u30d5\u30a3\u30c3\u30af\u30c6\u30b9\u30c8\u3092\u5b9f\u884c\u3057\u307e\u3059\u304b\uff1f\u7d42\u4e86\u5f8c\u30bf\u30a4\u30c8\u30eb\u3078\u623b\u308a\u3001\u30bb\u30fc\u30d6\u306f\u4fdd\u6301\u3055\u308c\u307e\u3059\u3002",L"Executar teste gráfico silencioso? O jogo voltará ao título ao terminar. Seu save será preservado."};
    return prompt[lang];
}
inline const wchar_t* lowspec_dialog(int lang) {
    static constexpr const wchar_t* prompt[]={L"Apply Low Spec and restart to the title? Your save will be kept.",L"Appliquer le mode léger et revenir au titre ? La sauvegarde sera conservée.",L"Sparmodus übernehmen und neu starten? Der Spielstand bleibt erhalten.",L"Applicare il modo leggero e tornare al titolo? Il salvataggio sarà conservato.",L"¿Aplicar modo ligero y reiniciar? Se conservará la partida.",L"\u8efd\u91cf\u30e2\u30fc\u30c9\u3092\u9069\u7528\u3057\u3066\u30bf\u30a4\u30c8\u30eb\u3078\u623b\u308a\u307e\u3059\u304b\uff1f\u30bb\u30fc\u30d6\u306f\u4fdd\u6301\u3055\u308c\u307e\u3059\u3002",L"Aplicar o modo leve e voltar ao título? Seu save será preservado."};
    return prompt[lang];
}
inline const wchar_t* locale_dialog(int lang,bool saved) {
    static constexpr const wchar_t* apply[]={L"Apply language and restart to the title? Your save will be kept.",L"Appliquer la langue et revenir au titre ? La sauvegarde sera conservée.",L"Sprache übernehmen und neu starten? Der Spielstand bleibt erhalten.",L"Applicare la lingua e tornare al titolo? Il salvataggio verrà conservato.",L"¿Aplicar idioma y reiniciar? Se conservará la partida.",L"言語を適用してタイトルに戻りますか？セーブデータは保持されます。",L"Aplicar idioma e voltar ao título? Seu save será preservado."};
    static constexpr const wchar_t* done[]={L"Language saved. Open the game again to apply it.",L"Langue enregistrée. Relancez le jeu.",L"Sprache gespeichert. Spiel erneut öffnen.",L"Lingua salvata. Riapri il gioco.",L"Idioma guardado. Abre el juego de nuevo.",L"言語を保存しました。ゲームを再起動してください。",L"Idioma salvo. Abra o jogo novamente para aplicar."};
    return saved?done[lang]:apply[lang];
}
}
