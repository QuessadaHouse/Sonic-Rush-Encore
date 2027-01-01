// Fast half of the desktop's optimized ARM banks (see optimize_banks.py).
//
// Everything here runs only while g_runtime_cycles < g_nds_fast_limit. The
// runner publishes that limit solely when no service is due AND the inputs
// folded below hold: the ARM9 fetch class is current, the per-instruction
// hook and both trace switches are off, CP15 regions are page granular, and
// ITCM ends at or below main RAM (runtime_arm.cpp publish_fast_limit).
#pragma once

#define NDS_LIKELY(x) __builtin_expect(!!(x), 1)
#define NDS_SLOW_BODY __attribute__((cold, noinline))
#define NDS_MUSTTAIL __attribute__((musttail))

// Timed data accesses. The result holds the region cost in the upper half.
// `pc` reaches R15 only on the I/O path, the only one able to observe it.
#define NDS_FAST_BUS(cpu) \
    uint64_t nds##cpu##_fr32(uint32_t ea, uint32_t pc); \
    uint64_t nds##cpu##_fr16(uint32_t ea, uint32_t pc); \
    uint64_t nds##cpu##_fr16s(uint32_t ea, uint32_t pc); \
    uint64_t nds##cpu##_fr8(uint32_t ea, uint32_t pc); \
    uint32_t nds##cpu##_fw32(uint32_t ea, uint32_t value, uint32_t pc); \
    uint32_t nds##cpu##_fw16(uint32_t ea, uint32_t value, uint32_t pc); \
    uint32_t nds##cpu##_fw8(uint32_t ea, uint32_t value, uint32_t pc); \
    uint32_t nds##cpu##_fldm(uint32_t ea, uint32_t count, uint32_t* out, uint32_t pc); \
    uint32_t nds##cpu##_fstm(uint32_t ea, uint32_t count, const uint32_t* in, uint32_t pc);
#ifdef __cplusplus
extern "C" {
#endif
// Page whose fetch class is latched and published; ~0 after any CP15 change.
extern uint32_t g_arm9_latch_page;
// Every change of g_cp15_timing_generation calls this.
void arm9_code_timing_changed(void);
NDS_FAST_BUS(9)
NDS_FAST_BUS(7)
#ifdef __cplusplus
}
#endif

#ifdef NDS_STATIC_CPU
NDS_MACHINERY_INLINE uint32_t nds_code_fast(uint32_t pc, uint32_t k) {
    if (g_nds_active != NDS_ARM9 || k == 0u) return 0u;
    if (pc < 0x02000000u && pc < g_arm9_itcm_code_limit) return 1u;
    return (k >> g_arm9_code_class_shift) & 0xFFu;
}
NDS_MACHINERY_INLINE uint32_t nds_run_cost(uint32_t pc, uint32_t keys, uint32_t itcm) {
    if (pc < 0x02000000u && pc < g_arm9_itcm_code_limit) return itcm;
    return (keys >> g_arm9_code_class_shift) & 0xFFu;
}
NDS_MACHINERY_INLINE uint32_t nds_refill(uint32_t target) {
    const uint32_t thumb = target & 1u, pc = target & ~1u;
    if (g_nds_active != NDS_ARM9) {
        if (__builtin_constant_p(target) && (pc >> 24) == 3u) return 2u;
        if (__builtin_constant_p(target) && (pc >> 24) == 2u) return thumb ? 9u : 11u;
        return arm7_refill_cycles(target);
    }
    if (__builtin_constant_p(target) && pc >= 0x02000000u &&
        NDS_LIKELY(g_arm9_latch_page == (pc & ~0xFFFu))) {
        const uint32_t words = (thumb && !(pc & 2u)) ? 1u : 2u;
        const uint32_t second = pc + (thumb ? 2u : 4u);
        const uint32_t cached = 3u + (words == 2u ? ((second & 0x1Fu) ? 1u : 3u) : 0u);
        const uint32_t k = words | cached << 8 | (18u * words) << 16 | (8u * words) << 24;
        return (k >> g_arm9_code_class_shift) & 0xFFu;
    }
    return arm9_refill_cycles(target);
}
#define NDS_REFILL(target) nds_refill(target)

// arm7_cycle_combine with the code region known at compile time.
NDS_MACHINERY_INLINE uint32_t nds7_combine(uint32_t pc, uint32_t thumb, uint32_t flat, uint32_t numD,
                                           uint32_t is_load, uint32_t internal) {
    const uint32_t region = pc >> 24;
    if (region != 2u && region != 3u) {
        g_last_code_pc[1] = pc;
        return arm7_cycle_combine(flat, numD, is_load, internal);
    }
    const uint32_t main = region == 2u;
    const uint32_t code_n = main ? (thumb ? 8u : 9u) : 1u, code_s = main ? (thumb ? 1u : 2u) : 1u;
    if (numD == 0u) {
        if (flat == 0u) return 0u;
        return flat + (internal ? code_n : code_s) - 1u;
    }
    const uint32_t data_main = (g_last_data_addr[1] >> 24) == 2u;
    if (data_main == main) return code_n + numD + (main ? 0u : is_load);
    const uint32_t c = code_n + (main ? 0u : is_load), d = numD + (main ? is_load : 0u);
    const uint32_t larger = c > d ? c : d, overlap = c + d > 3u ? c + d - 3u : 0u;
    return overlap > larger ? overlap : larger;
}

NDS_MACHINERY_INLINE void nds_flags(uint32_t keep, uint32_t r, uint32_t cv) {
    g_cpu.cpsr = (g_cpu.cpsr & keep) | (r & CPSR_N_BIT) | (r == 0u ? CPSR_Z_BIT : 0u) | cv;
}
NDS_MACHINERY_INLINE void nds_set_nz(uint32_t r) {
    nds_flags(~(CPSR_N_BIT | CPSR_Z_BIT), r, 0u);
}
NDS_MACHINERY_INLINE void nds_set_nzc_logic(uint32_t r, uint32_t carry) {
    nds_flags(~(CPSR_N_BIT | CPSR_Z_BIT | CPSR_C_BIT), r, carry ? CPSR_C_BIT : 0u);
}
#define NDS_NZCV ~(CPSR_N_BIT | CPSR_Z_BIT | CPSR_C_BIT | CPSR_V_BIT)
NDS_MACHINERY_INLINE uint32_t nds_cv(uint32_t carry, uint32_t v) {
    return (carry ? CPSR_C_BIT : 0u) | ((v >> 31) * CPSR_V_BIT);
}
NDS_MACHINERY_INLINE void nds_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r) {
    nds_flags(NDS_NZCV, r, nds_cv(r < a, ~(a ^ b) & (a ^ r)));
}
NDS_MACHINERY_INLINE void nds_set_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    nds_flags(NDS_NZCV, r, nds_cv(((uint64_t)a + b + c) >> 32 != 0u, ~(a ^ b) & (a ^ r)));
}
NDS_MACHINERY_INLINE void nds_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) {
    nds_flags(NDS_NZCV, r, nds_cv(a >= b, (a ^ b) & (a ^ r)));
}
NDS_MACHINERY_INLINE void nds_set_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    nds_flags(NDS_NZCV, r, nds_cv(((uint64_t)a + (~b & 0xFFFFFFFFu) + c) >> 32 != 0u, (a ^ b) & (a ^ r)));
}

// Commit n instructions at once, or let the original body execute them.
#define NDS_RUN(cost, n, pc) do { \
    const unsigned long long _to = g_runtime_cycles + (cost); \
    if (!NDS_LIKELY(_to < g_nds_fast_limit)) { _npc = (pc); goto R_SLOW; } \
    g_runtime_cycles = _to; g_insn_count[g_nds_active] += (n); } while (0)
#define NDS_JUMP(cost, pc, label) do { \
    _tick = (cost); const unsigned long long _to = g_runtime_cycles + _tick; \
    if (NDS_LIKELY(_to < g_nds_fast_limit)) { g_runtime_cycles = _to; goto label; } \
    _npc = (pc); goto T_SLOW; } while (0)
#define NDS_TICK_NEXT(cost, pc) do { \
    _tick = (cost); const unsigned long long _to = g_runtime_cycles + _tick; \
    if (!NDS_LIKELY(_to < g_nds_fast_limit)) { _npc = (pc); goto T_SLOW; } \
    g_runtime_cycles = _to; } while (0)
#define NDS_TICK_HERE(cost) do { \
    const uint32_t _c = (cost); const unsigned long long _to = g_runtime_cycles + _c; \
    if (NDS_LIKELY(_to < g_nds_fast_limit)) g_runtime_cycles = _to; \
    else { runtime_tick_slow(_c); if (runtime_unwinding()) return; } } while (0)
#endif
