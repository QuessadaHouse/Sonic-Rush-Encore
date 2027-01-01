#include "sonic_diag_log.h"
#include <chrono>
// tier3.cpp — see tier3.h.
//
// The reference interpreter (external/arm-recomp-core/common/interpreter.cpp) is the
// always-correct execution floor. It operates on armv4t::CPUState +
// armv4t::Bus; this file bridges those to the runner's g_cpu and C bus ABI,
// and drives the fetch→decode→step loop with cross-tier exits.

#include "tier3.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>

#include "interpreter.h"
#include "arm_decode.h"
#include "thumb_decode.h"
#include "cpu_state.h"
#include "bus.h"

#include "runtime_arm.h"
#include "frontend.h"
#include "gpu2d.h"
#include "dispatch_lookup.h"
#include "state.h"
#include "io.h"
#include "coverage_manifest.h"
#include "live_overlay.h"
#include "emu_profile.h"
#include "sonic_jump_input.h"
#include "sonic_pc_settings.h"

#include "boss_native_trace.hpp"
namespace { encore_boss_private::Session g_boss_native_trace; }
extern "C" {
unsigned rush_super_boss_trial_mode=[](){const char* s=std::getenv("RUSH_SUPER_BOSS_TRIAL");return unsigned(s&&s[0]=='1'&&!s[1]);}();
unsigned rush_super_boss_trace_mode=[](){const char* s=std::getenv("RUSH_SUPER_BOSS_TRACE");return unsigned(rush_super_boss_trial_mode||(s&&s[0]=='1'&&!s[1]));}();
void rush_super_boss_ring_trace(unsigned pc,const unsigned* regs){g_boss_native_trace.ring(pc,regs);}
unsigned rush_super_boss_prepare_trial(unsigned enabled,unsigned gameplay,unsigned stage,unsigned actor,unsigned alreadyActive){
    return rush_super_boss_trial_mode?g_boss_native_trace.prepareTrial(enabled,gameplay,stage,actor,alreadyActive):0u;
}
void rush_super_boss_publish_trial(unsigned enabled,unsigned active,unsigned paused,unsigned stage,unsigned actor){
    if(rush_super_boss_trial_mode)g_boss_native_trace.publishTrial(enabled,active,paused,stage,actor);
}
}

using armv4t::CPUState;
using armv4t::Interpreter;
using armv4t::Instr;

// Runtime/scheduler hooks (defined in runtime_arm.cpp).
extern "C" int  nds_has_bank(uint32_t pc, int thumb);
extern "C" int  nds_slice_over(void);
extern "C" void runtime_publish_fast_limit(void);
extern "C" uint32_t nds_exception_base(void);

namespace {

constexpr uint32_t kTier3TraceSize = 4096;
Tier3TraceEvent g_trace[kTier3TraceSize];
uint32_t g_trace_w = 0;
uint32_t g_trace_count = 0;
uint64_t g_trace_seq = 0;
Tier3Stats g_stats{};
std::vector<Tier3CoverageEntry> g_coverage;
std::unordered_map<uint64_t, uint32_t> g_coverage_index;

void coverage_note(uint32_t pc, bool thumb, uint8_t kind, uint32_t caller) {
    // beads-yjp.28: recording is unconditional. This used to be gated behind
    // g_discover_static_misses, which no shipped launcher passes, so a
    // player's process kept an empty map for its entire run and their
    // playthrough taught the project nothing. The map deduplicates on
    // (cpu, pc, mode, kind) and only counts hits after the first, so the
    // steady-state cost is one hash lookup on a path that has already run a
    // full interpreter step. The flag keeps its OTHER meaning below -- the
    // static-BIOS-miss execution allowance -- which stays opt-in.
    pc &= ~1u;
    const uint8_t cpu = g_nds_active == NDS_ARM7 ? 1u : 0u;
    const uint64_t key = uint64_t{pc} |
                         (uint64_t{kind} << 32u) |
                         (uint64_t{thumb ? 1u : 0u} << 40u) |
                         (uint64_t{cpu} << 41u);
    auto found = g_coverage_index.find(key);
    if (found != g_coverage_index.end()) {
        ++g_coverage[found->second].hits;
        return;
    }
    g_coverage_index.emplace(key, static_cast<uint32_t>(g_coverage.size()));
    g_coverage.push_back({1u, pc, caller, cpu,
                          static_cast<uint8_t>(thumb ? 1u : 0u), kind});
}

uint32_t pack_cpsr(const CPUState& c) {
    return (uint32_t(c.cpsr.n) << 31) | (uint32_t(c.cpsr.z) << 30) |
           (uint32_t(c.cpsr.c) << 29) | (uint32_t(c.cpsr.v) << 28) |
           (uint32_t(c.cpsr.q) << 27) |
           (uint32_t(c.cpsr.i) << 7)  | (uint32_t(c.cpsr.f) << 6)  |
           (uint32_t(c.cpsr.t) << 5)  | uint32_t(c.cpsr.mode);
}

bool trace_pc(uint32_t pc) {
    return (pc >= 0x021F0000u && pc < 0x021F0040u) ||
           (pc >= 0x0231FE00u && pc < 0x0231FE80u) ||
           (pc >= 0x037FD7A0u && pc < 0x037FD7C0u) ||
           (pc >= 0x0380F800u && pc < 0x0380F900u);
}

bool static_bios_pc(uint32_t pc) {
    return (g_nds_active == NDS_ARM9)
        ? (pc >= 0xFFFF0000u && pc < 0xFFFF1000u)
        : (pc < 0x00004000u);
}

void trace_push(const CPUState& c, uint8_t phase, uint32_t pc,
                uint32_t raw, uint32_t next_pc, uint8_t result) {
    Tier3TraceEvent& e = g_trace[g_trace_w];
    e.seq = ++g_trace_seq;
    e.cpu = static_cast<uint8_t>(g_nds_active);
    e.thumb = c.cpsr.t ? 1 : 0;
    e.phase = phase;
    e.result = result;
    e.pc = pc;
    e.raw = raw;
    e.next_pc = next_pc;
    e.cpsr = pack_cpsr(c);
    e.r0 = c.R[0];
    e.r1 = c.R[1];
    e.r2 = c.R[2];
    e.r3 = c.R[3];
    e.r12 = c.R[12];
    e.sp = c.R[13];
    e.lr = c.R[14];
    e.cycles = g_runtime_cycles;
    g_trace_w = (g_trace_w + 1u) % kTier3TraceSize;
    if (g_trace_count < kTier3TraceSize) ++g_trace_count;
}

// Bus adapter: forward the interpreter's accesses to the C bus ABI (which
// applies the DS memory map, TCM, I/O, and the always-on access ring).
struct RtBus : armv4t::Bus {
    mutable uint32_t data_cycles = 0;
    void begin_instruction() { data_cycles = 0; }
    uint8_t  read8 (uint32_t a) override { return bus_read_u8(a); }
    uint16_t read16(uint32_t a) override { return bus_read_u16(a); }
    uint32_t read32(uint32_t a) override { return bus_read_u32(a); }
    void write8 (uint32_t a, uint8_t  v) override { bus_write_u8(a, v); }
    void write16(uint32_t a, uint16_t v) override { bus_write_u16(a, v); }
    void write32(uint32_t a, uint32_t v) override { bus_write_u32(a, v); }
    uint32_t access_cycles(uint32_t a, uint8_t width,
                           bool sequential) const override {
        const uint32_t c = runtime_mem_cycles(a, width, sequential ? 1u : 0u);
        data_cycles += c;
        return c;
    }
    void coproc_write(uint32_t cp_num, uint32_t op1, uint32_t crn,
                      uint32_t crm, uint32_t op2, uint32_t value) override {
        runtime_coproc_write(cp_num, op1, crn, crm, op2, value);
    }
    uint32_t coproc_read(uint32_t cp_num, uint32_t op1, uint32_t crn,
                         uint32_t crm, uint32_t op2) override {
        return runtime_coproc_read(cp_num, op1, crn, crm, op2);
    }
    void coproc_cdp(uint32_t cp_num, uint32_t op1, uint32_t crn,
                    uint32_t crm, uint32_t op2) override {
        runtime_coproc_cdp(cp_num, op1, crn, crm, op2);
    }
};
RtBus g_bus;

// Private Extra two-digit HUD QA only. Use the original native glyph table and
// original coordinate writes/DrawFrame. R4 is saved/restored by both enclosing
// ARM functions; marker lives in guest architectural state across slice yields.
constexpr uint32_t kExtraLivesMarker=0x514c0000u;
struct ExtraLifeGlyphs { uint32_t array=0; unsigned life=0,active=0; };
static bool extra_life_range(uint32_t p,uint32_t n) {
    return p>=0x02000000u && p<=0x02400000u-n && (p&3u)==0u;
}
static bool extra_life_glyphs(ExtraLifeGlyphs& v) {
    // Exact USA Extra Zone battle overlay, no reverse engineering of arbitrary
    // pointers. Verify selected character and all ten native digit animators.
    if (g_bus.read16(0x022c457cu)!=0x0208u ||
        g_bus.read32(0x022fda5cu)!=0xe0202094u ||
        g_bus.read32(0x022fda60u)!=0xe1c010b4u ||
        g_bus.read32(0x022fda64u)!=0xe3a010bcu ||
        g_bus.read32(0x022fda68u)!=0xe1c010b6u ||
        g_bus.read32(0x022fda6cu)!=0xebf4d4aeu ||
        g_bus.read32(0x022fda70u)!=0xe28dd014u ||
        g_bus.read32(0x022fda74u)!=0xe8bd4ff0u ||
        g_bus.read32(0x02032d2cu)!=0xe92d4ff0u ||
        g_bus.read32(0x020331d8u)!=0xe8bd4ff0u) return false;
    uint32_t manager=g_bus.read32(0x0231f52cu);
    if (!extra_life_range(manager,0x64u))return false;
    uint32_t active=g_bus.read32(manager+0x3cu);
    if (active>1u)return false;
    const unsigned life=g_bus.read8(manager+0x60u+active);
    if(life<10u||life>99u)return false;
    uint32_t array=g_bus.read32(0x0231f324u);
    if(!extra_life_range(array,10u*0x48u))return false;
    const uint32_t resource=g_bus.read32(array+0x10u);
    if(!extra_life_range(resource,0x20u))return false;
    for (unsigned i=0;i<10;++i) {
        const uint32_t glyph=array+i*0x48u;
        if(g_bus.read32(glyph+0x10u)!=resource ||
           g_bus.read32(glyph+0x24u)!=4u+24u*i)return false;
    }
    v={array,life,active};return true;
}
static bool extra_life_option=false;
static bool extra_life_qa_enabled() {
    static const bool enabled=[] {
        const char* s=std::getenv("RUSH_QOL_LIVES_QA");
        return s&&s[0]=='1'&&s[1]=='\0';
    }(); return enabled||extra_life_option;
}

uint32_t arm9_internal_cost(const Instr& in) {
    uint32_t n = 0;
    if (in.op2.kind == armv4t::Op2::Kind::Shifted &&
        in.op2.shifted.by_register)
        n += 1u;
    switch (in.op) {
        case armv4t::IrOp::MUL: case armv4t::IrOp::MLA:
        case armv4t::IrOp::UMULL: case armv4t::IrOp::UMLAL:
        case armv4t::IrOp::SMULL: case armv4t::IrOp::SMLAL:
            n += in.set_flags ? 3u : 1u;
            break;
        case armv4t::IrOp::MCR: n += 2u; break;
        case armv4t::IrOp::MRC: n += 3u; break;
        default: break;
    }
    return n;
}

bool arm7_has_internal(const Instr& in) {
    if (in.op2.kind == armv4t::Op2::Kind::Shifted &&
        in.op2.shifted.by_register)
        return true;
    switch (in.op) {
        case armv4t::IrOp::MUL: case armv4t::IrOp::MLA:
        case armv4t::IrOp::UMULL: case armv4t::IrOp::UMLAL:
        case armv4t::IrOp::SMULL: case armv4t::IrOp::SMLAL:
            return true;
        default:
            return false;
    }
}

bool arm7_is_load(armv4t::IrOp op) {
    switch (op) {
        case armv4t::IrOp::LDR: case armv4t::IrOp::LDRB:
        case armv4t::IrOp::LDRH: case armv4t::IrOp::LDRSB:
        case armv4t::IrOp::LDRSH: case armv4t::IrOp::LDM:
        case armv4t::IrOp::LDRD: case armv4t::IrOp::SWP:
        case armv4t::IrOp::SWPB:
            return true;
        default:
            return false;
    }
}

// g_cpu (packed CPSR) ↔ CPUState (structured CPSR). Register windows and
// banked tables share layout (ARM_BANK_* == BankedSlot order).
void sync_in(CPUState& c) {
    for (int i = 0; i < 16; ++i) c.R[i] = g_cpu.R[i];
    uint32_t p = g_cpu.cpsr;
    c.cpsr.n = (p >> 31) & 1; c.cpsr.z = (p >> 30) & 1;
    c.cpsr.c = (p >> 29) & 1; c.cpsr.v = (p >> 28) & 1;
    c.cpsr.q = (p >> 27) & 1;
    c.cpsr.i = (p >> 7) & 1;  c.cpsr.f = (p >> 6) & 1;
    c.cpsr.t = (p >> 5) & 1;  c.cpsr.mode = p & 0x1Fu;
    c.thumb = c.cpsr.t;
    for (int i = 0; i < 6; ++i) {
        c.banked_sp[i] = g_cpu.banked_sp[i];
        c.banked_lr[i] = g_cpu.banked_lr[i];
        c.banked_spsr[i] = g_cpu.banked_spsr[i];
    }
    for (int i = 0; i < 5; ++i) {
        c.r8_12_user[i] = g_cpu.r8_12_user[i];
        c.r8_12_fiq[i]  = g_cpu.r8_12_fiq[i];
    }
}
void sync_out(const CPUState& c) {
    for (int i = 0; i < 16; ++i) g_cpu.R[i] = c.R[i];
    g_cpu.cpsr = pack_cpsr(c);
    for (int i = 0; i < 6; ++i) {
        g_cpu.banked_sp[i] = c.banked_sp[i];
        g_cpu.banked_lr[i] = c.banked_lr[i];
        g_cpu.banked_spsr[i] = c.banked_spsr[i];
    }
    for (int i = 0; i < 5; ++i) {
        g_cpu.r8_12_user[i] = c.r8_12_user[i];
        g_cpu.r8_12_fiq[i]  = c.r8_12_fiq[i];
    }
}

}  // namespace

void tier3_set_extra_two_digit_lives(bool enabled) { extra_life_option=enabled; }

void tier3_run(uint32_t /*entry*/) {
    const uint32_t cpu_index = g_nds_active == NDS_ARM7 ? 1u : 0u;
    const bool entry_thumb = (g_cpu.cpsr & CPSR_T_BIT) != 0u;
    const uint32_t entry_pc = g_cpu.R[15] & ~1u;
    // Audit recompiled CPU coverage independently of the device models.
    static const bool require_recompiled = [] {
        const char* value = std::getenv("NDS_REQUIRE_RECOMPILED_CPU");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    if (require_recompiled) {
        std::fprintf(stderr,
                     "[recompiled-cpu] interpreter required: "
                     "cpu=%s pc=0x%08X mode=%s lr=0x%08X\n",
                     cpu_index == 0 ? "arm9" : "arm7", entry_pc,
                     entry_thumb ? "thumb" : "arm", g_cpu.R[14]);
        std::_Exit(EXIT_FAILURE);
    }

    // TIER-3 INTERPRETER, carved exclusively out of NDS_EMU_EXEC_*. Before
    // this the interpreter had instruction and entry COUNTS but no host-time
    // measurement at all, so "is this title slow because of Tier 3" could only
    // be argued from counts. EXACT, not round-sampled: one entry runs until a
    // bank entry, a vector, or the slice cap, so entries are few per round and
    // each is heavy -- and in a firmware or menu workload this bucket is the
    // whole cost, which a sampler would report with useless variance.
    NdsEmuScope emu_region(cpu_index == 0 ? NDS_EMU_TIER3_ARM9
                                          : NDS_EMU_TIER3_ARM7);
    // Every native-to-Tier3 boundary is a static-coverage root. Recording
    // only the first boundary per CPU forced an otherwise deterministic
    // traversal to reveal one missing dispatch entry per rebuild. The
    // coverage map already deduplicates (CPU, PC, mode, kind) and counts
    // hits, so retain the complete root surface in one discovery pass.
    //
    // beads-yjp.62: this entry is also the ONLY moment that proves a rewritten
    // guest code window (ITCM, a swapped overlay, a runtime copy) is resident
    // right now, so a live shard that failed its guard-bytes preflight in some
    // other scene gets re-queued from here. The same answer suppresses the
    // filing below: commissioning the compiler for a page whose shard is
    // already sitting in the cache, unactivated, is what kept a fresh install
    // recompiling the same pages run after run.
    const bool entry_dormant =
        live_overlay_note_tier3_entry(g_nds_active, entry_pc);
    struct FallbackLog {
        uint32_t cpu, pc, lr;
        bool thumb;
        SonicFallbackReason reason;
        uint64_t& count;
        std::chrono::steady_clock::time_point start;
        ~FallbackLog() {
            if (start == std::chrono::steady_clock::time_point{}) return;
            const auto elapsed = std::chrono::steady_clock::now() - start;
            sonic_diag_record_fallback(cpu, pc, lr, thumb, reason, count,
                std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
        }
    };
    static const bool log_fallbacks = std::getenv("NDS_SONIC_DIAG_LOG") != nullptr;
    uint64_t logged_instructions = 0;
    const FallbackLog log{cpu_index, entry_pc, g_cpu.R[14], entry_thumb,
        entry_dormant ? SonicFallbackReason::DormantShardPending :
        bus_addr_has_write_provenance(entry_pc) ? SonicFallbackReason::OverlayWriteDirty :
        SonicFallbackReason::UnmappedSymbol, logged_instructions,
        log_fallbacks ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}};
    // Both withholding rules in one place (dispatch_lookup.h). The second
    // argument is deliberately nds_has_bank(), which returns a SELECTED row --
    // one whose validation proved byte-identical against guest memory right
    // now -- and never a merely-present one, so an address owned by a stale
    // overlay generation still files as the uncovered work it is.
    //
    // Cost: one lookup_static_cached() probe per Tier-3 ENTRY, not per
    // interpreted instruction, and it is the same probe the dispatcher just
    // took to decide it had to enter Tier 3 at all -- so it lands on that
    // slot's cached-absent hit with no byte comparison. The comparison only
    // re-runs when the dispatch epoch bumps or a guest write moves one of the
    // validation's backing page generations, which is exactly the
    // per-(cpu, page, generation) amortization this needs.
    if (nds_tier3_file_decision(entry_dormant,
                                nds_has_bank(entry_pc, entry_thumb ? 1 : 0) !=
                                    0) == NdsTier3FileDecision::File) {
        coverage_note(g_cpu.R[15], entry_thumb, TIER3_COVERAGE_ROOT,
                      g_cpu.R[14]);
        coverage_note_generation_entry(
            g_nds_active == NDS_ARM7 ? 1 : 0, g_cpu.R[15], entry_thumb,
            TIER3_COVERAGE_ROOT, g_cpu.R[14]);
    }
    ++g_stats.entries[cpu_index];
    CPUState ic;
    sync_in(ic);
    const bool trace_this_entry =
        g_runtime_deep_trace &&
        ((g_nds_active == NDS_ARM9) || trace_pc(ic.R[15]));
    if (trace_this_entry) trace_push(ic, 0, ic.R[15], 0, ic.R[15], 0);

    long guard = 0;
    // beads-yjp.53: a transfer the interpreter executes is only a Tier-3
    // coverage observation if the TARGET has no bank. The note used to be
    // written the moment the branch retired, one iteration before the loop
    // asks nds_has_bank() about that same target -- so every Tier-3 -> native
    // hand-off was recorded as an uncovered entry point. The consequences were
    // not cosmetic: the coverage manifest is the live compiler's work list, so
    // the compiler spent whole batches re-covering pages that were ALREADY
    // running natively (field logs from v0.6.4 show runs 1 and 2 of a session
    // recompiling exactly the pages the shipped cache already served), and a
    // field bundle read as "the hot pages never leave Tier 3" when 93% of the
    // recorded entry hits were at addresses a registered shard owned.
    //
    // So hold the observation for one iteration and let the takeover check
    // that already runs decide. Zero extra dispatch probes: the answer is the
    // one the loop needs anyway. An observation held when the loop exits at a
    // scheduler boundary is dropped -- the same call is observed again on
    // re-entry, and inventing a gap at a boundary is exactly the error being
    // fixed.
    bool pending_entry = false;
    uint32_t pending_pc = 0u;
    uint32_t pending_caller = 0u;
    uint8_t pending_kind = 0u;
    bool pending_thumb = false;
    while (true) {
        uint32_t pc = ic.R[15];
        bool thumb = ic.cpsr.t;

        // Keep the runtime-visible architectural state current while Tier 3
        // is executing.  Device side effects and timing helpers consult
        // g_cpu (not the interpreter's private CPUState), so leaving it at
        // the tier-entry snapshot makes interworking code use the wrong
        // instruction-set state for subsequent fetches.
        sync_out(ic);

        // Deadline-bounded exit polling (beads-yjp.42 phase 1, Tier-3 half).
        // Same contract as the generated-bank path: while
        // g_runtime_cycles < g_nds_fast_limit, NONE of this loop's exit
        // conditions can be true, so the five cross-TU predicate calls per
        // interpreted instruction collapse to one compare. See
        // recompiler/armv4t/runtime_arm.h for the publish rule and the re-arm
        // sites; the argument here is tighter than on the bank path:
        //   * nds_slice_over  -- the limit never exceeds g_cycle_cap, which is
        //     exactly what slice_over compares against.
        //   * nds_irq_pending -- a nonzero pending cache refuses to publish,
        //     and irq_recompute (its single funnel) clears the deadline.
        //   * nds_cpu_halted / nds_dma_cpu_stalled -- both are entered by THIS
        //     CPU's own store during an interpreted instruction, and both
        //     entry points (nds_cpu_enter_halt, dma_start) already call
        //     runtime_request_yield_poll, which zeroes the deadline.
        //   * nds_event_break_hit / g_nds_insn_stop -- set by brk_check, which
        //     also calls runtime_request_yield_poll, and armed by
        //     nds_event_break_arm, which clears the deadline explicitly for
        //     the cross-thread case.
        const bool poll_exits = g_runtime_cycles >= g_nds_fast_limit;

        // insn7/insn9 anchor reached during interpreted code → stop AT this
        // (not-yet-executed) instruction, symmetric with the bank path's
        // runtime_should_yield check. State is fully in `ic`; sync_out below.
        // A FIFO/IPCSYNC/SPI/DMA event can fire inside an interpreted
        // instruction. Finish that instruction (and any immediate IRQ entry),
        // then unwind so run_to_event stops at its exact boundary instead of
        // executing the remainder of the Tier-3 slice.
        if (poll_exits && nds_event_break_hit()) {
            sync_out(ic);
            nds_preserve_unwind_state();
            break;
        }
        if (poll_exits && g_nds_insn_stop) {
            // Propagate the per-instruction stop through any enclosing static
            // dispatch frames (notably BIOS IRQ -> copied-RAM handler).  A bare
            // break returns normally and lets the interrupted bank execute a
            // few more instructions, corrupting the exact-index observer.
            nds_preserve_unwind_state();
            break;
        }

        // Tier-1 takeover: a static bank covers this PC — hand back to the
        // dispatcher (it will call the recompiled function).
        const bool covered = nds_has_bank(pc & ~1u, thumb ? 1 : 0) != 0;
        if (pending_entry) {
            // Resolve the transfer observation held from the previous
            // iteration against the takeover answer for its own target.
            //
            // Same rule as the ROOT filing above, same order, one helper
            // (dispatch_lookup.h). `covered` is nds_has_bank() for THIS pc,
            // which the pending_pc == pc guard makes the pending target's own
            // answer -- and it is a live-validity answer, not a presence one,
            // so an address owned only by a stale overlay generation still
            // files. What it does NOT catch is a page whose shard exists but
            // is dormant; filing that one puts the page straight back on the
            // live compiler's work list, which is how one field session spent
            // twelve runs recompiling the pages its own cache already held.
            if ((pending_pc & ~1u) == (pc & ~1u) &&
                nds_tier3_file_decision(
                    live_overlay_dormant_covers(g_nds_active,
                                                pending_pc & ~1u),
                    covered) == NdsTier3FileDecision::File) {
                coverage_note(pending_pc, pending_thumb, pending_kind,
                              pending_caller);
                coverage_note_generation_entry(
                    g_nds_active == NDS_ARM7 ? 1 : 0, pending_pc,
                    pending_thumb, pending_kind, pending_caller);
            }
            pending_entry = false;
        }
        if (covered) {
            nds_preserve_unwind_state();
            break;
        }
        // Only RAM-resident copied code belongs to Tier 3 (main RAM, WRAM,
        // or ARM9 ITCM); anything else is a genuine gap. The bus owns the
        // memory map, so ask it (covers the ITCM mirror the firmware uses
        // for its IRQ handler).
        const uint32_t fetch_addr = pc & (thumb ? ~1u : ~3u);
        const uint32_t fetch_size = thumb ? 2u : 4u;
        if (!bus_range_has_write_provenance(fetch_addr, fetch_size) &&
            !(g_discover_static_misses && static_bios_pc(pc & ~1u))) {
            // Hand the invalid/static target back to the scheduler so the
            // normal dispatcher can resolve it or report a real miss. Never
            // return normally into the stale host frame that entered Tier 3.
            nds_preserve_unwind_state();
            break;
        }

        // Retired-instruction counter (insn9/insn7), symmetric with the
        // recompiled-bank runtime_insn_fp hook: one bump per interpreted guest
        // instruction, counted as it begins (committed to execute).
        ++g_stats.instructions[g_nds_active == NDS_ARM7 ? 1 : 0];
        nds_note_insn_retired(g_nds_active);
        // beads-yjp.28: capture the code being interpreted, here rather than
        // at coverage_note, because straight-line execution that falls through
        // into the next page produces no coverage entry of its own and would
        // leave holes in the captured runs.
        coverage_note_exec(g_nds_active == NDS_ARM7 ? 1 : 0, pc);
        live_overlay_note_tier3(g_nds_active, pc);
        // Current-PC fetch correction.  For a taken branch melonDS JumpTo
        // replaces the source fetch with the target pipeline refill, so this
        // is applied below only when the instruction does not branch.
        const uint32_t code_correction = runtime_code_cycles(pc & ~1u);

        static constexpr auto hook_pages = [] {
            std::array<bool, 1024> pages{};
            for (const uint32_t addr : {0x02334dccu, 0x0206a5ecu, 0x02339dd4u,
                                       0x02343decu, 0x02068e68u, 0x0206bad0u,
                                       0x02032924u, 0x0206c420u, 0x02323004u,
                                       0x023084d8u, 0x0231a880u, 0x022fda5cu})
                pages[(addr >> 12) & 1023u] = true;
            return pages;
        }();
        // Boss trace switch was unreachable: its PCs are not on the older
        // ordinary/Extra hook pages. Derive the separate diagnostic page mask
        // from the exact opcode table so new accepted sites cannot be omitted.
        static constexpr auto boss_hook_pages = [] {
            std::array<bool, 1024> pages{};
            pages[(0x0235c168u >> 12) & 1023u] = true;
            for (const auto& site : encore_boss_private::hits) {
                pages[(site.entry >> 12) & 1023u] = true;
                pages[(site.sub >> 12) & 1023u] = true;
                pages[(site.post >> 12) & 1023u] = true;
                if (site.threshold) pages[(site.threshold >> 12) & 1023u] = true;
            }
            return pages;
        }();
        static_assert(boss_hook_pages[(0x022c6be8u >> 12) & 1023u]);
        const auto hook_page = (fetch_addr >> 12) & 1023u;
        const bool sonic_arm = !thumb && g_nds_active == NDS_ARM9 &&
            (fetch_addr >> 22) == (0x02000000u >> 22) &&
            (hook_pages[hook_page] || (rush_super_boss_trace_mode && boss_hook_pages[hook_page]));
        uint32_t extraLifeMarker=0;
        Instr in;
        if (thumb) {
            in = armv4t::ThumbDecoder::decode(g_bus.read16(fetch_addr), fetch_addr);
        } else {
            uint32_t opcode = g_bus.read32(fetch_addr);
            if (sonic_arm) {
                if(rush_super_boss_trace_mode){
                    switch(fetch_addr){
                    case 0x0235c168u:
                    case 0x022c6bc0u:
                    case 0x022c6be8u:
                    case 0x022c6bf0u:
                    case 0x022c6cfcu:
                    case 0x022cd880u:
                    case 0x022cd8b8u:
                    case 0x022cd8c0u:
                    case 0x022cdad4u:
                    case 0x022cdbb0u:
                    case 0x022cdbe8u:
                    case 0x022cdbf0u:
                    case 0x022cdd58u:
                    case 0x022d8db0u:
                    case 0x022d8e24u:
                    case 0x022d8e2cu:
                    case 0x022d8f58u:
                    case 0x022ded44u:
                    case 0x022ded90u:
                    case 0x022ded98u:
                    case 0x022dedd8u:
                    case 0x022e0c94u:
                    case 0x022e0cb8u:
                    case 0x022e0cc4u:
                    case 0x022e0d98u:
                    case 0x022e0e7cu:
                    case 0x022e0ea0u:
                    case 0x022e0eacu:
                    case 0x022e0f94u:
                    case 0x022eb5fcu:
                    case 0x022eb7d4u:
                    case 0x022eb7dcu:
                    case 0x022eb7e8u:
                    case 0x022f50b0u:
                    case 0x022f50ecu:
                    case 0x022f50f4u:
                    case 0x022f51a0u:
                    case 0x022f51b0u:
                        opcode=g_boss_native_trace.tier(fetch_addr,opcode,ic.R);break;
                    default:break;
                    }
                }
                switch (fetch_addr) {
                case 0x022fda5cu: {
                    ExtraLifeGlyphs plan;
                    // Native clamp has already made R4=9. The first digit uses
                    // existing MLA R0=R4*0x48+R2, not custom drawing.
                    if(opcode==0xe0202094u && extra_life_qa_enabled() && ic.R[4]==9u &&
                       ic.R[0]==0x48u && ic.R[1]==0x26u &&
                       !nds_has_bank(0x022fda70u,0) && extra_life_glyphs(plan) && ic.R[2]==plan.array) {
                        extraLifeMarker=kExtraLivesMarker|(plan.active<<8u)|plan.life;
                        ic.R[4]=plan.life/10u;
                    }
                    break;
                }
                case 0x022fda70u: {
                    if(opcode!=0xe28dd014u || (ic.R[4]&0xffff0000u)!=kExtraLivesMarker)break;
                    // Native first DrawFrame has completed, and preserved the
                    // marker in its saved R4. Restart the original two STRH and
                    // BL instructions, not the stack-adjustment epilogue.
                    const uint32_t saved=ic.R[4]; ic.R[4]=9u;
                    ExtraLifeGlyphs plan;
                    if(extra_life_glyphs(plan) &&
                       saved==(kExtraLivesMarker|(plan.active<<8u)|plan.life) &&
                       !nds_has_bank(0x022fda60u,0)) {
                        ic.R[0]=plan.array+(plan.life%10u)*0x48u;
                        ic.R[1]=0x30u;
                        opcode=0xeafffffau; // B 022FDA60, original positioning/DrawFrame.
                    } else {
                        std::fprintf(stderr,"[qol-extra-lives] second native draw gate failed; fallback epilogue\n");
                    }
                    break;
                }
                case 0x02334dccu:
                    if (opcode == 0xe3500000u)
                        ic.R[0] = nds_sonic_piston_scan_flags(ic.R[0], ic.R[6]);
                    break;
                case 0x0206a5ecu:
                    if (opcode == 0xe59f13f4u)
                        nds_sonic_prepare_segment_sprite(ic.R[10], ic.R[9]);
                    break;
                case 0x02339dd4u:
                    if (opcode == 0xe92d4010u) nds_sonic_begin_native_camera();
                    break;
                case 0x02339e5cu:
                    if (opcode == 0xeb0021dbu) nds_sonic_center_camera();
                    break;
                case 0x02339ea4u:
                    if (opcode == 0xeb0005f6u) nds_sonic_latch_render_origin();
                    break;
                case 0x02343decu:
                    if (opcode == 0xeb00072du) nds_sonic_begin_native_camera();
                    break;
                case 0x02343df8u:
                    if (opcode == 0xe5941058u) nds_sonic_restore_render_origin();
                    break;
                }
            }
            if (g_nds_active == NDS_ARM9 && !g_sonic_pc.trick_button_jumps)
                opcode = sonic_jump_input_instruction(fetch_addr, opcode);
            in = armv4t::ArmDecoder::decode(opcode, fetch_addr);
        }
        const bool condition_passed = Interpreter::cond_passes(in.cond, ic.cpsr);
        const bool traced =
            g_runtime_deep_trace &&
            ((g_nds_active == NDS_ARM9) || trace_pc(pc));
        if (traced) trace_push(ic, 1, pc, in.raw, ic.R[15], 0);

        // The two LDRSH instructions read the sprite scale as a proxy for
        // the viewport dimensions. Preserve memory timing and fix only the
        // values used by this visibility check.
        const bool sonic_cull_x = fetch_addr == 0x02068e68u && in.raw == 0xe1d440f0u &&
            ic.R[4] == 0x0207cf80u;
        const bool sonic_cull_y = fetch_addr == 0x02068e88u && in.raw == 0xe1d440f2u &&
            ic.R[4] == 0x0207cf80u;
        // Only the sprite drawing routine uses reciprocal world scale.
        // 3D geometry is projected together on the GPU side.
        bool sonic_sprite_scale = false;
        if (condition_passed && sonic_arm &&
            fetch_addr >= 0x0206bad0u && fetch_addr <= 0x0206bb64u &&
            ic.R[(in.raw >> 16) & 15u] == 0x0207cf80u) {
            switch (fetch_addr) {
            case 0x0206bad0u: sonic_sprite_scale = in.raw == 0xe1d100f0u; break;
            case 0x0206bad4u: sonic_sprite_scale = in.raw == 0xe1d110f2u; break;
            case 0x0206bb2cu: sonic_sprite_scale = in.raw == 0xe1d000f0u; break;
            case 0x0206bb40u: sonic_sprite_scale = in.raw == 0xe1d020f2u; break;
            case 0x0206bb64u: sonic_sprite_scale = in.raw == 0x11d000f2u; break;
            }
        }
        int map_bound_extension = 0;
        if (thumb && g_nds_active == NDS_ARM9 && in.raw == 0x4288u) {
            // Overlay 1 compares the map landmarks, route dots and clouds
            // against horizontal limits authored for the native viewport.
            switch (fetch_addr) {
            case 0x022e4b10u: case 0x022e4becu: case 0x022e4cb2u: case 0x022e4decu:
                map_bound_extension = -nds_gpu2d_sonic_world_map_margin();
                break;
            case 0x022e4b16u: case 0x022e4bf2u: case 0x022e4cb8u: case 0x022e4df2u:
                map_bound_extension = nds_gpu2d_sonic_world_map_margin();
                break;
            }
        }
        if (map_bound_extension) ic.R[1] += map_bound_extension;
        g_bus.begin_instruction();
        uint32_t cyc = 1;
        Interpreter::Result r = Interpreter::step(ic, g_bus, in, &cyc);
        if(extraLifeMarker && in.raw==0xe0202094u && fetch_addr==0x022fda5cu) {
            // R4 is dead until the enclosing function restores it; original
            // DrawFrame pushes/pops R4 on every native return path.
            ic.R[4]=extraLifeMarker;
        }
        if (map_bound_extension) ic.R[1] -= map_bound_extension;
        ++logged_instructions;
        if (sonic_arm) {
            if (fetch_addr == 0x0231a880u && in.raw == 0xe0860000u)
                ic.R[0] = nds_sonic_steam_sprite_position(ic.R[0], 0, ic.R[7], ic.R[4]);
            if (fetch_addr == 0x0231a894u && in.raw == 0xe0853001u)
                ic.R[3] = nds_sonic_steam_sprite_position(ic.R[3], 1, ic.R[7], ic.R[4]);
            if (fetch_addr == 0x02032924u && in.raw == 0xe28d1050u)
                ic.R[1] = nds_sonic_piston_tile_position_matrix(ic.R[1], ic.R[6], ic.R[10]);
            if (fetch_addr == 0x0206c420u && in.raw == 0xe1d505f0u)
                ic.R[0] = nds_sonic_piston_cull_extent(0, ic.R[0], ic.R[5]);
            if (fetch_addr == 0x0206c428u && in.raw == 0xe1d505f2u)
                ic.R[0] = nds_sonic_piston_cull_extent(1, ic.R[0], ic.R[5]);
            if (fetch_addr == 0x02323004u && in.raw == 0xe28c2e12u)
                ic.R[2] = nds_sonic_segment_cull_limit(0, ic.R[2]);
            if (fetch_addr == 0x0232302cu && in.raw == 0xe28310e0u)
                ic.R[1] = nds_sonic_segment_cull_limit(1, ic.R[1]);
        }
        if (sonic_arm && fetch_addr >= 0x023084d8u && fetch_addr <= 0x023085bcu) {
            // Enemy waves wait for the authored camera to reach all four
            // chamber boundaries. A widescreen viewport can be wider than
            // the room, so feed the native origin and span to these loads.
            // The original loads still run and account for the bus cycles.
            unsigned field = 0;
            switch (fetch_addr) {
            case 0x023084d8u: if (in.raw == 0xe5951004u) field = 4u; break;
            case 0x02308524u: if (in.raw == 0xe5901008u) field = 8u; break;
            case 0x02308564u: if (in.raw == 0xe1d521feu) field = 0x1eu; break;
            case 0x02308568u: if (in.raw == 0xe5953004u) field = 4u; break;
            case 0x023085b8u: if (in.raw == 0xe1d012f0u) field = 0x20u; break;
            case 0x023085bcu: if (in.raw == 0xe5902008u) field = 8u; break;
            }
            if (field) {
                const unsigned source = (in.raw >> 16) & 15u;
                const unsigned target = (in.raw >> 12) & 15u;
                ic.R[target] = nds_sonic_room_camera_value(ic.R[source], field, ic.R[target]);
            }
        }
        if (sonic_arm && (sonic_cull_x || sonic_cull_y)) {
            ic.R[4] = static_cast<uint32_t>(static_cast<int16_t>(
                nds_sonic_object_cull_scale(sonic_cull_y, static_cast<uint16_t>(ic.R[4]))));
        }
        if (sonic_sprite_scale) {
            const unsigned reg = (in.raw >> 12) & 15u;
            ic.R[reg] = static_cast<uint32_t>(static_cast<int16_t>(
                nds_sonic_world_sprite_scale((in.raw & 2u) != 0,
                    static_cast<uint16_t>(ic.R[reg]), ic.R[6])));
        }
        if (g_nds_active != NDS_ARM9 && thumb &&
            in.op == armv4t::IrOp::MUL) {
            // melonDS ARM7 T_MUL_REG models the architecturally-destroyed C
            // flag as clear. ARM9 preserves it, so keep this runtime-specific
            // rather than baking a CPU identity into the portable core.
            ic.cpsr.c = false;
        }

        const bool branch_op =
            in.op == armv4t::IrOp::B || in.op == armv4t::IrOp::BL ||
            in.op == armv4t::IrOp::BX || in.op == armv4t::IrOp::BLX_reg ||
            in.op == armv4t::IrOp::BLX_imm ||
            in.op == armv4t::IrOp::BL_suffix;
        if (r == Interpreter::Result::Swi) {
            const uint32_t target = nds_exception_base() + 0x08u;
            cyc = (g_nds_active == NDS_ARM9)
                ? arm9_refill_cycles(target)
                : arm7_refill_cycles(target);
        } else if (r == Interpreter::Result::Branched && branch_op) {
            const uint32_t target = (ic.R[15] & ~1u) |
                                    (ic.cpsr.t ? 1u : 0u);
            cyc = (g_nds_active == NDS_ARM9)
                ? arm9_refill_cycles(target)
                : arm7_refill_cycles(target);
        } else if (g_nds_active == NDS_ARM9) {
            const uint32_t numI = condition_passed ? arm9_internal_cost(in) : 0u;
            cyc = arm9_cycle_combine(code_correction, g_bus.data_cycles,
                                     numI, g_bus.data_cycles ? 1u : 0u);
            // Loads, ALU writes to PC and exception returns first pay their
            // source instruction's C/CD/CI cost, then JumpTo refills from the
            // runtime target.  The portable interpreter's fixed +2 refill is
            // deliberately replaced by the target-region ARM9 model above.
            if (r == Interpreter::Result::Branched) {
                const uint32_t target = (ic.R[15] & ~1u) |
                                        (ic.cpsr.t ? 1u : 0u);
                cyc += arm9_refill_cycles(target);
            }
        } else {
            const bool had_data = g_bus.data_cycles != 0u;
            cyc = arm7_cycle_combine(
                cyc, g_bus.data_cycles,
                arm7_is_load(in.op) ? 1u : 0u,
                condition_passed && arm7_has_internal(in) ? 1u : 0u);
            if (r == Interpreter::Result::Branched) {
                const uint32_t target = (ic.R[15] & ~1u) |
                                        (ic.cpsr.t ? 1u : 0u);
                if (had_data)
                    cyc += arm7_refill_cycles(target);
                else if (cyc >= 2u)
                    cyc = cyc - 2u + arm7_refill_cycles(target);
            }
        }
        // HALT can leave the prior instruction's melonDS ARM::Cycles pending
        // across sleep. Tier 3 commits that debt with the first interpreted
        // instruction, just as a generated bank's runtime_tick() does.
        g_runtime_cycles += cyc + runtime_deferred_cycles_take();
        // Re-evaluated because this instruction just advanced the clock, and
        // because anything it did that could need service (a HALTCNT store, a
        // DMA start, an IRQ raise, an event break) has already zeroed the
        // deadline through its own re-arm site.
        const bool poll_after = g_runtime_cycles >= g_nds_fast_limit;
        if (traced) {
            trace_push(ic, 2, pc, in.raw, ic.R[15],
                       static_cast<uint8_t>(r));
        }

        // Immediate DMA begins during the control-register store and stalls
        // the CPU after that instruction retires.  Preserve the completed
        // guest state and unwind exactly like the generated-bank path; the
        // scheduler will move this instruction's cost into deferred debt and
        // run DMA bus units instead of the CPU until completion.
        if (poll_after && (nds_cpu_halted(g_nds_active) ||
                           nds_dma_cpu_stalled(g_nds_active))) {
            sync_out(ic);
            nds_preserve_unwind_state();
            break;
        }

        // Keep the call-return stack balanced across tier boundaries: the
        // banks push on BL/BLX and pop (via runtime_call_should_return) on
        // a matching `bx lr`/`pop pc`. The interpreter must mirror that, or
        // a bank that BL'd into Tier-3 (whose return executes here) leaks
        // its push and eventually overflows the stack.
        if (r == Interpreter::Result::Branched && in.is_call &&
            in.op != armv4t::IrOp::BL_prefix) {
            pending_entry = true;
            pending_pc = ic.R[15];
            pending_thumb = ic.cpsr.t;
            pending_kind = TIER3_COVERAGE_CALL;
            pending_caller = pc;
            runtime_call_push_return(pc + (thumb ? 2u : 4u));
        } else if (r == Interpreter::Result::Branched && !in.is_call) {
            // A BX/LDM/POP return may interwork.  The call was pushed in the
            // caller's pre-branch mode above, but matching must use the
            // branch target's post-step T bit.  g_cpu still contains the
            // entry snapshot until the next interpreter iteration, so publish
            // `ic` now or one ARM->Thumb return leaks on every loop.
            sync_out(ic);
            const bool matched_return =
                runtime_call_should_return(ic.R[15] & ~1u) != 0;
            if (!matched_return && in.op != armv4t::IrOp::B) {
                pending_entry = true;
                pending_pc = ic.R[15];
                pending_thumb = ic.cpsr.t;
                pending_kind = TIER3_COVERAGE_INDIRECT;
                pending_caller = pc;
            }
        }

        // Discovery-only: every previously uncovered immutable-ROM branch is
        // a candidate static entry. Log it, but never auto-promote it; normal
        // execution remains fatal until the target is validated and folded.
        if (g_discover_static_misses && r == Interpreter::Result::Branched &&
            static_bios_pc(ic.R[15] & ~1u) &&
            !nds_has_bank(ic.R[15] & ~1u, ic.cpsr.t ? 1 : 0)) {
            sync_out(ic);
            runtime_discovery_note_static(ic.R[15] & ~1u,
                                          ic.cpsr.t ? 1u : 0u);
        }

        switch (r) {
            case Interpreter::Result::Normal:
            case Interpreter::Result::Branched:
                break;
            case Interpreter::Result::Swi:
                // PC was not advanced by step(); LR_svc = next instruction.
                Interpreter::enter_swi(ic, pc + (thumb ? 2u : 4u), thumb);
                ic.R[15] = nds_exception_base() + 0x08u;
                break;  // PC now at the SWI vector (a bank) → exits next iter
            case Interpreter::Result::Undefined:
            case Interpreter::Result::NotImplemented: {
                sync_out(ic);
                static char reason[128];
                std::snprintf(reason, sizeof(reason),
                    "tier3: interpreter %s pc=%08X raw=%08X thumb=%d",
                    r == Interpreter::Result::Undefined ? "undefined"
                                                         : "not-implemented",
                    pc, in.raw, thumb ? 1 : 0);
                nds_halt(reason);
                return;
            }
        }

        // Deliver a pending IRQ to the interpreted CPU (vectors to the BIOS
        // handler bank next iteration).
        if (poll_after && !ic.cpsr.i && nds_irq_pending(g_nds_active)) {
            const uint32_t target = nds_exception_base() + 0x18u;
            nds_note_irq_accept(g_nds_active, ic.R[15]);
            Interpreter::enter_irq(ic, ic.R[15]);
            ic.R[15] = target;
            // IRQ entry performs the same pipeline refill whether the
            // interrupted instruction came from a static bank or copied RAM.
            // The bank path charges this in runtime_irq(); Tier 3 must do it
            // here because it enters the exception directly.
            g_runtime_cycles += (g_nds_active == NDS_ARM9)
                ? arm9_refill_cycles(target)
                : arm7_refill_cycles(target);
        }

        // Cooperative slice boundary — clean here (all state is in `ic`).
        // The retire hook may have reached an exact-index breakpoint during
        // this instruction. Capture the just-retired state before a coincident
        // slice boundary can return through enclosing BIOS/IRQ host frames.
        if (poll_after && g_nds_insn_stop) {
            sync_out(ic);
            nds_preserve_unwind_state();
            break;
        }
        if (poll_after && nds_slice_over()) {
            // Tier 3 is often nested under a recompiled BIOS IRQ/vector call.
            // A normal return would resume that stale caller and overwrite the
            // interpreted PC. Preserve the guest state and unwind to the
            // scheduler, which will redispatch this exact PC next slice.
            sync_out(ic);
            nds_preserve_unwind_state();
            break;
        }
        // The scan above found nothing to service. Arm the deadline so the
        // next iterations can skip it entirely. Only from the polled path:
        // if poll_after was false we did not scan, so we have established
        // nothing and must not republish.
        if (poll_after) runtime_publish_fast_limit();
        if (++guard > 50'000'000) {
            sync_out(ic);
            nds_halt("tier3: slice guard (no exit)");
            return;
        }
    }
    if (g_runtime_deep_trace &&
        ((g_nds_active == NDS_ARM9) || trace_pc(ic.R[15])))
        trace_push(ic, 3, ic.R[15], 0, ic.R[15], 0);
    sync_out(ic);
}

uint32_t tier3_debug_trace_copy(Tier3TraceEvent* out, uint32_t max_entries) {
    if (!out || max_entries == 0) return 0;
    uint32_t count = g_trace_count;
    if (count > max_entries) count = max_entries;
    uint32_t start = (g_trace_w + kTier3TraceSize - count) % kTier3TraceSize;
    for (uint32_t i = 0; i < count; ++i)
        out[i] = g_trace[(start + i) % kTier3TraceSize];
    return count;
}

void tier3_reset() {
    g_stats = {};
    g_trace_w = 0;
    g_trace_count = 0;
    g_trace_seq = 0;
    g_coverage.clear();
    g_coverage_index.clear();
}

void tier3_note_clean_ram_reject() {
    ++g_stats.clean_ram_rejects[g_nds_active == NDS_ARM7 ? 1 : 0];
}

Tier3Stats tier3_stats() {
    return g_stats;
}

uint32_t tier3_coverage_copy(Tier3CoverageEntry* out, uint32_t max_entries) {
    if (!out || max_entries == 0u) return 0u;
    std::vector<Tier3CoverageEntry> sorted = g_coverage;
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        if (a.cpu != b.cpu) return a.cpu < b.cpu;
        if (a.kind != b.kind) return a.kind < b.kind;
        if (a.pc != b.pc) return a.pc < b.pc;
        return a.thumb < b.thumb;
    });
    const uint32_t count = std::min<uint32_t>(
        max_entries, static_cast<uint32_t>(sorted.size()));
    for (uint32_t i = 0; i < count; ++i) out[i] = sorted[i];
    return count;
}
