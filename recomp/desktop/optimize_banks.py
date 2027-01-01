"""Derive the desktop's optimized ARM banks from the generated ones.

Every translated function keeps its original body, renamed *_slow. A second body
runs only while no interrupt, slice end, halt or debugger service can be due
(g_runtime_cycles < g_nds_fast_limit). There, consecutive instructions without
memory access or control flow commit their exact cycle sum at once. Whenever
that is not provable, execution continues in the original body at the same guest
PC, so guest timing and state never depend on which body ran.

Functions split only because discovery listed an inner address as an entry point
are joined again; otherwise each instruction of a loop costs one dispatch.
"""
from pathlib import Path
import hashlib
import re
import sys

MAX_RUN = 12          # The packed cycle sum holds one byte per code class.
MAX_JOIN = 64         # Instructions per joined function.
FUNC = re.compile(r"^/\* 0x([0-9A-F]{8})  mode=(arm|thumb)  end=0x([0-9A-F]{8})[^\n]*\*/\n"
                  r"void (\w+)\(void\) \{\n(.*?)^\}\n", re.S | re.M)
LABEL = re.compile(r"^L_([0-9A-F]{8}):\n", re.M)
CALL = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
PURE = {"cpsr_c", "cpsr_n", "cpsr_z", "cpsr_v", "arm_set_nz", "arm_set_nzc_logic", "arm_set_nzcv_add",
        "arm_set_nzcv_adc", "arm_set_nzcv_sub", "arm_set_nzcv_sbc", "arm_cond_passes_i", "arm_shift_lsl",
        "arm_shift_lsr", "arm_shift_asr", "arm_shift_ror", "runtime_clz", "if", "uint32_t", "int32_t",
        "uint64_t", "int64_t", "int8_t", "int16_t", "uint8_t", "uint16_t"}
# Bodies that never read R15 themselves; the text always publishes it for them.
QUIET = PURE | {"runtime_link_call", "runtime_link_branch", "runtime_link_fallthrough", "runtime_call_push_return",
                "runtime_call_should_return", "runtime_call_cancel_return", "runtime_dispatch_with_exchange",
                "runtime_unwinding", "arm9_refill_cycles", "arm7_refill_cycles", "runtime_dispatch",
                "runtime_mul_cycles", "runtime_tick_slow"}


class Frame:
    """One guest instruction exactly as the translator wrote it."""

    def __init__(self, pc, text, thumb, cpu):
        self.pc, self.text, self.cpu = pc, text, cpu
        self.next = pc + (2 if thumb else 4)
        h, n = f"{pc:08X}", f"{self.next:08X}"
        self.h, self.n = h, n
        prologue = (f"    g_cpu.R[15] = 0x{h}u;\n    if (runtime_should_yield()) return;\n"
                    f"    ++g_insn_count[g_nds_active];\n    if (g_insn_hook_armed) runtime_insn_slow();\n"
                    f"    uint32_t _cyc_{h} = 1u;\n"
                    f"    uint32_t _code_{h} = nds_code_numc(0x{h}u, NDS_ARM9_CODE_K(0x{h}u, {int(thumb)}));\n"
                    f"    uint32_t _data_{h} = 0u;\n    uint32_t _int_{h} = 0u;\n")
        head, mark, body = text.partition(prologue)
        end = re.compile(rf"    g_cpu\.R\[15\] = 0x{n}u;\n    runtime_tick\(g_nds_active == NDS_ARM9 \? "
                         rf"arm9_cycle_combine\(_code_{h}, _data_{h}, _int_{h}, ([01])u\) : "
                         rf"arm7_cycle_combine\(_cyc_{h}, _data_{h}, ([01])u, \(_int_{h} != 0u\)\)\);\n"
                         r"    if \(runtime_unwinding\(\)\) return;\n")
        ends = list(end.finditer(body))
        if not mark or len(ends) != 1:
            raise ValueError(h)
        self.head = "".join(l for l in head.splitlines(True) if not l.lstrip().startswith("/*"))
        self.body, self.tail = body[:ends[0].start()], body[ends[0].end():]
        self.has_data, self.is_load = ends[0][1], ends[0][2]
        self.dead_end = re.search(r"^    return;$", self.body, re.M) is not None
        self.thumb = thumb
        self.pure = None
        self.classify()

    def classify(self):
        h, b = self.h, self.body
        if self.head.strip() or self.has_data != "0" or self.tail.strip() or "R[15]" in b:
            return
        if self.cpu == 0:
            b = re.sub(rf"^ +_cyc_{h} \+= runtime_mul_cycles\([^\n]*\);\n", "", b, flags=re.M)
        if re.search(r"\b(return|goto|extern|static)\b", b) or any(c not in PURE for c in CALL.findall(b)):
            return
        conditional = "arm_cond_passes_i(" in b
        cyc = [int(x) for x in re.findall(rf"\b_cyc_{h} = (\d+)u;", b)]
        ints = [int(x) for x in re.findall(rf"\b_int_{h} = (\d+)u;", b)]
        b = re.sub(rf"^ +_(?:cyc|int)_{h} = \d+u;\n", "", b, flags=re.M)
        if re.search(rf"_(cyc|int|data|code)_{h}", b) or len(cyc) != 1 or len(ints) != 1:
            return
        if conditional and (ints[0] or (self.cpu and cyc[0] != 1)):
            return
        if self.cpu:
            region = self.pc >> 24
            if region == 3:
                cost = cyc[0]
            elif region == 2:
                cost = cyc[0] + ((7 if self.thumb else 8) if ints[0] else (0 if self.thumb else 1))
            else:
                return
        else:
            cost = ints[0]
        self.pure, self.cost = flags(b), cost


def write(path, text):
    """Leave unchanged files alone: each bank takes about a minute to compile."""
    data = text if isinstance(text, bytes) else text.encode("utf8")
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def flags(text):
    return re.sub(r"\barm_set_(nz|nzc_logic|nzcv_add|nzcv_adc|nzcv_sub|nzcv_sbc)\(", r"nds_set_\1(", text)


def memory(text, h, cpu):
    """Fuse each timed access: one address decode, one call, the same order."""
    timed = rf"\{{ uint32_t _m = runtime_mem_cycles\(%s, (\d)u, ([01])u\); _cyc_{h} \+= _m; _data_{h} \+= _m; \}}\n"
    ea = f"_ea_{h}"
    def cost(call):
        return f"{{ const uint32_t _m = {call}; _cyc_{h} += _m; _data_{h} += _m; }}"
    # LDM/STM: contiguous ascending words.
    a = f"_a_{h}"
    word = rf"^ +" + timed % rf"{a} & ~3u" + rf" +g_cpu\.R\[(\d+)\] = bus_read_u32\({a} & ~3u\);\n +{a} \+= 4u;\n"
    def loads(m):
        parts = re.findall(word, m[0], re.M)
        if [p[1] for p in parts] != ["0"] + ["1"] * (len(parts) - 1) or any(p[2] == "15" for p in parts):
            return m[0]
        pad = re.match(" +", m[0])[0]
        out = f"{pad}uint32_t _t_{h}[{len(parts)}];\n{pad}" + cost(f"nds{cpu}_fldm({a}, {len(parts)}u, _t_{h}, 0x{h}u)") + "\n"
        out += "".join(f"{pad}g_cpu.R[{p[2]}] = _t_{h}[{i}];\n" for i, p in enumerate(parts))
        return out + f"{pad}{a} += {4 * len(parts)}u;\n"
    text = re.sub(rf"(?:{word})+", loads, text, flags=re.M)
    word = (rf"^ +" + timed % rf"{a} & ~3u" + r" +runtime_trace_event\(RUNTIME_TRACE_MEM_WRITE, [^\n]*\);\n"
            rf" +bus_write_u32\({a} & ~3u, ([^\n;]*)\);\n +{a} \+= 4u;\n")
    def stores(m):
        parts = re.findall(word, m[0], re.M)
        if [p[1] for p in parts] != ["0"] + ["1"] * (len(parts) - 1):
            return m[0]
        pad = re.match(" +", m[0])[0]
        values = ", ".join(p[2] for p in parts)
        return (f"{pad}const uint32_t _t_{h}[{len(parts)}] = {{ {values} }};\n{pad}"
                + cost(f"nds{cpu}_fstm({a}, {len(parts)}u, _t_{h}, 0x{h}u)") + f"\n{pad}{a} += {4 * len(parts)}u;\n")
    text = re.sub(rf"(?:{word})+", stores, text, flags=re.M)
    # Single stores.
    for width, mask in ((4, " & ~3u"), (2, " & ~1u"), (1, "")):
        bits = width * 8
        text = re.sub(rf"^( +){timed % ea} +runtime_trace_event\(RUNTIME_TRACE_MEM_WRITE, [^\n]*\);\n"
                      rf" +bus_write_u{bits}\({ea}{re.escape(mask)}, (.*)\);\n",
                      lambda m: m[1] + cost(f"nds{cpu}_fw{bits}({ea}, {m[4]}, 0x{h}u)") + "\n"
                      if (m[2], m[3]) == (str(width), "0") else m[0], text, flags=re.M)
    # Single loads: the read must follow its timing with only the result declaration between.
    def load(m):
        width, seq, middle, rest = m[2], m[3], m[4], m[5]
        if seq != "0":
            return m[0]
        signed = (f"    if ({ea} & 1u) _v_{h} = (uint32_t)(int32_t)(int8_t)bus_read_u8({ea});",
                  f"    else _v_{h} = (uint32_t)(int32_t)(int16_t)bus_read_u16({ea});")
        lines = rest.split("\n")
        pad = m[1]
        if width == "2" and pad + signed[0].strip() == lines[0] and pad + signed[1].strip() == lines[1]:
            kind, body = "fr16s", "\n".join([f"{pad}_v_{h} = (uint32_t)_q_{h};"] + lines[2:])
        else:
            read = {"4": f"bus_read_u32({ea} & ~3u)", "2": f"bus_read_u16({ea} & ~1u)", "1": f"bus_read_u8({ea})"}[width]
            if lines[0].count(read) != 1:
                return m[0]
            kind = "fr" + str(int(width) * 8)
            cast = {"4": "uint32_t", "2": "uint16_t", "1": "uint8_t"}[width]
            body = "\n".join([lines[0].replace(read, f"({cast})_q_{h}")] + lines[1:])
        return (f"{pad}const uint64_t _q_{h} = nds{cpu}_{kind}({ea}, 0x{h}u);\n"
                f"{pad}_cyc_{h} += (uint32_t)(_q_{h} >> 32); _data_{h} += (uint32_t)(_q_{h} >> 32);\n{middle}{body}")
    text = re.sub(rf"^( +){timed % ea}( +uint32_t _v_{h};\n)(.*)\Z", load, text, count=1, flags=re.M | re.S)
    return text


def fast_frame(f, inside, func, last):
    """A frame entered with nothing due: same work, no polls until its own tick."""
    h = f.h
    b = memory(f.body, h, 9 if f.cpu == 0 else 7)
    b = re.sub(r"^ +runtime_(?:trace_event|live_transfer)\([^\n]*\);\n", "", b, flags=re.M)
    refill = (r"runtime_tick\(g_nds_active == NDS_ARM9 \? arm9_refill_cycles\(([^\n]*)\) : arm7_refill_cycles\(\1\)\);\n"
              r" +if \(runtime_unwinding\(\)\) return;\n")
    # Transfers whose target lies inside this function.
    def jump(m):
        pad, pc, arg = m[1], m[2], m[3]
        target = int(pc, 16)
        if target not in inside or int(arg, 16) & ~1 != target or (int(arg, 16) & 1) != f.thumb:
            return m[0]
        names = re.findall(r"goto L_([0-9A-F]{8});|\{0, 0u, 0x([0-9A-F]{8})u, 0\}|_[a-z]+_([0-9A-F]{8})\(\);", m[4])
        if len(names) != 1 or int("".join(names[0]), 16) & ~1 != target:
            return m[0]
        return f"{pad}NDS_JUMP(NDS_REFILL(0x{int(arg, 16):08X}u), 0x{target:08X}u, H_{target:08X});\n"
    b = re.sub(rf"^( +)g_cpu\.R\[15\] = 0x([0-9A-F]{{8}})u;\n +{refill.replace('([^' + chr(92) + 'n]*)', '0x([0-9A-F]{8})u').replace(chr(92) + '1', '0x' + chr(92) + '3u')}"
               r"((?: +if \(runtime_slice_yield\(\)\) \{[^\n]*\}\n)? +goto L_[0-9A-F]{8};\n"
               r"| +\{ static NdsLinkSlot \w+_b = [^\n]*\n +runtime_link_branch\([^\n]*\); \}\n +return;\n"
               r"| +\w+_[a-z]+_[0-9A-F]{8}\(\);\n +return;\n)", jump, b, flags=re.M)
    if "goto L_" in b:
        raise ValueError("untranslated goto " + h)
    b = re.sub(refill, lambda m: f"NDS_TICK_HERE(NDS_REFILL({m[1]}));\n", b)
    b = flags(b)
    out = f"H_{h}:\n"
    if f.head.strip():
        out += f"    g_cpu.R[15] = 0x{h}u;\n" + f.head
    elif any(c not in QUIET and not c.startswith(("nds", "NDS_", func.rsplit("_", 2)[0])) for c in CALL.findall(b)):
        out += f"    g_cpu.R[15] = 0x{h}u;\n"
    out += f"    ++g_insn_count[g_nds_active];\n    uint32_t _cyc_{h} = 1u;\n"
    out += f"    uint32_t _code_{h} = nds_code_fast(0x{h}u, NDS_ARM9_CODE_K(0x{h}u, {int(f.thumb)}));\n"
    out += f"    uint32_t _data_{h} = 0u;\n    uint32_t _int_{h} = 0u;\n" + b
    combine = (f"arm9_cycle_combine(_code_{h}, _data_{h}, _int_{h}, {f.has_data}u)" if f.cpu == 0 else
               f"nds7_combine(0x{h}u, {int(f.thumb)}, _cyc_{h}, _data_{h}, {f.is_load}u, (_int_{h} != 0u))")
    if last:
        return out + f"    g_cpu.R[15] = 0x{f.n}u;\n    NDS_TICK_HERE({combine});\n" + f.tail
    return out + f"    NDS_TICK_NEXT({combine}, 0x{f.n}u);\n"


def run_frame(run, cpu):
    n, h = len(run), run[0].h
    extra = sum(f.cost for f in run)
    if cpu:
        cost = f"{extra}u"
    else:
        keys = "+".join(f"NDS_ARM9_CODE_K(0x{f.h}u, {int(f.thumb)})" for f in run)
        itcm = sum(not (f.thumb and f.pc & 2) for f in run)
        cost = f"nds_run_cost(0x{h}u, {keys}, {itcm}u)" + (f" + {extra}u" if extra else "")
    return (f"H_{h}:\n    NDS_RUN({cost}, {n}u, 0x{h}u);\n"
            + "".join(f.pure for f in run))


def frames(text, thumb, cpu):
    marks = list(LABEL.finditer(text))
    out = []
    for i, m in enumerate(marks):
        stop = marks[i + 1].start() if i + 1 < len(marks) else len(text)
        out.append(Frame(int(m[1], 16), text[m.end():stop], thumb, cpu))
    if any(a.next != b.pc for a, b in zip(out, out[1:])):
        raise ValueError("gap")
    return out


def build(name, parts, cpu):
    """parts: [(frames)] of adjacent functions, first one names the result."""
    all_frames = [f for p in parts for f in p]
    inside = {f.pc for f in all_frames}
    slow = name + "_slow"
    tail = all_frames[-1].tail
    # Slow body: the originals, returning to the fast one at each of its heads.
    heads = {p[0].pc for p in parts}
    for f in all_frames:
        for x in re.findall(r"goto L_([0-9A-F]{8})|\{0, 0u, 0x([0-9A-F]{8})u, 0\}|_[a-z]+_([0-9A-F]{8})\(\);", f.body):
            pc = int("".join(x), 16) & ~1
            if pc in inside:
                heads.add(pc)
        if f.pure is None:
            heads.update((f.pc, f.next))
    units, run = [], []
    for f in all_frames:
        if f.pure is not None and run and f.pc not in heads and len(run) < MAX_RUN:
            run.append(f)
        elif f.pure is not None:
            if run:
                units.append(run)
            run = [f]
        else:
            if run:
                units.append(run)
            units.append(f)
            run = []
    if run:
        units.append(run)
    starts = {u.pc if isinstance(u, Frame) else u[0].pc for u in units}
    enter = f"    if (g_cpu.R[15] != 0x{all_frames[0].h}u) {{\n        switch (g_cpu.R[15]) {{\n"
    out = f"NDS_SLOW_BODY static void {slow}(void) {{\n" + enter
    out += "".join(f"            case 0x{f.h}u: goto L_{f.h};\n" for f in all_frames[1:])
    out += "            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;\n        }\n    }\n"
    back = f"NDS_MUSTTAIL return {name}();"
    for f in all_frames:
        body = f.text if f is all_frames[-1] else f.text[:len(f.text) - len(f.tail)] if f.tail else f.text
        body = re.sub(r"goto L_[0-9A-F]{8};", f"{{ {back} }}", body)
        out += f"L_{f.h}:\n{body}"
        if f.next in starts and f is not all_frames[-1]:
            out += f"    {back}\n"
    out += "}\n"
    fast = f"void {name}(void) {{\n    uint32_t _tick, _npc;\n"
    fast += f"    if (g_runtime_cycles >= g_nds_fast_limit) NDS_MUSTTAIL return {slow}();\n" + enter
    fast += "".join(f"            case 0x{pc:08X}u: goto H_{pc:08X};\n" for pc in sorted(starts) if pc != all_frames[0].pc)
    fast += f"            default: NDS_MUSTTAIL return {slow}();\n        }}\n    }}\n"
    for u in units:
        if isinstance(u, Frame):
            fast += fast_frame(u, starts, name, u is all_frames[-1])
        else:
            fast += run_frame(u, cpu)
            if u[-1] is all_frames[-1]:
                fast += u[-1].tail or tail
    fast += (f"T_SLOW: __attribute__((cold, unused));\n    g_cpu.R[15] = _npc;\n    runtime_tick_slow(_tick);\n"
             f"    if (runtime_unwinding()) return;\n    g_cpu.R[15] = _npc;\n    NDS_MUSTTAIL return {slow}();\n"
             f"R_SLOW: __attribute__((cold, unused));\n    g_cpu.R[15] = _npc;\n    NDS_MUSTTAIL return {slow}();\n}}\n")
    return f"void {name}(void);\n" + out + "\n" + fast


VALID = re.compile(r"static const NdsStaticValidation (\w+) = \{0x([0-9A-F]{8})u, (\d+)u, (\w+), 0, 0u\};\n")
ROW = re.compile(r"^    \{0x([0-9A-F]{8})u, ([01])u, (\w+), (?:&(\w+)|0)\},\n", re.M)


def super_draw_hooks(file, source):
    if file.name != "sonic_arm9_main_07.c":
        return source
    for anchor, hook in (("_b_02024E70 = g_cpu.R[13]", "rush_super_begin_draw_qa"),
                         ("_base_02024FE8 = g_cpu.R[4]", "rush_super_finish_draw_qa")):
        assert source.count(anchor) == 1, "Super body native draw anchor changed"
        start = source.rfind("\n", 0, source.index(anchor)) + 1
        source = source[:start] + "  { extern void " + hook + "(unsigned*); " + hook + "(g_cpu.R); }\n" + source[start:]
    return source


# USA Rev0 native contact boundaries. Inject only after the translator's
# yield/debug prologue and before guest instruction execution. This makes the
# instruction non-pure so the optimizer cannot coalesce it into an NDS_RUN;
# both fast and slow paths retain precisely one conditional call.
SUPER_POWER_SITES = {
    "sonic_arm9_main_20.c": ("0206D960", "bl 0x0206daf4"),
    "sonic_arm9_overlay_hot_00.c": ("022FB3FC", "cmps r2,#0x0"),
}
# Private source-only boss trace: exact an encounter's native map-ring lifecycle.
# All hits/destructor remain Tier3 for this USA revision. Fail if future banks
# cover any of those PCs so no observation silently disappears or runs twice.
SUPER_BOSS_RING_SITES = {'0235B140': 'strb r3,[r0]', '0235BF20': 'strbne r0,[r1]', '0235BFCC': 'bl 0x02343228', '0235BFD0': 'ldr r2,[r10,#0x8]'}
SUPER_BOSS_TIER_SITES = {0x0235C168,0x022C6BC0,0x022C6BE8,0x022C6BF0,0x022C6CFC,0x022CD880,0x022CD8B8,0x022CD8C0,0x022CDAD4,0x022CDBB0,0x022CDBE8,0x022CDBF0,0x022CDD58,0x022D8DB0,0x022D8E24,0x022D8E2C,0x022D8F58,0x022DED44,0x022DED90,0x022DED98,0x022DEDD8,0x022E0C94,0x022E0CB8,0x022E0CC4,0x022E0D98,0x022E0E7C,0x022E0EA0,0x022E0EAC,0x022E0F94,0x022EB5FC,0x022EB7D4,0x022EB7DC,0x022EB7E8,0x022F50B0,0x022F50EC,0x022F50F4,0x022F51A0,0x022F51B0}
def super_boss_ring_hooks(file, source):
    if file.name != "sonic_arm9_overlay_coverage_07.c":
        return source
    for h, dis in SUPER_BOSS_RING_SITES.items():
        marks = list(re.finditer(r"^L_"+h+r":\n(.*?)(?=^L_|^\}\n)", source, re.S|re.M))
        if len(marks) != 1:
            raise ValueError("USA Super boss ring trace label changed: "+h)
        m=marks[0]; body=m[1]
        if f"/* {h}  {h.lower()} A {dis} */" not in body:
            raise ValueError("USA Super boss ring trace instruction changed: "+h)
        marker=f"    uint32_t _int_{h} = 0u;\n"
        if body.count(marker) != 1:
            raise ValueError("USA Super boss ring trace prologue changed: "+h)
        before,after=body.split(marker)
        if "if (runtime_should_yield()) return;" not in before or "runtime_insn_slow();" not in before:
            raise ValueError("USA Super boss ring trace before yield: "+h)
        hook=(f"    {{ extern unsigned rush_super_boss_trace_mode; extern void rush_super_boss_ring_trace(unsigned,const unsigned*); "
              f"if (rush_super_boss_trace_mode) rush_super_boss_ring_trace(0x{h}u, g_cpu.R); }}\n")
        body=before+marker+hook+after
        source=source[:m.start(1)]+body+source[m.end(1):]
    return source

def super_power_hooks(file, source):
    if file.name not in SUPER_POWER_SITES:
        return source
    h, dis = SUPER_POWER_SITES[file.name]
    marks = list(re.finditer(r"^L_"+h+r":\n(.*?)(?=^L_|^\}\n)", source, re.S|re.M))
    if len(marks) != 1:
        raise ValueError("USA Super power native label changed: "+h)
    m=marks[0]
    body=m[1]
    expected=f"/* {h}  {h.lower()} A {dis} */"
    if expected not in body:
        raise ValueError("USA Super power native instruction changed: "+h)
    marker=f"    uint32_t _int_{h} = 0u;\n"
    call=(f"    {{ extern unsigned rush_super_power_hook_mode; extern void rush_super_power_contact_qa(unsigned,unsigned*); "
          f"if (rush_super_power_hook_mode) rush_super_power_contact_qa(0x{h}u, g_cpu.R); }}\n")
    if body.count(marker)!=1:
        raise ValueError("USA Super power native prologue changed: "+h)
    before,after=body.split(marker)
    if "if (runtime_should_yield()) return;" not in before or "runtime_insn_slow();" not in before:
        raise ValueError("USA Super power hook before yield: "+h)
    body=before+marker+call+after
    return source[:m.start(1)]+body+source[m.end(1):]


def optimize_bank(files, dispatch, out, hooked, log):
    text = dispatch.read_text(encoding="utf8")
    cpu = int("_arm7_" in dispatch.name)
    valid = {m[1]: (int(m[2], 16), int(m[3]), m[4]) for m in VALID.finditer(text)}
    owner = {}
    for m in ROW.finditer(text):
        owner.setdefault(m[3], set()).add(m[4])
    rename, joined, results = {}, {}, {}
    stats = dict(functions=0, joined=0, verbatim=0)
    for file in files:
        source = super_boss_ring_hooks(file,super_power_hooks(file,super_draw_hooks(file,file.read_text(encoding="utf8"))))
        found, groups = list(FUNC.finditer(source)), []
        for m in found:
            start, thumb, end, name, body = int(m[1], 16), m[2] == "thumb", int(m[3], 16), m[4], m[5]
            stats["functions"] += 1
            v = owner.get(name, set())
            try:
                if "runtime_inline_leaf_admit" in body or "runtime_hle_profile" in body or len(v) > 1:
                    raise ValueError("special")
                fr = frames(body, thumb, cpu)
                if not fr or fr[0].pc != start or fr[-1].next != end:
                    raise ValueError("range")
            except ValueError:
                stats["verbatim"] += 1
                groups.append(dict(m=[m], ok=False))
                continue
            row = next(iter(v)) if v else None
            span = valid.get(row) if row else None
            here = dict(m=[m], ok=True, frames=[fr], thumb=thumb, name=name, end=end, rows=[row], span=span,
                        fixed=any(pc in hooked and "extern" not in f.text for f in fr for pc in (f.pc,)))
            prev = groups[-1] if groups else None
            if (prev and prev["ok"] and prev["end"] == start and prev["thumb"] == thumb and not prev["fixed"]
                    and not here["fixed"] and sum(map(len, prev["frames"])) + len(fr) <= MAX_JOIN
                    and bool(row) == bool(prev["rows"][0]) and v
                    and (not row or (span and prev["span"] and span[0] == prev["span"][0] + prev["span"][1]))
                    and not (prev["frames"][-1][-1].dead_end and prev["rows"][0])):
                prev["m"].append(m); prev["frames"].append(fr); prev["end"] = end; prev["rows"].append(row)
                if row:
                    prev["span"] = (prev["span"][0], prev["span"][1] + span[1], None)
            else:
                groups.append(here)
        results[file] = (source, groups)
        for g in groups:
            if g["ok"] and len(g["m"]) > 1:
                stats["joined"] += len(g["m"]) - 1
                for m in g["m"][1:]:
                    rename[m[4]] = g["name"]
                if g["rows"][0]:
                    joined[g["name"]] = (g["rows"], g["span"])
    swap = (lambda s: re.sub(r"\b\w+_[a-z]+_[0-9A-F]{8}\b(?=\(\);|\))", lambda m: rename.get(m[0], m[0]), s))
    for file, (source, groups) in results.items():
        pieces, at = [], 0
        for g in groups:
            pieces.append(source[at:g["m"][0].start()])
            for a, b in zip(g["m"], g["m"][1:]):
                if source[a.end():b.start()].strip():
                    raise ValueError("text between functions")
            at = g["m"][-1].end()
            if not g["ok"]:
                pieces.append(swap(source[g["m"][0].start():at]))
                continue
            pieces.append(swap(build(g["name"], g["frames"], cpu)))
        pieces.append(source[at:])
        code = "".join(pieces).replace('#include "runtime_arm.h"\n', '#include "runtime_arm.h"\n#include "bank_fast.h"\n', 1)
        write(out / file.name, code)
    # One proof per joined body: the exact concatenation of its parts.
    data = {m[1]: m[2] for m in re.finditer(r"static const uint8_t (\w+)\[(?:\d+u?)?\] = \{(.*?)\};", text, re.S)}
    added, remap = "", {}
    for name, (rows, span) in joined.items():
        base = rows[0] + "_joined"
        body = ",".join(data[valid[r][2]].strip().rstrip(",") for r in rows)
        if body.count("0x") != span[1]:
            raise ValueError("validation size " + base)
        added += (f"static const uint8_t {base}_bytes[] = {{{body}}};\n"
                  f"static const NdsStaticValidation {base} = {{0x{span[0]:08X}u, {span[1]}u, {base}_bytes, 0, 0u}};\n\n")
        for r in rows:
            remap[r] = base
    def row(m):
        name = rename.get(m[3], m[3])
        return f"    {{0x{m[1]}u, {m[2]}u, {name}, {'&' + remap.get(m[4], m[4]) if m[4] else '0'}}},\n"
    text = ROW.sub(row, text)
    text = text.replace("const NdsDispatchEntry g_dispatch_", added + "const NdsDispatchEntry g_dispatch_", 1)
    write(out / dispatch.name, text)
    log(dispatch.name.replace("_dispatch.c", ""), stats)


def optimize(source, out, log=print):
    source, out = Path(source), Path(out)
    out.mkdir(parents=True, exist_ok=True)
    # The banks include this header; keep one copy beside them.
    header = Path(__file__).absolute().parent.parent / "runner-overrides/src/bank_fast.h"
    write(out / header.name, header.read_bytes())
    state = hashlib.sha256(Path(__file__).read_bytes())
    for file in sorted(p for p in source.iterdir() if p.is_file()):
        state.update(file.name.encode() + b"\0" + file.read_bytes())
    stamp = out / "optimized.sha256"
    if stamp.exists() and stamp.read_text() == state.hexdigest():
        return
    stamp.unlink(missing_ok=True)
    keep = {p.name for p in source.iterdir()} | {header.name}
    for old in out.iterdir():
        if old.name not in keep:
            old.unlink()
    hooked = {0x02024e70,0x02024fe8,0x0206d960,0x022fb3fc} | {int(h,16) for h in SUPER_BOSS_RING_SITES}
    for file in source.glob("sonic_*.c"):
        text = file.read_text(encoding="utf8")
        if file.name.startswith("sonic_arm9"):
            for h in re.findall(r"^L_([0-9A-F]{8}):", text, re.M):
                if int(h,16) in SUPER_BOSS_TIER_SITES:
                    raise ValueError("Super boss Tier3 trace PC now in generated banks: "+h)
                if h in SUPER_BOSS_RING_SITES and file.name!="sonic_arm9_overlay_coverage_07.c":
                    raise ValueError("Super boss ring trace PC duplicated: "+h)
        if "extern " not in text:
            continue
        for m in re.finditer(r"^L_([0-9A-F]{8}):\n(.*?)(?=^L_|^\}\n)", text, re.S | re.M):
            if "extern " in m[2]:
                hooked.add(int(m[1], 16))
    used = set()
    for dispatch in sorted(source.glob("*_dispatch.c")):
        stem = dispatch.name.replace("_dispatch.c", "")
        files = sorted(p for p in source.glob(stem + "_*.c") if re.fullmatch(re.escape(stem) + r"_\d+\.c", p.name))
        optimize_bank(files, dispatch, out, hooked, log)
        used.update([dispatch, *files])
    for file in source.iterdir():
        if file.is_file() and file not in used:
            write(out / file.name, file.read_bytes())
    stamp.write_text(state.hexdigest())


if __name__ == "__main__":
    optimize(sys.argv[1], sys.argv[2])
