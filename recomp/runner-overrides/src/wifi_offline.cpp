// wifi_net.cpp -- see wifi_net.h and wifi.h for the bridge's status/scope.
//
// This file is now the SOLE Wi-Fi device-model implementation on the live
// bus: it implements every declaration in wifi.h (previously implemented
// by the retired runner/src/wifi.cpp) against the vendored melonDS Wifi
// class, plus the melonDS::NDS single-slot scheduler shim (declared in
// runner/vendor/melonds/NDS.h) and the melonDS::Platform::{Mutex_*,MP_*,
// Net_SendPacket,Net_RecvPacket[,DynamicLibrary_*]} shim functions
// (declared in runner/vendor/melonds/Platform.h) that the vendored
// Wifi.cpp/WifiAP.cpp/net/*.cpp translation units call into.
//
// melonDS::NDS::SetIRQ/ClearIRQ/CheckDMAs/GXFIFOStall/GXFIFOUnstall and
// melonDS::Platform::Log/Thread_*/Semaphore_* are already implemented in
// gpu3d.cpp for the (same, shared) NDS.h/Platform.h -- this file only adds
// the members those did not already cover. gpu3d.cpp's NDS::SetIRQ also
// pushes the Wi-Fi IRQ-assertion net-ring event when irq == IRQ_Wifi (see
// that file); nothing here duplicates it.

#include "wifi_net.h"
#include "wifi.h"
#include "emu_profile.h"
#include "network_savestate_guard.h"
#include "savestate.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <array>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <mswsock.h>
#include <ws2tcpip.h>
#endif

#if defined(NDS_ENABLE_PCAP_BACKEND) && defined(_WIN32)
#include <windows.h>
#endif

#include "io.h"
#include "state.h"        // g_nds_active, NDS_ARM9/NDS_ARM7, nds_reschedule_slice
#include "scheduler.h"    // scheduler_system_timestamp, scheduler_cpu_state (Wiimmfi M8)
#include "net/net_ring.h"
#include "net/net_classify.h"
#include "net/net_capture.h"
#include "../vendor/melonds/Platform.h"

// Explicit relative paths, not bare quote-includes: runner/src/wifi.h
// (the existing hand-written device model's header, kept as a thin bridge
// header -- see its own comment) collides case-insensitively with
// runner/vendor/melonds/Wifi.h on Windows, and quote-include search checks
// the including file's own directory (runner/src/) before any -I path, so
// a bare #include "Wifi.h" from a file in runner/src/ silently resolves to
// the WRONG header (confirmed by hitting exactly this: a "class
// melonDS::Wifi" forward-declared-but-never-completed error whose note
// pointed at wifi_net.h's forward decl, because "Wifi.h" had resolved to
// runner/src/wifi.h, which declares no such class at all).
#include "../vendor/melonds/NDS.h"
#include "../vendor/melonds/Wifi.h"
#include "../vendor/melonds/WifiAP.h"
namespace melonDS {

void NDS::RegisterEventFuncs(u32 id, void* that,
                              const std::initializer_list<EventFunc>& funcs) {
    EventID = id;
    EventThat = that;
    EventCallback = funcs.size() ? *funcs.begin() : nullptr;
    EventParam = 0;
    EventScheduled = false;
}

void NDS::UnregisterEventFuncs(u32 id) {
    if (id != EventID) return;
    EventThat = nullptr;
    EventCallback = nullptr;
    EventScheduled = false;
    EventID = kNoEvent;
}

void NDS::ScheduleEvent(u32 id, bool periodic, s32 delay, u32 funcid,
                         u32 param) {
    (void)funcid;  // Wifi always passes 0, its only registered func.
    if (id != EventID) return;
    if (EventScheduled) {
        // Real melonDS logs "EVENT ALREADY SCHEDULED" and bails rather than
        // clobbering a pending deadline; preserve that invariant.
        Platform::Log(Platform::Debug,
                       "[wifi_net] event %u already scheduled\n", id);
        return;
    }
    if (periodic) {
        EventTimestamp += static_cast<u64>(delay);
    } else {
        // Matches real melonDS::NDS::ScheduleEvent's non-periodic branch
        // (NDS.cpp:1159-1177) with CurCPU fixed to the ARM7 case (see the
        // NDS.h comment on CurrentSystemTimestamp for why that's always
        // correct for Event_Wifi): the new deadline is "now" (in system
        // cycles) plus delay (also system cycles, per
        // Wifi::ScheduleTimer's 33513982 Hz-based formula).
        EventTimestamp = CurrentSystemTimestamp + static_cast<u64>(delay);
        // A device write may schedule an earlier system event than the
        // live dispatch slice's cap already accounts for -- shorten it,
        // exactly like every other device deadline (io.cpp's
        // nds_reschedule_slice call sites for DIV/SQRT/card/SPI). Only the
        // non-periodic ("first") path needs this: a periodic reschedule
        // happens from inside nds_wifi_run_events, between CPU dispatch
        // slices, never inside one.
        nds_reschedule_slice(EventTimestamp);
    }
    EventParam = param;
    EventScheduled = true;
}

void NDS::CancelEvent(u32 id) {
    if (id == EventID) EventScheduled = false;
}

void NDS::RunPendingEvent() {
    if (!EventScheduled || !EventCallback) return;
    if (CurrentSystemTimestamp < EventTimestamp) return;
    EventScheduled = false;
    EventCallback(EventThat, EventParam);
}

}  // namespace melonDS

// ── melonDS::Platform::Mutex_* ──────────────────────────────────────────
// Backs PacketDispatcher's queue lock (PacketDispatcher.h:45). Real
// primitive (std::mutex), matching the existing Semaphore_*/Thread_* shim
// convention in gpu3d.cpp -- correct under real contention even though
// nothing drives concurrent access from this vendoring pass.

namespace melonDS::Platform {

struct Mutex { std::mutex m; };

Mutex* Mutex_Create() { return new Mutex(); }
void Mutex_Free(Mutex* mutex) { delete mutex; }
void Mutex_Lock(Mutex* mutex) { mutex->m.lock(); }
void Mutex_Unlock(Mutex* mutex) { mutex->m.unlock(); }

} // namespace melonDS::Platform
namespace {

NdsNetworkSavestateGuard g_savestate_network_guard;

bool wifi_savestate_eligibility_hook(void*, std::string* error) {
    return g_savestate_network_guard.AllowSavestate(error);
}


NdsWifiNetworkConfig g_network_config{};
struct WifiBridgeState {
    melonDS::NDS nds;
    std::unique_ptr<melonDS::Wifi> wifi;
    NdsWifiNetworkState network_state{};
};
std::unique_ptr<WifiBridgeState> g_bridge;
}

namespace melonDS::Platform {
// Same return values as network off with no local peers.
int Net_SendPacket(u8*, int len, void*) { return g_bridge && len > 0 ? len : 0; }
int Net_RecvPacket(u8*, void*) { return 0; }
void MP_Begin(void*) { g_savestate_network_guard.SetWifiDeviceActive(true); }
void MP_End(void*) { g_savestate_network_guard.SetWifiDeviceActive(false); }
int MP_SendPacket(u8*, int, u64, void*) { return 0; }
int MP_RecvPacket(u8*, u64*, void*) { return 0; }
int MP_SendCmd(u8*, int, u64, void*) { return 0; }
int MP_SendReply(u8*, int, u64, u16, void*) { return 0; }
int MP_SendAck(u8*, int, u64, void*) { return 0; }
int MP_RecvHostPacket(u8*, u64*, void*) { return 0; }
u16 MP_RecvReplies(u8*, u64, u16, void*) { return 0; }
}

bool nds_net_platform_init() { return true; }
void nds_net_platform_shutdown() {}
melonDS::Wifi* nds_wifi3d_attach() {
    if (g_bridge) return g_bridge->wifi.get();

    g_savestate_network_guard.BeginAttach();
    nds_savestate_set_eligibility_hook(wifi_savestate_eligibility_hook,
                                       nullptr);
    g_bridge = std::make_unique<WifiBridgeState>();
    g_bridge->network_state.attached = true;
    g_bridge->nds.SPI.SetFirmwareSource(nds_firmware_bytes(),
                                         nds_firmware_size());


    g_bridge->wifi = std::make_unique<melonDS::Wifi>(g_bridge->nds);
    g_savestate_network_guard.SetBackendState(false, false);
    g_savestate_network_guard.FinishAttach();
    return g_bridge->wifi.get();
}
bool nds_wifi_network_state(NdsWifiNetworkState* out) {
    if (!out || !g_bridge) return false;
    *out = g_bridge->network_state;
    return true;
}
bool nds_wifi_replay_status(NdsNetReplayStatus*) { return false; }
bool nds_wifi_local_mp_stats(NdsLocalMpStats* out) {
    if (!out || !g_bridge) return false;
    *out = {};
    return true;
}
void nds_wifi3d_detach() {
    if (!g_bridge) return;
    g_savestate_network_guard.BeginDetach();
    g_bridge.reset();
    g_savestate_network_guard.FinishDetach();
}
void nds_wifi_configure_network(const NdsWifiNetworkConfig& config) {
    g_network_config = config;
}

// Guest bus write, declared in recompiler/armv4t/runtime_arm.h (defined in
// bus.cpp); declared locally so this bridge file does not need the whole
// recompiler runtime header for one call.
extern "C" void bus_write_u32_slow(uint32_t addr, uint32_t val);

void nds_wifi_on_client_associated() {
    const uint32_t addr = g_network_config.wfc_clear_crt_errno_addr;
    if (!addr) return;
    // See NdsWifiNetworkConfig::wfc_clear_crt_errno_addr (wifi_net.h) for
    // the full rationale: the DWC connection-test thread reads a stale
    // CRT errno left at ERANGE by an earlier overflowing strtol and fails
    // every reconnect with in-game error 52200 (beads-lqa.8). Association
    // time is strictly before any of that session's parses, so clearing
    // here restores the boot-fresh state the SDK code assumes.
    uint32_t prev = 0;
    for (int i = 0; i < 4; ++i)
        prev |= static_cast<uint32_t>(bus_debug_read8(9, addr + i)) << (i * 8);
    if (prev == 0) return;
    bus_write_u32_slow(addr, 0);
    melonDS::Platform::Log(melonDS::Platform::Info,
        "[wifi_net] cleared guest CRT errno at %08X on association "
        "(was %u; stale-ERANGE 52200 workaround, beads-lqa.8)\n",
        addr, prev);
}

void nds_wifi_on_client_state_changed(uint32_t status) {
    g_savestate_network_guard.SetAssociationStatus(status);
}

void nds_wifi_on_local_mp_disconnected() {
    g_savestate_network_guard.ClearLocalMpPeer();
}

bool nds_wifi_savestate_allowed(std::string* error) {
    return g_savestate_network_guard.AllowSavestate(error);
}

NdsSavestateNetworkEligibility nds_wifi_savestate_eligibility() {
    return g_savestate_network_guard.Evaluate();
}

namespace {

constexpr uint32_t kWifiBase = 0x04800000u;
constexpr uint32_t kWifiEnd  = 0x04810000u;

// Wi-Fi is ARM7-only hardware (nds_wifi_address below gates cpu==7), so
// every path that reaches the vendored Wifi object through a bus access is
// driven by the live ARM7 timeline. Mirrors the retired wifi.cpp's
// active_system_timestamp(): g_runtime_cycles is the CURRENTLY LOADED
// CPU's live, mid-slice cycle counter (scheduler.cpp's run_slice), already
// in system(1x)/ARM7-clock units when that CPU is ARM7, or in the 2x/ARM9
// domain (needing >>1) when it is ARM9 -- defensive only, since the
// cpu==7 gate above every call site here means the ARM9 branch should
// never actually execute in practice.
uint64_t wifi_current_system_timestamp() {
    return g_nds_active == NDS_ARM9 ? (g_runtime_cycles >> 1u) : g_runtime_cycles;
}

// Register-access ring hooks live here, in the bridge, rather than as a
// vendored patch to Wifi::Read/Write: nds_wifi_read/write (below) are
// ALREADY the single funnel every bus-level Wi-Fi access passes through
// (bus.cpp calls nothing else), so wrapping the call here captures every
// access uniformly, with the real before/after register value, without
// touching vendored source at all. Direction convention: 0 = guest->host
// (the guest is driving/writing the device, analogous to TX/egress), 1 =
// host->guest (the guest is observing/reading the device, analogous to
// RX/ingress) -- see the comment on NdsNetTraceEntry::direction.
uint16_t wifi_reg_read16(melonDS::Wifi* wifi, uint32_t addr) {
    g_bridge->nds.CurrentSystemTimestamp = wifi_current_system_timestamp();
    const uint16_t value = wifi->Read(addr);
    net_ring_push(NDS_NET_EVENT_WIFI_REG_READ, /*direction=*/1,
                  static_cast<uint16_t>(addr & 0xFFFFu), value,
                  nullptr, nullptr, 0, 0, 0, 0, 0, 0);
    return value;
}

void wifi_reg_write16(melonDS::Wifi* wifi, uint32_t addr, uint16_t value) {
    g_bridge->nds.CurrentSystemTimestamp = wifi_current_system_timestamp();
    net_ring_push(NDS_NET_EVENT_WIFI_REG_WRITE, /*direction=*/0,
                  static_cast<uint16_t>(addr & 0xFFFFu), value,
                  nullptr, nullptr, 0, 0, 0, 0, 0, 0);
    wifi->Write(addr, value);
}

}  // namespace

bool nds_wifi_address(int cpu, uint32_t addr) {
    return cpu == 7 && addr >= kWifiBase && addr < kWifiEnd;
}

void nds_wifi_reset() {
    g_savestate_network_guard.ResetGuestWifi();
    melonDS::Wifi* wifi = nds_wifi3d_attach();
    if (wifi) wifi->Reset();
}

void nds_wifi_load_firmware(const uint8_t* data, uint32_t size) {
    // Boot order (main.cpp:681-682): nds_io_reset() -- which calls
    // nds_wifi_reset() above -- runs BEFORE nds_io_load_firmware()
    // populates the firmware buffer. Real melonDS's Wifi::Reset() reads RF
    // chip type and the per-channel RF calibration table straight out of
    // an ALREADY-loaded firmware image (NDS.SPI.GetFirmware(),
    // Wifi.cpp:147-186); our first Reset() above therefore ran against an
    // empty view (SPI.h's defensive all-zero/DS-default fallback, not a
    // crash, but not the real calibration data either). Rebind the SPI
    // firmware view to the fresh buffer here and re-Reset() so the
    // guest-visible state once firmware/BIOS code starts executing
    // reflects the real firmware image. This is safe: nothing has touched
    // a Wi-Fi register yet at this point in boot (the BIOS/firmware
    // haven't started running), so a second full Reset() is not
    // observable as a guest-visible glitch -- it is strictly more correct
    // than the single early Reset() alone.
    melonDS::Wifi* wifi = nds_wifi3d_attach();
    if (!g_bridge) return;
    g_bridge->nds.SPI.SetFirmwareSource(data, size);
    if (wifi) wifi->Reset();
}

void nds_wifi_rebind_firmware(const uint8_t* data, uint32_t size) {
    if (!g_bridge) return;
    g_bridge->nds.SPI.SetFirmwareSource(data, size);
}

void nds_wifi_set_power_control(bool enabled, uint64_t timestamp) {
    melonDS::Wifi* wifi = nds_wifi3d_attach();
    if (!wifi || !g_bridge) return;
    g_bridge->nds.CurrentSystemTimestamp = timestamp;
    // Wifi::SetPowerCnt(u32 val) reads the raw POWCNT2 bit (val & (1<<1));
    // io.cpp's caller has already reduced the register to that one bit
    // (nds_wifi_set_power_control's `enabled` parameter), so synthesize a
    // value carrying just that bit rather than changing this function's
    // long-lived signature.
    wifi->SetPowerCnt(enabled ? 0x0002u : 0u);
}

uint64_t nds_wifi_next_event_time() {
    if (!g_bridge) return UINT64_MAX;
    return g_bridge->nds.HasPendingEvent() ? g_bridge->nds.PendingEventTime()
                                            : UINT64_MAX;
}

void nds_wifi_run_events(uint64_t timestamp) {
    if (!g_bridge || !g_bridge->wifi) return;
    // Past the null-bridge early-out, so an offline session pays nothing.
    // While powered on the Wi-Fi US timer schedules a deadline every 8 us,
    // which both does work here and fragments the 64-cycle rounds -- the two
    // costs were previously indistinguishable inside one devices_ns bucket.
    NdsEmuScope emu_region(NDS_EMU_WIFI);
    g_bridge->nds.CurrentSystemTimestamp = timestamp;
    // Drains every event due at or before this guest-cycle rendezvous,
    // exactly mirroring the retired wifi.cpp's
    // `while (g_power_on && g_timer_deadline <= timestamp)` loop: Wifi's
    // own USTimer reschedules itself periodically (Wifi.cpp:1934,
    // ScheduleTimer(false)) every call, and UpdatePowerOn's CancelEvent
    // naturally empties HasPendingEvent() when the device powers off, so
    // no separate "is it powered on" gate is needed here -- the schedule
    // state already encodes it.
    while (g_bridge->nds.HasPendingEvent() &&
           g_bridge->nds.PendingEventTime() <= timestamp) {
        g_bridge->nds.RunPendingEvent();
    }
}

uint16_t nds_wifi_debug_if() {
    // W_IF (0x010) has no read-side special case in Wifi::Read -- it falls
    // straight through to the generic `return IOPORT(addr&0xFFF);` at the
    // end, so calling Read() directly here is side-effect-free. This is a
    // diagnostic accessor for the IRQ trace ring (io.cpp's
    // nds_note_irq_accept), not a bus transaction, so it intentionally
    // bypasses nds_wifi_read's ARM7/POWCNT2 gating and does not push a
    // net_ring event -- logging it there would conflate driver-visible
    // register traffic with an internal trace-annotation read.
    if (!g_bridge || !g_bridge->wifi) return 0u;
    return g_bridge->wifi->Read(melonDS::Wifi::W_IF);
}

uint16_t nds_wifi_debug_ie() {
    if (!g_bridge || !g_bridge->wifi) return 0u;
    return g_bridge->wifi->Read(melonDS::Wifi::W_IE);
}

uint32_t nds_wifi_read(uint32_t addr, uint32_t width, bool powered) {
    // Bus-level semantics preserved exactly as documented in wifi.h and
    // implemented by the retired wifi.cpp: the ARM7-only aperture and the
    // POWCNT2 gate are enforced HERE, not inside the vendored
    // Wifi::Read/Write -- melonDS's own NDS.cpp enforces them at its
    // ARM7Read8/16/32 call sites (case 0x04800000), not inside the Wifi
    // class itself, so the bridge must keep doing exactly that.
    if (!powered || addr < kWifiBase || addr >= kWifiEnd) return 0u;
    melonDS::Wifi* wifi = nds_wifi3d_attach();
    if (!wifi) return 0u;
    if (width == 1u) {
        // The device is 16-bit; a byte read selects a byte out of the
        // aligned halfword the device actually returns.
        const uint16_t value = wifi_reg_read16(wifi, addr & ~1u);
        return (value >> ((addr & 1u) * 8u)) & 0xFFu;
    }
    if (width == 2u) return wifi_reg_read16(wifi, addr);
    if (width == 4u)
        // 32-bit accesses split into two halfwords, low word first.
        return static_cast<uint32_t>(wifi_reg_read16(wifi, addr)) |
               (static_cast<uint32_t>(wifi_reg_read16(wifi, addr + 2u)) << 16u);
    return 0u;
}

void nds_wifi_write(uint32_t addr, uint32_t value, uint32_t width, bool powered) {
    if (!powered || addr < kWifiBase || addr >= kWifiEnd) return;
    melonDS::Wifi* wifi = nds_wifi3d_attach();
    if (!wifi) return;
    if (width == 2u) {
        wifi_reg_write16(wifi, addr, static_cast<uint16_t>(value));
    } else if (width == 4u) {
        wifi_reg_write16(wifi, addr, static_cast<uint16_t>(value));
        wifi_reg_write16(wifi, addr + 2u, static_cast<uint16_t>(value >> 16u));
    }
    // ARM7 byte writes do not route to Wifi::Write in melonDS/NDS.cpp.
}
