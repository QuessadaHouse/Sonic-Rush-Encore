void android_finish_scanout();
#include "margins-landing.hpp"

 #include <cstdint>
#include <cstdlib>
extern "C" void rush_hover_identity_native_line_qa(const uint32_t*,unsigned,unsigned);
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
extern "C" void rush_hover_native_cal_line_qa(const uint32_t*,unsigned,unsigned);
#endif
#include "framing.hpp"
#include "sonic_diag_log.h"
#include "gpu2d.h"
#include "normal_life_obj_plan.hpp"
#include "sonic_lcd_routing.h"
#include "host_profile.h"
#include "gpu2d_window.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <bit>
#include <cstddef>
#include <vector>

#include "gpu3d.h"
#include "io.h"
#include "savestate.h"
#include "bus.h"
#include "title_patches.h"
#include "vram.h"
#include "emu_profile.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

void nds_gpu3d_draw_deferred();
namespace {

struct Unit {
    uint32_t dispcnt = 0;
    uint16_t bgcnt[4]{};
    uint16_t bgx[4]{};
    uint16_t bgy[4]{};
    int16_t pa[2]{}, pb[2]{}, pc[2]{}, pd[2]{};
    int32_t refx[2]{}, refy[2]{};
    uint8_t win[12]{};
    uint8_t bg_mosaic_x = 0, bg_mosaic_y = 0;
    uint8_t obj_mosaic_x = 0, obj_mosaic_y = 0;
    uint16_t bldcnt = 0, bldalpha = 0;
    uint8_t eva = 16, evb = 0, evy = 0;
    // BG2/BG3 affine reference registers and the renderer's live scanline
    // accumulators. The latter reload at frame start and advance only while
    // an affine/extended layer is drawn, matching melonDS Unit state.
    int32_t refx_internal[2]{}, refy_internal[2]{};
    uint32_t capture = 0;
    uint16_t master_bright = 0;
    // DISPCAPCNT enable latches at scanline 0 and captures for the whole
    // frame; the enable bit auto-clears at VBlank only if it latched
    // (melonDS Unit::CaptureLatch).
    bool capture_latch = false;
};

NdsGpu2dUnitSaveState export_unit(const Unit& unit) {
    NdsGpu2dUnitSaveState out{};
    out.dispcnt = unit.dispcnt;
    std::copy_n(unit.bgcnt, 4, out.bgcnt);
    std::copy_n(unit.bgx, 4, out.bgx);
    std::copy_n(unit.bgy, 4, out.bgy);
    std::copy_n(unit.pa, 2, out.pa); std::copy_n(unit.pb, 2, out.pb);
    std::copy_n(unit.pc, 2, out.pc); std::copy_n(unit.pd, 2, out.pd);
    std::copy_n(unit.refx, 2, out.refx);
    std::copy_n(unit.refy, 2, out.refy);
    std::copy_n(unit.win, 12, out.win);
    out.bg_mosaic_x = unit.bg_mosaic_x;
    out.bg_mosaic_y = unit.bg_mosaic_y;
    out.obj_mosaic_x = unit.obj_mosaic_x;
    out.obj_mosaic_y = unit.obj_mosaic_y;
    out.bldcnt = unit.bldcnt;
    out.bldalpha = unit.bldalpha;
    out.eva = unit.eva; out.evb = unit.evb; out.evy = unit.evy;
    std::copy_n(unit.refx_internal, 2, out.refx_internal);
    std::copy_n(unit.refy_internal, 2, out.refy_internal);
    out.capture = unit.capture;
    out.master_bright = unit.master_bright;
    out.capture_latch = unit.capture_latch ? 1u : 0u;
    return out;
}

Unit import_unit(const NdsGpu2dUnitSaveState& in) {
    Unit out{};
    out.dispcnt = in.dispcnt;
    std::copy_n(in.bgcnt, 4, out.bgcnt);
    std::copy_n(in.bgx, 4, out.bgx);
    std::copy_n(in.bgy, 4, out.bgy);
    std::copy_n(in.pa, 2, out.pa); std::copy_n(in.pb, 2, out.pb);
    std::copy_n(in.pc, 2, out.pc); std::copy_n(in.pd, 2, out.pd);
    std::copy_n(in.refx, 2, out.refx);
    std::copy_n(in.refy, 2, out.refy);
    std::copy_n(in.win, 12, out.win);
    out.bg_mosaic_x = in.bg_mosaic_x;
    out.bg_mosaic_y = in.bg_mosaic_y;
    out.obj_mosaic_x = in.obj_mosaic_x;
    out.obj_mosaic_y = in.obj_mosaic_y;
    out.bldcnt = in.bldcnt;
    out.bldalpha = in.bldalpha;
    out.eva = in.eva; out.evb = in.evb; out.evy = in.evy;
    std::copy_n(in.refx_internal, 2, out.refx_internal);
    std::copy_n(in.refy_internal, 2, out.refy_internal);
    out.capture = in.capture;
    out.master_bright = in.master_bright;
    out.capture_latch = in.capture_latch != 0u;
    return out;
}

struct Pixel {
    uint32_t color = 0; // 6-bit R/G/B in bytes
    uint8_t target = 0; // BLDCNT layer bit
    uint8_t alpha = 0;  // 0=normal, 1..16=semi-transparent OBJ alpha
    uint8_t priority = 4; // 0 is frontmost; backdrop is 4
    uint8_t order = 0; // equal-priority order: OBJ, BG0, BG1, BG2, BG3
    bool valid = false;
    uint8_t alpha5 = 0; // 3D-layer pixel: its 5-bit alpha 1..31 (0 = not 3D)
    uint8_t hud=0;
    bool managed=false;
    uint8_t slot=0;
    // Name the tail padding. Otherwise a copy moves 13 bytes through two
    // overlapping 8-byte loads, which defeats store forwarding on every pixel.
    uint8_t reserved[3]{};
};
static_assert(sizeof(Pixel) == 16 && offsetof(Pixel, target) == 4 &&
              offsetof(Pixel, priority) == 6 && offsetof(Pixel, order) == 7 &&
              offsetof(Pixel, valid) == 8 && offsetof(Pixel, alpha5) == 9);

// The same 16 bytes as two register-sized words. The layer resolver moves
// candidates many times per pixel; doing that through a struct assembled byte
// by byte on the stack stalls on store forwarding.
struct PackedPixel {
    uint64_t low = 0, high = 0;
    static PackedPixel from(const Pixel& p) {
        PackedPixel out;
        std::memcpy(&out, &p, sizeof(out));
        return out;
    }
    Pixel pixel() const {
        Pixel out;
        std::memcpy(static_cast<void*>(&out), this, sizeof(out));
        return out;
    }
    PackedPixel with_color(uint32_t color) const {
        PackedPixel out;
        out.low = (low & 0xffffffff00000000ull) | color;
        out.high = high;
        return out;
    }
    uint32_t color() const { return static_cast<uint32_t>(low); }
    uint8_t target() const { return static_cast<uint8_t>(low >> 32); }
    // Priority first, then layer order: smaller is nearer the viewer.
    uint32_t key() const {
        const uint32_t v = static_cast<uint32_t>(low >> 48);
        return ((v & 0xffu) << 8) | (v >> 8);
    }
};
static_assert(sizeof(PackedPixel) == sizeof(Pixel) &&
              std::endian::native == std::endian::little);

std::array<Unit,2> g_unit{};
using Frame = std::array<uint32_t, 256 * 192>;
constexpr int kMaxAdaptiveWidth = 448;
using AdaptiveFrame = std::array<uint32_t, kMaxAdaptiveWidth * 192>;
// melonDS draws into the back buffer during the active frame and publishes it
// only in GPU::FinishFrame, after VBlank. Keeping the same lifecycle matters
// for instruction-precise framebuffer queries made while VCount is 192..262.
// Physical top/bottom buffers, matching melonDS GPU::AssignFramebuffers.
// POWCNT1 bit 15 routes engine A to the top when set and to the bottom when
// clear. Apply that routing while each scanline is rendered: consulting the
// live register only when a debug/frontend client later reads the completed
// frame can retroactively swap a frame if the guest changes POWCNT1 during
// VBlank.
std::array<std::array<Frame, 2>, 2> g_fb{}; // [buffer][screen], 0xFFRRGGBB
std::array<AdaptiveFrame, 2> g_adaptive_frame{};
// The threaded renderer begins the next 3D frame at VCount 215, before the
// frontend presents the just-completed 2D buffer at the following frame
// boundary. Snapshot the wide lines while 2D consumes them so adaptive
// presentation stays on the same frame and never waits on the next render.
std::array<AdaptiveFrame, 2> g_wide_3d_frame{};
std::array<AdaptiveFrame, 2> g_wide_3d_attr_frame{};
std::array<uint16_t, 2> g_wide_3d_width{};
bool g_adaptive_skybox_fill = false;
bool g_adaptive_center_native = false;
uint32_t g_adaptive_center_max_polygons = 0;
std::array<AdaptiveFrame, 2> g_direct_object_frame{};
NdsGpu2dDirectFrame g_direct_current_frame{};
NdsGpu2dDirectFrame g_direct_present_frame{};
unsigned g_direct_object_write = 0;
bool g_direct_present_enabled = false;
bool g_direct_frame_active = false;

// Internal-resolution (HD) emit. Two native-width surfaces describing the 2D
// stack with the 3D layer removed; see NdsGpu2dHdFrame in gpu2d.h.
bool g_hd_emit_enabled = false;
bool g_hd_frame_valid = false;
std::vector<uint32_t> g_hd_top_pixels;
std::vector<uint32_t> g_hd_below_pixels;
NdsGpu2dHdFrame g_hd_frame{};
struct PcRasterLayers {
    std::array<uint32_t, kMaxAdaptiveWidth * 192 * 2> top{};
    std::array<uint32_t, kMaxAdaptiveWidth * 192 * 2> below{};
    int width = 256;
    int left = 0;
    int raster_width = 256;
    // BLDCNT, master brightness, scroll/route, and blend coefficients.
    std::array<uint32_t, 192 * 4> scanlines{};
};
PcRasterLayers g_pc_layers[2], g_pc_wide_layers[2];
// The Zone Map's 81-by-30 tile map is already decompressed in ARM9 RAM.
constexpr int kSonicMapWidth = 81;
constexpr int kSonicMapHeight = 30;
struct SonicWorldMap {
    std::array<uint8_t, kSonicMapWidth * kSonicMapHeight * 2> tiles{};
    int first_column = 0;
    std::array<uint32_t, kSonicMapWidth*8*kSonicMapHeight*8> landscape{};
    std::array<uint32_t,32*32> corner{};
    bool corner_ready=false;
    std::array<int,192> portraitX{};
    std::array<uint32_t,80*192> portrait{};
    int screen_x=0, screen_y=0;
    bool landscape_ready=false;
    struct Cloud {
        int x=0,y=0,w=0,h=0;
        unsigned count=0,baseTile=0;
        std::array<uint16_t,4*32> cells{};
    };
    std::array<Cloud,7> clouds{};
    int camera_x = -1, submitted_x = -1;

    uint16_t entry(int x, int y) const {
        const size_t offset = (y * kSonicMapWidth + x) * 2u;
        return uint16_t(tiles[offset] | uint16_t(tiles[offset + 1]) << 8);
    }
};
SonicWorldMap g_sonic_world_maps[2];

struct SonicStageOrigin {
    int x = 0;
    int y = 0;
    int pixel_width = 0, pixel_height = 0;
    bool valid = false;
    int phase_x = 0, phase_y = 0;
};
SonicStageOrigin g_sonic_stage_origin, g_sonic_previous_stage_origin;
uint64_t g_sonic_stage_diag_frame = 0;

// Stage tile uploads use a 64-cell square cut out of 8x8 metatiles.
// Keep the authored columns past that upload window for the wide renderer.
struct SonicStageTerrain {
    static constexpr int tile_pixels = 8;
    static constexpr int tiles_per_metatile = 8;
    static constexpr int dma_tiles = 64;
    // The 512-pixel world cap includes up to 128 extra pixels on either side.
    static constexpr int before_x = (512 - 256) / (2 * tile_pixels);
    static constexpr int before_y = 8;
    static constexpr int columns = before_x + 112;
    static constexpr int rows = dma_tiles + 2 * before_y;
    using Upload = std::array<uint16_t, dma_tiles * dma_tiles>;
    struct Layer {
        std::array<uint16_t, columns * rows> entries{};
        std::array<uint64_t, dma_tiles> stale_columns{};
        Upload stale_vram{};
        Upload frame_vram{};
        int frame_pa = 0, frame_pd = 0;
        bool matches_vram = false;
        bool streamer_map = false;
        bool has_stale = false;
        int map_left = -before_x, map_top = -before_y;
        int map_right = columns - before_x, map_bottom = rows - before_y;
        uint32_t layout = 0, atlas = 0;
        int first_x = 0, first_y = 0;
        int origin_offset_x = 0, origin_offset_y = 0;
        int uploaded_columns = 0, uploaded_rows = 0;
        uint32_t map_base = 0;
        bool stale(int x, int y) const {
            return (stale_columns[y] & (uint64_t{1} << x)) != 0;
        }
        bool contains(int x, int y) const {
            return x >= map_left && x < map_right && y >= map_top && y < map_bottom;
        }
        uint16_t tile(int x, int y) const {
            if (!contains(x, y)) return 0;
            return entries[(y + before_y) * columns + x + before_x];
        }
        uint16_t tile_at_vram(int x, int y) const {
            return tile(x + origin_offset_x, y + origin_offset_y);
        }
    };
    std::array<Layer, 2> layers;
    SonicStageOrigin origin;
    bool fit_water_palace_backdrop = false;
    bool altitude_limit = false;
};
SonicStageTerrain g_sonic_stage_terrain[2];

struct SonicPanorama {
    NdsSonicPanorama mode = NdsSonicPanorama::None;
    unsigned lcd_mask = 0;
    uint16_t width = 256;
    uint16_t hud_inset = 16;
};
SonicPanorama g_sonic_panorama, g_sonic_published_panorama[2];
extern "C" bool rush_super_boss_fx_box_qa(uint32_t*);
struct BossSuperFxScanout {std::array<uint32_t,9> box{};unsigned rows=0,lcd=2,width=0;};
BossSuperFxScanout g_bossSuperFxScanout[2];
const SonicWorldMap* g_sonic_world_map = nullptr;
AdaptiveFrame g_sonic_panorama_pixels[2][2];
// Count completed LCDC bitmap rows on the scheduler thread. Mixed-mode
// frames keep their scanline composition.
std::array<std::array<unsigned, 2>, 2> g_bitmap_rows{};
// PC menu foreground. Each render job owns one row of the back buffer.
Frame g_menu_foreground[2];
std::array<bool, 192> g_menu_foreground_rows[2]{};
uint8_t g_menu_foreground_layers = 0;
struct SonicWorldMapHudFrame {
    Frame stats, guide;
    std::array<bool, 192> rows{};
};
SonicWorldMapHudFrame g_sonic_world_map_hud[2];
bool g_sonic_world_map_hud_enabled = false;
bool g_main_displayed_3d[2]{};

uint32_t hd_meta(const Pixel& p, bool effects_enabled) {
    return static_cast<uint32_t>(p.target & 0x3Fu) |
           (effects_enabled ? 0x80u : 0u) |
           (static_cast<uint32_t>(p.alpha) << 8) |
           (static_cast<uint32_t>(p.priority) << 16) |
           (static_cast<uint32_t>(p.order) << 24);
}
bool g_direct_present_frame_active = false;
bool g_frame_capture_active = false;
bool g_present_capture_active = false;
uint32_t g_direct_force_cpu_frames = 0;
bool g_adaptive_hud_anchor = false;
int g_adaptive_hud_center_width = 64;
int g_front = 0;
SonicLcdRouting g_present_main_route{};
uint64_t g_render_ns = 0;
uint64_t g_obj_ns = 0;
uint64_t g_engine_ns[2] = {};
uint64_t g_text_lines[2][5] = {};
uint64_t g_no_effect_lines[2] = {};
uint64_t g_render_scanlines = 0;
uint64_t g_direct_frames = 0;
uint64_t g_hd_frames = 0;
uint64_t g_hd_presented = 0;
uint64_t g_direct_overlay_ns = 0;
uint64_t g_direct_class_frames[NDS_GPU2D_DIRECT_CLASS_COUNT] = {};
uint64_t g_adaptive_fallback_frames[NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT] = {};
uint64_t g_direct_class_engine_a_ns[NDS_GPU2D_DIRECT_CLASS_COUNT] = {};
uint64_t g_direct_class_transitions = 0;
uint64_t g_direct_extra_bg_mask_frames[NDS_GPU2D_DIRECT_BG_MASK_COUNT] = {};
uint64_t g_direct_extra_bg_mask_engine_a_ns[
    NDS_GPU2D_DIRECT_BG_MASK_COUNT] = {};
uint64_t g_direct_extra_bg_mode_frames[NDS_GPU2D_DIRECT_BG_MODE_COUNT] = {};
uint64_t g_direct_extra_effect_frames[
    NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT] = {};
uint64_t g_direct_extra_master_bright_frames[
    NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT] = {};
NdsGpu2dDirectClass g_direct_frame_class = NDS_GPU2D_DIRECT_DISABLED;
NdsGpu2dDirectClass g_direct_previous_class = NDS_GPU2D_DIRECT_CLASS_COUNT;
uint8_t g_direct_extra_bg_mask = 0;

bool enabled(int engine);

bool profiling() {
    static const bool enabled = std::getenv("NDS_PROFILE_GPU") != nullptr;
    return enabled;
}

NdsGpu2dDirectClass direct_scene_class() {
    if (!g_direct_present_enabled) return NDS_GPU2D_DIRECT_DISABLED;
    if (!enabled(0)) return NDS_GPU2D_DIRECT_ENGINE_OFF;
    Unit& u = g_unit[0];
    if ((u.capture & 0x80000000u) != 0u || u.capture_latch)
        return NDS_GPU2D_DIRECT_CAPTURE;
    const uint8_t* const palette = nds_vram_renderer_palette(0);
    const uint8_t* const oam = nds_vram_renderer_oam(0);
    const NdsVramRendererView* const vram = nds_vram_renderer_view(0);
    if (!palette || !oam || !vram)
        return NDS_GPU2D_DIRECT_RENDERER_VIEW;
    if (u.dispcnt & 0x80u) return NDS_GPU2D_DIRECT_FORCE_BLANK;
    const uint32_t mode = (u.dispcnt >> 16) & 3u;
    if (mode != 1u) return NDS_GPU2D_DIRECT_DISPLAY_MODE;
    const bool bg0_3d = (u.dispcnt & 0x8u) != 0 &&
                        (u.dispcnt & 0x100u) != 0;
    if (!bg0_3d) return NDS_GPU2D_DIRECT_NO_BG0_3D;
    // The direct OBJ presenter has no DS window mask or OBJ-window coverage.
    // Route every windowed scene through the adaptive compositor instead.
    if (u.dispcnt & NDS_GPU2D_DISPCNT_WINDOW_ENABLE_MASK)
        return NDS_GPU2D_DIRECT_WINDOWS;
    const uint32_t extra_bg_mask = (u.dispcnt >> 9u) & 7u;
    if (extra_bg_mask != 0u) return NDS_GPU2D_DIRECT_EXTRA_BG;
    if (nds_gpu3d_output_width() <= 256u) return NDS_GPU2D_DIRECT_WIDTH;
    if (nds_gpu3d_render_xpos() != 0u)
        return NDS_GPU2D_DIRECT_RENDER_XPOS;
    if (g_adaptive_center_native)
        return NDS_GPU2D_DIRECT_CENTER_NATIVE;
    if (g_adaptive_center_max_polygons != 0u &&
        nds_gpu3d_render_polygon_count() <= g_adaptive_center_max_polygons &&
        !nds_gpu3d_projection_has_perspective())
        return NDS_GPU2D_DIRECT_CENTER_NATIVE;
    // The direct presenter currently owns the physical top window only.
    if ((nds_powercontrol9() & 0x8000u) == 0u)
        return NDS_GPU2D_DIRECT_SCREEN_ROUTE;
    return NDS_GPU2D_DIRECT_SUPPORTED;
}

uint16_t view16(const uint8_t* view, uint32_t offset) {
    uint16_t value = 0;
    std::memcpy(&value, view + (offset & 0x3FFu), sizeof(value));
    return value;
}
uint8_t bg_view8(const NdsVramRendererView& view, int engine,
                 uint32_t addr) {
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 31u);
    if (const uint8_t* direct = view.bg[chunk])
        return direct[addr & 0x3FFFu];
    return static_cast<uint8_t>(nds_vram_read_bg(engine, addr, 1));
}
uint16_t bg_view16(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 31u);
    if (const uint8_t* direct = view.bg[chunk]) {
        uint16_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return static_cast<uint16_t>(nds_vram_read_bg(engine, addr, 2));
}
uint8_t obj_view8(const NdsVramRendererView& view, int engine,
                  uint32_t addr) {
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 15u);
    if (const uint8_t* direct = view.obj[chunk])
        return direct[addr & 0x3FFFu];
    return static_cast<uint8_t>(nds_vram_read_obj(engine, addr, 1));
}
using NormalLifePlan = encore_normal_lives::Plan;
bool g_normal_two_digit_lives = false;
NormalLifePlan g_normal_life_plan[2][2]; // render-buffer, engine
static uint32_t normal_life_read32(uint32_t p) {
    uint32_t val=0;
    for(unsigned i=0;i<4;i++) val|=uint32_t(bus_debug_read8(9,p+i))<<(8*i);
    return val;
}
static bool normal_life_ram(uint32_t p,uint32_t bytes) {
    return !(p&3u) && p>=0x02000000u && p<=0x02400000u-bytes;
}
static NormalLifePlan snapshot_normal_lives(const Unit& u,int engine,
                            const uint8_t* oam,const NdsVramRendererView* vram) {
    // Called on scheduler/presenter thread only, never in a renderer worker.
    if(!g_normal_two_digit_lives || !oam || !vram ||
       (u.dispcnt&0x1000u)==0 || ((u.dispcnt>>16)&(engine?1u:3u))!=1u) return {};
    const uint32_t za=normal_life_read32(0x022c457cu)&0xffffu;
    const uint32_t mode=normal_life_read32(0x022c4570u);
    const unsigned character=bus_debug_read8(9,0x022c4560u);
    const unsigned lives=bus_debug_read8(9,0x022c45a4u);
    if((za&255u)>=7u || (za>>8)>=2u || mode!=0 || character>1 ||
       lives<10 || lives>99 ||
       normal_life_read32(0x02335fe0u)!=0xe2870022u ||
       normal_life_read32(0x0233730cu)!=0xe3a0200au) return {};
    const uint32_t task=normal_life_read32(0x0236aaa8u);
    if(!normal_life_ram(task,0x30) ||
       normal_life_read32(task+8)!=0x02337278u ||
       normal_life_read32(task+12)!=0x02337338u) return {};
    const uint32_t work=normal_life_read32(task+0x10u);
    if(!normal_life_ram(work,0xaa8)) return {};
    const uint32_t anim=work+0xa24;
    if(normal_life_read32(anim+0x2c)!=0x4018u ||
       (normal_life_read32(anim+8)&0xffffu)!=9u) return {};
    encore_normal_lives::Frame f{};
    f.enabled=true; f.normalGameplay=true; f.zoneAct=uint16_t(za);
    f.mode=mode; f.character=character; f.globalLives=lives;
    f.hudFlags=normal_life_read32(work);
    f.hudLives=normal_life_read32(work+0x928)&0xffffu;
    f.packed=normal_life_read32(work+0xaa0);
    f.previous=normal_life_read32(work+0xaa4);
    f.engine=unsigned(engine); f.dispcnt=u.dispcnt;
    f.atlas=normal_life_read32(work+(engine?0x10:0xc));
    f.digitVram=normal_life_read32(anim+(engine?0x60:0x5c));
    const uint32_t xy=normal_life_read32(anim+(engine?0x4c:0x48));
    f.nativeX=int16_t(xy); f.nativeY=int16_t(xy>>16);
    const uint32_t base=engine?0x06600000u:0x06400000u;
    if(f.atlas<base || f.atlas-base>0x20000u-1280) return {};
    std::array<uint8_t,1280> atlas{};
    for(unsigned i=0;i<atlas.size();i++)atlas[i]=obj_view8(*vram,engine,f.atlas-base+i);
    std::array<encore_normal_lives::Obj,128> cells{};
    for(unsigned i=0;i<cells.size();i++) cells[i]={view16(oam,i*8),view16(oam,i*8+2),view16(oam,i*8+4)};
    return encore_normal_lives::build(f,cells.data(),cells.size(),atlas.data(),atlas.size());
}
uint16_t obj_view16(const NdsVramRendererView& view, int engine,
                    uint32_t addr) {
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 15u);
    if (const uint8_t* direct = view.obj[chunk]) {
        uint16_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return static_cast<uint16_t>(nds_vram_read_obj(engine, addr, 2));
}
uint32_t obj_view32(const NdsVramRendererView& view, int engine,
                    uint32_t addr) {
    // 4-byte rows of 4bpp OBJ tiles are 4-byte aligned inside a 32-byte
    // tile, so a row never crosses a 16 KiB chunk boundary.
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 15u);
    if (const uint8_t* direct = view.obj[chunk]) {
        uint32_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return nds_vram_read_obj(engine, addr, 4);
}
uint64_t obj_view64(const NdsVramRendererView& view, int engine,
                    uint32_t addr) {
    // 8-byte rows of 8bpp OBJ tiles are 8-byte aligned; same no-crossing rule.
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 15u);
    if (const uint8_t* direct = view.obj[chunk]) {
        uint64_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return uint64_t{nds_vram_read_obj(engine, addr, 4)} |
           (uint64_t{nds_vram_read_obj(engine, addr + 4u, 4)} << 32);
}
uint32_t bg_view32(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
    // 4-byte tile rows are 4-byte aligned inside a 32/64-byte tile, so a
    // row never crosses a 16 KiB chunk boundary.
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 31u);
    if (const uint8_t* direct = view.bg[chunk]) {
        uint32_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return nds_vram_read_bg(engine, addr, 4);
}
uint64_t bg_view64(const NdsVramRendererView& view, int engine,
                   uint32_t addr) {
    // 8-byte rows of 8bpp tiles are 8-byte aligned; same no-crossing rule.
    const uint32_t chunk = (addr >> 14u) & (engine ? 7u : 31u);
    if (const uint8_t* direct = view.bg[chunk]) {
        uint64_t value = 0;
        std::memcpy(&value, direct + (addr & 0x3FFFu), sizeof(value));
        return value;
    }
    return uint64_t{nds_vram_read_bg(engine, addr, 4)} |
           (uint64_t{nds_vram_read_bg(engine, addr + 4u, 4)} << 32);
}
uint32_t rgb6(uint16_t color) {
    return ((color & 0x001Fu) << 1) |
           (((color & 0x03E0u) >> 4) << 8) |
           (((color & 0x7C00u) >> 9) << 16);
}
uint32_t to_rgb32(uint32_t color) {
    const uint32_t r6 = color & 0x3Fu;
    const uint32_t g6 = (color >> 8) & 0x3Fu;
    const uint32_t b6 = (color >> 16) & 0x3Fu;
    const uint32_t r = (r6 << 2) | (r6 >> 4);
    const uint32_t g = (g6 << 2) | (g6 >> 4);
    const uint32_t b = (b6 << 2) | (b6 >> 4);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}
// 15-bit source color -> host pixel, byte-identical to to_rgb32(rgb6(c)).
const uint32_t* rgb32_lut() {
    static const std::array<uint32_t, 32768> lut = [] {
        std::array<uint32_t, 32768> t{};
        for (uint32_t c = 0; c < 32768u; ++c)
            t[c] = to_rgb32(rgb6(static_cast<uint16_t>(c)));
        return t;
    }();
    return lut.data();
}
uint32_t blend(uint32_t a, uint32_t b, uint32_t eva, uint32_t evb) {
    uint32_t r = (((a & 0x3Fu) * eva) + ((b & 0x3Fu) * evb) + 8) >> 4;
    uint32_t g = ((((a >> 8) & 0x3Fu) * eva) + (((b >> 8) & 0x3Fu) * evb) + 8) >> 4;
    uint32_t bl = ((((a >> 16) & 0x3Fu) * eva) + (((b >> 16) & 0x3Fu) * evb) + 8) >> 4;
    return std::min(r,63u) | (std::min(g,63u)<<8) | (std::min(bl,63u)<<16);
}
// The 3D layer blends with 5-bit precision using the pixel's own alpha
// (melonDS ColorBlend5): eva = alpha+1 in 1..32, evb = 32-eva.
uint32_t blend5(uint32_t a, uint32_t b, uint32_t alpha) {
    const uint32_t eva = alpha + 1u;
    if (eva == 32u) return a;
    const uint32_t evb = 32u - eva;
    uint32_t r = (((a & 0x3Fu) * eva) + ((b & 0x3Fu) * evb) + 16u) >> 5;
    uint32_t g = ((((a >> 8) & 0x3Fu) * eva) + (((b >> 8) & 0x3Fu) * evb) + 16u) >> 5;
    uint32_t bl = ((((a >> 16) & 0x3Fu) * eva) + (((b >> 16) & 0x3Fu) * evb) + 16u) >> 5;
    return std::min(r,63u) | (std::min(g,63u)<<8) | (std::min(bl,63u)<<16);
}

uint32_t brighten(uint32_t c, uint32_t f, uint32_t bias = 8u) {
    const uint32_t r = (c & 0x3Fu) + ((((63u-(c&0x3Fu))*f)+bias)>>4);
    const uint32_t g0 = (c>>8)&0x3Fu;
    const uint32_t b0 = (c>>16)&0x3Fu;
    const uint32_t g = g0 + ((((63u-g0)*f)+bias)>>4);
    const uint32_t b = b0 + ((((63u-b0)*f)+bias)>>4);
    return std::min(r,63u)|(std::min(g,63u)<<8)|(std::min(b,63u)<<16);
}
uint32_t darken(uint32_t c, uint32_t f, uint32_t bias = 7u) {
    const uint32_t r0=c&0x3Fu,g0=(c>>8)&0x3Fu,b0=(c>>16)&0x3Fu;
    return (r0-(((r0*f)+bias)>>4)) |
           ((g0-(((g0*f)+bias)>>4))<<8) |
           ((b0-(((b0*f)+bias)>>4))<<16);
}

struct TextLine {
    // Latched register state for this line. Never g_unit: a threaded line
    // render must not observe a register write that landed after its latch.
    const Unit* u = nullptr;
    int engine = 0;
    int bg = 0;
    const uint8_t* palette = nullptr;
    const NdsVramRendererView* vram = nullptr;
    uint16_t cnt = 0;
    uint32_t sy = 0;
    uint32_t char_base = 0;
    uint32_t map_base = 0;
    uint32_t width_extra = 0;
    uint32_t cached_map_addr = UINT32_MAX;
    uint16_t cached_tile = 0;
};

TextLine prepare_text_line(const Unit& u, int engine, int bg, int y,
                           const uint8_t* palette,
                           const NdsVramRendererView* vram) {
    TextLine line{};
    line.u = &u;
    line.engine = engine;
    line.bg = bg;
    line.palette = palette;
    line.vram = vram;
    line.cnt = u.bgcnt[bg];
    const uint32_t size = line.cnt >> 14;
    line.sy = (u.bgy[bg] + y) & 0x1FFu;
    if (!(size & 2u)) line.sy &= 0xFFu;
    if ((line.cnt & 0x40u) && u.bg_mosaic_y)
        line.sy -= y % (u.bg_mosaic_y + 1u);
    line.char_base = (line.cnt & 0x003Cu) << 12;
    line.map_base = (line.cnt & 0x1F00u) << 3;
    if (!engine) {
        line.char_base += (u.dispcnt & 0x07000000u) >> 8;
        line.map_base += (u.dispcnt & 0x38000000u) >> 11;
    }
    line.width_extra = (line.cnt & 0x4000u) ? 0x100u : 0u;
    return line;
}

Pixel text_pixel(TextLine& line, int x) {
    const Unit& u = *line.u;
    const uint16_t cnt = line.cnt;
    const int bg = line.bg;
    uint32_t sx = (u.bgx[bg] + x) & 0x1FFu;
    const uint32_t size = cnt >> 14;
    if (!(size & 1u)) sx &= 0xFFu;
    if ((cnt & 0x40u) && u.bg_mosaic_x) sx -= x % (u.bg_mosaic_x + 1u);
    uint32_t map_addr = line.map_base;
    if (cnt & 0x8000u) {
        map_addr += (line.sy & 0x1F8u) << 3;
        if (cnt & 0x4000u) map_addr += (line.sy & 0x100u) << 3;
    } else map_addr += (line.sy & 0xF8u) << 3;
    map_addr += ((sx & 0xF8u) >> 2) + ((sx & line.width_extra) << 3);
    if (map_addr != line.cached_map_addr) {
        line.cached_map_addr = map_addr;
        line.cached_tile = static_cast<uint16_t>(
            bg_view16(*line.vram, line.engine, map_addr));
    }
    const uint16_t tile = line.cached_tile;
    uint32_t tx = sx & 7u, ty = line.sy & 7u;
    if (tile & 0x0400u) tx = 7u-tx;
    if (tile & 0x0800u) ty = 7u-ty;
    uint8_t index;
    uint16_t color;
    if (cnt & 0x0080u) {
        index = bg_view8(*line.vram, line.engine,
            line.char_base+((tile&0x3FFu)<<6)+(ty<<3)+tx);
        if (!index) return {};
        if (u.dispcnt & 0x40000000u) {
            const uint32_t slot = (bg<2 && (cnt&0x2000u)) ? 2u+bg : static_cast<uint32_t>(bg);
            color = static_cast<uint16_t>(nds_vram_read_bg_extpal(line.engine,(slot<<13)+((tile>>12)<<9)+(index<<1),2));
        } else color = view16(line.palette,index<<1);
    } else {
        const uint8_t packed = bg_view8(*line.vram, line.engine,
            line.char_base+((tile&0x3FFu)<<5)+(ty<<2)+(tx>>1));
        index = (tx&1u) ? packed>>4 : packed&0xFu;
        if (!index) return {};
        color = view16(line.palette,(((tile>>12)&0xFu)<<5)+(index<<1));
    }
    // NOTE: color is returned in raw 15-bit form; the per-tile line decoder
    // below is the primary path and its buffers hold 15-bit colors. This
    // per-pixel routine remains as the exact-semantics fallback for mosaic.
    return {color, static_cast<uint8_t>(1u << bg), 0,
            static_cast<uint8_t>(cnt & 3u), static_cast<uint8_t>(bg + 1), true};
}

// One decoded text-BG scanline. Per-pixel storage is the raw 15-bit color
// with bit 15 as the "opaque" flag; target/priority/order are per-layer
// constants on a text BG so they live once beside the buffer.
struct BgLine {
    std::array<uint16_t, kMaxAdaptiveWidth> color;  // bit15 = opaque
    uint8_t prio = 0;
    uint8_t target = 0;
    uint8_t order = 0;
};

enum class BgKind : uint8_t {
    None,
    Text,
    Affine,
    Extended,
};

BgKind bg_kind(const Unit& u, int bg) {
    if (bg < 0 || bg > 3) return BgKind::None;
    const uint32_t mode = u.dispcnt & 7u;
    if (bg < 2)
        return mode == 6u ? BgKind::None : BgKind::Text;
    if (bg == 2) {
        switch (mode) {
            case 0:
            case 1:
            case 3:
                return BgKind::Text;
            case 2:
            case 4:
                return BgKind::Affine;
            case 5:
                return BgKind::Extended;
            default:
                return BgKind::None;
        }
    }
    switch (mode) {
        case 0: return BgKind::Text;
        case 1:
        case 2:
            return BgKind::Affine;
        case 3:
        case 4:
        case 5:
            return BgKind::Extended;
        default:
            return BgKind::None;
    }
}

void decode_text_line(const Unit& u, int engine, int bg, int y,
                      const uint8_t* palette,
                      const NdsVramRendererView& vram, BgLine& out,
                      int start_x = 0, int width = 256) {
    TextLine line = prepare_text_line(u, engine, bg, y, palette, &vram);
    out.prio = static_cast<uint8_t>(line.cnt & 3u);
    out.target = static_cast<uint8_t>(1u << bg);
    out.order = static_cast<uint8_t>(bg + 1);

    if ((line.cnt & 0x40u) && u.bg_mosaic_x) {
        // Mosaic-X resamples per pixel; keep the exact per-pixel path.
        for (int x = 0; x < width; ++x) {
            const Pixel p = text_pixel(line, x + start_x);
            out.color[x] = p.valid
                ? static_cast<uint16_t>(p.color | 0x8000u) : 0u;
        }
        return;
    }

    const uint32_t size = line.cnt >> 14;
    const uint32_t sx_mask = (size & 1u) ? 0x1FFu : 0xFFu;
    const bool color256 = (line.cnt & 0x0080u) != 0;
    const bool extpal = color256 && (u.dispcnt & 0x40000000u);
    const uint32_t extpal_slot =
        (bg < 2 && (line.cnt & 0x2000u)) ? 2u + bg : static_cast<uint32_t>(bg);
    uint32_t row_base = line.map_base;
    if (line.cnt & 0x8000u) {
        row_base += (line.sy & 0x1F8u) << 3;
        if (line.cnt & 0x4000u) row_base += (line.sy & 0x100u) << 3;
    } else {
        row_base += (line.sy & 0xF8u) << 3;
    }

    int x = 0;
    while (x < width) {
        const uint32_t sx = (u.bgx[bg] + static_cast<uint32_t>(x + start_x)) & sx_mask;
        const uint32_t tx = sx & 7u;
        const int run = std::min<int>(static_cast<int>(8u - tx), width - x);
        const uint32_t map_addr =
            row_base + ((sx & 0xF8u) >> 2) + ((sx & line.width_extra) << 3);
        const uint16_t tile = static_cast<uint16_t>(
            bg_view16(vram, engine, map_addr));
        const bool hflip = (tile & 0x0400u) != 0;
        const uint32_t ty = (tile & 0x0800u) ? 7u - (line.sy & 7u)
                                             : (line.sy & 7u);
        if (color256) {
            const uint64_t row = bg_view64(vram, engine,
                line.char_base + ((tile & 0x3FFu) << 6) + (ty << 3));
            const uint8_t* const colors = !extpal ? palette :
                nds_vram_bg_extpal_row(engine, (extpal_slot << 13) +
                    (static_cast<uint32_t>(tile >> 12) << 9));
            for (int k = 0; k < run; ++k) {
                const uint32_t px = tx + static_cast<uint32_t>(k);
                const uint32_t sel = hflip ? 7u - px : px;
                const uint8_t index =
                    static_cast<uint8_t>(row >> (sel * 8u));
                if (!index) { out.color[x + k] = 0u; continue; }
                uint16_t color;
                if (!colors) {
                    color = static_cast<uint16_t>(nds_vram_read_bg_extpal(
                        engine,
                        (extpal_slot << 13) +
                            (static_cast<uint32_t>(tile >> 12) << 9) +
                            (uint32_t{index} << 1),
                        2));
                } else {
                    color = view16(colors, uint32_t{index} << 1);
                }
                out.color[x + k] = static_cast<uint16_t>(color | 0x8000u);
            }
        } else {
            const uint32_t row = bg_view32(vram, engine,
                line.char_base + ((tile & 0x3FFu) << 5) + (ty << 2));
            const uint32_t pal_base =
                (static_cast<uint32_t>(tile >> 12) & 0xFu) << 5;
            for (int k = 0; k < run; ++k) {
                const uint32_t px = tx + static_cast<uint32_t>(k);
                const uint32_t sel = hflip ? 7u - px : px;
                const uint8_t index =
                    static_cast<uint8_t>((row >> (sel * 4u)) & 0xFu);
                if (!index) { out.color[x + k] = 0u; continue; }
                out.color[x + k] = static_cast<uint16_t>(
                    view16(palette, pal_base + (uint32_t{index} << 1)) |
                    0x8000u);
            }
        }
        x += run;
    }
}

void begin_affine_line(const Unit& u, int bg, int y, int32_t* x, int32_t* yy) {
    const int affine = bg - 2;
    *x = u.refx_internal[affine];
    *yy = u.refy_internal[affine];
    if ((u.bgcnt[bg] & 0x0040u) && u.bg_mosaic_y) {
        const int mosaic_y = y % (static_cast<int>(u.bg_mosaic_y) + 1);
        *x -= mosaic_y * u.pb[affine];
        *yy -= mosaic_y * u.pd[affine];
    }
}

// BG2/BG3 affine reference accumulators advance once per line, but only on
// lines where that layer is actually decoded. The line render is a pure
// function of its latched Unit copy (which carries the pre-advance value), so
// the advance is applied to the master Unit by the scheduler-thread latch step
// -- never by a renderer. See docs/device_work_parallelization.md F4.
void advance_affine_line(Unit& u, int bg) {
    const int affine = bg - 2;
    u.refx_internal[affine] += u.pb[affine];
    u.refy_internal[affine] += u.pd[affine];
}

void setup_affine_output(const Unit& u, int bg, BgLine& out) {
    out.prio = static_cast<uint8_t>(u.bgcnt[bg] & 3u);
    out.target = static_cast<uint8_t>(1u << bg);
    out.order = static_cast<uint8_t>(bg + 1);
    out.color.fill(0u);
}

void decode_affine_line(const Unit& u, int engine, int bg, int y,
                        const uint8_t* palette,
                        const NdsVramRendererView& vram, BgLine& out,
                        int first_x = 0, int width = 256) {
    const uint16_t cnt = u.bgcnt[bg];
    setup_affine_output(u, bg, out);

    uint32_t coordmask = 0;
    uint32_t yshift = 0;
    switch (cnt & 0xC000u) {
        case 0x0000u: coordmask = 0x07800u; yshift = 7; break;
        case 0x4000u: coordmask = 0x0F800u; yshift = 8; break;
        case 0x8000u: coordmask = 0x1F800u; yshift = 9; break;
        default:      coordmask = 0x3F800u; yshift = 10; break;
    }
    const uint32_t overflowmask =
        (cnt & 0x2000u) ? 0u : ~(coordmask | 0x7FFu);
    uint32_t char_base = (cnt & 0x003Cu) << 12;
    uint32_t map_base = (cnt & 0x1F00u) << 3;
    if (!engine) {
        char_base += (u.dispcnt & 0x07000000u) >> 8;
        map_base += (u.dispcnt & 0x38000000u) >> 11;
    }
    yshift -= 3u;

    int32_t line_x = 0;
    int32_t line_y = 0;
    begin_affine_line(u, bg, y, &line_x, &line_y);
    const int affine = bg - 2;
    const int mosaic_width =
        (cnt & 0x0040u) ? static_cast<int>(u.bg_mosaic_x) + 1 : 1;
    for (int x = 0; x < width; ++x) {
        const int guest_x = x + first_x;
        const int sample_x = guest_x - ((guest_x % mosaic_width + mosaic_width) % mosaic_width);
        const int32_t final_x = line_x + sample_x * u.pa[affine];
        const int32_t final_y = line_y + sample_x * u.pc[affine];
        if ((static_cast<uint32_t>(final_x | final_y) & overflowmask) != 0u)
            continue;
        const uint32_t map_addr =
            map_base +
            ((((static_cast<uint32_t>(final_y) & coordmask) >> 11u)
               << yshift) +
             ((static_cast<uint32_t>(final_x) & coordmask) >> 11u));
        const uint8_t tile = bg_view8(vram, engine, map_addr);
        const uint32_t tile_x =
            (static_cast<uint32_t>(final_x) >> 8u) & 7u;
        const uint32_t tile_y =
            (static_cast<uint32_t>(final_y) >> 8u) & 7u;
        const uint8_t index = bg_view8(
            vram, engine,
            char_base + (uint32_t{tile} << 6u) + (tile_y << 3u) + tile_x);
        if (!index) continue;
        out.color[x] = static_cast<uint16_t>(
            view16(palette, uint32_t{index} << 1u) | 0x8000u);
    }
}

constexpr int64_t kSonicAffineFraction = int64_t{1} << 16;

int64_t sonic_affine_step(int coefficient, int width) {
    const int64_t value = int64_t{coefficient} * 256 * kSonicAffineFraction;
    return (value + (value >= 0 ? width / 2 : -width / 2)) / width;
}

// The stage callback retains the camera fraction before the ARM9 streamer
// rounds the position to whole pixels and computes the affine register.
int sonic_stage_phase_correction(int phase, int reference) {
    const int nominal = phase & ~255;
    if (reference < nominal - 16 || reference > nominal + 16) return 0;
    return phase - reference;
}

void decode_extended_line(const Unit& u, int engine, int bg, int y,
                          const uint8_t* palette,
                          const NdsVramRendererView& vram, BgLine& out,
                          int first_x = 0, int width = 256,
                          const SonicWorldMap* world_map = nullptr,
                          const SonicStageTerrain* terrain = nullptr,
                          bool scale_stage = false, int stage_crop = 0) {
    const uint16_t cnt = u.bgcnt[bg];
    setup_affine_output(u, bg, out);

    int32_t line_x = 0;
    int32_t line_y = 0;
    begin_affine_line(u, bg, y, &line_x, &line_y);
    const int affine = bg - 2;
    const int mosaic_width =
        (cnt & 0x0040u) ? static_cast<int>(u.bg_mosaic_x) + 1 : 1;

    if (cnt & 0x0080u) {
        uint32_t xmask = 0, ymask = 0, yshift = 0;
        switch (cnt & 0xC000u) {
            case 0x0000u:
                xmask = ymask = 0x07FFFu; yshift = 7; break;
            case 0x4000u:
                xmask = ymask = 0x0FFFFu; yshift = 8; break;
            case 0x8000u:
                xmask = 0x1FFFFu; ymask = 0x0FFFFu; yshift = 9; break;
            default:
                xmask = ymask = 0x1FFFFu; yshift = 9; break;
        }
        const uint32_t overflow_x = (cnt & 0x2000u) ? 0u : ~xmask;
        const uint32_t overflow_y = (cnt & 0x2000u) ? 0u : ~ymask;
        const uint32_t bitmap_base = (cnt & 0x1F00u) << 6u;
        const bool direct = (cnt & 0x0004u) != 0u;
        for (int x = 0; x < width; ++x) {
            const int guest_x = x + first_x;
            const int sample_x = guest_x - ((guest_x % mosaic_width + mosaic_width) % mosaic_width);
            const int32_t final_x = line_x + sample_x * u.pa[affine];
            const int32_t final_y = line_y + sample_x * u.pc[affine];
            if ((static_cast<uint32_t>(final_x) & overflow_x) ||
                (static_cast<uint32_t>(final_y) & overflow_y))
                continue;
            const uint32_t pixel =
                ((static_cast<uint32_t>(final_y) & ymask) >> 8u) *
                    (1u << yshift) +
                ((static_cast<uint32_t>(final_x) & xmask) >> 8u);
            if (direct) {
                const uint16_t color = bg_view16(
                    vram, engine, bitmap_base + (pixel << 1u));
                if (color & 0x8000u) out.color[x] = color;
            } else {
                const uint8_t index =
                    bg_view8(vram, engine, bitmap_base + pixel);
                if (index)
                    out.color[x] = static_cast<uint16_t>(
                        view16(palette, uint32_t{index} << 1u) | 0x8000u);
            }
        }
        return;
    }

    uint32_t coordmask = 0;
    uint32_t yshift = 0;
    switch (cnt & 0xC000u) {
        case 0x0000u: coordmask = 0x07800u; yshift = 7; break;
        case 0x4000u: coordmask = 0x0F800u; yshift = 8; break;
        case 0x8000u: coordmask = 0x1F800u; yshift = 9; break;
        default:      coordmask = 0x3F800u; yshift = 10; break;
    }
    const uint32_t overflowmask =
        (cnt & 0x2000u) ? 0u : ~(coordmask | 0x7FFu);
    uint32_t char_base = (cnt & 0x003Cu) << 12u;
    uint32_t map_base = (cnt & 0x1F00u) << 3u;
    if (!engine) {
        char_base += (u.dispcnt & 0x07000000u) >> 8u;
        map_base += (u.dispcnt & 0x38000000u) >> 11u;
    }
    const bool extpal = (u.dispcnt & 0x40000000u) != 0u;
    yshift -= 3u;
    const auto* stage_layer = terrain ? &terrain->layers[affine] : nullptr;
    if (stage_layer && ((!stage_layer->matches_vram && !stage_layer->streamer_map) ||
                        stage_layer->map_base != map_base))
        stage_layer = nullptr;
    const bool resample = scale_stage && mosaic_width == 1;
    const bool altitude_foreground = scale_stage && terrain && terrain->altitude_limit &&
        bg == 2 && cnt == 0x8010u;
    const bool frame_transform = resample && stage_layer && stage_layer->frame_pa;
    if (frame_transform) {
        // The guest publishes the affine registers after the camera
        // callback. The camera, upload and world-space sample must use
        // one frame even when that callback runs during visible scanout.
        line_x = terrain->origin.phase_x;
        line_y = terrain->origin.phase_y + y * stage_layer->frame_pd;
    } else if (resample && stage_layer && stage_layer->streamer_map && terrain->origin.valid &&
        !u.pb[affine] && !u.pc[affine] &&
        u.pa[affine] == terrain->origin.pixel_width && u.pd[affine] == terrain->origin.pixel_height) {
        line_x += sonic_stage_phase_correction(terrain->origin.phase_x, u.refx[affine]);
        line_y += sonic_stage_phase_correction(terrain->origin.phase_y, u.refy[affine]);
    }
    const int64_t step_x = resample
        ? sonic_affine_step(frame_transform ? stage_layer->frame_pa : u.pa[affine], width) : 0;
    const int64_t step_y = resample && !frame_transform ? sonic_affine_step(u.pc[affine], width) : 0;
    if (world_map && world_map->camera_x >= 0 && u.pa[affine] == 256)
        line_x = (world_map->camera_x - world_map->first_column * 8) * 256;
    int64_t scaled_x = int64_t{line_x} * kSonicAffineFraction + step_x * stage_crop;
    int64_t scaled_y = int64_t{line_y} * kSonicAffineFraction + step_y * stage_crop;
    const auto sample_column = [&](int x) {
        const int dx = scale_stage ? x * 256 / width : x + first_x;
        if (mosaic_width == 1) return dx;
        return dx - ((dx % mosaic_width + mosaic_width) % mosaic_width);
    };
    int left_margin_tile = std::numeric_limits<int>::min();
    int right_margin_tile = std::numeric_limits<int>::max();
    if (world_map && (first_x < 0 || first_x + width > 256)) {
        // Use the authored entry for the whole cell when it touches a margin.
        const int first_outer = line_x + sample_column(-first_x - 1) * u.pa[affine];
        const int last_outer = line_x + sample_column(256 - first_x) * u.pa[affine];
        const auto [low, high] = std::minmax({first_outer, last_outer});
        // Reserve every column touched by either seam over the affine
        // plane, so a sloped tile is not split between scanlines.
        const int mosaic_height =
            (cnt & 0x0040u) ? static_cast<int>(u.bg_mosaic_y) + 1 : 1;
        const int first_line_delta = -(y - y % mosaic_height) * u.pb[affine];
        const int last_line_delta =
            first_line_delta + (191 - 191 % mosaic_height) * u.pb[affine];
        left_margin_tile = (low + std::max(first_line_delta, last_line_delta)) >> 11;
        right_margin_tile = (high + std::min(first_line_delta, last_line_delta)) >> 11;
    }

    // An unrotated, unscaled plane without mosaic walks one texel per column.
    // Decode it a tile at a time; the sampled row is constant for the line.
    if (!world_map && !stage_layer && !altitude_foreground && !resample && !scale_stage &&
        mosaic_width == 1 && u.pa[affine] == 256 && u.pc[affine] == 0) {
        const uint32_t row = static_cast<uint32_t>(line_y);
        const uint32_t map_row = map_base +
            ((((row & coordmask) >> 11u) << yshift) << 1u);
        const uint32_t row_y = (row >> 8u) & 7u;
        const int end = width - stage_crop;
        for (int x = stage_crop; x < end;) {
            const uint32_t column = static_cast<uint32_t>(line_x + (x + first_x) * 256);
            const uint32_t first = (column >> 8u) & 7u;
            const int run = std::min<int>(static_cast<int>(8u - first), end - x);
            // Bits below 11 are never part of the overflow mask, so one test
            // covers every column of the tile.
            if ((column | row) & overflowmask) { x += run; continue; }
            const uint16_t tile = bg_view16(vram, engine,
                map_row + (((column & coordmask) >> 11u) << 1u));
            const uint32_t tile_y = (tile & 0x0800u) ? 7u - row_y : row_y;
            const uint64_t texels = bg_view64(vram, engine,
                char_base + ((uint32_t{tile} & 0x03ffu) << 6u) + (tile_y << 3u));
            if (texels) {
                const uint32_t flip = (tile & 0x0400u) ? 7u : 0u;
                const uint32_t slot = (static_cast<uint32_t>(bg) << 13u) +
                    (static_cast<uint32_t>(tile >> 12u) << 9u);
                const uint8_t* const colors =
                    extpal ? nds_vram_bg_extpal_row(engine, slot) : palette;
                for (int k = 0; k < run; ++k) {
                    const uint32_t texel = (first + static_cast<uint32_t>(k)) ^ flip;
                    const uint8_t index = static_cast<uint8_t>(texels >> (texel * 8u));
                    if (!index) continue;
                    const uint16_t color = colors
                        ? view16(colors, uint32_t{index} << 1u)
                        : static_cast<uint16_t>(nds_vram_read_bg_extpal(
                              engine, slot + (uint32_t{index} << 1u), 2));
                    out.color[x + k] = static_cast<uint16_t>(color | 0x8000u);
                }
            }
            x += run;
        }
        return;
    }

    int cached_x = 0, cached_y = 0;
    bool cached_cell = false, cached_present = false;
    uint16_t cached_tile = 0;
    uint32_t cached_row_address = ~0u;
    uint64_t cached_row = 0;
    for (int x = stage_crop; x < width - stage_crop; ++x, scaled_x += step_x, scaled_y += step_y) {
        int32_t final_x, final_y;
        if (resample) {
            // Sample the affine plane at each output column. Reusing the
            // nearest native column gives the terrain uneven pixel steps.
            final_x = static_cast<int32_t>((scaled_x + kSonicAffineFraction / 2) >> 16);
            final_y = static_cast<int32_t>((scaled_y + kSonicAffineFraction / 2) >> 16);
        } else {
            const int sample_x = sample_column(x);
            final_x = line_x + sample_x * u.pa[affine];
            final_y = line_y + sample_x * u.pc[affine];
        }
        const bool overflow = (static_cast<uint32_t>(final_x | final_y) & overflowmask) != 0u;
        if (overflow && !stage_layer) continue;
        const int x_tile = final_x >> 11;
        const int y_tile = final_y >> 11;
        if (!cached_cell || x_tile != cached_x || y_tile != cached_y) {
            cached_x = x_tile;
            cached_y = y_tile;
            cached_cell = true;
            cached_present = true;
            const bool margin = x_tile <= left_margin_tile || x_tile >= right_margin_tile;
            if (stage_layer) {
                // The affine registers describe the current camera even when
                // this plane's VRAM upload still starts at the previous one.
                // Keep its live entries in their original world positions.
                const int live_x = x_tile - stage_layer->origin_offset_x;
                const int live_y = y_tile - stage_layer->origin_offset_y;
                if (live_x >= 0 && live_y >= 0 &&
                    live_x < stage_layer->uploaded_columns && live_y < stage_layer->uploaded_rows &&
                    (!stage_layer->has_stale || !stage_layer->stale(live_x, live_y))) {
                    const int index = live_y * SonicStageTerrain::dma_tiles + live_x;
                    cached_tile = frame_transform ? stage_layer->frame_vram[index]
                        : bg_view16(vram, engine, map_base + index * 2u);
                } else {
                    cached_present = stage_layer->contains(x_tile, y_tile);
                    if (cached_present) cached_tile = stage_layer->tile(x_tile, y_tile);
                }
            } else if (world_map && margin) {
                const int map_x = std::clamp(world_map->first_column + x_tile, 0, kSonicMapWidth - 1);
                const int map_y = std::clamp(y_tile, 0, kSonicMapHeight - 1);
                cached_tile = world_map->entry(map_x, map_y);
            } else {
                const uint32_t tile_index =
                    (((static_cast<uint32_t>(final_y) & coordmask) >> 11u) << yshift) +
                    ((static_cast<uint32_t>(final_x) & coordmask) >> 11u);
                cached_tile = bg_view16(vram, engine, map_base + (tile_index << 1u));
            }
        }
        if (!cached_present) continue;
        const uint16_t tile = cached_tile;
        uint32_t tile_x =
            (static_cast<uint32_t>(final_x) >> 8u) & 7u;
        uint32_t tile_y =
            (static_cast<uint32_t>(final_y) >> 8u) & 7u;
        if (tile & 0x0400u) tile_x = 7u - tile_x;
        if (tile & 0x0800u) tile_y = 7u - tile_y;
        const uint32_t row_address = char_base + ((uint32_t{tile} & 0x03ffu) << 6u) + (tile_y << 3u);
        uint8_t index;
        if (!world_map) {
            if (row_address != cached_row_address) {
                cached_row_address = row_address;
                cached_row = bg_view64(vram, engine, row_address);
            }
            index = static_cast<uint8_t>(cached_row >> (tile_x * 8u));
        } else {
            index = bg_view8(vram, engine, row_address + tile_x);
        }
        if (!index) continue;
        uint16_t color = 0;
        const uint8_t* const colors = extpal ? nds_vram_bg_extpal_row(engine,
            (static_cast<uint32_t>(bg) << 13u) +
                (static_cast<uint32_t>(tile >> 12u) << 9u)) : palette;
        if (!colors) {
            color = static_cast<uint16_t>(nds_vram_read_bg_extpal(
                engine,
                (static_cast<uint32_t>(bg) << 13u) +
                    (static_cast<uint32_t>(tile >> 12u) << 9u) +
                    (uint32_t{index} << 1u),
                2));
        } else {
            color = view16(colors, uint32_t{index} << 1u);
        }
        // The solid filler tile in this plane otherwise masks the sky and
        // the glider, rings and enemies behind it in the wide compositor.
        if (altitude_foreground && tile == 0x03e5u && index == 113u && color == 0x7bffu)
            continue;
        out.color[x] = static_cast<uint16_t>(color | 0x8000u);
    }
}

void decode_bg_line(const Unit& u, int engine, int bg, int y,
                    const uint8_t* palette,
                    const NdsVramRendererView& vram, BgLine& out) {
    switch (bg_kind(u, bg)) {
        case BgKind::Text:
            decode_text_line(u, engine, bg, y, palette, vram, out);
            break;
        case BgKind::Affine:
            decode_affine_line(u, engine, bg, y, palette, vram, out);
            break;
        case BgKind::Extended:
            decode_extended_line(u, engine, bg, y, palette, vram, out);
            break;
        default:
            out.color.fill(0u);
            break;
    }
}

void put_obj(Pixel* line, int width, int x, const Pixel& p) {
    if (x < 0 || x >= width || !p.valid) return;
    // OAM index is resolved by visiting entries from 127 down to 0: an equal
    // priority pixel written later therefore has the lower (winning) index.
    // A numerically worse priority must not replace an existing front pixel.
    if (!line[x].valid || p.priority <= line[x].priority) line[x]=p;
}

// Same rule as put_obj for a sprite whose attributes are constant along the
// row. Only the color changes, so the template is never rebuilt per pixel.
inline void put_obj_color(Pixel* line, int width, int x, const Pixel& p, uint32_t color) {
    if (x < 0 || x >= width) return;
    Pixel& at = line[x];
    if (at.valid && p.priority > at.priority) return;
    std::memcpy(&at, &p, sizeof(Pixel));
    at.color = color;
}

// Copy a prebuilt blank row. Filling from a temporary makes the compiler
// reassemble the temporary for every element.
inline void clear_pixels(Pixel* out, int count) {
    static const std::array<Pixel, kMaxAdaptiveWidth> blank{};
    while (count > 0) {
        const int n = std::min(count, kMaxAdaptiveWidth);
        std::memcpy(out, blank.data(), n * sizeof(Pixel));
        out += n;
        count -= n;
    }
}

static bool moving_map_portrait(const Unit& u) {
    // USA TalkDemo slides an 80px BG2 cell between the LCD edge and
    // its resting pose. Leave stationary portraits and menu BG2 alone.
    const int x=-(int32_t(u.refx_internal[0])>>8);
    return (u.dispcnt&0x607u)==0x605u && u.bgcnt[1]==0x4604 && u.bgcnt[2]==0x4409 &&
        u.pa[0]==256 && !u.pc[0] && ((x<0 && x>-80) || (x>176 && x<256));
}
static bool map_corner(uint16_t a0,uint16_t a1,uint16_t a2) {
    return a0==0x0098 && a1==0x8008 && (a2>>12)==13;
}
void render_obj_line(const Unit& u, int engine, int line_y, Pixel* out,
                     int out_width,
                     const uint8_t* oam, const uint8_t* palette,
                     const NdsVramRendererView& vram,
                     uint8_t* obj_window = nullptr, bool expand_affine = false,
                     int boost_margin = -1, int object_origin = 0,
                     int map_right = 256, int slots = 128, Pixel* actors = nullptr, bool pause_hud = false, const uint8_t* managed = nullptr, int results_shift = 0, bool mapControl = false, bool extraHud = false, int extraHudMargin = 0, const NormalLifePlan* lives = nullptr) {
    clear_pixels(out, out_width);
    if (actors) clear_pixels(actors, out_width);
    if (obj_window) std::fill_n(obj_window, out_width, 0u);
    if (!(u.dispcnt&0x1000u)) return;
    static constexpr int widths[16]={8,16,8,8,16,32,8,8,32,32,16,8,64,64,32,8};
    static constexpr int heights[16]={8,8,16,8,16,8,32,8,32,16,32,8,64,32,64,8};
    const uint32_t oam_base=0;
    const uint32_t pal_base=0x200u;
    // Only expand the verified original slot; never consume an unrelated OAM
    // slot. No added iterations under the disabled or stock single-digit path.
    int life_slot=-1;
    if(lives && lives->valid && lives->slot<unsigned(slots) &&
       ((line_y-(lives->source.a0&255u))&255u)<16u) {
        const auto at=lives->slot*8;
        if(view16(oam,at)==lives->source.a0 && view16(oam,at+2)==lives->source.a1 &&
           view16(oam,at+4)==lives->source.a2) life_slot=int(lives->slot);
    }
    for (int ordinal=slots-1+(life_slot>=0);ordinal>=0;--ordinal) {
            const int n=ordinal-(life_slot>=0 && ordinal>life_slot);
            const auto* digit=life_slot==n?(ordinal>life_slot?&lives->units:&lives->tens):nullptr;
            const uint16_t a0=digit?digit->a0:view16(oam,oam_base+n*8);
            // Most of OAM is hidden or on other rows. Reject those first.
            if ((a0&0x0300u)==0x0200u) continue;
            {
                const int tallest=(a0&0x0300u)==0x0300u?128:64;
                if (((line_y-(a0&0xFF))&0xFF)>=tallest) continue;
            }
            const uint16_t a1=digit?digit->a1:view16(oam,oam_base+n*8+2), a2=digit?digit->a2:view16(oam,oam_base+n*8+4);
            if(mapControl && map_corner(a0,a1,a2)) continue;
            if(managed && managed[n]==8) continue;
            const int priority=(a2>>10)&3;
            const int shape=(a0>>14)&3,size=(a1>>14)&3, sp=shape|(size<<2);
            int w=widths[sp],h=heights[sp];
            const bool affine=a0&0x0100u;
            if (!affine && (a0&0x0200u)) continue;
            int bw=w,bh=h;
            if (affine && (a0&0x0200u)){bw*=2;bh*=2;}
            const int sy=a0&0xFF;
            int row=(line_y-sy)&0xFF;
            if (row>=bh) continue;
            const int raw_x = a1 & 511;
            // Map artwork can use coordinates past the old right edge.
            // A wrapped negative coordinate still represents the left edge.
            // Extra ring BAC cells are 16x16, normal OBJ, priority/palette zero;
            // only the two native ring animators own tiles 0 and 2 here.
            const bool extra_world_ring = extraHud && engine == 0 && !affine &&
                !(a0 & 0xff00u) && w == 16 && h == 16 && (a2 == 0u || a2 == 2u);
            const int extra_right = 256 + std::max(0, (out_width - 256) / 2 - extraHudMargin + 4);
            const int right = extra_world_ring ? std::max(map_right, extra_right) : map_right;
            const int sx = raw_x < right ? raw_x : raw_x - 512;
            // The Boost HUD uses normal tiles and a double-size affine pulse.
            // Its palette and tile layout distinguish it from world objects.
            // Pause and results can submit other objects before the HUD.
            // Its position, priority and palette stay the same.
            const bool hud_palette = boost_margin >= 0 && priority == 0 && (a2 >> 12) == 1;
            // Camera shake offsets the whole meter, including its affine
            // pulses. Test the nominal sprite bounds before the pulse padding.
            const int hud_x = sx + (bw - w) / 2;
            const int hud_y = sy >= 248 ? sy - 256 : sy;
            const bool hud_meter = hud_palette && w == 32 &&
                std::abs(hud_x - 1) <= 8 && hud_y >= 18 && hud_y < 170;
            const bool hud_counter = hud_palette && hud_x >= -12 && hud_x <= 63 &&
                (hud_y <= 15 || (hud_y >= 162 && hud_y <= 191));
            const bool left_hud = hud_meter || hud_counter;
            // Extra Zone native OBJ HUD uses palette 1 for ring cells and
            // the life digit, palette 2 for Sonic/Blaze life art and x.
            // Keep the timer at the center and do not anchor world objects.
            // Positions/shapes recorded in both Extra combat checkpoint OAMs.
            const int pal = a2 >> 12;
            const bool extra_ring = pal==1 && hud_y>=2 && hud_y<=8 &&
                ((w==32 && h==32 && hud_x==-4) ||
                 (w==64 && h==32 && hud_x==11) ||
                 (w==16 && h==16 && hud_x>=18 && hud_x<=54));
            const bool extra_life = (pal==2 && w==32 && h==32 && hud_x==1 && hud_y==170) ||
                (pal==2 && w==16 && h==16 && hud_x==20 && hud_y==176) ||
                (pal==1 && w==16 && h==16 && hud_x>=30 && hud_x<=50 && hud_y==176);
            const bool extra_left_hud = extraHud && priority==0 && !(a0&0x2000u) &&
                (extra_ring || extra_life);
            // Classify whole sprites before clipping or affine expansion.
            uint8_t anchor=0;
            const bool worldPrompt=managed && managed[n]==5;
            if(worldPrompt) anchor=0; // SwingSky overlaps the timer at its apex
            else if(managed && managed[n]==2) anchor=8; // bottom-centre reward
            else if(managed && managed[n]==3) anchor=3; // title card Go!
            else if(managed && managed[n]==6) anchor=9; // Demo Play
            else if(managed && managed[n]==7) anchor=10; // Press Start
            else if(managed && managed[n]==4) anchor=7; // enemy room label and digits
            else if(priority==0 && (a2>>12)==1) {
                // Hud_DrawTensionGauge stacks 32x8 strips up from y=170.
                // The last unscaled strip overlaps the lives counter's Y band.
                if(w==32 && h==8 && std::abs(hud_x-1)<=8 && hud_y>=18 && hud_y<170) anchor=5;
                else if(hud_y<18) anchor=hud_x<64 ? 2 : hud_x<192 ? 3 : 4;
                else if(hud_x<64) anchor=hud_y>=162 ? 6 : 5;
                else if(pause_hud && hud_x<192) anchor=7; // centered dialog
            }

            const bool scaled = expand_affine && affine && !left_hud;
            const auto ceil_div = [](int position, int divisor) {
                return position > 0 ? (position + divisor - 1) / divisor : position / divisor;
            };
            int output_sx = sx;
            int output_bw = bw;
            if (object_origin) {
                output_sx = sx + object_origin;
            } else if (extra_left_hud) {
                output_sx = sx + extraHudMargin;
            } else if (boost_margin >= 0 && left_hud) {
                output_sx = sx + boost_margin;
            } else if (scaled) {
                output_sx = ceil_div(sx * out_width, 256);
                output_bw = ceil_div((sx + bw) * out_width, 256) - output_sx;
            } else if (out_width > 256) {
                const int extra = (out_width - 256) / 2;
                if (engine == 0 && g_adaptive_hud_anchor) {
                    const int center = sx + bw / 2;
                    const int center_left =
                        (256 - g_adaptive_hud_center_width) / 2;
                    const int center_right =
                        center_left + g_adaptive_hud_center_width;
                    // Keep the title-configured center HUD band together and
                    // move authored left/right OBJ bands to the enhanced
                    // corners.
                    if (center < center_left)
                        output_sx = sx;
                    else if (center >= center_right)
                        output_sx = sx + extra * 2;
                    else
                        output_sx = sx + extra;
                } else {
                    output_sx = sx + extra;
                }
            }
            // Keep the name and act banners centered. Move whole tally cells together.
            const int middle = (sy + bh/2) & 255;
            if (results_shift && middle >= 32 && middle < 160) output_sx -= results_shift;
            if (output_sx <= -output_bw || output_sx >= out_width) continue;
            const int mode=(a0>>10)&3;
            if (mode==2 && !obj_window) continue;
            const bool color256=a0&0x2000u;
            const uint32_t tile=a2&0x3FFu;
            const uint8_t alpha=mode==1?0xFFu:0u;
            int16_t pa=0,pb=0,pc=0,pd=0;
            if(affine){
                const int group=(a1>>9)&0x1F;
                pa=static_cast<int16_t>(view16(oam,oam_base+group*32+6));
                pb=static_cast<int16_t>(view16(oam,oam_base+group*32+14));
                pc=static_cast<int16_t>(view16(oam,oam_base+group*32+22));
                pd=static_cast<int16_t>(view16(oam,oam_base+group*32+30));
            }
            if(!affine && mode!=3 && mode!=2){
                // Per-tile fast path (the decode_text_line treatment): for a
                // regular tile-mode OBJ, py and therefore the tile row are
                // per-line constants and px walks monotonically, so one
                // 32/64-bit row fetch feeds up to 8 pixels. Byte-identical to
                // the per-pixel loop below: same index-0 skip, same palette
                // lookups, one put_obj per pixel. Affine (non-monotonic px),
                // bitmap (different addressing) and OBJ-window coverage keep
                // the generic path.
                const int py=(a1&0x2000u)?h-1-row:row;
                uint32_t tile_index=tile;
                if(u.dispcnt&0x10u) {
                    tile_index <<= (u.dispcnt >> 20) & 3u;
                    tile_index += (py>>3)*(w>>3)*(color256?2u:1u);
                } else {
                    tile_index += (py>>3)*0x20u;
                }
                const bool hflip=a1&0x1000u;
                const bool use_extpal=(u.dispcnt&0x80000000u)!=0u;
                const uint32_t extpal_base=((a2>>12)&0xFu)<<9;
                const uint32_t pal16=pal_base+(((a2>>12)&0xFu)<<5);
                const uint8_t* const colors=!use_extpal ? palette+pal_base :
                    nds_vram_obj_extpal_row(engine,extpal_base);
                int dx=output_sx<0?-output_sx:0;
                const int dx_end=output_sx+bw>out_width
                    ? out_width-output_sx:bw;
                Pixel p{0,0x10u,alpha,static_cast<uint8_t>(priority),0,true};
                p.hud=anchor;
                p.managed=managed && managed[n] && !worldPrompt; p.slot=n;
                const bool world_actor=actors && !p.hud && !p.managed;
                while(dx<dx_end){
                    const int px=hflip?w-1-dx:dx;
                    const int tile_left=hflip?(px&7)+1:8-(px&7);
                    const int run=std::min(tile_left,dx_end-dx);
                    if(color256){
                        const uint32_t addr=(tile_index<<5)+((py&7)<<3)+((px>>3)<<6);
                        const uint64_t rowbits=obj_view64(vram,engine,addr);
                        for(int k=0;k<run;++k){
                            const int pxk=hflip?px-k:px+k;
                            const uint8_t index=static_cast<uint8_t>(rowbits>>((pxk&7)*8));
                            if(!index)continue;
                            uint16_t color;
                            if(!colors)color=static_cast<uint16_t>(nds_vram_read_obj_extpal(engine,extpal_base+(index<<1),2));
                            else std::memcpy(&color,colors+(index<<1),2);
                            const uint32_t color6=rgb6(color);
                            put_obj_color(out,out_width,output_sx+dx+k,p,color6);
                            if(world_actor) put_obj_color(actors,out_width,output_sx+dx+k,p,color6);
                        }
                    }else{
                        const uint32_t addr=(tile_index<<5)+((py&7)<<2)+((px>>3)<<5);
                        const uint32_t rowbits=obj_view32(vram,engine,addr);
                        for(int k=0;k<run;++k){
                            const int pxk=hflip?px-k:px+k;
                            const uint8_t index=(rowbits>>((pxk&7)*4))&0xFu;
                            if(!index)continue;
                            const uint32_t color6=rgb6(view16(palette,pal16+(index<<1)));
                            put_obj_color(out,out_width,output_sx+dx+k,p,color6);
                            if(world_actor) put_obj_color(actors,out_width,output_sx+dx+k,p,color6);
                        }
                    }
                    dx+=run;
                }
                continue;
            }
            // Map the host column to the sprite's affine plane before
            // rounding. Quantizing it to a DS column first repeats texels
            // unevenly and shifts their phase as the sprite moves.
            const int row_x = (row - bh / 2) * pb + (w << 7) - bw / 2 * pa;
            const int row_y = (row - bh / 2) * pd + (h << 7) - bw / 2 * pc;
            const int64_t step_x = scaled ? sonic_affine_step(pa, out_width) : 0;
            const int64_t step_y = scaled ? sonic_affine_step(pc, out_width) : 0;
            int64_t texture_x = int64_t{row_x - sx * pa} * kSonicAffineFraction + output_sx * step_x;
            int64_t texture_y = int64_t{row_y - sx * pc} * kSonicAffineFraction + output_sx * step_y;
            for(int dx=0;dx<output_bw;++dx, texture_x+=step_x, texture_y+=step_y){
                int px,py;
                if(affine){
                    px = scaled ? static_cast<int>((texture_x + kSonicAffineFraction / 2) >> 24) :
                        (dx * pa + row_x) >> 8;
                    py = scaled ? static_cast<int>((texture_y + kSonicAffineFraction / 2) >> 24) :
                        (dx * pc + row_y) >> 8;
                    if(px<0||px>=w||py<0||py>=h) continue;
                }else{
                    px=(a1&0x1000u)?w-1-dx:dx;
                    py=(a1&0x2000u)?h-1-row:row;
                }
                const int screen_x=output_sx+dx;
                if(screen_x<0||screen_x>=out_width)continue;
                uint16_t color=0; uint8_t index=0;
                if(mode==3){
                    const uint32_t bitmap_alpha = (a2 >> 12) & 0xFu;
                    if (!bitmap_alpha) continue;
                    uint32_t base;
                    if(u.dispcnt&0x40u){
                        if(u.dispcnt&0x20u)continue;
                        base=tile<<(7+((u.dispcnt>>22)&1u));
                        base+=(py*w+px)*2;
                    } else if (u.dispcnt & 0x20u) {
                        base=((tile&0x1Fu)<<4)+((tile&0x3E0u)<<7)+(py*256u+px)*2;
                    } else {
                        base=((tile&0xFu)<<4)+((tile&0x3F0u)<<7)+(py*128u+px)*2;
                    }
                    color=obj_view16(vram,engine,base);
                    if(!(color&0x8000u))continue;
                }else{
                    uint32_t tile_index=tile;
                    if(u.dispcnt&0x10u) {
                        tile_index <<= (u.dispcnt >> 20) & 3u;
                        tile_index += (py>>3)*(w>>3)*(color256?2u:1u);
                    } else {
                        tile_index += (py>>3)*0x20u;
                    }
                    if(color256){
                        const uint32_t addr=(tile_index<<5)+((py&7)<<3)+((px>>3)<<6)+(px&7);
                        index=obj_view8(vram,engine,addr);if(!index)continue;
                        if(u.dispcnt&0x80000000u)color=static_cast<uint16_t>(nds_vram_read_obj_extpal(engine,(((a2>>12)&0xFu)<<9)+(index<<1),2));
                        else color=view16(palette,pal_base+(index<<1));
                    }else{
                        const uint32_t addr=(tile_index<<5)+((py&7)<<2)+((px>>3)<<5)+((px&7)>>1);
                        const uint8_t v=obj_view8(vram,engine,addr);index=(px&1)?v>>4:v&0xFu;if(!index)continue;
                        color=view16(palette,pal_base+(((a2>>12)&0xFu)<<5)+(index<<1));
                    }
                }
                if (mode == 2) {
                    // OBJ-window sprites are invisible. Their nonzero tile
                    // indices define coverage; palette values and OBJ
                    // priority do not participate.
                    obj_window[screen_x] = 1u;
                    continue;
                }
                Pixel p{rgb6(color), 0x10u, alpha,
                        static_cast<uint8_t>(priority), 0, true};
                p.hud=anchor;
                p.managed=managed && managed[n] && !worldPrompt; p.slot=n;
                if(mode==3)p.alpha=static_cast<uint8_t>(std::min(16u,((a2>>12)&0xFu)+1u));
                put_obj(out,out_width,screen_x,p); if(actors && !p.hud && !p.managed) put_obj(actors,out_width,screen_x,p);
            }
    }
}

uint32_t compose(const Unit& u, const Pixel& top, const Pixel& below,
                 bool effects_enabled = true) {
    uint32_t c=top.color;
    const uint16_t target2=static_cast<uint16_t>(below.target)<<8;
    if (top.alpha5) {
        // 3D layer on top: whenever the pixel behind is a BLDCNT second
        // target, per-pixel 5-bit blending is forced regardless of the
        // selected color effect (melonDS ColorComposite coloreffect=4).
        if (u.bldcnt & target2) return blend5(c, below.color, top.alpha5);
        // Otherwise the 3D layer acts as BG0 (first-target bit 0x01) for
        // brightness effects only; alpha blend never applies here.
        if (effects_enabled && (u.bldcnt & top.target)) {
            switch ((u.bldcnt >> 6) & 3u) {
                case 2: return brighten(c, u.evy);
                case 3: return darken(c, u.evy);
            }
        }
        return c;
    }
    if(top.alpha && (u.bldcnt&target2)){
        const uint32_t eva=top.alpha==0xFFu?u.eva:top.alpha;
        c=blend(c,below.color,eva,top.alpha==0xFFu?u.evb:16u-eva);
    }else if(effects_enabled && (u.bldcnt&top.target)){
        switch((u.bldcnt>>6)&3u){
            case 1:if(u.bldcnt&target2)c=blend(c,below.color,u.eva,u.evb);break;
            case 2:c=brighten(c,u.evy);break;
            case 3:c=darken(c,u.evy);break;
        }
    }
    return c;
}

// ---- Per-line latch and per-render scratch --------------------------------
// A line render is a pure function of a latched register snapshot plus the
// memory views; it never reads g_unit and never mutates guest state. The
// scheduler thread owns the latch (and therefore the affine accumulators and
// the DISPCAPCNT enable latch). See docs/device_work_parallelization.md.
#include "effects.inc"

static uint32_t world_rgb6(uint32_t argb) {
    return ((argb>>18)&63) | ((argb>>2)&0x3f00) | ((argb&252)<<14);
}
static decltype(g_fb) effect_aux{}, effect_ref{};
static int effect_mode=0;
struct LineScratch {
    uint8_t *actor=nullptr;
    bool demoRow=false;
    Pixel actors[256]{};
    uint32_t* worldRow=nullptr;
    uint8_t* worldLayers=nullptr;
    const uint8_t* managed=nullptr;
    uint32_t* traceOwners=nullptr;
    int worldX=0,worldWidth=0;
    bool pauseHud=false,projected3D=false;
    uint32_t *command=nullptr, *aux=nullptr;

    std::array<BgLine, 4> bg_lines{};
    std::array<uint32_t, 256> comp6{};
    std::array<Pixel, kMaxAdaptiveWidth> wide_obj{};
    std::array<uint8_t, kMaxAdaptiveWidth> wide_window{};
    std::array<uint32_t, kMaxAdaptiveWidth> wide_comp6{};
    std::array<Pixel, 256> obj{};
    std::array<uint8_t, 256> obj_window{};
    // Profiling accumulators, merged into the module counters at a drain so
    // concurrent renders cannot tear them.
    uint64_t obj_ns = 0;
    uint64_t engine_ns[2] = {};
    uint64_t text_lines[2][5] = {};
    uint64_t no_effect_lines[2] = {};
    uint64_t scanlines = 0;
    uint64_t render_ns = 0;
    uint64_t direct_class_engine_a_ns[NDS_GPU2D_DIRECT_CLASS_COUNT] = {};
    uint64_t direct_extra_bg_mask_engine_a_ns[
        NDS_GPU2D_DIRECT_BG_MASK_COUNT] = {};
};

struct LineJob {
    Unit unit[2]{};
    const uint8_t* palette[2]{};
    const uint8_t* oam[2]{};
    const NdsVramRendererView* vram[2]{};
    NormalLifePlan normal_lives[2]{};
    // Owned copy: GPU3D::GetLine returns a pointer into shared scratch that is
    // valid only until the next call, and SoftRenderer::GetLine consumes
    // scanline-semaphore tokens, so only the scheduler thread may call it.
    std::array<uint32_t, 256> line3d_storage{};
    const uint32_t* line3d = nullptr;
    uint32_t buffer = 0;
    uint32_t screen[2]{};
    int y = 0;
    bool engine_active[2]{};
    bool bg0_3d = false;
    bool pc_raster = false;
    uint16_t sonic_wide_width = 0;
    uint8_t menu_foreground_layers = 0;
    bool sonic_world_map_hud = false;
    SonicPanorama panorama;
    const SonicWorldMap* world_map;
    const SonicStageTerrain* terrain;
    bool cap = false;
    uint32_t capw = 0;
    uint8_t direct_class = 0;
    uint8_t direct_extra_bg_mask = 0;
    // Staged display capture. The pixels are produced by whichever thread
    // renders the line; the write into guest VRAM, and the texture-generation
    // bump that goes with it, are applied by the scheduler thread in line
    // order at the next drain. capture_count == 0 means nothing was staged
    // (no capture on this line, or the destination bank is not LCDC-mapped,
    // in which case the hardware writes nothing either).
    std::array<uint16_t, 256> capture_pixels{};
    uint32_t capture_dstaddr = 0;
    uint32_t capture_dstbank = 0;
    uint32_t capture_count = 0;
};

// Cache only the otherwise invisible rows, using the original text-layer
// tile decoder and this frame's VRAM and palette. A background may wrap
// vertically, so require the two LCDs to agree on the intervening pixels
// instead of assuming that two equal BG control registers imply one map.
struct SonicCameraGap {
    static constexpr int max_height = 96;
    std::array<uint32_t, 256 * max_height> pixels{};
    int height = 0;
};
SonicCameraGap g_sonic_camera_gap[2];
int g_sonic_camera_gap_frames = 0;

void sonic_capture_camera_gap(const LineJob& job) {
    static const bool enabled = [] {
        const char* value = std::getenv("NDS_SONIC_SHARED_CAMERA");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    if (!enabled || job.y != 96) return;

    auto& result = g_sonic_camera_gap[job.buffer];
    result.height = 0;
    const int main_screen = static_cast<int>(job.screen[0]);
    const int previous_screen = g_present_main_route.screen(g_front);
    if (previous_screen >= 0 && main_screen != previous_screen)
        g_sonic_camera_gap_frames = 44;
    if (!g_sonic_camera_gap_frames) return;
    --g_sonic_camera_gap_frames;

    const int top_engine = main_screen;
    const int bottom_engine = 1 - top_engine;
    const Unit& top = job.unit[top_engine];
    const Unit& bottom = job.unit[bottom_engine];
    constexpr int bg = 1;
    if (!job.palette[top_engine] || !job.palette[bottom_engine] ||
        !job.vram[top_engine] || !job.vram[bottom_engine] ||
        !(top.dispcnt & 0x200u) || !(bottom.dispcnt & 0x200u) ||
        top.master_bright != 0 || bottom.master_bright != 0 ||
        bg_kind(top, bg) != BgKind::Text || bg_kind(bottom, bg) != BgKind::Text ||
        top.bgcnt[bg] != bottom.bgcnt[bg] || top.bgx[bg] != bottom.bgx[bg])
        return;
    const int wrap = top.bgcnt[bg] & 0x8000u ? 512 : 256;
    const int height = ((bottom.bgy[bg] - top.bgy[bg]) & (wrap - 1)) - 192;
    if (height <= 0 || height > SonicCameraGap::max_height) return;

    Unit shifted_bottom = bottom;
    shifted_bottom.bgy[bg] = (bottom.bgy[bg] - height) & (wrap - 1);
    for (int row = 0; row < height; ++row) {
        BgLine above{}, below{};
        decode_bg_line(top, top_engine, bg, 192 + row, job.palette[top_engine],
                       *job.vram[top_engine], above);
        decode_bg_line(shifted_bottom, bottom_engine, bg, row, job.palette[bottom_engine],
                       *job.vram[bottom_engine], below);
        for (int x = 0; x < 256; ++x) {
            const uint16_t pixel = above.color[x];
            if (!(pixel & 0x8000u) || pixel != below.color[x]) return;
            result.pixels[row * 256 + x] = to_rgb32(rgb6(pixel));
        }
    }
    result.height = height;
}

// The set of BG layers this engine decodes on this line. Single source of
// truth for the decoders and for the affine-accumulator advance (F4).
uint8_t bg_active_mask(const Unit& u, bool bg0_3d) {
    uint8_t mask = 0;
    for (int bg = 0; bg < 4; ++bg) {
        if (!(u.dispcnt & (0x100u << bg))) continue;
        if (bg == 0 && bg0_3d) continue;   // BG0's slot is the 3D layer
        if (bg_kind(u, bg) != BgKind::None) mask |= static_cast<uint8_t>(1u << bg);
    }
    return mask;
}

// Hand one native pixel to the expanded world: HUD anchors, sprites and the
// 3D layer. May replace the color behind a translucent sprite with the scenery.
inline void resolve_world_actor(int engine, int x, const Unit& u, const Pixel& top,
                                Pixel& below, uint8_t window_mask, LineScratch& sc) {
    sc.actor[x]=top.hud ? top.hud : (top.target==16 || top.alpha5 ? 1 : 0);
    if(sc.projected3D && sc.actor[x]==1) sc.actor[x]=0;
    // Blend against the visible scenery without changing DS capture.
    const int at=sc.worldX+x;
    if (sc.worldRow && unsigned(at)<unsigned(sc.worldWidth)) {
        auto& background=sc.worldRow[at];
        if (sc.worldLayers) {
            Pixel native=top;
            if(top.hud || top.managed || (sc.projected3D && top.alpha5)) {
                native=(window_mask&16) ? sc.actors[x] : Pixel{};
                if(!sc.projected3D && below.alpha5 &&
                   (!native.valid || below.priority<native.priority)) native=below;
            }
            auto& layer=sc.worldLayers[at];
            if(native.valid && (native.target==16 || native.alpha5) &&
               native.priority<=(layer>>5)) {
                Pixel under{};
                under.color=world_rgb6(background);
                under.target=layer&31;
                background=to_rgb32(compose(u,native,under,window_mask&32));
                layer=(native.priority<<5)|native.target;
                if(sc.traceOwners) sc.traceOwners[at]=native.target==16 ?
                    0x80000000u | (engine<<7) | native.slot : 3;
            }
            if(sc.actor[x]==1) sc.actor[x]=0;
        } else if (top.hud) {
            // The resolved DS texel goes to the new HUD anchor.
            // Restore the OBJ or polygon underneath at its world position.
            const auto& p=sc.actors[x];
            Pixel base=below;
            base.color=world_rgb6(background);
            if(p.valid && p.priority<=below.priority) {
                if(below.alpha5) base=below;
                background=to_rgb32(compose(u,p,base,window_mask&32));
            } else if(below.alpha5) {
                base.target=2;
                background=to_rgb32(compose(u,below,base,window_mask&32));
            }
        } else if(sc.actor[x]==1 && !(below.target&17) && !below.alpha5 &&
                  !(u.capture&0x80000000u)) {
            below.color=world_rgb6(background);
        }
    }
}

// ---- Native 256-column resolver --------------------------------------------
// Equivalent to the general per-pixel loop in compose_line6 for an ordinary DS
// line (no panorama) and for a wide scene without per-panorama rules: no
// widescreen terrain, no HD layer export, no foreground mask. Layer keys (priority, order) are unique, so the two front layers can be
// resolved one whole layer at a time, back to front, using byte source ids.
// Only pixels fronted by an OBJ or the 3D layer need the full Pixel treatment.
struct NativeLayers {
    enum : uint8_t { Backdrop = 0, Bg = 1, Model = 5, Object = 6 };
    alignas(32) uint8_t top[kMaxAdaptiveWidth];
    alignas(32) uint8_t below[kMaxAdaptiveWidth];
    alignas(32) uint8_t window[kMaxAdaptiveWidth];
    alignas(32) uint8_t cover[kMaxAdaptiveWidth];
    alignas(32) uint8_t object[kMaxAdaptiveWidth];
};

inline __attribute__((always_inline)) void native_push(NativeLayers& s, uint8_t id, int from, int to) {
    uint8_t* __restrict top = s.top;
    uint8_t* __restrict below = s.below;
    const uint8_t* __restrict cover = s.cover;
    for (int x = from; x < to; ++x) {
        const uint8_t m = cover[x], t = top[x];
        below[x] = static_cast<uint8_t>((t & m) | (below[x] & ~m));
        top[x] = static_cast<uint8_t>((id & m) | (t & ~m));
    }
}

inline void native_window_fill(uint8_t* out, uint8_t left, uint8_t right, uint8_t mask) {
    if (left < right) std::memset(out + left, mask, right - left);
    else if (left > right) {
        std::memset(out + left, mask, 256 - left);
        std::memset(out, mask, right);
    }
}

// Paint in reverse precedence: outside, OBJ window, window 1, window 0.
void native_window_line(const Unit& u, uint8_t y, const uint8_t* obj_window, uint8_t* out) {
    const uint8_t* const win = u.win;
    std::memset(out, win[10], 256);
    if (u.dispcnt & 0x8000u)
        for (int x = 0; x < 256; ++x) if (obj_window[x]) out[x] = win[11];
    if ((u.dispcnt & 0x4000u) && nds_gpu2d_window_contains(y, win[7], win[6]))
        native_window_fill(out, win[3], win[2], win[9]);
    if ((u.dispcnt & 0x2000u) && nds_gpu2d_window_contains(y, win[5], win[4]))
        native_window_fill(out, win[1], win[0], win[8]);
}

// Columns [start, end) of a canvas whose DS viewport begins at `inset`. Wide
// planes cover the canvas; the others exist only inside the viewport.
template <bool Wide>
void compose_native_pixels(int engine, int y, const Unit& u, const Pixel& backdrop,
                           const std::array<BgLine, 4>& bg_lines, const int* active_bgs,
                           size_t bg_count, const Pixel* obj, const uint8_t* obj_window,
                           const uint32_t* line3d, uint8_t prio3d, uint32_t* out,
                           LineScratch& sc, int start = 0, int end = 256, int inset = 0,
                           const bool* wide_plane = nullptr,
                           uint32_t* foreground_mask = nullptr, uint8_t foreground_layers = 0,
                           const uint8_t* oam = nullptr) {
    const int from = Wide ? start : 0, to = Wide ? end : 256;
    NativeLayers s;
    const bool windowed = (u.dispcnt & NDS_GPU2D_DISPCNT_WINDOW_ENABLE_MASK) != 0u;
    if (windowed && !Wide) native_window_line(u, static_cast<uint8_t>(y), obj_window, s.window);
    if (windowed && Wide) {
        const NdsGpu2dWindowState state{u.dispcnt, u.win};
        for (int x = from; x < to; ++x)
            s.window[x] = nds_gpu2d_window_mask(
                state, static_cast<uint8_t>(std::clamp(x - inset, 0, 255)),
                static_cast<uint8_t>(y), obj_window[x] != 0u);
    }
    // Planes confined to the viewport are addressed from its left edge.
    const uint16_t* plane[4]{};
    for (size_t i = 0; i < bg_count; ++i)
        plane[i] = bg_lines[i].color.data() - (Wide && !wide_plane[i] ? inset : 0);
    std::memset(s.top + from, NativeLayers::Backdrop, to - from);
    std::memset(s.below + from, NativeLayers::Backdrop, to - from);
    unsigned object_priorities = 0;
    for (int x = from; x < to; ++x) {
        const uint8_t key = obj[x].valid ? obj[x].priority : 0xffu;
        s.object[x] = key;
        object_priorities |= 1u << (key & 7u);
    }
    const auto clip = [&](uint8_t bit) {
        if (!windowed) return;
        for (int x = from; x < to; ++x)
            s.cover[x] &= static_cast<uint8_t>((s.window[x] & bit) ? 0xffu : 0u);
    };
    for (int priority = 3; priority >= 0; --priority) {
        for (size_t i = bg_count; i-- > 0;) {
            const BgLine& l = bg_lines[i];
            if (l.prio != priority) continue;
            const uint16_t* const color = plane[i];
            int left = from, right = to;
            if (Wide && !wide_plane[i]) {
                left = std::clamp(inset, from, to);
                right = std::clamp(inset + 256, from, to);
                std::memset(s.cover + from, 0, left - from);
                std::memset(s.cover + right, 0, to - right);
            }
            for (int x = left; x < right; ++x)
                s.cover[x] = static_cast<uint8_t>(static_cast<int16_t>(color[x]) >> 15);
            clip(static_cast<uint8_t>(1u << active_bgs[i]));
            native_push(s, static_cast<uint8_t>(NativeLayers::Bg + i), from, to);
        }
        // BG0's slot is the 3D layer whenever line3d is supplied, so it sorts
        // in front of every other background of the same priority.
        if (line3d && prio3d == priority) {
            for (int x = from; x < to; ++x)
                s.cover[x] = static_cast<uint8_t>((line3d[x] & 0x1f000000u) ? 0xffu : 0u);
            clip(0x01u);
            native_push(s, NativeLayers::Model, from, to);
        }
        if (object_priorities & (1u << priority)) {
            const uint8_t p = static_cast<uint8_t>(priority);
            for (int x = from; x < to; ++x)
                s.cover[x] = static_cast<uint8_t>(s.object[x] == p ? 0xffu : 0u);
            clip(0x10u);
            native_push(s, NativeLayers::Object, from, to);
        }
    }

    const auto fetch = [&](uint8_t id, int x) -> Pixel {
        if (id == NativeLayers::Backdrop) return backdrop;
        if (id == NativeLayers::Object) return obj[x];
        if (id == NativeLayers::Model) {
            const uint32_t c = line3d[x];
            return Pixel{c & 0x003F3F3Fu, 0x01u, 0, prio3d, 1, true,
                         static_cast<uint8_t>((c >> 24) & 0x1Fu)};
        }
        const BgLine& l = bg_lines[id - NativeLayers::Bg];
        return Pixel{rgb6(static_cast<uint16_t>(plane[id - NativeLayers::Bg][x] & 0x7FFFu)),
                     l.target, 0, l.prio, l.order, true};
    };
    const auto target_of = [&](uint8_t id) -> uint8_t {
        return id == NativeLayers::Backdrop ? backdrop.target :
               id == NativeLayers::Object ? 0x10u :
               id == NativeLayers::Model ? 0x01u : bg_lines[id - NativeLayers::Bg].target;
    };
    if (foreground_mask) {
        // The mask depends only on which layer won, as in compose_line6.
        uint32_t of[7]{};
        for (uint8_t id = 0; id < NativeLayers::Bg + bg_count; ++id)
            of[id] = foreground_layers != 0x40u && (target_of(id) & foreground_layers) ? 0xffffffffu : 0u;
        const uint32_t object = foreground_layers != 0x40u && (0x10u & foreground_layers) ? 0xffffffffu : 0u;
        for (int x = from; x < to; ++x) {
            const uint8_t t = s.top[x];
            if (t < NativeLayers::Model) foreground_mask[x] = of[t];
            else if (t == NativeLayers::Model)
                foreground_mask[x] = foreground_layers != 0x40u ||
                    ((line3d[x] >> 24) & 0x1Fu) == 31u ? 0xffffffffu : 0u;
            else foreground_mask[x] = foreground_layers != 0x40u && (foreground_layers & 0x80u) &&
                    (oam[8 * obj[x].slot + 1] & 0xc0u) == 0u &&
                    (oam[8 * obj[x].slot + 3] & 0xc0u) == 0x80u ? 0xfeffffffu : object;
        }
    }
    const unsigned effect = (u.bldcnt >> 6) & 3u;
    // What compose() would find for each layer as the pixel behind.
    bool second[7];
    for (uint8_t id = 0; id < 7; ++id)
        second[id] = (id == NativeLayers::Backdrop || id >= NativeLayers::Model ||
                      size_t(id - NativeLayers::Bg) < bg_count) &&
            (u.bldcnt & (uint16_t(target_of(id)) << 8)) != 0u;
    const bool model_effect = effect >= 2u && (u.bldcnt & 0x01u);
    const bool object_effect = effect != 0u && (u.bldcnt & 0x10u);
    for (int x = from; x < to;) {
        const uint8_t t = s.top[x], b = s.below[x];
        if (t < NativeLayers::Model) {
            // Background or backdrop in front: no OBJ/3D ownership, no per-pixel
            // alpha, so the whole run shares one color effect.
            const bool effects = !windowed || (s.window[x] & 0x20u);
            int last = x + 1;
            if (windowed)
                while (last < to && s.top[last] == t && s.below[last] == b &&
                       s.window[last] == s.window[x]) ++last;
            else
                while (last < to && s.top[last] == t && s.below[last] == b) ++last;
            if (!Wide && sc.actor) std::memset(sc.actor + x, 0, last - x);
            if (t == NativeLayers::Backdrop) std::fill(out + x, out + last, backdrop.color);
            else {
                const uint16_t* const color = plane[t - NativeLayers::Bg];
                for (int n = x; n < last; ++n)
                    out[n] = rgb6(static_cast<uint16_t>(color[n] & 0x7FFFu));
            }
            if (effects && (u.bldcnt & target_of(t))) {
                if (effect == 1u) {
                    if (u.bldcnt & (uint16_t(target_of(b)) << 8))
                        for (int n = x; n < last; ++n)
                            out[n] = blend(out[n], fetch(b, n).color, u.eva, u.evb);
                } else if (effect == 2u) {
                    for (int n = x; n < last; ++n) out[n] = brighten(out[n], u.evy);
                } else if (effect == 3u) {
                    for (int n = x; n < last; ++n) out[n] = darken(out[n], u.evy);
                }
            }
            x = last;
            continue;
        }
        const uint8_t window_mask = windowed ? s.window[x] : 0x3Fu;
        if (Wide || !sc.actor) {
            // No blend and no brightness: compose() returns the front color.
            if (t == NativeLayers::Model
                    ? !second[b] && !(model_effect && (window_mask & 0x20u))
                    : !(second[b] && obj[x].alpha) && !(object_effect && (window_mask & 0x20u))) {
                out[x] = t == NativeLayers::Model ? line3d[x] & 0x003F3F3Fu : obj[x].color;
                ++x;
                continue;
            }
        }
        const Pixel top = fetch(t, x);
        Pixel below = fetch(b, x);
        if (!Wide && sc.actor) resolve_world_actor(engine, x, u, top, below, window_mask, sc);
        out[x] = compose(u, top, below, (window_mask & 0x20u) != 0u);
        ++x;
    }
}

// Composite one scanline into the internal 6-bit format (channels at bits
// 0-5/8-13/16-21) including the 3D layer when BG0 is redirected to it.
// This is the general-path twin of the dst-direct fast paths in
// render_engine_line, which carry the same layer/priority/blend rules but
// skip the 3D layer and the 6-bit intermediate.
void compose_line6(int engine, int y, const Unit& u, const uint8_t* palette,
                   const uint8_t* oam, const NdsVramRendererView& vram,
                   const uint32_t* line3d, bool bg0_3d, uint32_t* out,
                   LineScratch& sc, PcRasterLayers* layers,
                   uint32_t* foreground_mask, uint8_t foreground_layers,
                   int width = 256, bool reuse_backgrounds = false,
                   NdsSonicPanorama panorama = NdsSonicPanorama::None,
                   bool options_front = false, int visible_width = 256,
                   const SonicWorldMap* world_map = nullptr,
                   const SonicStageTerrain* terrain = nullptr, int hud_inset = 16,
                   const NormalLifePlan* lives = nullptr) {
    const bool wide = width > 256;
    const bool scene = panorama != NdsSonicPanorama::None;
    const int overscan = (width - 256) / 2;
    const int crop = (width - visible_width) / 2;
    // The Tails art and touch-screen controls are on different engines,
    // so their object coordinates have different origins in the shared scene.
    // Split the extra space between the outer margins and the two columns.
    const int results_shift = panorama == NdsSonicPanorama::Results ? (visible_width-256)/4 : 0;
    const int model_shift = results_shift ? results_shift + margins::resultsInset - margins::resultsSlide : 0;
    int object_origin = 0;
    if (panorama == NdsSonicPanorama::Options)
        object_origin = options_front ? (width + visible_width) / 2 - 256 : crop - 127;
    else if (panorama == NdsSonicPanorama::MainMenu)
        object_origin = crop;
    auto* obj = wide ? sc.wide_obj.data() : sc.obj.data();
    auto* obj_window = wide ? sc.wide_window.data() : sc.obj_window.data();
    const auto obj_start = profiling() ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};
    // A double-size OBJ starts at -15 during the moving Boost pulse.
    const bool anchor_hud = panorama == NdsSonicPanorama::Gameplay ||
                            panorama == NdsSonicPanorama::BossBattle || !scene;
    const int boost_margin = wide && anchor_hud ? crop + hud_inset : -1;
    if ((panorama == NdsSonicPanorama::Options && !options_front) ||
        (panorama == NdsSonicPanorama::CharacterArt && y >= 149)) {
        std::fill_n(obj, width, Pixel{});
        std::fill_n(obj_window, width, 0u);
    } else {
        const int map_right = panorama == NdsSonicPanorama::WorldMap && engine == 0 &&
            !(u.dispcnt & 0x0600u) ? 256 + (visible_width - 256 + 1) / 2 : 256;
        render_obj_line(u, engine, y, obj, width, oam, palette, vram,
                        obj_window, wide && !scene, boost_margin, object_origin, map_right, 128,
                        sc.actor && width==256 ? sc.actors : nullptr, sc.pauseHud, sc.managed, results_shift, panorama==NdsSonicPanorama::WorldMap && engine==0,
                        wide && panorama==NdsSonicPanorama::ExtraBattle && engine==0, crop + 4, lives);
        if(sc.demoRow && width>=256)
            for(int x=0;x<256;++x) if(sc.actors[x].valid)
                obj[(width-256)/2+x]=sc.actors[x];
    }
    if (profiling()) {
        sc.obj_ns += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - obj_start).count());
    }
    const uint16_t backdrop15 = view16(palette, 0);
    const Pixel backdrop{rgb6(backdrop15), 0x20u, 0, 4, 5, true};
    std::array<BgLine, 4>& bg_lines = sc.bg_lines;
    size_t bg_count = 0;
    int active_bgs[4];
    uint8_t active_mask = bg_active_mask(u, bg0_3d);
    if (panorama == NdsSonicPanorama::Options)
        active_mask &= options_front ? 0x03u : 0x0cu;
    for (int bg = 0; bg < 4; ++bg)
        if (active_mask & (1u << bg)) active_bgs[bg_count++] = bg;
    std::array<bool, 4> span{};
    for (size_t i = 0; i < bg_count; ++i) {
        const int bg = active_bgs[i];
        const auto kind = bg_kind(u, bg);
        if (terrain && bg >= 2 && (u.bgcnt[bg] & 0xc080u) == 0x8000u &&
            kind == BgKind::Extended) {
            span[i] = true;
            decode_extended_line(u, engine, bg, y, palette, vram, bg_lines[i],
                                 0, width, nullptr, terrain, true, crop);
            continue;
        }
        // Extend the regular acts' scrolling text plane around its native
        // center so parallax features retain their scale and position.
        if (terrain && bg == 1 && kind == BgKind::Text && (u.bgcnt[bg] & 0xc000u) == 0xc000u) {
            span[i] = true;
            auto& line = bg_lines[i];
            if ((terrain->fit_water_palace_backdrop || terrain->altitude_limit) && visible_width > 256) {
                // These stages have fixed-width scenery within the wrapping map.
                // Fit the complete live scanline to the visible canvas. Writing
                // backwards preserves the source pixels during expansion.
                decode_text_line(u, engine, bg, y, palette, vram, line);
                for (int x = visible_width - 1; x >= 0; --x)
                    line.color[crop + x] = line.color[x * 256 / visible_width];
            } else {
                decode_text_line(u, engine, bg, y, palette, vram, line, -overscan, width);
            }
            continue;
        }
        if (reuse_backgrounds) continue;
        const bool special_intro_prompt = panorama == NdsSonicPanorama::Special &&
            engine == 0 && bg == 2;
        const bool special_tutorial_arc = panorama == NdsSonicPanorama::SpecialTrack &&
            engine == 0 && bg == 1;
        // Only panorama backgrounds with real coverage can sample outside
        // the DS viewport. Fixed panels and portraits keep their own origin.
        span[i] = panorama == NdsSonicPanorama::Scene ||
                  panorama == NdsSonicPanorama::ExtraBattle ||
                  panorama == NdsSonicPanorama::ExtraFinale ||
                  panorama == NdsSonicPanorama::ExtraTeamAttack ||
                  panorama == NdsSonicPanorama::ExtraResults ||
                  panorama == NdsSonicPanorama::ExtraFarewell ||
                  panorama == NdsSonicPanorama::BossTransition ||
                  panorama == NdsSonicPanorama::BossBattle ||
                  panorama == NdsSonicPanorama::Gameplay ||
                  panorama == NdsSonicPanorama::Special ||
                  panorama == NdsSonicPanorama::SpecialEmeralds ||
                  panorama == NdsSonicPanorama::SpecialTrack ||
                  panorama == NdsSonicPanorama::Opening ||
                  (panorama == NdsSonicPanorama::StageReady && engine == 1) ||
                  (panorama == NdsSonicPanorama::Title && bg == 3) ||
                  (panorama == NdsSonicPanorama::Options && !options_front && bg == 3) ||
                  (panorama == NdsSonicPanorama::CharacterArt && bg == 2) ||
                  (panorama == NdsSonicPanorama::Results && bg == 1) ||
                  (panorama == NdsSonicPanorama::WorldMap && bg == 3);
        // The boss text plane scrolls through a hidden part of its 512-wide
        // tilemap between pages. Keep that copy inside the native viewport.
        const bool boss_dialogue_text = (panorama == NdsSonicPanorama::Scene ||
            panorama == NdsSonicPanorama::ExtraBattle ||
            panorama == NdsSonicPanorama::ExtraFinale ||
            panorama == NdsSonicPanorama::ExtraTeamAttack ||
            panorama == NdsSonicPanorama::ExtraResults ||
            panorama == NdsSonicPanorama::ExtraFarewell) &&
            engine == 0 && bg == 1 && kind == BgKind::Text && u.bgcnt[1] == 0x4604u;
        span[i] &= !special_intro_prompt && !special_tutorial_arc && !boss_dialogue_text;
        // The Main Menu wipe planes are 512-wide maps with the strip in
        // their first 256 columns. Keep the menu's left-aligned origin.
        const bool menu_wipe = panorama == NdsSonicPanorama::MainMenu &&
            bg < 3 && kind == BgKind::Text && (u.bgcnt[bg] & 0xfffcu) == 0x4084u;
        if (menu_wipe) {
            span[i] = true;
            decode_text_line(u, engine, bg, y, palette, vram, bg_lines[i], -crop, width);
        } else if (!span[i])
            decode_bg_line(u, engine, bg, y, palette, vram, bg_lines[i]);
        else if (kind == BgKind::Text)
            decode_text_line(u, engine, bg, y, palette, vram, bg_lines[i], -overscan, width);
        else if (kind == BgKind::Affine)
            decode_affine_line(u, engine, bg, y, palette, vram, bg_lines[i], -overscan, width);
        else
            decode_extended_line(u, engine, bg, y, palette, vram, bg_lines[i], -overscan, width,
                                 panorama == NdsSonicPanorama::WorldMap && bg == 3 ? world_map : nullptr);
    }
    const uint8_t prio3d = static_cast<uint8_t>(u.bgcnt[0] & 3u);
    const bool fixed_bg0 = bg_kind(u, 0) == BgKind::Text;
    const NdsGpu2dWindowState window_state{u.dispcnt, u.win};
    const auto ready_ribbon = [](uint16_t pixel) {
        return pixel == 0xfde2u || pixel == 0xfd40u || pixel == 0xff06u;
    };
    const bool extend_plates = wide &&
        (panorama == NdsSonicPanorama::Results ||
         panorama == NdsSonicPanorama::ExtraResults ||
         ((panorama == NdsSonicPanorama::Special ||
           panorama == NdsSonicPanorama::SpecialEmeralds) && y < 51) ||
         (panorama == NdsSonicPanorama::StageReady && engine == 1 && y >= 148 && y < 180));
    const bool rails = panorama != NdsSonicPanorama::Results &&
                       panorama != NdsSonicPanorama::ExtraResults;
    const auto rail_color = [](uint32_t color) {
        const auto value = color & 63u;
        return color == value * 0x010101u;
    };
    const auto same_obj = [](const Pixel& a, const Pixel& b) {
        return b.valid && a.color == b.color && a.priority == b.priority && a.alpha == b.alpha;
    };
    std::array<std::array<uint16_t, 2>, 4> bg_plates{};
    std::array<Pixel, 2> obj_plates{};
    if (extend_plates) {
        for (int side = 0; side < 2; ++side) {
            const int edge = side ? 255 : 0;
            const int step = side ? -1 : 1;
            const auto& object = obj[overscan + edge];
            if (object.valid && (!rails || rail_color(object.color))) {
                bool flat = true;
                for (int n = 1; n < 6; ++n)
                    flat &= same_obj(object, obj[overscan + edge + n * step]);
                if (flat && (!results_shift || y < 32 || y >= 160)) obj_plates[side] = object;
            }
            for (size_t i = 0; i < bg_count; ++i) {
                const auto& line = bg_lines[i];
                const int column = edge + (span[i] ? overscan : 0);
                const uint16_t color = line.color[column];
                if (!(color & 0x8000u) || (rails && !rail_color(rgb6(color)))) continue;
                bool flat = true;
                for (int n = 1; n < 6; ++n)
                    flat &= color == line.color[column + n * step];
                if (flat) bg_plates[i][side] = color;
            }
        }
    }
    if (!scene && !wide && !terrain && !options_front && !reuse_backgrounds && !layers &&
        !sc.command) {
        compose_native_pixels<false>(engine, y, u, backdrop, bg_lines, active_bgs, bg_count, obj,
                                     obj_window, bg0_3d ? line3d : nullptr, prio3d, out, sc, 0, 256, 0,
                                     nullptr, foreground_mask, foreground_layers, oam);
        return;
    }
    const bool anchor_scene_left = panorama == NdsSonicPanorama::Options ||
                                   panorama == NdsSonicPanorama::MainMenu;
    uint32_t map_tint = 0;
    if (panorama == NdsSonicPanorama::WorldMap && line3d && u.bldcnt == 0x1841u) {
        // This map blends a flat 3D quad over the tiles. Both native
        // edges have identical coverage on the rows spanned by the quad.
        const uint32_t left = line3d[overscan + 5];
        const uint32_t right = line3d[overscan + 250];
        if (left == right && ((left >> 24) & 31u)) map_tint = left;
    }
    // The rounded 3D target contains padding columns outside the viewport.
    // Both wide presentation paths consume only the selected canvas.
    const int start = (scene || terrain) ? crop : 0;
    const int end = (scene || terrain) ? crop + visible_width : width;
    // The post-score farewell has its own fixed sky quad. At 16:9 the
    // real 3D sky extends only partway into the added margins. Repair only
    // contiguous black/transparent raw 3D edges, before 2D portraits or
    // dialogue are composited. Reflect sky samples exclusively from the
    // already rendered extra margin; never sample the native 256px image.
    std::array<uint32_t,kMaxAdaptiveWidth> farewell_line;
    if (panorama == NdsSonicPanorama::ExtraFarewell && engine == 0 &&
        bg0_3d && line3d && visible_width > 256 && width <= kMaxAdaptiveWidth) {
        const int native_left = overscan, native_right = overscan+256;
        const auto empty = [&](int x) {
            return !(line3d[x] & 0x1f000000u) || !(line3d[x] & 0x003f3f3fu);
        };
        int left=start, right=end;
        while (left<native_left && empty(left)) ++left;
        while (right>native_right && empty(right-1)) --right;
        // Require at least three real adjacent sky samples in the existing
        // side extension. A fully black fade or native-width capture fails.
        const bool fill_left=left>start && native_left-left>=3 &&
            !empty(left) && !empty(left+1) && !empty(left+2);
        const bool fill_right=right<end && right-native_right>=3 &&
            !empty(right-1) && !empty(right-2) && !empty(right-3);
        if (fill_left || fill_right) {
            std::copy_n(line3d,width,farewell_line.data());
            const auto reflect=[](int distance,int count) {
                const int i=distance%(2*count); return i<count?i:2*count-1-i;
            };
            if(fill_left) for(int x=start;x<left;++x)
                farewell_line[x]=line3d[left+reflect(left-1-x,native_left-left)];
            if(fill_right) for(int x=right;x<end;++x)
                farewell_line[x]=line3d[right-1-reflect(x-right,right-native_right)];
            line3d=farewell_line.data();
        }
    }
    int sky_left = start, sky_right = end;
    if (panorama == NdsSonicPanorama::SpecialTrack && bg0_3d && line3d) {
        constexpr uint32_t color_mask = 0x003f3f3fu;
        const auto is_sky = [&](int x) {
            const uint32_t color = line3d[x];
            const unsigned r = color & 63u;
            const unsigned g = (color >> 8) & 63u;
            const unsigned b = (color >> 16) & 63u;
            return (color & 0x1f000000u) && r >= 40u && r > g + 12u && b < 18u;
        };
        const auto has_sky_reference = [&](int edge, int direction) {
            for (int n = 0; n < 8; ++n)
                if (!is_sky(edge + direction * n)) return false;
            return true;
        };
        int left = start, right = end;
        while (left < overscan && !(line3d[left] & color_mask)) ++left;
        while (right > overscan + 256 && !(line3d[right - 1] & color_mask)) --right;
        if (left > start && has_sky_reference(left, 1)) sky_left = left;
        if (right < end && has_sky_reference(right - 1, -1)) sky_right = right;
    }
    // Scenes that only widen their planes follow the ordinary layer rules.
    const bool plain_scene =
        panorama == NdsSonicPanorama::BossBattle || panorama == NdsSonicPanorama::Gameplay ||
        panorama == NdsSonicPanorama::Scene || panorama == NdsSonicPanorama::ExtraBattle ||
        panorama == NdsSonicPanorama::ExtraFinale ||
        panorama == NdsSonicPanorama::ExtraTeamAttack ||
        panorama == NdsSonicPanorama::ExtraFarewell ||
        panorama == NdsSonicPanorama::BossTransition ||
        panorama == NdsSonicPanorama::Opening || panorama == NdsSonicPanorama::Title ||
        (panorama == NdsSonicPanorama::SpecialTrack && sky_left == start && sky_right == end);
    if (plain_scene && !terrain && !layers && !foreground_mask && !sc.command &&
        !options_front && !(sc.actor && width == 256)) {
        compose_native_pixels<true>(engine, y, u, backdrop, bg_lines, active_bgs, bg_count, obj,
                                    obj_window, bg0_3d ? line3d : nullptr, prio3d, out, sc,
                                    start, end, overscan, span.data());
        return;
    }
    PackedPixel bg_template[4];
    for (size_t i = 0; i < bg_count; ++i)
        bg_template[i] = PackedPixel::from(Pixel{0, bg_lines[i].target, 0,
                                                 bg_lines[i].prio, bg_lines[i].order, true});
    const PackedPixel model_template =
        PackedPixel::from(Pixel{0, 0x01u, 0, prio3d, 1, true});
    const PackedPixel native_matte = PackedPixel::from(backdrop);
    PackedPixel outer_matte = native_matte;
    if (panorama == NdsSonicPanorama::Panel)
        outer_matte = native_matte.with_color(rgb6((y & 3) < 2 ? 0x6e83u : 0x76c3u));
    if (panorama == NdsSonicPanorama::StageReady)
        outer_matte = native_matte.with_color(0x003f3f3fu);
    if (panorama == NdsSonicPanorama::Results)
        outer_matte = native_matte.with_color(rgb6(0x7de2u));
    for (int x = start; x < end; ++x) {
        const int hud_x = x - (anchor_scene_left ? object_origin : overscan);
        const int guest_x = scene ? std::clamp(hud_x, 0, 255) : wide ? x * 256 / width : x;
        const uint8_t window_mask = nds_gpu2d_window_mask(
            window_state, static_cast<uint8_t>(guest_x), static_cast<uint8_t>(y),
            obj_window[x] != 0u);
        const bool outside = hud_x < 0 || hud_x >= 256;
        const int side = hud_x >= 256 ? 1 : 0;
        PackedPixel front = outside ? outer_matte : native_matte, behind = front;
        auto push_packed = [&](const PackedPixel& p) {
            const uint32_t key = p.key();
            if (key < front.key()) { behind = front; front = p; }
            else if (key < behind.key()) { behind = p; }
        };
        auto push = [&](const Pixel& p) { push_packed(PackedPixel::from(p)); };
        for (size_t i = 0; i < bg_count; ++i) {
            const int bg = active_bgs[i];
            int column = span[i] ? x : scene || (bg == 0 && fixed_bg0) ? hud_x : guest_x;
            if (!(window_mask & (1u << bg))) continue;
            const BgLine& l = bg_lines[i];
            if(bg==2 && panorama==NdsSonicPanorama::WorldMap && !engine &&
               moving_map_portrait(u)) continue;
            if (engine == 0 && panorama == NdsSonicPanorama::Special && bg == 2 && outside) {
                // BG2 includes both the centered touch panel and its striped
                // backing. Extend only the row's backing, without wrapping
                // the panel around from the other end of the text map.
                column = 255;
            }
            if (panorama == NdsSonicPanorama::MainMenu && hud_x >= 256) {
                if (!span[i]) {
                    column = 255;
                } else {
                    const int scroll = u.bgx[bg] & 511u;
                    // A strip in the left half is moving off the native view.
                    // At 256 it is parked. Ignore the next wrapped occurrence.
                    if (scroll <= 256) continue;
                    const int leading_edge = 512 - scroll;
                    // Let the actual leading chevron scroll into overscan,
                    // then hold its fill before the far edge of the strip.
                    constexpr int solid_edge = 239;
                    column = std::min(hud_x, leading_edge + solid_edge) + crop;
                }
            }
            // This plane is only the striped color backing. Fit it to the
            // canvas while the portrait, banner text and model use native scale.
            if (panorama == NdsSonicPanorama::CharacterArt && bg == 3)
                column = std::clamp((x - crop) * 256 / visible_width, 0, 255);
            uint16_t c = column >= 0 && column < (span[i] ? width : 256) ? l.color[column] : 0u;
            if (outside && extend_plates && bg_plates[i][side] && (!span[i] || !(c & 0x8000u)))
                c = bg_plates[i][side];
            if (panorama == NdsSonicPanorama::StageReady && engine == 0) {
                // Move the palette entries for the native decorative ribbon to
                // the canvas edge, keeping the silhouette and text centered.
                const int ribbon_x = x - crop;
                if (ribbon_x >= 0 && ribbon_x < 64 && ready_ribbon(l.color[ribbon_x])) {
                    c = l.color[ribbon_x];
                } else if (hud_x >= 0 && hud_x < 64 && ready_ribbon(c)) {
                    push(Pixel{0x003f3f3fu, l.target, 0, l.prio, l.order, true});
                    c = 0;
                }
            }
            if (!(c & 0x8000u)) continue;
            push_packed(bg_template[i].with_color(rgb6(static_cast<uint16_t>(c & 0x7FFFu))));
        }
        // Some menu transitions park entire buttons in negative OBJ
        // coordinates. A wider viewport must not reveal those hidden buttons.
        const bool clip_objects = options_front || panorama == NdsSonicPanorama::Panel ||
                                  panorama == NdsSonicPanorama::MainMenu ||
                                  panorama == NdsSonicPanorama::CharacterArt ||
                                  panorama == NdsSonicPanorama::Fixed;
        if (window_mask & 0x10u) {
            if (obj[x].valid && (!clip_objects || !outside))
                push(obj[x]);
            else if (outside && extend_plates && obj_plates[side].valid)
                push(obj_plates[side]);
            else if (panorama == NdsSonicPanorama::CharacterArt && outside && y < 36) {
                // The thin border around the scrolling character name also
                // spans the backdrop. Its native end pixels carry the rail.
                const auto& rail = obj[overscan + (hud_x < 0 ? 0 : 255)];
                if (rail.valid) push(rail);
            }
        }
        const bool extend_map_tint = outside && map_tint &&
            (!(line3d[x] & 0x1f000000u) || !(line3d[x] & 0x003f3f3fu));
        const bool sky_extension = x < sky_left || x >= sky_right;
        if (sky_extension) {
            const int edge = x < sky_left ? sky_left : sky_right - 1;
            // A loaded frame can carry the original sky geometry until the
            // guest submits the wider mesh. Hold the actual edge for that frame.
            push(Pixel{line3d[edge] & 0x003f3f3fu, 0x01u, 0, prio3d, 1, true});
        }
        if (layers && x >= crop && x < crop + visible_width) {
            const size_t offset = (y * visible_width + x - crop) * 2u;
            const uint32_t flags = (window_mask & 0x20u ? 128u : 0u) |
                                   (!extend_map_tint && !sky_extension && (window_mask & 1u) ? 64u : 0u);
            auto meta = [flags](const Pixel& p) {
                return flags | p.target | (uint32_t{p.alpha} << 8) |
                       (uint32_t{p.priority} << 16) | (uint32_t{p.order} << 24);
            };
            const Pixel top = front.pixel(), below = behind.pixel();
            layers->top[offset] = top.color;
            layers->top[offset + 1] = meta(top);
            layers->below[offset] = below.color;
            layers->below[offset + 1] = meta(below);
        }
        if (bg0_3d && line3d && (window_mask & 0x01u) && !sky_extension) {
            const bool gradient = map_tint && (map_tint & 0x003f3f3fu);
            const uint32_t sample = extend_map_tint ? map_tint : (unsigned(x-model_shift) < unsigned(width) ? line3d[x-model_shift] : 0u);
            const uint32_t c3 = gradient && sample == map_tint ? 0u : sample;
            const uint8_t a3 = static_cast<uint8_t>((c3 >> 24) & 0x1Fu);
            // alpha 0 = fully transparent; the layer competes at BG0's
            // priority and order (melonDS DrawBG_3D).
            if (a3) {
                PackedPixel model = model_template.with_color(c3 & 0x003F3F3Fu);
                model.high |= uint64_t{a3} << 8;
                if (panorama==NdsSonicPanorama::WorldMap && !engine && front.target()==16 && a3==31) {
                    behind=front;
                    front=model;
                } else push_packed(model);
            }
        }
        const Pixel top = front.pixel();
        Pixel below = behind.pixel();
        if (sc.actor && width==256) {
            resolve_world_actor(engine, x, u, top, below, window_mask, sc);
        }
        if (sc.command) {
            android_effect(sc.command+x, sc.aux+x, u, top, below, window_mask & 0x20u);
            if (effect_mode==1) continue;
        }
        out[x] = compose(u, top, below, (window_mask & 0x20u) != 0u);
        if (foreground_mask)
            foreground_mask[x] =
                foreground_layers == 0x40 ? (top.alpha5 == 31 ? 0xffffffffu : 0u) :
                panorama == NdsSonicPanorama::WorldMap ?
                unsigned(top.target==4 || (top.target==16 && below.target==4)) :
                panorama == NdsSonicPanorama::CharacterArt ?
                (top.target | ((top.target == 4 ? top.color : below.target == 4 ? below.color : 0u)
                    & 0x20u ? 0x80u : 0u)) :
                // Main menu Back is a square 32x32 OBJ. The sliding items
                // are pairs of 64x32 OBJs crossing the same coordinates.
                (foreground_layers & 0x80) && top.target==16 &&
                (oam[8*top.slot+1]&0xc0)==0 && (oam[8*top.slot+3]&0xc0)==0x80
                    ? 0xfeffffffu :
                ((top.target & foreground_layers) != 0 || top.alpha5) ? 0xffffffffu : 0u;
    }
}

// DISPCAPCNT capture (engine A), mirroring melonDS SoftRenderer::DoCapture:
// writes 15-bit+alpha pixels into the physical destination bank (gated on
// its LCDC mapping), blending source A (composite or 3D-only line, in the
// internal 6-bit format) with source B (LCDC VRAM or the display FIFO).
// Produce the capture line's pixels. Pure with respect to guest state: it
// reads source A (already in hand) and source B (an LCDC bank), and writes
// only into the job. apply_staged_capture performs the guest-visible half.
void stage_capture(const Unit& u, int line, uint32_t width,
                   const uint32_t* comp6, const uint32_t* line3d,
                   LineJob& job) {
    const uint32_t cap = u.capture;
    const uint32_t dstbank = (cap >> 16) & 3u;
    job.capture_count = 0;
    if (!nds_vram_lcdc_mapped(dstbank)) return;
    uint16_t* const dstp = job.capture_pixels.data();
    uint32_t dstaddr = (((cap >> 18) & 3u) << 14) + line * width;

    // Source A: the 3D-only line or the pre-master-brightness composite.
    // A composited pixel always carries the opaque alpha bit (the software
    // compositor never leaves a hole); 3D-only pixels use their own alpha.
    const bool srcA_3d = (cap & 0x01000000u) != 0;
    const uint32_t* const srcA = srcA_3d ? line3d : comp6;

    // Source B: LCDC VRAM bank (selected by DISPCNT's VRAM-block field) or
    // the main-memory display FIFO. The FIFO feed (0x04000068 + DMA mode 4)
    // is not implemented; an unfed melonDS FIFO buffer reads all-zero.
    static constexpr uint16_t kZeroLine[256] = {};
    const uint16_t* srcB = nullptr;
    uint32_t srcBaddr = line * 256u;
    if (cap & 0x02000000u) {
        srcB = kZeroLine;
        srcBaddr = 0;
    } else {
        const uint32_t srcbank = (u.dispcnt >> 18) & 3u;
        if (nds_vram_lcdc_mapped(srcbank))
            srcB = reinterpret_cast<const uint16_t*>(
                nds_vram_bank_data(srcbank));
        if (((u.dispcnt >> 16) & 3u) != 2u)
            srcBaddr += ((cap >> 26) & 3u) << 14;
    }
    dstaddr &= 0xFFFFu;
    srcBaddr &= 0xFFFFu;
    job.capture_dstbank = dstbank;
    job.capture_dstaddr = dstaddr;
    job.capture_count = width;

    switch ((cap >> 29) & 3u) {
        case 0:  // source A only
            for (uint32_t i = 0; i < width; ++i) {
                const uint32_t val = srcA ? srcA[i] : 0;
                const uint32_t r = (val >> 1) & 0x1Fu;
                const uint32_t g = (val >> 9) & 0x1Fu;
                const uint32_t b = (val >> 17) & 0x1Fu;
                const uint32_t a = (!srcA_3d || (val >> 24)) ? 0x8000u : 0u;
                dstp[i] = static_cast<uint16_t>(r | (g << 5) |
                                               (b << 10) | a);
                dstaddr = (dstaddr + 1u) & 0xFFFFu;
            }
            break;
        case 1:  // source B only
            for (uint32_t i = 0; i < width; ++i) {
                dstp[i] = srcB ? srcB[srcBaddr & 0xFFFFu] : 0;
                srcBaddr = (srcBaddr + 1u) & 0xFFFFu;
                dstaddr = (dstaddr + 1u) & 0xFFFFu;
            }
            break;
        default: {  // A+B blend with the capture EVA/EVB fields
            uint32_t eva = cap & 0x1Fu;
            uint32_t evb = (cap >> 8) & 0x1Fu;
            if (eva > 16u) eva = 16u;
            if (evb > 16u) evb = 16u;
            for (uint32_t i = 0; i < width; ++i) {
                const uint32_t val = srcA ? srcA[i] : 0;
                const uint32_t rA = (val >> 1) & 0x1Fu;
                const uint32_t gA = (val >> 9) & 0x1Fu;
                const uint32_t bA = (val >> 17) & 0x1Fu;
                const uint32_t aA = (!srcA_3d || (val >> 24)) ? 1u : 0u;
                uint32_t rD, gD, bD, aD;
                if (srcB) {
                    const uint16_t vb = srcB[srcBaddr & 0xFFFFu];
                    const uint32_t rB = vb & 0x1Fu;
                    const uint32_t gB = (vb >> 5) & 0x1Fu;
                    const uint32_t bB = (vb >> 10) & 0x1Fu;
                    const uint32_t aB = vb >> 15;
                    rD = ((rA * aA * eva) + (rB * aB * evb) + 8u) >> 4;
                    gD = ((gA * aA * eva) + (gB * aB * evb) + 8u) >> 4;
                    bD = ((bA * aA * eva) + (bB * aB * evb) + 8u) >> 4;
                    aD = (eva > 0 ? aA : 0u) | (evb > 0 ? aB : 0u);
                } else {
                    // Unmapped source-B bank: the B term is absent entirely
                    // (melonDS drops it rather than blending with black).
                    rD = ((rA * aA * eva) + 8u) >> 4;
                    gD = ((gA * aA * eva) + 8u) >> 4;
                    bD = ((bA * aA * eva) + 8u) >> 4;
                    aD = eva > 0 ? aA : 0u;
                }
                if (rD > 0x1Fu) rD = 0x1Fu;
                if (gD > 0x1Fu) gD = 0x1Fu;
                if (bD > 0x1Fu) bD = 0x1Fu;
                dstp[i] = static_cast<uint16_t>(rD | (gD << 5) |
                                               (bD << 10) |
                                               (aD << 15));
                srcBaddr = (srcBaddr + 1u) & 0xFFFFu;
                dstaddr = (dstaddr + 1u) & 0xFFFFu;
            }
            break;
        }
    }
}

// Master brightness and expansion to the host pixel. Selecting the mode once
// leaves plain loops that the compiler can vectorize.
void present_line6(uint32_t* __restrict dst, const uint32_t* __restrict src, int count,
                   uint32_t mode, uint32_t strength) {
    if (mode == 1u)
        for (int x = 0; x < count; ++x) dst[x] = to_rgb32(brighten(src[x], strength, 0u));
    else if (mode == 2u)
        for (int x = 0; x < count; ++x) dst[x] = to_rgb32(darken(src[x], strength, 15u));
    else
        for (int x = 0; x < count; ++x) dst[x] = to_rgb32(src[x]);
}

// True when this engine's line render takes the general (melonDS
// DrawScanline) path rather than one of the dst-direct fast paths. Shared by
// the render and by the latch, which must decide whether to fetch the 3D line
// under exactly the same condition (F5).
bool line_general_path(const Unit& u, int engine, bool bg0_3d, bool cap) {
    const uint32_t mode = (u.dispcnt >> 16) & (engine ? 1u : 3u);
    return bg0_3d || cap || mode != 1u ||
           (u.dispcnt & NDS_GPU2D_DISPCNT_WINDOW_ENABLE_MASK);
}

bool line_forceblank(const LineJob& job, int engine) {
    return !job.palette[engine] || !job.oam[engine] ||
           (job.unit[engine].dispcnt & 0x80u);
}

#include "world-landing.inc"
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
#include "EncoreHoverWorldPresentation.h"
#endif
void render_engine_line(LineJob& job, int engine, LineScratch& sc) {
    auto& world=worlds[job.buffer];
    if(engine==0 && margins::tracePlayer() && margins::visiblePlayer.valid) {
        const auto& p=margins::visiblePlayer;
        static int area=0,sumX=0,sumY=0;
        if(job.y==0) area=sumX=sumY=0;
        if(job.line3d && std::abs(job.y-p.screen[1])<32) {
            for(int x=std::max(0,p.screen[0]-30);x<std::min(256,p.screen[0]+30);++x) {
                const auto c=job.line3d[x];
                const int r=c&63,g=(c>>8)&63,b=(c>>16)&63;
                if((c&0x1f000000) && b>r+10 && b>g+8) {
                    ++area;
                    sumX+=x;
                    sumY+=job.y;
                }
            }
        }
        if(job.y==191)
            fprintf(stderr,"motion native %u %d %d %d %d %d %d %d %d %d %d\n",p.clock,
                    p.position[0],p.position[1],p.screen[0],p.screen[1],p.origin[0],p.origin[1],
                    job.screen[0],area,sumX,sumY);
    }
    if(world.width && engine==0) world.paintProjectedLine(job);
    int lcd=job.screen[engine];
    sc.actor=world.width ? world.mask[lcd][job.y] : nullptr;
    if(world.width) world.engineByRow[lcd][job.y]=engine;
    int row=job.y+world.dy[engine];
    sc.worldRow=world.width && row>=0 && row<world.height ?
        world.pixels+row*world.width : nullptr;
    sc.worldX=world.dx[engine];
    sc.worldWidth=world.width;
    sc.pauseHud=world.width && world.pauseSprites;
    sc.projected3D=world.width && world.projected3D;
    sc.worldLayers=sc.worldRow && (world.stableDecorations || sc.projected3D)
        ? world.layers+row*world.width : nullptr;
    // HUD anchors belong to the whole LCD sprite. A scanline outside
    // the camera still contributes to a relocated reward or Go! prompt.
    sc.managed=world.width && world.stableDecorations ? world.nativeSkip[engine] : nullptr;
    sc.demoRow=false;
    if(!world.width && world.bossDemo) {
        sc.managed=world.nativeSkip[engine];
        sc.demoRow=engine==0 && world.demoRow(job,sc.actors);
    }
    sc.traceOwners=sc.worldLayers && !world.traceOwners.empty()
        ? world.traceOwners.data()+row*world.width : nullptr;

    const Unit& u = job.unit[engine];
    const int y = job.y;
    Frame& fb = g_fb[job.buffer][job.screen[engine]];
    uint32_t* const dst = fb.data() + y * 256;
    const uint8_t* const palette = job.palette[engine];
    const uint8_t* const oam = job.oam[engine];
    if (line_forceblank(job, engine)) {
        std::fill_n(dst, 256, 0xFFFFFFFFu);
        return;
    }
    const NdsVramRendererView& vram = *job.vram[engine];
    const uint32_t mode=(u.dispcnt>>16)&(engine?1u:3u);

    const uint32_t capw = engine == 0 ? job.capw : 0u;
    const bool cap = engine == 0 && job.cap;
    const bool bg0_3d = engine == 0 && job.bg0_3d;

    const bool menu = job.menu_foreground_layers && job.screen[engine] == 1 && mode == 1u;
    const bool map_hud = job.sonic_world_map_hud && engine == 1 && job.screen[engine] == 0 &&
        mode == 1u && (u.bgcnt[2] & 0xfffcu) == 0x0810u && (u.dispcnt & 0x0400u);
    uint32_t* const foreground = menu
        ? g_menu_foreground[job.buffer].data() + y * 256 : nullptr;
    if (sc.actor || world.bossDemo || menu || map_hud || line_general_path(u, engine, bg0_3d, cap)) {
        // General path: mirror melonDS DrawScanline ordering â€” composite
        // (when the display or capture consumes it), display-mode mux,
        // capture, master brightness on every mode except screen-off.
        const uint32_t* const line3d = (engine == 0) ? job.line3d : nullptr;
        std::array<uint32_t, 256>& comp6 = sc.comp6;
        const bool need_comp =
            mode == 1u || (cap && !(u.capture & 0x01000000u));
        // Captures and special frontend layers still need resolved CPU pixels.
        const bool offload=effect_mode && mode==1 && !cap && !foreground && !map_hud && !job.pc_raster;
        if (offload) {
            sc.command=dst;
            sc.aux=effect_aux[job.buffer][job.screen[engine]].data()+y*256;
        }
        const NormalLifePlan* lives=&job.normal_lives[engine];
        const bool life_row=lives->valid && ((y-(lives->source.a0&255u))&255u)<16u;
        // For native display capture from the 2D composite preserve original
        // pixels exactly. A second composition only affects host scanout.
        const bool life_capture=life_row && mode==1u && cap &&
            !(u.capture&0x01000000u);
        if(life_capture) {
            compose_line6(engine,y,u,palette,oam,vram,line3d,bg0_3d,
                          comp6.data(),sc,nullptr,nullptr,0);
            stage_capture(u,y,capw,comp6.data(),line3d,job);
        }
        if (need_comp)
            compose_line6(engine, y, u, palette, oam, vram, line3d,
                          bg0_3d, comp6.data(), sc,
                          engine == 0 && job.pc_raster ? &g_pc_layers[job.buffer] : nullptr,
                          foreground, job.menu_foreground_layers,
                          256,false,NdsSonicPanorama::None,false,256,nullptr,nullptr,16,
                          mode==1u? lives:nullptr);
        const uint32_t mbmode = u.master_bright >> 14;
        const uint32_t mb = std::min<uint32_t>(16, u.master_bright & 0x1Fu);
        auto bright = [&](uint32_t c6) {
            if (mbmode == 1u) return brighten(c6, mb, 0u);
            if (mbmode == 2u) return darken(c6, mb, 15u);
            return c6;
        };
        if (offload) {
            sc.command=nullptr;
            if (effect_mode==2) {
                auto ref=effect_ref[job.buffer][job.screen[engine]].data()+y*256;
                for(int x=0;x<256;++x) ref[x]=to_rgb32(bright(comp6[x]));
            }
            return;
        }
        if (mode == 0u) {
            std::fill_n(dst, 256, 0xFFFFFFFFu);
        } else if (mode == 1u) {
            present_line6(dst, comp6.data(), 256, mbmode, mb);
        } else if (mode == 2u) {
            const uint32_t bank=(u.dispcnt>>18)&3u;
            const uint32_t base=0x06800000u+(bank<<17)+(y*256u)*2u;
            for(int x=0;x<256;++x){
                const uint16_t c=static_cast<uint16_t>(
                    nds_video_read(9,base+x*2u,2));
                dst[x]=to_rgb32(bright(rgb6(c)));
            }
        } else {
            // Main-memory display FIFO: the feed (0x04000068 + DMA mode 4)
            // is not implemented; an unfed FIFO displays black.
            std::fill_n(dst, 256, to_rgb32(bright(0u)));
        }
        if (map_hud) {
            // These layers now share the main engine's map canvas and fade.
            const auto master = job.unit[0].master_bright;
            const auto strength = std::min(16u, unsigned(master & 31));
            const auto map_bright = [&](uint32_t color) {
                if ((master >> 14) == 1) return brighten(color, strength, 0u);
                if ((master >> 14) == 2) return darken(color, strength, 15u);
                return color;
            };
            auto& frame = g_sonic_world_map_hud[job.buffer];
            auto* const stats = frame.stats.data() + y * 256;
            auto* const guide = frame.guide.data() + y * 256;
            const unsigned backgrounds = bg_active_mask(u, false);
            const auto* bubble = backgrounds & 1u ? &sc.bg_lines[0] : nullptr;
            const auto* tails = backgrounds & 2u ? &sc.bg_lines[backgrounds & 1u] : nullptr;
            const auto& card = sc.bg_lines[bool(bubble) + bool(tails)];
            // BG2 carries both the beveled card and the blue wallpaper.
            // Its card boundary starts at x=9 and is clipped 7px at the corners.
            const int corner = std::max(0, 7 - std::min(y - 8, 131 - y));
            for (int x = 0; x < 256; ++x) {
                const auto text = bubble ? bubble->color[x] : 0u;
                const auto portrait = tails ? tails->color[x] : 0u;
                const auto art = text;
                guide[x] = art & 0x8000u ? to_rgb32(map_bright(rgb6(static_cast<uint16_t>(art)))) : 0u;
                stats[x] = 0u;
                if (x >= 128) {
                    if(!(portrait & 0x8000u)) continue;
                    const auto panel = portrait;
                    stats[x] = to_rgb32(map_bright(rgb6(static_cast<uint16_t>(panel))));
                }
                if (y >= 8 && y <= 131 && x >= 9 + corner && x <= 126 - corner &&
                    (card.color[x] & 0x8000u)) {
                    const auto& digits = sc.obj[x];
                    const uint32_t color = digits.valid && digits.priority <= card.prio
                        ? digits.color : rgb6(card.color[x]);
                    stats[x] = to_rgb32(map_bright(color));
                }
            }
            frame.rows[y] = true;
        }
        if (menu) {
            for (int x = 0; x < 256; ++x) foreground[x] &= dst[x];
            g_menu_foreground_rows[job.buffer][y] = true;
        }
        if (cap && !life_capture)
            stage_capture(u, y, capw, need_comp ? comp6.data() : nullptr,
                          line3d, job);
        return;
    }

    std::array<Pixel,256>& obj = sc.obj;
    const auto obj_start = profiling() ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};
    render_obj_line(u,engine,y,obj.data(),256,oam,palette,vram,nullptr,false,-1,0,256,128,nullptr,false,nullptr,0,false,false,0,&job.normal_lives[engine]);
    if (profiling()) {
        sc.obj_ns += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - obj_start).count());
    }
    const uint16_t backdrop15 = view16(palette, 0);
    const Pixel backdrop{rgb6(backdrop15), 0x20u, 0, 4, 5, true};
    const uint32_t* const lut = rgb32_lut();
    // decoded, sorted front-first
    std::array<BgLine, 4>& bg_lines = sc.bg_lines;
    size_t bg_count = 0;
    int active_bgs[4];
    {
        const uint8_t active = bg_active_mask(u, false);
        for (int bg = 0; bg < 4; ++bg)
            if (active & (1u << bg)) active_bgs[bg_count++] = bg;
    }
    // Front-first order: lower BGCNT priority wins, ties break to the lower
    // BG index. Four elements maximum: insertion sort on the index list.
    {
        int order[4];
        uint8_t prio[4];
        for (size_t i = 0; i < bg_count; ++i) {
            order[i] = active_bgs[i];
            prio[i] = static_cast<uint8_t>(u.bgcnt[active_bgs[i]] & 3u);
        }
        for (size_t i = 1; i < bg_count; ++i) {
            const int bg = order[i];
            const uint8_t p = prio[i];
            size_t j = i;
            while (j && (p < prio[j - 1] ||
                         (p == prio[j - 1] && bg < order[j - 1]))) {
                order[j] = order[j - 1];
                prio[j] = prio[j - 1];
                --j;
            }
            order[j] = bg;
            prio[j] = p;
        }
        for (size_t i = 0; i < bg_count; ++i)
            decode_bg_line(u, engine, order[i], y, palette, vram,
                           bg_lines[i]);
    }
    const uint32_t mbmode=u.master_bright>>14;
    const uint32_t mb=std::min<uint32_t>(16,u.master_bright&0x1Fu);
    // Common firmware top-screen mode: OBJ over a backdrop, with no BG or
    // color effect enabled. There is no second layer to sort or blend.
    if (bg_count == 0 && u.bldcnt == 0 && mbmode == 0) {
        if (profiling()) ++sc.text_lines[engine][0];
        for (int x = 0; x < 256; ++x)
            dst[x] = obj[x].valid ? to_rgb32(obj[x].color)
                                  : lut[backdrop15];
        return;
    }
    // With no color-effect mode, no second-target layers, and no master
    // brightness, only the front pixel matters. Firmware uses this state for
    // most menu scanlines; avoid maintaining a second candidate and running
    // the general blender for every pixel.
    if ((u.bldcnt & 0x3FC0u) == 0 && mbmode == 0) {
        if (profiling()) {
            ++sc.text_lines[engine][bg_count];
            ++sc.no_effect_lines[engine];
        }
        for (int x = 0; x < 256; ++x) {
            // BG layers are front-first: the first opaque pixel is the top
            // candidate; an OBJ pixel wins any priority tie (order 0).
            uint16_t top15 = backdrop15;
            uint8_t top_prio = 4;
            for (size_t i = 0; i < bg_count; ++i) {
                const uint16_t c = bg_lines[i].color[x];
                if (c & 0x8000u) {
                    top15 = c;
                    top_prio = bg_lines[i].prio;
                    break;
                }
            }
            if (obj[x].valid && obj[x].priority <= top_prio) {
                dst[x] = to_rgb32(obj[x].color);
            } else {
                dst[x] = lut[top15 & 0x7FFFu];
            }
        }
        return;
    }
    if (profiling()) ++sc.text_lines[engine][bg_count];
    // Windows are disabled on this path, so the layer index is only a label.
    compose_native_pixels<false>(engine, y, u, backdrop, bg_lines, active_bgs, bg_count,
                          obj.data(), nullptr, nullptr, 0, sc.comp6.data(), sc);
    present_line6(dst, sc.comp6.data(), 256, mbmode, mb);
}

bool enabled(int engine){return (nds_powercontrol9()&(engine?0x0200u:0x0002u))!=0;}

uint32_t reg_read(const Unit& u,uint32_t off,uint32_t width){
    if(width==4){if(off==0)return u.dispcnt;if(off==0x64)return u.capture;return reg_read(u,off,2)|(reg_read(u,off+2,2)<<16);}
    if(width==2){
        if(off==0)return u.dispcnt&0xFFFFu;
        if(off==2)return u.dispcnt>>16;
        if(off>=8&&off<16&&!(off&1))return u.bgcnt[(off-8)>>1];
        if(off==0x48)return u.win[8]|(u.win[9]<<8);
        if(off==0x4A)return u.win[10]|(u.win[11]<<8);
        if(off==0x50)return u.bldcnt;
        if(off==0x52)return u.bldalpha;
        if(off==0x64)return u.capture&0xFFFFu;
        if(off==0x66)return u.capture>>16;
        if(off==0x6C)return u.master_bright;
        return 0;
    }
    if(off<4)return(u.dispcnt>>(off*8))&0xFFu;
    if(off>=8&&off<16)return(u.bgcnt[(off-8)>>1]>>((off&1)*8))&0xFFu;
    if(off>=0x48&&off<=0x4B)return u.win[8+(off-0x48)];
    return 0;
}

void reg_write16(Unit&u,int engine,uint32_t off,uint16_t v){
    if(off==0){u.dispcnt=(u.dispcnt&0xFFFF0000u)|v;if(engine)u.dispcnt&=0xC0B1FFF7u;return;}
    if(off==2){u.dispcnt=(u.dispcnt&0xFFFFu)|(uint32_t{v}<<16);if(engine)u.dispcnt&=0xC0B1FFF7u;return;}
    if(off==0x64){u.capture=(u.capture&0xFFFF0000u)|(v&0x1F1Fu);return;}
    if(off==0x66){u.capture=(u.capture&0xFFFFu)|((uint32_t{v}<<16)&0xEF3F0000u);return;}
    if(off==0x6C){u.master_bright=v;return;}
    // Engine A BG0HOFS doubles as the 3D scroll register, forwarded before
    // the power gate (melonDS Write16 case 0x010; the engine-side BGXPos
    // store below still happens when powered).
    if(off==0x10&&engine==0)nds_gpu3d_set_render_xpos(v);
    if(!enabled(engine))return;
    if(off>=8&&off<16){u.bgcnt[(off-8)>>1]=v;return;}
    if(off>=0x10&&off<0x20){uint16_t* p=((off-0x10)&2)?u.bgy:u.bgx;p[(off-0x10)>>2]=v;return;}
    if(off>=0x20&&off<0x40){
        int n=(off>=0x30);
        uint32_t sub=(off-(n?0x30:0x20));
        if(sub==0)u.pa[n]=v;
        else if(sub==2)u.pb[n]=v;
        else if(sub==4)u.pc[n]=v;
        else if(sub==6)u.pd[n]=v;
        else if(sub==8){
            u.refx[n]=(u.refx[n]&0xFFFF0000)|v;
            u.refx_internal[n]=u.refx[n];
        }
        else if(sub==0xA){
            if(v&0x800)v|=0xF000;
            u.refx[n]=(u.refx[n]&0xFFFF)|(uint32_t{v}<<16);
            u.refx_internal[n]=u.refx[n];
        } else if(sub==0xC){
            u.refy[n]=(u.refy[n]&0xFFFF0000)|v;
            u.refy_internal[n]=u.refy[n];
        }
        else if(sub==0xE){
            if(v&0x800)v|=0xF000;
            u.refy[n]=(u.refy[n]&0xFFFF)|(uint32_t{v}<<16);
            u.refy_internal[n]=u.refy[n];
        }
        return;
    }
    if(off>=0x40&&off<=0x4A){u.win[off-0x40]=v&0xFF;u.win[off-0x3F]=v>>8;return;}
    if(off==0x4C){u.bg_mosaic_x=v&0xF;u.bg_mosaic_y=(v>>4)&0xF;u.obj_mosaic_x=(v>>8)&0xF;u.obj_mosaic_y=v>>12;return;}
    if(off==0x50){u.bldcnt=v&0x3FFF;return;}if(off==0x52){u.bldalpha=v&0x1F1F;u.eva=std::min<uint8_t>(16,v&0x1F);u.evb=std::min<uint8_t>(16,(v>>8)&0x1F);return;}
    if(off==0x54){u.evy=std::min<uint8_t>(16,v&0x1F);return;}
}

void reg_write8(Unit& u, int engine, uint32_t off, uint8_t v) {
    if (off < 4) {
        const uint32_t shift = off * 8u;
        u.dispcnt = (u.dispcnt & ~(0xFFu << shift)) | (uint32_t{v} << shift);
        if (engine) u.dispcnt &= 0xC0B1FFF7u;
        return;
    }
    if (off == 0x10 && engine == 0)
        nds_gpu3d_set_render_xpos(static_cast<uint16_t>(
            (nds_gpu3d_render_xpos() & 0xFF00u) | v));
    else if (off == 0x11 && engine == 0)
        nds_gpu3d_set_render_xpos(static_cast<uint16_t>(
            (nds_gpu3d_render_xpos() & 0x00FFu) | (uint16_t{v} << 8)));
    if (!enabled(engine)) return;
    if (off >= 8 && off < 16) {
        uint16_t& reg = u.bgcnt[(off - 8) >> 1];
        const uint32_t shift = (off & 1u) * 8u;
        reg = static_cast<uint16_t>((reg & ~(0xFFu << shift)) |
                                    (uint16_t{v} << shift));
        return;
    }
    if (off >= 0x10 && off < 0x20) {
        uint16_t* reg = ((off - 0x10) & 2u) ? u.bgy : u.bgx;
        uint16_t& value = reg[(off - 0x10) >> 2];
        const uint32_t shift = (off & 1u) * 8u;
        value = static_cast<uint16_t>((value & ~(0xFFu << shift)) |
                                      (uint16_t{v} << shift));
        return;
    }
    if (off >= 0x40 && off <= 0x4B) {
        u.win[off - 0x40] = v;
        return;
    }
    if (off == 0x4C) {
        u.bg_mosaic_x = v & 0xFu;
        u.bg_mosaic_y = v >> 4;
        return;
    }
    if (off == 0x4D) {
        u.obj_mosaic_x = v & 0xFu;
        u.obj_mosaic_y = v >> 4;
        return;
    }
    if (off == 0x50) {
        u.bldcnt = (u.bldcnt & 0x3F00u) | v;
        return;
    }
    if (off == 0x51) {
        u.bldcnt = (u.bldcnt & 0x00FFu) | (uint16_t{v} << 8);
        return;
    }
    if (off == 0x52) {
        u.bldalpha = (u.bldalpha & 0x1F00u) | (v & 0x1Fu);
        u.eva = std::min<uint8_t>(16, v & 0x1Fu);
        return;
    }
    if (off == 0x53) {
        u.bldalpha = static_cast<uint16_t>((u.bldalpha & 0x001Fu) |
                                           ((uint16_t{v} & 0x1Fu) << 8));
        u.evb = std::min<uint8_t>(16, v & 0x1Fu);
        return;
    }
    if (off == 0x54) u.evy = std::min<uint8_t>(16, v & 0x1Fu);
}


// ---- Latch / execute -----------------------------------------------------

uint64_t ns_since(std::chrono::steady_clock::time_point a,
                  std::chrono::steady_clock::time_point b) {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count());
}

// Scheduler-thread latch. Everything a line render reads that a later guest
// write could change is captured here, and the two pieces of renderer-owned
// mutable state -- the BG2/BG3 affine accumulators and the DISPCAPCNT enable
// latch -- are advanced here and nowhere else.
constexpr std::array kSonicProbeX{7, 11, 16, 21, 26, 31, 36, 41, 46, 51};
constexpr std::array kSonicProbeY{2, 7, 13, 19, 25, 31};

struct SonicTerrainUpload {
    int dx = 0, dy = 0;
    int columns = 0, rows = 0;
};

// Require agreement with the interior of the live upload. Only consider an
// origin supplied by the actual streamer, and prefer the current one when
// repeated or blank tiles do not distinguish the two.
using SonicTerrainUploads = std::array<SonicTerrainUpload, 3>;

void align_sonic_terrain_plane(SonicStageTerrain::Layer& layer, const NdsVramRendererView& vram,
                              const SonicTerrainUploads& uploads, int margin) {
    int columns = uploads[0].columns, rows = uploads[0].rows;
    for (const auto& upload : uploads) {
        if (upload.columns && upload.rows) {
            columns = std::min(columns, upload.columns);
            rows = std::min(rows, upload.rows);
        }
    }
    int samples = 0;
    std::array<int, std::tuple_size_v<SonicTerrainUploads>> scores{};
    const auto available = [](const SonicTerrainUpload& upload) {
        return upload.columns > 0 && upload.rows > 0;
    };
    const auto score_tile = [&](int x, int y, uint16_t live) {
        ++samples;
        for (size_t i = 0; i < uploads.size(); ++i) {
            const auto& upload = uploads[i];
            if (available(upload))
                scores[i] += live == layer.tile(x + upload.dx, y + upload.dy);
        }
    };
    if (layer.frame_pa && std::any_of(uploads.begin() + 1, uploads.end(), available)) {
        // The fast probes can all land on repeated sky or trunk tiles.
        // When a streamed upload may be late, use the frozen tile indices
        // across the whole common window to distinguish the actual origin.
        // Every candidate is compared over the same valid authored cells.
        int left = 0, top = 0;
        for (const auto& upload : uploads) {
            if (!available(upload)) continue;
            left = std::max(left, layer.map_left - upload.dx);
            top = std::max(top, layer.map_top - upload.dy);
            columns = std::min(columns, layer.map_right - upload.dx);
            rows = std::min(rows, layer.map_bottom - upload.dy);
        }
        for (int y = top; y < rows; ++y) {
            for (int x = left; x < columns; ++x)
                score_tile(x, y, layer.frame_vram[y * SonicStageTerrain::dma_tiles + x]);
        }
    } else {
        for (int y : kSonicProbeY) {
            if (y >= rows) break;
            for (int x : kSonicProbeX) {
                if (x < margin || x >= columns - margin) continue;
                const int index = y * SonicStageTerrain::dma_tiles + x;
                score_tile(x, y, bg_view16(vram, 0, layer.map_base + index * 2u));
            }
        }
    }
    size_t best = 0;
    const int minimum = (22 * samples + 24) / 25;
    for (size_t i = 1; i < uploads.size(); ++i) {
        if (scores[i] >= minimum && scores[i] >= scores[0] + 3 && scores[i] > scores[best])
            best = i;
    }
    if (best && scores[1] == scores[2]) best = 0;
    const auto& upload = uploads[best];
    layer.origin_offset_x = upload.dx;
    layer.origin_offset_y = upload.dy;
    layer.uploaded_columns = upload.columns;
    layer.uploaded_rows = upload.rows;
    layer.matches_vram = samples >= 12 && scores[best] >= minimum;
}

// The stage streamer copies ceil(extent / 8) + 1 entries from a 64-tile
// staging row. Its source starts partway through the first metatile.
// Anything copied past the end of that row belongs to another row.
int sonic_uploaded_tiles(int pixel_extent, int origin_tile) {
    if (pixel_extent <= 0) return 0;
    constexpr int tile_pixels = SonicStageTerrain::tile_pixels;
    constexpr int metatile_tiles = SonicStageTerrain::tiles_per_metatile;
    const int requested = (pixel_extent + tile_pixels - 1) / tile_pixels + 1;
    const int phase = origin_tile & (metatile_tiles - 1);
    return std::min(requested, SonicStageTerrain::dma_tiles - phase);
}

// The game's staging buffer can advance before the copy to BG VRAM.
// Recover only edge blocks with both an intact new staging copy and
// an intact old VRAM copy. Preserve partial uploads and live map edits.
void repair_sonic_stale_edge(SonicStageTerrain::Layer& layer,
                             const SonicStageTerrain::Layer& previous,
                             const SonicStageTerrain::Upload& staging,
                             const NdsVramRendererView& vram,
                             int phase_x, int phase_y, int margin) {
    constexpr int side = SonicStageTerrain::tiles_per_metatile;
    constexpr int stride = SonicStageTerrain::dma_tiles;
    constexpr int min_stale_tiles = side / 2;
    const int width = std::min(layer.uploaded_columns, previous.uploaded_columns);
    const int height = std::min(layer.uploaded_rows, previous.uploaded_rows);
    for (int edge : {0, 1}) {
        const int left = edge ? std::max(0, layer.uploaded_columns - margin) : 0;
        const int right = edge ? width : std::min(width, margin);
        for (int by = -phase_y; by < height; by += side) {
            for (int bx = ((left + phase_x) / side) * side - phase_x; bx < right; bx += side) {
                const int x0 = std::max(left, bx), x1 = std::min(right, bx + side);
                const int y0 = std::max(0, by), y1 = std::min(height, by + side);
                if ((x1 - x0) * (y1 - y0) < min_stale_tiles) continue;
                std::array<uint64_t, side> stale{};
                int changed = 0;
                bool supported = true;
                for (int y = y0; y < y1 && supported; ++y) {
                    for (int x = x0; x < x1; ++x) {
                        const int cell = y * stride + x;
                        const uint16_t live = bg_view16(vram, 0, layer.map_base + cell * 2u);
                        const uint16_t old = previous.stale(x, y)
                            ? previous.stale_vram[cell] : previous.tile_at_vram(x, y);
                        const uint16_t next = layer.tile(x, y);
                        if (live != old || staging[(y + phase_y) * stride + x + phase_x] != next) {
                            supported = false;
                            break;
                        }
                        if (live != next) {
                            stale[y - y0] |= uint64_t{1} << x;
                            layer.stale_vram[cell] = live;
                            ++changed;
                        }
                    }
                }
                if (!supported || changed < min_stale_tiles) continue;
                for (int y = y0; y < y1; ++y)
                    layer.stale_columns[y] |= stale[y - y0];
                layer.has_stale = true;
            }
        }
    }
}

bool sonic_stage_reference_matches(const SonicStageOrigin& origin, const Unit& unit, int plane) {
    if (!origin.valid || unit.pa[plane] <= 0 || unit.pd[plane] <= 0) return false;
    // The guest divides the whole-pixel camera phase by its scale, truncates
    // to screen pixels, then multiplies back while setting the affine origin.
    const auto guest_reference = [](int phase, int coefficient) {
        return (phase & ~255) / coefficient * coefficient;
    };
    return unit.refx[plane] == guest_reference(origin.phase_x, unit.pa[plane]) &&
           unit.refy[plane] == guest_reference(origin.phase_y, unit.pd[plane]);
}

void latch_sonic_stage_plane(SonicStageTerrain::Layer& layer, const SonicStageOrigin& origin,
                            const SonicStageOrigin& previous, const Unit& unit, int plane,
                            const NdsVramRendererView& vram) {
    if (!layer.streamer_map || (unit.bgcnt[plane + 2] & 0x0040u) ||
        unit.pb[plane] || unit.pc[plane] || unit.pa[plane] != origin.pixel_width ||
        unit.pd[plane] != origin.pixel_height ||
        (!sonic_stage_reference_matches(origin, unit, plane) &&
         !sonic_stage_reference_matches(previous, unit, plane)))
        return;

    layer.frame_pa = unit.pa[plane];
    layer.frame_pd = unit.pd[plane];
    // Stage tilemaps occupy one half of a 16 KiB BG block. Snapshot live
    // indices only. Palette and character data still follow the scanline.
    if (const uint8_t* map = vram.bg[layer.map_base >> 14u]) {
        std::memcpy(layer.frame_vram.data(), map + (layer.map_base & 0x3fffu),
                    sizeof(layer.frame_vram));
    } else {
        for (size_t i = 0; i < layer.frame_vram.size(); ++i)
            layer.frame_vram[i] = bg_view16(vram, 0, layer.map_base + i * 2u);
    }
}

void snapshot_sonic_stage_terrain(SonicStageTerrain& out, const SonicStageTerrain& previous,
                                  const Unit& unit, const NdsVramRendererView& vram,
                                  int raster_width) {
    constexpr uint32_t camera = 0x0236aad8u;
    constexpr uint32_t ram_first = 0x02000000u;
    constexpr uint32_t ram_end = 0x02400000u;
    std::array<uint32_t, 3> maps{};
    std::array<uint16_t, 2> stage_extent{};
    const auto copy = [](uint32_t address, auto& value) {
        return bus_debug_copy(9, address, reinterpret_cast<uint8_t*>(&value), sizeof(value));
    };
    for (auto& layer : out.layers) {
        layer.matches_vram = false;
        layer.has_stale = false;
        layer.streamer_map = false;
        layer.frame_pa = 0;
    }
    ++g_sonic_stage_diag_frame;
    out.origin = {};
    std::array<uint8_t, 2> stage_and_act{};
    const bool regular_act = copy(0x022c457cu, stage_and_act) && stage_and_act[1] < 2;
    out.fit_water_palace_backdrop = regular_act && stage_and_act[0] == 1;
    out.altitude_limit = regular_act && stage_and_act[0] == 5;
    uint32_t stream_flags = 0;
    if (!copy(camera, stream_flags) || !copy(camera + 0x130u, maps) ||
        !copy(camera + 0x10eu, stage_extent))
        return;

    // The upload call uses camera extents and origin from the same tick.
    auto origin = g_sonic_stage_origin;
    if (!origin.valid) {
        std::array<int32_t, 2> position{};
        std::array<int16_t, 2> offset{}, extent{};
        if (!copy(camera + 4u, position) || !copy(camera + 0x18u, offset) ||
            !copy(camera + 0x1eu, extent))
            return;
        origin.x = ((position[0] >> 8) + offset[0]) >> 3;
        origin.y = ((position[1] >> 8) + offset[1]) >> 3;
        origin.pixel_width = extent[0];
        origin.pixel_height = extent[1];
    }
    out.origin = origin;
    const int first_x = origin.x, first_y = origin.y;
    constexpr int metatile = SonicStageTerrain::tiles_per_metatile;
    constexpr int metatile_pixels = metatile * SonicStageTerrain::tile_pixels;
    const auto upload_at = [&](const SonicStageOrigin& at, int right, int bottom) {
        // The streamer stops filling metatiles at the stage bounds. Old
        // buffer contents beyond that point can still be copied to VRAM.
        return SonicTerrainUpload{
            at.x - first_x, at.y - first_y,
            std::max(0, std::min(sonic_uploaded_tiles(at.pixel_width, at.x), right - at.x)),
            std::max(0, std::min(sonic_uploaded_tiles(at.pixel_height, at.y), bottom - at.y)),
        };
    };
    const uint32_t atlas = maps[0];
    struct AtlasBlock {
        uint32_t address = 0;
        std::array<uint16_t, 64> entries;
    };
    // The atlas is read synchronously before the guest can rewrite it.
    // Both planes commonly reference the same few blank or repeated blocks.
    std::array<AtlasBlock, 32> block_cache;
    for (int plane = 0; plane < 2; ++plane) {
        auto& layer = out.layers[plane];
        if ((unit.bgcnt[plane + 2] & 0xc080u) != 0x8000u ||
            bg_kind(unit, plane + 2) != BgKind::Extended)
            continue;
        const uint32_t layout = maps[plane + 1];
        if (atlas < ram_first || atlas > ram_end - 128u ||
            layout < ram_first || layout > ram_end - 4u) continue;
        std::array<uint16_t, 2> dims{};
        if (!copy(layout, dims)) continue;
        const int cols = dims[0], rows = dims[1];
        if (cols <= 0 || rows <= 0 || cols > 1024 || rows > 1024 ||
            static_cast<uint32_t>(cols * rows) * 2u > ram_end - layout - 4u) continue;

        const int stage_right = std::min(cols, stage_extent[0] / metatile_pixels) * metatile;
        const int stage_bottom = std::min(rows, stage_extent[1] / metatile_pixels) * metatile;
        layer.entries.fill(0);
        const int left = first_x - out.before_x, top = first_y - out.before_y;
        const int right = left + out.columns, bottom = top + out.rows;
        layer.map_left = std::max(0, left) - first_x;
        layer.map_top = std::max(0, top) - first_y;
        layer.map_right = std::min(right, stage_right) - first_x;
        layer.map_bottom = std::min(bottom, stage_bottom) - first_y;
        for (int by = std::max(0, top >> 3); by < std::min(stage_bottom / metatile, (bottom + 7) >> 3); ++by) {
            for (int bx = std::max(0, left >> 3); bx < std::min(stage_right / metatile, (right + 7) >> 3); ++bx) {
                const int x = bx * 8 - left, y = by * 8 - top;
                const int start_x = std::max(0, -x), end_x = std::min(8, out.columns - x);
                const int start_y = std::max(0, -y), end_y = std::min(8, out.rows - y);
                if (start_x >= end_x || start_y >= end_y) continue;
                uint16_t id = 0;
                if (!copy(layout + 4u + static_cast<uint32_t>(by * cols + bx) * 2u, id)) continue;
                const uint32_t tile_block = atlas + uint32_t{id} * 128u;
                auto& block = block_cache[id % block_cache.size()];
                if (tile_block > ram_end - sizeof(block.entries)) continue;
                if (block.address != tile_block) {
                    block.address = 0;
                    if (!copy(tile_block, block.entries)) continue;
                    block.address = tile_block;
                }
                for (int r = start_y; r < end_y; ++r)
                    std::copy_n(block.entries.data() + r * 8 + start_x, end_x - start_x,
                                layer.entries.data() + (y + r) * out.columns + x + start_x);
            }
        }
        // Check the loaded window before using its extension. Cutscenes and
        // saved states can temporarily have a different affine map in VRAM.
        const uint32_t map_base = ((unit.bgcnt[plane + 2] & 0x1f00u) << 3u) +
                                  ((unit.dispcnt & 0x38000000u) >> 11u);
        // The stage streamer queues its two extended maps at 06000000 and
        // 06002000. The callback, enable flags and addresses identify the
        // maps even while no single camera origin matches a partial upload.
        layer.streamer_map = origin.valid && !(stream_flags & 0x10000000u) &&
            (stream_flags & (1u << plane)) && map_base == plane * 0x2000u;
        const auto current = upload_at(origin, stage_right, stage_bottom);
        const int visible_right = raster_width - 1;
        const auto right_tile = (unit.refx_internal[plane] +
            (int64_t{visible_right} * unit.pa[plane] * 256 / raster_width) +
            std::max(0, 191 * unit.pb[plane])) >> 11;
        if (right_tile >= SonicStageTerrain::columns - SonicStageTerrain::before_x)
            sonic_diag_record_issue(SonicTraceIssue::TerrainRightEdgeOob, g_sonic_stage_diag_frame,
                                    plane + 2, static_cast<uint32_t>(right_tile), current.columns);
        layer.map_base = map_base;
        layer.uploaded_columns = current.columns;
        layer.uploaded_rows = current.rows;
        layer.origin_offset_x = layer.origin_offset_y = 0;
        if (!current.columns || !current.rows) continue;
        const auto& prior = previous.layers[plane];
        const bool same_plane = prior.map_base == map_base && prior.layout == layout && prior.atlas == atlas;
        // A previous streamer call can occur after line zero and therefore
        // differ from the previous display snapshot.
        const auto prior_origin = same_plane
            ? (g_sonic_previous_stage_origin.valid ? g_sonic_previous_stage_origin : previous.origin)
            : SonicStageOrigin{};
        latch_sonic_stage_plane(layer, origin, prior_origin, unit, plane, vram);
        SonicTerrainUploads uploads{current};
        const auto add_candidate = [&](size_t slot, SonicTerrainUpload candidate) {
            if ((candidate.dx || candidate.dy) &&
                std::abs(candidate.dx) <= SonicStageTerrain::before_x &&
                std::abs(candidate.dy) <= SonicStageTerrain::before_y)
                uploads[slot] = candidate;
        };
        if (origin.valid && prior_origin.valid) {
            add_candidate(1, upload_at(prior_origin, stage_right, stage_bottom));
            // A pending upload can stay resident through multiple camera steps.
            if (prior.matches_vram && (prior.origin_offset_x || prior.origin_offset_y) &&
                (prior.first_x != prior_origin.x || prior.first_y != prior_origin.y))
                add_candidate(2, {prior.first_x - first_x, prior.first_y - first_y,
                                  prior.uploaded_columns, prior.uploaded_rows});
        }
        // Match only against the stable interior of the upload.
        const int margin = (current.columns * (raster_width - 256) + 2 * raster_width - 1) /
                           (2 * raster_width);
        align_sonic_terrain_plane(layer, vram, uploads, margin);
        if (!layer.matches_vram && !layer.streamer_map && (unit.bgcnt[plane + 2] & 0x2000u) &&
            right_tile >= SonicStageTerrain::dma_tiles)
            sonic_diag_record_issue(SonicTraceIssue::TerrainVramWrapFallback, g_sonic_stage_diag_frame,
                                    plane + 2, static_cast<uint32_t>(right_tile), current.columns);
        layer.stale_columns.fill(0);
        layer.layout = layout;
        layer.atlas = atlas;
        layer.first_x = first_x + layer.origin_offset_x;
        layer.first_y = first_y + layer.origin_offset_y;
        if (!origin.valid || !layer.matches_vram || !prior.matches_vram || !same_plane ||
            layer.origin_offset_x || layer.origin_offset_y ||
            (!prior.has_stale && layer.first_x == prior.first_x && layer.first_y == prior.first_y))
            continue;
        uint32_t staging_address = 0;
        SonicStageTerrain::Upload staging;
        if (!copy(camera + 0x24u + plane * sizeof(staging_address), staging_address) ||
            staging_address < ram_first || staging_address > ram_end - sizeof(staging) ||
            !copy(staging_address, staging))
            continue;
        const int phase_mask = SonicStageTerrain::tiles_per_metatile - 1;
        repair_sonic_stale_edge(layer, prior, staging, vram,
                                first_x & phase_mask, first_y & phase_mask, margin);
    }
}

// Host-only drawing skip (optional Low Spec preset). The whole guest-visible
// latch still runs; only pixels nobody will present are left undrawn.
bool g_draw_skip_requested = false;
bool g_draw_skip = false;

void latch_line(int y, LineJob& job, bool inline_world=false) {
    const bool engine_a_on_top = (nds_powercontrol9() & 0x8000u) != 0;
    job.y = y;
    job.buffer = static_cast<uint32_t>(g_front ^ 1);
    job.line3d = nullptr;
    job.menu_foreground_layers = g_menu_foreground_layers;
    job.sonic_world_map_hud = g_sonic_world_map_hud_enabled;
    job.world_map = nullptr;
    if (y == 0) {
        auto plan = g_sonic_panorama;
        if (plan.lcd_mask && plan.lcd_mask != 3u &&
            (plan.mode == NdsSonicPanorama::Gameplay || plan.mode == NdsSonicPanorama::Results ||
             plan.mode == NdsSonicPanorama::ExtraFinale || plan.mode == NdsSonicPanorama::ExtraTeamAttack || plan.mode == NdsSonicPanorama::ExtraResults ||
             plan.mode == NdsSonicPanorama::ExtraFarewell ||
             plan.mode == NdsSonicPanorama::BossBattle))
            plan.lcd_mask = engine_a_on_top ? 1u : 2u;
        g_sonic_published_panorama[job.buffer] = plan;
    }
    job.panorama = g_sonic_published_panorama[job.buffer];
    if (y == 0) {
        nds_gpu3d_hires_latch(job.buffer, static_cast<uint16_t>(g_unit[0].master_bright));
        g_bitmap_rows[job.buffer] = {};
        const int raster_width = nds_gpu3d_output_width();
        auto& native = g_pc_layers[job.buffer];
        native.left = (raster_width - 256) / 2;
        native.raster_width = raster_width;
        auto& wide = g_pc_wide_layers[job.buffer];
        wide.width = job.panorama.width;
        wide.left = (raster_width - wide.width) / 2;
        wide.raster_width = raster_width;
    }
    // Rush can capture its 3D player into OBJ textures, so BG0's 3D flag
    // is not a reliable indicator. Follow the main engine's physical LCD.
    g_present_main_route.record(job.buffer,g_unit[0].dispcnt,engine_a_on_top);
    job.direct_class = static_cast<uint8_t>(g_direct_frame_class);
    job.direct_extra_bg_mask = g_direct_extra_bg_mask;
    for (int e = 0; e < 2; ++e) {
        job.unit[e] = g_unit[e];
        job.screen[e] = static_cast<uint32_t>(engine_a_on_top ? e : (e ^ 1));
        job.palette[e] = nds_vram_renderer_palette(e);
        job.oam[e] = nds_vram_renderer_oam(e);
        job.vram[e] = nds_vram_renderer_view(e);
        if(y==0) g_normal_life_plan[job.buffer][e]=snapshot_normal_lives(job.unit[e],e,job.oam[e],job.vram[e]);
        job.normal_lives[e]=g_normal_life_plan[job.buffer][e];
    }
    if (job.panorama.mode == NdsSonicPanorama::Fixed &&
        ((job.unit[0].dispcnt >> 16) & 3u) == 2u)
        ++g_bitmap_rows[job.buffer][job.screen[0]];
    if (g_sonic_world_map && job.vram[0] && (job.unit[0].bgcnt[3] & 0xfffcu) == 0xa010u) {
        auto& map = g_sonic_world_maps[job.buffer];
        if (y == 0) {
            // The map task can upload a new tile window after the presenter
            // reads the camera. Match the actual VRAM window for this frame.
            const int guess = map.first_column;
            int best = 0;
            for (int column = std::max(0, guess - 4);
                 column <= std::min(kSonicMapWidth - 28, guess + 4); ++column) {
                int score = 0;
                for (int row : {4, 11, 18, 24}) {
                    for (int x : {4, 9, 14, 19, 24})
                        score += map.entry(column + x, row) ==
                            bg_view16(*job.vram[0], 0, (row * 64 + x) * 2u);
                }
                if (score > best) {
                    best = score;
                    map.first_column = column;
                }
            }
            if (best < 16) g_sonic_world_map = nullptr;
        }
        job.world_map = g_sonic_world_map;
    }
    job.engine_active[0] = !g_direct_frame_active;
    job.engine_active[1] = true;

    // DISPCAPCNT latches at the top of the frame; setting the enable bit
    // mid-frame does not capture until the next frame. melonDS's arm skips
    // only its own force-blank cases (VCount>192, engine-B power-off),
    // neither of which applies to engine A here. This ran inside the engine-A
    // render before the force-blank early-out, and it is guest-readable
    // through DISPCAPCNT, so it belongs on this thread.
    if (y == 0 && (g_unit[0].capture & 0x80000000u))
        g_unit[0].capture_latch = true;
    job.unit[0].capture_latch = g_unit[0].capture_latch;
    if (y == 0) {
        // A display capture writes guest VRAM, so such a frame is always drawn.
        g_draw_skip = g_draw_skip_requested && !g_unit[0].capture_latch;
        if (!g_draw_skip) nds_gpu3d_draw_deferred();
    }

    job.cap = false;
    job.capw = 0;
    if (job.unit[0].capture_latch) {
        static constexpr uint16_t kCapW[4] = {128, 256, 256, 256};
        static constexpr uint8_t kCapH[4] = {128, 64, 128, 192};
        const uint32_t size = (job.unit[0].capture >> 20) & 3u;
        job.capw = kCapW[size];
        job.cap = y < kCapH[size];
    }
    job.bg0_3d = (job.unit[0].dispcnt & 0x8u) != 0 &&
                 (job.unit[0].dispcnt & 0x100u) != 0;

    // Exact geometry-to-published-panorama join. Every row must use the same
    // native 3D bank, actual engine A LCD and frame aperture; reject capture,
    // blank, forced non-3D, partial or changing frames.
    auto& bossFx=g_bossSuperFxScanout[job.buffer];
    if(!y)bossFx={};
    if(job.panorama.mode==NdsSonicPanorama::BossBattle&&job.panorama.width>256&&
       job.panorama.lcd_mask==(1u<<job.screen[0])&&job.bg0_3d&&job.engine_active[0]&&
       !line_forceblank(job,0)&&((job.unit[0].dispcnt>>16)&3u)==1u&&!job.cap&&!g_frame_capture_active&&!g_present_capture_active){
        std::array<uint32_t,9> box{};
        if(rush_super_boss_fx_box_qa(box.data())&&box[4]==nds_gpu3d_output_width()&&
           box[4]>=job.panorama.width){
            if(!y){bossFx.box=box;bossFx.lcd=job.screen[0];bossFx.width=job.panorama.width;}
            if(bossFx.rows==unsigned(y)&&box==bossFx.box&&bossFx.lcd==unsigned(job.screen[0])&&bossFx.width==job.panorama.width)++bossFx.rows;
        }
    }
    sonic_capture_camera_gap(job);
    const int raster_width = nds_gpu3d_output_width();
    const bool stage_scanout = job.panorama.mode == NdsSonicPanorama::Gameplay &&
        (job.panorama.lcd_mask & (1u << job.screen[0])) &&
        job.panorama.width > 256 && job.panorama.width <= raster_width &&
        nds_gpu3d_guest_wide_projection();
    job.sonic_wide_width = stage_scanout ? raster_width : 0;
    job.terrain = nullptr;
    auto& terrain = g_sonic_stage_terrain[job.buffer];
    if (y == 0) {
        if (job.sonic_wide_width && job.vram[0])
            snapshot_sonic_stage_terrain(terrain, g_sonic_stage_terrain[g_front],
                                         job.unit[0], *job.vram[0], job.sonic_wide_width);
        else {
            terrain.origin = {};
            for (auto& layer : terrain.layers) {
                layer.matches_vram = false;
                layer.streamer_map = false;
            }
        }
    }
    if (job.sonic_wide_width && job.vram[0]) job.terrain = &terrain;

    const bool direct_3d = job.engine_active[0] && !line_forceblank(job, 0) &&
        job.bg0_3d && ((job.unit[0].dispcnt >> 16) & 3u) == 1u;
    if (direct_3d) g_main_displayed_3d[job.buffer] = true;
    job.pc_raster = direct_3d && nds_gpu3d_pc_raster_line_ready();
    if (job.pc_raster) {
        const auto& u = job.unit[0];
        auto* config = g_pc_layers[job.buffer].scanlines.data() + y * 4;
        config[0] = u.bldcnt;
        config[1] = u.master_bright;
        config[2] = (1u + job.screen[0]) | (uint32_t{nds_gpu3d_render_xpos()} << 8) |
                    (uint32_t{u.bgcnt[0] & 3u} << 24);
        config[3] = u.eva | (uint32_t{u.evb} << 8) | (uint32_t{u.evy} << 16);
        if (job.sonic_wide_width ||
            ((job.panorama.lcd_mask & (1u << job.screen[0])) && job.panorama.width > 256))
            std::copy_n(config, 4, g_pc_wide_layers[job.buffer].scanlines.data() + y * 4);
    }

    if (!y && inline_world) worlds[job.buffer].begin(job,world_request);
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
    if(!y)hoverWorldBegin(job,inline_world);
#endif
    if (!y) android_finish_scanout();
    // The 3D line and the wide-3D snapshot are pulled here, in scanline order,
    // under exactly the condition the inline render used: GPU3D::GetLine writes
    // a single shared scratch buffer and SoftRenderer::GetLine consumes
    // scanline-semaphore tokens, so no other thread may call it.
    const bool engine_a_renders =
        job.engine_active[0] && !line_forceblank(job, 0);
    if (engine_a_renders && !g_draw_skip &&
        line_general_path(job.unit[0], 0, job.bg0_3d, job.cap)) {
        const uint32_t* const line3d = nds_gpu3d_line(y);
        if (line3d) {
            std::copy_n(line3d, 256, job.line3d_storage.data());
            job.line3d = job.line3d_storage.data();
        }
        if (job.bg0_3d) {
            const uint16_t wide_width = nds_gpu3d_output_width();
            static const bool identityProbe=[] {const char* p=std::getenv("RUSH_SUPER_QA_HOVER_PRESENT_IDENTITY");return p&&p[0]=='1'&&p[1]==0;}();
            // Ordinary gameplay keeps native 256 raster; read its existing scanline copy.
            // Do not fetch an extra GetLine or change native/host compositor pixels.
            if(identityProbe && wide_width==256u && job.line3d)
                rush_hover_identity_native_line_qa(job.line3d_storage.data(),256u,y);
#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
            if(wide_width==256u&&job.line3d)rush_hover_native_cal_line_qa(job.line3d_storage.data(),256u,y);
#endif
            if (wide_width > 256u &&
                wide_width <= static_cast<uint16_t>(kMaxAdaptiveWidth)) {
                const size_t offset = static_cast<size_t>(y) * wide_width;
                std::copy_n(nds_gpu3d_wide_line(y), wide_width,
                            g_wide_3d_frame[job.buffer].data() + offset);
                if(identityProbe) rush_hover_identity_native_line_qa(g_wide_3d_frame[job.buffer].data()+offset,wide_width,y);
                if (g_adaptive_skybox_fill) {
                    const uint32_t* const attr = nds_gpu3d_wide_attr_line(y);
                    if (attr)
                        std::copy_n(attr, wide_width,
                                    g_wide_3d_attr_frame[job.buffer].data() +
                                        offset);
                }
                g_wide_3d_width[job.buffer] = wide_width;
            }
        }
    }

    // Affine reference accumulators advance once per decoded line, per layer.
    for (int e = 0; e < 2; ++e) {
        if (!job.engine_active[e] || line_forceblank(job, e)) continue;
        const Unit& snapshot = job.unit[e];
        const bool bg0_3d_e = (e == 0) && job.bg0_3d;
        const bool cap_e = (e == 0) && job.cap;
        if (line_general_path(snapshot, e, bg0_3d_e, cap_e)) {
            const uint32_t mode = (snapshot.dispcnt >> 16) & (e ? 1u : 3u);
            const bool need_comp =
                mode == 1u || (cap_e && !(snapshot.capture & 0x01000000u));
            if (!need_comp) continue;   // nothing decoded, nothing advances
        }
        const uint8_t active = bg_active_mask(snapshot, bg0_3d_e);
        for (int bg = 2; bg < 4; ++bg)
            if (active & (1u << bg)) advance_affine_line(g_unit[e], bg);
    }
}

void place_native_sonic_line(uint32_t* dst, int width, const uint32_t* native) {
    const int left = (width - 256) / 2;
    std::fill_n(dst, left, native[0]);
    std::copy_n(native, 256, dst + left);
    std::fill_n(dst + left + 256, width - left - 256, native[255]);
}

void render_sonic_wide_line(const LineJob& job, LineScratch& sc) {
    const int width = job.sonic_wide_width;
    if (!width) return;
    const auto& u = job.unit[0];
    const size_t offset = static_cast<size_t>(job.y) * width;
    const int visible_width = job.panorama.width;
    const int lcd = job.screen[0];
    auto* dst = g_sonic_panorama_pixels[job.buffer][lcd].data() + job.y * visible_width;
    if (!job.engine_active[0] || line_forceblank(job, 0) ||
        ((u.dispcnt >> 16) & 3u) != 1u || !job.palette[0] || !job.oam[0] || !job.vram[0]) {
        const auto* native = g_fb[job.buffer][lcd].data() + job.y * 256;
        place_native_sonic_line(dst, visible_width, native);
        return;
    }
    const auto* line3d = job.bg0_3d ? g_wide_3d_frame[job.buffer].data() + offset : nullptr;
    const bool shared_backgrounds = line_general_path(u, 0, job.bg0_3d, job.cap) ||
        (job.menu_foreground_layers && job.screen[0] == 1);
    compose_line6(0, job.y, u, job.palette[0], job.oam[0], *job.vram[0],
                  line3d, job.bg0_3d, sc.wide_comp6.data(), sc,
                  job.pc_raster ? &g_pc_wide_layers[job.buffer] : nullptr, nullptr, 0,
                  width, shared_backgrounds, NdsSonicPanorama::None, false, job.panorama.width,
                  nullptr, job.terrain, job.panorama.hud_inset, &job.normal_lives[0]);
    const uint32_t mode = u.master_bright >> 14;
    const uint32_t intensity = std::min<uint32_t>(16, u.master_bright & 31u);
    const int crop = (width - visible_width) / 2;
    for (int x = 0; x < visible_width; ++x) {
        auto color = sc.wide_comp6[x + crop];
        if (mode == 1u) color = brighten(color, intensity, 0u);
        if (mode == 2u) color = darken(color, intensity, 15u);
        dst[x] = to_rgb32(color);
    }
}

#include "map_landscape.inc"
void render_sonic_panorama_line(const LineJob& job, int engine, LineScratch& sc) {
    const auto& frame = job.panorama;
    const int lcd = job.screen[engine];
    if (!(frame.lcd_mask & (1u << lcd)) || (engine == 0 && job.sonic_wide_width)) return;
    const int raster_width = nds_gpu3d_output_width();
    const int width = std::max(raster_width,int(frame.width));
    const int crop = (width - frame.width) / 2;
    auto* dst = g_sonic_panorama_pixels[job.buffer][lcd].data() + job.y * frame.width;
    const auto& u = job.unit[engine];
    const auto* native = g_fb[job.buffer][lcd].data() + job.y * 256;
    const bool options_front = frame.mode == NdsSonicPanorama::Options && lcd == 1;
    if (frame.mode == NdsSonicPanorama::BossTransition && engine == 1) {
        // The second engine displays a native-width capture. Beyond the
        // capture the backdrop palette flashes white on alternate frames.
        place_native_sonic_line(dst, frame.width, native);
        return;
    }
    if (frame.mode == NdsSonicPanorama::Fixed && native[0] == native[255]) {
        const unsigned value = native[0] & 255u;
        if ((native[0] & 0xffffffu) == value * 0x010101u) {
            // Publisher and loading mattes cover every column while the
            // logo and other fixed art remain at the original scale.
            place_native_sonic_line(dst, frame.width, native);
            return;
        }
    }
    if ((frame.mode == NdsSonicPanorama::Results || frame.mode == NdsSonicPanorama::ExtraResults) &&
        std::all_of(native + 1, native + 256, [native](uint32_t pixel) { return pixel == native[0]; })) {
        // A complete wipe row covers the entire results canvas, including
        // when it is drawn with a native-size window or bitmap.
        if (engine == 0 && job.pc_raster)
            g_pc_wide_layers[job.buffer].scanlines[4 * job.y + 2] = 0;
        std::fill_n(dst, frame.width, native[0]);
        return;
    }
    if (!job.engine_active[engine] || line_forceblank(job, engine) || !job.vram[engine] ||
        ((u.dispcnt >> 16) & (engine ? 1u : 3u)) != 1u) {
        if (options_front) std::fill_n(dst, frame.width, 0u);
        else place_native_sonic_line(dst, frame.width, native);
        return;
    }
    const bool bg0 = engine == 0 && job.bg0_3d;
    const uint32_t* line3d = nullptr;
    std::array<uint32_t,kMaxAdaptiveWidth> centered{};
    if(bg0 && raster_width==width && raster_width>256)
        line3d=g_wide_3d_frame[job.buffer].data()+job.y*raster_width;
    else if(bg0 && job.line3d) {
        std::copy_n(job.line3d,256,centered.data()+(width-256)/2);
        line3d=centered.data();
    }
    if(!engine && frame.mode==NdsSonicPanorama::WorldMap)
        capture_map_portrait(job);
    const bool map_panel=!engine && frame.mode==NdsSonicPanorama::WorldMap &&
        (u.dispcnt&0x407u)==0x403u && (u.bgcnt[2]&0x7fbcu)==0x0484u;
    if(!engine && job.y==96 && frame.mode==NdsSonicPanorama::WorldMap)
        capture_map_landscape(job,line3d?line3d+(width-256)/2:nullptr);
    // The panel is moved over a saved map that already contains the player.
    // Resolve its BG2 and OBJ pixels without the native 3D model occluding them.
    if(map_panel) line3d=nullptr;
    std::array<uint32_t, kMaxAdaptiveWidth> alpha{};
    compose_line6(engine, job.y, u, job.palette[engine], job.oam[engine], *job.vram[engine],
                  line3d, bg0, sc.wide_comp6.data(), sc,
                  engine == 0 && job.pc_raster && frame.width > 256 ? &g_pc_wide_layers[job.buffer] : nullptr,
                  (options_front || frame.mode == NdsSonicPanorama::CharacterArt || map_panel) ? alpha.data() : nullptr, 0x13u,
                  width, false, frame.mode, options_front, frame.width, job.world_map, nullptr, frame.hud_inset, &job.normal_lives[engine]);
    const unsigned mode = u.master_bright >> 14;
    const unsigned intensity = std::min<unsigned>(16u, u.master_bright & 31u);
    for (int x = 0; x < frame.width; ++x) {
        auto color = sc.wide_comp6[x + crop];
        if (mode == 1u) color = brighten(color, intensity, 0u);
        if (mode == 2u) color = darken(color, intensity, 15u);
        dst[x] = options_front && !alpha[x + crop] ? 0u : to_rgb32(color);
        if (map_panel && alpha[x+crop])
            dst[x]=(dst[x]&0xffffffu)|0xfe000000u;
        if (frame.mode == NdsSonicPanorama::CharacterArt)
            dst[x] = (dst[x] & 0xffffffu) | (alpha[x + crop] << 24);
    }
}

// A frame drains before the next y=0. Only lines touching
// the same world row require ordering. Claims are FIFO, so dependencies
// always point to a job which has already been claimed.
struct alignas(64) RowFence {
    std::atomic<bool> ready{false};
    int prior[3];
};
RowFence fences[192];
void prepare_dependencies(const LineJob& job) {
    auto& f=fences[job.y];
    f.ready.store(false,std::memory_order_relaxed);
    std::fill_n(f.prior,3,-1);
    const auto& w=worlds[job.buffer];
    if(margins::tracePlayer()) { f.prior[0]=job.y-1; return; }
    if(!w.width) return;
    static std::vector<int> last;
    if(!job.y) last.assign(w.height,-1);
    int count=0;
    for(int offset:{w.dy[0],w.dy[1],w.projectionY}) {
        int row=job.y+offset;
        if(unsigned(row)>=last.size() || last[row]==job.y) continue;
        f.prior[count++]=last[row];
        last[row]=job.y;
    }
}
void render_line_job(LineJob& job, LineScratch& sc) {
    if (!profiling()) {
        if (job.engine_active[0]) render_engine_line(job, 0, sc);
        render_sonic_wide_line(job, sc);
        render_sonic_panorama_line(job, 0, sc);
        if (job.engine_active[1]) render_engine_line(job, 1, sc);
        render_sonic_panorama_line(job, 1, sc);
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
        hoverWorldCompose(job,sc);
#endif
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    if (job.engine_active[0]) render_engine_line(job, 0, sc);
    render_sonic_wide_line(job, sc);
    render_sonic_panorama_line(job, 0, sc);
    const auto middle = std::chrono::steady_clock::now();
    if (job.engine_active[1]) render_engine_line(job, 1, sc);
    render_sonic_panorama_line(job, 1, sc);
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
    hoverWorldCompose(job,sc);
#endif
    const auto finish = std::chrono::steady_clock::now();
    sc.render_ns += ns_since(start, finish);
    const uint64_t engine_a_ns = ns_since(start, middle);
    sc.engine_ns[0] += engine_a_ns;
    sc.direct_class_engine_a_ns[job.direct_class] += engine_a_ns;
    if (job.direct_class == NDS_GPU2D_DIRECT_EXTRA_BG)
        sc.direct_extra_bg_mask_engine_a_ns[job.direct_extra_bg_mask] +=
            engine_a_ns;
    sc.engine_ns[1] += ns_since(middle, finish);
    ++sc.scanlines;
}

// Fold a scratch's profiling accumulators into the module counters. Called on
// the scheduler thread at a drain, so the counters never tear.
void merge_scratch(LineScratch& sc) {
    if (!sc.scanlines && !sc.render_ns && !sc.obj_ns) return;
    g_render_ns += sc.render_ns;
    g_obj_ns += sc.obj_ns;
    g_render_scanlines += sc.scanlines;
    for (int e = 0; e < 2; ++e) {
        g_engine_ns[e] += sc.engine_ns[e];
        g_no_effect_lines[e] += sc.no_effect_lines[e];
        for (int i = 0; i < 5; ++i)
            g_text_lines[e][i] += sc.text_lines[e][i];
    }
    for (uint32_t i = 0; i < NDS_GPU2D_DIRECT_CLASS_COUNT; ++i)
        g_direct_class_engine_a_ns[i] += sc.direct_class_engine_a_ns[i];
    for (uint32_t i = 0; i < NDS_GPU2D_DIRECT_BG_MASK_COUNT; ++i)
        g_direct_extra_bg_mask_engine_a_ns[i] +=
            sc.direct_extra_bg_mask_engine_a_ns[i];
    sc.render_ns = 0;
    sc.obj_ns = 0;
    sc.scanlines = 0;
    std::memset(sc.engine_ns, 0, sizeof(sc.engine_ns));
    std::memset(sc.text_lines, 0, sizeof(sc.text_lines));
    std::memset(sc.no_effect_lines, 0, sizeof(sc.no_effect_lines));
    std::memset(sc.direct_class_engine_a_ns, 0,
                sizeof(sc.direct_class_engine_a_ns));
    std::memset(sc.direct_extra_bg_mask_engine_a_ns, 0,
                sizeof(sc.direct_extra_bg_mask_engine_a_ns));
}

LineJob g_latch_job{};
LineScratch g_inline_scratch{};


// ---- Worker pool ---------------------------------------------------------
// Topology mirrors the in-tree GPU3D soft-renderer contract: an atomic
// progress counter plus a condition-variable wait, with the scheduler thread
// helping rather than idling at a drain.

constexpr uint32_t kJobSlots = 256;   // > 192 lines per frame, power of two

struct Pool {
    std::array<LineJob, kJobSlots> jobs{};
    // head: slots published by the scheduler thread.
    // claim: slots handed out to a renderer (worker or a helping drain).
    // done: slots whose render has returned.
    std::atomic<uint64_t> head{0};
    std::atomic<uint64_t> claim{0};
    std::atomic<uint64_t> done{0};
    std::atomic<bool> stop{false};
    std::mutex m;
    std::condition_variable work_cv;
    std::condition_variable done_cv;
    std::vector<std::thread> threads;
    std::vector<std::unique_ptr<LineScratch>> scratch;
};

std::unique_ptr<Pool> g_pool;
bool g_threaded_requested = false;
unsigned g_worker_count = 1;

uint64_t g_threaded_lines = 0;
uint64_t g_inline_lines = 0;
uint64_t g_fence_drains[NDS_GPU2D_FENCE_CAUSE_COUNT] = {};
uint64_t g_fenced_lines[NDS_GPU2D_FENCE_CAUSE_COUNT] = {};
uint64_t g_fence_wait_ns = 0;
uint64_t g_fence_helped_lines = 0;
uint64_t g_staged_captures = 0;
// Banks holding a staged, not-yet-applied capture write.
uint32_t g_staged_bank_mask = 0;
// Next ring index whose staged capture has still to be applied.
uint64_t g_capture_apply_index = 0;

// Wait until an earlier row is finished. It is usually a moment away, but when
// its thread has lost the CPU, polling only takes that CPU from it, so after a
// short spin the waiter really sleeps.
void wait_row(std::atomic<bool>& ready) {
    for(int spin=0;spin<256;++spin) {
        if(ready.load(std::memory_order_acquire)) return;
#if defined(__x86_64__) || defined(__i386__)
        __builtin_ia32_pause();
#endif
    }
    while(!ready.load(std::memory_order_acquire)) {
#if defined(_WIN32)
        bool pending=false;
        WaitOnAddress(&ready,&pending,sizeof(pending),2);
#else
        std::this_thread::yield();
#endif
    }
}
void render_ordered(LineJob& job,LineScratch& sc) {
    auto& f=fences[job.y];
    for(int dep:f.prior) if(dep>=0) wait_row(fences[dep].ready);
    render_line_job(job,sc);
    f.ready.store(true,std::memory_order_seq_cst);
#if defined(_WIN32)
    WakeByAddressAll(&f.ready);
#endif
}
void worker_main(Pool* pool, LineScratch* sc) {
    // Registered with the always-on host sampler so that emu-thread time spent
    // WAITING on this pool is attributable to the pool's own host symbols
    // rather than showing up as an unexplained gap in the emu profile
    // (host_profile.h). Scoped: the pool is torn down and rebuilt when the
    // worker count changes, and a leaked slot would cost a failing suspend
    // every tick thereafter.
    NdsHostProfThreadScope hostprof_scope(NDS_HOSTPROF_ROLE_RENDER);
    for (;;) {
        uint64_t index = 0;
        bool have = false;
        for (;;) {
            if (pool->stop.load(std::memory_order_acquire)) return;
            uint64_t c = pool->claim.load(std::memory_order_acquire);
            const uint64_t h = pool->head.load(std::memory_order_acquire);
            if (c < h) {
                if (pool->claim.compare_exchange_weak(
                        c, c + 1, std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    index = c;
                    have = true;
                    break;
                }
                continue;
            }
            std::unique_lock<std::mutex> lock(pool->m);
            if (pool->stop.load(std::memory_order_acquire)) return;
            if (pool->claim.load(std::memory_order_acquire) >=
                pool->head.load(std::memory_order_acquire))
                // Bounded so that no future publish/notify ordering mistake
                // can wedge a worker asleep with work queued; the predicate is
                // re-checked on every wakeup.
                pool->work_cv.wait_for(lock, std::chrono::milliseconds(2));
        }
        if (!have) continue;
        render_ordered(pool->jobs[index % kJobSlots], *sc);
        pool->done.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard<std::mutex> lock(pool->m);
        }
        pool->done_cv.notify_all();
    }
}

// The guest-visible half of display capture: the VRAM write and the texture
// generation bump the 3D engine reads. Runs on the scheduler thread only, in
// ring order, so the sequence of writes is exactly the single-threaded one.
void (*g_gpu2d_wait_pump)(void*) = nullptr;
void* g_gpu2d_wait_context = nullptr;

void drain_pool(uint32_t cause);

void apply_staged_capture(LineJob& job) {
    if (!job.capture_count) return;
    uint16_t* const dstp = reinterpret_cast<uint16_t*>(
        nds_vram_bank_data(job.capture_dstbank));
    uint32_t dstaddr = job.capture_dstaddr;
    for (uint32_t i = 0; i < job.capture_count; ++i) {
        dstp[dstaddr] = job.capture_pixels[i];
        dstaddr = (dstaddr + 1u) & 0xFFFFu;
    }
    job.capture_count = 0;
    ++g_staged_captures;
    nds_vram_note_capture_write();
}

void stop_pool() {
    if (!g_pool) return;
    // Any staged capture write must land in guest VRAM before the ring that
    // holds it goes away.
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    Pool* const pool = g_pool.get();
    {
        std::lock_guard<std::mutex> lock(pool->m);
        pool->stop.store(true, std::memory_order_release);
    }
    pool->work_cv.notify_all();
    for (auto& t : pool->threads)
        if (t.joinable()) t.join();
    for (auto& sc : pool->scratch) merge_scratch(*sc);
    g_pool.reset();
}

void start_pool() {
    if (g_pool || !g_threaded_requested) return;
    g_pool = std::make_unique<Pool>();
    Pool* const pool = g_pool.get();
    g_capture_apply_index = 0; // new ring starts at zero
    const unsigned n = g_worker_count ? g_worker_count : 1u;
    pool->scratch.reserve(n);
    pool->threads.reserve(n);
    for (unsigned i = 0; i < n; ++i)
        pool->scratch.push_back(std::make_unique<LineScratch>());
    for (unsigned i = 0; i < n; ++i)
        pool->threads.emplace_back(worker_main, pool, pool->scratch[i].get());
}

// Apply every staged capture up to (not including) `target`, in ring order.
// Every one of those jobs has completed by the time this is called.
void apply_staged_range(uint64_t target) {
    Pool* const pool = g_pool.get();
    if (!pool) return;
    for (; g_capture_apply_index < target; ++g_capture_apply_index)
        apply_staged_capture(pool->jobs[g_capture_apply_index % kJobSlots]);
    g_staged_bank_mask = 0;
    nds_gpu2d_staged_captures.store(0u, std::memory_order_relaxed);
}

// Render every published-but-unrendered job, helping rather than idling, then
// wait for any job a worker is still inside.
void drain_pool(uint32_t cause) {
    Pool* const pool = g_pool.get();
    if (!pool) return;
    const uint64_t target = pool->head.load(std::memory_order_acquire);
    const uint64_t already = pool->done.load(std::memory_order_acquire);
    if (already >= target) {
        nds_gpu2d_jobs_outstanding.store(0u, std::memory_order_relaxed);
        apply_staged_range(target);
        return;
    }
    if (cause < NDS_GPU2D_FENCE_CAUSE_COUNT) {
        ++g_fence_drains[cause];
        g_fenced_lines[cause] += target - already;
    }
    const auto wait_start = std::chrono::steady_clock::now();
    unsigned helped = 0;
    uint64_t presentation_ns = 0;
    const auto service_present = [&] {
        const auto start = std::chrono::steady_clock::now();
        g_gpu2d_wait_pump(g_gpu2d_wait_context);
        presentation_ns += ns_since(start, std::chrono::steady_clock::now());
    };
    for (;;) {
        uint64_t c = pool->claim.load(std::memory_order_acquire);
        if (c >= target) break;
        if (!pool->claim.compare_exchange_weak(c, c + 1,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire))
            continue;
        render_ordered(pool->jobs[c % kJobSlots], g_inline_scratch);
        ++g_fence_helped_lines;
        pool->done.fetch_add(1, std::memory_order_acq_rel);
        if (g_gpu2d_wait_pump && (++helped & 7u) == 0)
            service_present();
    }
    while (pool->done.load(std::memory_order_acquire) < target) {
        if (g_gpu2d_wait_pump) service_present();
        std::unique_lock<std::mutex> lock(pool->m);
        if (pool->done.load(std::memory_order_acquire) >= target) break;
        pool->done_cv.wait_for(lock, std::chrono::microseconds(200));
    }
    g_fence_wait_ns += ns_since(wait_start, std::chrono::steady_clock::now()) - presentation_ns;
    nds_gpu2d_jobs_outstanding.store(0u, std::memory_order_relaxed);
    apply_staged_range(target);
    for (auto& sc : pool->scratch) merge_scratch(*sc);
    merge_scratch(g_inline_scratch);
}

// Capture lines render on a worker; only the VRAM write is deferred to the
// scheduler thread. What a deferred write must not do is let a later line read
// the destination bank and see stale data.
//
// BG/OBJ decode can never be that reader: DoCapture writes only when the
// destination bank is LCDC-mapped, and a bank has one VRAMCNT setting, so an
// LCDC bank is by construction absent from the BG/OBJ renderer views. A
// VRAMCNT remap that would change that already fences (F14).
//
// That leaves exactly two readers, both engine A: display mode 2, which reads
// the DISPCNT-selected LCDC bank, and the capture unit's own source B, which
// reads the same bank field. Either one hitting a bank with a staged write
// takes a drain first -- after which the line still goes to a worker.
bool line_reads_staged_bank(const LineJob& job) {
    if (!g_staged_bank_mask) return false;
    const Unit& u = job.unit[0];
    const uint32_t bank_bit = 1u << ((u.dispcnt >> 18) & 3u);
    if (!(g_staged_bank_mask & bank_bit)) return false;
    if (((u.dispcnt >> 16) & 3u) == 2u) return true;   // VRAM display
    // Source B is read unless the capture takes source A only, or is fed from
    // the (unimplemented, all-zero) main-memory FIFO.
    return job.cap && ((u.capture >> 29) & 3u) != 0u &&
           !(u.capture & 0x02000000u);
}

// g_pool holds joinable std::threads; destroying it with the workers still
// running would call std::terminate. This guard is declared after g_pool so it
// is destroyed first, joining them at process exit.
struct PoolShutdownGuard {
    ~PoolShutdownGuard() { stop_pool(); }
};
PoolShutdownGuard g_pool_shutdown_guard{};

void submit_line(int y) {
    if (!g_pool) {
        latch_line(y, g_latch_job,true);
        if (g_draw_skip) return;
        render_line_job(g_latch_job, g_inline_scratch);
        // Single-threaded: the capture write lands immediately, exactly where
        // DoCapture used to run.
        apply_staged_capture(g_latch_job);
        merge_scratch(g_inline_scratch);
        ++g_inline_lines;
        return;
    }
    Pool* const pool = g_pool.get();
    // Reserve the slot before latching into it.
    uint64_t head = pool->head.load(std::memory_order_relaxed);
    if (head - pool->done.load(std::memory_order_acquire) >= kJobSlots) {
        drain_pool(NDS_GPU2D_FENCE_SLOTS);
        head = pool->head.load(std::memory_order_relaxed);
    }
    LineJob& job = pool->jobs[head % kJobSlots];
    latch_line(y, job, true);
    if (g_draw_skip) return;
    prepare_dependencies(job);
    if (line_reads_staged_bank(job)) {
        drain_pool(NDS_GPU2D_FENCE_CAPTURE);
        // The drain does not move head, so the reserved slot is still ours.
    }
    if (job.cap)
        g_staged_bank_mask |=
            1u << ((job.unit[0].capture >> 16) & 3u);
    // Publish under the mutex: a worker that has already evaluated its
    // predicate and is between that check and its wait would otherwise miss
    // the notification and sleep with work queued.
    {
        std::lock_guard<std::mutex> lock(pool->m);
        pool->head.store(head + 1, std::memory_order_release);
    }
    nds_gpu2d_jobs_outstanding.store(1u, std::memory_order_relaxed);
    if (job.cap)
        nds_gpu2d_staged_captures.store(1u, std::memory_order_relaxed);
    ++g_threaded_lines;
    if ((y & 7) == 7) pool->work_cv.notify_all();
}

// Defined with the adaptive-compositor band pool further down (it needs
// AdaptiveCtx). Declared here so the reset/profile/shutdown entry points above
// the compositor can reach it.
unsigned g_band_helper_count = 0;
void stop_band_pool();
void start_band_pool();
void band_pool_stats(uint64_t* frames, uint64_t* serial_frames,
                     uint64_t* helper_lines);
void band_pool_reset_stats();

} // namespace

void nds_gpu2d_reset(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    g_unit={};
    g_sonic_world_map_hud_enabled = false;
    for (auto& frame : g_sonic_world_map_hud) frame.rows.fill(false);
    for (auto& layers : g_pc_layers) layers.scanlines.fill(0);
    for (auto& layers : g_pc_wide_layers) layers.scanlines.fill(0);
    for (auto& frame : g_sonic_published_panorama) frame = {};
    for(auto& fx:g_bossSuperFxScanout)fx={};
    for(auto& frame : g_normal_life_plan) for(auto& plan:frame) plan={};
    g_main_displayed_3d[0] = g_main_displayed_3d[1] = false;
    g_front = 0;
    g_present_main_route={};
    g_sonic_camera_gap[0].height = g_sonic_camera_gap[1].height = 0;
    g_sonic_camera_gap_frames = 0;
    g_direct_frame_active = false;
    g_direct_present_frame_active = false;
    g_frame_capture_active = false;
    g_present_capture_active = false;
    g_direct_current_frame = {};
    g_direct_present_frame = {};
    g_direct_object_write = 0;
    g_direct_force_cpu_frames = 0;
    g_render_ns = 0;
    g_obj_ns = 0;
    g_engine_ns[0] = g_engine_ns[1] = 0;
    std::memset(g_text_lines, 0, sizeof(g_text_lines));
    g_no_effect_lines[0] = g_no_effect_lines[1] = 0;
    g_render_scanlines = 0;
    g_direct_frames = 0;
    g_direct_overlay_ns = 0;
    std::fill_n(g_direct_class_frames,
                NDS_GPU2D_DIRECT_CLASS_COUNT, 0u);
    std::fill_n(g_direct_class_engine_a_ns,
                NDS_GPU2D_DIRECT_CLASS_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mask_frames,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mask_engine_a_ns,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mode_frames,
                NDS_GPU2D_DIRECT_BG_MODE_COUNT, 0u);
    std::fill_n(g_direct_extra_effect_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT, 0u);
    std::fill_n(g_direct_extra_master_bright_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT, 0u);
    g_direct_class_transitions = 0;
    g_threaded_lines = 0;
    g_inline_lines = 0;
    g_fence_wait_ns = 0;
    g_fence_helped_lines = 0;
    g_staged_captures = 0;
    g_staged_bank_mask = 0;
    g_capture_apply_index = 0;
    band_pool_reset_stats();
    std::fill_n(g_fence_drains, NDS_GPU2D_FENCE_CAUSE_COUNT, 0u);
    std::fill_n(g_fenced_lines, NDS_GPU2D_FENCE_CAUSE_COUNT, 0u);
    g_direct_frame_class = NDS_GPU2D_DIRECT_DISABLED;
    g_direct_previous_class = NDS_GPU2D_DIRECT_CLASS_COUNT;
    g_direct_extra_bg_mask = 0;
    for (auto& buffers : g_fb)
        for (auto& frame : buffers)
            frame.fill(0xFFFFFFFFu);
    for (auto& frame : g_wide_3d_frame) frame.fill(0u);
    for (auto& frame : g_wide_3d_attr_frame) frame.fill(0u);
    g_wide_3d_width.fill(0u);
    g_sonic_stage_origin = {};
    g_sonic_previous_stage_origin = {};
    for (auto& frame : g_sonic_stage_terrain) {
        frame.origin = {};
        for (auto& layer : frame.layers) {
            layer.matches_vram = false;
            layer.streamer_map = false;
        }
    }
    for (auto& frame : g_direct_object_frame) frame.fill(0u);
}
void nds_gpu2d_stop(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    for (auto& buffers : g_fb)
        for (auto& frame : buffers)
            frame.fill(0u);
}
uint32_t nds_gpu2d_read(uint32_t addr,uint32_t width){const int e=(addr&0x1000u)?1:0;return reg_read(g_unit[e],addr&0xFFFu,width);}
void nds_gpu2d_write(uint32_t addr,uint32_t value,uint32_t width){
    const int e=(addr&0x1000u)?1:0;Unit&u=g_unit[e];const uint32_t off=addr&0xFFFu;
    if(width==4){if(off==0){u.dispcnt=value;if(e)u.dispcnt&=0xC0B1FFF7u;return;}if(off==0x64){u.capture=value&0xEF3F1F1Fu;return;}reg_write16(u,e,off,value);reg_write16(u,e,off+2,value>>16);return;}
    if(width==2){reg_write16(u,e,off,value);return;}
    reg_write8(u, e, off, static_cast<uint8_t>(value));
}
std::atomic<uint32_t> nds_gpu2d_jobs_outstanding{0};
std::atomic<uint32_t> nds_gpu2d_staged_captures{0};

const char* nds_gpu2d_fence_cause_name(uint32_t index) {
    static const char* const kNames[NDS_GPU2D_FENCE_CAUSE_COUNT] = {
        "vram", "vramcnt", "palette", "oam", "frame", "present", "slots",
        "capture"};
    return index < NDS_GPU2D_FENCE_CAUSE_COUNT ? kNames[index] : "?";
}

void nds_gpu2d_set_draw_skip(bool skip) { g_draw_skip_requested = skip; }
// A pending display capture feeds guest VRAM and can never be skipped.
bool nds_gpu2d_draw_required() {
    return (g_unit[0].capture & 0x80000000u) != 0u || g_unit[0].capture_latch;
}

void nds_gpu2d_drain(uint32_t cause) { drain_pool(cause); }

void nds_gpu2d_set_wait_pump(void (*pump)(void*), void* context) {
    g_gpu2d_wait_pump = pump;
    g_gpu2d_wait_context = context;
}

void nds_gpu2d_set_threaded(bool enabled, unsigned workers) {
    if (g_threaded_requested == enabled &&
        g_worker_count == (workers ? workers : 1u))
        return;
    stop_pool();
    g_threaded_requested = enabled;
    g_worker_count = workers ? workers : 1u;
    start_pool();
}

bool nds_gpu2d_threaded() { return g_pool != nullptr; }

void nds_gpu2d_shutdown_workers() {
    stop_pool();
    stop_band_pool();
}

void nds_gpu2d_set_adaptive_workers(unsigned helpers) {
    if (g_band_helper_count == helpers) return;
    stop_band_pool();
    g_band_helper_count = helpers;
    start_band_pool();
}

unsigned nds_gpu2d_adaptive_workers() { return g_band_helper_count; }

bool gpu2d_savestate_export(NdsGpu2dSaveState* out) {
    if (!out) return false;
    // This is called only at the scheduler's between-round transaction point.
    // Finish every line and apply every capture write so no worker-owned job
    // or pointer has to cross the state boundary.
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    out->unit[0] = export_unit(g_unit[0]);
    out->unit[1] = export_unit(g_unit[1]);
    out->framebuffers.clear();
    out->framebuffers.reserve(4u * 256u * 192u);
    for (const auto& buffers : g_fb)
        for (const auto& frame : buffers)
            out->framebuffers.insert(out->framebuffers.end(),
                                     frame.begin(), frame.end());
    out->front = static_cast<uint8_t>(g_front);
    out->frame_capture_active = g_frame_capture_active ? 1u : 0u;
    out->present_capture_active = g_present_capture_active ? 1u : 0u;
    return true;
}

bool gpu2d_savestate_validate(const NdsGpu2dSaveState& in,
                              std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (in.framebuffers.size() != 4u * 256u * 192u)
        return fail("savestate GPU2D framebuffer size mismatch");
    if (in.front > 1u || in.frame_capture_active > 1u ||
        in.present_capture_active > 1u)
        return fail("savestate GPU2D frame state is invalid");
    for (const NdsGpu2dUnitSaveState& unit : in.unit) {
        if (unit.capture_latch > 1u || unit.bg_mosaic_x > 15u ||
            unit.bg_mosaic_y > 15u || unit.obj_mosaic_x > 15u ||
            unit.obj_mosaic_y > 15u || unit.eva > 16u ||
            unit.evb > 16u || unit.evy > 16u)
            return fail("savestate GPU2D register state is invalid");
    }
    return true;
}

bool gpu2d_savestate_import(const NdsGpu2dSaveState& in,
                            std::string* error) {
    if (!gpu2d_savestate_validate(in, error)) return false;
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    g_unit[0] = import_unit(in.unit[0]);
    g_unit[1] = import_unit(in.unit[1]);
    size_t pos = 0;
    for (auto& buffers : g_fb) {
        for (auto& frame : buffers) {
            std::copy_n(in.framebuffers.begin() +
                            static_cast<std::ptrdiff_t>(pos),
                        frame.size(), frame.begin());
            pos += frame.size();
        }
    }
    g_front = in.front;
    for (auto& rows : g_menu_foreground_rows) rows.fill(false);
    for (auto& frame : g_sonic_world_map_hud) frame.rows.fill(false);
    for (auto& layers : g_pc_layers) layers.scanlines.fill(0);
    for (auto& layers : g_pc_wide_layers) layers.scanlines.fill(0);
    for (auto& frame : g_sonic_published_panorama) frame = {};
    for(auto& fx:g_bossSuperFxScanout)fx={};
    for(auto& frame : g_normal_life_plan) for(auto& plan:frame) plan={};
    g_main_displayed_3d[0] = g_main_displayed_3d[1] = false;
    g_present_main_route={};
    g_sonic_camera_gap[0].height = g_sonic_camera_gap[1].height = 0;
    g_sonic_camera_gap_frames = 0;
    g_frame_capture_active = in.frame_capture_active != 0u;
    g_present_capture_active = in.present_capture_active != 0u;

    // These are presentation/worker products, not DS state. Recreate them
    // from the restored registers, VRAM, and 3D frame on subsequent hooks.
    g_latch_job = {};
    g_staged_bank_mask = 0;
    g_capture_apply_index = g_pool
        ? g_pool->head.load(std::memory_order_acquire) : 0u;
    nds_gpu2d_jobs_outstanding.store(0u, std::memory_order_relaxed);
    nds_gpu2d_staged_captures.store(0u, std::memory_order_relaxed);
    g_direct_frame_active = false;
    g_direct_present_frame_active = false;
    g_direct_current_frame = {};
    g_direct_present_frame = {};
    g_direct_object_write = 0;
    g_direct_force_cpu_frames = std::max(g_direct_force_cpu_frames, 1u);
    g_hd_frame_valid = false;
    g_hd_frame = {};
    for (auto& frame : g_adaptive_frame) frame.fill(0u);
    for (auto& frame : g_wide_3d_frame) frame.fill(0u);
    for (auto& frame : g_wide_3d_attr_frame) frame.fill(0u);
    g_wide_3d_width.fill(0u);
    g_sonic_stage_origin = {};
    g_sonic_previous_stage_origin = {};
    for (auto& frame : g_sonic_stage_terrain) {
        frame.origin = {};
        for (auto& layer : frame.layers) {
            layer.matches_vram = false;
            layer.streamer_map = false;
        }
    }
    for (auto& frame : g_direct_object_frame) frame.fill(0u);
    return true;
}

void nds_gpu2d_render_scanline(int line) {
    if (line < 0 || line >= 192) return;
    // MAIN-THREAD cost of one 2D scanline: the raster itself in inline mode,
    // or the job submit plus any pool fence wait in threaded mode. EXACT: 192
    // calls a frame, and in threaded mode a fence drain is a heavy tail.
    //
    // This is deliberately NOT the same number as gpu2d_render_ns, which is
    // measured inside render_line_job and in threaded mode accumulates on
    // WORKER threads -- so it is not emu wall time at all. That mismatch is
    // why gpu2d could read as ~1 ms/frame while contributing far less to the
    // emu budget. Placed past the range guard so the out-of-range call, which
    // nds_gpu2d_render_frame makes for non-visible lines, pays nothing.
    NdsEmuScope emu_region(NDS_EMU_RASTER2D);
    submit_line(line);
}
void nds_gpu2d_render_frame(){
    for (int line = 0; line < 192; ++line)
        nds_gpu2d_render_scanline(line);
}
void prepare_direct_frame() {
    g_direct_current_frame = {};
    if (!g_direct_frame_active) return;
    Unit& u = g_unit[0];
    const uint8_t* const palette = nds_vram_renderer_palette(0);
    const uint8_t* const oam = nds_vram_renderer_oam(0);
    const NdsVramRendererView* const vram = nds_vram_renderer_view(0);
    const int output_width = nds_gpu3d_output_width();
    if (!palette || !oam || !vram || output_width <= 256 ||
        output_width > kMaxAdaptiveWidth) {
        g_direct_frame_active = false;
        return;
    }

    const auto start = profiling() ? std::chrono::steady_clock::now()
                                   : std::chrono::steady_clock::time_point{};
    g_direct_object_write ^= 1u;
    AdaptiveFrame& object_frame =
        g_direct_object_frame[g_direct_object_write];
    std::array<Pixel, kMaxAdaptiveWidth> obj{};
    const auto normal_lives=snapshot_normal_lives(u,0,oam,vram);
    for (int y = 0; y < 192; ++y) {
        render_obj_line(u, 0, y, obj.data(), output_width,
                        oam, palette, *vram,nullptr,false,-1,0,256,128,nullptr,false,nullptr,0,false,false,0,&normal_lives);
        uint32_t* const dst = object_frame.data() +
            static_cast<size_t>(y) * output_width;
        for (int x = 0; x < output_width; ++x) {
            const Pixel& pixel = obj[x];
            if (!pixel.valid) {
                dst[x] = 0u;
                continue;
            }
            const uint32_t r = pixel.color & 0x3Fu;
            const uint32_t g = (pixel.color >> 8) & 0x3Fu;
            const uint32_t b = ((pixel.color >> 16) & 0x3Fu) |
                (static_cast<uint32_t>(pixel.priority & 3u) << 6);
            const uint32_t alpha_code =
                pixel.alpha == 0u ? 17u :
                pixel.alpha == 0xFFu ? 0xFFu :
                std::min<uint32_t>(16u, pixel.alpha);
            dst[x] = r | (g << 8) | (b << 16) |
                     (alpha_code << 24);
        }
    }

    g_direct_current_frame.object_pixels = object_frame.data();
    g_direct_current_frame.width = static_cast<uint16_t>(output_width);
    g_direct_current_frame.backdrop_color = rgb6(view16(palette, 0));
    g_direct_current_frame.bldcnt = u.bldcnt;
    g_direct_current_frame.master_bright = u.master_bright;
    g_direct_current_frame.eva = u.eva;
    g_direct_current_frame.evb = u.evb;
    g_direct_current_frame.evy = u.evy;
    g_direct_current_frame.priority_3d =
        static_cast<uint8_t>(u.bgcnt[0] & 3u);
    g_direct_current_frame.render_xpos = nds_gpu3d_render_xpos();
    if (profiling()) {
        g_direct_overlay_ns += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count());
    }
}

void nds_gpu2d_set_normal_two_digit_lives(bool enabled) {
    // Called on scheduler thread (same as other GPU2D setting setters).
    g_normal_two_digit_lives=enabled;
}
void nds_gpu2d_start_frame(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    // The frontend presents g_front after this boundary, while rasterization
    // has already advanced to the next back buffer. Preserve the completed
    // frame's host-only presentation decision and descriptor before updating
    // the current frame. Without this one-frame latch, capture/logo
    // transitions alternate between an unrendered CPU buffer and the wrong
    // direct surface.
    g_direct_present_frame_active = g_direct_frame_active;
    g_direct_present_frame = g_direct_current_frame;
    g_present_capture_active = g_frame_capture_active;
    const bool force_cpu = g_direct_force_cpu_frames != 0u;
    if (force_cpu) --g_direct_force_cpu_frames;
    g_direct_frame_class =
        force_cpu ? NDS_GPU2D_DIRECT_FORCE_CPU : direct_scene_class();
    g_direct_extra_bg_mask = static_cast<uint8_t>(
        (g_unit[0].dispcnt >> 9u) & 7u);
    g_direct_frame_active =
        g_direct_frame_class == NDS_GPU2D_DIRECT_SUPPORTED;
    g_frame_capture_active =
        (g_unit[0].capture & 0x80000000u) != 0u ||
        g_unit[0].capture_latch;
    prepare_direct_frame();
    if (g_direct_frame_active) ++g_direct_frames;
    if (profiling()) {
        ++g_direct_class_frames[g_direct_frame_class];
        if (g_direct_previous_class != NDS_GPU2D_DIRECT_CLASS_COUNT &&
            g_direct_previous_class != g_direct_frame_class)
            ++g_direct_class_transitions;
        g_direct_previous_class = g_direct_frame_class;
        if (g_direct_frame_class == NDS_GPU2D_DIRECT_EXTRA_BG) {
            ++g_direct_extra_bg_mask_frames[g_direct_extra_bg_mask];
            ++g_direct_extra_bg_mode_frames[g_unit[0].dispcnt & 7u];
            ++g_direct_extra_effect_frames[
                (g_unit[0].bldcnt >> 6u) & 3u];
            ++g_direct_extra_master_bright_frames[
                (g_unit[0].master_bright >> 14u) & 3u];
        }
    }
    for (auto& u : g_unit) {
        for (int affine = 0; affine < 2; ++affine) {
            u.refx_internal[affine] = u.refx[affine];
            u.refy_internal[affine] = u.refy[affine];
        }
    }
}
void nds_gpu2d_finish_frame(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    g_front ^= 1;
    // io.cpp calls start_frame before finish_frame at the wrap. Clear the
    // newly reusable back buffer only AFTER publishing the completed one.
    g_present_main_route.published(g_front);
    g_sonic_camera_gap[g_front ^ 1].height = 0;
    g_pc_layers[g_front ^ 1].scanlines.fill(0);
    g_pc_wide_layers[g_front ^ 1].scanlines.fill(0);
    g_menu_foreground_rows[g_front ^ 1].fill(false);
    g_sonic_world_map_hud[g_front ^ 1].rows.fill(false);
    g_main_displayed_3d[g_front ^ 1] = false;
}

bool nds_gpu2d_pc_raster_needed() {
    // The widescreen emerald results show Engine B's wheel. Engine A
    // still renders at native resolution for the DS scanout and capture.
    if (g_sonic_panorama.mode == NdsSonicPanorama::SpecialEmeralds) return false;
    const uint32_t dispcnt = g_unit[0].dispcnt;
    // Use HD if either the finished scanouts or live registers expect BG0 3D.
    // Display capture still needs a native raster when it feeds sprite VRAM.
    const bool configured_3d = (dispcnt & 0x00030188u) == 0x00010108u;
    return configured_3d || g_main_displayed_3d[g_front ^ 1];
}

bool nds_gpu2d_pc_raster_frame(int lcd, NdsGpu2dPcRasterFrame* out, int width) {
    const auto& layers = width == 256 ? g_pc_layers[g_front] : g_pc_wide_layers[g_front];
    if (layers.width != width) return false;
    for (size_t y = 0; y < 192; ++y) {
        if ((layers.scanlines[4 * y + 2] & 3u) != static_cast<uint32_t>(lcd + 1))
            continue;
        *out = {layers.top.data(), layers.below.data(), layers.scanlines.data(),
                layers.width, layers.left, layers.raster_width};
        return true;
    }
    return false;
}

void nds_gpu2d_vblank(){
    drain_pool(NDS_GPU2D_FENCE_FRAME);
    // melonDS Unit::VBlank: the capture enable bit auto-clears at line 192
    // only if it latched at line 0 this frame.
    for (auto& u : g_unit) {
        if (u.capture_latch) {
            u.capture &= ~0x80000000u;
            u.capture_latch = false;
        }
    }
}
int nds_gpu2d_presented_main_screen(){
    return g_present_main_route.screen(g_front);
}
const uint32_t* nds_gpu2d_sonic_camera_gap(int* height) {
    const auto& gap = g_sonic_camera_gap[g_front];
    *height = gap.height;
    return gap.height ? gap.pixels.data() : nullptr;
}
void nds_gpu2d_set_menu_foreground(uint8_t layers) {
    g_menu_foreground_layers = layers;
}

const uint32_t* nds_gpu2d_menu_foreground() {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    const auto& rows = g_menu_foreground_rows[g_front];
    return std::all_of(rows.begin(), rows.end(), [](bool row) { return row; })
        ? g_menu_foreground[g_front].data() : nullptr;
}

const uint32_t* nds_gpu2d_framebuffer(int screen){
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    return g_fb[g_front][screen & 1].data();
}
void nds_gpu2d_set_adaptive_skybox_fill(bool enabled) {
    g_adaptive_skybox_fill = enabled;
}

void nds_gpu2d_set_direct_present(bool enabled) {
    g_direct_present_enabled = enabled;
    if (!enabled) {
        g_direct_frame_active = false;
        g_direct_present_frame_active = false;
        g_direct_current_frame = {};
        g_direct_present_frame = {};
    }
}

bool nds_gpu2d_direct_frame_active() {
    return g_direct_frame_active;
}

bool nds_gpu2d_direct_present_frame_active() {
    return g_direct_present_frame_active;
}

bool nds_gpu2d_requires_3d_readback() {
    // Capture is tested LIVE, the same way direct_scene_class() does, not via
    // the frame latch: g_frame_capture_active is sampled at line 0 cycle 0,
    // but Unit::capture_latch is only set by latch_line() at y == 0 from the
    // HBlank sweep (~cycle 1584). A guest write to DISPCAPCNT bit31 inside
    // that window leaves the latch set with the frame flag clear, and skipping
    // the readback there would let apply_staged_capture write the PREVIOUS
    // frame's 3D pixels into guest VRAM - a guest-visible divergence. The
    // latched flag is OR'd in as well so a capture that has already been
    // consumed for this frame still forces the synchronous path.
    const Unit& unit = g_unit[0];
    if ((unit.capture & 0x80000000u) != 0u || unit.capture_latch ||
        g_frame_capture_active)
        return true;
    return !g_direct_frame_active &&
           !nds_gpu3d_display_readback_latency();
}

void nds_gpu2d_force_cpu_frames(uint32_t frames) {
    g_direct_force_cpu_frames =
        std::max(g_direct_force_cpu_frames, frames);
}

bool nds_gpu2d_direct_frame(NdsGpu2dDirectFrame* out) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    if (!out || !g_direct_present_frame_active ||
        !g_direct_present_frame.object_pixels) return false;
    *out = g_direct_present_frame;
    return true;
}

void nds_gpu2d_set_adaptive_hud_anchor(bool enabled,
                                       uint16_t center_width) {
    g_adaptive_hud_anchor = enabled;
    g_adaptive_hud_center_width =
        std::clamp<int>(center_width, 8, 256);
}

void nds_gpu2d_set_adaptive_center_native(bool enabled) {
    g_adaptive_center_native = enabled;
}

void nds_gpu2d_set_adaptive_center_max_polygons(uint32_t max_polygons) {
    g_adaptive_center_max_polygons = max_polygons;
}

namespace {
// ---- Adaptive compositor: per-line work ---------------------------------
// The widened presentation composite is a pure per-line function of a latched
// register snapshot plus the memory views, exactly like the scanline
// renderer -- every write it makes (the destination row, and the HD layer
// surfaces at (y * width + x) * 2) is indexed by y, so the lines are disjoint
// and any execution order produces the identical frame. That is what lets the
// band pool below run them on worker threads bit-exactly.
struct AdaptiveScratch {
    std::array<Pixel, kMaxAdaptiveWidth> obj{};
    std::array<uint8_t, kMaxAdaptiveWidth> obj_window{};
    std::array<int16_t, kMaxAdaptiveWidth> sky_left{};
    std::array<int16_t, kMaxAdaptiveWidth> sky_indices{};
    std::array<int16_t, kMaxAdaptiveWidth> sky_rank{};
    std::array<int16_t, kMaxAdaptiveWidth> black_run{};
    std::array<uint32_t, kMaxAdaptiveWidth> repaired_3d{};
    std::array<BgLine, 3> hud_bg_lines{};
};

// Loop-invariant state for one adaptive frame. Snapshotted on the calling
// thread before any worker starts, and read-only for the duration.
struct AdaptiveCtx {
    const Unit* u = nullptr;
    const uint8_t* palette = nullptr;
    const uint8_t* oam = nullptr;
    const NdsVramRendererView* vram = nullptr;
    uint32_t* dst = nullptr;
    int output_width = 0;
    int extra = 0;
    Pixel backdrop{};
    uint8_t prio3d = 0;
    uint32_t mbmode = 0;
    uint32_t mb = 0;
    NdsGpu2dWindowState window_state{};
    int hud_bgs[3]{};
    size_t hud_bg_count = 0;
    bool snapshot_matches = false;
    bool wide_affine = false;
    bool guest_wide = false;
    bool emit_hd = false;
    NormalLifePlan normal_lives{};
    uint32_t front = 0;
};

void composite_adaptive_line(const AdaptiveCtx& c, int y,
                             AdaptiveScratch& sc) {
    const Unit& u = *c.u;
    const uint8_t* const palette = c.palette;
    const uint8_t* const oam = c.oam;
    const NdsVramRendererView* const vram = c.vram;
    const int output_width = c.output_width;
    const int extra = c.extra;
    const Pixel& backdrop = c.backdrop;
    const uint8_t prio3d = c.prio3d;
    const uint32_t mbmode = c.mbmode;
    const uint32_t mb = c.mb;
    const NdsGpu2dWindowState& window_state = c.window_state;
    const int* const hud_bgs = c.hud_bgs;
    const size_t hud_bg_count = c.hud_bg_count;
    const bool snapshot_matches = c.snapshot_matches;
    const bool emit_hd = c.emit_hd;
    // Named to match the single-threaded body they replace: the scratch is
    // per-renderer, everything else is shared and read-only.
    auto& obj = sc.obj;
    auto& obj_window = sc.obj_window;
    auto& sky_left = sc.sky_left;
    auto& sky_indices = sc.sky_indices;
    auto& sky_rank = sc.sky_rank;
    auto& black_run = sc.black_run;
    auto& repaired_3d = sc.repaired_3d;
    auto& hud_bg_lines = sc.hud_bg_lines;
    (void)extra;
    render_obj_line(u, 0, y, obj.data(), output_width,
                    oam, palette, *vram, obj_window.data(), c.guest_wide,-1,0,256,128,nullptr,false,nullptr,0,false,false,0,&c.normal_lives);
    std::array<bool, 3> extended{};
    for (size_t i = 0; i < hud_bg_count; ++i) {
        const int bg = hud_bgs[i];
        const auto kind = bg_kind(u, bg);
        extended[i] = c.wide_affine && (kind == BgKind::Affine || kind == BgKind::Extended);
        if (extended[i] && !c.guest_wide && kind == BgKind::Affine)
            decode_affine_line(u, 0, bg, y, palette, *vram, hud_bg_lines[i], -extra, output_width);
        else if (extended[i] && !c.guest_wide)
            decode_extended_line(u, 0, bg, y, palette, *vram, hud_bg_lines[i], -extra, output_width);
        else
            decode_bg_line(u, 0, bg, y, palette, *vram, hud_bg_lines[i]);
    }
    const uint32_t* const line3d = snapshot_matches
        ? g_wide_3d_frame[c.front].data() +
              static_cast<size_t>(y) * output_width
        : nds_gpu3d_wide_line(y);
    const uint32_t* const attr3d =
        !g_adaptive_skybox_fill ? nullptr
        : snapshot_matches
            ? g_wide_3d_attr_frame[c.front].data() +
                  static_cast<size_t>(y) * output_width
            : nds_gpu3d_wide_attr_line(y);
    const uint32_t* composited_3d = line3d;
    if (attr3d) {
        int last_sky = -1;
        int sky_count = 0;
        int previous = -1;
        std::fill_n(sky_rank.data(), output_width,
                    static_cast<int16_t>(-1));
        for (int x = 0; x < output_width; ++x) {
            const uint32_t rgb = line3d[x] & 0x003F3F3Fu;
            const bool sky =
                ((line3d[x] >> 24) & 0x1Fu) != 0u &&
                rgb != 0u &&
                (attr3d[x] & 0x3F000000u) == 0x02000000u;
            if (sky) {
                last_sky = x;
                previous = x;
                sky_indices[sky_count] = static_cast<int16_t>(x);
                sky_rank[x] = static_cast<int16_t>(sky_count);
                ++sky_count;
            }
            sky_left[x] = static_cast<int16_t>(previous);
        }
        if (sky_count > 1) {
            std::copy_n(line3d, output_width, repaired_3d.data());
            for (int start = 0; start < output_width;) {
                if ((line3d[start] & 0x003F3F3Fu) != 0u) {
                    black_run[start++] = 0;
                    continue;
                }
                int end = start + 1;
                while (end < output_width &&
                       (line3d[end] & 0x003F3F3Fu) == 0u)
                    ++end;
                const int16_t length =
                    static_cast<int16_t>(end - start);
                std::fill(black_run.begin() + start,
                          black_run.begin() + end, length);
                start = end;
            }
            for (int x = 0; x < output_width; ++x) {
                const uint32_t alpha =
                    (line3d[x] >> 24) & 0x1Fu;
                const uint32_t rgb =
                    line3d[x] & 0x003F3F3Fu;
                const bool skybox_black =
                    alpha != 0u && rgb == 0u &&
                    black_run[x] >= 8;
                if (alpha != 0u && !skybox_black) continue;
                int left = sky_left[x];
                if (left < 0) left = last_sky - output_width;
                const int left_index =
                    (left + output_width) % output_width;
                int rank = sky_rank[left_index];
                if (rank < 0) rank = sky_count - 1;
                rank = (rank + (x - left)) % sky_count;
                repaired_3d[x] =
                    line3d[sky_indices[rank]];
            }
            composited_3d = repaired_3d.data();
        }
    }
    uint32_t* const dst =
        c.dst + y * output_width;
    auto ahead = [](const Pixel& a, const Pixel& b) {
        return a.priority < b.priority ||
               (a.priority == b.priority && a.order < b.order);
    };
    const int hud_center_left =
        (256 - g_adaptive_hud_center_width) / 2;
    const int hud_center_right =
        hud_center_left + g_adaptive_hud_center_width;
    for (int x = 0; x < output_width; ++x) {
        Pixel top = backdrop;
        Pixel below = backdrop;
        auto push = [&](const Pixel& pixel) {
            if (ahead(pixel, top)) {
                below = top;
                top = pixel;
            } else if (ahead(pixel, below)) {
                below = pixel;
            }
        };
        // Resolve the stack WITHOUT the 3D layer first. Because
        // (priority, order) is a total order, pushing 3D afterwards
        // reproduces exactly the pair a single interleaved pass would,
        // so the CPU result below is unchanged by this reordering.
        int hud_x = -1;
        if (g_adaptive_hud_anchor) {
            if (x < hud_center_left) {
                hud_x = x;
            } else if (x >= extra + hud_center_left &&
                       x < extra + hud_center_right) {
                hud_x = x - extra;
            } else if (x >= output_width -
                                (256 - hud_center_right)) {
                hud_x = x - (output_width - 256);
            }
        } else if (x >= extra && x < extra + 256) {
            hud_x = x - extra;
        }
        // Rectangular windows use the same native coordinate as the HUD
        // source. In the 3D-only widened margins there is no native 2D
        // source; the nearest native edge column supplies the rectangular
        // window status there (see nds_gpu2d_adaptive_window_x), and the
        // OBJ-window coverage is rasterized at the adaptive width.
        const uint8_t window_x =
            nds_gpu2d_adaptive_window_x(x, extra, hud_x);
        const uint8_t window_mask = nds_gpu2d_window_mask(
            window_state, window_x, static_cast<uint8_t>(y),
            obj_window[x] != 0u);
        for (size_t i = 0; i < hud_bg_count; ++i) {
            const int column = extended[i] ? (c.guest_wide ? x * 256 / output_width : x) : hud_x;
            if (column < 0 || !(window_mask & (1u << hud_bgs[i]))) continue;
            const BgLine& line = hud_bg_lines[i];
            const uint16_t color = line.color[column];
            if (color & 0x8000u)
                push(Pixel{rgb6(static_cast<uint16_t>(color & 0x7fffu)),
                           line.target, 0, line.prio, line.order, true});
        }
        if (obj[x].valid && (window_mask & 0x10u)) push(obj[x]);
        if (emit_hd) {
            const size_t o = (static_cast<size_t>(y) * output_width + x)
                             * 2u;
            const bool effects_enabled = (window_mask & 0x20u) != 0u;
            g_hd_top_pixels[o] = top.color;
            g_hd_top_pixels[o + 1] = hd_meta(top, effects_enabled);
            g_hd_below_pixels[o] = below.color;
            g_hd_below_pixels[o + 1] = hd_meta(below, effects_enabled);
        }
        const uint32_t c3 = composited_3d[x];
        const uint8_t a3 =
            static_cast<uint8_t>((c3 >> 24) & 0x1Fu);
        if (a3 && (window_mask & 0x01u)) {
            push(Pixel{c3 & 0x003F3F3Fu, 0x01u, 0,
                       prio3d, 1, true, a3});
        }
        uint32_t color = compose(u, top, below,
                                 (window_mask & 0x20u) != 0u);
        if (mbmode == 1u)
            color = brighten(color, mb, 0u);
        else if (mbmode == 2u)
            color = darken(color, mb, 15u);
        dst[x] = to_rgb32(color);
    }
}


// ---- Adaptive compositor band pool --------------------------------------
// A second, smaller pool than the scanline one, and deliberately so: the two
// never run at the same time (the compositor runs at present, after the frame
// drain has emptied the scanline ring), and merging them would mean teaching
// the LineJob ring a second job type whose capture-ordering rules do not
// apply. Idle threads sleep on a condition variable, so the cost of keeping
// them separate is threads, not cycles, and the host has 8+ of them.
//
// Bit-exactness: the workers only ever call composite_adaptive_line(), whose
// writes are indexed by y. The calling thread participates and does not
// return until every line is done, so the presented frame is the same frame,
// with no added latency and no extra buffering.
struct BandPool {
    std::vector<std::thread> threads;
    std::vector<std::unique_ptr<AdaptiveScratch>> scratch;
    std::mutex m;
    std::condition_variable work_cv;
    std::condition_variable done_cv;
    std::atomic<bool> stop{false};
    // Bumped under `m` once per frame; workers wake on the change.
    std::atomic<uint64_t> generation{0};
    std::atomic<const AdaptiveCtx*> ctx{nullptr};
    std::atomic<int> y_end{0};
    std::atomic<int> next_y{0};
    std::atomic<int> completed{0};
};

std::unique_ptr<BandPool> g_band_pool;
uint64_t g_band_frames = 0;
uint64_t g_band_serial_frames = 0;
std::atomic<uint64_t> g_band_helper_lines{0};
AdaptiveScratch g_adaptive_scratch{};

void band_worker_main(BandPool* pool, AdaptiveScratch* sc) {
    // Same registration as the scanline workers: compositor time that moves
    // here has to be visible under the "render" role, or the emu-thread share
    // falling would look like the work vanishing.
    NdsHostProfThreadScope hostprof_scope(NDS_HOSTPROF_ROLE_RENDER);
    uint64_t seen = pool->generation.load(std::memory_order_acquire);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(pool->m);
            // Bounded wait: a missed notification can then only cost latency
            // on one frame, never a wedge.
            pool->work_cv.wait_for(
                lock, std::chrono::milliseconds(2), [&] {
                    return pool->stop.load(std::memory_order_acquire) ||
                           pool->generation.load(
                               std::memory_order_acquire) != seen;
                });
            if (pool->stop.load(std::memory_order_acquire)) return;
            const uint64_t generation =
                pool->generation.load(std::memory_order_acquire);
            if (generation == seen) continue;
            seen = generation;
        }
        const AdaptiveCtx* const ctx =
            pool->ctx.load(std::memory_order_acquire);
        const int y_end = pool->y_end.load(std::memory_order_acquire);
        if (!ctx) continue;
        bool did_any = false;
        for (;;) {
            const int y = pool->next_y.fetch_add(1, std::memory_order_acq_rel);
            if (y >= y_end) break;
            composite_adaptive_line(*ctx, y, *sc);
            pool->completed.fetch_add(1, std::memory_order_acq_rel);
            did_any = true;
            g_band_helper_lines.fetch_add(1, std::memory_order_relaxed);
        }
        if (did_any) {
            { std::lock_guard<std::mutex> lock(pool->m); }
            pool->done_cv.notify_all();
        }
    }
}

void stop_band_pool() {
    if (!g_band_pool) return;
    BandPool* const pool = g_band_pool.get();
    {
        std::lock_guard<std::mutex> lock(pool->m);
        pool->stop.store(true, std::memory_order_release);
    }
    pool->work_cv.notify_all();
    for (auto& t : pool->threads)
        if (t.joinable()) t.join();
    g_band_pool.reset();
}

void start_band_pool() {
    if (g_band_pool || !g_band_helper_count) return;
    g_band_pool = std::make_unique<BandPool>();
    BandPool* const pool = g_band_pool.get();
    pool->scratch.reserve(g_band_helper_count);
    pool->threads.reserve(g_band_helper_count);
    for (unsigned i = 0; i < g_band_helper_count; ++i)
        pool->scratch.push_back(std::make_unique<AdaptiveScratch>());
    for (unsigned i = 0; i < g_band_helper_count; ++i)
        pool->threads.emplace_back(band_worker_main, pool,
                                   pool->scratch[i].get());
}

void band_pool_stats(uint64_t* frames, uint64_t* serial_frames,
                     uint64_t* helper_lines) {
    if (frames) *frames = g_band_frames;
    if (serial_frames) *serial_frames = g_band_serial_frames;
    if (helper_lines)
        *helper_lines = g_band_helper_lines.load(std::memory_order_relaxed);
}

void band_pool_reset_stats() {
    g_band_frames = 0;
    g_band_serial_frames = 0;
    g_band_helper_lines.store(0, std::memory_order_relaxed);
}

// Joins the band threads at process exit, before the pool they point into is
// destroyed.
struct BandPoolShutdownGuard {
    ~BandPoolShutdownGuard() { stop_band_pool(); }
};
BandPoolShutdownGuard g_band_pool_shutdown_guard{};

void composite_adaptive_frame(const AdaptiveCtx& ctx) {
    BandPool* const pool = g_band_pool.get();
    // Without a wide-3D snapshot for this width the line source is
    // nds_gpu3d_wide_line(), which reads GPU3D scratch that only the
    // scheduler thread may touch. Serial is then the only correct answer.
    if (!pool || !ctx.snapshot_matches) {
        ++g_band_serial_frames;
        for (int y = 0; y < 192; ++y)
            composite_adaptive_line(ctx, y, g_adaptive_scratch);
        return;
    }
    ++g_band_frames;
    pool->ctx.store(&ctx, std::memory_order_release);
    pool->y_end.store(192, std::memory_order_release);
    pool->next_y.store(0, std::memory_order_release);
    pool->completed.store(0, std::memory_order_release);
    {
        // Publish ctx/y_end and the generation bump together: a worker reads
        // both under this mutex, so it can never see a new generation with a
        // stale context.
        std::lock_guard<std::mutex> lock(pool->m);
        pool->generation.fetch_add(1, std::memory_order_acq_rel);
    }
    pool->work_cv.notify_all();
    for (;;) {
        const int y = pool->next_y.fetch_add(1, std::memory_order_acq_rel);
        if (y >= 192) break;
        composite_adaptive_line(ctx, y, g_adaptive_scratch);
        pool->completed.fetch_add(1, std::memory_order_acq_rel);
    }
    while (pool->completed.load(std::memory_order_acquire) < 192) {
        std::unique_lock<std::mutex> lock(pool->m);
        if (pool->completed.load(std::memory_order_acquire) >= 192) break;
        pool->done_cv.wait_for(lock, std::chrono::microseconds(200));
    }
    // Every line is done, so a worker that wakes late finds next_y
    // exhausted and never dereferences this; clearing it keeps a stale
    // pointer to a dead stack frame from being readable at all.
    pool->ctx.store(nullptr, std::memory_order_release);
}

}  // namespace

bool nds_gpu2d_sonic_special_track() {
    return g_sonic_panorama.mode == NdsSonicPanorama::SpecialTrack;
}

bool nds_gpu2d_sonic_boss_transition() {
    return g_sonic_panorama.mode == NdsSonicPanorama::BossTransition;
}

bool nds_gpu2d_sonic_extra_team_attack() {
    return g_sonic_panorama.mode == NdsSonicPanorama::ExtraTeamAttack;
}

int nds_gpu2d_sonic_extra_ring_margin() {
    return g_sonic_panorama.mode == NdsSonicPanorama::ExtraBattle && g_sonic_panorama.width > 256
        ? (g_sonic_panorama.width - 256) / 2 : 0;
}

int nds_gpu2d_sonic_world_map_margin() {
    return g_sonic_panorama.mode == NdsSonicPanorama::WorldMap
        ? (g_sonic_panorama.width - 256) / 2 : 0;
}

void nds_gpu2d_set_sonic_world_map_hud(bool enabled) {
    g_sonic_world_map_hud_enabled = enabled;
}


const uint32_t* android_map_portrait(int y,int& x) {
    const auto& map=g_sonic_world_maps[g_front];
    x=map.portraitX[y];
    return x ? map.portrait.data()+y*80 : nullptr;
}
const uint32_t* android_map_landscape(int& x,int& y,const uint32_t*& corner) {
    const auto& map=g_sonic_world_maps[g_front];
    if(!map.landscape_ready) return nullptr;
    corner=map.corner_ready?map.corner.data():nullptr;
    x=map.screen_x;
    y=map.screen_y;
    return map.landscape.data();
}
NdsSonicWorldMapHud nds_gpu2d_sonic_world_map_hud() {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    const auto& frame = g_sonic_world_map_hud[g_front];
    if (!std::all_of(frame.rows.begin(), frame.rows.end(), [](bool row) { return row; }))
        return {};
    return {frame.stats.data(), frame.guide.data()};
}

void nds_gpu2d_set_sonic_panorama(NdsSonicPanorama mode, unsigned lcd_mask, uint16_t width, uint16_t hud_inset) {
    g_sonic_panorama = {mode, lcd_mask, width, hud_inset};
    g_sonic_world_map = nullptr;
}

void nds_gpu2d_clear_sonic_stage_origin() {
    g_sonic_stage_origin = {};
    g_sonic_previous_stage_origin = {};
}

void nds_gpu2d_latch_sonic_stage_origin(int world_x, int world_y, int pixel_width, int pixel_height) {
    constexpr int tile_fixed = SonicStageTerrain::tile_pixels * 256;
    g_sonic_previous_stage_origin = g_sonic_stage_origin;
    g_sonic_stage_origin = {world_x >> 11, world_y >> 11, pixel_width, pixel_height, true,
                            world_x & (tile_fixed - 1), world_y & (tile_fixed - 1)};
}

void nds_gpu2d_set_sonic_world_map(uint32_t work) {
    g_sonic_world_maps[g_front ^ 1].landscape_ready=false;
    if (work < 0x02000000u || work > 0x023fffa8u) return;
    const auto read_word = [](uint32_t address) {
        std::array<uint8_t, 4> value{};
        bus_debug_copy(9, address, value.data(), value.size());
        return uint32_t{value[0]} | (uint32_t{value[1]} << 8) |
            (uint32_t{value[2]} << 16) | (uint32_t{value[3]} << 24);
    };
    const uint32_t tiles = read_word(work + 0x54u);
    const unsigned camera_x = read_word(work + 4u);
    if (camera_x > kSonicMapWidth * 8u ||
        read_word(work + 0x50u) != (kSonicMapHeight << 16 | kSonicMapWidth) ||
        tiles < 0x02000000u || tiles > 0x02400000u - kSonicMapWidth * kSonicMapHeight * 2u)
        return;
    auto& map = g_sonic_world_maps[g_front ^ 1];
    bus_debug_copy(9, tiles, map.tiles.data(), map.tiles.size());
    map.first_column = std::max(0, int(camera_x / 8u) - 1);
    capture_map_clouds(map,work,read_word);
    const auto previous_x = g_sonic_world_maps[g_front].submitted_x;
    map.submitted_x = g_sonic_world_map_hud_enabled ? int(camera_x) : -1;
    map.camera_x = map.submitted_x >= 0 && previous_x >= 0 &&
        std::abs(previous_x - map.submitted_x) < 16 ? previous_x : -1;
    g_sonic_world_map = &map;
}

const uint32_t* nds_gpu2d_sonic_panorama(int lcd, NdsSonicPanorama mode, uint16_t* width) {
    const auto& frame = g_sonic_published_panorama[g_front];
    if (frame.mode != mode || !(frame.lcd_mask & (1u << lcd))) return nullptr;
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    *width = frame.width;
    auto* output = g_sonic_panorama_pixels[g_front][lcd].data();
    if (mode == NdsSonicPanorama::Fixed && frame.width > 256 &&
        g_bitmap_rows[g_front][lcd] == 192) {
        // A complete LCDC bitmap has no off-screen tiles. Center-fill it
        // with equal X/Y scale and nearest-neighbour pixel-center sampling.
        const auto* input = g_fb[g_front][lcd].data();
        for (int y = 0; y < 192; ++y) {
            const int sy = ((2 * y + 1) * 256 + 192 * (frame.width - 256)) / (2 * frame.width);
            for (int x = 0; x < frame.width; ++x) {
                const int sx = ((2 * x + 1) * 256) / (2 * frame.width);
                output[y * frame.width + x] = input[sy * 256 + sx];
            }
        }
    }
    return output;
}

const uint32_t* nds_gpu2d_adaptive_framebuffer(int screen, uint16_t* width) {
    return nds_gpu2d_adaptive_framebuffer(screen, width, false);
}

const uint32_t* nds_gpu2d_adaptive_framebuffer(
        int screen, uint16_t* width, bool native_fallback) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    const uint32_t* native = nds_gpu2d_framebuffer(screen);
    const bool engine_a_on_top = (nds_powercontrol9() & 0x8000u) != 0;
    const int engine = engine_a_on_top ? screen : (screen ^ 1);
    // Cleared so every early return below (native width, unsupported scene)
    // leaves the presenter on the CPU composite rather than re-reading last
    // frame's surfaces. Guarded on engine A: this function is called once per
    // screen, and an unguarded reset here would let the engine-B call wipe
    // the flag the engine-A call just set, silently disabling HD entirely.
    if (engine == 0) g_hd_frame_valid = false;
    const int output_width = nds_gpu3d_output_width();
    if (output_width <= 256) {
        if (width) *width = 256;
        return native;
    }

    AdaptiveFrame& adaptive = g_adaptive_frame[screen & 1];
    if (width) *width = static_cast<uint16_t>(output_width);
    std::fill_n(adaptive.data(),
                static_cast<size_t>(output_width) * 192u,
                0xFF000000u);
    const int extra = (output_width - 256) / 2;
    // Native-width composite centred in the adaptive window. Every reason is
    // counted so a pillarboxed title can be diagnosed from the live counters
    // (frontend_stats / profile) instead of by guessing.
    auto center_native = [&](NdsGpu2dAdaptiveFallback reason) -> const uint32_t* {
        ++g_adaptive_fallback_frames[reason];
        if (native_fallback) {
            if (width) *width = 256;
            return native;
        }
        for (int y = 0; y < 192; ++y)
            std::copy_n(native + y * 256, 256,
                        adaptive.data() + y * output_width + extra);
        return adaptive.data();
    };
    if (engine != 0) return center_native(NDS_GPU2D_ADAPTIVE_ENGINE_B);
    if (g_adaptive_center_native)
        return center_native(NDS_GPU2D_ADAPTIVE_CENTER_NATIVE);
    if (g_adaptive_center_max_polygons != 0u &&
        nds_gpu3d_render_polygon_count() <= g_adaptive_center_max_polygons &&
        !nds_gpu3d_projection_has_perspective())
        return center_native(NDS_GPU2D_ADAPTIVE_LOW_POLYGON);

    Unit& u = g_unit[0];
    const uint8_t* const palette = nds_vram_renderer_palette(0);
    const uint8_t* const oam = nds_vram_renderer_oam(0);
    const NdsVramRendererView* const vram = nds_vram_renderer_view(0);
    const uint32_t mode = (u.dispcnt >> 16) & 3u;
    const bool bg0_3d = (u.dispcnt & 0x8u) != 0 &&
                        (u.dispcnt & 0x100u) != 0;
    // Known-safe adaptive scenes use main-engine 3D plus OBJ. Text BG planes
    // can either be title-anchored into left/center/right bands or kept as a
    // native-width centered overlay. Affine/bitmap backgrounds still retain a
    // centered native image; windowed text scenes use the same native stack
    // filtering as the regular compositor below.
    bool supported_hud_bgs = true;
    for (int bg = 1; bg < 4; ++bg) {
        if ((u.dispcnt & (0x100u << bg)) &&
            bg_kind(u, bg) != BgKind::Text) {
            supported_hud_bgs = false;
            break;
        }
    }
    const NdsGpu2dWindowState window_state{u.dispcnt, u.win};
    // DS windows do not disqualify a scene from wide composition: the
    // compositor applies the full per-pixel window mask (rectangular windows
    // through the native edge-column mapping, the OBJ window from its own
    // wide-rasterized coverage). Titles such as Mario Kart DS race with
    // Win0/Win1/OBJ-window enabled on every frame, and treating that as
    // unsupported pillarboxes them. What windows DO gate is the HD surface
    // emission below: the accelerated presenter reinserts the 3D layer itself
    // and cannot honour a mask that removes BG0, so it stands down for those
    // scenes and the CPU composite is presented instead.
    const bool windows_support_hd =
        nds_gpu2d_windows_support_hd(window_state);
    NdsGpu2dAdaptiveFallback reject = NDS_GPU2D_ADAPTIVE_WIDE;
    if (!palette || !oam || !vram)
        reject = NDS_GPU2D_ADAPTIVE_RENDERER_VIEW;
    else if (u.dispcnt & 0x80u)
        reject = NDS_GPU2D_ADAPTIVE_FORCE_BLANK;
    else if (mode != 1u)
        reject = NDS_GPU2D_ADAPTIVE_DISPLAY_MODE;
    else if (!bg0_3d)
        reject = NDS_GPU2D_ADAPTIVE_NO_BG0_3D;
    else if (!supported_hud_bgs && !native_fallback)
        reject = NDS_GPU2D_ADAPTIVE_HUD_BG;
    else if (nds_gpu3d_render_xpos() != 0u)
        reject = NDS_GPU2D_ADAPTIVE_RENDER_XPOS;
    else if (g_present_capture_active)
        reject = NDS_GPU2D_ADAPTIVE_CAPTURE;
    else if (nds_title_patches_mph_adaptive_centered_native())
        reject = NDS_GPU2D_ADAPTIVE_TITLE_CENTERED;
    if (reject != NDS_GPU2D_ADAPTIVE_WIDE) return center_native(reject);
    ++g_adaptive_fallback_frames[NDS_GPU2D_ADAPTIVE_WIDE];

    const uint16_t backdrop15 = view16(palette, 0);
    const Pixel backdrop{
        rgb6(backdrop15), 0x20u, 0, 4, 5, true};
    const uint8_t prio3d = static_cast<uint8_t>(u.bgcnt[0] & 3u);
    const uint32_t mbmode = u.master_bright >> 14;
    const uint32_t mb =
        std::min<uint32_t>(16, u.master_bright & 0x1Fu);
    int hud_bgs[3]{};
    size_t hud_bg_count = 0;
    for (int bg = 1; bg < 4; ++bg) {
        if (u.dispcnt & (0x100u << bg))
            hud_bgs[hud_bg_count++] = bg;
    }
    const bool snapshot_matches =
        g_wide_3d_width[g_front] == output_width;
    // The skybox repair rewrites the native 3D line before compositing. The
    // presenter samples the raw hi-res surface and cannot see that repair, so
    // rather than silently dropping it, HD stands down for those frames and
    // the CPU composite is presented instead.
    // screen == 0 as well as engine == 0: the direct presenter owns the top
    // window only, so when POWCNT routes engine A to the bottom screen these
    // surfaces would be applied to the wrong window. The direct path rejects
    // that case as SCREEN_ROUTE for the same reason.
    const bool emit_hd =
        g_hd_emit_enabled && !g_adaptive_skybox_fill && screen == 0 &&
        windows_support_hd;
    if (emit_hd) {
        const size_t needed =
            static_cast<size_t>(output_width) * 192u * 2u;
        if (g_hd_top_pixels.size() != needed) {
            g_hd_top_pixels.resize(needed);
            g_hd_below_pixels.resize(needed);
        }
    }
    AdaptiveCtx ctx{};
    ctx.u = &u;
    ctx.palette = palette;
    ctx.oam = oam;
    ctx.vram = vram;
    ctx.dst = adaptive.data();
    ctx.output_width = output_width;
    ctx.extra = extra;
    ctx.backdrop = backdrop;
    ctx.prio3d = prio3d;
    ctx.mbmode = mbmode;
    ctx.mb = mb;
    ctx.window_state = window_state;
    ctx.hud_bgs[0] = hud_bgs[0];
    ctx.hud_bgs[1] = hud_bgs[1];
    ctx.hud_bgs[2] = hud_bgs[2];
    ctx.hud_bg_count = hud_bg_count;
    ctx.snapshot_matches = snapshot_matches;
    ctx.wide_affine = native_fallback;
    ctx.guest_wide = native_fallback && nds_gpu3d_guest_wide_projection();
    ctx.emit_hd = emit_hd;
    ctx.front = g_front;
    ctx.normal_lives=g_normal_life_plan[g_front][0];
    composite_adaptive_frame(ctx);
    if (emit_hd) {
        g_hd_frame.top_pixels = g_hd_top_pixels.data();
        g_hd_frame.below_pixels = g_hd_below_pixels.data();
        g_hd_frame.width = static_cast<uint16_t>(output_width);
        g_hd_frame.priority_3d = prio3d;
        g_hd_frame.order_3d = 1u;  // the 3D layer occupies BG0's slot
        g_hd_frame.bldcnt = u.bldcnt;
        g_hd_frame.master_bright = u.master_bright;
        g_hd_frame.eva = static_cast<uint8_t>(u.eva);
        g_hd_frame.evb = static_cast<uint8_t>(u.evb);
        g_hd_frame.evy = static_cast<uint8_t>(u.evy);
        g_hd_frame.render_xpos = nds_gpu3d_render_xpos();
        g_hd_frame_valid = true;
        ++g_hd_frames;
    }
    return adaptive.data();
}

void nds_gpu2d_invalidate_hd_frame() {
    g_hd_frame_valid = false;
}

void nds_gpu2d_set_hd_emit(bool enabled) {
    g_hd_emit_enabled = enabled;
    if (!enabled) g_hd_frame_valid = false;
}

bool nds_gpu2d_hd_frame_peek(NdsGpu2dHdFrame* out) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    if (!out || !g_hd_frame_valid || !g_hd_frame.top_pixels) return false;
    *out = g_hd_frame;
    return true;
}

bool nds_gpu2d_hd_frame(NdsGpu2dHdFrame* out) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    if (!out || !g_hd_frame_valid || !g_hd_frame.top_pixels) return false;
    *out = g_hd_frame;
    // Counted on consumption, not emission: emitting surfaces nobody reads
    // looks identical to working HD from an emit-side counter.
    ++g_hd_presented;
    return true;
}
void nds_gpu2d_profile(NdsGpu2dProfile* out) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    if (!out) return;
    out->render_ns = g_render_ns;
    out->obj_ns = g_obj_ns;
    out->engine_ns[0] = g_engine_ns[0];
    out->engine_ns[1] = g_engine_ns[1];
    std::memcpy(out->text_lines, g_text_lines, sizeof(g_text_lines));
    out->no_effect_lines[0] = g_no_effect_lines[0];
    out->no_effect_lines[1] = g_no_effect_lines[1];
    out->scanlines = g_render_scanlines;
    out->direct_frames = g_direct_frames;
    out->hd_frames = g_hd_frames;
    out->hd_presented = g_hd_presented;
    out->direct_overlay_ns = g_direct_overlay_ns;
    std::copy_n(g_direct_class_frames,
                NDS_GPU2D_DIRECT_CLASS_COUNT,
                out->direct_class_frames);
    std::copy_n(g_direct_class_engine_a_ns,
                NDS_GPU2D_DIRECT_CLASS_COUNT,
                out->direct_class_engine_a_ns);
    out->direct_class_transitions = g_direct_class_transitions;
    std::copy_n(g_direct_extra_bg_mask_frames,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT,
                out->direct_extra_bg_mask_frames);
    std::copy_n(g_direct_extra_bg_mask_engine_a_ns,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT,
                out->direct_extra_bg_mask_engine_a_ns);
    std::copy_n(g_direct_extra_bg_mode_frames,
                NDS_GPU2D_DIRECT_BG_MODE_COUNT,
                out->direct_extra_bg_mode_frames);
    std::copy_n(g_direct_extra_effect_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT,
                out->direct_extra_effect_frames);
    std::copy_n(g_direct_extra_master_bright_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT,
                out->direct_extra_master_bright_frames);
    out->threaded_lines = g_threaded_lines;
    out->inline_lines = g_inline_lines;
    out->fence_wait_ns = g_fence_wait_ns;
    out->fence_helped_lines = g_fence_helped_lines;
    out->staged_captures = g_staged_captures;
    band_pool_stats(&out->adaptive_band_frames,
                    &out->adaptive_serial_frames,
                    &out->adaptive_helper_lines);
    std::copy_n(g_fence_drains, NDS_GPU2D_FENCE_CAUSE_COUNT,
                out->fence_drains);
    std::copy_n(g_adaptive_fallback_frames,
                NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT,
                out->adaptive_fallback_frames);
    std::copy_n(g_fenced_lines, NDS_GPU2D_FENCE_CAUSE_COUNT,
                out->fenced_lines);
}

void nds_gpu2d_profile_reset() {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    g_render_ns = 0;
    g_obj_ns = 0;
    g_engine_ns[0] = g_engine_ns[1] = 0;
    std::memset(g_text_lines, 0, sizeof(g_text_lines));
    g_no_effect_lines[0] = g_no_effect_lines[1] = 0;
    g_render_scanlines = 0;
    g_direct_frames = 0;
    g_hd_frames = 0;
    g_hd_presented = 0;
    g_direct_overlay_ns = 0;
    std::fill_n(g_direct_class_frames, NDS_GPU2D_DIRECT_CLASS_COUNT, 0u);
    std::fill_n(g_adaptive_fallback_frames,
                NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT, 0u);
    std::fill_n(g_direct_class_engine_a_ns,
                NDS_GPU2D_DIRECT_CLASS_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mask_frames,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mask_engine_a_ns,
                NDS_GPU2D_DIRECT_BG_MASK_COUNT, 0u);
    std::fill_n(g_direct_extra_bg_mode_frames,
                NDS_GPU2D_DIRECT_BG_MODE_COUNT, 0u);
    std::fill_n(g_direct_extra_effect_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT, 0u);
    std::fill_n(g_direct_extra_master_bright_frames,
                NDS_GPU2D_DIRECT_EFFECT_MODE_COUNT, 0u);
    g_direct_class_transitions = 0;
    g_threaded_lines = 0;
    g_inline_lines = 0;
    g_fence_wait_ns = 0;
    g_fence_helped_lines = 0;
    g_staged_captures = 0;
    band_pool_reset_stats();
    std::fill_n(g_fence_drains, NDS_GPU2D_FENCE_CAUSE_COUNT, 0u);
    std::fill_n(g_fenced_lines, NDS_GPU2D_FENCE_CAUSE_COUNT, 0u);
}

const char* nds_gpu2d_direct_class_name(uint32_t index) {
    static constexpr const char* kNames[NDS_GPU2D_DIRECT_CLASS_COUNT] = {
        "supported",
        "disabled",
        "force_cpu",
        "screen_route",
        "engine_off",
        "capture",
        "renderer_view",
        "force_blank",
        "display_mode",
        "no_bg0_3d",
        "windows",
        "extra_bg",
        "width",
        "render_xpos",
        "center_native",
    };
    return index < NDS_GPU2D_DIRECT_CLASS_COUNT ? kNames[index] : "unknown";
}

const char* nds_gpu2d_adaptive_fallback_name(uint32_t index) {
    static constexpr const char* kNames[NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT] = {
        "wide",
        "engine_b",
        "center_native",
        "low_polygon",
        "renderer_view",
        "force_blank",
        "display_mode",
        "no_bg0_3d",
        "hud_bg",
        "render_xpos",
        "capture",
        "title_centered",
    };
    return index < NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT ? kNames[index]
                                                     : "unknown";
}

extern "C" void android_cell(unsigned pc,const uint32_t* regs) {
    collect_cell(pc,regs);
}
void android_load_framing() { framing.load("camera-centers.txt"); }
static bool presentedBlack=false;
bool android_world_black() { return presentedBlack; }
const uint32_t* android_world(int request,int& published,int mode,bool& paused,bool ready) {
    if(!request) readyClock=0;
    else if(ready) readyClock=cell_read<uint32_t>(0x022c4580);
    framing.mode=mode;
    world_request=request;
    auto& frame=worlds[g_front];
    published=request && frame.width ? WorldViewport{frame.width,frame.height}.packed() : 0;
    // Opt-in capture on the same front buffer handed to Android. Record
    // fallback frames too, which ordinary sprite sweeps cannot see.
    static bool audit=[] {
        auto* marker=std::fopen("camera.once","r");
        if(!marker) return false;
        std::fclose(marker);
        std::remove("camera.once");
        return true;
    }();
    if(audit && request && !published)
        std::fprintf(stderr,"camera fallback %u\n",cell_read<uint32_t>(0x022c4580));
    presentedBlack=published && frame.fadeBlack==16;
    if(!published) return nullptr;
    paused=frame.pauseHud;
#ifdef ENCORE_PRIVATE_HOVER_PRESENT_VERIFIED
    auto* h=hoverWorldCommit(frame,g_front);
    frame.finishWheels();
    frame.overlay(h?h->lcd[0].data():nullptr,h?h->lcd[1].data():nullptr);
#else
    frame.finishWheels();
    frame.overlay();
#endif
    frame.tracePlacements();
    if(audit) {
        int dark=0;
        for(int y=0;y<12;++y) for(int x=0;x<16;++x) {
            int row=(2*y+1)*frame.height/24, col=(2*x+1)*frame.width/32;
            dark+=(frame.pixels[row*frame.width+col]&0xf8f8f8u)==0;
        }
        std::fprintf(stderr,"camera sample %u %d %d %d %d %d %d\n",
                     frame.stageClock,frame.worldLeft,frame.worldTop,frame.width,
                     frame.height,dark,frame.fadeBlack);
    }
    return frame.pixels;
}
// High-resolution 3D of the frame now being presented, and where native
// raster column/row 0 falls in the picture android_world returned.
NdsGpu3dHires android_hires(bool world,int& x,int& y) {
    drain_pool(NDS_GPU2D_FENCE_PRESENT);
    auto hires=nds_gpu3d_hires(g_front);
    const auto& frame=worlds[g_front];
    if(world) { x=frame.projectionX-(hires.width-256)/2; y=frame.projectionY; }
    return hires;
}
// Read-only metadata for the exact front buffer returned by android_world.
// A stale/menu/fallback pointer cannot accidentally acquire a world anchor.
bool android_boss_super_fx_anchor(int lcd,unsigned width,uint32_t owner,unsigned stage,uint32_t serial,int& x,int& y,uint32_t& clock){
    const auto& f=g_bossSuperFxScanout[g_front];const auto& p=g_sonic_published_panorama[g_front];
    if(f.rows!=192||p.mode!=NdsSonicPanorama::BossBattle||lcd<0||lcd>1||f.lcd!=unsigned(lcd)||f.width!=width||
       f.box[0]!=owner||f.box[1]!=stage||f.box[2]!=serial||f.box[4]<width)return false;
    const int crop=int(f.box[4]-width)/2;
    const int l=int(f.box[5])-crop,t=int(f.box[6]),r=int(f.box[7])-crop,b=int(f.box[8]);
    if(l<2||r>=int(width)-2||t<2||b>=190)return false;
    x=(l+r)/2;y=(t+b)/2;clock=f.box[3];return true;
}
bool android_super_fx_anchor(const uint32_t* pixels,uint32_t owner,unsigned stage,int& x,int& y,uint32_t& clock,uint32_t& drawToken,uint32_t& drawClock) {
    const auto& frame=worlds[g_front];
    if(!pixels||pixels!=frame.pixels||!frame.width||frame.pauseHud||frame.pauseSprites||
       frame.fadeBlack||!frame.superFxOwner||frame.superFxOwner!=owner||frame.superFxStage!=stage)return false;
    x=frame.superFxX;y=frame.superFxY;clock=frame.stageClock;drawToken=frame.superFxDrawToken;drawClock=frame.superFxDrawClock;return true;
}
bool android_qol_stomp_fx_anchor(const uint32_t* pixels,uint32_t owner,unsigned stage,int width,int height,
                                 int& x,int& y,int32_t& rawX,int32_t& rawY,uint32_t& worldClock,uint32_t& poseClock,const uint8_t*& layers) {
    const auto& frame=worlds[g_front];
    if(!pixels||pixels!=frame.pixels||width!=frame.width||height!=frame.height||!frame.width||
       frame.pauseHud||frame.pauseSprites||frame.fadeBlack||frame.flightWhite||frame.openingAlpha||
       !frame.stompFxOwner||frame.stompFxOwner!=owner||frame.stompFxStage!=stage||
       frame.stompFxPoseClock>frame.stageClock||frame.stageClock-frame.stompFxPoseClock>2u)return false;
    x=frame.stompFxX;y=frame.stompFxY;rawX=frame.stompFxRawX;rawY=frame.stompFxRawY;
    worldClock=frame.stageClock;poseClock=frame.stompFxPoseClock;layers=frame.layers;return true;
}
void android_set_reticle(bool enabled) { rush_hud::reticle=enabled; }
void android_effect_mode(int mode) { effect_mode=mode; }
void android_set_viewport_art(bool enabled) {
    viewportArtEnabled=enabled;
    // Read the catalogue during boot, before the mixer starts. First use
    // would otherwise allocate and decode it in a stage transition.
    if(enabled) (void)viewportArt();
}
const uint32_t* android_effect_plane(int lcd, bool ref) {
    return (ref ? effect_ref : effect_aux)[g_front][lcd].data();
}

#ifdef ENCORE_PRIVATE_HOVER_OFFSCREEN
extern "C" bool rush_hover_capture_absent_qa(){return !g_frame_capture_active&&!g_present_capture_active&&!(g_unit[0].capture&0x80000000u)&&!g_unit[0].capture_latch;}
#endif
