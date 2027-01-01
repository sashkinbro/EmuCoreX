// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-pressure: unaligned loads and stores while all host registers are taken, against the interpreter.
// SDL and SDR need two host registers that survive a call. With the registers of kEePins in use only two such are left, and
// a block that works with many guest registers keeps some of them there: the address or the value of the store itself, too.
// Included from jit_oracle.cpp's anonymous namespace, after ee-pins.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
namespace eepressure
{
using namespace eepins;
using eepins::S7;

// Every register without a host register of its own, but the base T7 and the counter S7. The handlers use K0 and K1.
constexpr u32 kOthers[] = {1, 6, 7, 8, 9, 10, 11, 12, 13, 14, 19, 20, 21, 22, 24, 25, 30};
constexpr u32 kUnaligned[] = {34, 38, 26, 27, 42, 46, 44, 45, 44, 45, 44, 45}; // LWL, LWR, LDL, LDR, SWL, SWR, and SDL, SDR more often

static Generated Build(u32 seed)
{
    std::mt19937 rng(seed * 7919 + static_cast<u32>(StressSalt() >> 32));
    const auto rnd = [&](u32 n) { return static_cast<u32>(rng() % n); };
    Generated g;
    Program& p = g.p;
    const Program handlers = eeretrand::Build(1);
    for (const auto& [address, word] : handlers.words)
    {
        if ((address >= kHandlers && address < kHandlersEnd) || address == kHalt || address == kHalt + 4)
            p.words.emplace_back(address, word);
    }
    for (u32 i = 0; i < kDataWords; ++i)
        p.words.emplace_back(kData + i * 4, rng());
    p.words.emplace_back(kIrqCount, 0);
    p.words.emplace_back(kFlag, 0);

    p.At(kMain);
    p.Li(T7, kData);
    p.Op(Addiu(S7, 0, static_cast<s32>(2 + rnd(3))));
    for (const u32 reg : kOthers)
        p.Op(I(55, T7, reg, static_cast<s32>(rnd(kDataWords / 2) * 8))); // LD
    p.Op(J(kBody));
    p.Op(0);

    p.At(kBody);
    for (u32 pieces = 5 + rnd(6); pieces; --pieces)
    {
        std::array<u32, std::size(kOthers)> order;
        std::copy(std::begin(kOthers), std::end(kOthers), order.begin());
        std::shuffle(order.begin(), order.end(), rng);
        // Registers that the block reads again below, so that it has to keep them; one of them is the address.
        const u32 used = 6 + rnd(static_cast<u32>(std::size(kOthers)) - 5), base = order[rnd(used)];
        for (u32 i = 0; i < used; ++i)
        {
            const u32 reg = order[i];
            if (reg == base)
                p.Op(R(T7, 0, reg, 0, 0x2d)); // DADDU
            else if (rnd(4))
                p.Op(R(reg, reg, reg, 0, rnd(2) ? 0x2d : 0x21)); // DADDU, ADDU: read and written
            else
                p.Op(R(reg, 0, 0, 0, 0x11)), p.Op(Xori(reg, reg, rnd(0x10000))); // MTHI: only read before
        }
        const auto wide = [&]() {
            const u32 which = kUnaligned[rnd(std::size(kUnaligned))];
            u32 value = rnd(8) ? order[rnd(used)] : rnd(2) ? V0 : 0;
            if (value == base && which < 42) // a load may not change the address
                value = order[(rnd(used - 1) + 1)] == base ? order[0] : V1;
            p.Op(I(which, base, value, static_cast<s32>(rnd(kDataWords * 4 - 8))));
        };
        for (u32 n = 1 + rnd(4); n; --n)
        {
            wide();
            if (rnd(3) == 0)
            {
                const u32 reg = order[rnd(used)];
                if (reg != base)
                    p.Op(Addiu(reg, reg, static_cast<s32>(rnd(0x8000))));
            }
        }
        const u32 way = rnd(3);
        if (way == 0) // in the slot of a jump through a register, which holds the target meanwhile
        {
            u32 target = order[rnd(used)];
            if (target == base)
                target = order[(rnd(used - 1) + 1)] == base ? order[0] : V1;
            if (target != base)
            {
                p.Li(target, p.pc + 16);
                p.Op(Jr(target));
                wide();
            }
        }
        else if (way == 1) // in the slot of a branch
        {
            p.Op(I(5, order[rnd(used)], 0, 1)); // BNE to the instruction behind the slot
            wide();
        }
        // All of them are needed once more.
        for (u32 i = 0; i < used; ++i)
        {
            if (order[i] == base)
                p.Op(Addiu(base, 0, static_cast<s32>(rnd(0x8000)))); // the address itself says nothing
            else
                p.Op(R(order[i], order[(i + 1) % used], order[i], 0, 0x26)); // XOR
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
    u32 bad = 0, programs = 0;
    for (const bool fastmem : {true, false})
    {
        EmuConfig.Cpu.Recompiler.EnableFastmem = fastmem;
        s_maxEvents = 40000;
        for (u32 seed = 1; seed <= 500 && bad < 5; ++seed)
        {
            const Generated g = Build(seed);
            for (const int pins : {9, 0, 5, 7})
            {
                EmuCoreXOracleSetEePins(pins);
                ++programs;
                if (!RunProgram(g, seed, 0, true))
                {
                    ++bad;
                    std::printf("  with %d registers pinned, fastmem %d\n", pins, fastmem);
                    if (bad == 1 && s_referenceEnded)
                        Shrink(g, seed);
                }
            }
        }
        EmuCoreXOracleSetEePins(-1);
        s_maxEvents = kMaxEvents;
    }
    EmuConfig.Cpu.Recompiler.EnableFastmem = true;
    std::printf("ee-pressure: %u programs\n", programs);
    Check(bad == 0, "unaligned loads and stores find registers when all are taken");
}
} // namespace eepressure
#endif
