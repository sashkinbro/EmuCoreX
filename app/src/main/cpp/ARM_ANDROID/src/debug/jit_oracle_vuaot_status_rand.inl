// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-status-rand: STATUS updates whose current flags nobody reads only collect the sticky ones (RegionBuilder::RelaxStatus).
// Random VU1 programs of several blocks with loops, forward branches, divides, FSSET and readers of the current half, of the sticky
// half and of both, in the background compiler against microVU, with small cycle budgets that leave a region in its middle as well.
// Then the same with the rule broken in three ways, which the programs have to notice.

namespace vustatus
{
struct Rand
{
    u32 state;
    bool clips = false; // a program with CLIPs, readers of their history and FMANDs with a mask made just before
    u32 field = 0; // most operations write these lanes
    u32 product = 0, by = 0, lanes = 0; // the rest of a vector times a matrix: MULAx, MADDAy, MADDAz, MADDw
    bool positive = false; // nothing is negative and nothing is subtracted: only the NaN of an invalid operation has a sign
    u32 operator()(u32 n)
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return state % n;
    }
};

struct Program
{
    std::vector<u32> code;
    std::array<u32, 128> vf{};
    std::array<u32, 4> acc{};
};

// VF1-8 are the sources of products and are never written, so nothing grows to infinity; VF9-20 are written. VI1-8 take what the
// readers return, VI9-12 decide the forward branches, VI13 counts the turns of the outer loop and VI14 those of an inner one, VI15
// is where a JR goes. In a quiet program few instructions touch the flags, so a sticky bit that got lost is not set again at once.
u32 RandomUpper(Rand& r, bool quiet)
{
    static constexpr u32 kFull[] = {0x28, 0x2c, 0x2a, 0x29, 0x2d};           // ADD SUB MUL MADD MSUB
    static constexpr u32 kLane[] = {0x00, 0x04, 0x18, 0x08, 0x0c};           // the same by a lane
    static constexpr u32 kAcc[] = {0x2bc, 0x2fc, 0x2be};                     // ADDA SUBA MULA
    static constexpr u32 kAccLane[] = {0x3c, 0x7c, 0x1bc, 0xbc, 0xfc};       // ADDA SUBA MULA MADDA MSUBA by a lane
    static constexpr u32 kMasks[] = {15, 15, 15, 14, 14, 8, 4, 2, 1, 3, 9, 6, 12, 7, 11};
    if (r.clips && r(3) == 0) // CLIP, mostly against VF1.w
        return (14u << 21) | ((r(3) ? 1 : 1 + r(8)) << 16) | ((r(2) ? 1 + r(8) : 9 + r(12)) << 11) | 0x1ff;
    if (r.product)
    {
        const u32 step = 4 - r.product--, from = (1 + r(8)) << 11;
        if (step == 3)
            return r.lanes | r.by | from | ((9 + r(12)) << 6) | (r(4) ? 0x08 : r.positive ? 0x08 : 0x0c) | 3; // MADDw, MSUBw
        return r.lanes | r.by | from | (r(8) || r.positive ? 0xbc : 0xfc) | step; // MADDA, MSUBA
    }
    if (r(6) == 0)
        return NOP_U;
    if (r(r.positive ? 5 : quiet ? 40 : 12) == 0)
    {
        r.product = 3;
        r.by = (1 + r(8)) << 16;
        r.lanes = (r.field ? r.field : r(2) ? 15 : 14) << 21;
        return r.lanes | r.by | ((1 + r(8)) << 11) | 0x1bc; // MULAx
    }
    if (quiet && r(8))
        return (15u << 21) | ((1 + r(8)) << 16) | ((1 + r(8)) << 11) | ((9 + r(12)) << 6) | (r(2) ? 0x2b : 0x2f); // MAX, MINI
    const u32 mask = (r.field && r(12) ? r.field : kMasks[r(std::size(kMasks))]) << 21, ft = (1 + r(8)) << 16, fs = (1 + r(8)) << 11, fd = (9 + r(12)) << 6;
    const u32 noSub = r.positive ? ~4u : ~0u, noSubAcc = r.positive ? ~0x40u : ~0u; // SUB is ADD and MSUB is MADD without that bit
    switch (r(8))
    {
        case 0: case 1: return mask | ft | fs | fd | (kFull[r(5)] & noSub);
        case 2: case 3: return mask | ft | fs | fd | (kLane[r(5)] & noSub) | r(4);
        case 4: return mask | ft | fs | (kAcc[r(3)] & noSubAcc);
        case 5: case 6: return mask | ft | fs | (kAccLane[r(5)] & noSubAcc) | r(4);
        default: return mask | ((9 + r(12)) << 16) | ((9 + r(12)) << 11) | fd | ((r(2) ? 0x28 : 0x2c) & noSub); // results added up
    }
}

u32 RandomLower(Rand& r, u32 readers)
{
    const auto imm12 = [](u32 v) { return ((v & 0x800) << 10) | (v & 0x7ff); };
    const u32 it = (1 + r(8)) << 16;
    if (r.clips && r(4) == 0)
    {
        static constexpr u32 kClip[] = {0x3f, 0x3ffff, 0xffffff, 0x20820, 0xfc0fc0, 0xfdf7df};
        switch (r(9))
        {
            case 0: return (0x12u << 25) | kClip[r(6)];                         // FCAND
            case 1: return (0x13u << 25) | (~(1u << r(24)) & 0xffffff);         // FCOR
            case 2: return (0x10u << 25) | r(0x1000000);                        // FCEQ
            case 3: return r(3) ? NOP_L : (0x11u << 25) | r(0x1000000);         // FCSET
            case 4: case 5: return (0x08u << 25) | ((9 + r(4)) << 16) | (1u << r(8)); // IADDIU VI9-12, VI0, one flag
            case 6: case 7: // IADD, ISUB, IAND, IOR of a result and one of VI9-12, either way round
            {
                static constexpr u32 kOp[] = {0x30, 0x31, 0x34, 0x35};
                const u32 a = 1 + r(8), b = 9 + r(4), turn = r(2);
                return (0x40u << 25) | ((turn ? a : b) << 16) | ((turn ? b : a) << 11) | ((1 + r(8)) << 6) | kOp[r(4)];
            }
            default: return (0x1cu << 25) | it;                                 // FCGET
        }
    }
    if (r(16) < readers)
        switch (r(6))
        {
            case 0: case 1: return (0x16u << 25) | it | imm12(1u << r(6));      // FSAND of one current flag
            case 2: return (0x16u << 25) | it | imm12(0x40u << r(6));           // of a sticky one
            case 3: return (0x16u << 25) | it | imm12(r(0x1000));
            case 4: return (0x17u << 25) | it | imm12(r(0x1000));               // FSOR
            default: return (0x14u << 25) | it | imm12(r(0x1000));              // FSEQ
        }
    switch (r(16))
    {
        case 0: return (0x1au << 25) | it | ((9 + r(4)) << 11);                 // FMAND
        case 1: return 0x800003bcu | (r(4) << 23) | (r(4) << 21) | ((1 + r(8)) << 16) | ((1 + r(8)) << 11); // DIV
        case 2: return r(3) ? NOP_L : (0x15u << 25) | imm12(r(64) << 6);        // FSSET
        case 3: return (0x08u << 25) | ((9 + r(4)) << 16) | ((9 + r(4)) << 11) | r(3); // IADDIU
        case 4: return (0x01u << 25) | (15u << 21) | ((9 + r(12)) << 11) | r(64);      // SQ
        default: return NOP_L;
    }
}

Program RandomProgram(u32 seed)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; ++i) r(2);
    r.clips = seed % 3 == 0;
    static constexpr u32 kFields[] = {14, 14, 7, 15, 11, 6, 9, 12, 3};
    if (seed % 7 < 3) r.field = kFields[r(std::size(kFields))];
    Program p;
    static constexpr u32 kValues[] = {0, 0x80000000, 0x3f800000, 0xbf800000, 0x3f800000, 0xc0400000, 0x41200000, 0xbe99999a, 0x3f000000, 0xc2c80000};
    // in a wild program also what makes a NaN, and denormals
    static constexpr u32 kWild[] = {0x7f800000, 0xff800000, 0x7fffffff, 0xffc00000, 0x00000001, 0x80012345, 0x7f7fffff, 0x007fffff};
    const bool wild = r(3) == 0;
    for (u32 i = 4; i < 128; ++i) p.vf[i] = wild && r(4) == 0 ? kWild[r(std::size(kWild))] : kValues[r(std::size(kValues))];
    // nothing negative to begin with: then the only sign may be that of a NaN an invalid operation makes
    static constexpr u32 kPositive[] = {0, 0x3f800000, 0x7f800000, 0x41200000, 0x7fffffff, 0x3f000000};
    const bool positive = r.positive = seed % 5 == 0;
    if (positive)
        for (u32 i = 4; i < 128; ++i) p.vf[i] = kPositive[r(std::size(kPositive))];
    p.vf[3] = 0x3f800000;
    for (u32& v : p.acc) v = positive ? kPositive[r(std::size(kPositive))] : kValues[r(std::size(kValues))];
    const u32 blocks = 2 + r(5), readers = r(3) == 0 ? 0 : r(5);
    const auto pair = [&](u32 lower, u32 upper) { p.code.push_back(lower); p.code.push_back(upper); };
    const auto here = [&] { return static_cast<u32>(p.code.size() / 2); };
    // an outer loop comes back, from the region behind a JR, to blocks another region has: a link out of that one
    const bool outer = r(3) == 0, quiet = r(3) == 0;
    const auto plain = [&](u32 n) { while (n--) pair(RandomLower(r, readers), RandomUpper(r, quiet)); };
    if (outer) pair((0x08u << 25) | (13u << 16) | (2 + r(3)), NOP_U); // IADDIU VI13, VI0, turns
    const u32 outerHead = here();
    // a D or a T bit (they stop nothing unless FBRST says so): a region does not take such a block, so there is a link out to it
    const u32 stopBlock = r(3) ? blocks : 1 + r(blocks - 1);
    for (u32 b = 0; b < blocks; ++b)
    {
        if (b == stopBlock)
            pair(NOP_L, RandomUpper(r, quiet) | (1u << (27 + r(2))));
        const u32 kind = r(5);
        if (kind < 2) // a loop
        {
            pair((0x08u << 25) | (14u << 16) | (1 + r(4)), RandomUpper(r, quiet)); // IADDIU VI14, VI0, turns
            plain(r(3));
            const u32 head = here();
            plain(1 + r(9));
            pair((0x09u << 25) | (14u << 16) | (14u << 11) | 1u, RandomUpper(r, quiet)); // ISUBIU VI14, VI14, 1
            pair(NOP_L, RandomUpper(r, quiet)); // the branch sees the new count
            pair((0x29u << 25) | (14u << 11) | ((head - here() - 1) & 0x7ff), RandomUpper(r, quiet)); // IBNE VI0, VI14
        }
        else if (kind == 2) // a branch over the next pairs, or not
        {
            plain(1 + r(6));
            const u32 over = 2 + r(8);
            pair(((r(2) ? 0x28u : 0x29u) << 25) | ((9 + r(4)) << 16) | ((9 + r(4)) << 11) | over, RandomUpper(r, quiet));
            plain(over);
        }
        else if (kind == 3) // JR: the region leaves to microVU, which finds the next block at run time
        {
            const u32 at = here(), before = 1 + r(6), over = 2 + r(3);
            pair((0x08u << 25) | (15u << 16) | (0x80 / 8 + at + 1 + before + over + 1), RandomUpper(r, quiet)); // IADDIU VI15, VI0, target
            plain(before);
            pair((0x24u << 25) | (15u << 11), RandomUpper(r, quiet));
            plain(over);
        }
        else // B
        {
            plain(1 + r(6));
            const u32 over = 2 + r(3);
            pair((0x20u << 25) | over, RandomUpper(r, quiet));
            plain(over);
        }
        plain(1 + r(2));
    }
    if (outer)
    {
        pair((0x09u << 25) | (13u << 16) | (13u << 11) | 1u, RandomUpper(r, quiet)); // ISUBIU VI13, VI13, 1
        pair(NOP_L, RandomUpper(r, quiet));
        pair((0x29u << 25) | (13u << 11) | ((outerHead - here() - 1) & 0x7ff), RandomUpper(r, quiet)); // IBNE VI0, VI13
        plain(1);
    }
    plain(r(6));
    // the end, sometimes on a conditional branch
    pair(r(3) ? NOP_L : ((0x29u << 25) | ((9 + r(4)) << 16) | ((9 + r(4)) << 11) | 1u), RandomUpper(r, quiet) | (1u << 30));
    pair(NOP_L, r(2) ? NOP_U : RandomUpper(r, quiet));
    return p;
}

// With the extra clamps every reader of ACC clamps it first, and microVU's clamp stays in the register it keeps ACC in or gets lost
// with that register, as its allocation happens to go. So there an infinity or a NaN and what the clamp makes of it are the same ACC.
bool SameAcc(const VURegs& a, const VURegs& b)
{
    const auto word = [](u32 v) {
        if (!EmuConfig.Cpu.Recompiler.vu1ExtraOverflow || (v & 0x7f800000) != 0x7f800000)
            return v;
        const bool nan = v & 0x7fffff;
        return 0x7f7fffffu | (nan && !EmuConfig.Cpu.Recompiler.vu1SignOverflow ? 0 : v & 0x80000000);
    };
    for (int i = 0; i < 4; ++i)
        if (word(a.ACC.UL[i]) != word(b.ACC.UL[i]))
            return false;
    return true;
}

bool Same(const Snapshot& a, const Snapshot& b)
{
    return !std::memcmp(a.regs.VF, b.regs.VF, sizeof(a.regs.VF)) && !std::memcmp(a.regs.VI, b.regs.VI, sizeof(a.regs.VI)) &&
        SameAcc(a.regs, b.regs) && a.memory == b.memory && a.busy == b.busy &&
        a.regs.cycle == b.regs.cycle &&
        SameStatusRings(a.regs, b.regs) &&
        !std::memcmp(a.regs.micro_macflags, b.regs.micro_macflags, sizeof(a.regs.micro_macflags)) &&
        !std::memcmp(a.regs.micro_clipflags, b.regs.micro_clipflags, sizeof(a.regs.micro_clipflags));
}

// Without the current halves of STATUS. A program with the flag hack that stops at the end of a time slice goes on in any variant
// of the next block, and one that takes the newest instance for an older one reads the current flags of an update that nobody was
// to read: they are nobody's flags in any case.
Snapshot WithoutCurrent(Snapshot s)
{
    s.regs.VI[REG_STATUS_FLAG].UL &= ~0x3fu;
    for (u32& ring : s.regs.micro_statusflags)
        ring &= ~0x3ff00u;
    return s;
}

// With the flag hack microVU finds a block by a key without its place in the status ring, and then may read an older instance than
// the newest one (a program of the form "FSSET, branch to a block compiled for another way in" ends with the STATUS from before it).
// The background compiler keeps its blocks apart in some of those cases, so there it is compared with itself without RelaxStatus.
constexpr int kWithout = -1;
bool Hack(u32 seed) { return (seed >> 2) & 1; }

void Configure(u32 seed, int mutation, bool region)
{
    EmuConfig.Speedhacks.vuFlagHack = Hack(seed);
    EmuConfig.Cpu.Recompiler.vu1Overflow = ((seed >> 3) & 3) != 0;
    EmuConfig.Cpu.Recompiler.vu1ExtraOverflow = ((seed >> 3) & 3) >= 2;
    EmuConfig.Cpu.Recompiler.vu1SignOverflow = ((seed >> 3) & 3) >= 3;
    // 11 to 13: the rules of RegionTier::headMutation; 10 and 20: only that one, only RelaxStatus left as it was
    vuaot::RegionTier::statusMutation = mutation == 20 ? -1 : mutation >= 10 ? 0 : mutation;
    vuaot::NodeLowering::macMutation = mutation == 21 || mutation == 22 ? mutation - 20 : mutation == kWithout ? -1 : 0;
    vuaot::NodeLowering::clipMutation = mutation > 22 && mutation < 26 ? mutation - 22 : 0;
    vuaot::NodeLowering::nanMutation = mutation > 25 ? mutation - 25 : 0;
    if (mutation > 20) mutation = 0;
    vuaot::RegionTier::packAll = mutation == kWithout;
    vuaot::RegionTier::headMutation = mutation == 20 ? 0 : mutation >= 10 ? (mutation == 10 ? -1 : mutation - 10) : mutation == kWithout ? -1 : 0;
    EmuConfig.Cpu.Recompiler.EnableVUAot = region;
}

u32 Budget(u32 seed)
{
    static constexpr u32 kBudgets[] = {4096, 4096, 40, 12};
    return kBudgets[seed & 3];
}

// STATUS_SHRINK: the smallest program that still differs, by taking instructions of this one away.
void Shrink(u32 seed, int rule)
{
    Program p = RandomProgram(seed);
    const auto wrong = [&] {
        Configure(seed, kWithout, Hack(seed));
        const Snapshot a = RunVU(1, true, p.code, 0x80, 0, Budget(seed), false, nullptr, p.vf.data(), p.acc.data());
        Configure(seed, rule, true);
        const Snapshot b = RunVU(1, true, p.code, 0x80, 0, Budget(seed), false, nullptr, p.vf.data(), p.acc.data());
        // (a program that lost the end of its loop is stopped anywhere, with copies in the ring that nobody reads any more)
        return !a.busy && !b.busy && !Same(a, b);
    };
    if (!wrong())
        return;
    for (bool again = true; again;)
    {
        again = false;
        for (u32& word : p.code)
        {
            const u32 old = word, nop = (&word - p.code.data()) & 1 ? (NOP_U | (word & (1u << 30))) : NOP_L;
            if (old == nop) continue;
            word = nop;
            if (wrong()) again = true;
            else word = old;
        }
    }
    wrong();
    // the STATUS ring and the cycles by the size of the first slice: microVU, the region without the rules, the region
    for (u32 budget = 4; budget < 80; budget += 4)
    {
        std::printf("SLICE %u:", budget);
        for (int i = 0; i < 3; ++i)
        {
            Configure(seed, i == 2 ? rule : kWithout, i > 0);
            const Snapshot at = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
            std::printf("  %08x at %u", at.regs.micro_statusflags[0], static_cast<u32>(at.regs.cycle));
        }
        std::printf("\n");
    }
    std::printf("PROGRAM %u hack %d clamp %u budget %u:", seed, EmuConfig.Speedhacks.vuFlagHack ? 1 : 0, (seed >> 3) & 3, Budget(seed));
    for (const u32 w : p.code) std::printf(" %08x", w);
    std::printf("\n");
}

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0, entered = 0, unsteady = 0; u64 relaxed = 0, heads = 0, links = 0, macLanes = 0, clips = 0, noNans = 0, moves = 0, unlike = 0, nobodys = 0, later = 0, runs = 0; };

// `rule`: STATUS_RULE of the environment, -1 to see what the same programs do without RelaxStatus.
Result Run(u32 from, u32 count, int mutation, u32 stopAfter, int rule = 0)
{
    Result out;
    const u64 relaxed = vuaot::RegionTier::statusRelaxed.load(), heads = vuaot::RegionTier::headsLeft.load(), links = vuaot::RegionTier::headLinks.load(), macLanes = vuaot::NodeLowering::macLanes.load(), clips = vuaot::NodeLowering::clipShared.load(), noNans = vuaot::NodeLowering::noNans.load(), moves = vuaot::RegionTier::headMoves.load(), later = vuaot::NodeLowering::nansLater.load(), runs = vuaot::NodeLowering::laneRuns.load();
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        const Program p = RandomProgram(seed);
        const u32 budget = Budget(seed);
        if (std::getenv("STATUS_DIAG"))
        {
            std::printf("DIAG %u:", seed);
            for (int i = 0; i < 6; ++i)
            {
                Configure(seed, kWithout, i >= 2 && i < 5);
                const Snapshot at = RunVU(1, i != 5, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
                std::printf(" %s %03x/%08x", i < 2 ? "micro" : i < 5 ? "region" : "interpreter", at.regs.VI[REG_STATUS_FLAG].UL, at.regs.micro_statusflags[0]);
            }
            std::printf("\n");
            continue;
        }
        if (std::getenv("STATUS_TELL"))
        {
            std::printf("SEED %u\n", seed);
            std::printf("PROGRAM %u hack %d clamp %u budget %u:", seed, Hack(seed), (seed >> 3) & 3, budget);
            for (const u32 w : p.code) std::printf(" %08x", w);
            std::printf("\n");
            std::fflush(stdout);
        }
        Configure(seed, kWithout, Hack(seed));
        const Snapshot baseline = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
        if (std::getenv("STATUS_TELL"))
        {
            std::printf("BASELINE %u busy %x cycles %llu\n", seed, baseline.busy, static_cast<unsigned long long>(baseline.regs.cycle));
            std::fflush(stdout);
        }
        if (!mutation && !(seed & 1))
        {
            // microVU alone: what it made of this program behind another one, and behind this one itself
            Configure(seed, kWithout, false);
            const Snapshot again = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
            RunVU(1, true, RandomProgram(seed ^ 0x5555).code, 0x80, 0, budget);
            const Snapshot behind = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
            out.unsteady += !Same(again, behind);
        }
        const u64 entered = mvu_aot::EntryCount();
        Configure(seed, mutation ? mutation : rule, true);
        const Snapshot region = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
        if (!mutation && Hack(seed))
        {
            // what the program leaves without the flag hack
            Configure(seed, kWithout, false);
            EmuConfig.Speedhacks.vuFlagHack = false;
            const Snapshot exact = RunVU(1, true, p.code, 0x80, 0, budget, false, nullptr, p.vf.data(), p.acc.data());
            Configure(seed, rule, true);
            out.unlike += exact.regs.VI[REG_STATUS_FLAG].UL != region.regs.VI[REG_STATUS_FLAG].UL;
        }
        out.programs++;
        out.entered += mvu_aot::EntryCount() > entered;
        if (!mutation && Hack(seed) && budget < 4096 && !Same(baseline, region) && Same(WithoutCurrent(baseline), WithoutCurrent(region)))
        {
            // the same program in one slice has to be right to the bit
            Configure(seed, kWithout, true);
            const Snapshot whole = RunVU(1, true, p.code, 0x80, 0, 1 << 20, false, nullptr, p.vf.data(), p.acc.data());
            Configure(seed, rule, true);
            if (Same(whole, RunVU(1, true, p.code, 0x80, 0, 1 << 20, false, nullptr, p.vf.data(), p.acc.data())))
            {
                out.nobodys++;
                continue;
            }
        }
        if (!Same(baseline, region))
        {
            if (!out.wrong++) out.firstWrong = seed;
            if (!mutation)
                std::printf("WRONG %u hack %d clamp %u budget %u status %08x %08x\n", seed, EmuConfig.Speedhacks.vuFlagHack ? 1 : 0, (seed >> 3) & 3, budget,
                    baseline.regs.VI[REG_STATUS_FLAG].UL, region.regs.VI[REG_STATUS_FLAG].UL);
            if (!mutation && out.wrong <= 4)
            {
                char name[64];
                std::snprintf(name, sizeof(name), "status program %u", seed);
                Compare(baseline, region, name);
                std::printf("PROGRAM %u hack %d clamp %u budget %u:", seed, EmuConfig.Speedhacks.vuFlagHack ? 1 : 0, (seed >> 3) & 3, budget);
                for (const u32 w : p.code) std::printf(" %08x", w);
                std::printf("\n");
                for (u32 i = 0; i < 32; ++i)
                    if (std::memcmp(&baseline.regs.VF[i], &region.regs.VF[i], 16))
                        std::printf("VF%u %08x %08x %08x %08x, in the region %08x %08x %08x %08x\n", i, baseline.regs.VF[i].UL[0], baseline.regs.VF[i].UL[1],
                            baseline.regs.VF[i].UL[2], baseline.regs.VF[i].UL[3], region.regs.VF[i].UL[0], region.regs.VF[i].UL[1], region.regs.VF[i].UL[2],
                            region.regs.VF[i].UL[3]);
                for (u32 i = 0; i < 9; ++i)
                    std::printf("IN VF%u %08x %08x %08x %08x\n", i, p.vf[i * 4], p.vf[i * 4 + 1], p.vf[i * 4 + 2], p.vf[i * 4 + 3]);
                std::printf("RINGS %u status %08x %08x cycles %u %u\n", seed, baseline.regs.micro_statusflags[0], region.regs.micro_statusflags[0],
                    baseline.regs.cycle, region.regs.cycle);
            }
        }
    }
    vuaot::RegionTier::statusMutation = 0;
    vuaot::RegionTier::headMutation = 0;
    vuaot::RegionTier::packAll = false;
    out.moves = vuaot::RegionTier::headMoves.load() - moves;
    out.later = vuaot::NodeLowering::nansLater.load() - later;
    out.runs = vuaot::NodeLowering::laneRuns.load() - runs;
    out.heads = vuaot::RegionTier::headsLeft.load() - heads;
    vuaot::NodeLowering::macMutation = 0;
    vuaot::NodeLowering::clipMutation = 0;
    vuaot::NodeLowering::nanMutation = 0;
    out.noNans = vuaot::NodeLowering::noNans.load() - noNans;
    out.clips = vuaot::NodeLowering::clipShared.load() - clips;
    out.macLanes = vuaot::NodeLowering::macLanes.load() - macLanes;
    out.links = vuaot::RegionTier::headLinks.load() - links;
    out.relaxed = vuaot::RegionTier::statusRelaxed.load() - relaxed;
    return out;
}
} // namespace vustatus

void RunVuStatusRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU status test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::ForceSynchronous(true);
    mvu_aot::CountEntries(true);
    // A program without an instruction that writes a flag, whose end is on a conditional branch: microVU looked for one round and
    // round micro memory (_mVUflagPass) and never came back.
    for (const bool region : {false, true})
        for (const u32 second : {NOP_L, (0x08u << 25) | (9u << 16) | 1u})
        {
            vustatus::Configure(0, vustatus::kWithout, region);
            const std::vector<u32> code{NOP_L, NOP_U, (0x29u << 25) | (9u << 16) | (10u << 11) | 2u, NOP_U, NOP_L, NOP_U, second, NOP_U,
                (0x29u << 25) | (11u << 16) | (12u << 11) | 2u, NOP_U | (1u << 30), NOP_L, NOP_U};
            const Snapshot end = RunVU(1, true, code, 0x80, 0, 4096);
            Check(!end.busy, "the search for a flag write ends in a program without one");
        }
    const char* const env = std::getenv("STATUS_SEED");
    const char* const programs = std::getenv("STATUS_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 3000;
    const char* const rule = std::getenv("STATUS_RULE");
    if (const char* const shrink = std::getenv("STATUS_SHRINK"))
        vustatus::Shrink(static_cast<u32>(std::atoi(shrink)), rule ? std::atoi(rule) : 0);
    const auto good = vustatus::Run(from, count, 0, count, rule ? std::atoi(rule) : 0);
    std::printf("STATUS programs=%u in a region=%u wrong=%u first=%u relaxed=%llu\n", good.programs, good.entered, good.wrong, good.firstWrong,
        static_cast<unsigned long long>(good.relaxed));
    Check(good.wrong == 0, "random VU1 programs leave what they leave without the rule, and what microVU leaves");
    std::printf("STATUS programs microVU makes something else of behind another one: %u\n", good.unsteady);
    Check(good.unsteady == 0, "what microVU makes of a program does not depend on the one before");
    Check(good.entered > count / 2, "most of the programs run in a region");
    Check(good.relaxed > count, "updates whose current flags nobody reads are found");
    std::printf("STATUS nodes that leave the newest instance to the ways out: %llu, links out that make it: %llu\n", static_cast<unsigned long long>(good.heads),
        static_cast<unsigned long long>(good.links));
    Check(good.heads > count / 4, "nodes that leave the newest instance to the ways out are found");
    static constexpr const char* kBroken[] = {"readers", "exits to microVU", "program ends", "newest instance at a bail", "newest instance at a link out",
        "accumulators in the newest instance", "negative NaN in a MAC word", "negative zero in a MAC word",
        "own limit of a CLIP", "older CLIPs", "mask of an FMAND", "results that may be a NaN", "negative NaN in the accumulators", "right constant in an integer operation", "links that move the newest instance", "newest instance wherever microVU may look for it",
        "sum of the ACC that had the NaN", "product without a NaN of its own", "lanes from before a run of updates",
        "negative zeros in the accumulators", "positive zeros in the accumulators"};
    std::printf("STATUS MAC words of one lane: %llu\n", static_cast<unsigned long long>(good.macLanes));
    Check(good.macLanes > count / 4, "MAC words of one lane are found");
    std::printf("STATUS CLIPs with the limit of another one: %llu\n", static_cast<unsigned long long>(good.clips));
    Check(good.clips > count / 8, "CLIPs share a limit");
    std::printf("STATUS results that are no NaN: %llu\n", static_cast<unsigned long long>(good.noNans));
    Check(good.noNans > count, "results that are no NaN are found");
    std::printf("STATUS updates that leave the NaN to a later one: %llu, runs of updates with lanes put aside: %llu\n", static_cast<unsigned long long>(good.later),
        static_cast<unsigned long long>(good.runs));
    Check(good.later > count / 4, "updates leave the NaN to the sum their ACC goes into");
    Check(good.runs > count / 40, "runs of updates put lanes aside");
    std::printf("STATUS links that move the newest instance: %llu; another STATUS than without the flag hack: %u\n", static_cast<unsigned long long>(good.moves), good.unlike);
    std::printf("STATUS programs that end with current flags nobody was to read: %u\n", good.nobodys);
    Check(good.nobodys <= count / 1000, "a time slice changes the current flags in hardly any program");
    Check(good.moves > count / 20, "links that move the newest instance are found");
    for (int i = 0; i < 21; ++i)
    {
        const int mutation = i < 3 ? i + 1 : i < 6 ? i + 8 : i < 14 ? i + 15 : i < 16 ? i : i + 13;
        const auto bad = vustatus::Run(from, count * 4, mutation, 1);
        std::printf("STATUS without its %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
}
