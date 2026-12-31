// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite vu-mem-rand: the loads and stores of a block that go through the same VI take one pointer, with its LQI / SQI / IADDIU steps in
// their offsets, and steps nobody reads any more are taken together (Lowerer::ShareAddresses). Random VU1 programs with all the
// instructions that touch the data memory, addresses near its end and past it, XGKICKs in between, in the background compiler
// against microVU. Then the same with the rule broken in four ways, which the programs have to notice.

namespace vumem
{
using vustatus::Rand;

// VI1-6 are addresses, VI7-10 come out of the memory and are addresses now and then, VI11 is the packet of the XGKICK, VI13 and VI14
// count loops. VF21 holds an empty GIF packet.
u32 RandomLower(Rand& r)
{
    const u32 base = r(12) ? 1 + r(6) : 7 + r(4), vf = 1 + r(20), mask = (r(3) ? 15 : 1 + r(15)) << 21, lane = (8u >> r(4)) << 21, vi = 7 + r(4);
    static constexpr int kNear[] = {0, 1, 2, 3, 4, 5, 8, -1, -2, 16, 100, -100, 300, 1000, 1023, -1024};
    const u32 imm = static_cast<u32>(kNear[r(std::size(kNear))]) & 0x7ff;
    switch (r(16))
    {
        case 0: case 1: return (0x00u << 25) | mask | (vf << 16) | (base << 11) | imm;               // LQ
        case 2: case 3: return (0x01u << 25) | mask | (base << 16) | (r(22) << 11) | imm;            // SQ
        case 4: case 5: return (0x40u << 25) | mask | (vf << 16) | (base << 11) | 0x37c;             // LQI
        case 6: case 7: return (0x40u << 25) | mask | (base << 16) | (r(22) << 11) | 0x37d;          // SQI
        case 8: return (0x40u << 25) | mask | (vf << 16) | (base << 11) | 0x37e;                     // LQD
        case 9: return (0x40u << 25) | mask | (base << 16) | (r(22) << 11) | 0x37f;                  // SQD
        case 10: return (0x04u << 25) | lane | (vi << 16) | (base << 11) | imm;                      // ILW
        case 11: return (0x05u << 25) | mask | (vi << 16) | (base << 11) | imm;                      // ISW
        case 12: return (0x40u << 25) | (r(2) ? lane : mask & ~0u) | (vi << 16) | (base << 11) | (0x3ff); // ISWR
        case 13:                                                                                     // IADDIU, ISUBIU of an address
        {
            const u32 k = r(4) ? r(12) : r(0x8000);
            return ((r(2) ? 0x08u : 0x09u) << 25) | ((k & 0x7800) << 10) | (base << 16) | ((r(3) ? base : 1 + r(6)) << 11) | (k & 0x7ff);
        }
        case 14: return (0x40u << 25) | (base << 16) | ((r(2) ? base : 1 + r(6)) << 11) | (r(32) << 6) | 0x32; // IADDI
        default: return r(2) ? NOP_L : (0x40u << 25) | ((1 + r(6)) << 16) | ((1 + r(6)) << 11) | (base << 6) | (r(2) ? 0x30 : 0x35); // IADD, IOR
    }
}

struct Program
{
    std::vector<u32> code;
    std::array<u32, 128> vf{};
    std::array<u32, 16> vi{};
};

Program RandomProgram(u32 seed)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; ++i) r(2);
    Program p;
    for (u32 i = 4; i < 128; ++i) p.vf[i] = r(0x10000) << 16 | r(0x10000);
    p.vf[3] = 0x3f800000;
    p.vf[21 * 4] = 0x8000; p.vf[21 * 4 + 1] = p.vf[21 * 4 + 2] = p.vf[21 * 4 + 3] = 0; // NLOOP 0, EOP
    static constexpr u32 kStart[] = {0, 1, 0x3fe, 0x3ff, 0x400, 0x7ff, 0xffff, 0xfff0, 0x100, 0x200, 0x3f0, 0x8000};
    for (u32 i = 1; i < 16; ++i) p.vi[i] = r(4) ? kStart[r(std::size(kStart))] : r(0x10000);
    const auto pair = [&](u32 lower) {
        p.code.push_back(lower);
        p.code.push_back(r(5) ? NOP_U : (15u << 21) | ((1 + r(20)) << 16) | ((1 + r(20)) << 11) | 0x13c); // ITOF0
    };
    const auto here = [&] { return static_cast<u32>(p.code.size() / 2); };
    const auto plain = [&](u32 n) {
        while (n--)
        {
            pair(RandomLower(r));
            if (r(12))
                continue;
            // a load of some lanes of what was just stored, and then the vector the store took them from gets something else
            const u32 from = 1 + r(20), base = 1 + r(6), imm = r(4);
            pair((0x01u << 25) | (15u << 21) | (base << 16) | (from << 11) | imm);
            pair((0x00u << 25) | ((1 + r(15)) << 21) | ((1 + r(20)) << 16) | (base << 11) | imm);
            p.code.push_back(r(2) ? NOP_L : RandomLower(r));
            p.code.push_back(((r(4) ? 15 : 1 + r(15)) << 21) | (from << 16) | ((1 + r(20)) << 11) | 0x13c); // ITOF0
        }
    };
    const u32 blocks = 2 + r(4);
    for (u32 b = 0; b < blocks; ++b)
    {
        if (r(3) == 0) // an empty packet, and nothing over it until it is gone
        {
            pair((0x08u << 25) | (11u << 16) | 0x250u);
            pair((0x01u << 25) | (15u << 21) | (11u << 16) | (21u << 11));
            plain(r(2));
            pair((0x01u << 25) | (15u << 21) | (11u << 16) | (21u << 11));
            pair(0x800006fcu | (11u << 11));
            pair(NOP_L);
            pair(NOP_L);
        }
        if (r(2)) // a loop
        {
            pair((0x08u << 25) | (14u << 16) | (1 + r(5)));
            plain(r(3));
            const u32 head = here();
            plain(2 + r(16));
            pair((0x09u << 25) | (14u << 16) | (14u << 11) | 1u);
            pair(NOP_L);
            pair((0x29u << 25) | (14u << 11) | ((head - here() - 1) & 0x7ff)); // IBNE VI0, VI14
        }
        else
        {
            plain(1 + r(8));
            const u32 over = 2 + r(8);
            pair(((r(2) ? 0x28u : 0x29u) << 25) | ((7 + r(4)) << 16) | ((1 + r(6)) << 11) | over);
            plain(over);
        }
        plain(1 + r(4));
    }
    p.code.push_back(NOP_L); p.code.push_back(NOP_U | (1u << 30));
    p.code.push_back(RandomLower(r)); p.code.push_back(NOP_U);
    return p;
}

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0, entered = 0; u64 shared = 0, merged = 0, kept = 0; };

Snapshot RunOne(const Program& p, u32 seed, int mutation, bool region)
{
    vustatus::Configure((seed & 3) << 3, 0, region);
    vuaot::NodeLowering::memMutation = mutation;
    return RunVU(1, true, p.code, 0x80, 0, seed & 1 ? 4096 : 24, false, nullptr, p.vf.data(), nullptr, p.vi.data());
}

// MEM_SHRINK: the smallest program that still differs, by taking instructions of this one away.
void Shrink(u32 seed)
{
    Program p = RandomProgram(seed);
    const auto wrong = [&] {
        const Snapshot a = RunOne(p, seed, 0, false), b = RunOne(p, seed, 0, true);
        return !a.busy && !b.busy && !(vustatus::Same(a, b) && a.gif == b.gif);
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
    Compare(RunOne(p, seed, 0, false), RunOne(p, seed, 0, true), "the shrunk program");
    // where the memory differs: the interpreter, microVU, the region without the shared pointers, the region
    {
        const Snapshot by[] = {RunVU(1, false, p.code, 0x80, 0, seed & 1 ? 4096 : 24, false, nullptr, p.vf.data(), nullptr, p.vi.data()), RunOne(p, seed, 0, false), RunOne(p, seed, -1, true), RunOne(p, seed, 0, true)};
        for (u32 at = 0; at < 0x4000; at += 4)
        {
            u32 w[4];
            for (int i = 0; i < 4; ++i) std::memcpy(&w[i], &by[i].memory[at], 4);
            if (w[1] != w[3] || w[1] != w[2]) std::printf("AT %x.%u: %08x %08x %08x %08x\n", at / 16, at / 4 % 4, w[0], w[1], w[2], w[3]);
        }
        for (u32 i = 1; i < 21; ++i)
            std::printf("VF%u %08x %08x %08x %08x\n", i, p.vf[i * 4], p.vf[i * 4 + 1], p.vf[i * 4 + 2], p.vf[i * 4 + 3]);
    }
    std::printf("PROGRAM %u hack 0 clamp %u budget 0:", seed, seed & 3);
    for (const u32 w : p.code) std::printf(" %08x", w);
    std::printf("\nVI");
    for (const u32 v : p.vi) std::printf(" %x", v);
    std::printf("\n");
}

Result Run(u32 from, u32 count, int mutation, u32 stopAfter)
{
    Result out;
    const u64 shared = vuaot::NodeLowering::memShared.load(), merged = vuaot::NodeLowering::stepsMerged.load(), kept = vuaot::NodeLowering::lanesKept.load();
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        const Program p = RandomProgram(seed);
        const Snapshot baseline = RunOne(p, seed, 0, false);
        const u64 entered = mvu_aot::EntryCount();
        const Snapshot region = RunOne(p, seed, mutation, true);
        out.programs++;
        out.entered += mvu_aot::EntryCount() > entered;
        if (vustatus::Same(baseline, region) && baseline.gif == region.gif)
            continue;
        if (!out.wrong++) out.firstWrong = seed;
        if (!mutation && out.wrong <= 3)
        {
            std::printf("WRONG %u\n", seed);
            char name[64];
            std::snprintf(name, sizeof(name), "memory program %u", seed);
            Compare(baseline, region, name);
            std::printf("PROGRAM %u hack 0 clamp %u budget 0:", seed, seed & 3);
            for (const u32 w : p.code) std::printf(" %08x", w);
            std::printf("\n");
        }
    }
    vuaot::NodeLowering::memMutation = 0;
    out.shared = vuaot::NodeLowering::memShared.load() - shared;
    out.merged = vuaot::NodeLowering::stepsMerged.load() - merged;
    out.kept = vuaot::NodeLowering::lanesKept.load() - kept;
    return out;
}
} // namespace vumem

void RunVuMemRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU memory test memory");
        return;
    }
    Check(vu1MemTwice != nullptr, "VU1's memory is mapped twice in a row");
    if (!vu1MemTwice)
        return;
    bool same = true;
    for (u32 i = 0; i < 0x4000; i += 4)
    {
        vu1MemHome[i] = static_cast<u8>(i * 7 + 1);
        same &= VU1.Mem == vu1MemTwice && vu1MemTwice[i] == vu1MemHome[i] && vu1MemTwice[i + 0x4000] == vu1MemHome[i];
        vu1MemTwice[i + 0x4000] ^= 0x5a;
        same &= vu1MemHome[i] == static_cast<u8>((i * 7 + 1) ^ 0x5a);
    }
    Check(same, "both views show the same memory");
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    mvu_aot::ForceSynchronous(true);
    mvu_aot::CountEntries(true);
    const char* const env = std::getenv("MEM_SEED");
    const char* const programs = std::getenv("MEM_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 3000;
    if (const char* const shrink = std::getenv("MEM_SHRINK"))
        vumem::Shrink(static_cast<u32>(std::atoi(shrink)));
    vuaot::NodeLowering::kickClobbers = true;
    const auto good = vumem::Run(from, count, 0, count);
    std::printf("MEM programs=%u in a region=%u wrong=%u first=%u accesses by a pointer another one made=%llu steps taken together=%llu lanes kept=%llu\n", good.programs, good.entered,
        good.wrong, good.firstWrong, static_cast<unsigned long long>(good.shared), static_cast<unsigned long long>(good.merged), static_cast<unsigned long long>(good.kept));
    Check(good.wrong == 0, "random VU1 programs leave what microVU leaves");
    Check(good.entered > count / 2, "most of the programs run in a region");
    Check(good.shared > count * 4, "accesses share a pointer");
    Check(good.merged > count / 4, "steps of a VI are taken together");
    Check(good.kept > count / 100, "lanes of what another vector held are kept");
    static constexpr const char* kBroken[] = {"steps in the offsets", "wrap at the end of the memory", "sums of steps", "lanes another vector held"};
    for (int i = 0; i < 4; ++i)
    {
        const auto bad = vumem::Run(from, count, i + 1, 1);
        std::printf("MEM without its %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    const u64 far = vuaot::AccessPairs::far;
    std::printf("MEM halfwords far behind their base=%llu\n", static_cast<unsigned long long>(far));
    Check(far > count / 20, "far halfwords are read by one instruction");
    vuaot::AccessPairs::mutation = 3;
    const auto low = vumem::Run(from, count, 99, 1); // (99: no rule of the lowering, and nothing told)
    vuaot::AccessPairs::mutation = 0;
    std::printf("MEM with far halfwords 4 KB too low: noticed by program %u of %u\n", low.firstWrong, low.programs);
    Check(low.wrong != 0, "the programs notice the broken rule");
    for (int i = 1; i <= 2; ++i)
    {
        vuaot::NodeLowering::kickMutation = i;
        const auto lost = vumem::Run(from, count, 99, 1);
        vuaot::NodeLowering::kickMutation = 0;
        std::printf("MEM with a %s register lost in a kick: noticed by program %u of %u\n", i == 1 ? "vector" : "general", lost.firstWrong, lost.programs);
        Check(lost.wrong != 0, "the programs notice the broken rule");
    }
    vuaot::NodeLowering::kickClobbers = false;
    const auto alone = vumem::Run(from, count / 4, -1, count);
    Check(alone.wrong == 0 && !alone.shared, "and every address made by itself gives the same");
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    mvu_aot::CountEntries(false);
    mvu_aot::ForceSynchronous(false);
}
