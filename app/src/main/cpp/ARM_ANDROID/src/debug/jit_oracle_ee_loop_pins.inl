// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-loop-pins: small loops that change the registers of kEePins, against the interpreter.
// Such a loop carries them around in their host registers. A register that becomes a constant inside of the loop and is
// written again afterwards was stored on the way back to the start only, so the code behind the loop found an old value in
// memory. Call of Duty: Finest Hour looks up its streams with a loop like that and crashed while it loaded a level; that
// loop is here as it is. The others are random, with constants much more often than in ee-pins.
// Included from jit_oracle.cpp's anonymous namespace, after ee-pins.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
namespace eelooppins
{
using namespace eepins;
using eepins::S7;

constexpr u32 A2 = 6, A3 = 7, T2 = 10, T6 = 14;
constexpr u32 kResults = kData + kDataWords * 4 + 128;

static Generated Start(std::mt19937& rng, bool random_data)
{
    Generated g;
    Program& p = g.p;
    const Program handlers = eeretrand::Build(1);
    for (const auto& [address, word] : handlers.words)
    {
        if ((address >= kHandlers && address < kHandlersEnd) || address == kHalt || address == kHalt + 4)
        {
            const u32 op = word >> 16 == 0xaf5f ? 63u : word >> 16 == 0x8f5f ? 55u : word >> 26; // $ra as 64 bits
            p.words.emplace_back(address, op << 26 | (word & 0x3ffffff));
        }
    }
    for (u32 i = 0; i < kDataWords; ++i)
        p.words.emplace_back(kData + i * 4, random_data ? static_cast<u32>(rng()) : 0);
    p.words.emplace_back(kIrqCount, 0);
    p.words.emplace_back(kFlag, 0);
    p.At(kMain);
    return g;
}

static void End(Program& p)
{
    p.Op(J(kHalt));
    p.Op(0);
    if (p.pc > kFar)
        std::abort();
}

// The loop of the game: entries of 0x44 bytes are searched for an id, $a0 is where the last one was.
static Generated BuildSearch(u32 found)
{
    std::mt19937 rng(1);
    Generated g = Start(rng, false);
    Program& p = g.p;
    constexpr u32 kEntries = kData + 0x400, kHead = kData + 0x200;
    p.words.emplace_back(kHead, 8); // how many
    p.words.emplace_back(kHead + 4, kEntries);
    for (u32 i = 0; i < 8; ++i)
        p.words.emplace_back(kEntries + i * 0x44, 0xa0000100 + i);
    p.words.emplace_back(kData + 8, 0x100 + found);
    p.Li(T0, kData);
    p.Li(T1, kHead);
    p.Li(T2, kHead);
    p.Op(Addiu(A0, 0, 0x777));
    p.Op(Addiu(A3, 0, 0));
    p.Op(J(kBody));
    p.Op(0);

    p.At(kBody);
    p.Op(Lw(V0, 0, T1));
    p.Op(R(A3, V0, V0, 0, 0x2a)); // SLT
    p.Op(I(4, V0, 0, 15)); // BEQ out of the loop
    p.Op(I(15, 0, V0, kHead >> 16)); // LUI
    p.Op(Addiu(A0, 0, 0x44));
    p.Op(R(A3, A0, A0, 0, 24)); // MULT
    p.Op(Lw(A1, static_cast<s32>(kHead + 4 & 0xffff), V0));
    p.Op(I(15, 0, V1, 0xfff));
    p.Op(Lw(A2, 8, T0));
    p.Op(I(13, V1, V1, 0xffff)); // ORI
    p.Op(R(A0, A1, A0, 0, 0x21)); // ADDU
    p.Op(Lw(V0, 0, A0));
    p.Op(R(V0, V1, V0, 0, 0x24)); // AND
    p.Op(I(5, V0, A2, -14)); // BNE
    p.Op(Addiu(A3, A3, 1));
    p.Op(Addiu(A1, A0, 4));
    p.Op(R(A0, 0, S4, 0, 0x2d));
    p.Op(0);
    End(p);
    return g;
}

static Generated BuildLoops(u32 seed)
{
    std::mt19937 rng(seed * 7907 + static_cast<u32>(StressSalt() >> 32));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    Generated g = Start(rng, true);
    Program& p = g.p;

    constexpr u32 others[] = {T0, T1, A2, A3, S4, S5};
    const auto any = [&]() { return rnd(4) ? kPinned[rnd(9)] : others[rnd(std::size(others))]; };
    const auto offset = [&](u32 size) { return static_cast<s32>(rnd(kDataWords * 4 / size) * size); };
    const auto constant = [&](u32 d) {
        switch (rnd(4))
        {
            case 0: p.Op(I(15, 0, d, static_cast<s32>(rnd(0x10000)))); break; // LUI
            case 1: p.Li(d, rng()); break;
            case 2: p.Op(R(0, 0, d, 0, 0x2d)); break; // DADDU
            default: p.Op(Addiu(d, 0, static_cast<s32>(rnd(0x10000)))); break;
        }
    };
    const auto change = [&](u32 d, u32 a, u32 b) {
        switch (rnd(9))
        {
            case 0: p.Op(Addiu(d, a, static_cast<s32>(rnd(0x10000)))); break;
            case 1: p.Op(R(a, b, d, 0, 0x21)); break; // ADDU
            case 2: p.Op(R(a, b, d, 0, 0x2d)); break; // DADDU
            case 3: p.Op(R(a, b, d, 0, 0x26)); break; // XOR
            case 4: p.Op(R(0, a, d, rnd(32), rnd(2) ? 0 : 0x3c)); break; // SLL, DSLL32
            case 5: p.Op(R(a, b, d, 0, 0x2a + rnd(2))); break; // SLT, SLTU
            case 6: p.Op(R(a, b, d, 0, 24)); break; // MULT
            case 7: p.Op(R(a, b, d, 0, 10 + rnd(2))); break; // MOVZ, MOVN
            default: p.Op(Lw(d, offset(4), T7)); break;
        }
    };

    p.Li(T7, kData);
    p.Li(T6, kResults);
    p.Op(Addiu(S7, 0, 3));
    for (const u32 reg : std::initializer_list<u32>{SP, S0, A0, V0, RA, V1, A1, S1, S2_, T0, T1, A2, A3, S4, S5})
        p.Op(I(55, T7, reg, offset(8))); // LD
    p.Op(J(kBody));
    p.Op(0);

    p.At(kBody);
    for (u32 pieces = 3 + rnd(4); pieces; --pieces)
    {
        const u32 counter = rnd(2) ? T2 : kPinned[rnd(9)];
        const auto out = [&]() {
            u32 reg = any();
            while (reg == counter)
                reg = any();
            return reg;
        };
        p.Op(Addiu(counter, 0, static_cast<s32>(1 + rnd(12))));
        p.Op(J(p.pc + 8)); // the loop has a block of its own
        p.Op(0);
        const u32 loop = p.pc;
        size_t leave = 0;
        u32 leave_pc = 0;
        for (u32 n = 1 + rnd(3); n; --n)
        {
            const u32 d = out();
            if (rnd(3) == 0)
                change(out(), any(), any());
            if (rnd(4))
                constant(d);
            if (rnd(4) == 0)
                p.Op(Sw(any(), offset(4), T7));
            if (!leave && rnd(4) == 0) // a way out of the middle
            {
                leave_pc = p.pc;
                leave = p.words.size();
                p.Op(0);
                p.Op(rnd(2) ? Addiu(out(), any(), static_cast<s32>(rnd(99))) : 0);
            }
            if (rnd(5))
                change(d, rnd(2) ? d : any(), rnd(2) ? d : any());
        }
        p.Op(Addiu(counter, counter, -1));
        const s32 back = static_cast<s32>(loop - p.pc - 4) / 4;
        switch (rnd(4))
        {
            case 0: p.Op(I(7, counter, 0, back)); break; // BGTZ
            case 1: p.Op(I(21, counter, 0, back)); break; // BNEL
            default: p.Op(I(5, counter, 0, back)); break; // BNE
        }
        if (const u32 slot = rnd(4); slot == 0)
            p.Op(0);
        else if (slot == 1)
            change(out(), any(), any());
        else
            p.Op(Addiu(out(), any(), static_cast<s32>(rnd(99))));
        if (leave)
            p.words[leave].second = I(4 + rnd(2), any(), rnd(2) ? any() : 0, static_cast<s32>(p.pc - leave_pc - 4) / 4);
        // What comes out of the loop is used at once, and kept.
        const u32 from = any();
        p.Op(R(from, any(), out(), 0, 0x2d));
        for (const u32 reg : kPinned)
        {
            if (rnd(2))
                p.Op(I(63, T6, reg, static_cast<s32>(rnd(16) * 8))); // SD
        }
    }
    p.Op(Addiu(S7, S7, -1));
    p.Op(I(4, S7, 0, 3));
    p.Op(0);
    p.Op(J(kBody));
    p.Op(0);
    End(p);
    return g;
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const char* const text = std::getenv("LOOPS_N");
    const u32 programs = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 400;
    s_maxEvents = 40000;
    u32 bad = 0;
    u64 loops[std::size(kPinCounts)] = {};
    for (size_t round = 0; round < std::size(kPinCounts); ++round)
    {
        const int pins = kPinCounts[round];
        EmuCoreXOracleSetEePins(pins);
        EmuCoreXOracleResetEeSelfLoopStats();
        u32 wrong = 0;
        for (u32 found = 0; found < 9; ++found) // 8: not there
        {
            if (!RunProgram(BuildSearch(found), found, 0, wrong == 0))
                ++wrong;
        }
        char name[96];
        std::snprintf(name, sizeof(name), "ee-loop-pins finds the stream of Finest Hour, %d registers pinned", pins);
        Check(wrong == 0, name);
        u64 blocks = 0, carried = 0, backedges = 0;
        EmuCoreXOracleGetEeSelfLoopStats(&blocks, &carried, &backedges);
        Check(backedges > 0, "ee-loop-pins: the loop of Finest Hour keeps its registers");

        EmuCoreXOracleResetEeSelfLoopStats();
        u32 differ = 0;
        for (u32 seed = 1; seed <= programs && differ < 3; ++seed)
        {
            const Generated g = BuildLoops(seed);
            if (!RunProgram(g, seed, 0, true))
            {
                ++differ;
                std::printf("  with %d registers pinned\n", pins);
                if (++bad == 1 && s_referenceEnded)
                    Shrink(g, seed);
            }
        }
        EmuCoreXOracleGetEeSelfLoopStats(&blocks, &carried, &loops[round]);
    }
    EmuCoreXOracleSetEePins(-1);
    s_maxEvents = kMaxEvents;
    std::printf("ee-loop-pins: %u programs, loops that keep registers", programs);
    for (const u64 n : loops)
        std::printf(" %llu", static_cast<unsigned long long>(n));
    std::printf("\n");
    Check(bad == 0, "ee-loop-pins programs end like in the interpreter");
    Check(bad != 0 || *std::min_element(std::begin(loops), std::end(loops)) > programs, "ee-loop-pins has loops that carry registers around");
}
} // namespace eelooppins
#endif
