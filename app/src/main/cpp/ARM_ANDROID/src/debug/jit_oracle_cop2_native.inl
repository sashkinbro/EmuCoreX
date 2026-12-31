// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suites cop2-native-ops, cop2-native-q, cop2-native-flags and cop2-native-flow (the same across branches and loops): random EE blocks of COP2 macro instructions, compiled by
// the native COP2 compiler with its VU0 wait and by the microVU path, must leave the same machine state bit for bit. Operands include
// infinities, both kinds of NaN, denormals and signed zeros. Every combination of clamping on/off, both rounding modes and
// vuFlagHack on/off is run. At the end one rule of the compiler is broken on purpose, which the suite has to notice.
// Results against the interpreter are the business of cop2-pool, against the x86 model of x86-parity-vu-macro and -cop2.
// Included from jit_oracle.cpp's anonymous namespace after jit_oracle_cop2_pool.inl.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace cop2native
{
extern "C" void EmuCoreXOracleSetCop2Native(bool enabled);
extern "C" u64 EmuCoreXOracleGetCop2NativeEmits();
extern "C" void EmuCoreXOracleSetCop2Break(int rule);
using cop2pool::fpu;
using cop2pool::macro;
using cop2pool::transfer;
using x86p::Rng;

enum Kind { K_OPS = 0, K_QREG, K_FLAGS, K_FLOW };
static const char* const kKindName[] = {"ops", "q", "flags", "flow"};

static u32 special2(u32 idx, u32 mask, u32 ft, u32 fs)
{
    return macro((mask << 21) | (ft << 16) | (fs << 11) | ((idx >> 2) << 6) | 0x3cu | (idx & 3u));
}

static u32 value(Rng& r)
{
    static const u32 edge[] = {0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345,
        0x7fffffff, 0xffffffff, 0x7f7fffff, 0xff7fffff, 0x00000001, 0x807fffff, 0x00800000, 0x80800000, 0x3f800000, 0xbf800000,
        0x4effffff, 0x4f000000, 0xcf000000, 0x5f000000, 0x1f000000, 0x7f000000};
    const u32 what = r.below(100);
    if (what < 22)
        return edge[r.below(sizeof(edge) / sizeof(edge[0]))];
    if (what < 34)
        return r.next();
    return cop2pool::seedFloat(r);
}

// Reads of flags and Q are folded into GPR 28 so that none is lost when its target is used again.
static void readControl(std::vector<u32>& p, u32 reg)
{
    p.push_back(transfer(2, 25, reg)); // CFC2
    p.push_back(MipsR(0, 28, 28, 5, 0x00)); // SLL
    p.push_back(MipsR(28, 25, 28, 0, 0x26)); // XOR
}

// GPR 4 is the scratch base, 8-15 are vectors, 16-23 integers, 24 a float for CTC2. Micro programs at 0 and 0x100.
static std::vector<u32> makeProgram(Rng& r, Kind kind, u32 length)
{
    const auto& ops = x86p::upperOps();
    const u32 regs = r.below(2) ? 8 : 32; // few registers alias a lot, many fill the pool
    const auto vf = [&]() { return r.below(regs); };
    const auto mask = [&]() { return r.below(5) < 2 ? 0xfu : r.below(4) == 0 ? 0xeu : r.below(16); };
    std::vector<u32> p;
    for (u32 s = 0; s < 8; ++s)
        p.push_back(MipsI(0x3e, 4, 1 + r.below(31), s * 16)); // SQC2: known contents for the loads
    const u32 divide = kind == K_QREG ? 16 : 5, control = kind == K_FLAGS ? 22 : kind == K_QREG ? 8 : 4;
    while (p.size() < length)
    {
        u32 what = r.below(100);
        if (what < divide)
        {
            const u32 idx = 56 + r.below(3);
            p.push_back(special2(idx, r.below(16), vf(), vf()));
            if (r.below(3) == 0)
                p.push_back(special2(59, 0, 0, 0)); // VWAITQ
            continue;
        }
        what -= divide;
        if (what < control)
        {
            static const u32 regs_read[] = {16, 16, 17, 18, 21, 22}, regs_write[] = {16, 16, 18, 21, 22, 22};
            if (r.below(3))
                readControl(p, regs_read[r.below(6)]);
            else
                p.push_back(transfer(6, r.below(4) ? 16 + r.below(9) : 0, regs_write[r.below(6)])); // CTC2
            continue;
        }
        what = r.below(100);
        if (what < 68)
        {
            const x86p::UOp* op = &ops[r.below(static_cast<u32>(ops.size()))];
            if (kind == K_QREG && r.below(2))
                while (op->form != x86p::F_Q)
                    op = &ops[r.below(static_cast<u32>(ops.size()))];
            const u32 ft = op->form == x86p::F_Q || op->form == x86p::F_I ? 0 : vf();
            p.push_back(macro(x86p::encodeUpper(*op, mask(), r.below(6) ? vf() : ft, ft, vf())));
        }
        else if (what < 73)
            p.push_back(special2(48 + r.below(2), mask(), vf(), vf())); // VMOVE, VMR32
        else if (what < 78)
            p.push_back(MipsI(0x36, 4, vf(), r.below(8) * 16)); // LQC2
        else if (what < 82)
            p.push_back(MipsI(0x3e, 4, vf(), r.below(16) * 16)); // SQC2
        else if (what < 85)
            p.push_back(transfer(5, r.below(5) ? 8 + r.below(8) : 0, vf())); // QMTC2
        else if (what < 87)
            p.push_back(transfer(1, 8 + r.below(8), vf())); // QMFC2
        else if (what < 92)
        {
            // Instructions that stay with microVU's emitters and its allocator.
            switch (r.below(9))
            {
                case 0: p.push_back(special2(52, mask(), vf(), 1 + r.below(3))); break; // VLQI
                case 1: p.push_back(special2(53, mask(), 1 + r.below(3), vf())); break; // VSQI
                case 2: p.push_back(special2(60, r.below(4), 4 + r.below(4), vf())); break; // VMTIR
                case 3: p.push_back(special2(61, mask(), vf(), 1 + r.below(7))); break; // VMFIR
                case 4: p.push_back(special2(64, mask(), vf(), 0)); break; // VRNEXT
                case 5: p.push_back(special2(65, mask(), vf(), 0)); break; // VRGET
                case 6: p.push_back(special2(66, r.below(4), 0, vf())); break; // VRINIT
                case 7: p.push_back(special2(67, r.below(4), 0, vf())); break; // VRXOR
                default: p.push_back(macro((4u << 16) | (4u << 11) | (r.below(32) << 6) | 0x32u)); break; // VIADDI
            }
        }
        else if (what < 94)
            p.push_back(fpu(r.below(16), r.below(16), 16 + r.below(16), r.below(2) ? 0x00 : 0x02)); // ADD.S, MUL.S
        else if (what < 96)
            p.push_back(Mmi(0x08, 0, 16 + r.below(8), 16 + r.below(8), 16 + r.below(8))); // PADDW
        else if (what < 97)
            p.push_back(MipsI(0x2b, 4, 16 + r.below(8), 0x80 + r.below(8) * 4)); // SW: flags are committed before it
        else
            p.push_back(macro(((r.below(2) ? 0x100u / 8 : 0u) << 6) | 0x38u)); // VCALLMS
    }
    for (const u32 reg : {16u, 17u, 18u, 22u})
        readControl(p, reg);
    return p;
}

// Cuts a program into pieces that forward branches skip, all inside a loop of a few rounds counted by GPR 5. Values cached
// in one block, and what the compiler proved about them, must be right in whichever block comes next.
static std::vector<u32> addFlow(Rng& r, const std::vector<u32>& body)
{
    std::vector<u32> p{MipsI(0x09, 0, 5, 2 + r.below(3))}; // ADDIU: rounds
    for (size_t at = 0; at < body.size();)
    {
        const size_t left = body.size() - at, run = std::min<size_t>(left, 1 + r.below(12));
        p.insert(p.end(), body.begin() + at, body.begin() + at + run);
        at += run;
        const u32 skip = std::min<u32>(static_cast<u32>(body.size() - at), r.below(8));
        if (skip < 2)
            continue;
        const u32 rs = r.below(3) ? 16 + r.below(8) : 5, rt = r.below(2) ? 0 : 16 + r.below(8);
        switch (r.below(5))
        {
            case 0: p.push_back(MipsI(0x04, rs, rt, skip)); break; // BEQ
            case 1: p.push_back(MipsI(0x05, rs, rt, skip)); break; // BNE
            case 2: p.push_back(MipsI(0x01, rs, r.below(2), skip)); break; // BLTZ, BGEZ
            case 3: p.push_back(MipsI(0x14 + r.below(2), rs, rt, skip)); break; // BEQL, BNEL
            default: p.push_back((0x12u << 26) | (8u << 21) | (r.below(2) << 16) | skip); break; // BC2F, BC2T
        }
        // The delay slot is the first instruction of the skipped piece.
    }
    p.push_back(MipsI(0x09, 5, 5, 0xffff));
    p.push_back(MipsI(0x05, 5, 0, static_cast<u32>(-static_cast<s32>(p.size())) & 0xffff)); // BNE to the second instruction
    p.push_back(0);
    return p;
}

static void loadMicro()
{
    u32* const mem = reinterpret_cast<u32*>(VU0.Micro);
    const auto pair = [&](u32 at, u32 upper) { mem[at * 2] = 0x8000033cu; mem[at * 2 + 1] = upper; };
    constexpr u32 nop = 0x2ffu, end = 1u << 30;
    const auto add = [](u32 fd, u32 fs, u32 ft) { return (0xfu << 21) | (ft << 16) | (fs << 11) | (fd << 6) | 0x28u; };
    pair(0, add(3, 2, 1) | end); // short: over before the next EE instruction
    pair(1, add(4, 3, 2));
    for (u32 i = 0; i < 300; ++i) // long: still running when the EE goes on
        pair(32 + i, i % 7 ? nop : add(1 + (i / 7) % 6, 2 + (i / 7) % 5, 1));
    pair(332, nop | end);
    pair(333, nop);
}

struct State
{
    EESnapshot ee;
    u8 vu_mem[0x1000];
};

struct Input
{
    GPR_reg gpr[32]{};
    u32 fpr[32]{}, vf[128]{};
    bool flow = false;
    std::vector<u32> code;
};

static Input makeInput(Kind kind, u32 seed)
{
    Rng r(0xc0b2a000ull + static_cast<u64>(kind) * 104729ull + seed * 7919ull);
    Input in;
    in.gpr[4].UD[0] = EE_TEST_SCRATCH;
    for (u32 g = 8; g < 16; ++g)
        for (u32 l = 0; l < 4; ++l)
            in.gpr[g].UL[l] = value(r);
    for (u32 g = 16; g < 25; ++g)
        for (u32 l = 0; l < 4; ++l)
            in.gpr[g].UL[l] = r.below(2) ? value(r) : r.next();
    for (u32& f : in.fpr)
        f = cop2pool::seedFloat(r);
    for (u32 v = 4; v < 128; ++v)
        in.vf[v] = value(r);
    in.vf[3] = 0x3f800000u;
    in.code = makeProgram(r, kind == K_FLOW ? static_cast<Kind>(r.below(3)) : kind, 12 + r.below(90));
    in.flow = kind == K_FLOW;
    if (in.flow)
        in.code = addFlow(r, in.code);
    return in;
}

static void run(const Input& in, bool native, State& out)
{
    EmuCoreXOracleSetCop2Native(native);
    for (u32 i = 0; i < sizeof(out.vu_mem); ++i)
        VU0.Mem[i] = static_cast<u8>(i * 29 + 5);
    std::memset(&out, 0, sizeof(out));
    // What a micro program of the run before leaves behind and RunEEProgram does not reset.
    VU0.cycle = 0;
    VU0.nextBlockCycles = 0;
    VU0.flags = 0;
    VU0.start_pc = 0;
    std::memset(VU0.micro_macflags, 0, sizeof(VU0.micro_macflags));
    std::memset(VU0.micro_clipflags, 0, sizeof(VU0.micro_clipflags));
    std::memset(VU0.micro_statusflags, 0, sizeof(VU0.micro_statusflags));
    out.ee = RunEEProgram(true, in.code, in.flow, nullptr, nullptr, in.gpr, in.fpr, nullptr, in.vf);
    std::memcpy(out.vu_mem, VU0.Mem, sizeof(out.vu_mem));
    EmuCoreXOracleSetCop2Native(true);
}

static void explain(const char* what, u32 n, const Input& in, const State& native, const State& old)
{
    std::printf("DIFF cop2-native-%s n=%u\n", what, n);
    const auto words = [](const char* name, const void* a, const void* b, u32 count) {
        const u32 *x = static_cast<const u32*>(a), *y = static_cast<const u32*>(b);
        u32 shown = 0;
        for (u32 i = 0; i < count && shown < 6; ++i)
            if (x[i] != y[i] && ++shown)
                std::printf("  %s[%u] native=%08x microVU=%08x\n", name, i, x[i], y[i]);
    };
    words("vf", native.ee.vu0_vf, old.ee.vu0_vf, 128);
    words("acc", native.ee.vu0_acc, old.ee.vu0_acc, 4);
    words("vi", native.ee.vu0_vi, old.ee.vu0_vi, 32);
    words("gpr", native.ee.gpr, old.ee.gpr, 64);
    words("gpr_upper", native.ee.gpr_upper, old.ee.gpr_upper, 64);
    words("fpr", native.ee.fpr, old.ee.fpr, 32);
    words("cycle", &native.ee.cycle, &old.ee.cycle, 1);
    words("scratch", native.ee.scratch, old.ee.scratch, EE_SCRATCH_SIZE / 4);
    words("vu_mem", native.vu_mem, old.vu_mem, sizeof(native.vu_mem) / 4);
    std::printf("  code of %zu:", in.code.size());
    for (size_t i = 0; i < in.code.size(); ++i)
        if (in.code[i])
            std::printf(" %zu:%08x", i, in.code[i]);
    std::printf("\n");
}

// Drops every instruction the difference does not need, so that the report shows the few that matter.
template <class Differs>
static void shrink(Input& in, const Differs& differs)
{
    for (bool again = true; again;)
    {
        again = false;
        for (size_t at = in.code.size(); at-- > 0;)
        {
            Input fewer = in;
            if (!fewer.flow) // branches keep their distance
                fewer.code.erase(fewer.code.begin() + at);
            else if (fewer.code[at] != 0 && at + 3 < fewer.code.size() && at > 0)
                fewer.code[at] = 0;
            else
                continue;
            if (!differs(fewer))
                continue;
            in = std::move(fewer);
            again = true;
        }
    }
    differs(in);
}

static void run(Kind kind)
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const bool saved_flag_hack = EmuConfig.Speedhacks.vuFlagHack;
    ScopedGuard restore([&]() {
        EmuCoreXOracleSetCop2Native(true);
        EmuCoreXOracleSetCop2Break(0);
        EmuConfig.Speedhacks.vuFlagHack = saved_flag_hack;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
    });
    static State native, old;
    const auto differs = [](const Input& in) {
        run(in, true, native);
        run(in, false, old);
        return std::memcmp(&native, &old, sizeof(State)) != 0;
    };
    const auto setup = [](int clamp, int rounding, bool flag_hack) {
        x86p::configure(clamp, rounding);
        EmuConfig.Speedhacks.vuFlagHack = flag_hack;
        g_cpuRegistersPack.Cpu = EmuConfig.Cpu;
        loadMicro();
        CpuVU0->Reset();
    };

    char label[160];
    const u32 programs = x86p::envKnob("COP2_NATIVE_N", 150);
    for (int clamp = 1; clamp >= 0; --clamp)
        for (int rounding = 0; rounding < 2; ++rounding)
            for (const bool flag_hack : {true, false})
            {
                setup(clamp, rounding, flag_hack);
                const u64 emits = EmuCoreXOracleGetCop2NativeEmits();
                u32 bad = 0;
                for (u32 n = 0; n < programs; ++n)
                {
                    const Input in = makeInput(kind, n + 1000u * (clamp * 4 + rounding * 2 + flag_hack));
                    if (!differs(in))
                        continue;
                    if (++bad <= 2)
                    {
                        explain(kKindName[kind], n, in, native, old); // a difference of the first run only is gone after it
                        Input small = in;
                        shrink(small, differs);
                        explain(kKindName[kind], n, small, native, old);
                    }
                }
                std::snprintf(label, sizeof(label), "cop2-native-%s %u programs, clamp=%d rounding=%s vuFlagHack=%d (%u differ)",
                    kKindName[kind], programs, clamp, rounding ? "nearest" : "zero", flag_hack ? 1 : 0, bad);
                Check(bad == 0, label);
                Check(EmuCoreXOracleGetCop2NativeEmits() - emits > programs * 5ull, "  ... and the native compiler did the work");
            }

    // The suite is only worth something if it sees a wrong rule.
    static const char* const broken[] = {"", "no clamping", "sticky bits dropped", "I and D swapped", "Q not reloaded after CTC2",
        "clamped copies outlive their VF",
        "collected sticky bits lost", "", "flags of lanes that are not written"};
    const u32 rules[4][4] = {{1, 5, 0}, {3, 4, 0}, {2, 3, 6, 9}, {1, 2, 6, 9}};
    setup(1, 0, false);
    for (const u32 rule : rules[kind])
    {
        if (!rule)
            continue;
        bool seen = false;
        for (u32 n = 0; n < 400 && !seen; ++n)
        {
            const Input in = makeInput(kind, 50000u + n);
            run(in, false, old);
            EmuCoreXOracleSetCop2Break(rule);
            run(in, true, native);
            EmuCoreXOracleSetCop2Break(0);
            seen = std::memcmp(&native, &old, sizeof(State)) != 0;
        }
        std::snprintf(label, sizeof(label), "cop2-native-%s notices a broken rule: %s", kKindName[kind], broken[rule]);
        Check(seen, label);
    }
}
} // namespace cop2native
#endif
