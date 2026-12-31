// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-loop-rand: loops of one block. The rounds with another one behind them run in a twin of the block that leaves out what
// only the ways out see (RegionBuilder::AddTwins): flag words, vectors that the next round writes again. Random VU1 programs of such
// loops, one behind another and in an outer one, with counters and pointers that go up and down by all six branches, conditions no
// head can know, readers of every flag in and right behind them, and with every cycle budget (it may run out in any round), against
// microVU alone. Then the same with rules broken, which the programs have to notice.

namespace vuloop
{
using vustatus::Rand;

struct Program
{
    std::vector<u32> code;
    std::array<u32, 128> vf{};
    std::array<u32, 4> acc{};
};

// VF1-8 are sources and never written, VI1-3 addresses, VI4-8 results, VI9 and VI10 a loop's counter and end, VI11 a condition, VI13
// the outer loop's counter, VI14 a sum of what readers returned.
Program RandomProgram(u32 seed)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; ++i) r(2);
    r.clips = seed % 3 == 0;
    Program p;
    static constexpr u32 kValues[] = {0, 0x80000000, 0x3f800000, 0xbf800000, 0x3f800000, 0xc0400000, 0x41200000, 0xbe99999a, 0x3f000000, 0xc2c80000};
    static constexpr u32 kWild[] = {0x7f800000, 0xff800000, 0x7fffffff, 0xffc00000, 0x00000001, 0x80012345, 0x7f7fffff, 0x007fffff};
    const bool wild = r(3) == 0;
    for (u32 i = 4; i < 128; ++i) p.vf[i] = wild && r(4) == 0 ? kWild[r(std::size(kWild))] : kValues[r(std::size(kValues))];
    p.vf[3] = 0x3f800000;
    for (u32& v : p.acc) v = kValues[r(std::size(kValues))];
    std::vector<u32>& code = p.code;
    const auto at = [&] { return static_cast<s32>(code.size() / 2); };
    // in an owing program the loops have many sums of flags and one reader of the sticky ones: accumulators pay there, and what they
    // hold has to get to the reader of the next round
    const bool owing = seed % 4 == 1;
    const u32 readers = owing || r(3) == 0 ? 0 : r(5), dense = owing ? 5 : 1 + r(4);
    const auto put = [&](u32 lower) { code.push_back(lower); code.push_back(r(5) < dense ? vustatus::RandomUpper(r, false) : NOP_U); };
    const auto random = [&] {
        u32 l = r(2) ? vujump::Lower(r) : vustatus::RandomLower(r, readers);
        // (VI9-12 are the loops' own here)
        if ((l >> 25) == 0x08 && ((l >> 16) & 15) >= 9 && ((l >> 16) & 15) <= 12) l = NOP_L;
        put(l);
    };
    const auto iaddiu = [](u32 it, u32 is, u32 imm) { return (0x08u << 25) | ((imm & 0x7800) << 10) | (it << 16) | (is << 11) | (imm & 0x7ff); };
    const auto isubiu = [](u32 it, u32 is, u32 imm) { return (0x09u << 25) | (it << 16) | (is << 11) | imm; };
    const auto branch = [&](u32 op, u32 is, u32 it, s32 to) { return (op << 25) | (it << 16) | (is << 11) | (static_cast<u32>(to - at() - 1) & 0x7ff); };
    const bool outer = r(3) == 0;
    if (outer) put(iaddiu(13, 0, 2 + r(4)));
    const s32 top = at();
    for (u32 loops = 1 + r(3); loops--;)
    {
        // the counter from, its step, where it ends and how the branch asks
        const u32 rounds = r(8) == 0 ? 1 : 1 + r(24), step = r(3) ? 1 : 1 + r(7);
        u32 op = 0x29, is = 9, it = 0, from = 0;
        bool down = true;
        switch (r(7))
        {
            case 0: case 1: from = rounds * step; if (r(4) == 0) { it = 9; is = 0; } break; // IBNE with 0
            case 2: op = 0x2d; from = rounds * step - r(step); break;                          // IBGTZ
            case 3: op = 0x2f; from = (rounds - 1) * step + r(step); break;                    // IBGEZ
            case 4: op = 0x29; it = 10; down = false; from = r(100); put(iaddiu(10, 0, from + rounds * step)); break; // up to an end
            case 5: op = 0x2c; down = false; from = 0x7fff; break;                             // IBLTZ: from below 0
            default: op = 0x2e; down = false; from = 0x7ffe; break;                            // IBLEZ
        }
        put(iaddiu(9, 0, from));
        if (from >= 0x7ffe) // -rounds * step
        {
            put(isubiu(9, 0, rounds * step - r(step)));
        }
        const u32 kind = r(10);
        for (u32 n = r(4); n--;) random();
        if (owing) // the sticky flags begin at none
            for (u32 n = 6; n--;)
            {
                code.push_back(n == 5 ? 0x15u << 25 : NOP_L); // FSSET 0
                code.push_back(NOP_U);
            }
        const s32 head = at();
        const u32 before = owing ? 6 + r(12) : r(9), behind = r(4), reader = !owing ? before : r(3) ? before - 5 : r(before);
        // (a reader sees the flags of four pairs ago: the first sum of a round, and what the rounds before it left in the accumulators)
        for (u32 n = before; n--;)
            if (n == reader) // (VI14 counts what every round read)
            {
                put((0x16u << 25) | (8u << 16) | (0x40u << r(2))); // FSAND VI8, sticky zero or sign
                put((0x40u << 25) | (8u << 16) | (14u << 11) | (14u << 6) | 0x30); // IADD VI14, VI14, VI8
            }
            else if (owing)
                put(NOP_L);
            else
                random();
        const u32 change = down ? isubiu(9, 9, step) : iaddiu(9, 9, step);
        if (kind < 6)
            put(change);
        else if (kind == 6) // in two steps
        {
            put(down ? isubiu(9, 9, 0) : iaddiu(9, 9, 0));
            put(change);
        }
        else if (kind == 7 && op == 0x29 && !it && is == 9) // the branch asks for a part of it
        {
            put(change);
            put((0x40u << 25) | (9u << 16) | (9u << 11) | (11u << 6) | 0x34); // IAND VI11
            is = 11;
        }
        else if (kind == 8 && op == 0x29 && !it && is == 9) // a condition out of the memory: 0 in the end
        {
            put(change);
            put((0x05u << 25) | (8u << 21) | (0u << 16) | (9u << 11) | 0x300); // ISW.x VI0, 0x300(VI9)
            put((0x04u << 25) | (8u << 21) | (11u << 16) | (9u << 11) | 0x300); // ILW.x VI11
            put((0x40u << 25) | (9u << 16) | (11u << 11) | (11u << 6) | 0x35);  // IOR VI11, VI11, VI9
            is = 11;
        }
        else
            put(change);
        for (u32 n = behind; n--;) random();
        put(branch(op, is, it, head));
        random();
        // what is left behind it: readers right there
        for (u32 n = r(5); n--;)
            put(r(2) ? (0x1au << 25) | ((4 + r(5)) << 16) | ((4 + r(4)) << 11) : vustatus::RandomLower(r, 12));
        for (u32 n = r(5); n--;) random();
    }
    if (outer)
    {
        put(isubiu(13, 13, 1));
        random();
        put(branch(0x29, 13, 0, top));
        random();
    }
    code.push_back(NOP_L); code.push_back(NOP_U | (1u << 30));
    code.push_back(NOP_L); code.push_back(NOP_U);
    return p;
}

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0, otherCycles = 0; u64 entered = 0, twins = 0; };

Result Run(u32 from, u32 count, u32 stopAfter, bool tell, bool twins = true)
{
    Result out;
    const u64 entered = mvu_aot::EntryCount(), made = vuaot::RegionTier::twinsMade;
    const int mutation = vuaot::RegionTier::twinMutation;
    const auto run = [&](const Program& p, u32 budget) { return RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data()); };
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        const Program p = RandomProgram(seed);
        u32 budget = seed % 3 ? 1u << 16 : 20 + seed / 3 % 300;
        EmuConfig.Speedhacks.vuFlagHack = false; // (with it microVU may take an older STATUS instance than the newest: vu-status-rand)
        EmuConfig.Cpu.Recompiler.vu1Overflow = (seed >> 2) & 1;
        EmuConfig.Cpu.Recompiler.vu1ExtraOverflow = EmuConfig.Cpu.Recompiler.vu1Overflow && (seed >> 3) % 8 == 0;
        EmuConfig.Cpu.Recompiler.vu1SignOverflow = false;
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        Snapshot want = run(p, budget);
        // (RunVU gives a program up after so many slices, and where it stands then the flag rings have copies nobody is to read)
        for (; want.busy; budget *= 2)
            want = run(p, budget * 2);
        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        vuaot::RegionTier::twinMutation = twins ? mutation : -1;
        const Snapshot actual = run(p, budget);
        bool right = vustatus::Same(want, actual);
        if (!right && mutation <= 0)
        {
            // Which variant of a block runs depends on which was compiled first (see vu-arm-rand). What a region without twins
            // leaves is what one with them has to leave.
            vuaot::RegionTier::twinMutation = -1;
            const Snapshot plain = run(p, budget);
            vuaot::RegionTier::twinMutation = twins ? mutation : -1;
            if (vustatus::Same(plain, actual))
            {
                Snapshot same = actual;
                same.regs.cycle = want.regs.cycle;
                right = vustatus::Same(want, same);
                out.otherCycles += right;
            }
        }
        if (!right && tell && out.wrong < 4)
        {
            char name[64];
            std::snprintf(name, sizeof(name), "loop program %u", seed);
            std::printf("WRONG %s budget %u clamp %d%d cycle %u/%u\n", name, budget, EmuConfig.Cpu.Recompiler.vu1Overflow,
                EmuConfig.Cpu.Recompiler.vu1ExtraOverflow, static_cast<u32>(want.regs.cycle), static_cast<u32>(actual.regs.cycle));
            Compare(want, actual, name);
            if (std::getenv("LOOP_CODE"))
                for (u32 i = 0; i < p.code.size(); i += 2)
                    std::printf("CODE %u %03x %08x %08x\n", seed, 0x80 + i * 4, p.code[i], p.code[i + 1]);
        }
        out.programs++;
        if (!right && !out.wrong++) out.firstWrong = seed;
    }
    vuaot::RegionTier::twinMutation = mutation;
    out.entered = mvu_aot::EntryCount() - entered;
    out.twins = vuaot::RegionTier::twinsMade - made;
    return out;
}
} // namespace vuloop

void RunVuLoopRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU loop test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::CountEntries(true);
    mvu_aot::ForceSynchronous(true);
    const char* const env = std::getenv("LOOP_SEED");
    const char* const programs = std::getenv("LOOP_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 1500;
    if (std::getenv("LOOP_PLAIN"))
    {
        const auto plain = vuloop::Run(from, count, count, true, false);
        std::printf("LOOPS without twins: wrong=%u first=%u other cycles=%u\n", plain.wrong, plain.firstWrong, plain.otherCycles);
    }
    const auto good = vuloop::Run(from, count, count, true);
    std::printf("LOOPS programs=%u wrong=%u first=%u twins=%llu entries of regions=%llu; cycles of another order of the blocks: %u\n", good.programs, good.wrong,
        good.firstWrong, static_cast<unsigned long long>(good.twins), static_cast<unsigned long long>(good.entered), good.otherCycles);
    Check(good.wrong == 0, "random loops of one block leave what microVU leaves");
    Check(good.twins > count / 2, "their rounds run in twins");
    Check(good.otherCycles <= count / 50 + 2, "other variants of blocks are rare");
    static constexpr const char* kBroken[] = {"cycles for one round only", "the wrong value for the branch", "the debt of the accumulators forgotten"};
    for (int i = 0; i < 3; ++i)
    {
        vuaot::RegionTier::twinMutation = i + 1;
        const auto bad = vuloop::Run(from, count, 1, false);
        std::printf("LOOPS with %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    vuaot::RegionTier::twinMutation = 0;
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
}
