// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-pins: the guest registers that keep one host register through all blocks (kEePins), against the interpreter.
// Random programs that read and change the pinned registers in every way the recompiler knows: constants, 32 and 64
// bits, 128 bits, unaligned loads, multiplication, FPU and VU0 transfers, counters of loops, addresses. Between them
// are all ways out of a block, and the events of ee-event-rand. Every program runs with none to all of the registers
// pinned. In the tests every block also spoils the memory of the pins when it is entered.
// Included from jit_oracle.cpp's anonymous namespace, after ee-event-rand.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
#include "jit_oracle_fork.h"

namespace eepins
{
using namespace eeeventrand;

enum : u32 { V0 = 2, V1 = 3, T7 = 15, S2_ = 18, S7 = 23, T8 = 24 };
constexpr u32 kPinned[9] = {SP, S0, A0, V0, RA, V1, A1, S1, S2_}; // in the order of kEePins
constexpr int kPinCounts[] = {0, 1, 2, 3, 4, 5, 7, 9};
constexpr u32 kSaved = kData + kDataWords * 4 + 64; // where the functions keep $ra; nothing else is written there
constexpr u32 kDevice = 0x1000e020; // D_PCR: reading it calls C++ code in the middle of a block

enum Way : u32
{
    kStraightCode, kExits, kExitsLikely, kLoop, kLoopWide, kCount, kCall, kCallReg, kInterrupts, kTrap, kSplit, kWays
};
static const char* const kWayNames[kWays] = {"straight code", "exits", "likely exits", "loop", "loop with unaligned loads",
    "timeout loop", "call", "call through a register", "EI/DI", "trap", "split block"};

static std::array<u64, kWays> s_ways;
static u64 s_traps;

static Generated BuildPins(u32 seed)
{
    std::mt19937 rng(seed * 104729 + static_cast<u32>(StressSalt() >> 32));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    Generated g;
    Program& p = g.p;
    const Program handlers = eeretrand::Build(1);
    for (const auto& [address, word] : handlers.words)
    {
        if ((address >= kHandlers && address < kHandlersEnd) || address == kHalt || address == kHalt + 4)
        {
            // They keep $ra in memory as 32 bits, but here it may hold any 64.
            const u32 op = word >> 16 == 0xaf5f ? 63u : word >> 16 == 0x8f5f ? 55u : word >> 26; // SW, LW -> SD, LD
            p.words.emplace_back(address, op << 26 | (word & 0x3ffffff));
        }
    }
    for (u32 i = 0; i < kDataWords; ++i)
        p.words.emplace_back(kData + i * 4, rng());
    p.words.emplace_back(kSaved + 8, kDevice);
    p.words.emplace_back(kIrqCount, 0);
    p.words.emplace_back(kFlag, 0);
    p.At(kTrapHandler);
    p.Op(0x40000000 | K0 << 16 | 14 << 11); // MFC0 EPC
    p.Op(Addiu(K0, K0, 4));
    p.Op(0x40800000 | K0 << 16 | 14 << 11); // MTC0 EPC
    p.Op(Addiu(SP, SP, 16));
    p.Op(Xori(V0, V0, 0x155));
    p.Op(0x42000018); // ERET
    p.Op(0);

    constexpr u32 others[] = {T0, T1, S4, S5, T8};
    u32 kept = 0; // a register the code must not change: the counter of a loop
    const auto any = [&]() { return rnd(10) < 7 ? kPinned[rnd(9)] : others[rnd(std::size(others))]; };
    const auto out = [&]() {
        for (;;)
        {
            const u32 reg = any();
            if (reg != kept)
                return reg;
        }
    };
    const auto offset = [&](u32 size) { return static_cast<s32>(rnd(kDataWords * 4 / size) * size); };

    const auto op = [&]() {
        const u32 a = any(), b = any(), d = out();
        switch (rnd(25))
        {
            case 0: p.Op(Addiu(d, a, static_cast<s32>(rnd(0x10000)))); break;
            case 1: p.Op(R(a, b, d, 0, 0x21)); break; // ADDU
            case 2: p.Op(R(a, b, d, 0, 0x2d)); break; // DADDU
            case 3: p.Op(R(a, b, d, 0, 0x26)); break; // XOR
            case 4: p.Op(R(0, a, d, rnd(32), 0x3c)); break; // DSLL32
            case 5: p.Op(R(0, a, d, rnd(32), 3)); break; // SRA
            case 6: p.Op(R(a, b, d, 0, 0x2a + rnd(2))); break; // SLT, SLTU
            case 7: p.Op(R(a, b, d, 0, 10 + rnd(2))); break; // MOVZ, MOVN
            case 8: p.Li(d, rng()); break;
            case 9: p.Op(Addiu(d, 0, rnd(3) ? static_cast<s32>(rnd(0x10000)) : -1)); break;
            case 10: p.Op(R(a, 0, d, 0, 0x2d)); break; // MOVE
            case 11: p.Op(Lw(d, offset(4), T7)); break;
            case 12: p.Op(I(55, T7, d, offset(8))); break; // LD
            case 13: p.Op(I(30, T7, d, offset(16))); break; // LQ
            case 14: p.Op(Sw(a, offset(4), T7)); break;
            case 15: p.Op(I(63, T7, a, offset(8))); break; // SD
            case 16: p.Op(I(31, T7, a, offset(16))); break; // SQ
            case 17: p.Op(28u << 26 | R(a, b, d, 0, 8)); break; // PADDW
            case 18: p.Op(28u << 26 | R(a, b, d, 14, 0x09 + 0x20 * rnd(2))); break; // PCPYLD, PCPYUD
            case 19: // MULT, MADD, MFLO, MFHI
                p.Op(rnd(2) ? R(a, b, d, 0, 24) : 28u << 26 | R(a, b, d, 0, 0));
                p.Op(R(0, 0, out(), 0, rnd(2) ? 16 : 18));
                break;
            case 20: // unaligned: LWL, LWR, LDL, LDR, SDL, SDR, SWL, SWR
            {
                static constexpr u32 ops[] = {34, 38, 26, 27, 44, 45, 42, 46};
                const u32 which = ops[rnd(8)];
                p.Op(I(which, T7, d, offset(1) & 0xf7));
                break;
            }
            case 21: // MTC1, MFC1
                p.Op(0x44800000 | a << 16 | 3 << 11);
                p.Op(0x44000000 | d << 16 | 3 << 11);
                break;
            case 22: // QMTC2, QMFC2
                p.Op(0x48a00000 | a << 16 | 5 << 11);
                p.Op(0x48200000 | out() << 16 | 5 << 11);
                break;
            case 23: // a device register, at an address that the block knows or not
                if (rnd(2))
                    p.Li(d, kDevice);
                else
                    p.Op(Lw(d, kSaved + 8 - kData, T7));
                p.Op(Lw(out(), 0, d));
                break;
            default: // as an address
                p.Op(R(T7, 0, d, 0, 0x2d));
                p.Op(rnd(2) ? Lw(out(), offset(4), d) : Sw(b, offset(4), d));
                break;
        }
    };
    const auto ops = [&](u32 n) {
        while (n--)
            op();
    };
    const auto slot = [&]() {
        // Unaligned loads and stores need the most registers; a jump through a register holds one more meanwhile.
        static constexpr u32 wide[] = {34, 38, 26, 27, 42, 46, 44, 45};
        if (rnd(6) == 0)
            p.Op(I(wide[rnd(8)], T7, out(), offset(1) & 0xf7));
        else
            p.Op(rnd(3) ? Addiu(out(), any(), static_cast<s32>(rnd(99))) : 0);
    };

    p.At(kMain);
    p.Li(T7, kData);
    p.Op(Addiu(S7, 0, static_cast<s32>(3 + rnd(9))));
    for (const u32 reg : std::initializer_list<u32>{SP, S0, A0, V0, T0, T1, V1, A1, S1, S2_, S4, S5, T8, RA})
        p.Op(I(30, T7, reg, offset(16)));
    p.Op(J(kBody));
    p.Op(0);

    // Functions, called from the body: a plain one, one that calls another and gets $ra back from memory right before the
    // return or in its slot, one that returns through another register, and one that changes $ra behind the jump.
    kept = RA;
    const u32 leaf = kFar;
    p.At(leaf);
    ops(rnd(7));
    p.Op(Jr(RA));
    slot();
    const u32 outer = p.pc;
    p.Op(R(0, RA, S6, 0, 0x25)); // OR
    p.Op(I(63, T7, RA, kSaved - kData)); // SD
    p.Op(Jal(leaf));
    slot();
    kept = 0;
    ops(rnd(4)); // $ra is free here
    kept = RA;
    p.Op(I(55, T7, RA, kSaved - kData)); // LD
    ops(rnd(3));
    p.Op(Jr(RA));
    if (rnd(2))
        slot();
    else
        p.Op(rnd(2) ? I(55, T7, RA, offset(8)) : Addiu(RA, RA, static_cast<s32>(rnd(99))));
    const u32 through = p.pc;
    p.Op(R(0, RA, S6, 0, 0x25));
    kept = 0;
    ops(rnd(4));
    p.Op(Jr(S6));
    slot();
    const u32 functions[] = {leaf, outer, through};

    p.At(kBody);
    for (u32 pieces = 6 + rnd(8); pieces; --pieces)
    {
        const u32 way = rnd(kWays);
        ++s_ways[way];
        ops(rnd(4));
        switch (way)
        {
            case kStraightCode:
                ops(4 + rnd(12));
                break;
            case kExits:
            case kExitsLikely:
                for (u32 n = 1 + rnd(3); n; --n)
                {
                    static constexpr u32 branches[] = {4, 5, 6, 7};
                    const u32 which = branches[rnd(4)] + (way == kExitsLikely ? 16 : 0);
                    const u32 branch = p.pc;
                    p.Op(0);
                    const size_t word = p.words.size() - 1;
                    slot();
                    ops(1 + rnd(3));
                    p.words[word].second = I(which, any(), which & 2 ? 0 : rnd(2) ? any() : 0, static_cast<s32>(p.pc - branch - 4) / 4);
                }
                break;
            case kLoop:
            case kLoopWide:
            {
                const u32 counter = any();
                p.Op(Addiu(counter, 0, static_cast<s32>(1 + rnd(20))));
                kept = counter;
                const u32 loop = p.pc;
                if (way == kLoopWide)
                    p.Op(I(26 + rnd(2), T7, out(), offset(1) & 0xf7));
                if (rnd(2))
                    ops(1 + rnd(4));
                else
                    p.Op(R(any(), any(), out(), 0, 0x21));
                p.Op(Addiu(counter, counter, -1));
                p.Op(I(rnd(3) ? 5 : 21, counter, 0, static_cast<s32>(loop - p.pc - 4) / 4));
                slot();
                kept = 0;
                break;
            }
            case kCount:
            {
                const u32 counter = any(), nops = rnd(5);
                p.Op(Addiu(counter, 0, static_cast<s32>(1 + rnd(300))));
                p.Op(Addiu(counter, counter, -1));
                for (u32 n = 0; n < nops; ++n)
                    p.Op(0);
                p.Op(I(5, counter, 0, -static_cast<s32>(nops + 2)));
                p.Op(0);
                break;
            }
            case kCall:
                p.Op(Jal(functions[rnd(3)]));
                kept = RA; // else the function returns to anywhere
                slot();
                kept = 0;
                break;
            case kCallReg:
            {
                u32 target = any();
                while (target == RA)
                    target = any();
                p.Li(target, functions[rnd(3)]);
                p.Op(Jalr(target));
                kept = RA;
                slot();
                kept = 0;
                break;
            }
            case kInterrupts:
                p.Op(rnd(2) ? 0x42000038 : 0x42000039);
                break;
            case kTrap: // the exception leaves from the middle of a block; its handler changes $sp and $v0
            {
                const u32 reg = any();
                const bool taken = rnd(2);
                s_traps += taken;
                p.Op(R(reg, reg, 0, 0, taken ? 0x34 : 0x36)); // TEQ, TNE
                break;
            }
            default: // a block that ends because another one starts in the middle
            {
                const u32 jump = p.pc;
                p.Op(I(4, any(), rnd(2) ? any() : 0, 4));
                slot();
                ops(1);
                while (p.pc < jump + 20)
                    p.Op(0);
                ops(3);
                break;
            }
        }
    }
    p.Op(Addiu(S7, S7, -1));
    p.Op(I(4, S7, 0, 3));
    p.Op(0);
    p.Op(J(kBody));
    p.Op(0);
    p.Op(J(kHalt));
    p.Op(0);
    if (p.pc > kFar)
        std::abort();
    return g;
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const char* const text = std::getenv("PINS_N");
    const u32 programs = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 800;
    s_ways = {};
    s_traps = 0;
    s_maxEvents = 40000; // the broken ones below may well run away
    s_clears = s_resets = s_released = 0;
    u32 bad = 0;
    std::array<u64, std::size(kPinCounts)> loops{};
    for (u32 seed = 1; seed <= programs && bad < 5; ++seed)
    {
        const Generated g = BuildPins(seed);
        for (size_t round = 0; round < loops.size() && bad < 5; ++round)
        {
            const int pins = kPinCounts[round];
            EmuCoreXOracleSetEePins(pins);
            const u64 before = EmuCoreXOracleGetEePinChecks();
            EmuCoreXOracleResetEeSelfLoopStats();
            const bool same = RunProgram(g, seed, 0, true);
            u64 loop_blocks = 0, loop_pins = 0, backedges = 0;
            EmuCoreXOracleGetEeSelfLoopStats(&loop_blocks, &loop_pins, &backedges);
            loops[round] += backedges;
            if (!same)
            {
                ++bad;
                std::printf("  with %d registers pinned\n", pins);
                if (bad == 1 && s_referenceEnded)
                    Shrink(g, seed);
            }
            if ((EmuCoreXOracleGetEePinChecks() != before) != (pins != 0))
            {
                ++bad;
                std::printf("DIFF ee-pins seed %u: %d registers pinned, blocks that spoiled them %llu\n", seed, pins,
                    static_cast<unsigned long long>(EmuCoreXOracleGetEePinChecks() - before));
            }
        }
    }
    std::printf("ee-pins: %u programs %zu times, clears %u, resets %u, blocks with spoiled memory %llu\n", programs, loops.size(), s_clears, s_resets,
        static_cast<unsigned long long>(EmuCoreXOracleGetEePinChecks()));
    Check(bad == 0, "ee-pins programs end like in the interpreter");
    bool covered = true;
    for (u32 i = 0; i < kWays; ++i)
    {
        if (s_ways[i] < programs / 4)
            std::printf("  too few: %s, %llu\n", kWayNames[i], static_cast<unsigned long long>(s_ways[i]));
        covered &= s_ways[i] >= programs / 4;
    }
    covered &= s_traps >= programs / 4;
    Check(covered, "ee-pins has every way out of a block");
    std::fflush(stdout);
    std::printf("ee-pins: loops that keep registers");
    for (const u64 n : loops)
        std::printf(" %llu", (unsigned long long)n);
    std::printf("\n");
    Check(*std::min_element(loops.begin(), loops.end()) > programs / 4, "ee-pins has loops that carry registers around");

    // The suite must notice a block that leaves without the pins in order, a skipped loop that forgets its counter's, and
    // C++ code between two blocks that finds old values in memory.
    EmuCoreXOracleSetEePins(-1);
    if (!StressSalt())
        Check(HoldsInChild([&]() { return RunProgram(BuildPins(1), 1, 0, false); }), "ee-pins programs hold in a process of their own");
    for (int rule : {5, 6, 8, 9, 10, 12, 13, 15})
    {
        if (StressSalt())
            break;
        // A wrong $ra leads anywhere, so each program has a process of its own to crash in.
        u32 noticed = 0, tried = 0;
        while (tried < 60 && noticed < 8)
        {
            const u32 seed = ++tried;
            noticed += !HoldsInChild([&]() { return RunProgram(BuildPins(seed), seed, rule, false); });
        }
        std::printf("ee-pins: rule %d broken, noticed in %u of %u programs\n", rule, noticed, tried);
        Check(noticed > 0, rule == 5 ? "ee-pins notices pins that were not settled" : rule == 6 ? "ee-pins notices a stale loop counter" :
                          rule == 8 ? "ee-pins notices a link that is not in its register" :
                          rule == 9 ? "ee-pins notices events that see old registers" :
                          rule == 10 ? "ee-pins notices a new block that drops the registers" :
                          rule == 12 ? "ee-pins notices events that see a wrong target" :
                          rule == 15 ? "ee-pins notices a register that a call has changed" : "ee-pins notices a return with a changed $ra");
    }
    EmuCoreXOracleSetEePins(-1);
    s_maxEvents = kMaxEvents;
}
} // namespace eepins

#endif
