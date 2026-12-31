// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-arm-rand: blocks of a few operations behind a conditional branch. Random VU1 loops with such blocks on either way of all six
// branches, with conditions that go to and fro, with every cycle budget (it may run out before, in and behind the arm) and clamp
// modes, in a region against microVU alone. Then the same with rules of the regions broken, which the programs have to notice.

namespace vuarm
{
using vustatus::Rand;

std::vector<u32> RandomProgram(u32 seed)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; ++i) r(2);
    std::vector<u32> code;
    const auto at = [&] { return static_cast<s32>(code.size() / 2); };
    const auto pair = [&](u32 lower, bool quiet = false) { code.push_back(lower); code.push_back(quiet || r(3) ? NOP_U : vustatus::RandomUpper(r, false)); };
    const auto random = [&] { const u32 l = vujump::Lower(r); pair(l); };
    // what an arm holds: mostly no upper, now and then one that makes flags (such an arm changes STATUS as well)
    const auto inArm = [&](u32 n) {
        while (n--)
        {
            const u32 vf = 9 + r(12), vi = 4 + r(4), lane = (r(4) ? 1u << r(4) : 1 + r(15)) << 21;
            switch (r(6))
            {
                case 0: case 1: pair((0x40u << 25) | lane | (vf << 16) | (vi << 11) | 0x3fd, true); break; // MFIR
                case 2: pair((0x40u << 25) | (vi << 16) | (r(4) << 21) | ((9 + r(12)) << 11) | 0x3fc, true); break; // MTIR
                case 3: pair((0x08u << 25) | (vi << 16) | ((4 + r(4)) << 11) | r(100), true); break; // IADDIU
                case 4: pair(vujump::Lower(r), true); break;
                default: pair(vujump::Lower(r), r(4) != 0); break;
            }
        }
    };
    const auto offset = [](s32 from, s32 to) { return static_cast<u32>(to - from - 1) & 0x7ff; };
    const auto condition = [&](u32 kind, u32 is, u32 it) {
        static constexpr u32 kOp[] = {0x28, 0x29, 0x2c, 0x2d, 0x2e, 0x2f}; // IBEQ IBNE IBLTZ IBGTZ IBLEZ IBGEZ
        return (kOp[kind] << 25) | (kind < 2 ? it << 16 : 0) | (is << 11);
    };
    pair((0x08u << 25) | (13u << 16) | (4 + r(40)));  // VI13: turns
    pair((0x08u << 25) | (12u << 16) | (1 + r(3)));   // VI12: the mask that makes the condition go to and fro
    pair((0x08u << 25) | (11u << 16) | r(32));
    const s32 head = at();
    struct Far { s32 branch, back; u32 ops; };
    std::vector<Far> far;
    for (u32 sites = 1 + r(4); sites--;)
    {
        for (u32 n = r(4); n--;) random();
        const u32 kind = r(6);
        u32 is = 10;
        switch (r(4))
        {
            case 0: pair((0x40u << 25) | (12u << 16) | (11u << 11) | (10u << 6) | 0x34); break; // IAND VI10, VI11, VI12
            case 1: pair((0x40u << 25) | (13u << 16) | (11u << 11) | (10u << 6) | 0x31); break; // ISUB: below, at and above 0
            case 2: is = 4 + r(4); break;
            default: pair((0x40u << 25) | (12u << 16) | (11u << 11) | (10u << 6) | 0x34); pair((0x09u << 25) | (10u << 16) | (10u << 11) | 1u); break; // -1, 0, 1..
        }
        for (u32 n = r(3); n--;) random();
        const s32 branch = at();
        if (r(2)) // the branch jumps over the arm, which jumps on to the same place
        {
            pair(0);
            random();
            inArm(r(4));
            const s32 on = at();
            const u32 gap = r(3);
            pair((0x20u << 25) | offset(on, on + 2 + static_cast<s32>(gap)));
            inArm(1);
            for (u32 n = gap; n--;) random();
            code[branch * 2] = condition(kind, is, r(3) ? 0 : 4 + r(4)) | offset(branch, at());
        }
        else // the branch jumps to an arm that stands elsewhere and comes back
        {
            pair(condition(kind, is, r(3) ? 0 : 4 + r(4)));
            random();
            far.push_back({branch, at(), r(4)});
        }
    }
    random();
    pair((0x08u << 25) | (11u << 16) | (11u << 11) | (1 + r(2)));
    pair((0x09u << 25) | (13u << 16) | (13u << 11) | 1u);
    pair(NOP_L);
    pair((0x29u << 25) | (13u << 11) | offset(at(), head)); // IBNE VI0, VI13
    random();
    code.push_back(NOP_L); code.push_back(NOP_U | (1u << 30));
    code.push_back(NOP_L); code.push_back(NOP_U);
    for (const Far& f : far)
    {
        code[f.branch * 2] |= offset(f.branch, at());
        inArm(f.ops);
        pair((0x20u << 25) | offset(at(), f.back));
        inArm(1);
    }
    return code;
}

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0, otherCycles = 0; u64 entered = 0; };

Result Run(u32 from, u32 count, u32 stopAfter, bool tell)
{
    Result out;
    const u64 entered = mvu_aot::EntryCount();
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        const std::vector<u32> code = RandomProgram(seed);
        const u32 budget = seed % 3 ? 1u << 16 : 20 + seed / 3 % 200;
        std::array<u32, 12> rings{};
        EmuConfig.Speedhacks.vuFlagHack = false; // (with it microVU may take an older STATUS instance than the newest: vu-status-rand)
        EmuConfig.Cpu.Recompiler.vu1Overflow = (seed >> 2) & 1;
        EmuConfig.Cpu.Recompiler.vu1ExtraOverflow = EmuConfig.Cpu.Recompiler.vu1Overflow && (seed >> 3) % 8 == 0;
        EmuConfig.Cpu.Recompiler.vu1SignOverflow = false;
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        const Snapshot want = RunPersistedVU(1, code, 0x80, budget, true, rings);
        EmuConfig.Cpu.Recompiler.EnableVUAot = true;
        bool right = true;
        for (u32 run = 0; run < 2 && right; ++run)
        {
            const Snapshot actual = RunPersistedVU(1, code, 0x80, budget, run == 0, rings);
            right = vustatus::Same(want, actual);
            // A block is compiled for the first way in and taken for some others that differ only in what they wait for, so the cycles
            // depend on which block was first. Regions meet the blocks in another order now and then.
            Snapshot same = actual;
            same.regs.cycle = want.regs.cycle;
            if (!right && vustatus::Same(want, same))
            {
                right = true;
                out.otherCycles++;
                break;
            }
            if (!right && tell && out.wrong < 6)
            {
                char name[64];
                std::snprintf(name, sizeof(name), "arm program %u run %u", seed, run);
                std::printf("WRONG %s budget %u clamp %d%d cycle %u/%u\n", name, budget, EmuConfig.Cpu.Recompiler.vu1Overflow,
                    EmuConfig.Cpu.Recompiler.vu1ExtraOverflow, static_cast<u32>(want.regs.cycle), static_cast<u32>(actual.regs.cycle));
                Compare(want, actual, name);
                if (std::getenv("ARM_CODE"))
                    for (u32 i = 0; i < code.size(); i += 2)
                        std::printf("CODE %u %03x %08x %08x\n", seed, 0x80 + i * 4, code[i], code[i + 1]);
            }
        }
        out.programs++;
        if (!right && !out.wrong++) out.firstWrong = seed;
    }
    out.entered = mvu_aot::EntryCount() - entered;
    return out;
}
} // namespace vuarm

void RunVuArmRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU arm test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::CountEntries(true);
    mvu_aot::ForceSynchronous(true);
    const char* const env = std::getenv("ARM_SEED");
    const char* const programs = std::getenv("ARM_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 1500;
    const auto good = vuarm::Run(from, count, count, true);
    std::printf("ARMS programs=%u wrong=%u first=%u entries of regions=%llu; cycles from another order of the blocks: %u\n", good.programs, good.wrong,
        good.firstWrong, static_cast<unsigned long long>(good.entered), good.otherCycles);
    Check(good.wrong == 0, "random loops with short arms leave what microVU leaves");
    Check(good.entered > count, "they run in regions");
    Check(good.otherCycles <= count / 100 + 2, "other cycles are rare");
    static constexpr const char* kBroken[] = {"lanes from the wrong place", "the program end not seen as a reader of STATUS"};
    for (int i = 0; i < 2; ++i)
    {
        vuaot::NodeLowering::joinMutation = i == 0 ? 3 : 0;
        vuaot::RegionTier::statusMutation = i == 1 ? 3 : 0;
        const auto bad = vuarm::Run(from, count, 1, false);
        std::printf("ARMS with %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    vuaot::NodeLowering::joinMutation = 0;
    vuaot::RegionTier::statusMutation = 0;
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
}
