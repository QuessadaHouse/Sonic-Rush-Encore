#include "frontend.h"
#include "sonic_pc_settings.h"
#include "sonic_scale2x.h"
#include "sonic_screen_layout.h"
#include "state.h"
#include <functional>
#include <string_view>
#include "host_profile.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include "debug_server.h"
#include "diagnostics.h"
#include "gpu2d.h"
#include "gpu3d.h"
#include "melonds_compute/TextureUpscale.h"
#include "io.h"
#include "profile_report.h"
#include "relative_mouse_touch.h"
#include "runtime_arm.h"
#include "scheduler.h"
#include "savestate_slots.h"
#include "spu.h"
#include "title_patches.h"
#if defined(NDS_HAVE_COMPUTE_RENDERER)
#include "melonds_compute/ComputeHost.h"
#endif

namespace {
// Written per presented frame by the frontend loop, read from the same
// thread by the `frontend_stats` debug command at the debug_pump() safe
// point. Stays all-zero (active=0) when no frontend is running.
NdsFrontendLiveStats g_live_stats{};
NdsFrontendBlackBandCapture g_black_band{};
NdsFrontendInputDebugState g_input_debug{};

// ---- Presented-frame digest ring (frontend.h) ----------------------------
constexpr uint32_t kFrameDigestRing = 8192;   // ~136 s at 60 fps
NdsFrontendFrameDigest g_frame_digests[kFrameDigestRing];
std::atomic<uint64_t> g_frame_digest_count{0};
// Incremented on every successful savestate LOAD. Two processes launched
// independently present a different number of frames before the load lands, so
// the epoch, not the frame index, is what aligns their digest streams.
uint32_t g_frame_digest_epoch = 0;
// Latched once, at the first present, from the environment: the ring covers
// the whole process life or none of it. Never armed by a probe.
int g_frame_digest_enabled = -1;

bool frame_digest_enabled() {
    if (g_frame_digest_enabled < 0) {
        const char* const value = std::getenv("NDS_FRAME_HASH");
        g_frame_digest_enabled =
            (value && value[0] == '1' && value[1] == '\0') ? 1 : 0;
    }
    return g_frame_digest_enabled != 0;
}

// FNV-1a over 32-bit words. Chosen for being trivially reproducible from a
// Python-side reimplementation, not for cryptographic strength.
uint64_t digest_words(const uint32_t* words, size_t count, uint64_t seed) {
    uint64_t h = seed;
    for (size_t i = 0; i < count; ++i) {
        h ^= words[i];
        h *= 1099511628211ull;
    }
    return h;
}

void record_frame_digest(uint64_t frame, const uint32_t* top, uint32_t top_w,
                         const uint32_t* bottom, uint32_t bottom_w,
                         bool direct_present) {
    if (!frame_digest_enabled()) return;
    NdsGpu2dHdFrame hd{};
    const bool have_hd = nds_gpu2d_hd_frame_peek(&hd);
    NdsFrontendFrameDigest entry{};
    entry.frame = frame;
    entry.top_width = top_w;
    entry.bottom_width = bottom_w;
    entry.flags = (direct_present ? NDS_FRAME_DIGEST_DIRECT_PRESENT : 0u) |
                  (have_hd ? NDS_FRAME_DIGEST_HD : 0u);
    entry.epoch = g_frame_digest_epoch;
    // On a direct-present frame the top surface lives on the GPU and
    // `top_pixels` is still the 256-wide native framebuffer, while `top_width`
    // has already been widened for the presenter's geometry. Hashing top_width
    // words would read past the native buffer.
    const uint32_t top_hash_width = direct_present ? 256u : top_w;
    if (top)
        entry.top_hash = digest_words(
            top, static_cast<size_t>(top_hash_width) * 192u,
            1469598103934665603ull);
    if (bottom)
        entry.bottom_hash = digest_words(
            bottom, static_cast<size_t>(bottom_w) * 192u,
            1469598103934665603ull);
    if (have_hd && hd.top_pixels && hd.below_pixels) {
        const size_t words = static_cast<size_t>(hd.width) * 192u * 2u;
        uint64_t h = digest_words(hd.top_pixels, words,
                                  1469598103934665603ull);
        h = digest_words(hd.below_pixels, words, h);
        const uint32_t tail[7] = {
            hd.width, hd.priority_3d, hd.order_3d, hd.bldcnt,
            hd.master_bright,
            static_cast<uint32_t>(hd.eva) | (uint32_t{hd.evb} << 8) |
                (uint32_t{hd.evy} << 16),
            hd.render_xpos,
        };
        entry.hd_hash = digest_words(tail, 7, h);
    }
    const uint64_t index =
        g_frame_digest_count.load(std::memory_order_relaxed);
    g_frame_digests[index % kFrameDigestRing] = entry;
    g_frame_digest_count.store(index + 1, std::memory_order_release);
}

void observe_top_black_bands(const uint32_t* pixels, uint64_t frame) {
    if (!g_black_band.enabled || !pixels) return;
    ++g_black_band.scanned_frames;

    uint32_t current_start = 0;
    uint32_t current_rows = 0;
    uint32_t longest_start = 0;
    uint32_t longest_rows = 0;
    for (uint32_t y = 0; y < 192; ++y) {
        uint32_t black_pixels = 0;
        for (uint32_t x = 0; x < 256; ++x) {
            if ((pixels[y * 256 + x] & 0x00FFFFFFu) == 0)
                ++black_pixels;
        }
        if (black_pixels >= 252) {
            if (current_rows == 0) current_start = y;
            ++current_rows;
            if (current_rows > longest_rows) {
                longest_start = current_start;
                longest_rows = current_rows;
            }
        } else {
            current_rows = 0;
        }
    }

    // Ignore an intentional full-screen fade. The reported artifact is a
    // partial band surrounded by otherwise-published image rows.
    if (longest_rows < 8 || longest_rows >= 192) return;
    ++g_black_band.band_frames;
    if (longest_rows <= g_black_band.worst_row_count) return;
    g_black_band.has_capture = 1;
    g_black_band.worst_frame = frame;
    g_black_band.worst_system_timestamp = scheduler_system_timestamp();
    g_black_band.worst_start_row = longest_start;
    g_black_band.worst_row_count = longest_rows;
    std::memcpy(g_black_band.top_pixels, pixels,
                sizeof(g_black_band.top_pixels));
}
}  // namespace

#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
#define SDL_MAIN_HANDLED
#if defined(NDS_HAVE_SDL3)
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#else
#include <SDL.h>
#endif
#include "recomp_runtime_ui.h"

namespace {

#if defined(NDS_HAVE_SDL3)
#undef SDL_GameController
#undef SDL_GameControllerButton
#undef SDL_GameControllerClose
#undef SDL_GameControllerGetAxis
#undef SDL_GameControllerName
#undef SDL_GameControllerOpen
#undef SDL_CONTROLLER_AXIS_LEFTX
#undef SDL_CONTROLLER_AXIS_LEFTY
#undef SDL_CONTROLLER_AXIS_RIGHTX
#undef SDL_CONTROLLER_AXIS_RIGHTY
#undef SDL_CONTROLLER_AXIS_TRIGGERLEFT
#undef SDL_CONTROLLER_AXIS_TRIGGERRIGHT
#undef SDL_CONTROLLER_BUTTON_A
#undef SDL_CONTROLLER_BUTTON_B
#undef SDL_CONTROLLER_BUTTON_BACK
#undef SDL_CONTROLLER_BUTTON_DPAD_DOWN
#undef SDL_CONTROLLER_BUTTON_DPAD_LEFT
#undef SDL_CONTROLLER_BUTTON_DPAD_RIGHT
#undef SDL_CONTROLLER_BUTTON_DPAD_UP
#undef SDL_CONTROLLER_BUTTON_INVALID
#undef SDL_CONTROLLER_BUTTON_LEFTSHOULDER
#undef SDL_CONTROLLER_BUTTON_LEFTSTICK
#undef SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
#undef SDL_CONTROLLER_BUTTON_RIGHTSTICK
#undef SDL_CONTROLLER_BUTTON_START
#undef SDL_CONTROLLER_BUTTON_X
#undef SDL_CONTROLLER_BUTTON_Y
#undef SDL_CONTROLLERBUTTONDOWN
#undef SDL_CONTROLLERBUTTONUP
#undef SDL_CONTROLLERDEVICEADDED
#undef SDL_CONTROLLERDEVICEREMOVED
#undef SDL_KEYDOWN
#undef SDL_KEYUP
#undef SDL_MOUSEBUTTONDOWN
#undef SDL_MOUSEBUTTONUP
#undef SDL_MOUSEMOTION
#undef SDL_QUIT
#undef SDL_FALSE
#undef SDL_TRUE
#undef SDL_INIT_GAMECONTROLLER
#undef SDL_ScaleModeNearest
#undef SDL_WINDOW_ALLOW_HIGHDPI
#undef AUDIO_S16SYS
#define SDL_GameController SDL_Gamepad
#define SDL_GameControllerButton SDL_GamepadButton
#define SDL_GameControllerClose SDL_CloseGamepad
#define SDL_GameControllerGetAxis SDL_GetGamepadAxis
#define SDL_GameControllerName SDL_GetGamepadName
#define SDL_GameControllerOpen SDL_OpenGamepad
#define SDL_CONTROLLER_AXIS_LEFTX SDL_GAMEPAD_AXIS_LEFTX
#define SDL_CONTROLLER_AXIS_LEFTY SDL_GAMEPAD_AXIS_LEFTY
#define SDL_CONTROLLER_AXIS_RIGHTX SDL_GAMEPAD_AXIS_RIGHTX
#define SDL_CONTROLLER_AXIS_RIGHTY SDL_GAMEPAD_AXIS_RIGHTY
#define SDL_CONTROLLER_AXIS_TRIGGERLEFT SDL_GAMEPAD_AXIS_LEFT_TRIGGER
#define SDL_CONTROLLER_AXIS_TRIGGERRIGHT SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
#define SDL_CONTROLLER_BUTTON_A SDL_GAMEPAD_BUTTON_SOUTH
#define SDL_CONTROLLER_BUTTON_B SDL_GAMEPAD_BUTTON_EAST
#define SDL_CONTROLLER_BUTTON_BACK SDL_GAMEPAD_BUTTON_BACK
#define SDL_CONTROLLER_BUTTON_DPAD_DOWN SDL_GAMEPAD_BUTTON_DPAD_DOWN
#define SDL_CONTROLLER_BUTTON_DPAD_LEFT SDL_GAMEPAD_BUTTON_DPAD_LEFT
#define SDL_CONTROLLER_BUTTON_DPAD_RIGHT SDL_GAMEPAD_BUTTON_DPAD_RIGHT
#define SDL_CONTROLLER_BUTTON_DPAD_UP SDL_GAMEPAD_BUTTON_DPAD_UP
#define SDL_CONTROLLER_BUTTON_INVALID SDL_GAMEPAD_BUTTON_INVALID
#define SDL_CONTROLLER_BUTTON_LEFTSHOULDER SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
#define SDL_CONTROLLER_BUTTON_LEFTSTICK SDL_GAMEPAD_BUTTON_LEFT_STICK
#define SDL_CONTROLLER_BUTTON_RIGHTSHOULDER SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER
#define SDL_CONTROLLER_BUTTON_RIGHTSTICK SDL_GAMEPAD_BUTTON_RIGHT_STICK
#define SDL_CONTROLLER_BUTTON_START SDL_GAMEPAD_BUTTON_START
#define SDL_CONTROLLER_BUTTON_X SDL_GAMEPAD_BUTTON_WEST
#define SDL_CONTROLLER_BUTTON_Y SDL_GAMEPAD_BUTTON_NORTH
#define SDL_CONTROLLERBUTTONDOWN SDL_EVENT_GAMEPAD_BUTTON_DOWN
#define SDL_CONTROLLERBUTTONUP SDL_EVENT_GAMEPAD_BUTTON_UP
#define SDL_CONTROLLERDEVICEADDED SDL_EVENT_GAMEPAD_ADDED
#define SDL_CONTROLLERDEVICEREMOVED SDL_EVENT_GAMEPAD_REMOVED
#define SDL_KEYDOWN SDL_EVENT_KEY_DOWN
#define SDL_KEYUP SDL_EVENT_KEY_UP
#define SDL_MOUSEBUTTONDOWN SDL_EVENT_MOUSE_BUTTON_DOWN
#define SDL_MOUSEBUTTONUP SDL_EVENT_MOUSE_BUTTON_UP
#define SDL_MOUSEMOTION SDL_EVENT_MOUSE_MOTION
#define SDL_QUIT SDL_EVENT_QUIT
#define SDL_FALSE false
#define SDL_TRUE true
#define SDL_INIT_GAMECONTROLLER SDL_INIT_GAMEPAD
#define SDL_ScaleModeNearest SDL_SCALEMODE_NEAREST
#define SDL_WINDOW_ALLOW_HIGHDPI SDL_WINDOW_HIGH_PIXEL_DENSITY
#define AUDIO_S16SYS SDL_AUDIO_S16
#else
#define SDL_EVENT_WINDOW_CLOSE_REQUESTED SDL_WINDOWEVENT_CLOSE
#define SDL_EVENT_WINDOW_FOCUS_GAINED SDL_WINDOWEVENT_FOCUS_GAINED
#define SDL_EVENT_WINDOW_FOCUS_LOST SDL_WINDOWEVENT_FOCUS_LOST
#define SDL_EVENT_WINDOW_MOUSE_LEAVE SDL_WINDOWEVENT_LEAVE
#endif

constexpr int kScreenWidth = 256;
constexpr int kScreenHeight = 192;
int g_sonic_focus_screen=-1;
int sonic_frame_padding() {
    return g_sonic_pc.border == 0 ? 0 : 4;
}
SonicScreenLayout g_sonic_screen_layout;
SonicScreenRect g_sonic_touch_view;
SonicScreenRect g_sonic_title_button;
constexpr SonicScreenRect kSonicTitlePromptSource{40, 79, 176, 26};
int g_sonic_main_screen=-1;
bool g_sonic_player_active=false;
SDL_Window* g_sonic_window=nullptr;
SDL_Renderer* g_sonic_renderer=nullptr;

enum class MphPrimeInputKind : uint8_t {
    None,
    Key,
    Mouse,
};

struct MphPrimeBinding {
    MphPrimeInputKind kind = MphPrimeInputKind::None;
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    uint8_t mouse = 0;
};

enum class MphPrimeAction : uint8_t {
    MoveForward,
    MoveBack,
    MoveLeft,
    MoveRight,
    Jump,
    MorphBall,
    BoostZoom,
    ScanVisor,
    UiLeft,
    UiRight,
    UiOk,
    Shoot,
    ScanShoot,
    Beam,
    Missile,
    Weapon1,
    Weapon2,
    Weapon3,
    Weapon4,
    Weapon5,
    Weapon6,
    VirtualStylus,
    Menu,
    Count,
};

struct MphPrimeBindingSet {
    std::array<MphPrimeBinding,
               static_cast<size_t>(MphPrimeAction::Count)> bindings{};
    bool valid = true;
};

struct MphTouchStep {
    uint16_t x = 0;
    uint16_t y = 0;
    bool down = false;
    uint8_t frames = 0;
};

struct MphTouchSequence {
    std::array<MphTouchStep, 6> steps{};
    uint8_t count = 0;
    uint8_t index = 0;
    uint8_t remaining = 0;

    bool active() const { return index < count; }

    void start(std::initializer_list<MphTouchStep> source) {
        count = static_cast<uint8_t>(
            std::min(source.size(), steps.size()));
        std::copy_n(source.begin(), count, steps.begin());
        index = 0;
        remaining = count ? steps[0].frames : 0;
    }

    void tick() {
        if (!active()) return;
        const MphTouchStep& step = steps[index];
        nds_set_touch(step.x, step.y, step.down);
        if (remaining > 0) --remaining;
        if (remaining == 0) {
            ++index;
            if (active()) remaining = steps[index].frames;
        }
    }
};

std::string binding_name_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) {
                       if (c == '_' || c == '-') return ' ';
                       return static_cast<char>(std::tolower(c));
                   });
    while (!value.empty() && value.front() == ' ') value.erase(value.begin());
    while (!value.empty() && value.back() == ' ') value.pop_back();
    return value;
}

SDL_Scancode scancode_from_binding_name(const std::string& value) {
    const std::string normalized = binding_name_lower(value);
    SDL_Scancode key = SDL_GetScancodeFromName(value.c_str());
    if (key != SDL_SCANCODE_UNKNOWN)
        return key;
    if (normalized.size() == 1) {
        const char c = normalized[0];
        if (c >= 'a' && c <= 'z') {
            return static_cast<SDL_Scancode>(
                SDL_SCANCODE_A + (c - 'a'));
        }
        if (c >= '1' && c <= '9') {
            return static_cast<SDL_Scancode>(
                SDL_SCANCODE_1 + (c - '1'));
        }
        if (c == '0')
            return SDL_SCANCODE_0;
    }
    if (normalized == "ctrl" || normalized == "control" ||
        normalized == "left ctrl" || normalized == "left control") {
        return SDL_SCANCODE_LCTRL;
    }
    if (normalized == "right ctrl" || normalized == "right control")
        return SDL_SCANCODE_RCTRL;
    if (normalized == "shift" || normalized == "left shift")
        return SDL_SCANCODE_LSHIFT;
    if (normalized == "right shift")
        return SDL_SCANCODE_RSHIFT;
    if (normalized == "space")
        return SDL_SCANCODE_SPACE;
    if (normalized == "tab")
        return SDL_SCANCODE_TAB;
    if (normalized == "enter" || normalized == "return")
        return SDL_SCANCODE_RETURN;
    if (normalized == "backspace")
        return SDL_SCANCODE_BACKSPACE;
    return SDL_SCANCODE_UNKNOWN;
}

MphPrimeBinding parse_mph_prime_binding(const std::string& value) {
    const std::string normalized = binding_name_lower(value);
    if (normalized.empty() || normalized == "none" ||
        normalized == "unbound") {
        return {};
    }
    if (normalized == "mouse left" || normalized == "left mouse")
        return {MphPrimeInputKind::Mouse, SDL_SCANCODE_UNKNOWN,
                SDL_BUTTON_LEFT};
    if (normalized == "mouse right" || normalized == "right mouse")
        return {MphPrimeInputKind::Mouse, SDL_SCANCODE_UNKNOWN,
                SDL_BUTTON_RIGHT};
    if (normalized == "mouse middle" || normalized == "middle mouse")
        return {MphPrimeInputKind::Mouse, SDL_SCANCODE_UNKNOWN,
                SDL_BUTTON_MIDDLE};
    if (normalized == "mouse 4")
        return {MphPrimeInputKind::Mouse, SDL_SCANCODE_UNKNOWN,
                SDL_BUTTON_X1};
    if (normalized == "mouse 5")
        return {MphPrimeInputKind::Mouse, SDL_SCANCODE_UNKNOWN,
                SDL_BUTTON_X2};

    SDL_Scancode key = scancode_from_binding_name(value);
    return {key == SDL_SCANCODE_UNKNOWN ? MphPrimeInputKind::None
                                        : MphPrimeInputKind::Key,
            key, 0};
}

// â”€â”€ Gamepad bindings for Prime Controls actions â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
enum class MphPadInputKind : uint8_t {
    None,
    Button,
    TriggerLeft,
    TriggerRight,
};

struct MphPadBinding {
    MphPadInputKind kind = MphPadInputKind::None;
    SDL_GameControllerButton button = SDL_CONTROLLER_BUTTON_INVALID;
};

struct MphPadBindingSet {
    std::array<MphPadBinding,
               static_cast<size_t>(MphPrimeAction::Count)> bindings{};
    bool valid = true;
};

MphPadBinding parse_mph_pad_binding(const std::string& value,
                                    bool* recognized) {
    if (recognized) *recognized = true;
    const std::string normalized = binding_name_lower(value);
    if (normalized.empty() || normalized == "none" ||
        normalized == "unbound") {
        return {};
    }
    auto button = [](SDL_GameControllerButton b) {
        return MphPadBinding{MphPadInputKind::Button, b};
    };
    if (normalized == "pad a") return button(SDL_CONTROLLER_BUTTON_A);
    if (normalized == "pad b") return button(SDL_CONTROLLER_BUTTON_B);
    if (normalized == "pad x") return button(SDL_CONTROLLER_BUTTON_X);
    if (normalized == "pad y") return button(SDL_CONTROLLER_BUTTON_Y);
    if (normalized == "pad lb")
        return button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    if (normalized == "pad rb")
        return button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    if (normalized == "pad l3")
        return button(SDL_CONTROLLER_BUTTON_LEFTSTICK);
    if (normalized == "pad r3")
        return button(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
    if (normalized == "pad up") return button(SDL_CONTROLLER_BUTTON_DPAD_UP);
    if (normalized == "pad down")
        return button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    if (normalized == "pad left")
        return button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    if (normalized == "pad right")
        return button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    if (normalized == "pad start")
        return button(SDL_CONTROLLER_BUTTON_START);
    if (normalized == "pad back" || normalized == "pad select")
        return button(SDL_CONTROLLER_BUTTON_BACK);
    if (normalized == "pad lt")
        return {MphPadInputKind::TriggerLeft, SDL_CONTROLLER_BUTTON_INVALID};
    if (normalized == "pad rt")
        return {MphPadInputKind::TriggerRight, SDL_CONTROLLER_BUTTON_INVALID};
    if (recognized) *recognized = false;
    return {};
}

bool pad_binding_matches(const MphPadBinding& binding,
                         MphPadInputKind kind,
                         SDL_GameControllerButton button) {
    if (binding.kind != kind) return false;
    return kind != MphPadInputKind::Button || binding.button == button;
}

MphPadBindingSet make_mph_pad_bindings(
    const NdsMphPrimeControlBindings& source) {
    MphPadBindingSet set{};
    auto put = [&](MphPrimeAction action, const std::string& value) {
        bool recognized = true;
        set.bindings[static_cast<size_t>(action)] =
            parse_mph_pad_binding(value, &recognized);
        if (!recognized) {
            std::fprintf(stderr,
                         "[sdl] invalid MPH Prime Controls pad binding: %s\n",
                         value.c_str());
            set.valid = false;
        }
    };
    put(MphPrimeAction::MoveForward, source.move_forward);
    put(MphPrimeAction::MoveBack, source.move_back);
    put(MphPrimeAction::MoveLeft, source.move_left);
    put(MphPrimeAction::MoveRight, source.move_right);
    put(MphPrimeAction::Jump, source.jump);
    put(MphPrimeAction::MorphBall, source.morph_ball);
    put(MphPrimeAction::BoostZoom, source.boost_zoom);
    put(MphPrimeAction::ScanVisor, source.scan_visor);
    put(MphPrimeAction::UiLeft, source.ui_left);
    put(MphPrimeAction::UiRight, source.ui_right);
    put(MphPrimeAction::UiOk, source.ui_ok);
    put(MphPrimeAction::Shoot, source.shoot);
    put(MphPrimeAction::ScanShoot, source.scan_shoot);
    put(MphPrimeAction::Beam, source.beam);
    put(MphPrimeAction::Missile, source.missile);
    put(MphPrimeAction::Weapon1, source.weapon1);
    put(MphPrimeAction::Weapon2, source.weapon2);
    put(MphPrimeAction::Weapon3, source.weapon3);
    put(MphPrimeAction::Weapon4, source.weapon4);
    put(MphPrimeAction::Weapon5, source.weapon5);
    put(MphPrimeAction::Weapon6, source.weapon6);
    put(MphPrimeAction::VirtualStylus, source.virtual_stylus);
    put(MphPrimeAction::Menu, source.menu);
    return set;
}

bool binding_matches_key(const MphPrimeBinding& binding, SDL_Scancode key) {
    return binding.kind == MphPrimeInputKind::Key && binding.key == key;
}

bool binding_matches_mouse(const MphPrimeBinding& binding, uint8_t button) {
    return binding.kind == MphPrimeInputKind::Mouse &&
           binding.mouse == button;
}

uint16_t mph_prime_hold_mask(MphPrimeAction action) {
    switch (action) {
        case MphPrimeAction::MoveForward: return 1u << 6;  // Up
        case MphPrimeAction::MoveBack:    return 1u << 7;  // Down
        case MphPrimeAction::MoveLeft:    return 1u << 5;  // Left
        case MphPrimeAction::MoveRight:   return 1u << 4;  // Right
        case MphPrimeAction::Jump:        return 1u << 1;  // B
        case MphPrimeAction::BoostZoom:   return 1u << 8;  // R
        case MphPrimeAction::Shoot:
        case MphPrimeAction::ScanShoot:   return 1u << 9;  // L
        case MphPrimeAction::Menu:        return 1u << 3;  // Start
        default:                          return 0;
    }
}

void start_mph_touch_action(MphPrimeAction action,
                            MphTouchSequence& sequence) {
    const MphTouchStep up{0, 0, false, 2};
    auto tap = [&](uint16_t x, uint16_t y, uint8_t touch_frames = 2,
                   uint8_t release_frames = 2) {
        sequence.start({up, {x, y, true, touch_frames},
                        {0, 0, false, release_frames}});
    };
    switch (action) {
        case MphPrimeAction::MorphBall:
            // melonPrimeDS releases late here; boost ball is unreliable if
            // the stylus is restored to aim-center immediately after morph.
            tap(231, 167, 2, 8);
            break;
        case MphPrimeAction::ScanVisor:
            // Hold the visor touch long enough for the transition path that
            // melonPrimeDS handled with a 30-frame loop.
            tap(128, 173, 30, 2);
            break;
        case MphPrimeAction::UiOk:
            tap(128, 142);
            break;
        case MphPrimeAction::UiLeft:
            tap(71, 141);
            break;
        case MphPrimeAction::UiRight:
            tap(185, 141);
            break;
        case MphPrimeAction::Beam:
            if (nds_title_patches_request_mph_weapon(0))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Missile:
            if (nds_title_patches_request_mph_weapon(2))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon1:
            if (nds_title_patches_request_mph_weapon(7))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon2:
            if (nds_title_patches_request_mph_weapon(6))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon3:
            if (nds_title_patches_request_mph_weapon(5))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon4:
            if (nds_title_patches_request_mph_weapon(4))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon5:
            if (nds_title_patches_request_mph_weapon(3))
                sequence.start({up, {128, 96, true, 2}});
            break;
        case MphPrimeAction::Weapon6:
            if (nds_title_patches_request_mph_weapon(1))
                sequence.start({up, {128, 96, true, 2}});
            break;
        default:
            break;
    }
}

MphPrimeBindingSet make_mph_prime_bindings(
    const NdsMphPrimeControlBindings& source) {
    MphPrimeBindingSet set{};
    auto put = [&](MphPrimeAction action, const std::string& value) {
        MphPrimeBinding binding = parse_mph_prime_binding(value);
        if (binding.kind == MphPrimeInputKind::None &&
            binding_name_lower(value) != "none" &&
            binding_name_lower(value) != "unbound") {
            std::fprintf(stderr,
                         "[sdl] invalid MPH Prime Controls binding: %s\n",
                         value.c_str());
            set.valid = false;
        }
        set.bindings[static_cast<size_t>(action)] = binding;
    };
    put(MphPrimeAction::MoveForward, source.move_forward);
    put(MphPrimeAction::MoveBack, source.move_back);
    put(MphPrimeAction::MoveLeft, source.move_left);
    put(MphPrimeAction::MoveRight, source.move_right);
    put(MphPrimeAction::Jump, source.jump);
    put(MphPrimeAction::MorphBall, source.morph_ball);
    put(MphPrimeAction::BoostZoom, source.boost_zoom);
    put(MphPrimeAction::ScanVisor, source.scan_visor);
    put(MphPrimeAction::UiLeft, source.ui_left);
    put(MphPrimeAction::UiRight, source.ui_right);
    put(MphPrimeAction::UiOk, source.ui_ok);
    put(MphPrimeAction::Shoot, source.shoot);
    put(MphPrimeAction::ScanShoot, source.scan_shoot);
    put(MphPrimeAction::Beam, source.beam);
    put(MphPrimeAction::Missile, source.missile);
    put(MphPrimeAction::Weapon1, source.weapon1);
    put(MphPrimeAction::Weapon2, source.weapon2);
    put(MphPrimeAction::Weapon3, source.weapon3);
    put(MphPrimeAction::Weapon4, source.weapon4);
    put(MphPrimeAction::Weapon5, source.weapon5);
    put(MphPrimeAction::Weapon6, source.weapon6);
    put(MphPrimeAction::VirtualStylus, source.virtual_stylus);
    put(MphPrimeAction::Menu, source.menu);
    return set;
}
constexpr int kWindowScale = 2;
constexpr uint64_t kSystemCyclesPerFrame = 2130ull * 263ull;
constexpr int kAudioFrequency = 33513982 / 1024;
constexpr uint32_t kAudioQueueFrames = 2048;
// Playback starts only once kAudioStartFrames (~1.5 s) are queued. The cold
// boot's frames ~5-131 emulate below real time with a measured cumulative
// production deficit of up to ~1.15 s; prebuffering more than that rides the
// whole window out with zero gaps â€” the stream stays bit-exact, only the
// initial latency is higher. The bounded drain (see drain_audio) then glides
// the queue back down to the ~63 ms steady-state target over a couple of
// seconds without ever freezing video, well before the Health & Safety
// screen needs interactive input.
constexpr uint32_t kAudioStartFrames = 57344;
constexpr uint32_t kAudioFrameBytes = 2u * sizeof(int16_t);
constexpr uint32_t kAudioCapacityFrames = 65536;

struct AudioQueue {
#if !defined(NDS_HAVE_SDL3)
    std::array<int16_t, kAudioCapacityFrames * 2> samples{};
    uint32_t read = 0;
    uint32_t write = 0;
    uint32_t count = 0;
#endif
    std::atomic<uint64_t> underruns{0};
    std::atomic<bool> started{false};
};

#if defined(NDS_HAVE_SDL3)
struct NdsAudioDevice {
    SDL_AudioStream* stream = nullptr;
    explicit operator bool() const { return stream != nullptr; }
};

// SDL3 has no mixer callback that can observe a short read the way the SDL2
// ring-buffer callback below does, but the stream "get" callback carries the
// same fact: additional_amount is how many more bytes the device needs beyond
// what is already queued to satisfy this pull. A nonzero value while playback
// is running is exactly the SDL2 path's `take < requested` condition â€” the
// device ran dry. Without this the underrun counter would be permanently zero
// under SDL3 and NDS_FRONTEND_REQUIRE_AUDIO would assert nothing.
// Runs on the audio thread; `underruns` is atomic for that reason.
void SDLCALL audio_stream_underrun_callback(void* userdata,
                                            SDL_AudioStream* /*stream*/,
                                            int additional_amount,
                                            int /*total_amount*/) {
    if (additional_amount <= 0) return;
    auto* queue = static_cast<AudioQueue*>(userdata);
    if (queue && queue->started.load(std::memory_order_relaxed))
        queue->underruns.fetch_add(1, std::memory_order_relaxed);
}
#else
using NdsAudioDevice = SDL_AudioDeviceID;

void SDLCALL audio_callback(void* userdata, Uint8* stream, int len) {
    // SDL owns this thread, so it cannot be registered at creation; it
    // registers itself the first time it runs instead. One thread_local test
    // per callback, and the whole point is that a mixing stall or an underrun
    // storm becomes attributable to host symbols (host_profile.h).
    static thread_local bool hostprof_registered = false;
    if (!hostprof_registered) {
        hostprof_registered = true;
        nds_hostprof_register_current_thread(NDS_HOSTPROF_ROLE_AUDIO);
    }
    auto* queue = static_cast<AudioQueue*>(userdata);
    std::memset(stream, 0, static_cast<size_t>(len));
    if (!queue || len <= 0) return;
    const uint32_t requested = static_cast<uint32_t>(len) / kAudioFrameBytes;
    const uint32_t take = std::min(requested, queue->count);
    auto* output = reinterpret_cast<int16_t*>(stream);
    const uint32_t first = std::min(take, kAudioCapacityFrames - queue->read);
    std::memcpy(output, queue->samples.data() + queue->read * 2u,
                first * kAudioFrameBytes);
    if (first < take)
        std::memcpy(output + first * 2u, queue->samples.data(),
                    (take - first) * kAudioFrameBytes);
    queue->read = (queue->read + take) % kAudioCapacityFrames;
    queue->count -= take;
    if (take < requested && queue->started.load(std::memory_order_relaxed))
        queue->underruns.fetch_add(1, std::memory_order_relaxed);
}
#endif

bool sdl_push_event(SDL_Event& event) {
#if defined(NDS_HAVE_SDL3)
    return SDL_PushEvent(&event);
#else
    return SDL_PushEvent(&event) == 1;
#endif
}

bool sdl_init_frontend() {
#if defined(NDS_HAVE_SDL3)
    return SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS |
                    SDL_INIT_GAMECONTROLLER);
#else
    return SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS |
                    SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) == 0;
#endif
}

bool sdl_set_thread_priority_high() {
#if defined(NDS_HAVE_SDL3)
    return SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
#else
    return SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH) == 0;
#endif
}

bool sdl_set_relative_mouse_mode(SDL_Window* window, bool enabled) {
#if defined(NDS_HAVE_SDL3)
    return SDL_SetWindowRelativeMouseMode(window, enabled);
#else
    (void)window;
    return SDL_SetRelativeMouseMode(enabled ? SDL_TRUE : SDL_FALSE) == 0;
#endif
}

SDL_Scancode sdl_event_scancode(const SDL_Event& event) {
#if defined(NDS_HAVE_SDL3)
    return event.key.scancode;
#else
    return event.key.keysym.scancode;
#endif
}

bool sdl_event_shift(const SDL_Event& event) {
#if defined(NDS_HAVE_SDL3)
    return (event.key.mod & SDL_KMOD_SHIFT) != 0;
#else
    return (event.key.keysym.mod & KMOD_SHIFT) != 0;
#endif
}

unsigned savestate_function_key(SDL_Scancode scancode) {
    if (scancode < SDL_SCANCODE_F1 || scancode > SDL_SCANCODE_F12)
        return 0u;
    return static_cast<unsigned>(scancode - SDL_SCANCODE_F1) + 1u;
}

void sdl_set_event_scancode(SDL_Event& event, SDL_Scancode key) {
#if defined(NDS_HAVE_SDL3)
    event.key.scancode = key;
    event.key.key = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, true);
    event.key.down = event.type == SDL_KEYDOWN;
#else
    event.key.keysym.scancode = key;
    event.key.keysym.sym = SDL_GetKeyFromScancode(key);
#endif
}

void sdl_set_mouse_button_state(SDL_Event& event, bool down) {
#if defined(NDS_HAVE_SDL3)
    event.button.down = down;
#else
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
#endif
}

bool sdl_window_event_is(const SDL_Event& event, Uint32 window_event) {
#if defined(NDS_HAVE_SDL3)
    return event.type == window_event;
#else
    return event.type == SDL_WINDOWEVENT && event.window.event == window_event;
#endif
}

void sdl_make_window_event(SDL_Event& event, Uint32 window_event,
                           uint32_t window_id) {
#if defined(NDS_HAVE_SDL3)
    event.type = window_event;
#else
    event.type = SDL_WINDOWEVENT;
    event.window.event = static_cast<Uint8>(window_event);
#endif
    event.window.windowID = window_id;
}

SDL_JoystickID sdl_controller_device_id(const SDL_Event& event) {
#if defined(NDS_HAVE_SDL3)
    return event.gdevice.which;
#else
    return event.cdevice.which;
#endif
}

uint8_t sdl_controller_button(const SDL_Event& event) {
#if defined(NDS_HAVE_SDL3)
    return event.gbutton.button;
#else
    return event.cbutton.button;
#endif
}

SDL_JoystickID sdl_controller_id(SDL_GameController* controller) {
#if defined(NDS_HAVE_SDL3)
    return SDL_GetGamepadID(controller);
#else
    return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
#endif
}

uint16_t key_bit(SDL_Scancode key) { return static_cast<uint16_t>(sonic_pc_key_mask(key)); }
uint16_t controller_bit(SDL_GameControllerButton button) { return static_cast<uint16_t>(sonic_pc_button_mask(button)); }

SDL_GameController* open_first_controller() {
#if defined(NDS_HAVE_SDL3)
    int count = 0;
    SDL_JoystickID* gamepads = SDL_GetGamepads(&count);
    if (!gamepads) return nullptr;
    SDL_GameController* controller = nullptr;
    for (int index = 0; index < count && !controller; ++index) {
        if (!SDL_IsGamepad(gamepads[index])) continue;
        controller = SDL_GameControllerOpen(gamepads[index]);
    }
    SDL_free(gamepads);
    if (controller) {
        std::fprintf(stderr, "[sdl] Player 1 controller: %s\n",
                     SDL_GameControllerName(controller));
    }
    return controller;
#else
    for (int index = 0; index < SDL_NumJoysticks(); ++index) {
        if (!SDL_IsGameController(index)) continue;
        if (SDL_GameController* controller = SDL_GameControllerOpen(index)) {
            std::fprintf(stderr, "[sdl] Player 1 controller: %s\n",
                         SDL_GameControllerName(controller));
            return controller;
        }
    }
    return nullptr;
#endif
}

void set_touch_from_mouse(float x, float y, bool down,
                          NdsScreenLayout layout, int logical_width) {
    // Coordinates are expected in the renderer's logical DS-space.
    const auto& rect = g_sonic_touch_view;
    const bool shared_window = layout != NdsScreenLayout::Separate;
    const float bottom_origin = shared_window ? rect.y : 0;
    const int width = shared_window ? std::min(rect.w, kScreenWidth) : kScreenWidth;
    const int height = shared_window ? rect.h : kScreenHeight;
    const float left = shared_window ? rect.x + (rect.w - width) / 2.0f
                                     : (logical_width - kScreenWidth) / 2.0f;
    if (!down || width <= 0 || height <= 0 || x < left || x >= left + width ||
        y < bottom_origin || y >= bottom_origin + height) {
        nds_set_touch(0, 0, false);
        return;
    }
    const auto touch_x = static_cast<uint16_t>(std::clamp<int>(
        static_cast<int>((x - left) * kScreenWidth / width), 0, kScreenWidth - 1));
    const auto touch_y = static_cast<uint16_t>(std::clamp<int>(
        static_cast<int>((y - bottom_origin) * kScreenHeight / height), 0, kScreenHeight - 1));
    nds_set_touch(touch_x, touch_y, true);
}

uint32_t audio_queue_count(const NdsAudioDevice& device, AudioQueue& queue) {
    if (!device) return 0;
#if defined(NDS_HAVE_SDL3)
    (void)queue;
    const int queued_bytes = SDL_GetAudioStreamQueued(device.stream);
    return queued_bytes > 0
        ? static_cast<uint32_t>(queued_bytes) / kAudioFrameBytes : 0;
#else
    SDL_LockAudioDevice(device);
    const uint32_t count = queue.count;
    SDL_UnlockAudioDevice(device);
    return count;
#endif
}

uint32_t drain_audio(const NdsAudioDevice& device, AudioQueue& queue,
                     bool throttle, uint32_t pace_floor, bool& queue_error,
                     void (*wait_pump)(void*) = nullptr, void* wait_context = nullptr) {
    if (!device) return 0;
    std::array<int16_t, 2048> samples{};
    for (;;) {
        const uint32_t frames = nds_spu_read_output(samples.data(), 1024);
        if (!frames) break;
        sonic_pc_mix_audio(samples.data(), frames, g_sonic_pc.audio_output != 0, g_sonic_pc.audio_volume);
        bool pushed = false;
        while (!pushed) {
#if defined(NDS_HAVE_SDL3)
            const uint32_t queued = audio_queue_count(device, queue);
            if (kAudioCapacityFrames - queued >= frames) {
                if (SDL_PutAudioStreamData(device.stream, samples.data(),
                                           static_cast<int>(
                                               frames * kAudioFrameBytes))) {
                    pushed = true;
                } else {
                    queue_error = true;
                    return audio_queue_count(device, queue);
                }
            }
#else
            SDL_LockAudioDevice(device);
            if (kAudioCapacityFrames - queue.count >= frames) {
                const uint32_t first = std::min(
                    frames, kAudioCapacityFrames - queue.write);
                std::memcpy(queue.samples.data() + queue.write * 2u,
                            samples.data(), first * kAudioFrameBytes);
                if (first < frames)
                    std::memcpy(queue.samples.data(),
                                samples.data() + first * 2u,
                                (frames - first) * kAudioFrameBytes);
                queue.write = (queue.write + frames) % kAudioCapacityFrames;
                queue.count += frames;
                pushed = true;
            }
            SDL_UnlockAudioDevice(device);
#endif
            if (!pushed) {
                if (!throttle) {
                    queue_error = true;
                    return audio_queue_count(device, queue);
                }
                if (wait_pump) wait_pump(wait_context);
                SDL_Delay(1);
            }
        }
    }
    // Audio is the host's real-time clock. Never drop a produced block: if the
    // emulator is faster than the DS cadence, let SDL consume the backlog
    // before emulating another frame. pace_floor is the current allowance:
    // kAudioQueueFrames in steady state, temporarily higher right after the
    // boot prebuffer (the caller decays it a fixed step per frame). The sleep
    // only stops the queue RISING above the floor â€” it never forces the queue
    // down while the emulator is running behind, so a slow stretch spends the
    // buffered runway instead of having it slept away.
    uint32_t queued = audio_queue_count(device, queue);
    while (throttle && queued > pace_floor) {
        if (wait_pump) wait_pump(wait_context);
        SDL_Delay(1);
        queued = audio_queue_count(device, queue);
    }
    return queued;
}

void clear_audio_queue(const NdsAudioDevice& device, AudioQueue& queue) {
    if (!device) return;
#if defined(NDS_HAVE_SDL3)
    SDL_ClearAudioStream(device.stream);
    (void)queue;
#else
    SDL_LockAudioDevice(device);
    queue.read = 0;
    queue.write = 0;
    queue.count = 0;
    SDL_UnlockAudioDevice(device);
#endif
}

void pause_audio(const NdsAudioDevice& device, bool paused) {
    if (!device) return;
#if defined(NDS_HAVE_SDL3)
    if (paused) SDL_PauseAudioStreamDevice(device.stream);
    else SDL_ResumeAudioStreamDevice(device.stream);
#else
    SDL_PauseAudioDevice(device, paused ? 1 : 0);
#endif
}

void close_audio(NdsAudioDevice& device) {
    if (!device) return;
#if defined(NDS_HAVE_SDL3)
    SDL_DestroyAudioStream(device.stream);
    device.stream = nullptr;
#else
    SDL_CloseAudioDevice(device);
    device = 0;
#endif
}

NdsAudioDevice open_audio_device(AudioQueue& queue,
                                 const SDL_AudioSpec& want) {
#if defined(NDS_HAVE_SDL3)
    NdsAudioDevice device{};
    device.stream = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, nullptr, nullptr);
    if (device.stream &&
        !SDL_SetAudioStreamGetCallback(
            device.stream, audio_stream_underrun_callback, &queue)) {
        // Refuse a device that cannot report underruns rather than silently
        // shipping a frontend whose audio gate asserts nothing.
        std::fprintf(stderr,
            "[sdl] audio underrun callback unavailable: %s\n", SDL_GetError());
        close_audio(device);
    }
    return device;
#else
    SDL_AudioSpec got{};
    NdsAudioDevice device = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    if (device && (got.freq != want.freq || got.format != want.format ||
                   got.channels != want.channels)) {
        std::fprintf(stderr,
            "[sdl] refusing mismatched audio format: want=%d/%u/%u "
            "got=%d/%u/%u\n",
            want.freq, want.format, want.channels,
            got.freq, got.format, got.channels);
        close_audio(device);
    }
    return device;
#endif
}

void discard_spu_output() {
    std::array<int16_t, 2048> samples{};
    while (nds_spu_read_output(samples.data(), 1024) != 0) {}
}

uint64_t environment_u64(const char* name) {
    const char* value = std::getenv(name);
    if (!value || !*value) return 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(value, &end, 10);
    return end == value ? 0 : static_cast<uint64_t>(parsed);
}

uint64_t framebuffer_rgb_fnv(int screen) {
    const uint32_t* framebuffer = nds_gpu2d_framebuffer(screen);
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < 256u * 192u; ++i) {
        const uint32_t pixel = framebuffer[i];
        const uint8_t rgb[3] = {
            static_cast<uint8_t>(pixel >> 16),
            static_cast<uint8_t>(pixel >> 8),
            static_cast<uint8_t>(pixel),
        };
        for (const uint8_t byte : rgb) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

#include "sonic_pc_menu.inc"
SDL_Rect g_sonic_options_entry{}, g_sonic_options_back{};
SDL_WindowID g_sonic_options_window = 0;

bool sonic_menu_action_input(SonicMenuAction action, RecompRuntimeUiInput* input) {
    if (!input || action == SonicMenuAction::Count) return false;
    constexpr RecompRuntimeUiInput menu_inputs[] = {
        RECOMP_RUNTIME_UI_INPUT_UP, RECOMP_RUNTIME_UI_INPUT_DOWN,
        RECOMP_RUNTIME_UI_INPUT_LEFT, RECOMP_RUNTIME_UI_INPUT_RIGHT,
        RECOMP_RUNTIME_UI_INPUT_ACCEPT, RECOMP_RUNTIME_UI_INPUT_BACK
    };
    static_assert(std::size(menu_inputs) == kSonicMenuActionCount);
    *input = menu_inputs[static_cast<size_t>(action)];
    return true;
}

bool runtime_menu_key_input(SDL_Scancode key, RecompRuntimeUiInput* input) {
    if (!input) return false;
    if (key == SDL_SCANCODE_ESCAPE) {
        *input = RECOMP_RUNTIME_UI_INPUT_TOGGLE;
        return true;
    }
    return sonic_menu_action_input(sonic_pc_menu_key_action(key), input);
}

bool runtime_menu_controller_input(SDL_GameControllerButton button,
                                   RecompRuntimeUiInput* input) {
    if (!input) return false;
    if (button == SDL_GAMEPAD_BUTTON_GUIDE) {
        *input = RECOMP_RUNTIME_UI_INPUT_TOGGLE;
        return true;
    }
    return sonic_menu_action_input(sonic_pc_menu_button_action(button), input);
}

bool sonic_has_tap_timing_bar(const uint32_t* screen) {
    // Tap draws two long white rails with a black inset on the play LCD.
    // Check the rails so the player can see progress again after Tap ends.
    for (const int x : {48, 96, 160, 208}) {
        const uint32_t top = screen[175 * kScreenWidth + x] & 0xffffffu;
        const uint32_t bottom = screen[184 * kScreenWidth + x] & 0xffffffu;
        const uint32_t inset = screen[176 * kScreenWidth + x] & 0xffffffu;
        if (top != bottom || top < 0xc0c0c0u ||
            top != (top & 0xffu) * 0x010101u || inset != 0)
            return false;
    }
    return true;
}

void sonic_draw_pc_settings_entry(SDL_Renderer* renderer, SDL_WindowID window,
                                  const SDL_Rect& screen) {
    const int width = std::min(screen.w - 8, 114);
    g_sonic_options_entry = {screen.x + (screen.w - width) / 2,
        screen.y + screen.h - 17, width, 14};
    g_sonic_options_window = window;
    const SDL_FRect rect{float(g_sonic_options_entry.x), float(g_sonic_options_entry.y),
                         float(width), 14};
    SDL_SetRenderDrawColor(renderer, 9, 44, 69, 255);
    SDL_RenderFillRect(renderer, &rect);
    SDL_SetRenderDrawColor(renderer, 231, 250, 255, 255);
    SDL_RenderDebugText(renderer, rect.x + 4, rect.y + 3,
                        sonic_text("R: PC Settings", "R: Opciones"));
}

// Sparse native LCD samples reject double images around moving objects
// without reading the full high-resolution frame back again.
struct SonicMotionRegion {
    static constexpr int columns = 16;
    static constexpr int rows = 12;
    static constexpr int samples = 16;
    SonicScreenRect rect{};
    std::array<uint32_t, columns * rows * samples> pixels{};
};

struct SonicWindowFrameHistory {
    SDL_Texture* images[4]{};
    std::array<std::array<SonicMotionRegion, 2>, 4> motion{};
    std::array<int, 4> geometry{};
    std::array<int, 4> pan_lcd{-1, -1, -1, -1};
    int shown = -1;
    int queued = -1;
    int following = -1;
    int write = 0;
    bool queued_blended = false;

    void reset() {
        shown = queued = following = -1;
        write = 0;
        queued_blended = false;
        pan_lcd.fill(-1);
    }
    void clear() {
        for (auto*& image : images) {
            if (image) SDL_DestroyTexture(image);
            image = nullptr;
        }
        geometry = {};
        reset();
    }
};

struct FrontendPresentation {
    bool separate = false;
    bool gl_top = false;
#if defined(NDS_HAVE_COMPUTE_RENDERER)
    void* pc_gl_context = nullptr;
#endif
    SDL_Window* windows[2]{};
    SDL_Renderer* renderers[2]{};
    SDL_Texture* textures[2]{};
    SDL_Texture* focus_panel{};
    SDL_Texture* map_guide{};
    std::vector<uint32_t> hd_2d_pixels;
    SDL_Texture* menu_foreground{};
    SDL_Texture* sample_targets[2]{};
    uint32_t window_ids[2]{};
    std::array<int, 2> monitor_lcds{0, 1};
    bool secondary_black = false;
    SonicWindowFrameHistory history[2];
    uint64_t history_due_ns = 0;
    uint64_t history_interval_ns = 0;
    bool history_blends = false;
    bool history_blend_next = false;
    bool history_blend_secondary = false;

    uint32_t touch_window_id() const {
        if (!separate || monitor_lcds[1] == 1) return window_ids[1];
        return monitor_lcds[0] == 1 ? window_ids[0] : 0;
    }
    int screen_widths[2]{kScreenWidth, kScreenWidth};
    int canvas_width = kScreenWidth;
    int configured_sample_scale = 1;
    int sample_scale = 1;
    int sonic_logical_width = kScreenWidth;
    int sonic_logical_height = 384;
    bool sonic_fills_output = false;
    SDL_Texture* edge_textures[2]{};
    bool edge_ready[2]{};
    SDL_Texture* raster_textures[2]{};
    std::array<std::array<int, 2>, 2> raster_sizes{};
    bool raster_ready[2]{};
    bool raster_failure_logged = false;
    bool raster_success_logged = false;
    int pc_raster_preset = 0;
    int opening_portrait_side = 0;
    int pc_requested_raster = 0;
    uint8_t pc_governor_stage = 0;
    std::vector<uint32_t> edge_pixels;
    struct {
        std::vector<uint32_t> pixels;
        int lcd = -1;
        unsigned frame = 0;
        unsigned duration = 0;
        float source = 0.f;
        float position = 0.f;
        float target = 0.f;
    } camera_transition;
};

// docs/frame_interpolation.md, MVP blend mode. Holds the previous DS frame's
// post-compositor ARGB pixels per screen plus the scratch the blend is built
// into. These are copies taken after composition, so nothing the guest can
// observe is involved and no scheduler work is attached to them.
struct FrameBlendCache {
    std::vector<uint32_t> previous[2];
    std::vector<uint32_t> blended[2];
    int widths[2]{0, 0};
    unsigned lcd_mask = 0;
};

// 50/50 per-channel average, the alpha 0.5 midpoint the 120 Hz target wants.
// The low bit of each channel is dropped rather than rounded (invisible at 8
// bits, one pass of cheap word arithmetic over ~100k pixels), and the alpha
// byte is carried straight from the current frame so a blended upload is
// byte-compatible with the real uploads either side of it.
void blend_half(const uint32_t* previous, const uint32_t* current,
                uint32_t* out, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        out[i] = (current[i] & 0xFF000000u) |
                 (((previous[i] >> 1) & 0x007F7F7Fu) +
                  ((current[i] >> 1) & 0x007F7F7Fu));
    }
}

void cache_presented_frame(FrameBlendCache& cache, int screen,
                           const uint32_t* pixels, int width) {
    const size_t count = static_cast<size_t>(width) * kScreenHeight;
    if (cache.widths[screen] != width) {
        cache.widths[screen] = width;
        cache.previous[screen].assign(count, 0u);
        cache.blended[screen].assign(count, 0u);
    }
    std::memcpy(cache.previous[screen].data(), pixels,
                count * sizeof(uint32_t));
}

#if !defined(NDS_HAVE_SDL3)
uint32_t fullscreen_flags(NdsFullscreenMode mode) {
    switch (mode) {
        case NdsFullscreenMode::Borderless:
            return SDL_WINDOW_FULLSCREEN_DESKTOP;
        case NdsFullscreenMode::Exclusive:
            return static_cast<uint32_t>(SDL_WINDOW_FULLSCREEN);
        default:
            return 0;
    }
}
#endif

void destroy_presentation(FrontendPresentation& presentation) {
    if (presentation.focus_panel) SDL_DestroyTexture(presentation.focus_panel);
    presentation.focus_panel = nullptr;
    if (presentation.map_guide) SDL_DestroyTexture(presentation.map_guide);
    presentation.map_guide = nullptr;
    if (presentation.menu_foreground) SDL_DestroyTexture(presentation.menu_foreground);
    presentation.menu_foreground = nullptr;
    for (auto& history : presentation.history) history.clear();
    for (auto*& texture : presentation.raster_textures) {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    for (auto*& texture : presentation.edge_textures) {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    for (SDL_Texture*& texture : presentation.sample_targets) {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    for (SDL_Texture*& texture : presentation.textures) {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    if (presentation.separate && presentation.renderers[1])
        SDL_DestroyRenderer(presentation.renderers[1]);
    if (presentation.renderers[0])
        SDL_DestroyRenderer(presentation.renderers[0]);
    presentation.renderers[0] = nullptr;
    presentation.renderers[1] = nullptr;
    if (presentation.separate && presentation.windows[1])
        SDL_DestroyWindow(presentation.windows[1]);
    if (presentation.windows[0])
        SDL_DestroyWindow(presentation.windows[0]);
    presentation.windows[0] = nullptr;
    presentation.windows[1] = nullptr;
}

SDL_Renderer* create_renderer(SDL_Window* window, [[maybe_unused]] bool prefer_gl = false) {
#if defined(NDS_HAVE_SDL3)
    // Driver order is NOT left to SDL3's default here. SDL3 orders its Windows
    // render drivers direct3d11 first; SDL2 ordered direct3d (D3D9) first, and
    // every release through v0.5.2 was tuned against that. Measured on this
    // workstation over 600 presented frames of the direct-boot soak:
    //
    //   SDL2 (D3D9)      swap 0.147 s   0.25 ms/frame
    //   SDL3 direct3d    swap 0.175 s   0.29 ms/frame
    //   SDL3 direct3d11  swap 2.219 s   3.70 ms/frame   <- SDL3's default
    //   SDL3 direct3d12  swap 2.639 s   4.40 ms/frame
    //
    // The cost is not vsync (SDL_RENDER_VSYNC=0 and =1 measure the same); it is
    // intrinsic to the D3D11 present path. This frontend's pacing clock is the
    // audio queue, so a multi-millisecond present is taken straight out of the
    // frame budget and surfaces as audio underruns -- SDL3-on-D3D11 underran a
    // 2,400-frame soak that SDL2 and SDL3-on-D3D9 both complete clean.
    //
    // So: ask for the driver SDL2 would have picked, and fall through to SDL3's
    // own choice wherever it does not exist (Linux, macOS), then to software.
    // NDS_SDL_RENDER_DRIVER forces a specific driver for diagnosis.
    SDL_Renderer* renderer = nullptr;
    if (const char* forced = std::getenv("NDS_SDL_RENDER_DRIVER")) {
        if (forced[0] != '\0') {
            renderer = SDL_CreateRenderer(window, forced);
            if (!renderer)
                std::fprintf(stderr,
                    "[sdl] render driver '%s' unavailable: %s\n",
                    forced, SDL_GetError());
        }
    }
    if (!renderer && prefer_gl) renderer = SDL_CreateRenderer(window, "opengl");
#if defined(_WIN32)
    // Keep the measured low-cost legacy presenter at standard rates. On
    // high-refresh displays, DXGI flip presentation avoids the compositor
    // copy that dropped scheduled D3D9 presents on this path.
    if (!renderer && g_sonic_pc.frame_rate >= 2)
        renderer = SDL_CreateRenderer(window, "direct3d11");
#endif
    if (!renderer) renderer = SDL_CreateRenderer(window, "direct3d");
    if (!renderer) renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer)
        renderer = SDL_CreateRenderer(window, "software");
    if (renderer) {
        const char* name = SDL_GetRendererName(renderer);
        std::fprintf(stderr, "[sdl] render driver: %s\n",
                     name ? name : "(unknown)");
        if (g_sonic_pc.vsync && !SDL_SetRenderVSync(renderer, 1))
            std::fprintf(stderr, "[sdl] Saved V-Sync unavailable: %s\n", SDL_GetError());
    }
#else
    SDL_Renderer* renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE);
    if (!renderer)
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
#endif
    return renderer;
}

#if defined(NDS_HAVE_SDL3)
bool sonic_apply_vsync(FrontendPresentation& presentation, bool enabled) {
    std::array<int, 2> previous{};
    const int count = presentation.separate ? 2 : 1;
    for (int screen = 0; screen < count; ++screen) {
        if (!presentation.renderers[screen] ||
            !SDL_GetRenderVSync(presentation.renderers[screen], &previous[screen])) return false;
    }
    const int interval = enabled ? 1 : 0;
    for (int screen = 0; screen < count; ++screen) {
        if (previous[screen] == interval || SDL_SetRenderVSync(presentation.renderers[screen], interval))
            continue;
        for (int restore = 0; restore < screen; ++restore) {
            if (previous[restore] != interval)
                SDL_SetRenderVSync(presentation.renderers[restore], previous[restore]);
        }
        return false;
    }
    return true;
}
#endif

SDL_Window* create_window(const char* title, int x, int y, int w, int h,
                          uint64_t flags) {
#if defined(NDS_HAVE_SDL3)
    SDL_Window* window = SDL_CreateWindow(
        title, w, h, static_cast<SDL_WindowFlags>(flags));
    if (window)
        SDL_SetWindowPosition(window, x, y);
    return window;
#else
    return SDL_CreateWindow(title, x, y, w, h, static_cast<uint32_t>(flags));
#endif
}

bool set_window_fullscreen(SDL_Window* window, NdsFullscreenMode mode) {
#if defined(NDS_HAVE_SDL3)
    if(mode==NdsFullscreenMode::Off)return SDL_SetWindowFullscreen(window,false);
    if(mode==NdsFullscreenMode::Borderless){
        if(!SDL_SetWindowFullscreenMode(window,nullptr))return false;
        return SDL_SetWindowFullscreen(window,true);
    }
    int width,height;sonic_pc_window_pixels(width,height);
    SDL_DisplayMode desired{};
    const auto display=SDL_GetDisplayForWindow(window);
    if(g_sonic_pc.resolution==0){
        const auto* desktop=SDL_GetDesktopDisplayMode(display);
        if(!desktop)return false;
        width=desktop->w;height=desktop->h;
    }
    int count=0;
    auto** modes=SDL_GetFullscreenDisplayModes(display,&count);
    bool found=false;
    if(modes){
        for(int i=0;i<count;++i){
            const auto* m=modes[i];
            if(m->w==width && m->h==height && (!found || m->refresh_rate>desired.refresh_rate)){
                desired=*m;found=true;
            }
        }
        SDL_free(modes);
    }
    if(!found){SDL_SetError("Resolucion exclusiva %dx%d no disponible",width,height);return false;}
    if(!SDL_SetWindowFullscreen(window,false))return false;
    if(!SDL_SetWindowFullscreenMode(window,&desired))return false;
    return SDL_SetWindowFullscreen(window,true);
#else
    return SDL_SetWindowFullscreen(window, fullscreen_flags(mode)) == 0;
#endif
}

bool set_render_logical_size(SDL_Renderer* renderer, int width, int height,
                             bool fill_output = false) {
#if defined(NDS_HAVE_SDL3)
    return SDL_SetRenderLogicalPresentation(
        renderer, width, height, fill_output
            ? SDL_LOGICAL_PRESENTATION_STRETCH : SDL_LOGICAL_PRESENTATION_LETTERBOX);
#else
    return SDL_RenderSetLogicalSize(renderer, width, height) == 0;
#endif
}

// Current refresh rate of the display the window sits on, in whole Hz, or 0
// when SDL cannot answer (SDL_GetError() then carries the reason). The frame
// interpolation gate is the only consumer: it refuses to insert a synthetic
// present unless the panel is comfortably above 60 Hz.
int window_refresh_hz(SDL_Window* window) {
#if defined(NDS_HAVE_SDL3)
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
    if (display == 0) return 0;
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(display);
    if (!mode) return 0;
    // SDL3 reports refresh_rate as a float (e.g. 164.998); round to the
    // nearest whole Hz so the >= comparison against the integer gate behaves
    // the same as SDL2's integer report.
    return static_cast<int>(std::lround(mode->refresh_rate));
#else
    const int display_index = SDL_GetWindowDisplayIndex(window);
    if (display_index < 0) return 0;
    SDL_DisplayMode mode{};
    if (SDL_GetCurrentDisplayMode(display_index, &mode) != 0) return 0;
    return mode.refresh_rate;
#endif
}

void convert_mouse_event_to_logical_coordinates(
    SDL_Event& event, const FrontendPresentation& presentation) {
#if defined(NDS_HAVE_SDL3)
    auto renderer_for_window = [&](uint32_t window_id) -> SDL_Renderer* {
        for (int screen = 0; screen < 2; ++screen) {
            if (window_id == presentation.window_ids[screen])
                return presentation.renderers[screen];
        }
        return nullptr;
    };
    if (event.type == SDL_MOUSEBUTTONDOWN ||
        event.type == SDL_MOUSEBUTTONUP) {
        if (SDL_Renderer* renderer =
                renderer_for_window(event.button.windowID)) {
            float x = event.button.x;
            float y = event.button.y;
            if (SDL_RenderCoordinatesFromWindow(
                    renderer, event.button.x, event.button.y, &x, &y)) {
                event.button.x = x;
                event.button.y = y;
            }
        }
    } else if (event.type == SDL_MOUSEMOTION) {
        if (SDL_Renderer* renderer =
                renderer_for_window(event.motion.windowID)) {
            float x = event.motion.x;
            float y = event.motion.y;
            if (SDL_RenderCoordinatesFromWindow(
                    renderer, event.motion.x, event.motion.y, &x, &y)) {
                event.motion.x = x;
                event.motion.y = y;
            }
        }
    }
#else
    (void)event;
    (void)presentation;
#endif
}

bool set_texture_scale_nearest(SDL_Texture* texture) {
#if defined(NDS_HAVE_SDL3)
    return SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
#else
    return SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest) == 0;
#endif
}

void render_texture(SDL_Renderer* renderer, SDL_Texture* texture,
                    const SDL_Rect* destination) {
#if defined(NDS_HAVE_SDL3)
    SDL_FRect dst{};
    const SDL_FRect* dst_ptr = nullptr;
    if (destination) {
        dst.x = static_cast<float>(destination->x);
        dst.y = static_cast<float>(destination->y);
        dst.w = static_cast<float>(destination->w);
        dst.h = static_cast<float>(destination->h);
        dst_ptr = &dst;
    }
    SDL_RenderTexture(renderer, texture, nullptr, dst_ptr);
#else
    SDL_RenderCopy(renderer, texture, nullptr, destination);
#endif
}

void render_line(SDL_Renderer* renderer, int x1, int y1, int x2, int y2) {
#if defined(NDS_HAVE_SDL3)
    SDL_RenderLine(renderer, static_cast<float>(x1), static_cast<float>(y1),
                   static_cast<float>(x2), static_cast<float>(y2));
#else
    SDL_RenderDrawLine(renderer, x1, y1, x2, y2);
#endif
}

void fill_rect(SDL_Renderer* renderer, const SDL_Rect& rect) {
#if defined(NDS_HAVE_SDL3)
    const SDL_FRect frect{static_cast<float>(rect.x),
                          static_cast<float>(rect.y),
                          static_cast<float>(rect.w),
                          static_cast<float>(rect.h)};
    SDL_RenderFillRect(renderer, &frect);
#else
    SDL_RenderFillRect(renderer, &rect);
#endif
}

const char* notice_glyph(char ch) {
    switch (static_cast<char>(std::toupper(static_cast<unsigned char>(ch)))) {
        case 'A': return "01110100011000111111100011000110001";
        case 'B': return "11110100011000111110100011000111110";
        case 'C': return "01111100001000010000100001000001111";
        case 'D': return "11110100011000110001100011000111110";
        case 'E': return "11111100001000011110100001000011111";
        case 'F': return "11111100001000011110100001000010000";
        case 'G': return "01111100001000010111100011000101111";
        case 'H': return "10001100011000111111100011000110001";
        case 'I': return "11111001000010000100001000010011111";
        case 'J': return "00111000100001000010100101001001100";
        case 'K': return "10001100101010011000101001001010001";
        case 'L': return "10000100001000010000100001000011111";
        case 'M': return "10001110111010110101100011000110001";
        case 'N': return "10001110011010110011100011000110001";
        case 'O': return "01110100011000110001100011000101110";
        case 'P': return "11110100011000111110100001000010000";
        case 'Q': return "01110100011000110001101011001001101";
        case 'R': return "11110100011000111110101001001010001";
        case 'S': return "01111100001000001110000010000111110";
        case 'T': return "11111001000010000100001000010000100";
        case 'U': return "10001100011000110001100011000101110";
        case 'V': return "10001100011000110001100010101000100";
        case 'W': return "10001100011000110101101011101110001";
        case 'X': return "10001100010101000100010101000110001";
        case 'Y': return "10001100010101000100001000010000100";
        case 'Z': return "11111000010001000100010001000011111";
        case '0': return "01110100011001110101110011000101110";
        case '1': return "00100011000010000100001000010001110";
        case '2': return "01110100010000100010001000100011111";
        case '3': return "11110000010000101110000010000111110";
        case '4': return "00010001100101010010111110001000010";
        case '5': return "11111100001000011110000010000111110";
        case '6': return "01110100001000011110100011000101110";
        case '7': return "11111000010001000100010000100001000";
        case '8': return "01110100011000101110100011000101110";
        case '9': return "01110100011000101111000010000101110";
        case ':': return "00000001000010000000001000010000000";
        case '.': return "00000000000000000000000000010000100";
        case '-': return "00000000000000011111000000000000000";
        case '/': return "00001000100001000100010001000010000";
        case '(': return "00010001000100001000010000010000010";
        case ')': return "01000001000001000010000100010001000";
        case '_': return "00000000000000000000000000000011111";
        case ' ': return "00000000000000000000000000000000000";
        default:  return "01110000010001000100001000000000100";
    }
}

void draw_savestate_notice(SDL_Renderer* renderer,
                           const SDL_Rect& screen,
                           const char* text) {
    if (!renderer || !text || !*text) return;
    constexpr int kColumns = 40;
    constexpr int kRows = 5;
    constexpr int kGlyphWidth = 6;
    constexpr int kGlyphHeight = 8;
    const SDL_Rect background{screen.x + 5,
                              screen.y + screen.h - kRows * kGlyphHeight - 5,
                              kColumns * kGlyphWidth + 6,
                              kRows * kGlyphHeight + 4};
    SDL_SetRenderDrawColor(renderer, 10, 10, 10, 255);
    fill_rect(renderer, background);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    int row = 0;
    int column = 0;
    for (const char* p = text; *p && row < kRows; ++p) {
        if (*p == '\n' || column == kColumns) {
            ++row;
            column = 0;
            if (*p == '\n') continue;
            if (row >= kRows) break;
        }
        const char* glyph = notice_glyph(*p);
        for (int gy = 0; gy < 7; ++gy) {
            for (int gx = 0; gx < 5; ++gx) {
                if (glyph[gy * 5 + gx] != '1') continue;
                const SDL_Rect pixel{
                    background.x + 3 + column * kGlyphWidth + gx,
                    background.y + 2 + row * kGlyphHeight + gy, 1, 1};
                fill_rect(renderer, pixel);
            }
        }
        ++column;
    }
}

bool create_presentation(const NdsFrontendOptions& options,
                         FrontendPresentation& presentation,
                         bool allow_gl_top = true) {
    presentation.separate =
        options.screen_layout == NdsScreenLayout::Separate;
#if defined(NDS_HAVE_COMPUTE_RENDERER)
    const char* direct_selection =
        std::getenv("NDS_COMPUTE_DIRECT_PRESENT");
    const bool direct_enabled =
        !direct_selection || !*direct_selection ||
        std::strcmp(direct_selection, "1") == 0;
    const bool direct_top_requested =
        (options.adaptive_screens & NDS_ADAPTIVE_TOP) != 0u ||
        options.internal_resolution > 1u;
    presentation.gl_top = presentation.separate &&
        allow_gl_top &&
        direct_top_requested &&
        nds_gpu3d_renderer_prefers_compute() &&
        direct_enabled;
#endif
    const int aa_scale = options.antialiasing >= 8 ? 4 :
                         options.antialiasing >= 4 ? 3 :
                         options.antialiasing >= 2 ? 2 : 1;
    presentation.configured_sample_scale =
        std::max<int>(options.supersampling, aa_scale);
    presentation.sample_scale = presentation.configured_sample_scale;
    for (int screen = 0; screen < 2; ++screen) {
        const uint8_t bit = static_cast<uint8_t>(1u << screen);
        if ((options.adaptive_screens & bit) &&
            (options.adaptive_supported & bit)) {
            presentation.screen_widths[screen] =
                options.adaptive_max_width[screen];
        }
    }
    presentation.canvas_width = std::max(
        presentation.screen_widths[0],
        presentation.screen_widths[1]);
    const int first_height = presentation.separate
        ? kScreenHeight * kWindowScale
        : kScreenHeight * 2 * kWindowScale;
    const uint64_t top_window_flags =
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
        (presentation.gl_top
             ? static_cast<uint64_t>(SDL_WINDOW_OPENGL) : 0u);
    presentation.windows[0] = create_window(
        presentation.separate ? "Sonic Rush - Primary Display"
                               : "Sonic Rush",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        (presentation.separate ? presentation.screen_widths[0]
                               : presentation.canvas_width) * kWindowScale,
        first_height,
        top_window_flags);
    if (!presentation.windows[0]) {
        std::fprintf(stderr, "[sdl] window failed: %s\n", SDL_GetError());
        return false;
    }
    if (!presentation.gl_top) {
        // Keep the SDL compositor and the high-resolution 3D renderer on
        // independent presentation surfaces in widescreen.
        const bool prefer_gl = !presentation.separate && g_sonic_pc.internal_resolution == 7 &&
            g_sonic_active_aspect_mode == 0 && std::getenv("NDS_PC_RASTER_CPU_COPY") == nullptr;
        presentation.renderers[0] = create_renderer(presentation.windows[0], prefer_gl);
#if defined(NDS_HAVE_COMPUTE_RENDERER) && defined(NDS_HAVE_SDL3)
        if (prefer_gl && presentation.renderers[0] &&
            std::strcmp(SDL_GetRendererName(presentation.renderers[0]), "opengl") == 0)
            presentation.pc_gl_context = SDL_GL_GetCurrentContext();
#endif
        if (!presentation.renderers[0]) {
            std::fprintf(stderr, "[sdl] renderer failed: %s\n", SDL_GetError());
            destroy_presentation(presentation);
            return false;
        }
    }

    if (presentation.separate) {
        int top_x = 0;
        int top_y = 0;
        SDL_GetWindowPosition(presentation.windows[0], &top_x, &top_y);
        presentation.windows[1] = create_window(
            "Sonic Rush - Secondary Display",
            top_x + presentation.screen_widths[0] * kWindowScale + 32,
            top_y,
            presentation.screen_widths[1] * kWindowScale,
            kScreenHeight * kWindowScale,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!presentation.windows[1]) {
            std::fprintf(stderr, "[sdl] bottom window failed: %s\n",
                         SDL_GetError());
            destroy_presentation(presentation);
            return false;
        }
        presentation.renderers[1] =
            create_renderer(presentation.windows[1]);
        if (!presentation.renderers[1]) {
            std::fprintf(stderr, "[sdl] bottom renderer failed: %s\n",
                         SDL_GetError());
            destroy_presentation(presentation);
            return false;
        }
    } else {
        presentation.windows[1] = presentation.windows[0];
        presentation.renderers[1] = presentation.renderers[0];
    }

    // Fullscreen is applied only after both separate-layout windows have their
    // final placement. The primary combined/top window is deliberately the
    // sole target so the separate touch window remains usable.
    if (!set_window_fullscreen(presentation.windows[0], options.fullscreen)) {
        std::fprintf(stderr, "[sdl] fullscreen (%s) failed: %s\n",
                     nds_fullscreen_mode_name(options.fullscreen),
                     SDL_GetError());
        destroy_presentation(presentation);
        return false;
    }

    for (int screen = 0; screen < 2; ++screen) {
        if (screen == 0 && presentation.gl_top) {
            presentation.window_ids[screen] =
                SDL_GetWindowID(presentation.windows[screen]);
            continue;
        }
        const int logical_height =
            !presentation.separate && screen == 0
                ? kScreenHeight * 2 : kScreenHeight;
        if (screen == 0 || presentation.separate) {
            set_render_logical_size(
                presentation.renderers[screen],
                presentation.separate
                    ? presentation.screen_widths[screen]
                    : presentation.canvas_width,
                logical_height);
#if !defined(NDS_HAVE_SDL3)
            SDL_RenderSetIntegerScale(presentation.renderers[screen],
                                      SDL_TRUE);
#endif
        }
        presentation.textures[screen] = SDL_CreateTexture(
            presentation.renderers[screen], SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,
            presentation.screen_widths[screen], kScreenHeight);
        if (!presentation.textures[screen]) {
            std::fprintf(stderr, "[sdl] texture failed: %s\n",
                         SDL_GetError());
            destroy_presentation(presentation);
            return false;
        }
        if (!set_texture_scale_nearest(presentation.textures[screen])) {
            std::fprintf(stderr, "[sdl] texture scale mode failed: %s\n",
                         SDL_GetError());
            destroy_presentation(presentation);
            return false;
        }
        if (presentation.sample_scale > 1) {
            presentation.sample_targets[screen] = SDL_CreateTexture(
                presentation.renderers[screen], SDL_PIXELFORMAT_ARGB8888,
                SDL_TEXTUREACCESS_TARGET,
                presentation.screen_widths[screen] *
                    presentation.sample_scale,
                kScreenHeight * presentation.sample_scale);
            if (!presentation.sample_targets[screen]) {
                std::fprintf(stderr,
                             "[sdl] supersample target failed: %s\n",
                             SDL_GetError());
                destroy_presentation(presentation);
                return false;
            }
            if (!set_texture_scale_nearest(
                    presentation.sample_targets[screen])) {
                std::fprintf(
                    stderr,
                    "[sdl] supersample target scale mode failed: %s\n",
                    SDL_GetError());
                destroy_presentation(presentation);
                return false;
            }
        }
        presentation.window_ids[screen] =
            SDL_GetWindowID(presentation.windows[screen]);
    }
    return true;
}

#include "sonic_pc_video.inc"
#include "sonic_focus_panel.h"

void render_screen(FrontendPresentation& presentation, int screen,
                   const SDL_Rect& destination) {
    SDL_Renderer* renderer = presentation.renderers[screen];
    if (presentation.raster_ready[screen]) {
        render_texture(renderer, presentation.raster_textures[screen], &destination);
        return;
    }
    SDL_Texture* source = presentation.edge_ready[screen]
        ? presentation.edge_textures[screen] : presentation.textures[screen];
    if (presentation.sample_scale > 1 && presentation.sample_targets[screen]) {
        SDL_SetRenderTarget(renderer, presentation.sample_targets[screen]);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        render_texture(renderer, source, nullptr);
        SDL_SetRenderTarget(renderer, nullptr);
        source = presentation.sample_targets[screen];
    }
    render_texture(renderer, source, &destination);
}

struct PresentationTicks {
    uint64_t upload = 0;
    uint64_t draw = 0;
    uint64_t swap = 0;
    bool ok = true;
    unsigned native_presents = 0;
    unsigned blended_presents = 0;
    unsigned repeated_presents = 0;
};

// All-or-nothing. The only fallible step is the renderer rebuild, so it runs
// FIRST and nothing else is touched until it has succeeded: a failed apply
// leaves the readback latency, the sample scale and the HD emit flag exactly
// as the currently installed stage left them, so the caller can report the
// stage that is actually running.
bool apply_performance_governor_stage(
        const NdsFrontendOptions& options,
        FrontendPresentation& presentation,
        uint8_t stage, bool severe_pressure = false) {
    const uint8_t target_scale =
        stage >= 2u ? 1u : options.internal_resolution;
    const bool widescreen = g_sonic_pc.screen_mode && g_sonic_active_aspect_mode != 0 &&
        !presentation.separate && !presentation.gl_top;
    if (presentation.pc_requested_raster) {
        // Stage 1 trims the display transfer only. Stage 2 lowers the 3D
        // workload too, including when the request was already 720p.
        const bool native_fallback = widescreen && stage >= 2u &&
            (severe_pressure || presentation.pc_raster_preset == 0);
        const int cap = !widescreen ? kSonic720pPreset :
            presentation.pc_requested_raster > kSonic720pPreset
                ? kSonic720pPreset : kSonic720pPreset - 1;
        const int wanted = stage < 2u ? presentation.pc_requested_raster :
            native_fallback ? 0 : std::min(presentation.pc_requested_raster, cap);
        if (wanted != presentation.pc_raster_preset) {
            if (!sonic_apply_internal_resolution(wanted, presentation.pc_raster_preset, presentation))
                return false;
            presentation.pc_raster_preset = wanted;
            presentation.raster_success_logged = false;
            presentation.raster_failure_logged = false;
        }
    } else if (!nds_gpu3d_set_runtime_internal_scale(target_scale)) {
        std::fprintf(stderr,
                     "[governor] could not apply internal scale %u\n",
                     static_cast<unsigned>(target_scale));
        return false;
    }
    presentation.pc_governor_stage = stage;
    // The expanded tile and object planes must use the same 3D frame.
    nds_gpu3d_set_display_readback_latency(stage >= 1u && !widescreen);
    presentation.sample_scale =
        stage >= 2u ? 1 : presentation.configured_sample_scale;
    nds_gpu2d_set_hd_emit(target_scale > 1u && presentation.gl_top);
    return true;
}

void draw_virtual_stylus(SDL_Renderer* renderer, const SDL_Rect& destination,
                         float stylus_x, float stylus_y) {
    const int x = destination.x + static_cast<int>(
        std::lround(stylus_x * destination.w / 256.0f));
    const int y = destination.y + static_cast<int>(
        std::lround(stylus_y * destination.h / 192.0f));

    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    render_line(renderer, x - 5, y, x - 2, y);
    render_line(renderer, x + 2, y, x + 5, y);
    render_line(renderer, x, y - 5, x, y - 2);
    render_line(renderer, x, y + 2, x, y + 5);
}

void wait_for_presentation(uint64_t deadline_ns) {
    if (!deadline_ns) return;
    const uint64_t now_ns = SDL_GetTicksNS();
    if (deadline_ns <= now_ns) return;
    const uint64_t remaining = deadline_ns - now_ns;
#if defined(_WIN32) && defined(NDS_HAVE_SDL3)
    // Windows can overshoot the final short SDL wait by most of a
    // millisecond. Sleep through the bulk of the wait and reserve at most
    // one millisecond for the final deadline on the monotonic clock.
    constexpr uint64_t timer_guard_ns = SDL_NS_PER_MS;
    if (remaining > timer_guard_ns)
        SDL_DelayPrecise(remaining - timer_guard_ns);
    while (SDL_GetTicksNS() < deadline_ns) SDL_CPUPauseInstruction();
#else
    SDL_DelayPrecise(remaining);
#endif
}

// Opt-in diagnostic timestamps for successful primary-display submissions.
constexpr uint64_t kSonic120HzIntervalNs = 1'000'000'000ull / 120u;
// The renderer submits on the same thread as the guest. During active
// work, reserve only enough lead to queue the cached image. When idle we
// can prepare the image earlier and sleep through the available headroom.
constexpr uint64_t kSonicActivePresentLeadNs = 150'000;
constexpr uint64_t kSonicIdlePresentLeadNs = 1'000'000;

enum class SonicPresentType { Native, Blended, Repeated };
enum class SonicPresentSegment { Startup, Menu, Settings, Gameplay, Transition };
struct SonicPresentSample {
    uint64_t deadline;
    uint64_t start;
    uint64_t finish;
    SonicPresentType type;
    SonicPresentSegment segment;
    SonicScene scene;
    uint64_t guest_frame;
};

const char* sonic_present_trace_path = nullptr;
std::array<SonicPresentSample, 8192> sonic_present_samples{};
size_t sonic_present_sample_count = 0;
SonicPresentSegment sonic_present_segment = SonicPresentSegment::Startup;
SonicScene sonic_present_scene = SonicScene::Other;
uint64_t sonic_present_guest_frame = 0;

SonicPresentSegment sonic_classify_present(SonicScene scene, bool settings, bool player) {
    if (settings) return SonicPresentSegment::Settings;
    switch (scene) {
    case SonicScene::PublisherSplash:
    case SonicScene::OpeningAnimation:
    case SonicScene::TitleScreen:
        return SonicPresentSegment::Startup;
    case SonicScene::MainMenu:
    case SonicScene::Options:
    case SonicScene::CharacterSelect:
    case SonicScene::Selection:
    case SonicScene::ZoneMap:
    case SonicScene::ZoneActSelect:
    case SonicScene::ZoneDialog:
        return SonicPresentSegment::Menu;
    default:
        if (player) return SonicPresentSegment::Gameplay;
        return scene == SonicScene::Other && sonic_present_guest_frame < 180
            ? SonicPresentSegment::Startup : SonicPresentSegment::Transition;
    }
}

void sonic_trace_startup(const char* phase, uint64_t start_ns) {
    if (!sonic_present_trace_path) return;
    std::fprintf(stderr, "[sonic-startup] %s %.3f ms\n", phase,
                 static_cast<double>(SDL_GetTicksNS() - start_ns) / 1e6);
}

bool sonic_present(SDL_Renderer* renderer, int window, uint64_t deadline_ns,
                   SonicPresentType type) {
    const bool trace = sonic_present_trace_path && window == 0;
    const uint64_t start = trace ? SDL_GetTicksNS() : 0;
#if defined(NDS_HAVE_SDL3)
    const bool presented = SDL_RenderPresent(renderer);
#else
    SDL_RenderPresent(renderer);
    const bool presented = true;
#endif
    if (trace && presented) {
        sonic_present_samples[sonic_present_sample_count++ % sonic_present_samples.size()] =
            {deadline_ns, start, SDL_GetTicksNS(), type, sonic_present_segment,
             sonic_present_scene, sonic_present_guest_frame};
    }
    return presented;
}

void sonic_write_present_trace() {
    if (!sonic_present_trace_path) return;
    FILE* file = std::fopen(sonic_present_trace_path, "w");
    if (!file) return;
    std::fputs("deadline_ns,submit_start_ns,submit_end_ns,type,segment,scene,guest_frame\n", file);
    const size_t count = std::min(sonic_present_sample_count, sonic_present_samples.size());
    for (size_t i = sonic_present_sample_count - count; i < sonic_present_sample_count; ++i) {
        const auto& sample = sonic_present_samples[i % sonic_present_samples.size()];
        constexpr const char* segments[] = {"startup", "menu", "settings", "gameplay", "transition"};
        std::fprintf(file, "%llu,%llu,%llu,%d,%s,%d,%llu\n",
            static_cast<unsigned long long>(sample.deadline),
            static_cast<unsigned long long>(sample.start),
            static_cast<unsigned long long>(sample.finish),
            static_cast<int>(sample.type), segments[static_cast<unsigned>(sample.segment)],
            static_cast<int>(sample.scene), static_cast<unsigned long long>(sample.guest_frame));
    }
    std::fclose(file);
}

// At 120 Hz, hold one completed frame so the midpoint is already available
// while the next guest frame is being emulated. Textures stay on the SDL GPU.
void sonic_reset_history(FrontendPresentation& p) {
    for (auto& history : p.history) history.reset();
    p.history_due_ns = 0;
}

bool sonic_begin_history(FrontendPresentation& p, int window,
                         const SonicScreenLayout& layout) {
#if defined(NDS_HAVE_SDL3)
    auto* renderer = p.renderers[window];
    auto& history = p.history[window];
    SDL_FRect viewport{};
    if (!SDL_GetRenderLogicalPresentationRect(renderer, &viewport) ||
        viewport.w < 1 || viewport.h < 1) {
        history.reset();
        return false;
    }
    const int width = static_cast<int>(std::ceil(viewport.w));
    const int height = static_cast<int>(std::ceil(viewport.h));
    const std::array geometry{width, height, layout.width, layout.height};
    if (history.geometry != geometry) {
        if (history.geometry[0] != width || history.geometry[1] != height) {
            history.clear();
            for (auto*& image : history.images) {
                image = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                          SDL_TEXTUREACCESS_TARGET, width, height);
                if (!image) {
                    history.clear();
                    return false;
                }
                SDL_SetTextureScaleMode(image, SDL_SCALEMODE_NEAREST);
                SDL_SetTextureBlendMode(image, SDL_BLENDMODE_NONE);
            }
        }
        history.geometry = geometry;
        history.reset();
    }
    if (SDL_SetRenderTarget(renderer, history.images[history.write]) &&
        set_render_logical_size(renderer, layout.width, layout.height, true))
        return true;
    SDL_SetRenderTarget(renderer, nullptr);
    history.reset();
#else
    (void)p;
    (void)window;
    (void)layout;
#endif
    return false;
}

void sonic_sample_motion(SonicMotionRegion& region, const SonicScreenRect& rect,
                         const uint32_t* pixels, int width) {
    region.rect = rect;
    if (!rect.w || !rect.h) return;
    constexpr int step = 4;
    size_t i = 0;
    for (int row = 0; row < SonicMotionRegion::rows; ++row) {
        for (int col = 0; col < SonicMotionRegion::columns; ++col) {
            for (int y = 0; y < step; ++y) {
                const int py = (2 * (row * step + y) + 1) * kScreenHeight /
                               (2 * SonicMotionRegion::rows * step);
                for (int x = 0; x < step; ++x) {
                    const int px = (2 * (col * step + x) + 1) * width /
                                   (2 * SonicMotionRegion::columns * step);
                    region.pixels[i++] = pixels[py * width + px];
                }
            }
        }
    }
}

#if defined(NDS_HAVE_SDL3)
bool sonic_blend_regions(SDL_Renderer* renderer, SDL_Texture* next,
                         const SonicWindowFrameHistory& history, int frame, int blend) {
    constexpr int cols = SonicMotionRegion::columns;
    constexpr int rows = SonicMotionRegion::rows;
    constexpr int samples = SonicMotionRegion::samples;
    constexpr SDL_FColor alpha{1.f, 1.f, 1.f, 0.5f};
    std::array<SDL_Vertex, 2 * rows * ((cols + 1) / 2) * 6> vertices;
    size_t count = 0;
    for (int region = 0; region < 2; ++region) {
        const auto& old_image = history.motion[frame][region];
        const auto& new_image = history.motion[blend][region];
        const auto& a = old_image.rect;
        const auto& b = new_image.rect;
        if (!a.w || !b.w || a.x != b.x || a.y != b.y || a.w != b.w || a.h != b.h)
            continue;
        for (int row = 0; row < rows; ++row) {
            auto stable = [&](int col) {
                int changed = 0;
                const size_t start = (row * cols + col) * samples;
                for (int k = 0; k < samples; ++k) {
                    const uint32_t old_pixel = old_image.pixels[start + k];
                    const uint32_t new_pixel = new_image.pixels[start + k];
                    int difference = 0;
                    for (int shift = 0; shift <= 16; shift += 8)
                        difference += std::abs(int((old_pixel >> shift) & 255u) -
                                               int((new_pixel >> shift) & 255u));
                    if (difference >= 72 && ++changed >= 2) return false;
                }
                return true;
            };
            for (int col = 0; col < cols;) {
                if (!stable(col)) {
                    ++col;
                    continue;
                }
                const int run = col++;
                while (col < cols && stable(col)) ++col;
                float x0 = a.x + float(run * a.w) / cols;
                float x1 = a.x + float(col * a.w) / cols;
                float y0 = a.y + float(row * a.h) / rows;
                float y1 = a.y + float((row + 1) * a.h) / rows;
                auto corner = [&](float x, float y) {
                    return SDL_Vertex{{x, y}, alpha, {x / history.geometry[2], y / history.geometry[3]}};
                };
                const auto tl = corner(x0, y0);
                const auto tr = corner(x1, y0);
                const auto bl = corner(x0, y1);
                const auto br = corner(x1, y1);
                vertices[count++] = tl; vertices[count++] = tr; vertices[count++] = bl;
                vertices[count++] = tr; vertices[count++] = br; vertices[count++] = bl;
            }
        }
    }
    if (!count) return false;
    SDL_SetTextureBlendMode(next, SDL_BLENDMODE_BLEND);
    const bool drawn = SDL_RenderGeometry(renderer, next, vertices.data(),
                                          static_cast<int>(count), nullptr, 0);
    SDL_SetTextureBlendMode(next, SDL_BLENDMODE_NONE);
    return drawn;
}
#endif

#if defined(NDS_HAVE_SDL3)
int sonic_vertical_pan_rows(const SonicMotionRegion& old_image,
                            const SonicMotionRegion& new_image) {
    // Each group of 16 pixels contains a 4x4 tile, in tile-major order.
    constexpr int width = SonicMotionRegion::columns * 4;
    constexpr int height = SonicMotionRegion::rows * 4;
    auto pixel = [](const SonicMotionRegion& image, int x, int y) {
        return image.pixels[((y / 4) * SonicMotionRegion::columns + x / 4) *
                            SonicMotionRegion::samples + (y % 4) * 4 + x % 4];
    };
    auto difference = [](uint32_t a, uint32_t b) {
        int distance = 0;
        for (int shift = 0; shift <= 16; shift += 8)
            distance += std::abs(int((a >> shift) & 255u) - int((b >> shift) & 255u));
        return distance;
    };
    int best = 256;
    int runner_up = 256;
    int best_y = 0;
    for (int dy = -(height - 12); dy <= height - 12; ++dy) {
        int score = 256;
        for (int dx = -2; dx <= 2; ++dx) {
            int error = 0;
            int edges = 0;
            int count = 0;
            for (int y = std::max(0, dy) + 2; y < std::min(height, height + dy) - 2; ++y) {
                for (int x = 5; x < width - 5; x += 2) {
                    const uint32_t value = pixel(old_image, x, y);
                    error += std::min(150, difference(value, pixel(new_image, x - dx, y - dy)));
                    edges += difference(value, pixel(old_image, x + 1, y)) > 42;
                    ++count;
                }
            }
            if (edges * 10 >= count)
                score = std::min(score, error / count);
        }
        if (score < best) {
            runner_up = best;
            best = score;
            best_y = dy;
        } else {
            runner_up = std::min(runner_up, score);
        }
    }
    return best <= 55 && runner_up >= best + 4 && std::abs(best_y) >= 2
        ? best_y : 0;
}

bool sonic_draw_vertical_pan(SDL_Renderer* renderer,
                             const SonicWindowFrameHistory& history,
                             int frame, int next) {
    const auto& old_image = history.motion[frame][0];
    const auto& new_image = history.motion[next][0];
    if (old_image.rect.w != new_image.rect.w || old_image.rect.h != new_image.rect.h)
        return false;
    const int rows = sonic_vertical_pan_rows(old_image, new_image);
    if (!rows) {
        std::fprintf(stderr, "[sonic-pc] Lookahead %d -> %d: no confident vertical match\n",
                     history.pan_lcd[frame], history.pan_lcd[next]);
        return false;
    }
    std::fprintf(stderr, "[sonic-pc] Lookahead %d -> %d: pan %d DS pixels\n",
                 history.pan_lcd[frame], history.pan_lcd[next], rows * 4);
    const float width = static_cast<float>(history.geometry[2]);
    const float height = static_cast<float>(history.geometry[3]);
    const float dy = static_cast<float>(rows * 4 * old_image.rect.h) / (2 * kScreenHeight);
    const SDL_FRect incoming{0, dy, width, height};
    const SDL_FRect outgoing{0, -dy, width, height};
    return SDL_RenderTexture(renderer, history.images[next], nullptr, &incoming) &&
           SDL_RenderTexture(renderer, history.images[frame], nullptr, &outgoing);
}
#endif

bool sonic_draw_history(FrontendPresentation& p, int window, int frame, int blend = -1) {
    auto* renderer = p.renderers[window];
    const auto& history = p.history[window];
    const SDL_Rect rect{0, 0, history.geometry[2], history.geometry[3]};
    const uint8_t background = g_sonic_pc.border == 2 ? 20 : 0;
    SDL_SetRenderDrawColor(renderer, background, background, background, 255);
    SDL_RenderClear(renderer);
#if defined(NDS_HAVE_SDL3)
    if (blend >= 0 && history.pan_lcd[frame] >= 0 && history.pan_lcd[blend] >= 0 &&
        history.pan_lcd[frame] != history.pan_lcd[blend]) {
        if (sonic_draw_vertical_pan(renderer, history, frame, blend)) return true;
        render_texture(renderer, history.images[frame], &rect);
        return false;
    }
#endif
    render_texture(renderer, history.images[frame], &rect);
    if (blend >= 0) {
        auto* next = history.images[blend];
#if defined(NDS_HAVE_SDL3)
        if (g_sonic_pc.internal_resolution)
            return sonic_blend_regions(renderer, next, history, frame, blend);
#endif
        SDL_SetTextureAlphaMod(next, 128);
        SDL_SetTextureBlendMode(next, SDL_BLENDMODE_BLEND);
        render_texture(renderer, next, &rect);
        SDL_SetTextureAlphaMod(next, 255);
        SDL_SetTextureBlendMode(next, SDL_BLENDMODE_NONE);
    }
    return blend >= 0;
}

// Submit either display phase using only completed textures. A slow guest
// frame can leave no new image for a slot, so hold the last complete image.
bool sonic_service_history(FrontendPresentation& p, uint64_t cutoff_ns,
                           bool wait, PresentationTicks& ticks) {
    const uint64_t due = p.history_due_ns;
    if (!due || due > cutoff_ns || p.history[0].shown < 0) return false;
    if (!wait && SDL_GetTicksNS() < due) return false;
    const uint64_t draw_start = SDL_GetPerformanceCounter();
    auto type = SonicPresentType::Repeated;
    unsigned windows = 0;
    const int count = p.separate && (!p.history_blend_next || p.history_blend_secondary) ? 2 : 1;
    for (int window = 0; window < count; ++window) {
        auto& history = p.history[window];
        if (history.shown < 0) continue;
        auto window_type = SonicPresentType::Repeated;
        int blend = -1;
        if (history.queued >= 0) {
            if (p.history_blend_next) {
                blend = history.queued;
                history.queued_blended = true;
                window_type = SonicPresentType::Blended;
            } else if ((!p.history_blends &&
                        (history.pan_lcd[history.queued] < 0 || history.following >= 0)) ||
                       (p.history_blends && (history.queued_blended ||
                                             (window && !p.history_blend_secondary)))) {
                // If the producer missed the previous midpoint, preserve the
                // pair for the next one instead of repeatedly outrunning it.
                history.shown = history.queued;
                history.queued = history.following;
                history.following = -1;
                history.queued_blended = false;
                window_type = SonicPresentType::Native;
            }
        }
        if (!p.history_blends && window_type == SonicPresentType::Native && history.queued >= 0 &&
            history.pan_lcd[history.shown] >= 0 && history.pan_lcd[history.queued] >= 0 &&
            history.pan_lcd[history.shown] != history.pan_lcd[history.queued])
            blend = history.queued;
        const bool blended = sonic_draw_history(p, window, history.shown, blend);
        if (blended) window_type = SonicPresentType::Blended;
        else if (blend >= 0 && p.history_blends) window_type = SonicPresentType::Repeated;
        if (!window) type = window_type;
        windows |= 1u << window;
    }
    ticks.draw += SDL_GetPerformanceCounter() - draw_start;
    wait_for_presentation(due);
    const uint64_t swap_start = SDL_GetPerformanceCounter();
    const uint64_t submitted = SDL_GetTicksNS();
    for (int window = 0; window < count; ++window) {
        if (!(windows & (1u << window))) continue;
        if (sonic_present(p.renderers[window], window, due, type) && !window) {
            switch (type) {
            case SonicPresentType::Native: ++ticks.native_presents; break;
            case SonicPresentType::Blended: ++ticks.blended_presents; break;
            case SonicPresentType::Repeated: ++ticks.repeated_presents; break;
            }
        }
    }
    ticks.swap += SDL_GetPerformanceCounter() - swap_start;
    if (p.history_interval_ns == kSonic120HzIntervalNs) {
        // Keep the 120 Hz clock independent of short slips in submission.
        // Expired slots are skipped instead of being submitted in a burst.
        const uint64_t last = SDL_GetTicksNS();
        const uint64_t steps = (std::max(due, last) - due) / p.history_interval_ns + 1;
        p.history_due_ns = due + steps * p.history_interval_ns;
        if (p.history_blends && (steps & 1u))
            p.history_blend_next = !p.history_blend_next;
    } else {
        p.history_due_ns = std::max(due + p.history_interval_ns,
                                    submitted + p.history_interval_ns * 9 / 10);
        p.history_blend_next = p.history_blends && !p.history_blend_next;
    }
#if defined(NDS_HAVE_COMPUTE_RENDERER)
    nds_compute_host_make_current();
#endif
    return true;
}

struct SonicDisplayWaitPump {
    explicit SonicDisplayWaitPump(FrontendPresentation& presentation) : presentation(presentation) {
#if defined(NDS_HAVE_COMPUTE_RENDERER)
        if (presentation.history_due_ns)
            nds_compute_host_set_wait_pump(pump_while_working, this);
#endif
    }
    ~SonicDisplayWaitPump() {
#if defined(NDS_HAVE_COMPUTE_RENDERER)
        nds_compute_host_set_wait_pump(nullptr, nullptr);
#endif
    }
    static void pump_while_working(void* context) {
        static_cast<SonicDisplayWaitPump*>(context)->service(kSonicActivePresentLeadNs);
    }
    static void pump_while_idle(void* context) {
        static_cast<SonicDisplayWaitPump*>(context)->service(kSonicIdlePresentLeadNs);
    }
    void service(uint64_t lead_ns) {
        const uint64_t cutoff = SDL_GetTicksNS() + lead_ns;
        if (!presentation.history_due_ns || cutoff < presentation.history_due_ns) return;
        const uint64_t start = SDL_GetPerformanceCounter();
        if (sonic_service_history(presentation, cutoff, true, ticks))
            elapsed += SDL_GetPerformanceCounter() - start;
    }
    void wait_until(uint64_t deadline) {
        while (sonic_service_history(presentation, deadline, true, ticks)) {}
        wait_for_presentation(deadline);
    }
    FrontendPresentation& presentation;
    PresentationTicks ticks{};
    uint64_t elapsed = 0;
};

void sonic_enqueue_history(FrontendPresentation& p, unsigned windows,
                           uint64_t deadline, uint64_t interval, bool blends,
                           bool blend_secondary, PresentationTicks& ticks) {
    // Allow emulation to refill the queue as soon as a frame is ready.
    // Pace the producer by the actual queue depth, without a second timer.
    p.history_blend_secondary = blend_secondary;
    if (p.history_due_ns) {
        while (p.history[0].following >= 0 &&
               sonic_service_history(p, UINT64_MAX, true, ticks)) {}
    }

    for (int window = 0; window < 2; ++window) {
        if (!(windows & (1u << window))) continue;
        auto& history = p.history[window];
        if (history.shown < 0) history.shown = history.write;
        else if (history.queued < 0) history.queued = history.write;
        else history.following = history.write;
        history.write = 0;
        while (history.write == history.shown || history.write == history.queued ||
               history.write == history.following)
            ++history.write;
    }
    if (!p.history_due_ns) {
        // Keep two completed frames ahead before starting the display clock.
        // A late producer frame usually spends that runway instead of
        // repeating a displayed image.
        const auto& primary = p.history[0];
        const bool can_repeat = interval == kSonic120HzIntervalNs && !blends;
        if (!can_repeat && primary.following < 0 &&
            (primary.queued < 0 || primary.pan_lcd[primary.shown] < 0 ||
             primary.pan_lcd[primary.queued] < 0)) return;
        const uint64_t start = SDL_GetPerformanceCounter();
        for (int window = 0; window < 2; ++window) {
            if (windows & (1u << window))
                sonic_draw_history(p, window, p.history[window].shown);
        }
        ticks.draw += SDL_GetPerformanceCounter() - start;
        const uint64_t swap = SDL_GetPerformanceCounter();
        const uint64_t submitted = SDL_GetTicksNS();
        for (int window = 0; window < 2; ++window) {
            if (!(windows & (1u << window))) continue;
            if (sonic_present(p.renderers[window], window, deadline, SonicPresentType::Native) && !window)
                ++ticks.native_presents;
        }
        ticks.swap += SDL_GetPerformanceCounter() - swap;
        p.history_interval_ns = interval;
        p.history_due_ns = submitted + interval;
        p.history_blends = blends;
        p.history_blend_next = blends;
    } else {
        sonic_service_history(p, SDL_GetTicksNS(), false, ticks);
    }
}

const uint32_t* sonic_shared_camera_frame(FrontendPresentation& presentation,
                                         const SonicFrameView& view,
                                         const uint32_t* top, int top_width,
                                         const uint32_t* bottom, int bottom_width,
                                         bool allowed) {
    static const bool enabled = [] {
        const char* value = std::getenv("NDS_SONIC_SHARED_CAMERA");
        return value && std::strcmp(value, "1") == 0;
    }();
    auto& pan = presentation.camera_transition;
    if (!enabled || !allowed || !view.pan_gameplay || view.focus < 0 ||
        presentation.separate || top_width != kScreenWidth || bottom_width != kScreenWidth) {
        pan.lcd = -1;
        pan.duration = 0;
        return nullptr;
    }
    int gap_height = 0;
    const uint32_t* gap = nds_gpu2d_sonic_camera_gap(&gap_height);
    const int distance = kScreenHeight + gap_height;
    if (pan.lcd != view.focus) {
        if (pan.lcd >= 0 && gap) {
            pan.source = pan.duration ? pan.position :
                (pan.lcd ? static_cast<float>(distance) : 0.f);
            pan.target = view.focus ? static_cast<float>(distance) : 0.f;
            pan.frame = 0;
            pan.duration = 20;
            std::fprintf(stderr, "[sonic-pc] Shared camera %d -> %d; %d reconstructed rows\n",
                         pan.lcd, view.focus, gap_height);
        } else {
            pan.duration = 0;
        }
        pan.lcd = view.focus;
    }
    if (!gap || !pan.duration) {
        pan.duration = 0;
        return nullptr;
    }

    const float t = static_cast<float>(++pan.frame) / pan.duration;
    pan.position = pan.source + (pan.target - pan.source) * t * t * (3.f - 2.f * t);
    if (pan.frame == pan.duration) {
        pan.duration = 0;
        std::fprintf(stderr, "[sonic-pc] Shared camera complete\n");
        return nullptr;
    }
    const int origin = std::clamp(static_cast<int>(pan.position + 0.5f), 0, distance);
    pan.pixels.resize(kScreenWidth * kScreenHeight);
    for (int y = 0; y < kScreenHeight; ++y) {
        const int world_y = origin + y;
        const uint32_t* row;
        if (world_y < kScreenHeight) row = top + world_y * kScreenWidth;
        else if (world_y < distance) row = gap + (world_y - kScreenHeight) * kScreenWidth;
        else row = bottom + (world_y - distance) * kScreenWidth;
        std::copy_n(row, kScreenWidth, pan.pixels.data() + y * kScreenWidth);
    }
    return pan.pixels.data();
}

PresentationTicks present_screens(FrontendPresentation& presentation,
                                  const SonicFrameView& view,
                                  uint64_t deadline_ns,
                                  bool present_secondary,
                                  const uint32_t* top_pixels,
                                  int top_width,
                                  const uint32_t* bottom_pixels,
                                  int bottom_width,
                                  RecompRuntimeUi* runtime_ui,
                                  bool virtual_stylus_visible,
                                  float virtual_stylus_x,
                                  float virtual_stylus_y,
                                  const char* savestate_notice,
                                  uint64_t history_interval_ns = 0,
                                  bool history_blends = false,
                                  bool history_blend_secondary = false,
                                  bool compose_camera = false) {
    PresentationTicks ticks{};
    if (presentation.gl_top) {
#if defined(NDS_HAVE_COMPUTE_RENDERER)
        NdsGpu2dDirectFrame direct_frame{};
        const bool direct = nds_gpu2d_direct_frame(&direct_frame);
        wait_for_presentation(deadline_ns);
        NdsComputePresentTicks gl_ticks{};
        if (!nds_compute_host_present_top(
                top_pixels, static_cast<uint16_t>(top_width),
                direct ? &direct_frame : nullptr, &gl_ticks, g_sonic_pc.hd_textures != 0)) {
            std::fprintf(stderr, "[gpu3d] direct top presentation failed\n");
            ticks.ok = false;
            return ticks;
        }
        ticks.upload += gl_ticks.upload;
        ticks.draw += gl_ticks.draw;
        ticks.swap += gl_ticks.swap;
        ++ticks.native_presents;
        uint64_t start = SDL_GetPerformanceCounter();
        sonic_upload_native_texture(presentation, 1, bottom_pixels, bottom_width);
        ticks.upload += SDL_GetPerformanceCounter() - start;
        const SDL_Rect screen_rect{
            0, 0, presentation.screen_widths[1], kScreenHeight};
        SDL_Renderer* renderer = presentation.renderers[1];
        start = SDL_GetPerformanceCounter();
        SDL_SetRenderDrawColor(renderer, 20, 20, 20, 255);
        SDL_RenderClear(renderer);
        render_screen(presentation, 1, screen_rect);
        if (virtual_stylus_visible)
            draw_virtual_stylus(renderer, screen_rect,
                                virtual_stylus_x, virtual_stylus_y);
        draw_savestate_notice(renderer, screen_rect, savestate_notice);
        ticks.draw += SDL_GetPerformanceCounter() - start;
        start = SDL_GetPerformanceCounter();
        SDL_RenderPresent(renderer);
        ticks.swap += SDL_GetPerformanceCounter() - start;
#endif
        return ticks;
    }
    g_sonic_main_screen=nds_gpu2d_presented_main_screen();
    g_sonic_player_active = view.player;
    const bool fit = g_sonic_active_aspect_mode != 0;
    const bool menu_open = runtime_ui && recomp_runtime_ui_is_open(runtime_ui);
    const bool stack_screens = view.stack_screens;
    const int focus = view.focus;
    if(focus!=g_sonic_focus_screen){
        std::fprintf(stderr,"[sonic-pc] Focus %d (player=%u, main=%d)\n",focus,g_sonic_player_active?1u:0u,g_sonic_main_screen);
        nds_set_touch(0,0,false);
    }
    g_sonic_focus_screen=focus;
    if(g_sonic_menu && g_sonic_menu->capture_kind && runtime_ui)
        recomp_runtime_ui_set_status(runtime_ui, g_sonic_menu->capture_kind == 1
            ? sonic_text("Press a key. Esc cancels.","Pulsa una tecla. Esc cancela.")
            : sonic_text("Press a button. Esc cancels.","Pulsa un boton. Esc cancela."));
    if (presentation.separate) {
        const auto monitors = sonic_monitor_lcds(g_sonic_pc.dual_monitors_inverted, focus, view.boss_hud);
        if (presentation.monitor_lcds != monitors) {
            nds_set_touch(0, 0, false);
            presentation.monitor_lcds = monitors;
        }
    }
    const bool shared_options = view.native_options && !presentation.separate && g_sonic_pc.screen_mode;
    const bool settings_page = view.native_options && menu_open;
    if (settings_page) {
        // The PC page replaces the right-hand LCD contents in the Options scene.
        static std::array<uint32_t, kScreenWidth * kScreenHeight> page;
        page.fill(0xff102840u);
        recomp_runtime_ui_render_argb8888(runtime_ui, page.data(), kScreenWidth,
                                        kScreenHeight, kScreenWidth * sizeof(uint32_t));
        bottom_pixels = page.data();
        bottom_width = kScreenWidth;
    }
    int output_width = 0;
    int output_height = 0;
    if (!presentation.separate && (g_sonic_pc.screen_mode || (focus < 0 && fit && !stack_screens)))
        SDL_GetRenderOutputSize(presentation.renderers[0], &output_width, &output_height);
    auto layout = sonic_screen_layout(output_width, output_height,
        top_width, bottom_width, kScreenHeight, sonic_frame_padding(), focus,
        fit && !stack_screens, (view.horizontal_screens && (g_sonic_pc.screen_mode || !g_sonic_pc.lcd_layout)) ||
        (!g_sonic_pc.screen_mode && g_sonic_pc.lcd_layout == 2),
        g_sonic_pc.screen_mode ? 0 : kSonicLcdGaps[g_sonic_pc.lcd_gap],
        !g_sonic_pc.screen_mode && g_sonic_pc.lcd_layout == 1);
    const bool single_canvas = !presentation.separate && g_sonic_pc.screen_mode;
    const int pad = single_canvas && fit ? 0 : sonic_frame_padding();
    if (single_canvas) {
        layout.width = kSonicAspectWidths[g_sonic_active_aspect_mode];
        layout.height = kScreenHeight;
        layout.lcd = {};
        if (focus >= 0) {
            const int pixels = focus == 0 ? top_width : bottom_width;
            const int width = std::min(pixels * (kScreenHeight - 2 * pad) / kScreenHeight,
                                       layout.width - 2 * pad);
            // Keep the native image centered within the selected aspect.
            layout.lcd[focus] = {(layout.width - width) / 2, pad, width,
                                kScreenHeight - 2 * pad};
        } else if (shared_options) {
            layout.lcd = {{{0, 0, layout.width, layout.height},
                           {layout.width - kScreenWidth, 0, kScreenWidth, kScreenHeight}}};
        }
    }
    // Uniform fitting for a differently shaped display. At the selected
    // ratio use every physical pixel, including the fractional DS column
    // rounded up in the wide render canvas.
    const auto aspect = kSonicAspectRatios[g_sonic_active_aspect_mode];
    layout.fill_output = single_canvas && output_height > 0 &&
        std::abs(output_width * aspect.height - output_height * aspect.width) < aspect.width;
    if (!presentation.separate && (presentation.sonic_logical_width != layout.width ||
                                  presentation.sonic_logical_height != layout.height ||
                                  presentation.sonic_fills_output != layout.fill_output)) {
        if (!set_render_logical_size(presentation.renderers[0], layout.width, layout.height,
                                     layout.fill_output)) {
            std::fprintf(stderr, "[sonic-pc] Could not set display layout: %s\n", SDL_GetError());
            ticks.ok = false;
            return ticks;
        }
        nds_set_touch(0, 0, false);
        presentation.sonic_logical_width = layout.width;
        presentation.sonic_logical_height = layout.height;
        presentation.sonic_fills_output = layout.fill_output;
    }
    if (presentation.separate) {
        if (presentation.sonic_fills_output) {
            for (auto* renderer : presentation.renderers) {
                if (!set_render_logical_size(renderer, kScreenWidth, kScreenHeight)) {
                    std::fprintf(stderr, "[sonic-pc] Could not scale monitor: %s\n", SDL_GetError());
                    ticks.ok = false;
                    return ticks;
                }
            }
            presentation.sonic_fills_output = false;
            presentation.secondary_black = false;
            nds_set_touch(0, 0, false);
        }
        layout.width = kScreenWidth;
        layout.height = kScreenHeight;
        layout.fill_output = false;
        layout.lcd = {{{0, 0, kScreenWidth, kScreenHeight}, {0, 0, kScreenWidth, kScreenHeight}}};
        if (focus >= 0 && !view.boss_hud) layout.lcd[1 - focus] = {};
    }
    g_sonic_screen_layout = layout;
    g_sonic_touch_view = layout.lcd[1];
    g_sonic_title_button = {};
    g_sonic_options_entry = {};
    g_sonic_options_back = {};
    g_sonic_options_window = 0;
    const bool use_history = history_interval_ns != 0;
    if (use_history) {
        // A readback can occupy the main thread. Give a nearby display slot
        // its completed image before starting the next upload.
        sonic_service_history(presentation, SDL_GetTicksNS() + kSonicActivePresentLeadNs, true, ticks);
    }
    const bool smooth_edges = g_sonic_pc.filter == 2 && !menu_open;
    uint64_t start = SDL_GetPerformanceCounter();
    if (!presentation.separate) {
        const auto* camera_pixels = compose_camera
            ? sonic_shared_camera_frame(presentation, view, top_pixels, top_width,
                                        bottom_pixels, bottom_width,
                                        !menu_open && !virtual_stylus_visible)
            : nullptr;
        if (!view.opening_art) presentation.opening_portrait_side = 0;
        bool menu_art_ready = false;
        presentation.raster_ready[0] = presentation.raster_ready[1] = false;
        if (view.menu_art) {
            const auto* foreground = nds_gpu2d_menu_foreground();
            if (foreground) {
                const bool hd_foreground = (view.opening_art || view.special_intro_art) &&
                    sonic_upload_pc_raster(presentation, 1, 1, nds_gpu2d_framebuffer(1),
                                           kScreenWidth, view.foreground_layers());
                if (view.opening_art && !hd_foreground) {
                    foreground = sonic_opening_foreground(presentation.edge_pixels,
                        nds_gpu2d_framebuffer(1), foreground);
                }
                menu_art_ready = hd_foreground || sonic_upload_2d(presentation, 0,
                    presentation.menu_foreground, foreground, kScreenWidth, kScreenHeight, kScreenWidth);
                if (menu_art_ready && !hd_foreground)
                    SDL_SetTextureBlendMode(presentation.menu_foreground, SDL_BLENDMODE_BLEND);
            }
            if (menu_art_ready) {
                if (view.opening_art || view.special_intro_art) {
                    // The composited foreground owns raster slot 1. The logo uses
                    // its native texture, which must not reset that raster.
                    if (view.opening_art) {
                        menu_art_ready = sonic_upload_native_texture(presentation, 1, top_pixels, top_width);
                        if (menu_art_ready)
                            SDL_SetTextureBlendMode(presentation.textures[1], SDL_BLENDMODE_NONE);
                    } else {
                        const auto* art = sonic_special_intro_artwork(
                            presentation.edge_pixels, nds_gpu2d_framebuffer(0));
                        menu_art_ready = sonic_upload_native_texture(presentation, 1, art, kScreenWidth);
                        if (menu_art_ready)
                            SDL_SetTextureBlendMode(presentation.textures[1], SDL_BLENDMODE_BLEND);
                    }
                } else {
                    sonic_upload_screen(presentation, 1, 0, top_pixels,
                        top_width, smooth_edges && !view.character_art, false);
                }
            }
        }
        const bool wide_special_intro = menu_art_ready && view.special_intro_art &&
            bottom_width > kScreenWidth && layout.width == bottom_width &&
            sonic_upload_native_texture(presentation, 0, bottom_pixels, bottom_width);
        if (focus != 1)
            sonic_upload_screen(presentation, 0, 0, camera_pixels ? camera_pixels : top_pixels,
                                top_width, smooth_edges, !menu_open && !camera_pixels);
        if (menu_art_ready && view.character_art)
            sonic_upload_pc_raster(presentation, 1, 1, nds_gpu2d_framebuffer(1), kScreenWidth,
                                   view.foreground_layers());
        if (shared_options) {
            sonic_upload_native_texture(presentation, 1, bottom_pixels, bottom_width);
            SDL_SetTextureBlendMode(presentation.textures[1],
                settings_page ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        } else if (focus != 0 && !menu_art_ready) {
            sonic_upload_screen(presentation, 1, 1, camera_pixels ? camera_pixels : bottom_pixels,
                                bottom_width, smooth_edges, !menu_open && !camera_pixels && !view.special_stage_tap);
            if (presentation.textures[1])
                SDL_SetTextureBlendMode(presentation.textures[1], SDL_BLENDMODE_NONE);
        }
        if (view.stage_ready_art) {
            const int art_lcd = 1 - focus;
            sonic_upload_screen(presentation, art_lcd, art_lcd,
                                art_lcd == 0 ? top_pixels : bottom_pixels,
                                art_lcd == 0 ? top_width : bottom_width, false, false);
        }
        ticks.upload += SDL_GetPerformanceCounter() - start;
        SDL_Renderer* renderer = presentation.renderers[0];
        start = SDL_GetPerformanceCounter();
        const bool captured = use_history && sonic_begin_history(presentation, 0, layout);
        if (!captured) presentation.history[0].reset();
        static const bool lookahead_pan = [] {
            const char* value = std::getenv("NDS_SONIC_TRANSITION_LOOKAHEAD");
            return value && std::strcmp(value, "1") == 0;
        }();
        auto& history = presentation.history[0];
        const bool can_pan = captured && lookahead_pan && view.pan_gameplay &&
                             focus >= 0 && !menu_open && !virtual_stylus_visible;
        history.pan_lcd[history.write] = can_pan ? focus : -1;
        if (captured && (can_pan || (history_blends && g_sonic_pc.internal_resolution))) {
            auto& regions = history.motion[history.write];
            // A focused LCD uses the same region even when the game changes LCDs.
            if (focus >= 0) {
                sonic_sample_motion(regions[0], layout.lcd[focus],
                    focus == 0 ? top_pixels : bottom_pixels, focus == 0 ? top_width : bottom_width);
                regions[1].rect = {};
            } else {
                sonic_sample_motion(regions[0], layout.lcd[0], top_pixels, top_width);
                sonic_sample_motion(regions[1], layout.lcd[1], bottom_pixels, bottom_width);
            }
        }
        const uint8_t background = g_sonic_pc.border == 2 ? 20 : 0;
        uint32_t matte = uint32_t{background} * 0x010101u;
        if (single_canvas && fit && focus >= 0) {
            const auto* frame = focus == 0 ? top_pixels : bottom_pixels;
            const int width = focus == 0 ? top_width : bottom_width;
            if (width == kScreenWidth) {
                // During fades the two LCDs can change scene on different
                // frames. Match the fade color across the window while the
                // centered native art retains its usual scale.
                const uint32_t corner = frame[0];
                if (corner == frame[kScreenWidth - 1] &&
                    corner == frame[(kScreenHeight - 1) * kScreenWidth] &&
                    corner == frame[kScreenWidth * kScreenHeight - 1])
                    matte = corner;
            }
        }
        SDL_SetRenderDrawColor(renderer, (matte >> 16) & 255, (matte >> 8) & 255,
                               matte & 255, 255);
        SDL_RenderClear(renderer);
        const SDL_Rect top_rect = sonic_screen_rect(0);
        const SDL_Rect bottom_rect = sonic_screen_rect(1);
        const SDL_Rect canvas{0, 0, layout.width, layout.height};
        const SDL_Rect native_art{(canvas.w - kScreenWidth) / 2, 0, kScreenWidth, kScreenHeight};
        const SDL_Rect menu_art_rect = menu_art_ready && top_width == layout.width
            ? canvas : bottom_rect;
        if (shared_options) {
            render_screen(presentation, 0, top_width == canvas.w ? canvas : native_art);
            if (settings_page) {
                const int width = std::min(224, layout.width * 3 / 5);
                const int height = width * 3 / 4;
                const SDL_Rect page{layout.width - width, (layout.height - height) / 2, width, height};
                render_texture(renderer, presentation.textures[1], &page);
                const auto* native = nds_gpu2d_framebuffer(1);
                constexpr SDL_Rect source{15, 79, 33, 34};
                if (sonic_upload_focus_panel(presentation,
                        native + source.y * 256 + source.x, source.w, source.h, 256)) {
                    const SDL_FRect target{float(page.x - source.w - 4), 80, source.w, source.h};
                    SDL_SetTextureBlendMode(presentation.focus_panel, SDL_BLENDMODE_NONE);
                    sonic_render_focus_panel(renderer, presentation.focus_panel, {0, 0, source.w, source.h}, &target);
                    g_sonic_options_back = {int(target.x), int(target.y), source.w, source.h};
                }
            } else if (bottom_width == layout.width) {
                render_texture(renderer, presentation.textures[1], &canvas);
                g_sonic_options_back = {bottom_rect.x + 15, 79, 34, 34};
            }
            g_sonic_options_window = presentation.window_ids[0];
        }
        const auto* stage_art = view.stage_ready_art && focus >= 0
            ? nds_gpu2d_framebuffer(1 - focus) : nullptr;
        const bool stage_banner = stage_art &&
            (stage_art[149 * kScreenWidth + 8] & 0xffffffu) >= 0xe0e0e0u &&
            (stage_art[153 * kScreenWidth + 8] & 0xffffffu) == 0 &&
            (stage_art[179 * kScreenWidth + 8] & 0xffffffu) >= 0xe0e0e0u;
        if (focus != 1 && !shared_options) {
            sonic_draw_frame(renderer, top_rect);
            const SDL_Rect ready_clip{top_rect.x, top_rect.y, top_rect.w, top_rect.h - 32};
            if (stage_banner) SDL_SetRenderClipRect(renderer, &ready_clip);
            render_screen(presentation, 0, top_rect);
            if (stage_banner) SDL_SetRenderClipRect(renderer, nullptr);
        }
        if (focus != 0 && !shared_options) {
            sonic_draw_frame(renderer, bottom_rect);
            if (menu_art_ready && view.special_intro_art) {
                auto* foreground = presentation.raster_ready[1]
                    ? presentation.raster_textures[1] : presentation.menu_foreground;
                sonic_draw_special_intro(renderer, presentation.textures[1], foreground,
                                         wide_special_intro ? native_art : bottom_rect,
                                         fit ? canvas : bottom_rect,
                                         wide_special_intro ? presentation.textures[0] : nullptr);
            } else if (menu_art_ready && view.character_art) {
                SDL_Texture* art = presentation.textures[1];
                SDL_SetTextureColorMod(art, 190, 190, 190);
                if (fit && top_width == canvas.w) {
                    render_texture(renderer, art, &canvas);
                } else {
                    const SDL_FRect source{0, 0, 256, 149};
                    const SDL_FRect destination{float(bottom_rect.x), float(bottom_rect.y),
                                                float(bottom_rect.w), float(bottom_rect.h)};
                    sonic_render_lcd_crop(renderer, art, source, &destination);
                }
                SDL_SetTextureColorMod(art, 255, 255, 255);
            } else if (menu_art_ready && !view.opening_art) {
                render_texture(renderer, presentation.textures[1], &menu_art_rect);
            } else if (menu_art_ready && view.opening_art) {
                const uint32_t matte = nds_gpu2d_framebuffer(0)[2 * kScreenWidth + 128];
                SDL_SetRenderDrawColor(renderer, (matte >> 16) & 255, (matte >> 8) & 255,
                                       matte & 255, 255);
                SDL_RenderClear(renderer);
                render_texture(renderer, presentation.textures[1],
                               single_canvas && top_width == canvas.w ? &canvas : &bottom_rect);
            } else {
                const auto& image = bottom_rect;
                const SDL_Rect ready_clip{image.x, image.y, image.w, image.h - 32};
                if (stage_banner) SDL_SetRenderClipRect(renderer, &ready_clip);
                render_screen(presentation, 1, image);
                if (stage_banner) SDL_SetRenderClipRect(renderer, nullptr);
            }
            if (menu_art_ready && !view.special_intro_art) {
                SDL_Texture* foreground = (view.character_art || view.opening_art) &&
                    presentation.raster_ready[1]
                    ? presentation.raster_textures[1] : presentation.menu_foreground;
                auto foreground_rect = bottom_rect;
                if (fit && view.opening_art) {
                    foreground_rect = native_art;
                    const auto* bottom = nds_gpu2d_framebuffer(1);
                    int left = 0, right = 0;
                    for (int y = 6; y < kScreenHeight - 6; y += 4) {
                        const uint32_t white = bottom[y * kScreenWidth + 128] & 0x00ffffffu;
                        left += (bottom[y * kScreenWidth + 2] & 0x00ffffffu) != white;
                        right += (bottom[y * kScreenWidth + 253] & 0x00ffffffu) != white;
                    }
                    // The portraits have two authored entrances. Keep each
                    // entrance anchored while the artwork scrolls and fades.
                    auto& side = presentation.opening_portrait_side;
                    if (left <= 3 && right <= 3) side = 0;
                    if (side == 0 && std::abs(left - right) >= 12)
                        side = left > right ? -1 : 1;
                    foreground_rect.x += side * native_art.x;
                } else if (fit && view.character_art) {
                    foreground_rect = native_art;
                } else if (fit && single_canvas) {
                    const int added = canvas.w - kScreenWidth;
                    foreground_rect = {added + std::min(added / 2, 48), 0, kScreenWidth, kScreenHeight};
                    g_sonic_touch_view = {foreground_rect.x, 0, kScreenWidth, kScreenHeight};
                }
                render_texture(renderer, foreground, &foreground_rect);
            }
            if (virtual_stylus_visible)
                draw_virtual_stylus(renderer, bottom_rect, virtual_stylus_x, virtual_stylus_y);
        }
        if (view.stage_ready_art) {
            const auto& screen = focus == 0 ? top_rect : bottom_rect;
            auto* art = presentation.textures[1 - focus];
            const auto& labels = sonic_stage_ready_labels(nds_gpu2d_framebuffer(1 - focus));
            // Leave transparent neighbours around the crop for linear filtering.
            constexpr int pitch = kSonicStageLabelsWidth + 2;
            constexpr int rows = kSonicStageLabelsHeight + 2;
            static thread_local std::array<uint32_t, pitch * rows> padded{};
            for (int y = 0; y < kSonicStageLabelsHeight; ++y) {
                std::copy_n(labels.data() + y * kSonicStageLabelsWidth, kSonicStageLabelsWidth,
                            padded.data() + (y + 1) * pitch + 1);
            }
            if (sonic_upload_focus_panel(presentation, padded.data(), pitch, rows, pitch)) {
                SDL_SetTextureBlendMode(presentation.focus_panel, SDL_BLENDMODE_BLEND);
                constexpr float label_scale = 0.5f;
                constexpr float label_width = kSonicStageLabelsWidth * label_scale;
                const SDL_FRect dest{screen.x + screen.w - 4.0f - label_width,
                                     float(screen.y + 48), label_width,
                                     kSonicStageLabelsHeight * label_scale};
                sonic_render_focus_panel(renderer, presentation.focus_panel,
                    {1, 1, kSonicStageLabelsWidth, kSonicStageLabelsHeight}, &dest);
            }
            if (stage_banner) {
                const int art_width = focus == 0 ? bottom_width : top_width;
                const auto& banner_canvas = fit && single_canvas ? canvas : screen;
                const SDL_FRect plate{float(banner_canvas.x), float(banner_canvas.y + banner_canvas.h - 32),
                                      float(banner_canvas.w), 32};
                SDL_SetRenderDrawColor(renderer, 251, 251, 251, 255);
                SDL_RenderFillRect(renderer, &plate);
                const SDL_FRect black{plate.x, plate.y + 2, plate.w, 28};
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
                SDL_RenderFillRect(renderer, &black);
                if (fit && single_canvas && plate.w > kScreenWidth && art_width >= kScreenWidth) {
                    // The native marquee already contains a complete scroll
                    // period. Sample that period at native scale so the
                    // wide margins never include the LCD's backing terrain.
                    const float source_left = (art_width - kScreenWidth) / 2.0f;
                    const float margin = (plate.w - kScreenWidth) / 2.0f;
                    const auto draw_span = [&](float source_x, float destination_x, float width) {
                        const SDL_FRect source{source_left + source_x, 148, width, 32};
                        const SDL_FRect dest{plate.x + destination_x, plate.y, width, 32};
                        sonic_render_lcd_crop(renderer, art, source, &dest);
                    };
                    set_texture_scale_nearest(art);
                    draw_span(kScreenWidth - margin, 0, margin);
                    draw_span(0, margin, kScreenWidth);
                    draw_span(0, margin + kScreenWidth, margin);
                } else {
                    const SDL_FRect banner{0, 148, float(art_width), 32};
                    const SDL_FRect text{plate.x + (plate.w - art_width) / 2, plate.y,
                                         float(art_width), 32};
                    sonic_render_lcd_crop(renderer, art, banner, &text);
                }
            }
        }
        if (view.panel_lcd >= 0 && (view.rings_panel || view.boss_panel)) {
            const auto& game = focus == 0 ? top_rect : bottom_rect;
            const auto* pixels = nds_gpu2d_framebuffer(view.panel_lcd);
            const auto draw_hud = [&](SDL_Rect crop, SDL_FRect dst, const auto& foreground) {
                std::array<uint32_t, 240 * 47> hud{};
                for (int y = 0; y < crop.h; ++y) {
                    for (int x = 0; x < crop.w; ++x) {
                        const auto color = pixels[(crop.y + y) * 256 + crop.x + x];
                        if (foreground(color & 0x00ffffffu, x, y))
                            hud[y * crop.w + x] = color;
                    }
                }
                if (sonic_upload_focus_panel(presentation,
                                    hud.data(), crop.w, crop.h, crop.w)) {
                    SDL_SetTextureBlendMode(presentation.focus_panel, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(presentation.focus_panel, SDL_SCALEMODE_NEAREST);
                    sonic_render_focus_panel(renderer, presentation.focus_panel, {0, 0, float(crop.w), float(crop.h)}, &dst);
                }
            };
            if (view.rings_panel) {
                const float center = game.x + game.w / 2.0f;
                draw_hud({24, 101, 196, 39}, {center - 49, game.y + 5.0f, 98, 19.5f},
                    [](uint32_t color, int, int) {
                        const auto blue = color & 255;
                        return blue < 128 || color != blue * 0x010101u;
                    });
                if (!view.special_stage_tap) {
                    draw_hud({9, 159, 238, 26},
                        {center - 67, game.y + game.h - 19.0f, 134, 134.0f * 26 / 238},
                        [](uint32_t, int x, int y) {
                            // Keep the original ring pixels, including the blue shades
                            // shared with the status LCD's backdrop.
                            const int left = x - 15;
                            const int right = x - 223;
                            const int row = y - 13;
                            return (x >= 15 && x <= 223 && row >= -8 && row <= 8) ||
                                left * left + row * row <= 13 * 13 ||
                                right * right + row * row <= 13 * 13 ||
                                ((x >= 106 && x <= 132) && row >= -12 && row <= 11);
                        });
                }
            } else if (fit) {
                constexpr SDL_Rect crop{18, 84, 102, 44};
                constexpr float width = crop.w * 0.75f;
                constexpr float height = crop.h * 0.75f;
                draw_hud(crop, {game.x + game.w - width - 4.0f, game.y + 4.0f, width, height},
                    [pixels](uint32_t color, int, int y) {
                        // The crop's last column is empty panel backing.
                        // Sample it live so the matte follows fade and brightness.
                        const auto backing = pixels[(crop.y + y) * kScreenWidth + crop.x + crop.w - 1];
                        return color != (backing & 0x00ffffffu);
                    });
            } else {
                draw_hud({18, 81, 98, 47},
                    {game.x + game.w - 77.0f, game.y + 4.0f, 73.5f, 35.25f},
                    [](uint32_t color, int, int) { return color != 0x696969u; });
            }
        }
        if (view.map_stats) {
            const auto& game = focus == 0 ? top_rect : bottom_rect;
            const auto hud = nds_gpu2d_sonic_world_map_hud();
            constexpr SDL_Rect card{9, 8, 118, 124};
            constexpr SDL_Rect guide{4, 5, 233, 172};
            constexpr float inset = 3.0f;
            const float width = game.w * 0.25f;
            const float height = width * card.h / card.w;
            if (hud.stats && sonic_upload_focus_panel(presentation,
                    hud.stats + card.y * 256 + card.x, card.w, card.h, 256)) {
                const SDL_FRect dest{game.x + game.w - width - inset, game.y + inset, width, height};
                SDL_SetTextureBlendMode(presentation.focus_panel, SDL_BLENDMODE_BLEND);
                sonic_render_focus_panel(renderer, presentation.focus_panel,
                                         {0, 0, float(card.w), float(card.h)}, &dest);
            }
            if (hud.guide && sonic_upload_2d(presentation, 0, presentation.map_guide,
                    hud.guide + guide.y * 256 + guide.x, guide.w, guide.h, 256)) {
                // Keep the guide below the card as the aspect or window size changes.
                const float scale = std::min(game.h / 288.0f,
                    std::max(0.0f, game.h - height - 3 * inset) / guide.h);
                const float w = guide.w * scale;
                const float h = guide.h * scale;
                const SDL_FRect dest{game.x + game.w - w - inset, game.y + game.h - h - inset, w, h};
                SDL_SetTextureBlendMode(presentation.map_guide, SDL_BLENDMODE_BLEND);
                sonic_render_focus_panel(renderer, presentation.map_guide,
                                         {0, 0, float(guide.w), float(guide.h)}, &dest);
            }
        }
        if (view.native_options && !menu_open && runtime_ui)
            sonic_draw_pc_settings_entry(renderer, presentation.window_ids[0], bottom_rect);
        if (view.title_prompt) {
            const auto& crop = kSonicTitlePromptSource;
            const auto* start_pixels = nds_gpu2d_framebuffer(1) + crop.y * 256 + crop.x;
            const auto color = [&](int x, int y) {
                return start_pixels[y * 256 + x] & 0x00ffffffu;
            };
            // The original bar is drawn into the lower LCD's backgrounds.
            // Wait for its outline so the intro fade cannot populate this crop.
            const bool visible = color(24, 2) < 0x00404040u &&
                color(88, 2) < 0x00404040u && color(150, 2) < 0x00404040u &&
                color(88, 22) < 0x00404040u && color(24, 4) > 0x00808080u;
            if (visible) {
                std::array<uint32_t, kSonicTitlePromptSource.w * kSonicTitlePromptSource.h> button_pixels{};
                // Use the bar's outline for coverage so the antialiased glyphs
                // inside it retain their pixels even when they have a color tint.
                const auto gray = [&](int x, int y) {
                    const auto rgb = color(x, y);
                    return rgb == (rgb & 0xffu) * 0x010101u;
                };
                for (int y = 0; y < crop.h; ++y) {
                    int left = 0;
                    int right = crop.w - 1;
                    while (left <= right && !gray(left, y)) ++left;
                    while (right > left && !gray(right, y)) --right;
                    for (int x = left; x <= right; ++x) {
                        const uint32_t rgb = color(x, y);
                        const uint32_t neutral = ((rgb >> 16) + 2 * ((rgb >> 8) & 0xffu) +
                                                  (rgb & 0xffu) + 2) / 4;
                        button_pixels[y * crop.w + x] = 0xff000000u | (neutral * 0x010101u);
                    }
                }
                if (sonic_upload_focus_panel(presentation,
                        button_pixels.data(), crop.w, crop.h, crop.w)) {
                    SDL_SetTextureBlendMode(presentation.focus_panel, SDL_BLENDMODE_BLEND);
                    const SDL_FRect button{float(top_rect.x + (top_rect.w - crop.w) / 2),
                                           float(top_rect.y + 126), float(crop.w), float(crop.h)};
                    sonic_render_focus_panel(renderer, presentation.focus_panel, {0, 0, float(crop.w), float(crop.h)}, &button);
                    g_sonic_title_button = {int(button.x), int(button.y), crop.w, crop.h};
                }
            }
        }
        draw_savestate_notice(renderer, focus == 0 ? top_rect : bottom_rect, savestate_notice);
        ticks.draw += SDL_GetPerformanceCounter() - start;
        if (captured) {
            SDL_SetRenderTarget(renderer, nullptr);
            sonic_enqueue_history(presentation, 1, deadline_ns, history_interval_ns,
                                  history_blends, false, ticks);
        } else {
            sonic_reset_history(presentation);
            wait_for_presentation(deadline_ns);
            start = SDL_GetPerformanceCounter();
            if (sonic_present(renderer, 0, deadline_ns, SonicPresentType::Native)) ++ticks.native_presents;
            ticks.swap += SDL_GetPerformanceCounter() - start;
        }
        return ticks;
    }

    const uint32_t* lcd_pixels[] = {top_pixels, bottom_pixels};
    const int lcd_widths[] = {top_width, bottom_width};
    const SDL_Rect screen_rect{0, 0, kScreenWidth, kScreenHeight};
    unsigned present_monitors = 0;
    unsigned captured_monitors = 0;
#if defined(NDS_HAVE_SDL3)
    bool clear_secondary_to_black = false;
#endif
    const int monitor_count = present_secondary ? 2 : 1;
    for (int monitor = 0; monitor < monitor_count; ++monitor) {
        const int lcd = presentation.monitor_lcds[monitor];
        if (lcd < 0 || !use_history) presentation.history[monitor].reset();
#if defined(NDS_HAVE_SDL3)
        if (monitor == 1 && lcd < 0 && presentation.secondary_black) continue;
#endif
        if (lcd >= 0) {
            start = SDL_GetPerformanceCounter();
            sonic_upload_screen(presentation, monitor, lcd, lcd_pixels[lcd], lcd_widths[lcd], smooth_edges, !menu_open);
            ticks.upload += SDL_GetPerformanceCounter() - start;
        }
        SDL_Renderer* renderer = presentation.renderers[monitor];
        start = SDL_GetPerformanceCounter();
        const bool captured = use_history && lcd >= 0 &&
            (monitor == 0 || (captured_monitors & 1u)) &&
            sonic_begin_history(presentation, monitor, layout);
        if (!captured) presentation.history[monitor].reset();
        if (captured && history_blends && g_sonic_pc.internal_resolution &&
            (!monitor || history_blend_secondary)) {
            auto& history = presentation.history[monitor];
            sonic_sample_motion(history.motion[history.write][0], layout.lcd[lcd],
                                lcd_pixels[lcd], lcd_widths[lcd]);
        }
        const uint8_t background = lcd < 0 || g_sonic_pc.border != 2 ? 0 : 20;
        SDL_SetRenderDrawColor(renderer, background, background, background, 255);
#if defined(NDS_HAVE_SDL3)
        const bool cleared = SDL_RenderClear(renderer);
        if (monitor == 1) clear_secondary_to_black = lcd < 0 && cleared;
#else
        SDL_RenderClear(renderer);
#endif
        if (lcd >= 0) {
            render_screen(presentation, monitor, screen_rect);
            if (lcd == 1 && view.native_options && !menu_open && runtime_ui)
                sonic_draw_pc_settings_entry(renderer, presentation.window_ids[monitor], screen_rect);
            if (lcd == 1 && virtual_stylus_visible)
                draw_virtual_stylus(renderer, screen_rect, virtual_stylus_x, virtual_stylus_y);
            if (monitor == 0)
                draw_savestate_notice(renderer, screen_rect, savestate_notice);
        }
        if (captured) {
            SDL_SetRenderTarget(renderer, nullptr);
            captured_monitors |= 1u << monitor;
        }
        ticks.draw += SDL_GetPerformanceCounter() - start;
        present_monitors |= 1u << monitor;
    }
    if (captured_monitors & 1u) {
        sonic_enqueue_history(presentation, captured_monitors, deadline_ns,
                              history_interval_ns, history_blends, history_blend_secondary, ticks);
        present_monitors &= ~captured_monitors;
    } else {
        sonic_reset_history(presentation);
    }
    // The display buffer already paces any renderers using it.
    if (!(captured_monitors & 1u)) wait_for_presentation(deadline_ns);
    start = SDL_GetPerformanceCounter();
    for (int monitor = 0; monitor < monitor_count; ++monitor) {
        if (!(present_monitors & (1u << monitor))) continue;
#if defined(NDS_HAVE_SDL3)
        const bool presented = sonic_present(presentation.renderers[monitor], monitor, deadline_ns,
                                             SonicPresentType::Native);
        if (monitor == 0 && presented) ++ticks.native_presents;
        if (monitor == 1) presentation.secondary_black = clear_secondary_to_black && presented;
#else
        SDL_RenderPresent(presentation.renderers[monitor]);
        if (monitor == 0) ++ticks.native_presents;
#endif
    }
    ticks.swap += SDL_GetPerformanceCounter() - start;
    return ticks;
}

} // namespace

extern "C" void nds_sonic_center_camera() {
    SonicContinuousCamera::center_view();
}

extern "C" void nds_sonic_begin_native_camera() {
    SonicContinuousCamera::begin_native_camera();
}

extern "C" void nds_sonic_latch_render_origin() {
    SonicContinuousCamera::latch_render_origin();
}

extern "C" void nds_sonic_restore_render_origin() {
    SonicContinuousCamera::restore_render_origin();
}

extern "C" uint32_t nds_sonic_room_camera_value(uint32_t base, unsigned field, uint32_t value) {
    return SonicContinuousCamera::room_camera_value(base, field, value);
}

extern "C" uint16_t nds_sonic_object_cull_scale(unsigned axis, uint16_t original) {
    return SonicContinuousCamera::object_cull_scale(axis, original);
}

extern "C" uint32_t nds_sonic_steam_sprite_position(uint32_t value, unsigned axis,
                                                   uint32_t camera_index, uint32_t animator_group) {
    return SonicContinuousCamera::steam_sprite_position(value, axis, camera_index, animator_group);
}

extern "C" uint32_t nds_sonic_segment_cull_limit(unsigned axis, uint32_t original) {
    return SonicContinuousCamera::segment_cull_limit(axis, original);
}

extern "C" void nds_sonic_prepare_segment_sprite(uint32_t object, uint32_t animator) {
    SonicContinuousCamera::prepare_segment_sprite(object, animator);
}

extern "C" uint32_t nds_sonic_piston_cull_extent(unsigned below, uint32_t original, uint32_t object) {
    return SonicContinuousCamera::piston_cull_extent(below != 0, original, object);
}

extern "C" uint32_t nds_sonic_piston_scan_flags(uint32_t flags, uint32_t event) {
    return SonicContinuousCamera::piston_scan_flags(flags, event);
}

extern "C" uint32_t nds_sonic_piston_tile_position_matrix(uint32_t base, unsigned tile_flip,
                                                         uint32_t animator) {
    return SonicContinuousCamera::piston_tile_position_matrix(base, tile_flip, animator);
}

extern "C" uint16_t nds_sonic_world_sprite_scale(unsigned axis, uint16_t original,
                                               uint32_t draw_flags) {
    return SonicContinuousCamera::world_sprite_scale(axis, original, draw_flags);
}

int nds_run_interactive_frontend(const NdsFrontendOptions& initial_options) {
    sonic_present_trace_path = std::getenv("NDS_SONIC_PRESENT_TRACE");
    sonic_present_sample_count = 0;
    sonic_present_segment = SonicPresentSegment::Startup;
    sonic_present_scene = SonicScene::Other;
    sonic_present_guest_frame = 0;
    const uint64_t startup_begin = sonic_present_trace_path ? SDL_GetTicksNS() : 0;
    NdsFrontendOptions options = initial_options;
    const auto sonic_settings_path=sonic_pc_settings_path(options.runtime_settings_path);
    sonic_pc_load(sonic_settings_path);
    g_sonic_active_aspect_mode = g_sonic_pc.aspect_mode;
    if (g_sonic_active_aspect_mode != 0)
        g_sonic_pc.screen_mode = 1;
    options.screen_layout=NdsScreenLayout::Stacked;
    options.fullscreen=NdsFullscreenMode::Off;
    // Mouse touch remains available; reserve Tab for the existing virtual stylus.
    g_sonic_focus_screen=-1;g_sonic_window=nullptr;
    SDL_SetMainReady();
    // SDL_INIT_TIMER matters on Windows: it raises the OS timer resolution
    // to 1 ms (SDL_HINT_TIMER_RESOLUTION default). Without it SDL_Delay(1)
    // sleeps a full ~15.6 ms scheduler quantum, so the audio-queue throttle
    // overshoots every frame, pinning the loop at ~57 FPS and cyclically
    // starving the audio queue (the audible boot crackle).
    if (!sdl_init_frontend()) {
        std::fprintf(stderr, "[sdl] init failed: %s\n", SDL_GetError());
        return 1;
    }
    sonic_trace_startup("sdl-initialized", startup_begin);
    if (!sdl_set_thread_priority_high())
        std::fprintf(stderr, "[sdl] thread priority unchanged: %s\n",
                     SDL_GetError());

#if !defined(NDS_HAVE_SDL3)
    if (!SDL_SetHintWithPriority(SDL_HINT_RENDER_SCALE_QUALITY, "0",
                                 SDL_HINT_OVERRIDE)) {
        std::fprintf(stderr,
                     "[sdl] render scale quality hint was not applied\n");
    }
#endif
    FrontendPresentation presentation{};
    if (!sonic_create_presentation(options, presentation)) {
        SDL_Quit();
        return 1;
    }
    sonic_trace_startup("windows-and-presenter", startup_begin);
    g_sonic_window=presentation.windows[0];
    g_sonic_renderer=presentation.renderers[0];
    if(!sonic_apply_pc_video(presentation,options)){
        std::fprintf(stderr,"[sonic-pc] Saved display unavailable; using a window\n");
        g_sonic_pc.window_mode=0;g_sonic_pc.resolution=0;g_sonic_pc.filter=0;
        sonic_apply_pc_video(presentation,options);
    }
    const int bottom_logical_width = presentation.separate
        ? presentation.screen_widths[1]
        : presentation.canvas_width;
    const int bottom_content_left =
        (bottom_logical_width - kScreenWidth) / 2;
    const int top_content_left = presentation.separate
        ? 0 : (presentation.canvas_width - presentation.screen_widths[0]) / 2;
    std::fprintf(stderr,
        "[sdl] layout=%s fullscreen=%s adaptive=%s supersampling=%ux aa=%ux "
        "internal=%ux\n",
        nds_screen_layout_name(options.screen_layout),
        nds_fullscreen_mode_name(options.fullscreen),
        nds_adaptive_screens_name(options.adaptive_screens),
        static_cast<unsigned>(options.supersampling),
        static_cast<unsigned>(options.antialiasing),
        static_cast<unsigned>(options.internal_resolution));
    const auto visible_screen_width = [&]() -> uint16_t {
        return g_sonic_pc.screen_mode && !presentation.separate && !presentation.gl_top
            ? kSonicAspectWidths[g_sonic_active_aspect_mode] : kScreenWidth;
    };
    const auto raster_width = [&]() -> uint16_t {
        // Round the host raster to a compute workgroup boundary. The LCD
        // compositor crops this padding to the selected aspect.
        const int width = std::max({int(visible_screen_width()),
           presentation.screen_widths[0], presentation.screen_widths[1]});
        return (width + 63u) & ~63u;
    };
    const uint16_t output_width = raster_width();
    if (!nds_gpu3d_set_output_width(output_width)) {
        std::fprintf(stderr,
                     "[sdl] adaptive 3D width %u is unavailable\n",
                     output_width);
        destroy_presentation(presentation);
        SDL_Quit();
        return 1;
    }
    // Must precede nds_compute_host_start(): the scale is a baked shader
    // constant, so it has to be known before the renderer compiles anything.
    //
    // Deliberately NOT gated on the direct presenter. Rendering at scale and
    // presenting at scale are separate: the scaled raster still point-samples
    // the same native surface every faithful consumer reads, so a run without
    // the GPU presenter is a valid way to prove that invariance holds. Only
    // the visible benefit needs gl_top, so that is what the notice says.
    const uint8_t initial_internal_resolution =
        options.perf_governor_mode == NdsPerfGovernorMode::ForceStage2
            ? 1u
            : options.internal_resolution;
    if (!nds_gpu3d_set_internal_scale(initial_internal_resolution)) {
        std::fprintf(stderr,
                     "[sdl] internal resolution %ux is unavailable\n",
                     static_cast<unsigned>(initial_internal_resolution));
        destroy_presentation(presentation);
        SDL_Quit();
        return 1;
    }
    if (options.internal_resolution > 1 && !presentation.gl_top) {
        std::fprintf(stderr,
            "[sdl] internal resolution %ux renders but is not presented: "
            "the extra sample density needs the direct OpenGL top-screen "
            "presenter\n",
            static_cast<unsigned>(options.internal_resolution));
    }
    // The adaptive compositor only pays for the extra per-pixel stores when
    // something can consume them.
    nds_gpu2d_set_hd_emit(initial_internal_resolution > 1 &&
                          presentation.gl_top);
    const bool hd_textures = g_sonic_pc.hd_textures != 0;
    nds_texture_upscale_set_factor(hd_textures ? 4 : options.texture_upscale);
    const int requested_raster = nds_gpu3d_renderer_prefers_compute()
        ? sonic_texture_raster_preset() : 0;

#if defined(NDS_HAVE_COMPUTE_RENDERER)
    // Activate only after every fallible visible-frontend allocation. From
    // here onward teardown always destroys the compute renderer while this
    // context is current.
    if (requested_raster && !presentation.gl_top &&
        !options.adaptive_screens && options.internal_resolution == 1) {
        if (sonic_apply_internal_resolution(requested_raster, 0, presentation)) {
            presentation.pc_raster_preset = requested_raster;
            presentation.pc_requested_raster = requested_raster;
        } else {
            std::fprintf(stderr, "[sonic-pc] Saved 3D resolution unavailable; using native\n");
        }
    } else if ((presentation.gl_top || options.adaptive_screens ||
                options.internal_resolution > 1 ||
                nds_gpu3d_renderer_policy() == NdsGpu3dRendererPolicy::Compute) &&
               !nds_compute_host_start(presentation.gl_top ? presentation.windows[0] : nullptr, true)) {
        destroy_presentation(presentation);
        SDL_Quit();
        return 1;
    }
    // Auto is allowed to recover from missing/failed GL 4.3. A direct-top
    // presentation was created without an SDL renderer, so rebuild the same
    // windows on the faithful SDL/software path after that fallback.
    if (presentation.gl_top && !nds_compute_host_active()) {
        destroy_presentation(presentation);
        presentation = {};
        if (!create_presentation(options, presentation, false)) {
            SDL_Quit();
            return 1;
        }
    }
    nds_gpu2d_set_direct_present(
        nds_compute_host_has_visible_context());
#else
    if (nds_gpu3d_renderer_policy() == NdsGpu3dRendererPolicy::Auto) {
        std::fprintf(stderr,
            "[gpu3d] OpenGL renderer not built; "
            "automatic fallback to threaded soft\n");
    }
#endif

    sonic_trace_startup("graphics-backend", startup_begin);
    const auto governor_mode =
        options.perf_governor_mode == NdsPerfGovernorMode::Auto &&
        !g_sonic_pc.performance_governor
            ? NdsPerfGovernorMode::Off : options.perf_governor_mode;
    NdsPerfGovernorState perf_governor{};
    nds_perf_governor_init(&perf_governor,
                           governor_mode);
    // Governor off is byte-identical to the pre-governor frontend: the scale,
    // the HD emit flag and the readback latency were all already established
    // above from the options, so there is nothing to apply and no new way to
    // fail at startup.
    if (governor_mode != NdsPerfGovernorMode::Off &&
        !apply_performance_governor_stage(
            options, presentation, perf_governor.stage)) {
        destroy_presentation(presentation);
        SDL_Quit();
        return 1;
    }

    // DS game time comes from the same scheduler clock in every setting.
    // A high refresh display can show a CPU-side blend halfway between two
    // completed native frames. No emulation step is attached to the blend.
    constexpr uint64_t frame_duration_ns = kSystemCyclesPerFrame * 1000000000ull / 33513982ull;
    constexpr uint64_t half_frame_ns = frame_duration_ns / 2;
    constexpr uint32_t blend_audio_floor = kAudioQueueFrames / 2;
    constexpr uint32_t blend_audio_headroom = kAudioFrequency / 30;
    int interpolation_min_refresh_hz = 119; // accepts nominal 119.88 Hz modes
    if (const uint64_t override_hz = environment_u64("NDS_FRAME_INTERPOLATION_MIN_REFRESH"))
        interpolation_min_refresh_hz = static_cast<int>(std::min<uint64_t>(override_hz, 1000));
    const auto required_refresh = [&]() { return interpolation_min_refresh_hz; };
    const bool legacy_interpolation = options.frame_interpolation == NdsFrameInterpolation::Blend;
    bool interpolation_active = false;
    int interpolation_refresh_hz = 0;
    int secondary_refresh_hz = 0;
    uint64_t next_refresh_probe_ns = 0;
    uint64_t real_deadline_ns = 0;
    uint64_t menu_deadline_ns = 0;
    uint64_t menu_interval_ns = 0;

    AudioQueue audio_queue{};
    SDL_AudioSpec want{};
    // The mixer runs once per 1024 DS system cycles. Request its integer host
    // rate directly; the sub-sample remainder is absorbed by the bounded queue
    // instead of producing a roughly once-per-second underrun at 32768 Hz.
    want.freq = kAudioFrequency;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
#if !defined(NDS_HAVE_SDL3)
    want.samples = 1024;
    want.callback = audio_callback;
    want.userdata = &audio_queue;
#endif
    NdsAudioDevice audio = open_audio_device(audio_queue, want);
    if (!audio)
        std::fprintf(stderr, "[sdl] audio unavailable: %s\n", SDL_GetError());

    std::fprintf(stderr,
        "[sdl] controls: gamepad=Player 1 | bottom mouse=touch | "
        "arrows=D-pad | Z=A X=B | A=Y S=X | Q=L W=R | "
        "Enter=Start Backspace=Select | Options: R=PC Settings%s\n",
        options.tab_turbo ? " | hold Tab=turbo" : "");
    if (options.relative_mouse_touch) {
        std::fprintf(stderr,
            "[sdl] relative mouse: click game screen to capture; "
            "Esc or focus loss releases; sensitivity=%u%% invert-y=%s "
            "aim=%s\n",
            static_cast<unsigned>(options.relative_mouse_sensitivity),
            options.relative_mouse_invert_y ? "on" : "off",
            options.relative_mouse_direct_aim ? "direct-unbounded"
                                              : "virtual-touch");
    }
    const bool mph_prime_controls_available =
        options.mph_prime_controls && options.relative_mouse_direct_aim;
    const bool mph_prime_unified_window_focus =
        mph_prime_controls_available &&
        options.mph_prime_unified_window_focus;
    const bool virtual_stylus_available =
        options.virtual_stylus.enabled && !mph_prime_controls_available;
    MphPrimeBindingSet mph_prime_bindings{};
    MphPadBindingSet mph_pad_bindings{};
    if (mph_prime_controls_available) {
        mph_prime_bindings = make_mph_prime_bindings(options.mph_bindings);
        mph_pad_bindings = make_mph_pad_bindings(options.mph_pad_bindings);
        if (!mph_prime_bindings.valid || !mph_pad_bindings.valid) {
            destroy_presentation(presentation);
            SDL_Quit();
            return 1;
        }
        std::fprintf(stderr,
            "[sdl] MPH Prime Controls: melonPrimeDS bindings enabled; "
            "virtual stylus sensitivity=%u%%\n",
            static_cast<unsigned>(
                options.mph_virtual_stylus_sensitivity));
    }
    MphPrimeBinding virtual_stylus_binding =
        parse_mph_prime_binding(options.virtual_stylus.binding);
    MphPrimeBinding virtual_stylus_tap_binding =
        parse_mph_prime_binding(options.virtual_stylus.tap_binding);
    bool virtual_stylus_hold_recognized = true;
    bool virtual_stylus_tap_recognized = true;
    MphPadBinding virtual_stylus_pad_hold =
        parse_mph_pad_binding(options.virtual_stylus.pad_hold_binding,
                              &virtual_stylus_hold_recognized);
    MphPadBinding virtual_stylus_pad_tap =
        parse_mph_pad_binding(options.virtual_stylus.pad_tap_binding,
                              &virtual_stylus_tap_recognized);
    if (virtual_stylus_available &&
        ((virtual_stylus_binding.kind == MphPrimeInputKind::None &&
          binding_name_lower(options.virtual_stylus.binding) != "none" &&
          binding_name_lower(options.virtual_stylus.binding) != "unbound") ||
         (virtual_stylus_tap_binding.kind == MphPrimeInputKind::None &&
          binding_name_lower(options.virtual_stylus.tap_binding) != "none" &&
          binding_name_lower(options.virtual_stylus.tap_binding) != "unbound") ||
         !virtual_stylus_hold_recognized ||
         !virtual_stylus_tap_recognized)) {
        std::fprintf(stderr,
            "[sdl] invalid Virtual Stylus binding "
            "(key=%s tap=%s pad_hold=%s pad_tap=%s)\n",
            options.virtual_stylus.binding.c_str(),
            options.virtual_stylus.tap_binding.c_str(),
            options.virtual_stylus.pad_hold_binding.c_str(),
            options.virtual_stylus.pad_tap_binding.c_str());
        destroy_presentation(presentation);
        SDL_Quit();
        return 1;
    }
    if (virtual_stylus_available) {
        std::fprintf(stderr,
            "[sdl] Virtual Stylus: hold %s or %s; tap %s/%s or mouse left; "
            "sensitivity=%u%% pad=%u%%\n",
            options.virtual_stylus.binding.c_str(),
            options.virtual_stylus.pad_hold_binding.c_str(),
            options.virtual_stylus.tap_binding.c_str(),
            options.virtual_stylus.pad_tap_binding.c_str(),
            static_cast<unsigned>(options.virtual_stylus.sensitivity),
            static_cast<unsigned>(options.virtual_stylus.pad_sensitivity));
    }

    SDL_GameController* controller = open_first_controller();
    SDL_JoystickID controller_id = controller
        ? sdl_controller_id(controller)
        : -1;
    uint16_t keyboard_pressed = 0;
    uint16_t controller_pressed = 0;
    uint16_t mouse_pressed = 0;
    unsigned title_start_frames = 0;
    unsigned options_back_frames = 0;
    uint16_t mph_prime_pressed = 0;
    // Left analog stick mapped to the D-pad (movement in MPH, menus
    // everywhere), kept separate from button-event state so a wobbling
    // stick never fights explicit D-pad presses.
    uint16_t stick_pressed = 0;
    auto publish_keys = [&]() {
        nds_set_key_mask(static_cast<uint16_t>(
            0x0FFFu &
            ~(keyboard_pressed | controller_pressed | mouse_pressed |
              mph_prime_pressed | stick_pressed | (title_start_frames ? 1u << 3 : 0u) |
              (options_back_frames ? 1u << 1 : 0u))));
    };
    publish_keys();
    nds_set_touch(0, 0, false);
    bool running = true;
    RuntimeMenuState runtime_menu_state{};
    runtime_menu_state.running=&running;
    runtime_menu_state.settings_path=sonic_settings_path;
    runtime_menu_state.separate = presentation.separate;
    runtime_menu_state.scaled_raster_available = nds_gpu3d_renderer_prefers_compute() &&
        !presentation.gl_top && !options.adaptive_screens && options.internal_resolution == 1;
#if defined(NDS_HAVE_SDL3)
    if (!presentation.gl_top) {
        runtime_menu_state.apply_vsync = [&](bool enabled) {
            if (!sonic_apply_vsync(presentation, enabled)) return false;
            sonic_reset_history(presentation);
            return true;
        };
    }
#endif
    runtime_menu_state.apply_display = [&](const SonicPcPreferences& previous) {
        const int old_aspect = g_sonic_active_aspect_mode;
        if (g_sonic_pc.aspect_mode != old_aspect &&
            (presentation.separate || presentation.gl_top)) return false;
        g_sonic_active_aspect_mode = g_sonic_pc.aspect_mode;
        if (!sonic_apply_pc_video(presentation, options, &previous)) {
            g_sonic_active_aspect_mode = old_aspect;
            return false;
        }
        const auto width = raster_width();
        if (width == nds_gpu3d_output_width()) return true;
        // Complete queued scanlines before changing their source row stride.
        (void)nds_gpu2d_framebuffer(0);
        if (!nds_gpu3d_resize_output(width)) {
            g_sonic_active_aspect_mode = old_aspect;
            return false;
        }
        nds_gpu2d_set_sonic_panorama(NdsSonicPanorama::None, 0, kScreenWidth, 0);
        sonic_reset_history(presentation);
        return true;
    };
    runtime_menu_state.apply_internal_resolution = [&](int preset, int) {
        if (hd_textures) preset = std::max(preset, kSonic720pPreset);
        if (presentation.gl_top || options.adaptive_screens || options.internal_resolution != 1)
            return false;
        const int active_preset = presentation.pc_governor_stage >= 2u
            ? std::min(preset, 4) : preset;
        const bool applied = active_preset == presentation.pc_raster_preset ||
            sonic_apply_internal_resolution(active_preset, presentation.pc_raster_preset, presentation);
        if (applied) {
            presentation.pc_requested_raster = preset;
            presentation.pc_raster_preset = active_preset;
            for (int screen = 0; screen < 2; ++screen) {
                if (presentation.raster_textures[screen]) SDL_DestroyTexture(presentation.raster_textures[screen]);
                presentation.raster_textures[screen] = nullptr;
                presentation.raster_sizes[screen] = {};
                presentation.raster_ready[screen] = false;
            }
            presentation.raster_failure_logged = false;
            presentation.raster_success_logged = false;
        }
        return applied;
    };
    runtime_menu_state.supports_high_refresh = [&]() {
        return !presentation.gl_top &&
            window_refresh_hz(presentation.windows[0]) >= required_refresh();
    };
    g_sonic_menu=&runtime_menu_state;
    runtime_menu_state.items = sonic_build_menu_items();
    RecompRuntimeUiConfig runtime_menu_config{};
    runtime_menu_config.title = g_sonic_subtitle;
    runtime_menu_config.navigation_help = g_sonic_menu_help;
    runtime_menu_config.text_edit_help = g_sonic_text_help;
    runtime_menu_config.items = runtime_menu_state.items.data();
    runtime_menu_config.item_count =
        runtime_menu_state.items.size();
    runtime_menu_config.callbacks.context = &runtime_menu_state;
    runtime_menu_config.callbacks.get_value = runtime_menu_get_value;
    runtime_menu_config.callbacks.set_value = runtime_menu_set_value;
    runtime_menu_config.callbacks.run_action = runtime_menu_run_action;
    runtime_menu_config.callbacks.is_enabled = runtime_menu_is_enabled;
    runtime_menu_config.callbacks.save = runtime_menu_save;
    runtime_menu_config.callbacks.get_text = runtime_menu_get_text;
    runtime_menu_config.callbacks.set_text = runtime_menu_set_text;
    runtime_menu_config.theme = "nds";
    runtime_menu_config.accept_label = "A / Enter";
    runtime_menu_config.back_label = "B / Backspace";
    RecompRuntimeUi* runtime_ui =
        recomp_runtime_ui_create(&runtime_menu_config);
    runtime_menu_state.ui=runtime_ui;
    if (runtime_ui) recomp_runtime_ui_set_backdrop(runtime_ui, 0.0f, 1.0f);
    if (!runtime_ui) { std::fprintf(stderr, "[sdl] runtime menu unavailable\n"); }
    bool compute_failed = false;
    bool mouse_down = false;
    bool touch_release_pending = false;
    uint32_t touch_frames_held = 0;
    int64_t relative_delta_x = 0;
    int64_t relative_delta_y = 0;
    uint64_t relative_direct_writes = 0;
    uint64_t mph_prime_key_downs = 0;
    uint64_t mph_prime_mouse_downs = 0;
    NdsRelativeMouseTouch relative_mouse;
    std::array<bool, static_cast<size_t>(MphPrimeAction::Count)>
        mph_prime_held{};
    MphTouchSequence mph_touch_sequence{};
    float mph_virtual_x = 128.0f;
    float mph_virtual_y = 96.0f;
    // â”€â”€ Gamepad dual-stick state â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
    // Right stick + triggers drive Prime Controls camera aim and fire,
    // engaging while used and idling back out so the touchscreen and menus
    // keep working when the sticks rest.
    bool mph_prime_pad_engaged = false;
    bool virtual_stylus_pointer_held = false;
    bool virtual_stylus_pad_held = false;
    bool virtual_stylus_tap_held = false;
    bool virtual_stylus_capture_owned = false;
    float virtual_stylus_pad_velocity_x = 0.0f;
    float virtual_stylus_pad_velocity_y = 0.0f;
    float virtual_stylus_pad_rem_x = 0.0f;
    float virtual_stylus_pad_rem_y = 0.0f;
    bool virtual_stylus_pad_trigger_left_held = false;
    bool virtual_stylus_pad_trigger_right_held = false;
    int mph_pad_idle_frames = 0;
    float mph_pad_aim_rem_x = 0.0f;
    float mph_pad_aim_rem_y = 0.0f;
    int32_t mph_pad_frame_x = 0;
    int32_t mph_pad_frame_y = 0;
    bool mph_pad_trigger_left_held = false;
    bool mph_pad_trigger_right_held = false;
    uint64_t mph_pad_aim_writes = 0;
    bool runtime_stick_held = false;
    RecompRuntimeUiInput runtime_stick_input =
        RECOMP_RUNTIME_UI_INPUT_DOWN;
    uint32_t runtime_stick_frames = 0;
    auto mph_prime_active = [&]() {
        return mph_prime_controls_available &&
               (relative_mouse.captured() || mph_prime_pad_engaged);
    };
    auto virtual_stylus_active = [&]() {
        return virtual_stylus_available &&
               (virtual_stylus_pointer_held || virtual_stylus_pad_held);
    };
    auto update_mph_prime_pressed = [&]() {
        uint16_t mask = 0;
        const bool virtual_stylus =
            mph_prime_held[static_cast<size_t>(
                MphPrimeAction::VirtualStylus)];
        for (size_t i = 0; i < mph_prime_held.size(); ++i) {
            if (!mph_prime_held[i]) continue;
            const auto action = static_cast<MphPrimeAction>(i);
            if (virtual_stylus &&
                (action == MphPrimeAction::Shoot ||
                 action == MphPrimeAction::ScanShoot)) {
                continue;
            }
            mask |= mph_prime_hold_mask(action);
        }
        mph_prime_pressed = mask;
        publish_keys();
    };
    auto clear_mph_prime_controls = [&]() {
        mph_prime_held.fill(false);
        mph_prime_pressed = 0;
        mph_touch_sequence = {};
    };
    auto is_presentation_window = [&](uint32_t window_id) {
        return window_id == presentation.window_ids[0] ||
               window_id == presentation.window_ids[1];
    };
    auto presentation_window_focus_index = [&](uint32_t window_id) {
        if (window_id == presentation.window_ids[0]) return 0;
        if (presentation.separate &&
            window_id == presentation.window_ids[1]) {
            return 1;
        }
        return -1;
    };
    auto set_mph_prime_action = [&](MphPrimeAction action, bool down,
                                    bool repeat) {
        const size_t index = static_cast<size_t>(action);
        const uint16_t mask = mph_prime_hold_mask(action);
        if (mask != 0 ||
            action == MphPrimeAction::VirtualStylus) {
            mph_prime_held[index] = down;
            update_mph_prime_pressed();
            return true;
        }
        if (down && !repeat)
            start_mph_touch_action(action, mph_touch_sequence);
        return true;
    };
    auto process_mph_prime_key = [&](SDL_Scancode key, bool down,
                                     bool repeat) {
        if (!mph_prime_controls_available) return false;
        bool consumed = false;
        for (size_t i = 0; i < mph_prime_bindings.bindings.size(); ++i) {
            if (!binding_matches_key(mph_prime_bindings.bindings[i], key))
                continue;
            consumed = true;
            set_mph_prime_action(static_cast<MphPrimeAction>(i), down,
                                 repeat);
        }
        if (consumed && down && !repeat)
            ++mph_prime_key_downs;
        return consumed;
    };
    // Pad buttons bound to Prime actions are consumed here (never also sent
    // as raw DS buttons). Unlike the keyboard path this gates on
    // availability, not on active capture: pressing a bound button is
    // itself the pad's engage gesture.
    auto process_mph_prime_pad = [&](MphPadInputKind kind,
                                     SDL_GameControllerButton button,
                                     bool down) {
        if (!mph_prime_controls_available) return false;
        bool consumed = false;
        for (size_t i = 0; i < mph_pad_bindings.bindings.size(); ++i) {
            const MphPadBinding& binding = mph_pad_bindings.bindings[i];
            if (binding.kind != kind) continue;
            if (kind == MphPadInputKind::Button &&
                binding.button != button) {
                continue;
            }
            consumed = true;
            if (down) {
                mph_prime_pad_engaged = true;
                mph_pad_idle_frames = 0;
            }
            set_mph_prime_action(static_cast<MphPrimeAction>(i), down,
                                 false);
        }
        return consumed;
    };
    auto process_mph_prime_mouse = [&](uint8_t button, bool down,
                                       bool repeat) {
        if (!mph_prime_active()) return false;
        bool consumed = false;
        for (size_t i = 0; i < mph_prime_bindings.bindings.size(); ++i) {
            if (!binding_matches_mouse(mph_prime_bindings.bindings[i],
                                       button)) {
                continue;
            }
            consumed = true;
            set_mph_prime_action(static_cast<MphPrimeAction>(i), down,
                                 repeat);
        }
        if (consumed && down && !repeat)
            ++mph_prime_mouse_downs;
        return consumed;
    };
    auto release_virtual_stylus_capture = [&]() {
        if (!virtual_stylus_capture_owned) return;
        if (!relative_mouse.captured()) {
            sdl_set_relative_mouse_mode(presentation.windows[0], false);
            SDL_CaptureMouse(SDL_FALSE);
        }
        virtual_stylus_capture_owned = false;
    };
    auto stop_virtual_stylus_pad = [&]() {
        virtual_stylus_pad_velocity_x = 0.0f;
        virtual_stylus_pad_velocity_y = 0.0f;
    };
    auto clear_virtual_stylus = [&]() {
        virtual_stylus_pointer_held = false;
        virtual_stylus_pad_held = false;
        virtual_stylus_tap_held = false;
        stop_virtual_stylus_pad();
        virtual_stylus_pad_rem_x = 0.0f;
        virtual_stylus_pad_rem_y = 0.0f;
        nds_set_touch(0, 0, false);
        release_virtual_stylus_capture();
    };
    auto capture_virtual_stylus_mouse = [&]() {
        if (!virtual_stylus_available || virtual_stylus_capture_owned ||
            relative_mouse.captured()) {
            return;
        }
        if (!sdl_set_relative_mouse_mode(presentation.windows[0], true)) {
            std::fprintf(stderr,
                         "[sdl] Virtual Stylus capture failed: %s\n",
                         SDL_GetError());
            return;
        }
        SDL_CaptureMouse(SDL_TRUE);
        SDL_GetRelativeMouseState(nullptr, nullptr);
        virtual_stylus_capture_owned = true;
    };
    auto set_virtual_stylus_pointer_hold = [&](bool down) {
        if (!virtual_stylus_available) return false;
        virtual_stylus_pointer_held = down;
        if (down)
            capture_virtual_stylus_mouse();
        else if (!virtual_stylus_pad_held) {
            virtual_stylus_tap_held = false;
            release_virtual_stylus_capture();
            nds_set_touch(0, 0, false);
        }
        return true;
    };
    auto set_virtual_stylus_pad_hold = [&](bool down) {
        if (!virtual_stylus_available) return false;
        virtual_stylus_pad_held = down;
        if (!down) stop_virtual_stylus_pad();
        if (!down && !virtual_stylus_pointer_held) {
            virtual_stylus_tap_held = false;
            nds_set_touch(0, 0, false);
        }
        return true;
    };
    auto process_virtual_stylus_key = [&](SDL_Scancode key, bool down) {
        if (binding_matches_key(virtual_stylus_binding, key))
            return set_virtual_stylus_pointer_hold(down);
        if (binding_matches_key(virtual_stylus_tap_binding, key)) {
            if (down) {
                if (!virtual_stylus_active()) return true;
                virtual_stylus_tap_held = true;
            } else {
                virtual_stylus_tap_held = false;
            }
            return true;
        }
        return false;
    };
    auto process_virtual_stylus_mouse_hold = [&](uint8_t button, bool down) {
        return binding_matches_mouse(virtual_stylus_binding, button) &&
               set_virtual_stylus_pointer_hold(down);
    };
    auto process_virtual_stylus_mouse_tap = [&](uint8_t button, bool down) {
        if (!binding_matches_mouse(virtual_stylus_tap_binding, button))
            return false;
        if (down) {
            if (!virtual_stylus_active()) return true;
            virtual_stylus_tap_held = true;
        } else {
            virtual_stylus_tap_held = false;
        }
        return true;
    };
    auto process_virtual_stylus_pad = [&](MphPadInputKind kind,
                                          SDL_GameControllerButton button,
                                          bool down) {
        if (pad_binding_matches(virtual_stylus_pad_hold, kind, button))
            return set_virtual_stylus_pad_hold(down);
        if (virtual_stylus_active() &&
            pad_binding_matches(virtual_stylus_pad_tap, kind, button)) {
            virtual_stylus_tap_held = down;
            return true;
        }
        return false;
    };
    auto release_relative_mouse = [&]() {
        if (relative_mouse.captured()) {
            sdl_set_relative_mouse_mode(presentation.windows[0], false);
            SDL_CaptureMouse(SDL_FALSE);
            relative_mouse.release();
            nds_set_touch(0, 0, false);
            std::fprintf(stderr, "[sdl] relative mouse released\n");
        }
        if (mouse_pressed != 0) {
            mouse_pressed = 0;
            publish_keys();
        }
        clear_mph_prime_controls();
        clear_virtual_stylus();
        publish_keys();
        relative_delta_x = 0;
        relative_delta_y = 0;
    };
    auto capture_relative_mouse = [&]() {
        if (!options.relative_mouse_touch || relative_mouse.captured())
            return;
        if (!sdl_set_relative_mouse_mode(presentation.windows[0], true)) {
            std::fprintf(stderr,
                         "[sdl] relative mouse capture failed: %s\n",
                         SDL_GetError());
            return;
        }
        SDL_CaptureMouse(SDL_TRUE);
        SDL_GetRelativeMouseState(nullptr, nullptr);
        relative_mouse.capture(options.relative_mouse_sensitivity,
                               options.relative_mouse_invert_y);
        if (mph_prime_controls_available && keyboard_pressed != 0) {
            keyboard_pressed = 0;
            publish_keys();
        }
        nds_set_touch(relative_mouse.x(), relative_mouse.y(), true);
        std::fprintf(stderr, "[sdl] relative mouse captured\n");
    };
    uint64_t shown_frames = 0;
    uint64_t real_presents = 0;
    uint64_t synthetic_presents = 0;
    FrameBlendCache blend_cache{};
    uint64_t fps_frames = 0;
    uint64_t fps_start = SDL_GetPerformanceCounter();
    const uint64_t frequency = SDL_GetPerformanceFrequency();
    const uint64_t soak_frames = environment_u64("NDS_FRONTEND_MAX_FRAMES");
    const bool print_stats = std::getenv("NDS_FRONTEND_STATS") != nullptr;
    const bool require_audio =
        std::getenv("NDS_FRONTEND_REQUIRE_AUDIO") != nullptr;
    const bool selftest_menu =
        std::getenv("NDS_FRONTEND_SELFTEST_MENU") != nullptr;
    const bool selftest_relative_mouse =
        std::getenv("NDS_FRONTEND_SELFTEST_RELATIVE_MOUSE") != nullptr;
    const uint64_t relative_mouse_selftest_start_vblank =
        environment_u64("NDS_FRONTEND_SELFTEST_RELATIVE_MOUSE_VBLANK");
    const bool sonic_rom = options.savestate_rom_sha1 ==
        "bc617530bb9b6e4179f2e54d7816c38676812dde";
    nds_io_set_deferred_cartridge_save(sonic_rom);
    const bool sonic_direct_boot = sonic_rom && options.boot_mode == NdsBootMode::Direct;
    bool audio_started = false;
    // Sonic Rush boots directly into the publisher sequence. Charging the
    // firmware boot buffer here slows that sequence while the queue glides
    // down to its normal playback size.
    uint32_t audio_start_threshold = sonic_direct_boot ? kAudioQueueFrames : kAudioStartFrames;
    bool audio_queue_error = false;
    uint64_t audio_presentation_epoch = nds_spu_presentation_epoch();
    bool turbo_pressed = false;
    bool turbo_active = false;
    bool focus_release_pending = false;
    bool presentation_window_focused[2] = {
        (SDL_GetWindowFlags(presentation.windows[0]) &
         SDL_WINDOW_INPUT_FOCUS) != 0,
        presentation.separate &&
            (SDL_GetWindowFlags(presentation.windows[1]) &
             SDL_WINDOW_INPUT_FOCUS) != 0,
    };
    auto any_presentation_window_focused = [&]() {
        return presentation_window_focused[0] ||
               (presentation.separate && presentation_window_focused[1]);
    };
    auto clear_tab_turbo = [&]() {
        if (options.tab_turbo) turbo_pressed = false;
    };
    auto runtime_menu_open = [&]() {
        return runtime_ui && recomp_runtime_ui_is_open(runtime_ui);
    };
    auto clear_gameplay_input_for_runtime_menu = [&]() {
        release_relative_mouse();
        keyboard_pressed = 0;
        controller_pressed = 0;
        stick_pressed = 0;
        mouse_pressed = 0;
        mph_prime_pressed = 0;
        mph_prime_pad_engaged = false;
        mph_pad_trigger_left_held = false;
        mph_pad_trigger_right_held = false;
        virtual_stylus_pad_trigger_left_held = false;
        virtual_stylus_pad_trigger_right_held = false;
        turbo_pressed = false;
        clear_mph_prime_controls();
        clear_virtual_stylus();
        nds_set_touch(0, 0, false);
        publish_keys();
    };
    auto finish_runtime_menu_input = [&](bool was_open) {
        if (runtime_menu_state.close_requested) {
            runtime_menu_state.capture_kind=0;
            runtime_menu_state.close_requested = false;
            if (runtime_ui) recomp_runtime_ui_close(runtime_ui);
        }
        if (was_open && !runtime_menu_open())runtime_menu_state.capture_kind=0;
        if (was_open != runtime_menu_open())clear_gameplay_input_for_runtime_menu();
    };
    uint32_t audio_pace_floor = kAudioQueueFrames;
    uint32_t audio_min_queue = std::numeric_limits<uint32_t>::max();
    uint32_t audio_max_queue = 0;
    bool sonic_menu_paused=false;
    SonicContinuousCamera continuous_camera;
    uint64_t host_key_presses = 0;
    uint64_t host_touch_presses = 0;
    int last_touch_event_x = -1;
    int last_touch_event_y = -1;
    bool selftest_key_down = false;
    bool selftest_key_up = false;
    bool selftest_touch_down = false;
    bool selftest_touch_up = false;
    bool selftest_event_error = false;
    unsigned relative_mouse_selftest_stage = 0;
    bool relative_mouse_selftest_error = false;
    uint64_t phase_emu_ticks = 0;
    uint64_t phase_present_ticks = 0;
    uint64_t phase_adaptive_ticks = 0;
    uint64_t phase_upload_ticks = 0;
    uint64_t phase_draw_ticks = 0;
    uint64_t phase_swap_ticks = 0;
    uint64_t phase_drain_ticks = 0;
    uint64_t governor_last_underruns = 0;
    NdsGpu3dProfile governor_gpu3d_profile{};
    nds_gpu3d_profile(&governor_gpu3d_profile);
    uint64_t governor_last_compute_map_ns =
        governor_gpu3d_profile.compute_readback_ns;
    g_live_stats = {};
    g_live_stats.active = 1;
    g_live_stats.freq = frequency;
    g_black_band = {};
    g_input_debug = {};
    nds_diagnostics_start_performance_log(options);
    nds_perf_governor_history_reset();
    if (perf_governor.stage != 0u) {
        nds_perf_governor_record_transition(
            0, perf_governor.stage, NdsPerfGovernorReason::Initial, 0,
            false, false);
        nds_diagnostics_note_perf_governor_transition(
            0, perf_governor.stage, "initial");
    }
    auto publish_input_debug = [&]() {
        g_input_debug.active = 1;
        g_input_debug.mph_prime_controls_available =
            mph_prime_controls_available ? 1 : 0;
        g_input_debug.mph_prime_controls_active =
            mph_prime_active() ? 1 : 0;
        g_input_debug.virtual_stylus_available =
            virtual_stylus_available ? 1 : 0;
        g_input_debug.virtual_stylus_active =
            virtual_stylus_active() ? 1 : 0;
        g_input_debug.virtual_stylus_tap_held =
            virtual_stylus_tap_held ? 1 : 0;
        g_input_debug.relative_mouse_captured =
            relative_mouse.captured() ? 1 : 0;
        g_input_debug.keyboard_pressed = keyboard_pressed;
        g_input_debug.mouse_pressed = mouse_pressed;
        g_input_debug.mph_prime_pressed = mph_prime_pressed;
        g_input_debug.stick_pressed = stick_pressed;
        g_input_debug.pad_engaged = mph_prime_pad_engaged ? 1 : 0;
        g_input_debug.pad_aim_writes = mph_pad_aim_writes;
        g_input_debug.published_key_mask = static_cast<uint16_t>(
            0x0FFFu & ~(keyboard_pressed | controller_pressed |
                        mouse_pressed | mph_prime_pressed |
                        stick_pressed));
        g_input_debug.relative_direct_writes = relative_direct_writes;
        g_input_debug.mph_prime_key_downs = mph_prime_key_downs;
        g_input_debug.mph_prime_mouse_downs = mph_prime_mouse_downs;
        g_input_debug.virtual_stylus_x =
            static_cast<int>(std::lround(mph_virtual_x));
        g_input_debug.virtual_stylus_y =
            static_cast<int>(std::lround(mph_virtual_y));
        g_input_debug.top_window_id = presentation.window_ids[0];
        g_input_debug.bottom_window_id = presentation.touch_window_id();
        g_input_debug.bottom_content_left = bottom_content_left;
        g_input_debug.separate = presentation.separate ? 1 : 0;
    };
    publish_input_debug();
    uint64_t max_emu_ticks = 0;
    uint64_t max_emu_frame = 0;
    uint64_t slow_frames_32ms = 0;
    uint64_t last_underruns_seen = 0;
    uint64_t first_underrun_frame = 0;
    uint64_t last_underrun_frame = 0;
    const uint64_t soak_start = SDL_GetPerformanceCounter();
    std::string savestate_notice;
    uint64_t savestate_notice_until = 0;

#if defined(NDS_HAVE_SDL3)
    SDL_Cursor* glove_cursor = sonic_create_glove_cursor();
    if (!glove_cursor || !SDL_SetCursor(glove_cursor))
        std::fprintf(stderr, "[sonic-pc] Could not set glove cursor: %s\n", SDL_GetError());
#endif

    uint32_t previous_touch_window_id = presentation.touch_window_id();
    while (running) {
        const uint32_t touch_window_id = presentation.touch_window_id();
        if (touch_window_id != previous_touch_window_id) {
            mouse_down = false;
            touch_release_pending = false;
            previous_touch_window_id = touch_window_id;
        }
#if defined(NDS_HAVE_COMPUTE_RENDERER)
        if (!nds_compute_host_make_current()) {
            std::fprintf(stderr, "[gpu3d] lost compute GL context: %s\n",
                         SDL_GetError());
            compute_failed = true;
            running = false;
            break;
        }
#endif
        // Play-mode debug surface: execute any pending TCP command at this
        // between-frames safe point (no-op when no pump was started or no
        // client is connected). See debug_server.h.
        publish_input_debug();
        debug_pump();
        const uint64_t current_audio_epoch = nds_spu_presentation_epoch();
        if (current_audio_epoch != audio_presentation_epoch) {
            // A state load abandoned the samples already buffered in SDL.
            // Pause the callback/stream before clearing it, then use the normal
            // short steady-state prebuffer to restart from restored guest time.
            pause_audio(audio, true);
            clear_audio_queue(audio, audio_queue);
            audio_queue.started.store(false, std::memory_order_relaxed);
            audio_started = false;
            audio_start_threshold = kAudioQueueFrames;
            audio_pace_floor = kAudioQueueFrames;
            audio_presentation_epoch = current_audio_epoch;
        }
        if (selftest_menu) {
            const NdsEventCounts& counts = nds_event_counts();
            SDL_Event injected{};
            if (!selftest_key_down && counts.vblank9 >= 10) {
                injected.type = SDL_KEYDOWN;
                sdl_set_event_scancode(injected, SDL_SCANCODE_Q);
                injected.key.repeat = 0;
                selftest_event_error |= !sdl_push_event(injected);
                selftest_key_down = true;
            } else if (selftest_key_down && !selftest_key_up &&
                       counts.vblank9 >= 12) {
                injected.type = SDL_KEYUP;
                sdl_set_event_scancode(injected, SDL_SCANCODE_Q);
                injected.key.repeat = 0;
                selftest_event_error |= !sdl_push_event(injected);
                selftest_key_up = true;
            }
            if (!selftest_touch_down && g_insn_count[0] >= 42300000) {
                injected = {};
                injected.type = SDL_MOUSEBUTTONDOWN;
                injected.button.windowID = presentation.window_ids[1];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, true);
                // Synthetic events use window pixels; the SDL3 frontend path
                // converts absolute mouse positions into logical DS-space.
                injected.button.x =
                    (bottom_content_left + 127) * kWindowScale;
                injected.button.y = (presentation.separate
                    ? 180 : 192 + 180) * kWindowScale;
                selftest_event_error |= !sdl_push_event(injected);
                selftest_touch_down = true;
            } else if (selftest_touch_down && !selftest_touch_up &&
                       counts.vblank9 >= 116) {
                injected = {};
                injected.type = SDL_MOUSEBUTTONUP;
                injected.button.windowID = presentation.window_ids[1];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, false);
                injected.button.x =
                    (bottom_content_left + 127) * kWindowScale;
                injected.button.y = (presentation.separate
                    ? 180 : 192 + 180) * kWindowScale;
                selftest_event_error |= !sdl_push_event(injected);
                selftest_touch_up = true;
            }
        }
        if (selftest_relative_mouse) {
            SDL_Event injected{};
            if (relative_mouse_selftest_stage == 0 && shown_frames >= 2 &&
                (relative_mouse_selftest_start_vblank == 0 ||
                 nds_event_counts().vblank9 >=
                     relative_mouse_selftest_start_vblank)) {
                std::fprintf(stderr,
                    "[sdl] relative mouse self-test starting at VBlank %llu\n",
                    static_cast<unsigned long long>(
                        nds_event_counts().vblank9));
                relative_mouse_selftest_error |=
                    !options.relative_mouse_touch ||
                    options.relative_mouse_fire_mask == 0;
                SDL_RaiseWindow(presentation.windows[0]);
                injected.type = SDL_MOUSEBUTTONDOWN;
                injected.button.windowID = presentation.window_ids[0];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, true);
                // Stacked first verifies that the bottom logical screen
                // remains touch-only. Separate verifies the traditional
                // top-window capture path.
                injected.button.x = presentation.separate
                    ? 127 * kWindowScale
                    : (bottom_content_left + 127) * kWindowScale;
                injected.button.y = presentation.separate
                    ? 96 * kWindowScale
                    : (kScreenHeight + 96) * kWindowScale;
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 1;
            } else if (relative_mouse_selftest_stage == 1 &&
                       shown_frames >= 3) {
                if (presentation.separate) {
                    relative_mouse_selftest_error |= !relative_mouse.captured();
                    injected.type = SDL_MOUSEMOTION;
                    injected.motion.windowID = presentation.window_ids[0];
                    injected.motion.xrel = 20;
                    injected.motion.yrel = -10;
                    relative_mouse_selftest_stage = 3;
                } else {
                    relative_mouse_selftest_error |= relative_mouse.captured() ||
                        !mouse_down;
                    injected.type = SDL_MOUSEBUTTONUP;
                    injected.button.windowID = presentation.window_ids[0];
                    injected.button.button = SDL_BUTTON_LEFT;
                    sdl_set_mouse_button_state(injected, false);
                    injected.button.x =
                        (bottom_content_left + 127) * kWindowScale;
                    injected.button.y =
                        (kScreenHeight + 96) * kWindowScale;
                    relative_mouse_selftest_stage = 2;
                }
                relative_mouse_selftest_error |= !sdl_push_event(injected);
            } else if (relative_mouse_selftest_stage == 2 &&
                       shown_frames >= 4) {
                relative_mouse_selftest_error |= mouse_down;
                injected.type = SDL_MOUSEBUTTONDOWN;
                injected.button.windowID = presentation.window_ids[0];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, true);
                injected.button.x =
                    (top_content_left + 127) * kWindowScale;
                injected.button.y = 96 * kWindowScale;
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 3;
            } else if (relative_mouse_selftest_stage == 3 &&
                       shown_frames >= 5) {
                relative_mouse_selftest_error |= !relative_mouse.captured();
                injected.type = SDL_MOUSEMOTION;
                injected.motion.windowID = presentation.window_ids[0];
                injected.motion.xrel = 20;
                injected.motion.yrel = -10;
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 4;
            } else if (relative_mouse_selftest_stage == 4 &&
                       shown_frames >= 6) {
                relative_mouse_selftest_error |=
                    options.relative_mouse_direct_aim
                        ? relative_direct_writes == 0
                        : (relative_mouse.x() == 128 &&
                           relative_mouse.y() == 96);
                injected.type = SDL_MOUSEBUTTONDOWN;
                injected.button.windowID = presentation.window_ids[0];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, true);
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 5;
            } else if (relative_mouse_selftest_stage == 5 &&
                       shown_frames >= 7) {
                relative_mouse_selftest_error |=
                    mouse_pressed != options.relative_mouse_fire_mask;
                std::fprintf(stderr,
                    "[sdl] relative mouse fire asserted at VBlank %llu\n",
                    static_cast<unsigned long long>(
                        nds_event_counts().vblank9));
                injected.type = SDL_MOUSEBUTTONUP;
                injected.button.windowID = presentation.window_ids[0];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, false);
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 6;
            } else if (relative_mouse_selftest_stage == 6 &&
                       shown_frames >= 8) {
                relative_mouse_selftest_error |= mouse_pressed != 0;
                injected.type = SDL_KEYDOWN;
                sdl_set_event_scancode(injected, SDL_SCANCODE_ESCAPE);
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 7;
            } else if (relative_mouse_selftest_stage == 7 &&
                       shown_frames >= 9) {
                relative_mouse_selftest_error |=
                    relative_mouse.captured() || mouse_pressed != 0;
                injected.type = SDL_MOUSEBUTTONDOWN;
                injected.button.windowID = presentation.window_ids[0];
                injected.button.button = SDL_BUTTON_LEFT;
                sdl_set_mouse_button_state(injected, true);
                injected.button.x =
                    (top_content_left + 127) * kWindowScale;
                injected.button.y = 96 * kWindowScale;
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 8;
            } else if (relative_mouse_selftest_stage == 8 &&
                       shown_frames >= 10) {
                relative_mouse_selftest_error |= !relative_mouse.captured();
                sdl_make_window_event(
                    injected, SDL_EVENT_WINDOW_FOCUS_LOST,
                    presentation.window_ids[0]);
                relative_mouse_selftest_error |= !sdl_push_event(injected);
                relative_mouse_selftest_stage = 9;
            } else if (relative_mouse_selftest_stage == 9 &&
                       shown_frames >= 11) {
                relative_mouse_selftest_error |=
                    relative_mouse.captured() || mouse_pressed != 0;
                relative_mouse_selftest_stage = 10;
            }
        }
        SDL_Event event{};
        while (SDL_PollEvent(&event)) {
#if defined(NDS_HAVE_SDL3)
            if ((event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST &&
                 event.window.windowID == presentation.window_ids[1]) ||
                event.type == SDL_EVENT_RENDER_TARGETS_RESET || event.type == SDL_EVENT_RENDER_DEVICE_RESET)
                presentation.secondary_black = false;
            if (event.type == SDL_EVENT_RENDER_TARGETS_RESET || event.type == SDL_EVENT_RENDER_DEVICE_RESET) {
                for (auto& history : presentation.history) history.clear();
                presentation.history_due_ns = 0;
            } else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                sonic_reset_history(presentation);
            }
#endif
            convert_mouse_event_to_logical_coordinates(event, presentation);
            if (event.type == SDL_QUIT) {
                release_relative_mouse();
                running = false;
            }
            if (sdl_window_event_is(event, SDL_EVENT_WINDOW_CLOSE_REQUESTED)) {
                release_relative_mouse();
                running = false;
            }
            if (sdl_window_event_is(event, SDL_EVENT_WINDOW_FOCUS_LOST) &&
                is_presentation_window(event.window.windowID)) {
                const int index =
                    presentation_window_focus_index(event.window.windowID);
                if (index >= 0)
                    presentation_window_focused[index] = false;
                if (mph_prime_unified_window_focus)
                    focus_release_pending = true;
                else {
                    release_relative_mouse();
                    clear_tab_turbo();
                }
            }
            if (sdl_window_event_is(event, SDL_EVENT_WINDOW_FOCUS_GAINED) &&
                is_presentation_window(event.window.windowID)) {
                const int index =
                    presentation_window_focus_index(event.window.windowID);
                if (index >= 0)
                    presentation_window_focused[index] = true;
                focus_release_pending = false;
            }
            // NDS_DEBUG_KEYEV=1: trace every polled keyboard event to stderr.
            // Exists because an injected key that vanishes between
            // SDL_PushEvent (debug pump, counted) and this loop is otherwise
            // undiagnosable -- the 2026-08-31 A/B session lost an evening leg
            // to exactly that.
            static const bool debug_keyev = [] {
                const char* v = std::getenv("NDS_DEBUG_KEYEV");
                return v && v[0] == '1';
            }();
            if (debug_keyev &&
                (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)) {
                std::fprintf(stderr, "[keyev] type=%u scancode=%d repeat=%d\n",
                             (unsigned)event.type,
                             (int)sdl_event_scancode(event),
                             (int)event.key.repeat);
            }
            if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
                if (recomp_runtime_ui_wants_text_input(runtime_ui)) {
                    if (event.type == SDL_KEYDOWN && (!event.key.repeat ||
                        event.key.scancode == SDL_SCANCODE_BACKSPACE)) {
                        sonic_handle_address_key(runtime_ui, sdl_event_scancode(event),
                                                 event.key.key, event.key.mod);
                    }
                    continue;
                }
                RecompRuntimeUiInput menu_input{};
                const SDL_Scancode scancode = sdl_event_scancode(event);
                const bool was_open = runtime_menu_open();
                if (!was_open && runtime_ui && g_sonic_options_entry.w &&
                    event.type == SDL_KEYDOWN && !event.key.repeat && (key_bit(scancode) & (1u << 8))) {
                    recomp_runtime_ui_open(runtime_ui);
                    finish_runtime_menu_input(false);
                    continue;
                }
                if(was_open && runtime_menu_state.capture_kind){
                    if(event.type==SDL_KEYDOWN && !event.key.repeat)sonic_capture_binding(runtime_menu_state,true,scancode);
                    continue;
                }
                const bool known = runtime_menu_key_input(
                    scancode, &menu_input);
                if (known && was_open &&
                    recomp_runtime_ui_handle_input(
                        runtime_ui, menu_input, event.type == SDL_KEYDOWN,
                        event.key.repeat)) {
                    finish_runtime_menu_input(was_open);
                    continue;
                }
                if (was_open) {
                    finish_runtime_menu_input(was_open);
                    continue;
                }
            }
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                const SDL_Scancode scancode = sdl_event_scancode(event);
                NdsSavestateSlotCommand state_command{};
                const unsigned function_key = savestate_function_key(scancode);
                const bool state_shortcut = nds_savestate_slot_shortcut(
                    function_key, sdl_event_shift(event), false,
                    &state_command);
                if (state_shortcut) {
                    continuous_camera.restore();
                    const NdsSavestateSlotResult result =
                        nds_savestate_slot_execute(
                            options.savestate_directory,
                            {options.savestate_build_id,
                             options.savestate_rom_sha1},
                            state_command);
                    savestate_notice = result.message;
                    savestate_notice_until = SDL_GetPerformanceCounter() +
                        frequency * 4u;
                    std::fprintf(stderr, "[savestate] %s\n",
                                 result.message.c_str());
                    // Same instant into the perf log. stderr is not in a field
                    // bundle and carries no timestamp; a load re-primes every
                    // diagnostic baseline, so a bundle that cannot see where
                    // the loads were reads the re-priming as a performance
                    // event.
                    nds_diagnostics_note_savestate(
                        state_command.action == NdsSavestateSlotAction::Save
                            ? "save" : "load",
                        state_command.slot, result.success);
                    if (result.success &&
                        state_command.action ==
                            NdsSavestateSlotAction::Load) {
                        // gpu3d_savestate_import() clears the readback-latency
                        // flag as part of installing a fresh renderer, so the
                        // live stage has to be re-established. Skipped once the
                        // governor is terminally disabled: the installed state
                        // is then whatever survived the failure.
                        if (!perf_governor.apply_failed &&
                            governor_mode !=
                                NdsPerfGovernorMode::Off &&
                            !apply_performance_governor_stage(
                                options, presentation,
                                perf_governor.stage)) {
                            nds_perf_governor_mark_apply_failed(
                                &perf_governor);
                            nds_perf_governor_record_transition(
                                perf_governor.stage, perf_governor.stage,
                                NdsPerfGovernorReason::ApplyFailed,
                                shown_frames, perf_governor.stage2_held,
                                true);
                            nds_diagnostics_note_perf_governor_transition(
                                perf_governor.stage, perf_governor.stage,
                                "apply_failed");
                        }
                        blend_cache.lcd_mask = 0;
                        sonic_reset_history(presentation);
                        // A load re-primes the machine, so it also opens a new
                        // digest epoch: it is the only alignment point two
                        // independently launched processes share, since
                        // shown_frames at load time is wall-clock dependent.
                        ++g_frame_digest_epoch;
                        // Guest input registers came from historical state;
                        // the live host controls become authoritative again
                        // before the restored machine executes a round.
                        publish_keys();
                        if (mouse_down) {
                            set_touch_from_mouse(
                                static_cast<float>(last_touch_event_x),
                                static_cast<float>(last_touch_event_y),
                                true, options.screen_layout,
                                bottom_logical_width);
                        } else {
                            nds_set_touch(0, 0, false);
                        }
                    }
                } else if (scancode == SDL_SCANCODE_ESCAPE) {
                    if (relative_mouse.captured() || virtual_stylus_active())
                        release_relative_mouse();
                    else
                        running = false;
                } else if (process_virtual_stylus_key(scancode, true)) {
                    // Consumed by the generic lower-screen pointer helper.
                } else if (process_mph_prime_key(
                               scancode, true, false)) {
                    // Consumed by the MPH-specific keyboard/mouse layer.
                } else if (options.tab_turbo &&
                           scancode == SDL_SCANCODE_TAB) {
                    turbo_pressed = true;
                } else if (mph_prime_active()) {
                    // Prime Controls replaces the normal keyboard keypad map;
                    // unbound keys must not leak through as DS buttons.
                } else if (const uint16_t bit = key_bit(scancode)) {
                    ++host_key_presses;
                    keyboard_pressed |= bit;
                    publish_keys();
                }
            }
            if (event.type == SDL_KEYUP && !event.key.repeat) {
                const SDL_Scancode scancode = sdl_event_scancode(event);
                if (process_virtual_stylus_key(scancode, false)) {
                    // Consumed by the generic lower-screen pointer helper.
                } else if (process_mph_prime_key(
                        scancode, false, false)) {
                    // Consumed by the MPH-specific keyboard/mouse layer.
                } else if (options.tab_turbo &&
                           scancode == SDL_SCANCODE_TAB) {
                    turbo_pressed = false;
                } else if (mph_prime_active()) {
                    // See keydown path: ignore generic keyboard bindings
                    // while the Prime Controls capture owns the keyboard.
                } else if (const uint16_t bit = key_bit(scancode)) {
                    keyboard_pressed &= static_cast<uint16_t>(~bit);
                    publish_keys();
                }
            }
            if (event.type == SDL_CONTROLLERDEVICEADDED && !controller) {
                controller =
                    SDL_GameControllerOpen(sdl_controller_device_id(event));
                if (controller) {
                    controller_id = sdl_controller_id(controller);
                    std::fprintf(stderr,
                                 "[sdl] Player 1 controller: %s\n",
                                 SDL_GameControllerName(controller));
                }
            }
            if (event.type == SDL_CONTROLLERDEVICEREMOVED &&
                controller && sdl_controller_device_id(event) == controller_id) {
                SDL_GameControllerClose(controller);
                controller = nullptr;
                controller_id = -1;
                controller_pressed = 0;
                // Pad-held Prime actions must not survive the device; the
                // keyboard/mouse can re-press theirs on the next event.
                clear_mph_prime_controls();
                clear_virtual_stylus();
                publish_keys();
            }
            if (event.type == SDL_CONTROLLERBUTTONDOWN ||
                event.type == SDL_CONTROLLERBUTTONUP) {
                RecompRuntimeUiInput menu_input{};
                const bool was_open = runtime_menu_open();
                const auto button = static_cast<SDL_GameControllerButton>(sdl_controller_button(event));
                if (recomp_runtime_ui_wants_text_input(runtime_ui)) {
                    if (event.type == SDL_CONTROLLERBUTTONDOWN &&
                        runtime_menu_controller_input(button, &menu_input)) {
                        if (menu_input == RECOMP_RUNTIME_UI_INPUT_ACCEPT)
                            recomp_runtime_ui_edit_text(runtime_ui, RECOMP_RUNTIME_UI_TEXT_CONFIRM);
                        else if (menu_input == RECOMP_RUNTIME_UI_INPUT_BACK ||
                                 menu_input == RECOMP_RUNTIME_UI_INPUT_TOGGLE)
                            recomp_runtime_ui_edit_text(runtime_ui, RECOMP_RUNTIME_UI_TEXT_CANCEL);
                    }
                    continue;
                }
                if(was_open && runtime_menu_state.capture_kind){
                    if(event.type==SDL_CONTROLLERBUTTONDOWN)sonic_capture_binding(runtime_menu_state,false,button);
                    continue;
                }
                if (!was_open && runtime_ui && g_sonic_options_entry.w &&
                    event.type == SDL_CONTROLLERBUTTONDOWN && (controller_bit(button) & (1u << 8))) {
                    recomp_runtime_ui_open(runtime_ui);
                    finish_runtime_menu_input(false);
                    continue;
                }
                if (was_open && runtime_menu_controller_input(button, &menu_input) &&
                    recomp_runtime_ui_handle_input(
                        runtime_ui, menu_input,
                        event.type == SDL_CONTROLLERBUTTONDOWN, false)) {
                    finish_runtime_menu_input(was_open);
                    continue;
                }
                if (was_open) {
                    finish_runtime_menu_input(was_open);
                    continue;
                }
            }
            if (event.type == SDL_CONTROLLERBUTTONDOWN) {
                const auto button = static_cast<SDL_GameControllerButton>(
                    sdl_controller_button(event));
                if (process_virtual_stylus_pad(MphPadInputKind::Button,
                                               button, true)) {
                    // Consumed by the generic lower-screen pointer helper.
                } else if (process_mph_prime_pad(MphPadInputKind::Button, button,
                                          true)) {
                    // Consumed by Prime Controls.
                } else if (const uint16_t bit = controller_bit(button)) {
                    controller_pressed |= bit;
                    publish_keys();
                }
            }
            if (event.type == SDL_CONTROLLERBUTTONUP) {
                const auto button = static_cast<SDL_GameControllerButton>(
                    sdl_controller_button(event));
                if (process_virtual_stylus_pad(MphPadInputKind::Button,
                                               button, false)) {
                    // Consumed by the generic lower-screen pointer helper.
                } else if (process_mph_prime_pad(MphPadInputKind::Button, button,
                                          false)) {
                    // Consumed by Prime Controls.
                } else if (const uint16_t bit = controller_bit(button)) {
                    controller_pressed &= static_cast<uint16_t>(~bit);
                    publish_keys();
                }
            }
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
                event.button.windowID == g_sonic_options_window && g_sonic_options_back.w) {
                const auto& back = g_sonic_options_back;
                if (event.button.x >= back.x && event.button.x < back.x + back.w &&
                    event.button.y >= back.y && event.button.y < back.y + back.h) {
                    if (runtime_menu_open()) {
                        recomp_runtime_ui_handle_input(runtime_ui, RECOMP_RUNTIME_UI_INPUT_BACK, true, false);
                        finish_runtime_menu_input(true);
                    } else {
                        options_back_frames = 2;
                        publish_keys();
                    }
                    continue;
                }
            }
            if (runtime_menu_open() &&
                (event.type == SDL_MOUSEBUTTONDOWN ||
                 event.type == SDL_MOUSEBUTTONUP ||
                 event.type == SDL_MOUSEMOTION)) {
                continue;
            }
            const bool primary_left_down =
                event.type == SDL_MOUSEBUTTONDOWN &&
                event.button.button == SDL_BUTTON_LEFT &&
                event.button.windowID == presentation.window_ids[0];
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
                event.button.windowID == g_sonic_options_window && runtime_ui && g_sonic_options_entry.w) {
                const auto& entry = g_sonic_options_entry;
                if (event.button.x >= entry.x && event.button.x < entry.x + entry.w &&
                    event.button.y >= entry.y && event.button.y < entry.y + entry.h) {
                    recomp_runtime_ui_open(runtime_ui);
                    finish_runtime_menu_input(false);
                    continue;
                }
            }
            if (primary_left_down && g_sonic_title_button.w) {
                const auto& button = g_sonic_title_button;
                if (event.button.x >= button.x && event.button.x < button.x + button.w &&
                    event.button.y >= button.y && event.button.y < button.y + button.h) {
                    // Let the native title handler see a Start press even on a quick click.
                    title_start_frames = 2;
                    publish_keys();
                    continue;
                }
            }
            const bool bottom_left_down =
                event.type == SDL_MOUSEBUTTONDOWN &&
                event.button.button == SDL_BUTTON_LEFT &&
                presentation.separate &&
                touch_window_id && event.button.windowID == touch_window_id;
            const bool relative_left_down =
                primary_left_down ||
                (bottom_left_down && mph_prime_unified_window_focus);
            const SDL_Rect top_hit = sonic_screen_rect(0);
            const auto& bottom_hit = g_sonic_touch_view;
            const NdsLogicalRect stacked_top_screen{
                top_hit.x, top_hit.y, g_sonic_focus_screen == 1 ? 0 : top_hit.w, top_hit.h};
            const NdsLogicalRect stacked_bottom_touch{
                bottom_hit.x, bottom_hit.y, g_sonic_focus_screen == 0 ? 0 : bottom_hit.w, bottom_hit.h};
            const NdsStackedRelativeMouseRoute stacked_left_route =
                primary_left_down && !presentation.separate
                    ? nds_route_stacked_relative_mouse_button(
                        options.relative_mouse_touch,
                        relative_mouse.captured(), stacked_top_screen,
                        stacked_bottom_touch, event.button.x, event.button.y)
                    : NdsStackedRelativeMouseRoute::None;
            bool virtual_stylus_mouse_consumed = false;
            if (event.type == SDL_MOUSEBUTTONDOWN &&
                is_presentation_window(event.button.windowID)) {
                if (process_virtual_stylus_mouse_hold(
                        event.button.button, true)) {
                    virtual_stylus_mouse_consumed = true;
                } else if (process_virtual_stylus_mouse_tap(
                               event.button.button, true)) {
                    virtual_stylus_mouse_consumed = true;
                } else if (event.button.button == SDL_BUTTON_LEFT &&
                           virtual_stylus_active()) {
                    virtual_stylus_tap_held = true;
                    virtual_stylus_mouse_consumed = true;
                }
            }
            if (!virtual_stylus_mouse_consumed &&
                relative_left_down && options.relative_mouse_touch &&
                (presentation.separate ||
                 stacked_left_route ==
                     NdsStackedRelativeMouseRoute::AcquireRelative ||
                 stacked_left_route ==
                     NdsStackedRelativeMouseRoute::CapturedButton)) {
                if (!relative_mouse.captured()) {
                    // The acquisition click only captures; the next click is
                    // the first guest fire press, avoiding an accidental shot.
                    capture_relative_mouse();
                } else if (process_mph_prime_mouse(
                               event.button.button, true, false)) {
                    // Consumed by Prime Controls.
                } else if (options.relative_mouse_fire_mask != 0) {
                    mouse_pressed |= options.relative_mouse_fire_mask;
                    publish_keys();
                }
            }
            if (!virtual_stylus_mouse_consumed &&
                event.type == SDL_MOUSEBUTTONDOWN &&
                event.button.button != SDL_BUTTON_LEFT &&
                (event.button.windowID == presentation.window_ids[0] ||
                 (mph_prime_unified_window_focus &&
                  is_presentation_window(event.button.windowID))) &&
                process_mph_prime_mouse(event.button.button, true, false)) {
                // Consumed by Prime Controls.
            }
            if (event.type == SDL_MOUSEBUTTONUP &&
                is_presentation_window(event.button.windowID)) {
                if (process_virtual_stylus_mouse_hold(
                        event.button.button, false)) {
                    virtual_stylus_mouse_consumed = true;
                } else if (process_virtual_stylus_mouse_tap(
                               event.button.button, false)) {
                    virtual_stylus_mouse_consumed = true;
                } else if (event.button.button == SDL_BUTTON_LEFT &&
                           virtual_stylus_tap_held) {
                    virtual_stylus_tap_held = false;
                    virtual_stylus_mouse_consumed = true;
                }
            }
            if (!virtual_stylus_mouse_consumed &&
                event.type == SDL_MOUSEBUTTONUP &&
                (event.button.windowID == presentation.window_ids[0] ||
                 (mph_prime_unified_window_focus &&
                  is_presentation_window(event.button.windowID))) &&
                relative_mouse.captured()) {
                if (process_mph_prime_mouse(
                        event.button.button, false, false)) {
                    // Consumed by Prime Controls.
                } else if (event.button.button == SDL_BUTTON_LEFT &&
                           mouse_pressed != 0) {
                    mouse_pressed &= static_cast<uint16_t>(
                        ~options.relative_mouse_fire_mask);
                    publish_keys();
                }
            }
            if (!virtual_stylus_mouse_consumed &&
                event.type == SDL_MOUSEBUTTONDOWN &&
                event.button.button == SDL_BUTTON_LEFT &&
                touch_window_id && event.button.windowID == touch_window_id &&
                !(mph_prime_unified_window_focus &&
                  relative_mouse.captured()) &&
                (presentation.separate
                    ? event.button.x >= bottom_content_left &&
                          event.button.x < bottom_content_left + kScreenWidth
                    : stacked_left_route ==
                          NdsStackedRelativeMouseRoute::Touchscreen)) {
                mouse_down = true;
                ++host_touch_presses;
                last_touch_event_x = event.button.x;
                last_touch_event_y = event.button.y;
                touch_release_pending = false;
                touch_frames_held = 0;
                set_touch_from_mouse(event.button.x, event.button.y, true,
                                     options.screen_layout,
                                     bottom_logical_width);
            }
            if (!virtual_stylus_mouse_consumed &&
                event.type == SDL_MOUSEBUTTONUP &&
                event.button.button == SDL_BUTTON_LEFT &&
                touch_window_id && event.button.windowID == touch_window_id &&
                mouse_down) {
                mouse_down = false;
                // A host click can begin and end while the emulation thread is
                // rendering one slow frame. Keep such a click asserted long
                // enough for the ARM7 touchscreen polling path to observe it.
                if (touch_frames_held < 2)
                    touch_release_pending = true;
                else
                    set_touch_from_mouse(event.button.x, event.button.y, false,
                                         options.screen_layout,
                                         bottom_logical_width);
            }
            if (event.type == SDL_MOUSEMOTION && mouse_down &&
                touch_window_id && event.motion.windowID == touch_window_id)
                set_touch_from_mouse(event.motion.x, event.motion.y, true,
                                     options.screen_layout,
                                     bottom_logical_width);
            if (event.type == SDL_MOUSEMOTION &&
                virtual_stylus_active() &&
                (event.motion.windowID == presentation.window_ids[0] ||
                 is_presentation_window(event.motion.windowID) ||
                 event.motion.windowID == 0)) {
                mph_virtual_x +=
                    static_cast<float>(event.motion.xrel) *
                    options.virtual_stylus.sensitivity * 0.01f;
                mph_virtual_y +=
                    static_cast<float>(event.motion.yrel) *
                    (256.0f / 192.0f) *
                    options.virtual_stylus.sensitivity * 0.01f;
                mph_virtual_x = std::clamp(mph_virtual_x, 0.0f, 255.0f);
                mph_virtual_y = std::clamp(mph_virtual_y, 0.0f, 191.0f);
            } else if (event.type == SDL_MOUSEMOTION &&
                relative_mouse.captured() &&
                (event.motion.windowID == presentation.window_ids[0] ||
                 (mph_prime_unified_window_focus &&
                  is_presentation_window(event.motion.windowID)) ||
                 event.motion.windowID == 0)) {
                const bool prime_virtual_stylus = mph_prime_active() &&
                    mph_prime_held[static_cast<size_t>(
                        MphPrimeAction::VirtualStylus)];
                if (prime_virtual_stylus) {
                    mph_virtual_x +=
                        static_cast<float>(event.motion.xrel) *
                        options.mph_virtual_stylus_sensitivity * 0.01f;
                    mph_virtual_y +=
                        static_cast<float>(event.motion.yrel) *
                        (256.0f / 192.0f) *
                        options.mph_virtual_stylus_sensitivity * 0.01f;
                    mph_virtual_x = std::clamp(mph_virtual_x, 0.0f, 255.0f);
                    mph_virtual_y = std::clamp(mph_virtual_y, 0.0f, 191.0f);
                } else if (options.relative_mouse_direct_aim) {
                    relative_delta_x += event.motion.xrel;
                    relative_delta_y += event.motion.yrel;
                } else if (relative_mouse.move(event.motion.xrel,
                                               event.motion.yrel)) {
                    nds_set_touch(relative_mouse.x(), relative_mouse.y(), true);
                }
            }
            if (sdl_window_event_is(event, SDL_EVENT_WINDOW_MOUSE_LEAVE) &&
                mouse_down &&
                touch_window_id && event.window.windowID == touch_window_id) {
                mouse_down = false;
                if (touch_frames_held < 2)
                    touch_release_pending = true;
                else
                    nds_set_touch(0, 0, false);
            }
        }
        if (focus_release_pending) {
            if (!any_presentation_window_focused()) {
                release_relative_mouse();
                clear_tab_turbo();
            }
            focus_release_pending = false;
        }

        // â”€â”€ Gamepad dual-stick poll (once per shown frame) â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
        mph_pad_frame_x = 0;
        mph_pad_frame_y = 0;
        if (controller) {
            // Left stick -> D-pad, with hysteresis so a stick resting near
            // a threshold never flickers a direction.
            const float lx = SDL_GameControllerGetAxis(
                controller, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
            const float ly = SDL_GameControllerGetAxis(
                controller, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
            const bool menu_open = runtime_menu_open();
            if (menu_open) {
                if (stick_pressed != 0) {
                    stick_pressed = 0;
                    publish_keys();
                }
                bool have_stick_input = false;
                RecompRuntimeUiInput stick_input =
                    RECOMP_RUNTIME_UI_INPUT_DOWN;
                const float ax = std::fabs(lx);
                const float ay = std::fabs(ly);
                if (runtime_menu_state.capture_kind == 0 &&
                    !recomp_runtime_ui_wants_text_input(runtime_ui) && std::max(ax, ay) > 0.5f) {
                    have_stick_input = true;
                    if (ax > ay)
                        stick_input = lx > 0.0f
                            ? RECOMP_RUNTIME_UI_INPUT_RIGHT
                            : RECOMP_RUNTIME_UI_INPUT_LEFT;
                    else
                        stick_input = ly > 0.0f
                            ? RECOMP_RUNTIME_UI_INPUT_DOWN
                            : RECOMP_RUNTIME_UI_INPUT_UP;
                }
                if (have_stick_input) {
                    const bool same = runtime_stick_held &&
                                      runtime_stick_input == stick_input;
                    if (!same) {
                        runtime_stick_held = true;
                        runtime_stick_input = stick_input;
                        runtime_stick_frames = 0;
                        recomp_runtime_ui_handle_input(
                            runtime_ui, stick_input, 1, 0);
                    } else if (++runtime_stick_frames >= 18 &&
                               ((runtime_stick_frames - 18) % 5) == 0) {
                        recomp_runtime_ui_handle_input(
                            runtime_ui, stick_input, 1, 1);
                    }
                } else {
                    runtime_stick_held = false;
                    runtime_stick_frames = 0;
                }
            } else {
                runtime_stick_held = false;
                runtime_stick_frames = 0;
                auto stick_dir = [&](float value, uint16_t bit, bool positive) {
                    const float v = positive ? value : -value;
                    const bool held = (stick_pressed & bit) != 0;
                    const bool next = v > (held ? 0.35f : 0.5f);
                    if (next != held) {
                        if (next) stick_pressed |= bit;
                        else stick_pressed &= static_cast<uint16_t>(~bit);
                        publish_keys();
                    }
                };
                stick_dir(lx, 1u << 4, true);    // Right
                stick_dir(lx, 1u << 5, false);   // Left
                stick_dir(ly, 1u << 6, false);   // Up (SDL Y axis points down)
                stick_dir(ly, 1u << 7, true);    // Down
            }

            if (!menu_open && virtual_stylus_available) {
                const float rx = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
                const float ry = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
                const bool trigger_right = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 9830;
                const bool trigger_left = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 9830;
                if (trigger_right != virtual_stylus_pad_trigger_right_held) {
                    virtual_stylus_pad_trigger_right_held = trigger_right;
                    process_virtual_stylus_pad(MphPadInputKind::TriggerRight,
                                              SDL_CONTROLLER_BUTTON_INVALID,
                                              trigger_right);
                }
                if (trigger_left != virtual_stylus_pad_trigger_left_held) {
                    virtual_stylus_pad_trigger_left_held = trigger_left;
                    process_virtual_stylus_pad(MphPadInputKind::TriggerLeft,
                                              SDL_CONTROLLER_BUTTON_INVALID,
                                              trigger_left);
                }
                const float mag = std::sqrt(rx * rx + ry * ry);
                constexpr float kVirtualStylusDeadzone = 0.25f;
                if (virtual_stylus_active() && mag > kVirtualStylusDeadzone) {
                    const float curved =
                        (std::min(mag, 1.0f) - kVirtualStylusDeadzone) /
                        (1.0f - kVirtualStylusDeadzone);
                    const float rate = curved * curved * 5.0f *
                        (options.virtual_stylus.pad_sensitivity / 100.0f) /
                        mag;
                    // Smooth changes in heading at the per-guest-frame input
                    // rate. Stop immediately when the stick returns to center.
                    constexpr float smoothing = 0.5f;
                    virtual_stylus_pad_velocity_x += smoothing *
                        (rx * rate - virtual_stylus_pad_velocity_x);
                    virtual_stylus_pad_velocity_y += smoothing *
                        (ry * rate * kScreenWidth / kScreenHeight -
                         virtual_stylus_pad_velocity_y);
                    virtual_stylus_pad_rem_x += virtual_stylus_pad_velocity_x;
                    virtual_stylus_pad_rem_y += virtual_stylus_pad_velocity_y;
                    const int32_t pad_x =
                        static_cast<int32_t>(virtual_stylus_pad_rem_x);
                    const int32_t pad_y =
                        static_cast<int32_t>(virtual_stylus_pad_rem_y);
                    virtual_stylus_pad_rem_x -= static_cast<float>(pad_x);
                    virtual_stylus_pad_rem_y -= static_cast<float>(pad_y);
                    mph_virtual_x = std::clamp(
                        mph_virtual_x + static_cast<float>(pad_x),
                        0.0f, 255.0f);
                    mph_virtual_y = std::clamp(
                        mph_virtual_y + static_cast<float>(pad_y),
                        0.0f, 191.0f);
                } else {
                    stop_virtual_stylus_pad();
                }
            }

            if (!menu_open && mph_prime_controls_available) {
                // Right stick -> camera aim; triggers act as bindable
                // pseudo-buttons (defaults: RT shoot, LT scan-fire).
                const float rx = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
                const float ry = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
                const bool trigger_right = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 9830;
                const bool trigger_left = SDL_GameControllerGetAxis(
                    controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 9830;
                if (trigger_right != mph_pad_trigger_right_held) {
                    mph_pad_trigger_right_held = trigger_right;
                    process_mph_prime_pad(MphPadInputKind::TriggerRight,
                                          SDL_CONTROLLER_BUTTON_INVALID,
                                          trigger_right);
                }
                if (trigger_left != mph_pad_trigger_left_held) {
                    mph_pad_trigger_left_held = trigger_left;
                    process_mph_prime_pad(MphPadInputKind::TriggerLeft,
                                          SDL_CONTROLLER_BUTTON_INVALID,
                                          trigger_left);
                }
                const float mag = std::sqrt(rx * rx + ry * ry);
                constexpr float kDeadzone = 0.25f;
                const bool aiming = mag > kDeadzone;
                if (aiming || trigger_right || trigger_left) {
                    mph_pad_idle_frames = 0;
                    if (!mph_prime_pad_engaged) {
                        mph_prime_pad_engaged = true;
                        std::fprintf(stderr,
                            "[sdl] MPH pad aim engaged (right stick / "
                            "triggers); idles out when released\n");
                    }
                } else if (mph_prime_pad_engaged &&
                           !relative_mouse.captured() &&
                           ++mph_pad_idle_frames > 45) {
                    mph_prime_pad_engaged = false;
                    nds_set_touch(0, 0, false);
                }
                if (aiming && mph_prime_pad_engaged) {
                    // Square-law response: fine aim near center, a full
                    // deflection turns at the built-in rate scaled by the
                    // pad sensitivity. Y keeps the mouse path's 150% scale
                    // and follows the same invert option.
                    const float curved =
                        (mag - kDeadzone) / (1.0f - kDeadzone);
                    const float rate = curved * curved * 5.0f *
                        (options.mph_pad_aim_sensitivity / 100.0f) / mag;
                    mph_pad_aim_rem_x += rx * rate;
                    mph_pad_aim_rem_y += ry * rate * 1.5f *
                        (options.relative_mouse_invert_y ? -1.0f : 1.0f);
                    mph_pad_frame_x =
                        static_cast<int32_t>(mph_pad_aim_rem_x);
                    mph_pad_frame_y =
                        static_cast<int32_t>(mph_pad_aim_rem_y);
                    mph_pad_aim_rem_x -= static_cast<float>(mph_pad_frame_x);
                    mph_pad_aim_rem_y -= static_cast<float>(mph_pad_frame_y);
                }
            }
        } else {
            runtime_stick_held = false;
            runtime_stick_frames = 0;
            if (stick_pressed != 0) {
                stick_pressed = 0;
                publish_keys();
            }
            if (mph_pad_trigger_right_held) {
                mph_pad_trigger_right_held = false;
                process_mph_prime_pad(MphPadInputKind::TriggerRight,
                                      SDL_CONTROLLER_BUTTON_INVALID, false);
            }
            if (mph_pad_trigger_left_held) {
                mph_pad_trigger_left_held = false;
                process_mph_prime_pad(MphPadInputKind::TriggerLeft,
                                      SDL_CONTROLLER_BUTTON_INVALID, false);
            }
            if (virtual_stylus_pad_trigger_right_held) {
                virtual_stylus_pad_trigger_right_held = false;
                process_virtual_stylus_pad(MphPadInputKind::TriggerRight,
                                          SDL_CONTROLLER_BUTTON_INVALID,
                                          false);
            }
            if (virtual_stylus_pad_trigger_left_held) {
                virtual_stylus_pad_trigger_left_held = false;
                process_virtual_stylus_pad(MphPadInputKind::TriggerLeft,
                                          SDL_CONTROLLER_BUTTON_INVALID,
                                          false);
            }
            if (mph_prime_pad_engaged) {
                mph_prime_pad_engaged = false;
                if (!relative_mouse.captured()) nds_set_touch(0, 0, false);
            }
            if (virtual_stylus_pad_held) clear_virtual_stylus();
        }

        const bool mph_prime_is_active = mph_prime_active();
        const bool mph_prime_virtual_stylus = mph_prime_is_active &&
            mph_prime_held[static_cast<size_t>(
                MphPrimeAction::VirtualStylus)];
        const bool generic_virtual_stylus = virtual_stylus_active();

        const bool turbo_want = turbo_pressed || nds_debug_turbo();
        if (turbo_want != turbo_active) {
            turbo_active = turbo_want;
            if (audio) {
                pause_audio(audio, true);
                clear_audio_queue(audio, audio_queue);
                audio_queue.started.store(false, std::memory_order_relaxed);
            }
            audio_started = false;
            audio_start_threshold = kAudioQueueFrames;
            audio_pace_floor = audio_start_threshold;
            audio_min_queue = std::numeric_limits<uint32_t>::max();
            audio_max_queue = 0;
            std::fprintf(stderr, "[sdl] turbo %s\n",
                         turbo_active ? "on" : "off");
        }

        if ((relative_mouse.captured() || mph_prime_pad_engaged) &&
            options.relative_mouse_direct_aim &&
            !mph_prime_virtual_stylus &&
            (relative_delta_x != 0 || relative_delta_y != 0 ||
             mph_pad_frame_x != 0 || mph_pad_frame_y != 0)) {
            // AMHE0 consumes signed per-frame aim deltas. Keep the native
            // stylus held at center, but feed motion through those title-owned
            // fields so turning never stops at a virtual touchscreen edge.
            // The pad's right-stick contribution is pre-scaled and merges
            // with the mouse counts here because the title fields are
            // OVERWRITTEN per frame, not accumulated.
            const NdsRelativeMouseDelta delta =
                nds_scale_relative_mouse_delta(
                    relative_delta_x, relative_delta_y,
                    options.relative_mouse_sensitivity,
                    options.relative_mouse_invert_y, 150);
            const int32_t final_x = delta.x + mph_pad_frame_x;
            const int32_t final_y = delta.y + mph_pad_frame_y;
            if (nds_title_patches_apply_mph_mouse_delta(final_x, final_y)) {
                ++relative_direct_writes;
                if (mph_pad_frame_x != 0 || mph_pad_frame_y != 0)
                    ++mph_pad_aim_writes;
            }
            relative_delta_x = 0;
            relative_delta_y = 0;
        }
        if (generic_virtual_stylus) {
            nds_set_touch(static_cast<uint16_t>(std::lround(mph_virtual_x)),
                          static_cast<uint16_t>(std::lround(mph_virtual_y)),
                          virtual_stylus_tap_held);
        } else if (mph_prime_is_active) {
            if (mph_touch_sequence.active()) {
                mph_touch_sequence.tick();
            } else if (mph_prime_virtual_stylus) {
                const bool touch_down =
                    mph_prime_held[static_cast<size_t>(
                        MphPrimeAction::Shoot)] ||
                    mph_prime_held[static_cast<size_t>(
                        MphPrimeAction::ScanShoot)];
                nds_set_touch(
                    static_cast<uint16_t>(std::lround(mph_virtual_x)),
                    static_cast<uint16_t>(std::lround(mph_virtual_y)),
                    touch_down);
            } else {
                if (nds_title_patches_mph_should_release_touch_for_morph_boost(
                        mph_prime_held[static_cast<size_t>(
                            MphPrimeAction::BoostZoom)]))
                    nds_set_touch(0, 0, false);
                else
                    nds_set_touch(128, 96, true);
            }
        }
        publish_input_debug();

        const bool sonic_pause_wanted=runtime_menu_open();
        if(sonic_pause_wanted!=sonic_menu_paused){
            pause_audio(audio,true);clear_audio_queue(audio,audio_queue);
            discard_spu_output();audio_queue.started.store(false,std::memory_order_relaxed);
            audio_started=false;audio_start_threshold=kAudioQueueFrames;audio_pace_floor=kAudioQueueFrames;
            sonic_menu_paused=sonic_pause_wanted;
        }
        const uint64_t graphics_ticks_at_start = phase_upload_ticks + phase_draw_ticks + phase_swap_ticks;
        const uint16_t title_wide_width = visible_screen_width();
        const bool wide_canvas = title_wide_width > kScreenWidth;
        const int frame_rate = g_sonic_pc.frame_rate;
        const bool wants_blending = frame_rate >= 2 || (frame_rate == 1 && legacy_interpolation);
        if (sonic_menu_paused || turbo_active || frame_rate == 0)
            sonic_reset_history(presentation);
        if (!sonic_menu_paused) {
            const bool was_continuous = continuous_camera.active();
            const bool was_centered = continuous_camera.centered();
            const int previous_fov = continuous_camera.fov_percent();
            continuous_camera.update(sonic_rom && (g_sonic_pc.continuous_camera || title_wide_width > 256) &&
                g_sonic_pc.screen_mode && !presentation.separate && !presentation.gl_top,
                g_sonic_pc.continuous_camera && g_sonic_pc.centralize_camera,
                g_sonic_pc.continuous_camera ? sonic_camera_fov_percent(g_sonic_pc.camera_fov) : 100,
                nds_gpu3d_output_width());
            if (was_continuous != continuous_camera.active() ||
                was_centered != continuous_camera.centered() ||
                previous_fov != continuous_camera.fov_percent()) {
                sonic_reset_history(presentation);
                blend_cache.lcd_mask = 0;
            }
        }
        const uint64_t phase0 = SDL_GetPerformanceCounter();
        SonicDisplayWaitPump display_pump(presentation);
        // Cache-only presentation is safe during guest scanout fences.
        nds_gpu2d_set_wait_pump(presentation.history_due_ns
            ? SonicDisplayWaitPump::pump_while_working : nullptr, &display_pump);
        const uint64_t now = scheduler_system_timestamp();
        const uint64_t next_frame =
            (now / kSystemCyclesPerFrame + 1u) * kSystemCyclesPerFrame;
        while (running && !sonic_menu_paused && scheduler_system_timestamp() < next_frame &&
               !(scheduler_cpu_terminal_halted(0) &&
                 scheduler_cpu_terminal_halted(1))) {
            scheduler_run_round();
            if (presentation.history_due_ns)
                SonicDisplayWaitPump::pump_while_working(&display_pump);
        }
        nds_gpu2d_set_wait_pump(nullptr, nullptr);
        const uint64_t emu_display_ticks = display_pump.elapsed;
        phase_present_ticks += emu_display_ticks;
        // A real DS power-off is an application lifecycle request, not a
        // debuggable terminal halt. Leave before presenting the powered-down
        // black framebuffer; main() performs durable state flushes.
        if (nds_powered_off()) {
            std::fprintf(stderr,
                         "[sdl] guest requested power-off; closing\n");
            running = false;
            break;
        }
        uint64_t frame_emu_ticks = 0;
        {
            frame_emu_ticks = SDL_GetPerformanceCounter() - phase0 - emu_display_ticks;
            phase_emu_ticks += frame_emu_ticks;
            if (frame_emu_ticks > max_emu_ticks) {
                max_emu_ticks = frame_emu_ticks;
                max_emu_frame = shown_frames;
            }
            if (frame_emu_ticks * 1000u > frequency * 32u)
                ++slow_frames_32ms;
        }
#if defined(NDS_HAVE_COMPUTE_RENDERER)
        if (nds_gpu3d_compute_runtime_failed()) {
            compute_failed = true;
            running = false;
            break;
        }
#endif
        {
            const uint64_t seen =
                audio_queue.underruns.load(std::memory_order_relaxed);
            if (seen != last_underruns_seen) {
                if (!last_underruns_seen) first_underrun_frame = shown_frames;
                last_underrun_frame = shown_frames;
                last_underruns_seen = seen;
            }
        }

        if (!sonic_menu_paused) {
            bool released = title_start_frames && --title_start_frames == 0;
            if (options_back_frames && --options_back_frames == 0) released = true;
            if (released) publish_keys();
        }
        if (mouse_down || touch_release_pending)
            ++touch_frames_held;
        if (touch_release_pending && touch_frames_held >= 2) {
            nds_set_touch(0, 0, false);
            touch_release_pending = false;
        }

        const bool buffer_4k_audio = kSonicRasterHeights[presentation.pc_raster_preset] >= 2160;
        if (buffer_4k_audio && audio && audio_started && !turbo_active &&
            !sonic_menu_paused && !audio_queue_error) {
            // The samples are ready now. Give them to the device before GL
            // resolve/readback can block. Keep pacing at the end of the frame.
            const uint64_t start = SDL_GetPerformanceCounter();
            drain_audio(audio, audio_queue, false, 0, audio_queue_error);
            phase_drain_ticks += SDL_GetPerformanceCounter() - start;
        }
        const uint64_t phase1 = SDL_GetPerformanceCounter();
        const uint64_t ready_ns = SDL_GetTicksNS();
        if (wants_blending && ready_ns >= next_refresh_probe_ns) {
            interpolation_refresh_hz = window_refresh_hz(presentation.windows[0]);
            if (presentation.separate)
                secondary_refresh_hz = window_refresh_hz(presentation.windows[1]);
            next_refresh_probe_ns = ready_ns + 1000000000ull;
        } else if (!wants_blending) {
            next_refresh_probe_ns = 0;
        }
        interpolation_active = wants_blending && !presentation.gl_top &&
                               interpolation_refresh_hz >= required_refresh();
        // The audio queue paces the default mode. In blended mode, use
        // presentation deadlines so the intermediate frame is visible for
        // roughly half a frame, then maintain audio backpressure separately.
        const int published_lcd = nds_gpu2d_presented_main_screen();
        SonicScene scene;
        uint32_t scene_work;
        SonicFrameView view = sonic_frame_view(presentation.separate,
            runtime_menu_open(), published_lcd, ready_ns, scene, scene_work);
        if (continuous_camera.active()) view.pan_gameplay = false;
        nds_gpu2d_set_menu_foreground(view.foreground_layers());
        nds_gpu2d_set_sonic_world_map_hud(view.map_stats);
        const bool show_panel = !presentation.separate && !presentation.gl_top && g_sonic_pc.screen_mode &&
            (view.focus < 0 || view.player || view.boss_panel || view.special_stage_play) &&
            !runtime_menu_open() && !sonic_menu_paused &&
            !(bus_debug_read8(9, 0x022c4ef0u) & 1u);
        if (show_panel && view.boss_panel && title_wide_width > kScreenWidth && view.focus >= 0) {
            // The published main engine owns the fight and Engine B owns its status.
            view.panel_lcd = 1 - view.focus;
        } else if (show_panel) {
            for (int lcd = 0; lcd < 2; ++lcd) {
                const auto* pixels = nds_gpu2d_framebuffer(lcd);
                const bool rings = view.special_stage_play && sonic_rings_panel(pixels);
                if (rings || (view.boss_panel && sonic_boss_panel(pixels))) {
                    view.panel_lcd = lcd;
                    view.rings_panel = rings;
                    view.special_stage_tap =
                        rings && sonic_has_tap_timing_bar(nds_gpu2d_framebuffer(1 - lcd));
                    view.player = view.player || rings;
                    view.focus = 1 - lcd;
                    view.pan_gameplay = false;
                    break;
                }
            }
        }
        const bool use_panorama = !presentation.separate && !presentation.gl_top && g_sonic_pc.screen_mode;
        const uint16_t visible_width = title_wide_width;
        using Panorama = NdsSonicPanorama;
        Panorama panorama = Panorama::None;
        unsigned panorama_lcds = 0;
        if (use_panorama && view.native_options) {
            panorama = Panorama::Options;
            panorama_lcds = 3u;
        } else if (use_panorama && visible_width > 256) {
            panorama_lcds = view.visible_lcds();
            if (view.opening_art) {
                panorama = Panorama::Opening;
                panorama_lcds = 1u;
            } else if (scene == SonicScene::SpecialStageIntro ||
                       scene == SonicScene::SpecialStageEmeralds) {
                panorama = scene == SonicScene::SpecialStageEmeralds
                    ? Panorama::SpecialEmeralds : Panorama::Special;
                if (scene == SonicScene::SpecialStageEmeralds) panorama_lcds = 3u;
            } else if (view.character_art) {
                panorama = Panorama::CharacterArt;
                panorama_lcds = 1u;
            } else if (view.title_backdrop)
                panorama = Panorama::Title;
            else if (scene == SonicScene::MainMenu) {
                panorama = Panorama::MainMenu;
                panorama_lcds = 1u;
            } else if (scene == SonicScene::ZoneMap || scene == SonicScene::ZoneDialog ||
                       scene == SonicScene::ZonePause)
                panorama = Panorama::WorldMap;
            else if (scene == SonicScene::ZoneActSelect || scene == SonicScene::Selection)
                panorama = Panorama::Panel;
            else if (view.stage_ready_art) {
                panorama = Panorama::StageReady;
                panorama_lcds = 3u;
            }
            else if (scene == SonicScene::Results)
                panorama = Panorama::Results;
            else if (scene == SonicScene::Gameplay || scene == SonicScene::StageIntro ||
                     (scene == SonicScene::Other && continuous_camera.active()))
                panorama = Panorama::Gameplay;
            else if (view.special_stage_play)
                panorama = Panorama::SpecialTrack;
            else if (view.boss_panel)
                panorama = Panorama::BossBattle;
            else if (scene == SonicScene::BossTransition) {
                // The model crosses between LCD cameras during this sequence.
                // Publish both views so either selected camera has a wide frame.
                panorama = Panorama::BossTransition;
                panorama_lcds = 3u;
            } else if (scene == SonicScene::BossVictory)
                panorama = Panorama::Scene;
            else
                panorama = Panorama::Fixed;
        }
        nds_gpu2d_set_sonic_panorama(panorama, panorama_lcds, visible_width, kSonicHudInsets[g_sonic_pc.hud_inset]);
        if (panorama == Panorama::WorldMap) nds_gpu2d_set_sonic_world_map(scene_work);
        static const bool predict_switch = [] {
            const char* value = std::getenv("NDS_SONIC_PREDICT_SWITCH");
            return value && std::strcmp(value, "1") == 0;
        }();
        if (predict_switch && view.pan_gameplay && !presentation.separate &&
            !presentation.gl_top && !runtime_menu_open() && !sonic_menu_paused &&
            view.focus >= 0) {
            sonic_predict_lcd(view, published_lcd);
        } else if (predict_switch) {
            sonic_reset_lcd_prediction();
        }
        if (sonic_present_trace_path) {
            sonic_present_scene = scene;
            sonic_present_guest_frame = shown_frames;
            sonic_present_segment = sonic_classify_present(scene, sonic_menu_paused, view.player);
        }
        if (sonic_menu_paused) {
            // Settings input and presentation have their own clock while
            // ARM9 and ARM7 remain paused. Skip expired presentation slots.
            const unsigned menu_rate = frame_rate >= 2 && !interpolation_active
                ? 60u : kSonicDisplayRates[frame_rate];
            const uint64_t interval = 1'000'000'000ull / menu_rate;
            if (!menu_deadline_ns || menu_interval_ns != interval) {
                menu_deadline_ns = ready_ns;
                menu_interval_ns = interval;
            } else {
                menu_deadline_ns += interval;
                if (ready_ns > menu_deadline_ns)
                    menu_deadline_ns += (ready_ns - menu_deadline_ns) / interval * interval;
            }
        } else {
            menu_deadline_ns = 0;
        }
#if defined(NDS_HAVE_SDL3)
        const bool high_refresh_display = frame_rate >= 2 && interpolation_active &&
            !sonic_menu_paused && !turbo_active;
        const bool buffered_presentation = frame_rate != 0 &&
            (view.player || high_refresh_display) && !sonic_menu_paused && !turbo_active &&
            !presentation.gl_top && !(frame_rate == 1 && legacy_interpolation);
#else
        const bool high_refresh_display = false;
        const bool buffered_presentation = false;
#endif
        const bool wall_paced = !sonic_menu_paused && !turbo_active &&
            (buffered_presentation || interpolation_active || !audio || audio_queue_error);
        if (wall_paced) {
            if (!real_deadline_ns || ready_ns > real_deadline_ns + 2 * frame_duration_ns)
                real_deadline_ns = ready_ns;
            else
                real_deadline_ns += frame_duration_ns;
        } else {
            real_deadline_ns = 0;
        }
        const uint64_t blend_deadline_ns = real_deadline_ns > half_frame_ns
            ? real_deadline_ns - half_frame_ns : 0;
        bool present_this_frame = sonic_menu_paused || frame_rate != 0 ||
                                        (shown_frames & 1u) == 0;
        const uint32_t* const native_top = nds_gpu2d_framebuffer(0);
        const uint32_t* top_pixels = native_top;
        const uint32_t* bottom_pixels = nds_gpu2d_framebuffer(1);
        uint16_t top_width = 256;
        uint16_t bottom_width = 256;
        const uint64_t adaptive_start = SDL_GetPerformanceCounter();
        // Direct-present frames skip the adaptive compositor, so the HD
        // surfaces must be invalidated here rather than inside it.
        nds_gpu2d_invalidate_hd_frame();
        uint16_t panorama_top_width = 0, panorama_bottom_width = 0;
        const auto* panorama_top = (panorama_lcds & 1u)
            ? nds_gpu2d_sonic_panorama(0, panorama, &panorama_top_width) : nullptr;
        const auto* panorama_bottom = (panorama_lcds & 2u)
            ? nds_gpu2d_sonic_panorama(1, panorama, &panorama_bottom_width) : nullptr;
        if (panorama_top && panorama_top_width == visible_width) {
            top_pixels = panorama_top;
            top_width = panorama_top_width;
        } else if ((options.adaptive_screens & NDS_ADAPTIVE_TOP) &&
                   !nds_gpu2d_direct_present_frame_active()) {
            top_pixels = nds_gpu2d_adaptive_framebuffer(0, &top_width);
        } else if (nds_gpu2d_direct_present_frame_active()) {
            top_width = nds_gpu3d_output_width();
        }
        if (panorama_bottom && panorama_bottom_width == visible_width) {
            bottom_pixels = panorama_bottom;
            bottom_width = panorama_bottom_width;
        } else if (options.adaptive_screens & NDS_ADAPTIVE_BOTTOM) {
            bottom_pixels = nds_gpu2d_adaptive_framebuffer(1, &bottom_width);
        }
        if (wide_canvas && panorama_lcds && !(sonic_menu_paused && view.native_options)) {
            // The scene or POWCNT1 route can change after scanout began.
            // Keep the previous complete presentation until this plan has
            // a matching raster. A native LCD is never a wide fallback.
            const bool complete = (!(panorama_lcds & 1u) || (panorama_top && panorama_top_width == visible_width)) &&
                                  (!(panorama_lcds & 2u) || (panorama_bottom && panorama_bottom_width == visible_width));
            if (panorama == Panorama::BossTransition && !sonic_menu_paused) {
                // Engine A alternates cameras. Each Engine B capture repeats
                // the previous view; keep the matching live frame on screen.
                present_this_frame = complete && published_lcd == view.focus;
            } else {
                present_this_frame &= complete;
            }
        }
        phase_adaptive_ticks +=
            SDL_GetPerformanceCounter() - adaptive_start;
        observe_top_black_bands(native_top, shown_frames);
        const bool blend_secondary = presentation.separate &&
            secondary_refresh_hz >= required_refresh();
        unsigned blend_lcds = view.visible_lcds();
        if (interpolation_active && presentation.separate && !blend_secondary) {
            // A slower secondary display gets every real frame. Submitting
            // intermediate frames there adds work to the fast display's path.
            const auto lcds = sonic_monitor_lcds(g_sonic_pc.dual_monitors_inverted,
                view.focus, view.boss_hud);
            blend_lcds = 1u << lcds[0];
        }
        // At most ONE synthetic frame, presented ahead of the real one, so
        // the visible order stays real(N-1), blend(N-1,N), real(N). No
        // scheduler round, no input sampling, no audio production happens
        // here: this only re-presents pixels that already exist. The direct
        // presenter is excluded above; direct-present frames are excluded
        // again per frame because their top surface lives on the GPU.
        NdsGpu2dPcRasterFrame hd_layers{};
        const bool high_resolution_3d = presentation.pc_raster_preset &&
            !runtime_menu_open() && nds_gpu3d_pc_raster_texture() &&
            (((blend_lcds & 1u) && nds_gpu2d_pc_raster_frame(0, &hd_layers, top_width)) ||
             ((blend_lcds & 2u) && nds_gpu2d_pc_raster_frame(1, &hd_layers,
                view.character_art ? kScreenWidth : bottom_width)));
        // A wide display slot uses a completed image with one camera and one
        // layout. Averaging adjacent frames can draw two positions during
        // fast motion and combine different LCD/scene transitions.
        const bool blend_display = interpolation_active && title_wide_width == kScreenWidth;
        const uint64_t history_interval_ns = !buffered_presentation ? 0 :
            high_refresh_display ? 1'000'000'000ull / kSonicDisplayRates[frame_rate] : frame_duration_ns;
        if (!buffered_presentation || (presentation.history_due_ns &&
            presentation.history_interval_ns != history_interval_ns))
            sonic_reset_history(presentation);
        if (!buffered_presentation && !high_resolution_3d && blend_display &&
            blend_cache.lcd_mask == blend_lcds && wall_paced &&
            !nds_gpu2d_direct_present_frame_active() &&
            (!(blend_lcds & 1u) || blend_cache.widths[0] == top_width) &&
            (!(blend_lcds & 2u) || blend_cache.widths[1] == bottom_width) &&
            view.focus == g_sonic_focus_screen &&
            SDL_GetTicksNS() <= blend_deadline_ns + 1000000ull &&
            (!audio || (audio_started && !audio_queue_error &&
             audio_queue_count(audio, audio_queue) > blend_audio_floor))) {
            const uint32_t* blended_pixels[] = {top_pixels, bottom_pixels};
            for (int lcd = 0; lcd < 2; ++lcd) {
                if (!(blend_lcds & (1u << lcd))) continue;
                blend_half(blend_cache.previous[lcd].data(), blended_pixels[lcd],
                           blend_cache.blended[lcd].data(), blend_cache.previous[lcd].size());
                blended_pixels[lcd] = blend_cache.blended[lcd].data();
            }
            const PresentationTicks synthetic_ticks = present_screens(
                presentation, view, blend_deadline_ns, blend_secondary,
                blended_pixels[0], top_width,
                blended_pixels[1], bottom_width,
                runtime_ui,
                mph_prime_virtual_stylus || generic_virtual_stylus,
                mph_virtual_x, mph_virtual_y,
                savestate_notice.empty() ? nullptr : savestate_notice.c_str());
            if (!synthetic_ticks.ok) {
                compute_failed = true;
                running = false;
                break;
            }
            phase_upload_ticks += synthetic_ticks.upload;
            phase_draw_ticks += synthetic_ticks.draw;
            phase_swap_ticks += synthetic_ticks.swap;
            // phase_present_ticks is measured from phase1, which already
            // encloses this block; only the sub-counters need folding in.
            ++synthetic_presents;
            ++fps_frames;
            // Events are still consumed at exactly one point, the top of the
            // loop, so input keeps its DS-frame sampling cadence. Pumping
            // here only keeps the OS message queue from backing up across the
            // extra present.
            SDL_PumpEvents();
        }
        if (present_this_frame) {
            const PresentationTicks presentation_ticks = present_screens(
                presentation, view, sonic_menu_paused ? menu_deadline_ns :
                    wall_paced ? real_deadline_ns : 0, true,
                top_pixels, top_width,
                bottom_pixels, bottom_width,
                runtime_ui,
                mph_prime_virtual_stylus || generic_virtual_stylus,
                mph_virtual_x, mph_virtual_y,
                savestate_notice.empty() ? nullptr : savestate_notice.c_str(),
                history_interval_ns, blend_display, blend_secondary, true);
            if (!presentation_ticks.ok) {
                compute_failed = true;
                running = false;
                break;
            }
            phase_upload_ticks += presentation_ticks.upload;
            phase_draw_ticks += presentation_ticks.draw;
            phase_swap_ticks += presentation_ticks.swap;
            real_presents += presentation_ticks.native_presents;
            synthetic_presents += presentation_ticks.blended_presents;
            fps_frames += presentation_ticks.native_presents + presentation_ticks.blended_presents +
                          presentation_ticks.repeated_presents;
        }
        if (high_refresh_display) {
            // Hold the DS frame budget even when audio has no backpressure.
            // Service display slots while waiting for the next DS frame.
            display_pump.wait_until(real_deadline_ns);
        } else if (!present_this_frame && (wall_paced || sonic_menu_paused)) {
            wait_for_presentation(sonic_menu_paused ? menu_deadline_ns : real_deadline_ns);
        }
        // Keep the digest tied to guest frames, even when every other
        // frame is skipped by the display. Never blend a paused menu frame.
        record_frame_digest(shown_frames, top_pixels, top_width,
                            bottom_pixels, bottom_width,
                            nds_gpu2d_direct_present_frame_active());
        if (!buffered_presentation && interpolation_active && wall_paced &&
            !nds_gpu2d_direct_present_frame_active()) {
            if (blend_lcds & 1u) cache_presented_frame(blend_cache, 0, top_pixels, top_width);
            if (blend_lcds & 2u) cache_presented_frame(blend_cache, 1, bottom_pixels, bottom_width);
            blend_cache.lcd_mask = blend_lcds;
        } else {
            blend_cache.lcd_mask = 0;
        }
        phase_present_ticks += SDL_GetPerformanceCounter() - phase1;
        if (audio && audio_started) {
            const uint32_t queued = audio_queue_count(audio, audio_queue);
            audio_min_queue = std::min(audio_min_queue, queued);
        }
        const uint64_t phase2 = SDL_GetPerformanceCounter();
        const uint64_t pre_drain_display_ticks = display_pump.elapsed;
        // Glide: after the prebuffered start, the pacing allowance decays a
        // fixed step per frame from the prebuffer level down to the steady
        // 63 ms target, shedding the extra startup latency over a couple of
        // seconds without ever forcing the queue down during a slow stretch.
        constexpr uint32_t kGlideStepFrames = 300;
        if (audio_pace_floor > kAudioQueueFrames + kGlideStepFrames)
            audio_pace_floor -= kGlideStepFrames;
        else
            audio_pace_floor = kAudioQueueFrames;
        uint32_t queued = audio_queue_count(audio, audio_queue);
        if (turbo_active) {
            discard_spu_output();
        } else {
            // At 2160p allow two more DS frames of queued audio to absorb
            // brief GPU stalls without changing the internal raster preset.
            const uint32_t queue_limit = audio_pace_floor +
                ((interpolation_active || buffered_presentation) && wall_paced ? blend_audio_headroom : 0u) +
                (buffer_4k_audio ? kAudioFrequency / 30 : 0u);
            queued = drain_audio(
                audio, audio_queue, audio_started, queue_limit, audio_queue_error,
                presentation.history_due_ns ? SonicDisplayWaitPump::pump_while_idle : nullptr,
                &display_pump);
        }
        const uint64_t audio_display_ticks = display_pump.elapsed - pre_drain_display_ticks;
        const uint64_t frame_drain_ticks =
            SDL_GetPerformanceCounter() - phase2 - audio_display_ticks;
        phase_drain_ticks += frame_drain_ticks;
        phase_present_ticks += audio_display_ticks;
        phase_draw_ticks += display_pump.ticks.draw;
        phase_swap_ticks += display_pump.ticks.swap;
        real_presents += display_pump.ticks.native_presents;
        synthetic_presents += display_pump.ticks.blended_presents;
        fps_frames += display_pump.ticks.native_presents + display_pump.ticks.blended_presents +
                      display_pump.ticks.repeated_presents;
        audio_max_queue = std::max(audio_max_queue, queued);
        if (audio && !audio_started && !turbo_active &&
            queued >= audio_start_threshold) {
            // Opening paused and prebuffering avoids the guaranteed startup
            // underrun produced by unpausing an empty SDL queue.
            audio_queue.started.store(true, std::memory_order_relaxed);
            pause_audio(audio, false);
            audio_started = true;
            audio_min_queue = queued;
            audio_pace_floor = audio_start_threshold;
        }

        const uint64_t current_underruns =
            audio_queue.underruns.load(std::memory_order_relaxed);
        NdsGpu3dProfile current_gpu3d_profile{};
        nds_gpu3d_profile(&current_gpu3d_profile);
        // compute_readback_ns, not compute_map_ns: the latter only accumulates
        // under NDS_PROFILE_GPU, so it read zero in every normal run.
        const uint64_t frame_compute_map_ns =
            current_gpu3d_profile.compute_readback_ns >=
                    governor_last_compute_map_ns
                ? current_gpu3d_profile.compute_readback_ns -
                      governor_last_compute_map_ns
                : 0u;
        governor_last_compute_map_ns =
            current_gpu3d_profile.compute_readback_ns;
        NdsPerfGovernorSample governor_sample{};
        const uint64_t graphics_ticks = phase_upload_ticks + phase_draw_ticks +
            phase_swap_ticks - graphics_ticks_at_start;
        const uint64_t work_ticks = frame_emu_ticks + (wide_canvas ? graphics_ticks : 0);
        governor_sample.emu_ms =
            static_cast<double>(work_ticks) * 1000.0 / static_cast<double>(frequency);
        governor_sample.drain_ms =
            static_cast<double>(frame_drain_ticks) * 1000.0 /
            static_cast<double>(frequency);
        governor_sample.budget_ms = 1000.0 / 60.0;
        governor_sample.underruns_delta =
            current_underruns >= governor_last_underruns
                ? current_underruns - governor_last_underruns
                : 0u;
        governor_sample.compute_map_ms =
            static_cast<double>(frame_compute_map_ns) / 1000000.0;
        // The drain is only a headroom signal when it is actually the pacing
        // sleep this frame: no device, pre-playback and turbo frames all read
        // ~0 for reasons that have nothing to do with load.
        governor_sample.headroom_valid = static_cast<bool>(audio) && audio_started &&
            !turbo_active && (!wide_canvas || !wall_paced);
        const bool severe_pressure = wide_canvas && presentation.pc_requested_raster &&
            governor_sample.emu_ms > 2.0 * governor_sample.budget_ms;
        // Reduce sooner when the scaled renderer is missing every other
        // deadline. The normal recovery delay still applies.
        constexpr NdsPerfGovernorConfig normal{};
        perf_governor.config.engage_frames = severe_pressure ? 8u : normal.engage_frames;
        governor_last_underruns = current_underruns;
        const uint8_t governor_stage_before = perf_governor.stage;
        if (nds_perf_governor_update(&perf_governor, governor_sample)) {
            const uint8_t requested_stage = perf_governor.stage;
            NdsPerfGovernorReason reason = perf_governor.last_reason;
            bool applied = apply_performance_governor_stage(
                options, presentation, requested_stage, severe_pressure);
            if (!applied) {
                // Nothing was mutated by the failed apply, so the previously
                // installed stage is still the live one. Report that stage and
                // stop deciding: retrying a failing rebuild every
                // engage_frames forever is a hitch generator, not a recovery.
                perf_governor.stage = governor_stage_before;
                nds_perf_governor_mark_apply_failed(&perf_governor);
                reason = NdsPerfGovernorReason::ApplyFailed;
                std::fprintf(stderr,
                             "[governor] stage %u apply failed; "
                             "governor disabled at stage %u\n",
                             static_cast<unsigned>(requested_stage),
                             static_cast<unsigned>(perf_governor.stage));
            }
            // Never a no-op N->N transition. A failed apply is reported even
            // when the stage did not move, because the terminal state is the
            // information.
            if (perf_governor.stage != governor_stage_before || !applied) {
                nds_perf_governor_record_transition(
                    governor_stage_before, perf_governor.stage, reason,
                    shown_frames, perf_governor.stage2_held,
                    perf_governor.apply_failed);
                nds_diagnostics_note_perf_governor_transition(
                    governor_stage_before, perf_governor.stage,
                    nds_perf_governor_reason_name(reason));
            }
        }

        ++shown_frames;
        g_live_stats.frames = shown_frames;
        g_live_stats.emu_ticks = phase_emu_ticks;
        g_live_stats.present_ticks = phase_present_ticks;
        g_live_stats.adaptive_ticks = phase_adaptive_ticks;
        g_live_stats.upload_ticks = phase_upload_ticks;
        g_live_stats.draw_ticks = phase_draw_ticks;
        g_live_stats.swap_ticks = phase_swap_ticks;
        g_live_stats.drain_ticks = phase_drain_ticks;
        g_live_stats.underruns = current_underruns;
        g_live_stats.real_presents = real_presents;
        g_live_stats.synthetic_presents = synthetic_presents;
        g_live_stats.perf_governor_stage = perf_governor.stage;
        g_live_stats.perf_governor_over_frames = perf_governor.over_frames;
        g_live_stats.perf_governor_under_frames =
            perf_governor.under_frames;
        g_live_stats.perf_governor_held = perf_governor.stage2_held ? 1u : 0u;
        g_live_stats.perf_governor_apply_failed =
            perf_governor.apply_failed ? 1u : 0u;
        g_live_stats.perf_governor_transitions =
            nds_perf_governor_history_total();
        const uint64_t counter = SDL_GetPerformanceCounter();
        if (!savestate_notice.empty() && counter >= savestate_notice_until)
            savestate_notice.clear();
        g_live_stats.now_ticks = counter;
        g_live_stats.freq = frequency;
        nds_diagnostics_maybe_write_performance_sample(g_live_stats);
        if (counter - fps_start >= frequency) {
            const double seconds = static_cast<double>(counter - fps_start) /
                                   static_cast<double>(frequency);
            const double fps = static_cast<double>(fps_frames) / seconds;
            char fps_buffer[32]{};
            std::snprintf(fps_buffer, sizeof fps_buffer, "%.1f FPS", fps);
            const std::string fps_text(fps_buffer);
            const std::string governor_text =
                perf_governor.apply_failed
                    ? " - Gov disabled (apply failed, S" +
                          std::to_string(perf_governor.stage) + ")"
                    : perf_governor.stage
                    ? " - Gov S" + std::to_string(perf_governor.stage) +
                          (perf_governor.stage2_held ? " held" : "")
                    : "";
            const std::string top_title = !savestate_notice.empty()
                ? "Sonic Rush - " + savestate_notice
                : presentation.separate
                ? "Sonic Rush - Primary Display - " + fps_text + governor_text
                : "Sonic Rush - " + fps_text +
                      governor_text;
            if (top_title != SDL_GetWindowTitle(presentation.windows[0]))
                SDL_SetWindowTitle(presentation.windows[0], top_title.c_str());
            if (presentation.separate) {
                const std::string bottom_title =
                    "Sonic Rush - Secondary Display - " + fps_text +
                    governor_text;
                if (bottom_title != SDL_GetWindowTitle(presentation.windows[1]))
                    SDL_SetWindowTitle(presentation.windows[1], bottom_title.c_str());
            }
            fps_frames = 0;
            fps_start = counter;
        }

        nds_io_service_cartridge_save();
        if (soak_frames && shown_frames >= soak_frames)
            running = false;
        if (selftest_menu && selftest_touch_up &&
            nds_event_counts().vblank9 >= 600)
            running = false;
        if (selftest_relative_mouse && relative_mouse_selftest_stage == 10)
            running = false;

        if (scheduler_cpu_terminal_halted(0) &&
            scheduler_cpu_terminal_halted(1)) {
            SDL_Delay(8);
        }
    }

    release_relative_mouse();
    nds_set_touch(0, 0, false);
    nds_set_key_mask(0x0FFFu);
    g_live_stats.active = 0;
    g_input_debug.active = 0;
    nds_diagnostics_stop_performance_log();
    sonic_write_present_trace();
    const double soak_seconds = static_cast<double>(
        SDL_GetPerformanceCounter() - soak_start) /
        static_cast<double>(frequency);
    const uint64_t top_hash = framebuffer_rgb_fnv(0);
    const uint64_t bottom_hash = framebuffer_rgb_fnv(1);
    if (audio) pause_audio(audio, true);
    const uint64_t audio_underruns =
        audio_queue.underruns.load(std::memory_order_relaxed);
    // close_audio() clears the handle (SDL2 zeroes the device id, SDL3 nulls
    // the stream), so whether a device was ever opened has to be latched
    // BEFORE the close. The audio_failed verdict below reads this, not
    // `audio` -- reading the closed handle made NDS_FRONTEND_REQUIRE_AUDIO=1
    // report failure on every clean run.
    const bool audio_opened = static_cast<bool>(audio);
    close_audio(audio);
#if defined(NDS_HAVE_COMPUTE_RENDERER)
    nds_gpu2d_set_direct_present(false);
    nds_compute_host_stop();
#endif
    if (controller) SDL_GameControllerClose(controller);
    if (runtime_ui) {
        recomp_runtime_ui_destroy(runtime_ui);
        runtime_ui = nullptr;
    }
#if defined(NDS_HAVE_SDL3)
    if (glove_cursor) {
        SDL_SetCursor(SDL_GetDefaultCursor());
        SDL_DestroyCursor(glove_cursor);
    }
#endif
    g_sonic_window=nullptr;g_sonic_renderer=nullptr;g_sonic_menu=nullptr;
    destroy_presentation(presentation);
    SDL_Quit();
    std::fprintf(stderr, "[sdl] closed after %llu presented frames\n",
                 static_cast<unsigned long long>(shown_frames));
    if (print_stats || soak_frames || selftest_menu ||
        selftest_relative_mouse) {
        std::fprintf(stderr,
            "[sdl] soak: frames=%llu seconds=%.3f fps=%.3f "
            "audio_started=%u queue_errors=%u underruns=%llu "
            "min_queue_frames=%u max_queue_frames=%u "
            "key_presses=%llu touch_presses=%llu last_touch=(%d,%d) "
            "frame_fnv=(%016llx,%016llx)\n",
            static_cast<unsigned long long>(shown_frames), soak_seconds,
            soak_seconds > 0.0 ? shown_frames / soak_seconds : 0.0,
            audio_started ? 1u : 0u, audio_queue_error ? 1u : 0u,
            static_cast<unsigned long long>(audio_underruns),
            audio_min_queue == std::numeric_limits<uint32_t>::max()
                ? 0u : audio_min_queue,
            audio_max_queue,
            static_cast<unsigned long long>(host_key_presses),
            static_cast<unsigned long long>(host_touch_presses),
            last_touch_event_x, last_touch_event_y,
            static_cast<unsigned long long>(top_hash),
            static_cast<unsigned long long>(bottom_hash));
        const double tick_seconds = 1.0 / static_cast<double>(frequency);
        std::fprintf(stderr,
            "[sdl] phases: emu=%.3fs present=%.3fs drain=%.3fs other=%.3fs "
            "max_emu_ms=%.1f@f%llu slow32ms=%llu underrun_frames=[%llu,%llu]\n",
            phase_emu_ticks * tick_seconds,
            phase_present_ticks * tick_seconds,
            phase_drain_ticks * tick_seconds,
            soak_seconds - (phase_emu_ticks + phase_present_ticks +
                            phase_drain_ticks) * tick_seconds,
            max_emu_ticks * tick_seconds * 1000.0,
            static_cast<unsigned long long>(max_emu_frame),
            static_cast<unsigned long long>(slow_frames_32ms),
            static_cast<unsigned long long>(first_underrun_frame),
            static_cast<unsigned long long>(last_underrun_frame));
        std::fprintf(stderr,
            "[sdl] present detail: adaptive=%.3fs upload=%.3fs "
            "draw=%.3fs swap=%.3fs\n",
            phase_adaptive_ticks * tick_seconds,
            phase_upload_ticks * tick_seconds,
            phase_draw_ticks * tick_seconds,
            phase_swap_ticks * tick_seconds);
        std::fprintf(stderr,
            "[sdl] frame interpolation: mode=%s active=%u refresh=%dHz "
            "min_refresh=%dHz real_presents=%llu synthetic_presents=%llu\n",
            (g_sonic_pc.frame_rate >= 2 || (g_sonic_pc.frame_rate == 1 && legacy_interpolation))
                ? "blend" : "off",
            interpolation_active ? 1u : 0u,
            interpolation_refresh_hz, required_refresh(),
            static_cast<unsigned long long>(real_presents),
            static_cast<unsigned long long>(synthetic_presents));
        nds_profile_report(stderr);
    }
    const bool audio_failed = audio_queue_error ||
        (require_audio &&
         (audio_underruns != 0 || !audio_opened || !audio_started));
    const bool menu_selftest_failed = selftest_menu &&
        (selftest_event_error || !selftest_key_up || !selftest_touch_up ||
         host_key_presses != 1 || host_touch_presses != 1 ||
         last_touch_event_x != bottom_content_left + 127 ||
         last_touch_event_y != (presentation.separate ? 180 : 372) ||
         top_hash != 0xa0f41b93e4eefa55ull ||
         bottom_hash != 0x6c43b370e9cda730ull);
    const bool relative_mouse_selftest_failed = selftest_relative_mouse &&
        (relative_mouse_selftest_error || relative_mouse_selftest_stage != 10);
    if (selftest_menu)
        std::fprintf(stderr, "[sdl] menu self-test: %s\n",
                     menu_selftest_failed ? "FAIL" : "PASS");
    if (selftest_relative_mouse)
        std::fprintf(stderr, "[sdl] relative mouse self-test: %s\n",
                     relative_mouse_selftest_failed ? "FAIL" : "PASS");
    return (audio_failed || menu_selftest_failed ||
            relative_mouse_selftest_failed || compute_failed) ? 1 : 0;
}

#else

int nds_run_interactive_frontend(const NdsFrontendOptions&) {
    std::fprintf(stderr,
        "[sdl] this runner was built without SDL; configure NDS_SDL_BACKEND=SDL3 "
        "or SDL2 for interactive presentation\n");
    return 1;
}

#endif

bool nds_frontend_request_exit() {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_live_stats.active) return false;
    SDL_Event event{};
    event.type = SDL_QUIT;
    return sdl_push_event(event);
#else
    return false;
#endif
}

bool nds_frontend_debug_key(const char* key_name, bool down, bool shift) {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active || !key_name || key_name[0] == '\0')
        return false;
    const SDL_Scancode key = scancode_from_binding_name(key_name);
    g_input_debug.debug_last_key_scancode = static_cast<uint32_t>(key);
    if (key == SDL_SCANCODE_UNKNOWN)
        return false;
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.windowID = g_input_debug.top_window_id;
#if !defined(NDS_HAVE_SDL3)
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
#else
    event.key.down = down;
#endif
    event.key.repeat = 0;
    // Modifier state: savestate SAVE is Shift+F<slot> while LOAD is the bare
    // F-key, so an injected key that cannot carry Shift can only ever load.
#if defined(NDS_HAVE_SDL3)
    event.key.mod = shift ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE;
#else
    event.key.keysym.mod = shift ? KMOD_LSHIFT : KMOD_NONE;
#endif
    sdl_set_event_scancode(event, key);
    const bool pushed = sdl_push_event(event);
    if (pushed) ++g_input_debug.debug_key_events;
    else ++g_input_debug.debug_event_errors;
    return pushed;
#else
    (void)key_name;
    (void)down;
    (void)shift;
    return false;
#endif
}

bool nds_frontend_debug_mouse_button(uint8_t button, bool down) {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active || button == 0)
        return false;
    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.windowID = g_input_debug.top_window_id;
    event.button.button = button;
#if !defined(NDS_HAVE_SDL3)
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
#else
    event.button.down = down;
#endif
    event.button.clicks = 1;
    event.button.x = 128 * kWindowScale;
    event.button.y = 96 * kWindowScale;
    const bool pushed = sdl_push_event(event);
    if (pushed) ++g_input_debug.debug_mouse_button_events;
    else ++g_input_debug.debug_event_errors;
    return pushed;
#else
    (void)button;
    (void)down;
    return false;
#endif
}

bool nds_frontend_debug_mouse_motion(int dx, int dy) {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active)
        return false;
    SDL_Event event{};
    event.type = SDL_MOUSEMOTION;
    event.motion.windowID = g_input_debug.top_window_id;
    event.motion.x = 128 * kWindowScale;
    event.motion.y = 96 * kWindowScale;
    event.motion.xrel = dx;
    event.motion.yrel = dy;
    const bool pushed = sdl_push_event(event);
    if (pushed) ++g_input_debug.debug_mouse_motion_events;
    else ++g_input_debug.debug_event_errors;
    return pushed;
#else
    (void)dx;
    (void)dy;
    return false;
#endif
}

bool nds_frontend_debug_touch(uint16_t x, uint16_t y, bool down) {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active || !g_input_debug.bottom_window_id ||
        x >= kScreenWidth || y >= kScreenHeight)
        return false;
    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.windowID = g_input_debug.bottom_window_id;
    event.button.button = SDL_BUTTON_LEFT;
#if !defined(NDS_HAVE_SDL3)
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
#else
    event.button.down = down;
#endif
    event.button.clicks = 1;
    const auto& rect = g_sonic_screen_layout.lcd[1];
    SDL_Renderer* renderer = g_sonic_renderer;
    float logical_x = rect.x + (rect.w - kScreenWidth) / 2 + x;
    float logical_y = rect.y + y;
    if (g_input_debug.separate) {
        renderer = SDL_GetRenderer(SDL_GetWindowFromID(g_input_debug.bottom_window_id));
        int width = 0;
        if (!renderer || !SDL_GetRenderLogicalPresentation(renderer, &width, nullptr, nullptr))
            return false;
        logical_x = (width - kScreenWidth) / 2 + x;
        logical_y = y;
    } else if (!rect.w) {
        return false;
    }
    if (!renderer || !SDL_RenderCoordinatesToWindow(
            renderer, logical_x, logical_y, &event.button.x, &event.button.y))
        return false;
    const bool pushed = sdl_push_event(event);
    if (pushed) ++g_input_debug.debug_touch_events;
    else ++g_input_debug.debug_event_errors;
    return pushed;
#else
    (void)x;
    (void)y;
    (void)down;
    return false;
#endif
}

bool nds_frontend_debug_capture_mouse() {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active)
        return false;
    if (g_input_debug.relative_mouse_captured)
        return true;
    const bool pushed = nds_frontend_debug_mouse_button(SDL_BUTTON_LEFT, true);
    if (pushed) ++g_input_debug.debug_capture_events;
    return pushed;
#else
    return false;
#endif
}

bool nds_frontend_debug_release_mouse() {
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (!g_input_debug.active)
        return false;
    if (!g_input_debug.relative_mouse_captured)
        return true;
    SDL_Event event{};
    sdl_make_window_event(event, SDL_EVENT_WINDOW_FOCUS_LOST,
                          g_input_debug.top_window_id);
    const bool pushed = sdl_push_event(event);
    if (pushed) ++g_input_debug.debug_release_events;
    else ++g_input_debug.debug_event_errors;
    return pushed;
#else
    return false;
#endif
}

void nds_frontend_live_stats(NdsFrontendLiveStats* out) {
    if (!out) return;
    *out = g_live_stats;
#if defined(NDS_HAVE_SDL3) || defined(NDS_HAVE_SDL2)
    if (g_live_stats.active)
        out->now_ticks = SDL_GetPerformanceCounter();
#endif
}

void nds_frontend_input_debug_state(NdsFrontendInputDebugState* out) {
    if (out) *out = g_input_debug;
}

void nds_frontend_black_band_scan(bool enabled, bool reset) {
    if (reset) g_black_band = {};
    g_black_band.enabled = enabled ? 1 : 0;
#if defined(NDS_HAVE_COMPUTE_RENDERER)
    nds_gpu2d_set_direct_present(
        !enabled && nds_compute_host_has_visible_context());
#endif
}

void nds_frontend_black_band_capture(NdsFrontendBlackBandCapture* out) {
    if (out) *out = g_black_band;
}

bool nds_frontend_frame_digest_enabled() { return frame_digest_enabled(); }

uint64_t nds_frontend_frame_digest_count() {
    return g_frame_digest_count.load(std::memory_order_acquire);
}

uint32_t nds_frontend_frame_digests(uint64_t from, uint32_t max,
                                    NdsFrontendFrameDigest* out) {
    if (!out || !max) return 0;
    const uint64_t count =
        g_frame_digest_count.load(std::memory_order_acquire);
    if (from >= count) return 0;
    // The oldest sequence index still resident. A reader that asks for an
    // evicted window gets nothing rather than a torn mixture of generations.
    const uint64_t oldest =
        count > kFrameDigestRing ? count - kFrameDigestRing : 0;
    if (from < oldest) from = oldest;
    uint32_t copied = 0;
    for (uint64_t i = from; i < count && copied < max; ++i, ++copied)
        out[copied] = g_frame_digests[i % kFrameDigestRing];
    // Re-check: a wrap during the copy would have overwritten the head of the
    // window. Only possible if the caller asked for ~2 minutes of history.
    const uint64_t after =
        g_frame_digest_count.load(std::memory_order_acquire);
    if (after - from > kFrameDigestRing) return 0;
    return copied;
}

#if !defined(NDS_HAVE_SDL3) && !defined(NDS_HAVE_SDL2)
extern "C" void nds_sonic_center_camera() {}
extern "C" void nds_sonic_begin_native_camera() {}
extern "C" void nds_sonic_latch_render_origin() {}
extern "C" void nds_sonic_restore_render_origin() {}
extern "C" uint32_t nds_sonic_room_camera_value(uint32_t, unsigned, uint32_t value) { return value; }
extern "C" uint32_t nds_sonic_steam_sprite_position(uint32_t value, unsigned, uint32_t, uint32_t) {
    return value;
}
extern "C" uint32_t nds_sonic_segment_cull_limit(unsigned, uint32_t original) { return original; }
extern "C" void nds_sonic_prepare_segment_sprite(uint32_t, uint32_t) {}
extern "C" uint32_t nds_sonic_piston_cull_extent(unsigned, uint32_t original, uint32_t) { return original; }
extern "C" uint32_t nds_sonic_piston_scan_flags(uint32_t flags, uint32_t) { return flags; }
extern "C" uint32_t nds_sonic_piston_tile_position_matrix(uint32_t base, unsigned, uint32_t) {
    return base;
}
extern "C" uint16_t nds_sonic_object_cull_scale(unsigned, uint16_t original) {
    return original;
}

extern "C" uint16_t nds_sonic_world_sprite_scale(unsigned, uint16_t original, uint32_t) {
    return original;
}
#endif

std::string nds_sonic_pc_debug_state() {
#if defined(NDS_HAVE_SDL3)
    int width=0,height=0;
    if(g_sonic_window)SDL_GetWindowSize(g_sonic_window,&width,&height);
    SDL_FRect viewport{};
    int output_width = 0;
    int output_height = 0;
    int vsync = -1;
    if (g_sonic_renderer) {
        SDL_GetRenderLogicalPresentationRect(g_sonic_renderer, &viewport);
        SDL_GetRenderOutputSize(g_sonic_renderer, &output_width, &output_height);
        if (!SDL_GetRenderVSync(g_sonic_renderer, &vsync)) vsync = -1;
    }
    std::string out="{\"active\":"+std::to_string(g_sonic_window?1:0)+
        ",\"screen_mode\":"+std::to_string(g_sonic_pc.screen_mode)+
        ",\"window_mode\":"+std::to_string(g_sonic_pc.window_mode)+
        ",\"resolution\":"+std::to_string(g_sonic_pc.resolution)+
        ",\"width\":"+std::to_string(width)+",\"height\":"+std::to_string(height)+
        ",\"focus\":"+std::to_string(g_sonic_focus_screen)+
        ",\"main_screen\":"+std::to_string(g_sonic_main_screen)+
        ",\"player\":"+std::to_string(g_sonic_player_active?1:0)+
        ",\"menu_language\":"+std::to_string(g_sonic_pc.menu_language)+
        ",\"game_language\":"+std::to_string(g_sonic_pc.game_language)+
        ",\"border\":"+std::to_string(g_sonic_pc.border)+
        ",\"aspect_mode\":"+std::to_string(g_sonic_active_aspect_mode)+
        ",\"frame_rate\":"+std::to_string(kSonicDisplayRates[g_sonic_pc.frame_rate])+
        ",\"refresh_hz\":"+std::to_string(g_sonic_window ? window_refresh_hz(g_sonic_window) : 0)+
        ",\"logical_width\":"+std::to_string(g_sonic_screen_layout.width)+
        ",\"logical_height\":"+std::to_string(g_sonic_screen_layout.height)+
        ",\"fill_output\":"+std::to_string(g_sonic_screen_layout.fill_output ? 1 : 0)+
        ",\"touch_left\":"+std::to_string(g_sonic_screen_layout.lcd[1].x)+
        ",\"touch_top\":"+std::to_string(g_sonic_screen_layout.lcd[1].y)+
        ",\"viewport_width\":"+std::to_string(viewport.w)+
        ",\"viewport_height\":"+std::to_string(viewport.h)+
        ",\"output_width\":"+std::to_string(output_width)+
        ",\"output_height\":"+std::to_string(output_height)+
        ",\"filter\":"+std::to_string(g_sonic_pc.filter)+
        ",\"vsync\":"+std::to_string(vsync)+
        ",\"audio_output\":"+std::to_string(g_sonic_pc.audio_output)+
        ",\"audio_volume\":"+std::to_string(g_sonic_pc.audio_volume)+
        ",\"renderer_backend\":"+std::to_string(g_sonic_pc.renderer_backend)+
        ",\"lcd_layout\":"+std::to_string(g_sonic_pc.lcd_layout)+
        ",\"lcd_gap\":"+std::to_string(g_sonic_pc.lcd_gap)+
        ",\"hud_inset\":"+std::to_string(g_sonic_pc.hud_inset)+
        ",\"dual_monitors\":"+std::to_string(g_sonic_pc.dual_monitors)+
        ",\"dual_monitors_active\":"+std::to_string(g_input_debug.active && g_input_debug.separate ? 1 : 0)+
        ",\"glove_cursor\":"+std::to_string(g_sonic_window && SDL_GetCursor() != SDL_GetDefaultCursor() ? 1 : 0)+
        ",\"menu_open\":"+std::to_string(g_sonic_menu && g_sonic_menu->ui && recomp_runtime_ui_is_open(g_sonic_menu->ui)?1:0)+
        ",\"capture\":"+std::to_string(g_sonic_menu?g_sonic_menu->capture_kind:0)+
        ",\"text_edit\":"+std::to_string(g_sonic_menu ?
            recomp_runtime_ui_wants_text_input(g_sonic_menu->ui) : 0);
    auto bindings=[&](const char* name,const auto& values){
        out+=",\"";out+=name;out+="\":[";
        for(size_t i=0;i<values.size();++i){if(i)out+=',';out+=std::to_string(values[i]);}
        out+=']';
    };
    bindings("keys",g_sonic_pc.keys);bindings("buttons",g_sonic_pc.buttons);
    bindings("menu_keys",g_sonic_pc.menu_keys);bindings("menu_buttons",g_sonic_pc.menu_buttons);
    return out+"}";
#else
    return "{\"active\":0}";
#endif
}



