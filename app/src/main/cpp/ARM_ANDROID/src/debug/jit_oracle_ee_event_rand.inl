// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-event-rand: random programs with every kind of block the EE recompiler treats specially, under random events,
// against the interpreter. The programs have loops that keep guest registers in host ones, loops that only count down
// or poll memory, in one block or in several (all skipped by the WaitLoop speedhack), forward exits of superblocks, likely branches, straight
// code across pages, EI/DI, FPU and 128-bit work, and code that rewrites its own page or another one. An event may
// take an interrupt, release a polling loop, clear code or ask for a reset of the code cache. Each time it also looks
// at the guest pc: an interrupt would return there, so it must be an address where the program has a block.
// Included from jit_oracle.cpp's anonymous namespace, after ee-retstack-rand, whose assembler and handlers it uses.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace eeeventrand
{
using namespace eeretrand;

constexpr u32 kBody = kFirst, kFar = kCode + 0x9000, kTimerLeaf = kFar + 0x2000, kTimerLeafSlot = kTimerLeaf + 0x40;
constexpr u32 kFlag = kTable + 0x200, kData = kTable + 0x1000, kDataWords = 64;
enum : u32 { T2 = 10, T3 = 11, S2 = 18, S4 = 20, S5 = 21, S6 = 22, S7 = 23, A0 = 4, A1 = 5 };

enum Piece : u32
{
    kTimeout, kSelfLoop, kSelfLoopLikely, kPoll, kForward, kForwardLikely, kMemory, kPatchNear, kPatchFar, kStatus,
    kStraight, kQuad, kFloat, kEarlyReturn, kWait, kWaitSteps, kCall, kPatchJump, kTimer, kExits, kPieces
};
static const char* const kPieceNames[kPieces] = {"timeout loop", "self loop", "likely self loop", "polling loop",
    "forward exit", "likely forward exit", "memory", "code patched near", "code patched far", "EI/DI", "straight code",
    "128-bit", "FPU", "early return", "wait in several blocks", "wait in two steps", "call", "code patched behind a jump", "function that reads a timer", "exits of every kind"};

struct Generated
{
    Program p;
    std::vector<u32> starts; // sorted addresses at which a block may start
    std::array<u32, kPieces> pieces{};
};

constexpr u32 kTrapHandler = 0x80000180; // where the core goes on a trap
static std::vector<u32> s_starts;
static u32 s_lowest, s_highest, s_badPc, s_released;
static int s_onlyPiece = -1; // programs of nothing else
static bool s_ahead; // ee-blocklist: compile listed blocks between events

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
    p.At(kTimerLeaf);
    p.Op(I(15, 0, T1, 0x1000)); // LUI
    p.Op(Lw(T1, 0x800, T1));
    p.Op(Xori(S0, S0, 0x2222));
    p.Op(Jr(RA));
    p.Op(Addiu(S5, S5, 5));
    p.At(kTimerLeafSlot);
    p.Op(I(15, 0, T1, 0x1000));
    p.Op(Xori(S0, S0, 0x3333));
    p.Op(Jr(RA));
    p.Op(Lw(T1, 0x1000, T1));
    for (u32 n = 0; n < 8; ++n) // where it must not go on
        p.Op(Xori(S0, S0, 0x4444));
    for (u32 i = 0; i < kDataWords; ++i)
        p.words.emplace_back(kData + i * 4, rng());
    p.words.emplace_back(kIrqCount, 0);
    p.words.emplace_back(kFlag, 0);

    // By a J, or by a branch that is always taken
    const auto jump = [&](u32 to) {
        const u32 same = rnd(3) ? 0 : S0;
        p.Op(rnd(2) ? J(to) : I(4, same, same, (static_cast<s32>(to) - static_cast<s32>(p.pc) - 4) / 4));
    };
    p.At(body);
    const u32 count = 5 + rnd(10);
    for (u32 i = 0; i < count; ++i)
    {
        const u32 kind = s_onlyPiece >= 0 ? static_cast<u32>(s_onlyPiece) : rnd(kPieces);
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
            case kCall: // no store in this block, but another one may have rewritten the function
                p.Op(Jal(rnd(2) ? near_leaf : kFar));
                p.Op(Addiu(S7, S7, 1));
                break;
            case kPatchJump: // new code in every turn, on another page, reached by an exit which knows its block
            {
                const u32 there = kFar + 0x4000 + i * 0x20; // not on the page of the function: once written to, that is checked by hand
                p.Li(T0, there);
                p.Li(T1, Xori(S0, S0, rnd(0x4000)));
                p.Op(R(T1, S2, T1, 0, 0x21));
                p.Op(Sw(T1, 0, T0));
                jump(there);
                p.Op(0);
                const u32 next = p.pc;
                p.At(there);
                p.Op(0);
                p.Op(Addiu(S6, S6, 1));
                jump(next);
                p.Op(0);
                p.At(next);
                break;
            }
            case kTimer: // which ends a block in the middle of the function, or in the delay slot of its JR
                p.Op(Jal(rnd(2) ? kTimerLeaf : kTimerLeafSlot));
                p.Op(Addiu(S7, S7, 1));
                p.Op(Addiu(T1, 0, 0)); // the count is not the same in both engines
                break;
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
            case kExits: // of every kind, whose slots write what is read behind them
                for (u32 n = 1 + rnd(4); n; --n)
                {
                    const u32 skipped = 2 + rnd(4), how = rnd(14);
                    p.Op(R(S0, S4, 0, 0, 0x18)); // MULT
                    if (rnd(2))
                    {
                        p.Op(0x44800000 | S4 << 16 | 1 << 11); // MTC1 $s4, $f1
                        p.Op(0x44800000 | S0 << 16 | 2 << 11); // MTC1 $s0, $f2
                        p.Op(0x46800860); // CVT.S.W $f1, $f1
                        p.Op(0x468010a0); // CVT.S.W $f2, $f2
                        p.Op(rnd(4) ? 0x46020834 : 0x46020832); // C.LT.S or C.EQ.S $f1, $f2
                        if (rnd(2))
                            p.Op(R(S5, S0, S5, 0, 0x21));
                        p.Op(I(17, 8, rnd(4), static_cast<s32>(skipped + 1)));
                    }
                    else
                    {
                        p.Op(I(12, S0, T0, 1 << rnd(10)));
                        p.Op(I((rnd(4) ? 20 : 4) + rnd(2), T0, rnd(3) ? 0 : S5, static_cast<s32>(skipped + 1)));
                    }
                    p.Op(how < 2 ? Addiu(S0, 0, static_cast<s32>(rnd(1000))) : how < 4 ? Addiu(S6, 0, 77) : how == 4 ? 0 :
                         how == 5 ? 0x46011080 /* ADD.S $f2, $f2, $f1 */ : how == 6 ? Lw(S5, 4 * static_cast<s32>(rnd(kDataWords)), A0) :
                         how == 7 ? Sw(S0, 4 * static_cast<s32>(rnd(kDataWords)), A0) :
                         how < 10 ? R(S5, S6, 0, 0, 0x18 + rnd(2)) :
                         how == 10 ? Addiu(T0, 0, static_cast<s32>(rnd(2))) : // the branch has read it before
                         how == 11 ? 0x46000030 /* C.F.S, for a BC1 too */ :
                         how == 12 ? 0x44c0f800 | S6 << 16 /* CTC1 $s6, $31 */ : 0x46011034 /* C.LT.S $f2, $f1 */);
                    for (u32 k = 0; k < skipped; ++k)
                        p.Op(k & 1 ? R(S0, S6, S0, 0, 0x26) : Addiu(S6, S6, static_cast<s32>(3 + k)));
                    p.Op(0x44000000 | T1 << 16 | 2 << 11); // MFC1 $t1, $f2
                    p.Op(R(S5, T1, S5, 0, 0x26));
                    p.Op(R(0, 0, T1, 0, rnd(2) ? 0x12 : 0x10)); // MFLO, MFHI
                    p.Op(R(S5, T1, S5, 0, 0x26));
                    p.Op(0x4440f800 | T1 << 16); // CFC1 $t1, $31
                    p.Op(R(0, T1, T1, 23, 0x02)); // SRL
                    p.Op(I(12, T1, T1, 1)); // the condition
                    p.Op(R(S5, T1, S5, 0, 0x21));
                    p.Op(R(S5, T0, S5, 0, 0x21));
                }
                break;
            case kWait: // some exits forward, perhaps a call, and a way back that the flag closes
            {
                p.Li(T0, kFlag);
                p.Op(Sw(0, 0, T0));
                const u32 loop = p.pc;
                const auto slot = [&]() { return rnd(2) ? 0 : R(T1, S4, T3, 0, 0x25 + rnd(2)); };
                p.Op(Lw(T1, 0, T0));
                if (rnd(2))
                {
                    p.Op(Jal(p.pc + 16));
                    p.Op(slot());
                    jump(p.pc + 8 + 4 * 12);
                    p.Op(0);
                    for (u32 n = 0; n < 10; ++n)
                        p.Op(0);
                    p.Op(Jr(RA));
                    p.Op(slot());
                }
                for (u32 n = rnd(4); n; --n)
                {
                    const u32 over = 1 + rnd(3);
                    p.Op(I(11, T1, T2, static_cast<s32>(rnd(3)))); // SLTIU
                    p.Op(I((rnd(2) ? 20 : 4) + rnd(2), T2, 0, static_cast<s32>(over + 1)));
                    p.Op(slot());
                    for (u32 k = 0; k < over; ++k)
                        p.Op(k & 1 ? Lw(T3, 4 * static_cast<s32>(rnd(4)), A0) : I(13, T1, T3, static_cast<s32>(rnd(0x8000))));
                }
                if (rnd(2))
                    p.Op(I(rnd(2) ? 4 : 20, T1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
                else
                {
                    p.Op(I(5, T1, 0, 3));
                    p.Op(slot());
                    jump(loop);
                }
                p.Op(slot());
                p.Op(Addiu(T2, 0, 0)); // the last turn need not have been the same
                p.Op(Addiu(T3, 0, 0));
                break;
            }
            case kWaitSteps: // the first turn makes the second one leave, so skipping it waits for ever
            {
                p.Op(Addiu(T1, 0, 0));
                const u32 loop = p.pc;
                p.Op(I(5, T1, 0, 5));
                p.Op(0);
                p.Op(Addiu(T1, 0, static_cast<s32>(1 + rnd(9))));
                p.Op(0);
                jump(loop);
                p.Op(0);
                p.Op(I(4, T1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
                p.Op(0);
                break;
            }
            default: // a call whose function leaves before its end
            {
                const u32 call = p.pc;
                p.Op(Jal(call + 16));
                p.Op(Addiu(S7, S7, 2));
                jump(call + 36);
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
    jump(body);
    p.Op(0);
    if (p.pc != out + 16)
        std::abort();
    p.Op(J(kHalt));
    p.Op(0);
    if (p.pc > kFar)
        std::abort();
    return g;
}

static u32 s_maxEvents = kMaxEvents; // a program that takes more has run away
static void Event()
{
    ++s_events;
    const u32 pc = cpuRegs.pc;
    const bool in_handler = (pc >= kHandlers && pc < kHandlersEnd) || (pc >= kTrapHandler && pc < kTrapHandler + 0x40);
    const bool known = in_handler || pc == kHalt || (pc >= kMain && pc < kMain + 0x60) ||
        std::binary_search(s_starts.begin(), s_starts.end(), pc);
    if (!known)
        s_badPc = pc;
    if (pc == kHalt || !known || s_events > s_maxEvents)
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
    // Like the time to spare of many frames. Blocks are taken once their page has not changed for a while.
    if (s_ahead && Rand(8) == 0)
    {
        for (u32 frame = Rand(2) ? 24 : 3; frame; --frame)
            recCompileListedUntil(GetCPUTicks() + GetTickFrequency() / 10000);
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

static bool s_referenceEnded;

static bool RunProgram(const Generated& g, u32 seed, int break_rule, bool print)
{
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
    s_referenceEnded = ref.pc == kHalt || ref.pc == kHalt + 4;
    if (!s_referenceEnded)
    {
        std::printf("DIFF seed %u: the interpreter does not end, pc=%08x\n", seed, ref.pc);
        return false;
    }

    // Writing the programs over each other makes their pages manually checked ones, where loops keep nothing in registers.
    // Two of three programs start with fresh pages.
    if (seed % 3 != 0)
        mmap_ResetBlockTracking();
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

    const bool ok = jit.pc == kHalt && s_badPc == 0 && jit.irqs == s_irqs && s_events <= s_maxEvents &&
        std::memcmp(jit.gpr.data(), ref.gpr.data(), sizeof(ref.gpr)) == 0 && jit.data == ref.data;
    if (!ok && print)
    {
        std::printf("DIFF seed %u: pc=%08x wrong event pc=%08x events=%u interrupts=%u taken=%u memory %s\n",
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

// Prints the instructions a program that fails cannot do without.
static void Shrink(Generated g, u32 seed)
{
    for (bool again = true; again;)
    {
        again = false;
        for (size_t i = g.p.words.size(); i-- > 0;)
        {
            auto& [address, word] = g.p.words[i];
            if (word == 0 || address < kMain || address == kHalt || (address >= kHandlers && address < kHandlersEnd))
                continue;
            const u32 old = std::exchange(word, 0);
            if (RunProgram(g, seed, 0, false) || !s_referenceEnded)
                word = old;
            else
                again = true;
        }
    }
    RunProgram(g, seed, 0, true);
    for (const auto& [address, word] : g.p.words)
    {
        if (word)
            std::printf("  left %08x: %08x\n", address, word);
    }
}

static bool RunOne(u32 seed, int break_rule, bool print, std::array<u64, kPieces>* pieces)
{
    const Generated g = Build(seed);
    if (pieces)
    {
        for (u32 i = 0; i < kPieces; ++i)
            (*pieces)[i] += g.pieces[i];
    }
    return RunProgram(g, seed, break_rule, print);
}

// The turn of a wait loop is taken by an interpreter of its own: every instruction it knows, with awkward values, against
// the big one. Then branches and calls, taken and not.
static void RunTurns()
{
    constexpr u32 kStart = kFirst + 0x2000;
    static constexpr u32 kSpecial[] = {0, 2, 3, 4, 6, 7, 20, 22, 23, 33, 35, 36, 37, 38, 39, 42, 43, 45, 47, 56, 58, 59, 60, 62, 63};
    static constexpr u32 kImmediate[] = {9, 10, 11, 12, 13, 14, 15, 25};
    static constexpr u32 kLoad[] = {32, 33, 35, 36, 37, 39, 55};
    static constexpr u64 kValues[] = {0, 1, 31, 32, 63, 0x7fffffff, 0x80000000, 0xffffffff, 0xffffffff80000000, 0x100000000,
        0x8000000000000000, 0x7fffffffffffffff, ~0ull};
    std::mt19937 rng(77 + static_cast<u32>(StressSalt()));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    u32 bad = 0, back = 0, jumped = 0;
    for (u32 round = 0; round < 20000 && bad < 5; ++round)
    {
        Program p;
        p.At(kStart);
        const auto plain = [&]() -> u32 {
            const u32 rs = rnd(8) + 8, rt = rnd(8) + 8, rd = rnd(9) ? rnd(8) + 8 : 0;
            switch (rnd(4))
            {
                case 0: return I(kLoad[rnd(std::size(kLoad))], A0, rd, static_cast<s32>(rnd(kDataWords / 2) * 8));
                case 1: return I(kImmediate[rnd(std::size(kImmediate))], rs, rd, static_cast<s32>(rng()));
                default:
                {
                    const u32 fn = kSpecial[rnd(std::size(kSpecial))];
                    const bool by_amount = fn < 4 || fn >= 56;
                    return R(by_amount ? 0 : rs, rt, rd, by_amount ? rnd(32) : 0, fn);
                }
            }
        };
        const u32 pieces = 1 + rnd(4);
        for (u32 i = 0; i < pieces; ++i)
        {
            for (u32 n = rnd(6); n; --n)
                p.Op(plain());
            for (u32 n = rnd(3) ? 0 : rnd(9); n; --n)
                p.Op(0);
            const u32 rs = rnd(8) + 8, rt = rnd(3) ? rnd(8) + 8 : rs;
            switch (rnd(4))
            {
                case 0: p.Op(I((rnd(2) ? 20 : 4) + rnd(2), rs, rt, 3)); break;
                case 1: p.Op(I((rnd(2) ? 22 : 6) + rnd(2), rs, 0, 3)); break;
                case 2: p.Op(I(1, rs, rnd(4), 3)); break;
                default: p.Op(Jal(p.pc + 16)); break;
            }
            const bool call = p.words.back().second >> 26 == 3;
            p.Op(plain());
            p.Op(call ? J(p.pc + 16) : plain());
            p.Op(call ? 0 : plain());
            p.Op(call ? Jr(RA) : plain());
            p.Op(plain());
        }
        p.Op(J(kStart));
        p.Op(plain());

        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        for (const auto& [address, word] : p.words)
            memWrite32(address, word);
        for (u32 i = 0; i < kDataWords; ++i)
            memWrite32(kData + i * 4, rng());
        u64 regs[32] = {};
        for (u32 i = 8; i < 16; ++i)
            regs[i] = rnd(2) ? kValues[rnd(std::size(kValues))] : (static_cast<u64>(rng()) << 32 | rng());
        regs[A0] = kData;
        for (u32 i = 0; i < 32; ++i)
            cpuRegs.GPR.r[i].UD[0] = regs[i];
        Cpu = &intCpu;
        Cpu->Reset();
        cpuRegs.pc = kStart;
        u32 steps = 0;
        do
            EmuCoreXOracleEESteps(1);
        while (cpuRegs.pc != kStart && ++steps < 200);
        jumped += steps < p.words.size() - 4;
        const bool came = EmuCoreXOracleTurnOfWaitLoop(kStart, regs);
        back += came;
        bool same = came && cpuRegs.pc == kStart;
        for (u32 i = 0; i < 32; ++i)
        {
            if (regs[i] == cpuRegs.GPR.r[i].UD[0])
                continue;
            same = false;
            std::printf("  turn %u: r%u %016llx ref %016llx\n", round, i, (unsigned long long)regs[i],
                (unsigned long long)cpuRegs.GPR.r[i].UD[0]);
        }
        if (!same)
        {
            std::printf("DIFF turn %u: came back %d, the interpreter at %08x\n", round, came, cpuRegs.pc);
            ++bad;
        }
    }
    std::printf("ee-event-rand: %u turns came back, %u with a jump\n", back, jumped);
    Check(bad == 0, "a turn of a wait loop ends like in the interpreter");
    Check(jumped > 1000, "turns of wait loops jump");

    // What a wait loop must not do is never taken for one: a store, a register that counts, a way out only.
    const auto is = [&](std::initializer_list<u32> code) {
        u32 at = kStart;
        for (const u32 word : code)
        {
            memWrite32(at, word);
            at += 4;
        }
        return recIsWaitLoop(kStart);
    };
    const u32 skip = I(5, T1, 0, 3), again = J(kStart);
    Check(is({Lw(T1, 0, A0), skip, 0, again, 0}), "a loop that only reads is a wait loop");
    Check(is({Lw(T1, 0, A0), skip, 0, I(20, 0, 0, -4), 0}), "a likely way back is one too");
    Check(!is({Lw(T1, 0, A0), skip, 0, again, Sw(T1, 0, A0)}), "a store is no wait");
    Check(!is({Lw(T1, 0, A0), skip, 0, again, Addiu(T2, T2, 1)}), "a counter is no wait");
    Check(!is({Lw(A0, 0, A0), skip, 0, again, 0}), "a walk through a list is no wait");
    Check(!is({Lw(T1, 0, A0), I(17, 8, 0, 3), 0, again, 0}), "a branch on the FPU flag is no wait");
    Check(!is({Lw(T1, 0, A0), skip, 0, J(kStart + 4), 0}), "a loop further on belongs to its own block");
    Check(!is({0x40024800 | T1 << 16, skip, 0, again, 0}), "the cycle counter is no wait");
}

// Turns that are known from the last one against turns that are taken, while registers, memory and code change in between.
// Returns the loops with another answer.
static u32 RunNotes(u32 seed, u32 loops, int rule, u64* known)
{
    constexpr u32 kStart = kFirst + 0x2000;
    static constexpr u32 kSpecial[] = {33, 35, 36, 37, 38, 39, 42, 43, 45, 47};
    static constexpr u32 kLoad[] = {32, 33, 35, 36, 37, 39, 55};
    EmuCoreXOracleTakeWaitLoopNotes();
    u32 wrong = 0;
    for (u32 round = 0; round < loops; ++round)
    {
        std::mt19937 rng(seed + round);
        const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
        u32 inputs = 4; // r8 to r11 stay, r12 and r13 are read once they are written on every way
        const auto plain = [&](u32 rd) -> u32 {
            const u32 rs = 8 + rnd(inputs), rt = 8 + rnd(inputs);
            switch (rnd(4))
            {
                case 0: case 1: return I(kLoad[rnd(std::size(kLoad))], A0, rd, static_cast<s32>(rnd(6) * 8));
                case 2: return I(9 + rnd(6), rs, rd, static_cast<s32>(rng()));
                default: return R(rs, rt, rd, 0, kSpecial[rnd(std::size(kSpecial))]);
            }
        };
        Program p;
        std::vector<u32> places; // of the plain instructions
        const auto add = [&](u32 rd) { places.push_back(p.pc); p.Op(plain(rd)); };
        p.At(rnd(4) ? kStart : kStart + 0x1000 - 4 * (1 + rnd(12))); // over the end of a page as well
        const u32 start = p.pc;
        add(12);
        add(13);
        inputs = 6;
        for (u32 pieces = 1 + rnd(4); pieces; --pieces)
        {
            for (u32 n = rnd(3); n; --n)
                add(14 + rnd(2));
            for (u32 n = rnd(3) ? 0 : rnd(rnd(4) ? 20 : 400); n; --n)
            {
                if (rnd(16) == 0) places.push_back(p.pc);
                p.Op(0);
            }
            p.Op(I((rnd(2) ? 20 : 4) + rnd(2), 8 + rnd(6), rnd(2) ? 8 + rnd(6) : 0, 3));
            for (u32 n = 0; n < 4; ++n)
                add(14 + rnd(2));
        }
        p.Op(J(start));
        add(14 + rnd(2));

        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        for (const auto& [address, word] : p.words)
            memWrite32(address, word);
        for (u32 i = 0; i < 12; ++i)
            memWrite32(kData + i * 4, rnd(2) ? rnd(3) : rng());
        for (u32 i = 8; i < 16; ++i)
            cpuRegs.GPR.r[i].UD[0] = rnd(2) ? rnd(3) : (static_cast<u64>(rng()) << 32 | rng());
        cpuRegs.GPR.r[A0].UD[0] = kData;
        recForgetWaitLoops();
        EeWaitLoop* const noted = recNewWaitLoop(start);
        EeWaitLoop* const taken = recNewWaitLoop(start);
        bool bad = false;
        for (u32 step = 0; step < 24 && !bad; ++step)
        {
            const auto before = cpuRegs.GPR;
            EmuCoreXOracleSetWaitLoopBreak(6);
            const u32 expected = recTurnOfWaitLoop(taken);
            EmuCoreXOracleSetWaitLoopBreak(rule);
            const u32 answer = recTurnOfWaitLoop(noted);
            EmuCoreXOracleSetWaitLoopBreak(0);
            bad = answer != expected || noted->misses != taken->misses || noted->pause != taken->pause ||
                  std::memcmp(&before, &cpuRegs.GPR, sizeof(before)) != 0;
            if (!expected) // the guest takes the turn
            {
                u64 regs[32];
                for (u32 i = 0; i < 32; ++i) regs[i] = cpuRegs.GPR.r[i].UD[0];
                EmuCoreXOracleTurnOfWaitLoop(start, regs);
                for (u32 i = 0; i < 32; ++i) cpuRegs.GPR.r[i].UD[0] = regs[i];
            }
            switch (rnd(8))
            {
                case 0: memWrite32(kData + rnd(12) * 4, rnd(2) ? rnd(3) : rng()); break;
                case 1: cpuRegs.GPR.r[8 + rnd(8)].UD[0] = rnd(2) ? rnd(3) : (static_cast<u64>(rng()) << 32 | rng()); break;
                case 2:
                {
                    const u32 which = rnd(static_cast<u32>(places.size()));
                    inputs = which < 2 ? 4 : 6;
                    memWrite32(places[which], plain(which < 2 ? 12 + which : 14 + rnd(2)));
                    break;
                }
                default: break;
            }
        }
        wrong += bad;
        if (bad && !rule)
            std::printf("DIFF note of a wait loop, seed %u\n", seed + round);
    }
    recForgetWaitLoops();
    *known = EmuCoreXOracleTakeWaitLoopNotes();
    return wrong;
}

// Loops that end by themselves, with every event far away: skipping one of them by mistake skips it again and again.
// Every loop has a block of its own from its first turn on (so no block goes on behind a jump), and nothing changes between its end and an instruction
// that no wait loop has.
static bool StepsEnd()
{
    Program p;
    p.At(kMain);
    for (u32 i = 0; i < 20; ++i)
    {
        p.Op(Addiu(T1, 0, 0));
        p.Op(J(p.pc + 8));
        p.Op(0);
        const u32 loop = p.pc;
        p.Op(I(5, T1, 0, 5));
        p.Op(0);
        p.Op(Addiu(T1, 0, 1));
        p.Op(0);
        p.Op(J(loop));
        p.Op(0);
        p.Op(I(4, T1, 0, static_cast<s32>(loop - p.pc - 4) / 4));
        p.Op(0);
        p.Op(0x44800000 | 1 << 11); // MTC1 $zero, $f1
        p.Op(Addiu(S0, S0, 1));
    }
    const u32 end = p.pc;
    p.Op(0x1000ffff);
    p.Op(0);
    EmuCoreXOracleSetTailInsts(0);
    static u32 s_end;
    s_end = end;
    mmap_ResetBlockTracking();
    Load(p);
    s_events = 0;
    const bool saved = EmuConfig.Speedhacks.WaitLoop;
    EmuConfig.Speedhacks.WaitLoop = true;
    EmuCoreXOracleSetEeEventCallback(+[]() {
        cpuRegs.nextEventCycle = cpuRegs.cycle + 2000;
        if (++s_events > 50 || cpuRegs.pc == s_end)
            EmuCoreXEEForceExitAfterFirstBlock();
    }, 0);
    Cpu = &recCpu;
    Cpu->Reset();
    cpuRegs.nextEventCycle = cpuRegs.cycle + 2000;
    Cpu->Execute();
    EmuCoreXOracleSetEeEventCallback(nullptr, 0);
    EmuConfig.Speedhacks.WaitLoop = saved;
    EmuCoreXOracleSetTailInsts(~0u);
    std::printf("ee-event-rand: loops in steps, %u of 20 ended after %u events\n", cpuRegs.GPR.r[S0].UL[0], s_events);
    return cpuRegs.GPR.r[S0].UL[0] == 20 && s_events < 10;
}

// Code that runs into a block that is there already takes it along up to its branch, and goes when that part is rewritten.
static void RunShared()
{
    constexpr u32 kTail = kFirst + 0x2100, kHead = kTail - 16, kEnd = kTail + 24, kBranchSlot = kFirst + 0x3ffc;
    const auto build = [&](u32 slot) {
        Program p;
        p.At(kMain);
        p.Op(Jal(kTail));
        p.Op(0);
        p.Op(Jal(kHead));
        p.Op(0);
        p.Op(Jal(kBranchSlot - 8)); // its last branch has its delay slot on the next page
        p.Op(0);
        p.Op(0x1000ffff);
        p.Op(0);
        p.At(kHead);
        for (u32 i = 0; i < 4; ++i)
            p.Op(Addiu(S4, S4, 1));
        for (u32 i = 0; i < 4; ++i)
            p.Op(Addiu(S5, S5, 0x10));
        p.Op(Jr(RA));
        p.Op(Addiu(S5, S5, 0x100));
        p.At(kBranchSlot - 8);
        p.Op(Addiu(S6, S6, 1));
        p.Op(Addiu(S6, S6, 1));
        p.Op(Jr(RA));
        p.Op(slot);
        return p;
    };
    const auto run = [&](bool overlap) {
        EmuCoreXOracleSetNoOverlap(!overlap);
        // Taken in, the functions would have no blocks of their own.
        mmap_ResetBlockTracking();
        Load(build(Addiu(S6, S6, 0x40)));
        EmuCoreXOracleSetEeEventCallback(+[]() { EmuCoreXEEForceExitAfterFirstBlock(); }, 0);
        Cpu = &recCpu;
        Cpu->Reset();
        cpuRegs.nextEventCycle = cpuRegs.cycle + 500;
        Cpu->Execute();
        EmuCoreXOracleSetEeEventCallback(nullptr, 0);
        EmuCoreXOracleSetNoOverlap(false);
        return cpuRegs.GPR.r[S4].UL[0] == 4 && cpuRegs.GPR.r[S5].UL[0] == 0x280 && cpuRegs.GPR.r[S6].UL[0] == 0x42;
    };
    static_assert(kEnd == kHead + 40);
    EmuCoreXOracleSetInline(1);
    Check(run(false) && EmuCoreXOracleGetEeBlockSize(kHead) == 4, "blocks end where another one starts");
    Check(run(true) && EmuCoreXOracleGetEeBlockSize(kHead) == 10, "a block takes the rest up to the next branch along");
    Check(EmuCoreXOracleGetEeBlockSize(kTail) == 6, "the block it runs into stays");
    Cpu->Clear(kEnd - 4, 1);
    Check(EmuCoreXOracleGetEeBlockSize(kHead) == 0 && EmuCoreXOracleGetEeBlockSize(kTail) == 0,
        "both go when the shared part is cleared");
    run(true);
    Cpu->Clear(kHead, 1);
    Check(EmuCoreXOracleGetEeBlockSize(kHead) == 0 && EmuCoreXOracleGetEeBlockSize(kTail) == 6,
        "only one goes when its own part is cleared");
    EmuCoreXOracleSetInline(0);
    // Main has called two functions without a branch, and goes on behind the calls.
    run(true);
    Check(EmuCoreXOracleGetEeBlockSize(kMain) == 6, "a block takes the functions it calls in");
    Cpu->Clear(kEnd - 4, 1); // the delay slot of a return
    Check(EmuCoreXOracleGetEeBlockSize(kMain) == 0, "it goes when one of them is cleared");
    EmuCoreXOracleSetInline(1);
    run(true);
    EmuCoreXOracleSetInline(0);
    Check(EmuCoreXOracleGetEeBlockSize(kMain) == 2, "a block ends at a call it does not take in");
    const u32 slot_block = EmuCoreXOracleGetEeBlockSize(kBranchSlot - 8);
    Cpu->Clear(kBranchSlot + 4, 1);
    Check(slot_block == 4 && EmuCoreXOracleGetEeBlockSize(kBranchSlot - 8) == 0, "a block goes when a delay slot on the next page is cleared");
    run(true);
    Cpu->Clear(kBranchSlot + 8, 1);
    Check(EmuCoreXOracleGetEeBlockSize(kBranchSlot - 8) == 4, "it stays when the word behind that is cleared");

    // A block goes on behind its last jump, up to the next branch there.
    constexpr u32 kFrom = kFirst + 0x2200, kThere = kFirst + 0x1e00;
    enum : u32 { ByJ, ByJal, ByB, ByBOfT2 };
    const auto jump = [&](u32 by, bool tails) {
        const bool call = by == ByJal;
        Program p;
        p.At(kMain);
        p.Op(I(15, 0, S0, kFrom >> 16)); // LUI
        p.Op(I(13, S0, S0, kFrom & 0xffff)); // ORI
        p.Op(Jr(S0));
        p.Op(0);
        p.At(kMain + 0x20);
        p.Op(0x1000ffff);
        p.Op(0);
        p.At(kFrom);
        p.Op(Addiu(S4, 0, 3));
        p.Op(call ? Jal(kThere) : by == ByJ ? J(kThere) : I(4, by == ByB ? 0 : T2, by == ByB ? 0 : T2, (static_cast<s32>(kThere) - static_cast<s32>(p.pc) - 4) / 4));
        p.Op(Addiu(S4, S4, 4));
        p.Op(J(kMain + 0x20));
        p.Op(Addiu(S5, S5, 0x100));
        p.At(kThere);
        p.Op(Addiu(S5, S4, 1));
        p.Op(Addiu(S6, RA, 0));
        p.Op(I(4, S5, S4, 4)); // not taken
        p.Op(Addiu(S4, S4, 0x10));
        p.Op(call ? Jr(RA) : J(kMain + 0x20));
        p.Op(Addiu(S4, S4, 0x20));
        mmap_ResetBlockTracking();
        Load(p);
        EmuCoreXOracleSetTailInsts(tails ? ~0u : 0);
        const u64 before = EmuCoreXOracleSetTailInsts(tails ? ~0u : 0);
        EmuCoreXOracleSetEeEventCallback(+[]() { EmuCoreXEEForceExitAfterFirstBlock(); }, 0);
        Cpu = &recCpu;
        Cpu->Reset();
        cpuRegs.nextEventCycle = cpuRegs.cycle + 500;
        Cpu->Execute();
        EmuCoreXOracleSetEeEventCallback(nullptr, 0);
        const u64 made = EmuCoreXOracleSetTailInsts(~0u) - before;
        const bool right = cpuRegs.GPR.r[S4].UL[0] == 0x37 && cpuRegs.GPR.r[S5].UL[0] == (call ? 0x108 : 8) &&
            (!call || cpuRegs.GPR.r[S6].UD[0] == kFrom + 12);
        return right ? static_cast<int>(made) : -1;
    };
    Check(jump(ByJ, false) == 0 && jump(ByJal, false) == 0 && jump(ByB, false) == 0, "blocks end at their jumps when they have to");
    for (const u32 by : {ByB, ByBOfT2})
    {
        Check(jump(by, true) == 1 && EmuCoreXOracleGetEeBlockSize(kFrom) == 3 && EmuCoreXOracleGetEeBlockSize(kThere) == 0,
            by == ByB ? "a block goes on behind a B" : "a block goes on behind a BEQ of a register with itself");
    }
    Check(jump(ByJ, true) == 1 && EmuCoreXOracleGetEeBlockSize(kFrom) == 3, "a block goes on behind a J");
    Check(EmuCoreXOracleGetEeBlockSize(kThere) == 0, "the code there has no block when nothing else comes there");
    Cpu->Clear(kThere + 12, 1); // the delay slot of the branch there
    Check(EmuCoreXOracleGetEeBlockSize(kFrom) == 0, "it goes when the code there is cleared");
    // The block behind the call ends with a J too, but to itself: a loop has a block of its own.
    Check(jump(ByJal, true) == 1, "a block goes on behind a JAL");
    {
        // The code there has to be entered by a BL (over the one jump that its return comes back to), or the CPU guesses the return wrong.
        const void* host = nullptr;
        u32 bytes = 0, calls = 0;
        if (EmuCoreXOracleGetEeCompiledBlock(kFrom, &host, &bytes) && host)
        {
            const u32* const code = static_cast<const u32*>(host);
            for (u32 i = 0; i + 2 < bytes / 4; ++i)
                calls += code[i] == 0x94000002 && code[i + 1] >> 26 == 5 && (code[i + 2] & 0xffc07fff) == 0xa9807bfa;
        }
        Check(calls == 1, "it is entered by a call, so that the return is guessed right");
    }
    Cpu->Clear(kThere + 24, 1);
    Check(EmuCoreXOracleGetEeBlockSize(kFrom) == 3, "it stays when the word behind the end there is cleared");
    Cpu->Clear(kThere + 20, 1); // behind the branch that is passed, the delay slot of the last one
    Check(EmuCoreXOracleGetEeBlockSize(kFrom) == 0, "it goes when the last word there is cleared");
    jump(ByJal, true);
    Cpu->Clear(kThere, 1);
    Check(EmuCoreXOracleGetEeBlockSize(kFrom) == 0, "it goes when the first word there is cleared");
}

// The code for a return comes right behind the call. While the call is under way, an event rewrites that code, or removes the
// caller first.
static bool s_followCallerToo;
static u32 s_followEvents;
static void RunFollowing()
{
    constexpr u32 kFrom = kFirst + 0x2200, kThere = kFirst + 0x1e00, kBack = kFrom + 16;
    const auto run = [&](bool by_register, bool follows, bool caller_too, int rule) {
        Program p;
        p.At(kMain);
        p.Op(J(kFrom));
        p.Op(0);
        p.At(kFrom);
        p.Op(I(15, 0, T1, kThere >> 16)); // LUI
        p.Op(I(13, T1, T1, kThere & 0xffff)); // ORI
        p.Op(by_register ? Jalr(T1) : Jal(kThere));
        p.Op(Addiu(S5, 0, 0));
        p.Op(Addiu(S4, S4, 1)); // kBack, becomes 0x10
        p.Op(0x1000ffff);
        p.Op(0);
        p.At(kThere);
        p.Op(Addiu(T0, 0, 400));
        p.Op(Addiu(S5, S5, 3));
        p.Op(Addiu(T0, T0, -1));
        p.Op(I(5, T0, 0, -3)); // BNE
        p.Op(0);
        p.Op(Jr(RA));
        p.Op(0);
        mmap_ResetBlockTracking();
        Load(p);
        s_followCallerToo = caller_too;
        s_followEvents = 0;
        EmuCoreXOracleSetFollow(follows);
        EmuCoreXOracleSetEeEventCallback(+[]() {
            if (s_followEvents++)
            {
                EmuCoreXEEForceExitAfterFirstBlock();
                return;
            }
            const u32 word = Addiu(S4, S4, 0x10);
            std::memcpy(PSM(kBack), &word, 4);
            if (s_followCallerToo)
                Cpu->Clear(kFrom, 1);
            Cpu->Clear(kBack, 1);
            cpuRegs.nextEventCycle = cpuRegs.cycle + 20000;
        }, rule);
        Cpu = &recCpu;
        Cpu->Reset();
        cpuRegs.nextEventCycle = cpuRegs.cycle + 500;
        Cpu->Execute();
        EmuCoreXOracleSetEeEventCallback(nullptr, 0);
        EmuCoreXOracleSetFollow(true);
        return cpuRegs.GPR.r[S4].UL[0] == 0x10 && cpuRegs.GPR.r[S5].UL[0] == 1200 && s_followEvents == 2;
    };
    for (const bool by_register : {false, true})
    {
        Check(run(by_register, false, false, 0), "a call returns to code rewritten meanwhile, by a jump");
        const u64 before = EmuCoreXOracleSetFollow(true);
        Check(run(by_register, true, false, 0), "a call returns to code rewritten meanwhile, right behind the call");
        Check(EmuCoreXOracleSetFollow(true) != before, by_register ? "code follows a JALR" : "code follows a JAL");
        Check(run(by_register, true, true, 0), "a call returns although its caller is gone");
        Check(!run(by_register, true, false, 14), "the suite notices a return to removed code");
    }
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

    u64 skipped = 0, missed = 0;
    EmuCoreXOracleTakeWaitLoopCounts(&skipped, &missed);
    Check(StepsEnd(), "loops whose first turn makes the second one leave are not taken for waits");
    std::printf("ee-event-rand: waits skipped %llu, not %llu\n", (unsigned long long)skipped, (unsigned long long)missed);
    Check(skipped > programs / 4 && missed > programs / 4, "ee-event-rand skips waits in several blocks");
    RunTurns();
    u64 known = 0;
    const u32 astray = RunNotes(1000 + static_cast<u32>(StressSalt()), 20000, 0, &known);
    std::printf("ee-event-rand: %llu turns of 480000 known from the last one, %u loops wrong\n", (unsigned long long)known, astray);
    Check(astray == 0 && known > 100000, "a turn that is known is the turn that would be taken");
    for (int rule = 3; rule <= 5; ++rule)
        Check(RunNotes(1000, 2000, rule, &known) != 0, "ee-event-rand notices notes without their loads, registers or code");
    RunShared();
    RunFollowing();

    if (StressSalt())
        return;
    for (int rule = 1; rule <= 2; ++rule)
    {
        EmuCoreXOracleSetWaitLoopBreak(rule);
        const bool ended = StepsEnd();
        EmuCoreXOracleSetWaitLoopBreak(0);
        Check(!ended, rule == 1 ? "ee-event-rand notices a wait skipped although it changes registers" :
                                       "ee-event-rand notices a wait skipped although it ends");
    }
    // A block that keeps the old code of a function it has taken in.
    {
        EmuCoreXOracleSetInline(2);
        u32 noticed = 0, seed = 0;
        while (!noticed && ++seed <= 400) // needs a function on another page that is called first and rewritten later
            noticed += !RunOne(seed, 0, false, nullptr);
        EmuCoreXOracleSetInline(0);
        std::printf("ee-event-rand: old code of functions stays, noticed in program %u\n", seed);
        Check(noticed > 0, "ee-event-rand notices old code of a function taken in");
        EmuCoreXOracleSetInline(3);
        noticed = 0;
        for (u32 seed = 1; seed <= 40; ++seed)
            noticed += !RunOne(seed, 0, false, nullptr);
        EmuCoreXOracleSetInline(0);
        std::printf("ee-event-rand: functions taken in behind stores, noticed in %u of 40 programs\n", noticed);
        Check(noticed > 0, "ee-event-rand notices a function taken in before a store changes it");
        const auto notices = [](int rule, const char* what) {
            if (rule == 5)
                EmuCoreXOracleSetHiLoRule(2);
            else
                EmuCoreXOracleSetInline(rule);
            s_onlyPiece = kExits;
            u32 noticed = 0;
            for (u32 seed = 1; seed <= 60; ++seed)
                noticed += !RunOne(seed, 0, rule == 0, nullptr);
            s_onlyPiece = -1;
            EmuCoreXOracleSetHiLoRule(0);
            EmuCoreXOracleSetInline(0);
            std::printf("ee-event-rand: %s, noticed in %u of 60 programs\n", what, noticed);
            return noticed > 0;
        };
        Check(notices(5, "HI and LO written in the slot of a branch count as gone"), "ee-event-rand notices HI and LO lost at an exit");
        Check(notices(6, "slots of likely branches always run"), "ee-event-rand notices a slot that must not run");
        const u64 before = EmuCoreXOracleGetLikelyGuards();
        const bool right = !notices(0, "nothing broken");
        const u64 made = EmuCoreXOracleGetLikelyGuards() - before;
        std::printf("ee-event-rand: %llu likely exits in 60 programs\n", static_cast<unsigned long long>(made));
        Check(right && made > 40, "blocks go on behind likely branches");
        s_onlyPiece = kExits;
        u32 wrong = 0;
        for (u32 seed = 1000; seed < 1600; ++seed)
            wrong += !RunOne(seed, 0, true, nullptr);
        s_onlyPiece = -1;
        Check(wrong == 0, "exits of every kind, 600 programs");
        EmuCoreXOracleSetInline(4);
        noticed = 0;
        for (u32 seed = 1; seed <= 100 && !noticed; ++seed)
            noticed += !RunOne(seed, 0, false, nullptr);
        EmuCoreXOracleSetInline(0);
        Check(noticed > 0, "ee-event-rand notices the wrong address after a timer read at the end of a function");
    }
    // The cycle of the next event a state may bring: the recompiled code counts on one within kEeWaitCycles.
    {
        constexpr u32 W = IopThread::kEeWaitCycles;
        const u32 cycle0 = cpuRegs.cycle, next0 = cpuRegs.nextEventCycle;
        u32 wrong = 0;
        for (const u32 cycle : {0u, 1u, W, 0x7fffffffu, 0x80000000u, 0u - W, 0xffffffffu})
            for (const u32 ahead : {0u, 1u, W - 1, W, W + 1, 0x10000000u, 0x7fffffffu, 0x80000000u, 0u - W, 0xffffffffu})
            {
                cpuRegs.cycle = cycle;
                cpuRegs.nextEventCycle = cycle + ahead;
                cpuLimitNextEvent();
                const bool kept = static_cast<s32>(ahead) <= static_cast<s32>(W); // near enough, or due already
                wrong += cpuRegs.cycle != cycle || cpuRegs.nextEventCycle != (kept ? cycle + ahead : cycle);
            }
        cpuRegs.cycle = cycle0;
        cpuRegs.nextEventCycle = next0;
        Check(wrong == 0, "a loaded state cannot put the next event out of reach");
    }
    // An exit that stays with a block which is gone.
    {
        EmuCoreXOracleSetKeepBranch(true);
        u32 noticed = 0;
        for (u32 seed = 1; seed <= 40; ++seed)
            noticed += !RunOne(seed, 0, false, nullptr);
        EmuCoreXOracleSetKeepBranch(false);
        std::printf("ee-event-rand: exits stay with removed code, noticed in %u of 40 programs\n", noticed);
        Check(noticed > 0, "ee-event-rand notices an exit into removed code");
    }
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
