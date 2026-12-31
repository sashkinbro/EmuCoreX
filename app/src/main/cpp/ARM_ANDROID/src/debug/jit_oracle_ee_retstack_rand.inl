// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-retstack-rand: random call graphs against the interpreter, for the host return stack of the EE recompiler.
// The functions call each other (JAL, JALR, through a table), leave by tail calls, over several frames at once or through
// another register than $ra, while event tests come at random calls and returns. An event may take an interrupt, clear
// the code of a function or ask for a reset of the code cache. Every call and return site mixes its own number into
// $s0, so a program that goes on in a wrong place ends with another value.
// There are also loops that only count down, which the recompiler skips up to the next event (the WaitLoop speedhack).
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace eeretrand
{
constexpr u32 kCode = 0x00200000, kFuncSize = 0x400, kFuncs = 16;
constexpr u32 kMain = kCode, kHalt = kCode + 0x100;
constexpr u32 kHandlers = kCode + 0x200, kHandlersEnd = kCode + 0x600;
constexpr u32 kHandlerJr = kCode + 0x300, kHandlerCall = kCode + 0x400, kHandlerLeak = kCode + 0x500;
constexpr u32 kFirst = kCode + 0x1000;
constexpr u32 kTable = 0x00280000, kIrqCount = kTable + 0x100;
constexpr u32 kStackTop = 0x00340000;
constexpr u32 kMaxEvents = 400000;

enum : u32 { T0 = 8, T1 = 9, S0 = 16, S1 = 17, S3 = 19, K0 = 26, K1 = 27, SP = 29, RA = 31 };

constexpr u32 R(u32 rs, u32 rt, u32 rd, u32 sa, u32 fn) { return rs << 21 | rt << 16 | rd << 11 | sa << 6 | fn; }
constexpr u32 I(u32 op, u32 rs, u32 rt, s32 imm) { return op << 26 | rs << 21 | rt << 16 | (static_cast<u32>(imm) & 0xffff); }
constexpr u32 Addiu(u32 rt, u32 rs, s32 imm) { return I(9, rs, rt, imm); }
constexpr u32 Xori(u32 rt, u32 rs, u32 imm) { return I(14, rs, rt, static_cast<s32>(imm)); }
constexpr u32 Lw(u32 rt, s32 off, u32 rs) { return I(35, rs, rt, off); }
constexpr u32 Sw(u32 rt, s32 off, u32 rs) { return I(43, rs, rt, off); }
constexpr u32 J(u32 target) { return 2u << 26 | (target >> 2 & 0x03ffffff); }
constexpr u32 Jal(u32 target) { return 3u << 26 | (target >> 2 & 0x03ffffff); }
constexpr u32 Jr(u32 rs) { return R(rs, 0, 0, 0, 8); }
constexpr u32 Jalr(u32 rs) { return R(rs, 0, RA, 0, 9); }

struct Program
{
    std::vector<std::pair<u32, u32>> words;
    u32 pc = 0;
    void At(u32 address) { pc = address; }
    void Op(u32 word) { words.emplace_back(pc, word); pc += 4; }
    void Li(u32 rt, u32 value) { Op(I(15, 0, rt, value >> 16)); Op(I(13, rt, rt, value)); }
    // $s0 = $s0 * 33 ^ tag
    void Mix(u32 tag) { Op(R(0, S0, T0, 5, 0)); Op(R(T0, S0, S0, 0, 0x21)); Op(Xori(S0, S0, tag)); }
    // Branches over what `body` emits when the bits of $s0 say so.
    template <typename F> void Maybe(u32 mask, F&& body)
    {
        Op(I(12, S0, T0, mask));
        const u32 branch = pc;
        Op(0);
        Op(0);
        const size_t slot = words.size() - 2;
        body();
        words[slot].second = I(4, T0, 0, static_cast<s32>(pc - branch - 4) / 4);
    }
};

static std::mt19937 s_rng;
static u32 s_events, s_irqs, s_clears, s_resets;
static bool s_plain;

static u32 Rand(u32 n) { return s_rng() % n; }
static u32 Function(u32 i) { return kFirst + i * kFuncSize; }

static Program Build(u32 seed)
{
    std::mt19937 rng(seed + static_cast<u32>(StressSalt() >> 32));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    Program p;
    u32 tag = 1;
    const auto mix = [&]() { p.Mix((tag++ * 0x9e5) & 0xffff); };

    p.At(kMain);
    p.Li(SP, kStackTop);
    p.Li(S0, rng());
    p.Op(Addiu(S1, 0, 300 + rnd(1500))); // functions to enter before everything returns
    p.Op(Addiu(S3, 0, 0));
    for (u32 i = 0; i < 3; ++i)
    {
        p.Op(Jal(Function(rnd(kFuncs))));
        p.Op(0);
        mix();
    }
    p.Op(J(kHalt));
    p.Op(0);
    p.At(kHalt);
    p.Op(0x1000ffff);
    p.Op(0);

    // Interrupt handlers: one leaves by ERET, one by JR with everything else as it was. The other two make calls
    // before their ERET: one that returns, and one that never does, like a switch to another thread.
    const auto count = [&]() {
        p.Li(K0, kIrqCount);
        p.Op(Lw(K1, 0, K0));
        p.Op(Addiu(K1, K1, 1));
        p.Op(Sw(K1, 0, K0));
    };
    p.At(kHandlers);
    count();
    p.Op(0x42000018);
    p.Op(0);
    p.At(kHandlerJr);
    count();
    p.Op(Lw(K1, 4, K0));
    p.Op(Jr(K1));
    p.Op(0);
    for (const u32 handler : {kHandlerCall, kHandlerLeak})
    {
        p.At(handler);
        count();
        p.Op(Sw(RA, 8, K0));
        p.Op(Jal(handler + 0x80));
        p.Op(0);
        p.Op(Lw(RA, 8, K0));
        p.Op(0x42000018);
        p.Op(0);
        p.At(handler + 0x80);
        if (handler == kHandlerCall)
        {
            p.Op(Jr(RA));
            p.Op(0);
            continue;
        }
        p.Op(Lw(RA, 8, K0));
        p.Op(0x42000018);
        p.Op(0);
    }

    for (u32 i = 0; i < 32; ++i)
        p.words.emplace_back(kTable + i * 4, Function(rnd(kFuncs)));
    p.words.emplace_back(kIrqCount, 0);

    for (u32 f = 0; f < kFuncs; ++f)
    {
        p.At(Function(f));
        p.Op(Addiu(SP, SP, -32));
        p.Op(Sw(RA, 0, SP));
        p.Op(Addiu(S3, S3, 1));
        p.Op(Addiu(S1, S1, -1));
        mix();
        // out of budget: straight to the normal return
        const u32 stop = p.pc;
        p.Op(0);
        p.Op(0);
        const size_t stop_slot = p.words.size() - 2;

        const u32 actions = 1 + rnd(4);
        for (u32 a = 0; a < actions; ++a)
        {
            const u32 target = Function(rnd(kFuncs));
            const u32 mask = 1u << rnd(8);
            const u32 kind = rnd(18);
            const u32 turns = 1 + rnd(120);
            const u32 up = 1 + rnd(6);
            const u32 bit = rnd(10);
            p.Maybe(a == 0 ? 0xffff : mask, [&]() {
                switch (kind)
                {
                    case 0: case 1: case 2: case 3: case 4: case 5:
                        p.Op(Jal(target));
                        p.Op(Xori(S0, S0, 0x55));
                        mix();
                        break;
                    case 6: case 7:
                        p.Li(T1, target);
                        p.Op(Jalr(T1));
                        p.Op(Xori(S0, S0, 0x66));
                        mix();
                        break;
                    case 8: case 9: // through the table, another function each time
                        p.Op(R(0, S0, T1, bit, 2));
                        p.Op(I(12, T1, T1, 0x7c));
                        p.Li(T0, kTable);
                        p.Op(R(T0, T1, T1, 0, 0x21));
                        p.Op(Lw(T1, 0, T1));
                        p.Op(Jalr(T1));
                        p.Op(0);
                        mix();
                        break;
                    case 10: // get-PC idiom, no call at all
                        p.Op(Jal(p.pc + 8));
                        p.Op(0);
                        mix();
                        break;
                    case 11: case 12: // tail call: the function called returns for us
                        p.Op(Lw(RA, 0, SP));
                        p.Op(Addiu(SP, SP, 32));
                        p.Op(J(target));
                        p.Op(Addiu(S3, S3, -1));
                        break;
                    case 13: case 14: // leave `up` callers at once, like longjmp
                    {
                        p.Op(I(10, S3, T0, static_cast<s32>(up + 1)));
                        const u32 branch = p.pc;
                        p.Op(I(5, T0, 0, 5));
                        p.Op(0);
                        p.Op(Lw(RA, static_cast<s32>(up * 32), SP));
                        p.Op(Addiu(SP, SP, static_cast<s32>(up * 32 + 32)));
                        p.Op(Jr(RA));
                        p.Op(Addiu(S3, S3, -static_cast<s32>(up + 1)));
                        if (p.pc != branch + 24)
                            std::abort();
                        break;
                    }
                    case 16: case 17: // a timeout loop
                        mix();
                        p.Op(Addiu(T1, 0, static_cast<s32>(turns)));
                        p.Op(Addiu(T1, T1, -1));
                        p.Op(0);
                        p.Op(0);
                        p.Op(I(5, T1, 0, -4));
                        p.Op(0);
                        mix();
                        break;
                    default: // a return that does not look like one
                        p.Op(Lw(T1, 0, SP));
                        p.Op(Addiu(SP, SP, 32));
                        p.Op(Jr(T1));
                        p.Op(Addiu(S3, S3, -1));
                        break;
                }
            });
        }
        p.words[stop_slot].second = I(6, S1, 0, static_cast<s32>(p.pc - stop - 4) / 4);
        p.Op(Lw(RA, 0, SP));
        p.Op(Addiu(S3, S3, -1));
        p.Op(Jr(RA));
        p.Op(Addiu(SP, SP, 32));
        if (p.pc > Function(f) + kFuncSize)
            std::abort();
    }
    return p;
}

static void Event()
{
    ++s_events;
    if (cpuRegs.pc == kHalt || s_events > kMaxEvents)
    {
        EmuCoreXEEForceExitAfterFirstBlock();
        return;
    }
    cpuRegs.nextEventCycle = cpuRegs.cycle + 1 + (s_plain ? Rand(4000) : Rand(4) ? Rand(60) : Rand(1500));
    if (cpuRegs.pc >= kHandlers && cpuRegs.pc < kHandlersEnd)
        return;
    if (Rand(s_plain ? 40 : 4) == 0)
    {
        ++s_irqs;
        if (Rand(2))
        {
            cpuRegs.CP0.n.EPC = cpuRegs.pc;
            cpuRegs.CP0.n.Status.b.EXL = 1;
            static constexpr u32 kEretHandlers[] = {kHandlers, kHandlerCall, kHandlerLeak};
            cpuRegs.pc = kEretHandlers[Rand(3)];
        }
        else
        {
            memWrite32(kIrqCount + 4, cpuRegs.pc);
            cpuRegs.pc = kHandlerJr;
        }
    }
    if (Rand(s_plain ? 100 : 12) == 0)
    {
        ++s_clears;
        Cpu->Clear(Function(Rand(kFuncs)), kFuncSize / 4);
    }
    if (Rand(s_plain ? 2000 : 400) == 0)
    {
        ++s_resets;
        EmuCoreXOracleForceNextRecompileReset();
        Cpu->Clear(Function(Rand(kFuncs)), kFuncSize / 4); // something to compile, so that the reset comes soon
    }
}

struct Result
{
    std::array<u64, 32> gpr;
    u32 pc, irqs;
};

static void Load(const Program& p)
{
    std::memset(&cpuRegs, 0, sizeof(cpuRegs));
    std::memset(&fpuRegs, 0, sizeof(fpuRegs));
    for (const auto& [address, word] : p.words)
        memWrite32(address, word);
    cpuRegs.pc = kMain;
    EEsCycle = 0;
    EEoCycle = 0;
}

static Result Take()
{
    Result r;
    for (u32 i = 0; i < 32; ++i)
        r.gpr[i] = i == K0 || i == K1 ? 0 : cpuRegs.GPR.r[i].UD[0];
    r.pc = cpuRegs.pc;
    r.irqs = memRead32(kIrqCount);
    return r;
}

// Bytes of host stack below the first frame when an event comes. The callback itself takes some of them.
static s64 s_deepest;
static void ChainEvent()
{
    ++s_events;
    s_deepest = std::max(s_deepest, static_cast<s64>(g_cpuRegistersPack.eeHostStackBase - reinterpret_cast<uptr>(__builtin_frame_address(0))));
    if (cpuRegs.pc == kHalt)
        EmuCoreXEEForceExitAfterFirstBlock();
    else
        cpuRegs.nextEventCycle = cpuRegs.cycle + 3072;
}

// Calls that nobody ever returns from: the host stack must stay as small as the calls between two events make it.
static bool RunChain(int break_rule, bool print)
{
    constexpr u32 kCalls = 30000;
    Program p;
    p.At(kMain);
    p.Li(S0, 0);
    p.Li(S1, kCalls);
    const u32 loop = p.pc;
    p.Op(Jal(loop + 16));
    p.Op(Addiu(S1, S1, -1));
    p.Op(Addiu(S0, 0, 0x7fff)); // never reached
    p.Op(0);
    p.Op(I(5, S1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
    p.Op(Addiu(S0, S0, 1));
    p.Op(R(RA, 0, S3, 0, 0x21)); // the last link, as the program sees it
    p.Op(J(kHalt));
    p.Op(0);
    p.At(kHalt);
    p.Op(0x1000ffff);
    p.Op(0);
    Load(p);
    s_events = 0;
    s_deepest = 0;
    EmuCoreXOracleSetEeEventCallback(ChainEvent, break_rule);
    Cpu = &recCpu;
    Cpu->Reset();
    cpuRegs.nextEventCycle = cpuRegs.cycle + 50;
    Cpu->Execute();
    EmuCoreXOracleSetEeEventCallback(nullptr, 0);
    const bool ends = cpuRegs.pc == kHalt && cpuRegs.GPR.r[S0].UL[0] == kCalls && cpuRegs.GPR.r[S3].UD[0] == loop + 8;
    const bool small = s_deepest < (256 + 3072) * 16 + 16384;
    if (print)
    {
        std::printf("ee-retstack-rand: %u calls without a return, %u events, at most %lld bytes of host stack, ra=%08x\n", kCalls, s_events,
            static_cast<long long>(s_deepest), cpuRegs.GPR.r[S3].UL[0]);
    }
    return ends && small && s_events > 5;
}

static bool RunOne(u32 seed, int break_rule, std::array<u64, 7>* counts, bool print)
{
    const Program p = Build(seed);
    const FPControlRegisterBackup fpcr(EmuConfig.Cpu.FPUFPCR);

    Load(p);
    Cpu = &intCpu;
    Cpu->Reset();
    for (u32 i = 0; i < 4000 && cpuRegs.pc != kHalt; ++i)
        EmuCoreXOracleEESteps(1000);
    const Result ref = Take();
    if (ref.pc != kHalt && ref.pc != kHalt + 4)
    {
        std::printf("DIFF ee-retstack-rand seed %u: the interpreter does not end, pc=%08x\n", seed, ref.pc);
        return false;
    }

    Load(p);
    s_rng.seed(seed ^ 0x5bd1e995);
    s_events = s_irqs = 0;
    s_plain = (seed & 3) == 0;
    const bool saved_wait_loop = EmuConfig.Speedhacks.WaitLoop;
    EmuConfig.Speedhacks.WaitLoop = (seed & 1) != 0;
    EmuCoreXOracleSetEeEventCallback(Event, break_rule);
    Cpu = &recCpu;
    Cpu->Reset();
    cpuRegs.nextEventCycle = cpuRegs.cycle + 50;
    Cpu->Execute();
    const Result jit = Take();
    if (counts)
    {
        for (u32 i = 0; i < counts->size(); ++i)
            (*counts)[i] += EmuCoreXOracleGetEeRetCounts()[i];
    }
    EmuCoreXOracleSetEeEventCallback(nullptr, 0);
    EmuConfig.Speedhacks.WaitLoop = saved_wait_loop;

    bool ok = jit.pc == kHalt && jit.irqs == s_irqs && s_events <= kMaxEvents;
    for (u32 i = 0; i < 32; ++i)
        ok &= jit.gpr[i] == ref.gpr[i];
    if (!ok && print)
    {
        std::printf("DIFF ee-retstack-rand seed %u: pc=%08x events=%u interrupts=%u taken=%u s0=%016llx ref=%016llx\n", seed,
            jit.pc, s_events, s_irqs, jit.irqs, static_cast<unsigned long long>(jit.gpr[S0]),
            static_cast<unsigned long long>(ref.gpr[S0]));
    }
    return ok;
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const char* const text = std::getenv("RETSTACK_N");
    const u32 programs = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 1500;

    std::array<u64, 7> counts{};
    u32 bad = 0;
    u64 interrupts = 0;
    for (u32 seed = 1; seed <= programs && bad < 5; ++seed)
    {
        bad += !RunOne(seed, 0, &counts, true);
        interrupts += s_irqs;
    }
    std::printf("ee-retstack-rand: %u programs, returns found at depth 0..3: %llu %llu %llu %llu, not found %llu, "
                "events at returns %llu, at calls %llu, interrupts %llu, clears %u, resets %u\n",
        programs, (unsigned long long)counts[0], (unsigned long long)counts[1], (unsigned long long)counts[2],
        (unsigned long long)counts[3], (unsigned long long)counts[4], (unsigned long long)counts[5],
        (unsigned long long)counts[6], (unsigned long long)interrupts, s_clears, s_resets);
    Check(bad == 0, "ee-retstack-rand programs end like in the interpreter");
    bool covered = interrupts && s_clears && s_resets;
    for (const u64 count : counts)
        covered &= count > 100;
    Check(covered, "ee-retstack-rand reaches every way through the return stack");

    Check(RunChain(0, true), "ee-retstack-rand calls that never return keep the host stack small");
    Check(!RunChain(7, true), "ee-retstack-rand notices a stack that nobody cuts");
    Check(!RunChain(8, true), "ee-retstack-rand notices a link that is not written");

    if (StressSalt()) // a program with a broken rule may end in a crash: the usual ones do not, others can
        return;
    // The suite must notice a frame taken without looking at its address, and an interrupt lost at a call.
    for (int rule = 1; rule <= 2; ++rule)
    {
        u32 noticed = 0;
        for (u32 seed = 1; seed <= 40; ++seed)
            noticed += !RunOne(seed, rule, nullptr, false);
        std::printf("ee-retstack-rand: rule %d broken, noticed in %u of 40 programs\n", rule, noticed);
        Check(noticed > 0, rule == 1 ? "ee-retstack-rand notices a wrong frame" : "ee-retstack-rand notices a lost interrupt");
    }
}
} // namespace eeretrand

#endif
