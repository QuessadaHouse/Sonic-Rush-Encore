#pragma once
// Source-only proposal. No use by current runtime.
// All values come from scheduler-thread native HUD/frame state, not a host font,
// and this helper performs no guest RAM, OAM or VRAM writes.
#include <cstdint>
#include <cstddef>
namespace encore_normal_lives {
constexpr uint64_t NativeAtlasFNV=0x6fd135ff03ba5c9aull;
struct Obj { uint16_t a0=0, a1=0, a2=0; };
struct Plan { bool valid=false; unsigned slot=0; Obj source{},tens{},units{}; };
struct Frame {
    bool enabled=false, normalGameplay=false;
    uint16_t zoneAct=0;
    uint32_t mode=0, character=0, hudFlags=0, globalLives=0, hudLives=0,
        packed=0, previous=0, dispcnt=0, atlas=0, digitVram=0;
    unsigned engine=0;
    int16_t nativeX=0,nativeY=0;
};
constexpr uint64_t atlas_hash(const uint8_t* bytes, size_t len) {
    uint64_t h=0xcbf29ce484222325ull;
    for(size_t i=0;i<len;i++)h=(h^bytes[i])*0x100000001b3ull;
    return h;
}
// Atlas must be obtained from immutable (frame-consistent) mapped OBJ VRAM
// on the scheduler thread. Call only with native USA coverage established and
// actual task/animator pointer range/fingerprint verified. No special/boss,
// Time Attack, or stale/hidden/mismatched digit. Strict fail-closed.
inline Plan build(const Frame& f, const Obj* oam, size_t count,
                  const uint8_t* atlas, size_t atlasBytes) {
    if(!f.enabled || !f.normalGameplay || (f.zoneAct&255u)>=7 ||
       (f.zoneAct>>8)>=2 || f.mode!=0 || f.character>1 ||
       (f.hudFlags&0x10u) || f.globalLives<10 || f.globalLives>99 ||
       f.hudLives!=f.globalLives || f.packed!=9 || f.previous!=9 ||
       f.engine>1 || !(f.dispcnt&0x10u) || !oam || count!=128 ||
       !atlas || atlasBytes!=1280 ||
       atlas_hash(atlas,atlasBytes)!=NativeAtlasFNV) return {};
    const uint32_t base=f.engine?0x06600000u:0x06400000u;
    if(f.atlas<base || f.atlas>=base+0x40000u ||
       f.digitVram!=f.atlas+9*128) return {};
    const unsigned boundary=32u<<((f.dispcnt>>20)&3u);
    if(128%boundary || (f.atlas-base)%boundary) return {};
    const unsigned tile=(f.atlas-base)/boundary, stride=128/boundary;
    if(tile+9*stride>1023) return {};
    // Source animator origin (38,188) plus authored BAC offset (-6,-12).
    // use actual native LCD coordinates, including camera shake, not fixed HUD.
    const unsigned x=(unsigned)(f.nativeX-6)&511u, y=(unsigned)(f.nativeY-12)&255u;
    const Obj expected{uint16_t(y),uint16_t(0x4000u|x),
                       uint16_t(0x1000u|(tile+9*stride))};
    unsigned slot=0,matches=0;
    for(unsigned i=0;i<count;i++) {
        const Obj a=oam[i];
        if(a.a0==expected.a0 && a.a1==expected.a1 && a.a2==expected.a2){
            slot=i;matches++;
        }
    }
    if(matches!=1)return {};
    const uint32_t t=f.globalLives/10,u=f.globalLives%10;
    return {true,slot,expected,
        {expected.a0,expected.a1,uint16_t(0x1000u|(tile+t*stride))},
        {expected.a0,uint16_t(0x4000u|((x+10u)&511u)),uint16_t(0x1000u|(tile+u*stride))}};
}
} // namespace encore_normal_lives


