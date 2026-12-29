// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-event-rand: random programs with every kind of block the EE recompiler treats specially, under random events,
// against the interpreter. The programs have loops that keep guest registers in host ones, loops that only count down
// or poll memory (both skipped by the WaitLoop speedhack), forward exits of superblocks, likely branches, straight
// code across pages, EI/DI, FPU and 128-bit work, and code that rewrites its own page or another one. An event may
// take an interrupt, release a polling loop, clear code or ask for a reset of the code cache. Each time it also looks
// at the guest pc: an interrupt would return there, so it must be an address where the program has a block.
// Included from jit_oracle.cpp's anonymous namespace, after ee-retstack-rand, whose assembler and handlers it uses.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace eeeventrand
{
using namespace eeretrand;

constexpr u32 kBody = kFirst, kFar = kCode + 0x9000;
constexpr u32 kFlag = kTable + 0x200, kData = kTable + 0x1000, kDataWords = 64;
enum : u32 { S2 = 18, S4 = 20, S5 = 21, S6 = 22, S7 = 23, A0 = 4, A1 = 5 };

enum Piece : u32
{
    kTimeout, kSelfLoop, kSelfLoopLikely, kPoll, kForward, kForwardLikely, kMemory, kPatchNear, kPatchFar, kStatus,
    kStraight, kQuad, kFloat, kEarlyReturn, kPieces
};
static const char* const kPieceNames[kPieces] = {"timeout loop", "self loop", "likely self loop", "polling loop",
    "forward exit", "likely forward exit", "memory", "code patched near", "code patched far", "EI/DI", "straight code",
    "128-bit", "FPU", "early return"};

struct Generated
{
    Program p;
    std::vector<u32> starts; // sorted addresses at which a block may start
    std::array<u32, kPieces> pieces{};
};

static std::vector<u32> s_starts;
static u32 s_lowest, s_highest, s_badPc, s_released;

static Generated Build(u32 seed)
{
    std::mt19937 rng(seed * 7919 + static_cast<u32>(StressSalt() >> 32));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    Generated g;
    Program& p = g.p;
    u32 tag = 1;
    const auto mix = [&]() { p.Mix((tag++ * 0x9e5) & 0xffff); };

    // The handlers of ee-retstack-rand.
    const Program handlers = eeretrand::Build(1);
    for (const auto& [address, word] : handlers.words)
    {
        if ((address >= kHandlers && address < kHandlersEnd) || address == kHalt || address == kHalt + 4)
            p.words.emplace_back(address, word);
    }

    const u32 near_leaf = kBody + rnd(0x300) * 4; // right before the body, so mostly in its first page
    const u32 body = near_leaf + 0x40;
    p.At(kMain);
    p.Li(SP, kStackTop);
    p.Li(S0, rng());
    for (u32 reg = S4; reg <= S7; ++reg)
        p.Li(reg, rng());
    p.Li(A0, kData);
    p.Op(Addiu(S2, 0, static_cast<s32>(3 + rnd(12))));
    p.Op(J(body));
    p.Op(0);

    for (const u32 leaf : {near_leaf, kFar})
    {
        p.At(leaf);
        p.Op(Xori(S0, S0, 0x1111)); // the word that gets rewritten
        p.Op(R(0, S0, T0, 7, 2));
        p.Op(R(S0, T0, S0, 0, 0x21));
        p.Op(Jr(RA));
        p.Op(Addiu(S5, S5, 3));
    }
    for (u32 i = 0; i < kDataWords; ++i)
        p.words.emplace_back(kData + i * 4, rng());
    p.words.emplace_back(kIrqCount, 0);
    p.words.emplace_back(kFlag, 0);

    p.At(body);
    const u32 count = 5 + rnd(10);
    for (u32 i = 0; i < count; ++i)
    {
        const u32 kind = rnd(kPieces);
        ++g.pieces[kind];
        mix();
        switch (kind)
        {
            case kTimeout:
            {
                const u32 nops = rnd(6);
                p.Op(Addiu(T1, 0, static_cast<s32>(1 + rnd(300))));
                p.Op(Addiu(T1, T1, -1));
                for (u32 n = 0; n < nops; ++n)
                    p.Op(0);
                p.Op(I(5, T1, 0, -static_cast<s32>(nops + 2)));
                p.Op(0);
                break;
            }
            case kSelfLoop:
            case kSelfLoopLikely:
            {
                const bool likely = kind == kSelfLoopLikely;
                p.Op(Addiu(T1, 0, static_cast<s32>(1 + rnd(40))));
                const u32 loop = p.pc;
                p.Op(R(S0, S4, S0, 0, 0x21));
                if (rnd(2))
                    p.Op(R(S4, S0, S4, 0, 0x26));
                if (rnd(2))
                    p.Op(R(0, S5, S5, 1 + rnd(5), 0));
                if (rnd(2))
                    p.Op(Sw(S4, static_cast<s32>(rnd(kDataWords) * 4), A0));
                p.Op(Addiu(T1, T1, -1));
                p.Op(I(likely ? 21 : 5, T1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
                p.Op(rnd(2) ? Addiu(S6, S6, 5) : 0);
                break;
            }
            case kPoll:
            {
                p.Li(T0, kFlag);
                p.Op(Sw(0, 0, T0));
                const u32 loop = p.pc;
                p.Op(Lw(T1, 0, T0));
                for (u32 n = rnd(4); n; --n)
                    p.Op(0);
                p.Op(I(4, T1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
                p.Op(0);
                break;
            }
            case kForward:
            case kForwardLikely:
            {
                // Several exits in a row make a superblock.
                for (u32 n = 1 + rnd(4); n; --n)
                {
                    p.Op(I(12, S0, T0, 1 << rnd(10)));
                    const u32 skipped = 1 + rnd(5);
                    const u32 op = (kind == kForwardLikely ? 20 : 4) + rnd(2);
                    p.Op(I(op, T0, 0, static_cast<s32>(skipped + 1)));
                    p.Op(Addiu(S6, S6, static_cast<s32>(1 + rnd(9))));
                    for (u32 k = 0; k < skipped; ++k)
                        p.Op(k & 1 ? R(S0, S6, S0, 0, 0x26) : Addiu(S0, S0, static_cast<s32>(7 + k)));
                }
                break;
            }
            case kMemory:
                for (u32 n = 2 + rnd(6); n; --n)
                {
                    const s32 offset = static_cast<s32>(rnd(kDataWords) * 4);
                    if (rnd(2))
                        p.Op(Sw(S0, offset, A0));
                    else
                    {
                        p.Op(Lw(T1, offset, A0));
                        p.Op(R(S0, T1, S0, 0, 0x26));
                    }
                }
                break;
            case kPatchNear:
            case kPatchFar:
            {
                const u32 leaf = kind == kPatchNear ? near_leaf : kFar;
                p.Li(T0, leaf);
                p.Li(T1, Xori(S0, S0, rnd(0x4000)));
                if (rnd(2)) // another word in every turn
                    p.Op(R(T1, S2, T1, 0, 0x21));
                p.Op(Sw(T1, 0, T0));
                p.Op(Jal(leaf));
                p.Op(Addiu(S7, S7, 1));
                break;
            }
            case kStatus:
                p.Op(rnd(2) ? 0x42000038 : 0x42000039);
                p.Op(Addiu(S6, S6, 1));
                break;
            case kStraight: // long enough to be split, and to cross a page here and there
                for (u32 n = 20 + rnd(90); n; --n)
                    p.Op(n % 3 ? Addiu(S4 + n % 4, S4 + (n + 1) % 4, static_cast<s32>(n)) : R(S0, S4 + n % 4, S0, 0, 0x26));
                break;
            case kQuad:
            {
                const s32 offset = static_cast<s32>(rnd(kDataWords / 4) * 16);
                p.Op(I(30, A0, A1, offset)); // LQ
                p.Op(28u << 26 | A1 << 21 | S5 << 16 | S6 << 11 | 0 << 6 | 8); // PADDW
                p.Op(I(31, A0, S6, static_cast<s32>(rnd(kDataWords / 4) * 16))); // SQ
                break;
            }
            case kFloat:
                p.Op(0x44800000 | S4 << 16 | 1 << 11); // MTC1 $s4, $f1
                p.Op(0x46800860); // CVT.S.W $f1, $f1
                p.Op(0x46010880); // ADD.S $f2, $f1, $f1
                p.Op(0x46021034); // C.LT.S $f2, $f2
                p.Op(I(17, 8, rnd(2), 2)); // BC1F / BC1T over one
                p.Op(0);
                p.Op(Addiu(S5, S5, 9));
                p.Op(0x44000000 | T1 << 16 | 2 << 11); // MFC1 $t1, $f2
                p.Op(R(S0, T1, S0, 0, 0x26));
                break;
            default: // a call whose function leaves before its end
            {
                const u32 call = p.pc;
                p.Op(Jal(call + 16));
                p.Op(Addiu(S7, S7, 2));
                p.Op(J(call + 36));
                p.Op(0);
                p.Op(I(12, S0, T0, 4));
                p.Op(I(5, T0, 0, 0)); // to the return right behind
                p.Op(Addiu(S6, S6, 3));
                p.Op(Jr(RA));
                p.Op(0);
                break;
            }
        }
    }
    mix();
    p.Op(Addiu(S2, S2, -1));
    const u32 out = p.pc;
    p.Op(I(4, S2, 0, 3));
    p.Op(0);
    p.Op(J(body));
    p.Op(0);
    if (p.pc != out + 16)
        std::abort();
    p.Op(J(kHalt));
    p.Op(0);
    if (p.pc > kFar)
        std::abort();
    return g;
}

static void Event()
{
    ++s_events;
    const u32 pc = cpuRegs.pc;
    const bool in_handler = pc >= kHandlers && pc < kHandlersEnd;
    const bool known = in_handler || pc == kHalt || (pc >= kMain && pc < kMain + 0x60) ||
        std::binary_search(s_starts.begin(), s_starts.end(), pc);
    if (!known)
        s_badPc = pc;
    if (pc == kHalt || !known || s_events > kMaxEvents)
    {
        EmuCoreXEEForceExitAfterFirstBlock();
        if (!known)
            cpuRegs.pc = kHalt; // nothing sensible is there to go on with
        return;
    }
    cpuRegs.nextEventCycle = cpuRegs.cycle + 1 + (s_plain ? Rand(3000) : Rand(4) ? Rand(80) : Rand(1500));
    if (Rand(3) == 0)
    {
        ++s_released;
        memWrite32(kFlag, 1);
    }
    if (in_handler)
        return;
    if (Rand(s_plain ? 30 : 4) == 0)
    {
        ++s_irqs;
        cpuRegs.CP0.n.EPC = pc;
        cpuRegs.CP0.n.Status.b.EXL = 1;
        cpuRegs.pc = Rand(2) ? kHandlers : kHandlerCall;
    }
    if (Rand(s_plain ? 100 : 20) == 0)
    {
        ++s_clears;
        const u32 page = s_lowest + Rand((s_highest - s_lowest) / 4) * 4;
        Cpu->Clear(page, 1 + Rand(64));
    }
    if (Rand(s_plain ? 2000 : 500) == 0)
    {
        ++s_resets;
        EmuCoreXOracleForceNextRecompileReset();
        Cpu->Clear(s_lowest, (s_highest - s_lowest) / 4);
    }
}

struct Final
{
    std::array<u128, 34> gpr; // with HI and LO
    std::array<u32, kDataWords> data;
    u32 pc, irqs;
};

static Final Take()
{
    Final f;
    std::memcpy(f.gpr.data(), &cpuRegs.GPR.r[0], 32 * 16);
    std::memcpy(&f.gpr[32], &cpuRegs.HI, 16);
    std::memcpy(&f.gpr[33], &cpuRegs.LO, 16);
    std::memset(&f.gpr[K0], 0, 32);
    for (u32 i = 0; i < kDataWords; ++i)
        f.data[i] = memRead32(kData + i * 4);
    f.pc = cpuRegs.pc;
    f.irqs = memRead32(kIrqCount);
    return f;
}

static bool RunOne(u32 seed, int break_rule, bool print, std::array<u64, kPieces>* pieces)
{
    const Generated g = Build(seed);
    if (pieces)
    {
        for (u32 i = 0; i < kPieces; ++i)
            (*pieces)[i] += g.pieces[i];
    }
    const FPControlRegisterBackup fpcr(EmuConfig.Cpu.FPUFPCR);
    s_starts.clear();
    s_lowest = 0xffffffff;
    s_highest = 0;
    for (const auto& [address, word] : g.p.words)
    {
        if (address < kFirst || address >= kTable)
            continue;
        s_starts.push_back(address);
        s_lowest = std::min(s_lowest, address);
        s_highest = std::max(s_highest, address + 4);
    }
    std::sort(s_starts.begin(), s_starts.end());

    Load(g.p);
    Cpu = &intCpu;
    Cpu->Reset();
    for (u32 i = 0; i < 6000 && cpuRegs.pc != kHalt; ++i)
    {
        EmuCoreXOracleEESteps(200);
        memWrite32(kFlag, 1);
    }
    const Final ref = Take();
    if (ref.pc != kHalt && ref.pc != kHalt + 4)
    {
        std::printf("DIFF ee-event-rand seed %u: the interpreter does not end, pc=%08x\n", seed, ref.pc);
        return false;
    }

    Load(g.p);
    s_rng.seed(seed ^ 0x2545f491);
    s_events = s_irqs = s_badPc = 0;
    s_plain = (seed & 3) == 0;
    const bool saved_wait_loop = EmuConfig.Speedhacks.WaitLoop;
    EmuConfig.Speedhacks.WaitLoop = (seed & 1) != 0;
    EmuCoreXOracleSetEeEventCallback(Event, break_rule);
    Cpu = &recCpu;
    Cpu->Reset();
    cpuRegs.nextEventCycle = cpuRegs.cycle + 50;
    Cpu->Execute();
    const Final jit = Take();
    EmuCoreXOracleSetEeEventCallback(nullptr, 0);
    EmuConfig.Speedhacks.WaitLoop = saved_wait_loop;

    const bool ok = jit.pc == kHalt && s_badPc == 0 && jit.irqs == s_irqs && s_events <= kMaxEvents &&
        std::memcmp(jit.gpr.data(), ref.gpr.data(), sizeof(ref.gpr)) == 0 && jit.data == ref.data;
    if (!ok && print)
    {
        std::printf("DIFF ee-event-rand seed %u: pc=%08x wrong event pc=%08x events=%u interrupts=%u taken=%u memory %s\n",
            seed, jit.pc, s_badPc, s_events, s_irqs, jit.irqs, jit.data == ref.data ? "same" : "differs");
        for (u32 i = 0; i < 34; ++i)
        {
            if (std::memcmp(&jit.gpr[i], &ref.gpr[i], 16) != 0)
            {
                u64 a[2], b[2];
                std::memcpy(a, &jit.gpr[i], 16);
                std::memcpy(b, &ref.gpr[i], 16);
                std::printf("  r%u %016llx%016llx ref %016llx%016llx\n", i, (unsigned long long)a[1],
                    (unsigned long long)a[0], (unsigned long long)b[1], (unsigned long long)b[0]);
            }
        }
    }
    return ok;
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const char* const text = std::getenv("EVENTRAND_N");
    const u32 programs = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 3000;

    std::array<u64, kPieces> pieces{};
    u64 events = 0, interrupts = 0;
    u32 bad = 0;
    s_clears = s_resets = s_released = 0;
    for (u32 seed = 1; seed <= programs && bad < 5; ++seed)
    {
        bad += !RunOne(seed, 0, true, &pieces);
        events += s_events;
        interrupts += s_irqs;
    }
    std::printf("ee-event-rand: %u programs, events %llu, interrupts %llu, clears %u, resets %u\n", programs,
        (unsigned long long)events, (unsigned long long)interrupts, s_clears, s_resets);
    Check(bad == 0, "ee-event-rand programs end like in the interpreter");
    bool covered = interrupts && s_clears && s_resets && s_released;
    for (u32 i = 0; i < kPieces; ++i)
    {
        if (pieces[i] < programs / 4)
            std::printf("  too few: %s, %llu\n", kPieceNames[i], (unsigned long long)pieces[i]);
        covered &= pieces[i] >= programs / 4;
    }
    Check(covered, "ee-event-rand has every kind of code and event");

    if (StressSalt())
        return;
    // The suite must notice a skipped loop that does not store its address, and an interrupt lost at the end of a block.
    for (int rule = 3; rule <= 4; ++rule)
    {
        u32 noticed = 0;
        for (u32 seed = 1; seed <= 40; ++seed)
            noticed += !RunOne(seed, rule, false, nullptr);
        std::printf("ee-event-rand: rule %d broken, noticed in %u of 40 programs\n", rule, noticed);
        Check(noticed > 0, rule == 3 ? "ee-event-rand notices a wrong pc in a skipped loop" :
                                       "ee-event-rand notices a lost interrupt");
    }
}
} // namespace eeeventrand

#endif
