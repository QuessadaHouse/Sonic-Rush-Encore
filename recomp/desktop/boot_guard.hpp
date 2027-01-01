#pragma once
// Recovery from a graphics setting that keeps the game from opening.
// A small marker is written before any graphics API is touched and removed once
// the game has really been drawing for a few seconds, or has closed normally.
// If the marker is still there on the next start, the player is offered safe
// graphics. Nothing changes without an explicit yes, and saves are not involved.
#include <cstdio>

namespace desktop {
class BootGuard {
    static constexpr const char* path="graphics-boot.tmp";
    static constexpr unsigned steadyFrames=180;
    bool armed=false;
public:
    bool failedLast() const { FILE* f=fopen(path,"rb"); if(!f) return false; fclose(f); return true; }
    void arm() {
        FILE* f=fopen(path,"wb"); if(!f) return; // read-only folder: no guard, never a blocker
        fputs("starting\n",f); fclose(f); armed=true;
    }
    void done() { if(armed) { remove(path); armed=false; } }
    void drew(unsigned frame) { if(armed && frame>=steadyFrames) done(); }
};
}
