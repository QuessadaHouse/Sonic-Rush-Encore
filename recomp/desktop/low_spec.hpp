#pragma once
// Optional Low Spec preset. Off unless low-spec.cfg says "on" (RUSH_LOW_SPEC=0/1 overrides it).
//
// It never touches the guest: physics, clock, input, music and voices run for
// every tick. When the PC falls behind the 60 Hz clock, some *pictures* are
// left undrawn so the game keeps its real speed and the audio keeps its data.
// A PC that keeps up draws every frame, exactly as with the preset off.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void nds_gpu2d_set_draw_skip(bool skip);
void nds_gpu3d_set_draw_skip(bool skip);

namespace desktop {
class LowSpec {
    bool on=false,planned=false,skipping=false;
    unsigned streak=0;
    static bool read() {
        if(const char* v=std::getenv("RUSH_LOW_SPEC")) return v[0]=='1';
        auto f=std::fopen("low-spec.cfg","r"); if(!f) return false;
        char word[8]{}; const bool yes=std::fscanf(f,"%7s",word)==1 && !std::strcmp(word,"on");
        std::fclose(f); return yes;
    }
public:
    unsigned skipped=0;
    LowSpec():on(read()) { std::fprintf(stderr,"[low-spec] %s\n",on?"on":"off"); }
    bool enabled() const { return on; }
    // Call right before the guest frame. `behindMs` is how late this frame
    // starts against the 60 Hz clock; `steady` means the last picture shown was
    // live gameplay, with no menu, pause or transition on top.
    // The 3D raster of a frame starts near the end of the previous one, so a
    // skip is decided one frame ahead.
    void begin(double behindMs,bool steady) {
        if(!on) return;
        skipping=planned;
        if(skipping) ++skipped;
        streak=skipping?streak+1:0;
        // At most two undrawn pictures in a row, and the second only when one is not enough.
        planned=steady && ((behindMs>4 && streak==0) || (behindMs>20 && streak<2));
        nds_gpu2d_set_draw_skip(skipping);
        nds_gpu3d_set_draw_skip(planned);
    }
    bool hidden() const { return skipping; }
};
}
