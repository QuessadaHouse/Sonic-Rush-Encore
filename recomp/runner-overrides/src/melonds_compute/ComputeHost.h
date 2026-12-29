// Host-context owner for the opt-in melonDS compute renderer.
// GPL-3.0-or-later; see THIRD_PARTY_ATTRIBUTION.md.
#pragma once

struct SDL_Window;
struct NdsGpu2dDirectFrame;
struct NdsGpu2dPcRasterFrame;

bool nds_compute_host_resolve_pc_raster(int lcd, const NdsGpu2dPcRasterFrame& layers,
                                       const unsigned int* native_pixels, unsigned int raster,
                                       int width, int height, void* pixels, int pitch, unsigned int foreground, bool upscale_2d,
                                       unsigned int shared_texture = 0,
                                       SDL_Window* texture_window = nullptr,
                                       void* texture_context = nullptr);

struct NdsComputePresentTicks {
    unsigned long long upload = 0;
    unsigned long long draw = 0;
    unsigned long long swap = 0;
};

bool nds_compute_host_start(SDL_Window* presentation_window = nullptr, bool pc_raster = false,
                            void* shared_context = nullptr);
bool nds_compute_host_pc_raster_shared();
bool nds_compute_host_make_current();
bool nds_compute_host_has_visible_context();
bool nds_compute_host_present_top(const unsigned int* fallback_pixels,
                                  unsigned short fallback_width,
                                  const NdsGpu2dDirectFrame* direct_frame,
                                  NdsComputePresentTicks* ticks, bool upscale_2d);
void nds_compute_host_stop();
bool nds_compute_host_active();
using NdsComputeWaitPump = void (*)(void*);
void nds_compute_host_set_wait_pump(NdsComputeWaitPump pump, void* context);
bool nds_compute_host_wait_on_fence(void* fence);

// Resolve a GL entry point through the host context. The vendored glad
// loader is generated for GL 4.3 core with no extensions, so anything the
// runner wants that only exists as an ARB extension at that level (notably
// ARB_buffer_storage's glBufferStorage, used for the persistently mapped
// 3D readback buffer) has to come from here rather than from glad. Returns
// nullptr when no context has been created or the driver lacks the entry.
typedef void (*NdsGlProc)(void);
NdsGlProc nds_compute_host_gl_proc(const char* name);

// GL identification strings, captured once when the context comes up. These
// were previously only printed to stderr, which meant a field diagnostics
// bundle could not say which GPU/driver produced it -- the single most
// load-bearing fact when a performance report arrives from a machine nobody
// has access to. Empty strings until a context has been created.
const char* nds_compute_host_gl_renderer();
const char* nds_compute_host_gl_vendor();
const char* nds_compute_host_gl_version();
