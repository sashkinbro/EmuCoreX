// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-jump-rand: a JR or a JALR of a region goes to the region of its target directly (JumpCells). Random VU1 programs that call
// up to 32 routines through a register, from two places, with routines that return through a register; run several times, with a
// routine replaced in between and put back again, with small cycle budgets and with regions that come only after the jumps were
// made without them, against microVU alone. Then the same without the rules a cell depends on, which the programs have to notice.

namespace vujump
{
using vustatus::Rand;

struct Program
{
    std::vector<u32> code, other; // from 0x80 on; `other` has one routine changed
    u32 changedAt = 0, changedBytes = 0;
    u32 routines = 0;
};

// VI1-3 are addresses, VI4-7 numbers; VI8-15 belong to the calls.
u32 Lower(Rand& r)
{
    const u32 base = 1 + r(3), vf = 9 + r(12), number = 4 + r(4), mask = (r(3) ? 15 : 1 + r(15)) << 21;
    switch (r(13))
    {
        case 0: return (0x00u << 25) | mask | (vf << 16) | (base << 11) | r(64);
        case 1: return (0x01u << 25) | mask | (base << 16) | (vf << 11) | r(64);
        case 2: return (0x40u << 25) | mask | (vf << 16) | (base << 11) | 0x37c;
        case 3: return (0x40u << 25) | mask | (base << 16) | (vf << 11) | 0x37d;
        case 4: return (0x08u << 25) | (number << 16) | ((4 + r(4)) << 11) | r(100);
        case 5: return (0x40u << 25) | ((4 + r(4)) << 16) | ((4 + r(4)) << 11) | (number << 6) | (r(2) ? 0x30 : 0x35);
        case 6: return (0x1au << 25) | (number << 16) | ((4 + r(4)) << 11);   // FMAND
        case 7: return (0x16u << 25) | (number << 16) | r(0x800);             // FSAND
        case 8: return 0x800003bcu | (r(4) << 23) | (r(4) << 21) | ((1 + r(8)) << 16) | ((1 + r(8)) << 11); // DIV
        case 9: case 10: return (0x40u << 25) | mask | (vf << 16) | ((9 + r(12)) << 11) | 0x33c; // MOVE
        case 11: return (0x40u << 25) | mask | (vf << 16) | ((9 + r(12)) << 11) | 0x33d;          // MR32
        default: return NOP_L;
    }
}

Program RandomProgram(u32 seed)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; ++i) r(2);
    Program p;
    const auto random = [&](std::vector<u32>& to) { to.push_back(Lower(r)); to.push_back(vustatus::RandomUpper(r, false)); };
    const auto put = [&](u32 lower) { p.code.push_back(lower); p.code.push_back(r(3) ? NOP_U : vustatus::RandomUpper(r, false)); };
    const u32 routines = p.routines = 1u << r(6), doubled = 4, more = r(5), pairs = 16 + more, first = 128;
    const auto add = [](u32 d, u32 a, u32 b) { return (0x40u << 25) | (b << 16) | (a << 11) | (d << 6) | 0x30; };
    put((0x08u << 25) | (13u << 16) | (4 + r(40)));      // VI13: turns
    put((0x08u << 25) | (12u << 16) | (routines - 1));   // VI12: which routines
    put((0x08u << 25) | (11u << 16) | r(32));            // VI11: the next one
    const u32 head = static_cast<u32>(p.code.size() / 2), calls = 1 + r(2), step = r(3) ? 1 : 1 + r(4);
    put((0x40u << 25) | (12u << 16) | (11u << 11) | (10u << 6) | 0x34); // IAND VI10
    put(add(9, 10, 10));
    for (u32 i = 1; i < doubled; ++i) put(add(9, 9, 9));
    for (u32 i = 0; i < more; ++i) put(add(9, 9, 10));
    put((0x08u << 25) | (9u << 16) | (9u << 11) | (0x80 / 8 + first));
    for (u32 call = 0; call < calls; ++call)
    {
        for (u32 n = r(4); n--;) random(p.code);
        put((0x25u << 25) | (14u << 16) | (9u << 11));   // JALR VI14, VI9
        random(p.code);
    }
    put((0x08u << 25) | (11u << 16) | (11u << 11) | step);
    put((0x09u << 25) | (13u << 16) | (13u << 11) | 1u);
    put(NOP_L);
    put((0x29u << 25) | (13u << 11) | ((head - static_cast<u32>(p.code.size() / 2) - 1) & 0x7ff)); // IBNE VI0, VI13
    random(p.code);
    p.code.push_back(NOP_L); p.code.push_back(NOP_U | (1u << 30));
    p.code.push_back(NOP_L); p.code.push_back(NOP_U);
    const auto routine = [&] {
        std::vector<u32> code;
        const u32 body = 1 + r(pairs - 3);
        for (u32 i = 0; i < body; ++i) random(code);
        code.push_back((0x24u << 25) | (14u << 11)); // JR VI14
        code.push_back(NOP_U);
        random(code);
        while (code.size() < pairs * 2) { code.push_back(NOP_L); code.push_back(NOP_U); }
        return code;
    };
    while (p.code.size() < first * 2) { p.code.push_back(NOP_L); p.code.push_back(NOP_U); }
    for (u32 i = 0; i < routines; ++i)
        for (const u32 w : routine()) p.code.push_back(w);
    p.other = p.code;
    const u32 changed = r(routines);
    const std::vector<u32> instead = routine();
    p.changedAt = 0x80 + (first + changed * pairs) * 8;
    p.changedBytes = pairs * 8;
    std::copy(instead.begin(), instead.end(), p.other.begin() + (first + changed * pairs) * 2);
    return p;
}

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0; u64 entered = 0, fills = 0; };

Result Run(u32 from, u32 count, int mutation, u32 stopAfter, bool tell = true)
{
    Result out;
    const u64 fills = mvu_aot::JumpCellFillsForTest();
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        const Program p = RandomProgram(seed);
        const u32 budget = seed % 3 ? 1u << 16 : 40;
        const bool later = seed & 1; // regions are asked for when the jumps have been made a few times
        static constexpr int kWhich[] = {0, 0, 0, 1, 1, 0, 0, 1};
        std::array<Snapshot, 2> expected;
        std::array<std::array<u32, 12>, 2> rings{};
        EmuConfig.Speedhacks.vuFlagHack = false;
        EmuConfig.Cpu.Recompiler.vu1Overflow = (seed >> 2) & 1;
        EmuConfig.Cpu.Recompiler.vu1ExtraOverflow = EmuConfig.Cpu.Recompiler.vu1SignOverflow = false;
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        expected[0] = RunPersistedVU(1, p.code, 0x80, budget, true, rings[0]);
        expected[1] = RunPersistedVU(1, p.other, 0x80, budget, true, rings[1]);
        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        mvu_aot::BreakJumpCellsForTest(mutation);
        mvu_aot::ForceSynchronous(!later);
        mvu_aot::SetTierUpRuns(later ? 2 : 200);
        mvu_aot::SetJumpTierUpRuns(later ? 3 : 32);
        const u64 entered = mvu_aot::EntryCount();
        bool right = true;
        for (u32 run = 0; run < std::size(kWhich) && right; ++run)
        {
            if (run && kWhich[run] != kWhich[run - 1])
                CpuMicroVU1.Clear(p.changedAt, p.changedBytes);
            std::array<u32, 12> now{};
            const Snapshot actual = RunPersistedVU(1, kWhich[run] ? p.other : p.code, 0x80, budget, run == 0, now);
            if (later) mvu_aot::WaitWorker();
            const Snapshot& want = expected[kWhich[run]];
            right = vustatus::Same(want, actual); // (the JIT's own rings also hold copies nobody reads any more: a region does not write those)
            if (!right && tell && mutation <= 0 && out.wrong < 6)
            {
                std::printf("WRONG %u run %u routines %u\n", seed, run, p.routines);
                char name[64];
                std::snprintf(name, sizeof(name), "jump program %u", seed);
                Compare(want, actual, name);
                std::printf("SAME %d flags %03x %03x %03x %03x cycle %d vf %d vi %d acc %d status %d mac %d clip %d; rings", vustatus::Same(want, actual), want.regs.VI[REG_STATUS_FLAG].UL,
                    actual.regs.VI[REG_STATUS_FLAG].UL, want.regs.VI[REG_MAC_FLAG].UL, actual.regs.VI[REG_MAC_FLAG].UL, want.regs.cycle == actual.regs.cycle,
                    !std::memcmp(want.regs.VF, actual.regs.VF, sizeof(want.regs.VF)), !std::memcmp(want.regs.VI, actual.regs.VI, sizeof(want.regs.VI)),
                    vustatus::SameAcc(want.regs, actual.regs), SameStatusRings(want.regs, actual.regs),
                    !std::memcmp(want.regs.micro_macflags, actual.regs.micro_macflags, 16), !std::memcmp(want.regs.micro_clipflags, actual.regs.micro_clipflags, 16));
                for (u32 i = 0; i < 12; ++i)
                    std::printf(" %08x/%08x", rings[kWhich[run]][i], now[i]);
                std::printf("\n");
            }
        }
        out.programs++;
        out.entered += mvu_aot::EntryCount() - entered;
        if (!right && !out.wrong++) out.firstWrong = seed;
    }
    mvu_aot::BreakJumpCellsForTest(0);
    out.fills = mvu_aot::JumpCellFillsForTest() - fills;
    return out;
}
} // namespace vujump

void RunVuJumpRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU jump test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::CountEntries(true);
    const char* const env = std::getenv("JUMP_SEED");
    const char* const programs = std::getenv("JUMP_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 400;
    if (std::getenv("JUMP_PLAIN"))
    {
        const auto plain = vujump::Run(from, count, -1, count);
        std::printf("JUMPS without cells: wrong=%u first=%u\n", plain.wrong, plain.firstWrong);
    }
    const auto good = vujump::Run(from, count, 0, count);
    std::printf("JUMPS programs=%u wrong=%u first=%u entries of regions=%llu targets found by the resolver=%llu\n", good.programs, good.wrong, good.firstWrong,
        static_cast<unsigned long long>(good.entered), static_cast<unsigned long long>(good.fills));
    Check(good.wrong == 0, "random calls through registers leave what microVU leaves");
    Check(good.fills > count * 4, "targets go into the cells");
    Check(good.entered > good.fills * 2, "most jumps find their target in a cell");
    std::printf("JUMPS vectors stored whole=%llu pairs of loads or stores=%llu\n", static_cast<unsigned long long>(vuaot::NodeLowering::joined.load()),
        static_cast<unsigned long long>(vuaot::AccessPairs::made.load()));
    Check(vuaot::NodeLowering::joined > count, "vectors made of several values are stored whole");
    Check(vuaot::AccessPairs::made > count * 4, "neighbours in memory are loaded and stored in pairs");
    for (int i = 1; i <= 4; ++i)
    {
        vuaot::NodeLowering::joinMutation = i == 1 ? 2 : i == 2 ? 3 : 0;
        vuaot::AccessPairs::mutation = i == 3 ? 2 : i == 4 ? 1 : 0;
        const auto bad = vujump::Run(from, i == 4 ? count / 4 : i == 1 ? std::max(count, 8000u) : count, 0, 1, i == 4);
        static constexpr const char* kWhat[] = {"a vector put together in a register still needed", "lanes from the wrong place", "pairs the wrong way round", "no pairs"};
        std::printf("JUMPS with %s: noticed by program %u of %u\n", kWhat[i - 1], bad.firstWrong, bad.programs);
        Check((bad.wrong != 0) == (i != 4), "the programs notice the broken rule");
    }
    vuaot::NodeLowering::joinMutation = 0;
    vuaot::AccessPairs::mutation = 0;
    static constexpr const char* kBroken[] = {"program that is live at the target", "choice among the targets"};
    for (int i = 0; i < 2; ++i)
    {
        const auto bad = vujump::Run(from, count, i + 1, 1);
        std::printf("JUMPS without the %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
    mvu_aot::SetTierUpRuns(200);
    mvu_aot::SetJumpTierUpRuns(32);
}
