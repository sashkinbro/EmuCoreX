// SPDX-License-Identifier: GPL-3.0+
// Starts of VU1 programs by the short way (mvu_aot::Start), in a random life of a game: programs replaced by others at the same
// addresses, entered at two places, stopped in the middle and resumed, settings changed, resets, regions made meanwhile on the worker.
// Every short start is compared with what the long way finds, and every program with what it has to compute.
namespace vustart
{
struct Rand
{
    u32 state;
    u32 operator()(u32 n)
    {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) % n;
    }
};
struct Result
{
    u32 runs = 0, wrong = 0, unfinished = 0, resumed = 0, afterReset = 0, withdrawn = 0, evicted = 0;
    u64 hits = 0, bad = 0;
};
constexpr u32 kSlots = 4, kImages = 3;
u32 Address(u32 slot) { return 0x100 + slot * 0x600; }
u32 Step(u32 slot, u32 image) { return 1 + slot * 5 + image * 7; }
u32 Rounds(u32 slot, u32 image) { return 2 + slot + image * 3; }
u32 Mark(u32 slot, u32 image) { return 0x100 + slot * 16 + image; }
// How many pairs are before the loop: the head is somewhere else in every image.
u32 Head(u32 image) { return 1 + image; }

std::vector<u32> Code(u32 slot, u32 image)
{
    const auto iaddiu = [](u32 it, u32 is, u32 imm) { return (0x08u << 25) | ((imm & 0x7800) << 10) | (it << 16) | (is << 11) | (imm & 0x7ff); };
    const u32 add = (15u << 21) | (2u << 16) | (1u << 11) | (3u << 6) | 0x28u, mul = (15u << 21) | (2u << 16) | (1u << 11) | (4u << 6) | 0x2au;
    std::vector<u32> code;
    // (the last image leaves nothing in the pipeline: resumed in the middle, it is at another address with an empty one)
    const bool plain = image == kImages - 1;
    const auto put = [&](u32 lower, u32 upper = NOP_U) { code.insert(code.end(), {lower, plain && !(upper >> 30 & 1) ? NOP_U : upper}); };
    put(iaddiu(5, 0, Rounds(slot, image)), add);
    for (u32 i = 1; i < Head(image); ++i) put(NOP_L, mul);
    const s32 head = static_cast<s32>(code.size() / 2);
    put(iaddiu(6, 6, Step(slot, image)), add);
    for (u32 i = 0; i < slot; ++i) put(NOP_L, i & 1 ? add : mul);
    put((0x09u << 25) | (5u << 16) | (5u << 11) | 1u, mul);                // ISUBIU VI5
    put(plain ? NOP_L : 0x800003bcu | (1u << 11) | (2u << 16));                            // DIV: Q is on its way when the block ends
    put((0x29u << 25) | (5u << 11) | (static_cast<u32>(head - static_cast<s32>(code.size() / 2) - 1) & 0x7ff), add); // IBNE VI5
    put(NOP_L, mul);
    put(iaddiu(10, 0, Mark(slot, image)));
    put(NOP_L, NOP_U | (1u << 30));
    put(NOP_L);
    return code;
}

Result Run(u32 seed, u32 steps, int mutation, bool tell)
{
    Rand r{seed * 2654435761u | 1u};
    Result out;
    EmuConfig.Cpu.Recompiler.vu1Overflow = true;
    CpuMicroVU1.Reset();
    mvu_aot::BreakStartsForTest(mutation);
    mvu_aot::CheckStartsForTest(true);
    u32 images[kSlots];
    const auto upload = [&](u32 slot, u32 image) {
        const std::vector<u32> code = Code(slot, image);
        const u32 bytes = static_cast<u32>(code.size() * 4);
        CpuMicroVU1.Clear(Address(slot), bytes);
        std::memcpy(VU1.Micro + Address(slot), code.data(), bytes);
        images[slot] = image;
    };
    for (u32 at = 0; at < 0x4000; at += 8)
    {
        std::memcpy(VU1.Micro + at, &NOP_L, 4);
        std::memcpy(VU1.Micro + at + 4, &NOP_U, 4);
    }
    CpuMicroVU1.Clear(0, 0x4000);
    for (u32 slot = 0; slot < kSlots; ++slot) upload(slot, r(kImages));
    bool reset = true;
    u32 slot = 0;
    for (u32 step = 0; step < steps && !(mutation > 0 && (out.wrong || out.bad)); ++step)
    {
        switch (r(3000))
        {
            case 0: case 1: case 2:
                CpuMicroVU1.Reset();
                reset = true;
                break;
            case 3: case 4: case 5: // (as if it were changed without a reset)
                EmuConfig.Cpu.Recompiler.vu1Overflow = !EmuConfig.Cpu.Recompiler.vu1Overflow;
                break;
            case 6: case 7: case 8: case 9: case 10:
                mvu_aot::HoldWorker(true);
                break;
            case 18: case 19: case 20: case 21:
                out.withdrawn += mvu_aot::WithdrawEntryForTest(Address(slot));
                break;
            case 11: case 12: case 13: case 14: case 15: case 16: case 17:
                mvu_aot::HoldWorker(false);
                mvu_aot::WaitWorker();
                break;
            default:
                if (r(40) == 0) upload(r(kSlots), r(kImages));
                break;
        }
        if (r(3) == 0) slot = r(kSlots);
        const u32 image = images[slot];
        const bool middle = r(5) == 0;
        const u32 entry = Address(slot) + (middle ? Head(image) * 8 : 0), rounds = middle ? 1 + r(9) : Rounds(slot, image);
        VU1.VI[5].UL = rounds;
        VU1.VI[6].UL = 0;
        VU1.VI[10].UL = 0;
        VU1.VF[1].UL[0] = VU1.VF[2].UL[0] = 0x3f800000;
        VU0.VI[REG_VPU_STAT].UL |= 0x100;
        VU1.VI[REG_TPC].UL = entry / 8;
        CpuMicroVU1.SetStartPC(entry);
        const u64 hits = mvu_aot::StartHitsForTest().first;
        const u32 budget = r(2) ? 4096 : 8 + r(40);
        u32 call = 0;
        for (; call < 4096 && (VU0.VI[REG_VPU_STAT].UL & 0x100); ++call) CpuMicroVU1.Execute(budget);
        out.resumed += call > 1;
        if (std::exchange(reset, false)) out.afterReset += call == 1 && mvu_aot::StartHitsForTest().first != hits;
        out.unfinished += (VU0.VI[REG_VPU_STAT].UL & 0x100) != 0;
        VU0.VI[REG_VPU_STAT].UL &= ~0x100u;
        ++out.runs;
        out.bad = mvu_aot::StartHitsForTest().second;
        const u32 sum = (rounds * Step(slot, image)) & 0xffff;
        if (VU1.VI[6].UL != sum || VU1.VI[10].UL != Mark(slot, image))
        {
            if (!out.wrong++ && tell)
                std::printf("WRONG start %u of slot %u image %u at %04x: sum %x, should be %x, mark %x\n", step, slot, image, entry, VU1.VI[6].UL, sum, VU1.VI[10].UL);
        }
    }
    mvu_aot::HoldWorker(false);
    mvu_aot::WaitWorker();
    std::tie(out.hits, out.bad) = mvu_aot::StartHitsForTest();
    out.evicted = static_cast<u32>(mvu_aot::StartsEvictedForTest());
    mvu_aot::BreakStartsForTest(0);
    mvu_aot::CheckStartsForTest(false);
    return out;
}
} // namespace vustart

void RunVuStartRandTests()
{
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "allocate VU start test memory");
        return;
    }
    CpuVU0 = &CpuMicroVU0;
    CpuVU1 = &CpuMicroVU1;
    CpuMicroVU0.Reserve();
    CpuMicroVU1.Reserve();
    const auto cache = std::exchange(EmuFolders::Cache, {});
    EmuConfig.Cpu.Recompiler.EnableVUAot = true;
    mvu_aot::ForceSynchronous(false);
    mvu_aot::SetTierUpRuns(20);
    const char* const env = std::getenv("START_SEED");
    const u32 seed = env ? static_cast<u32>(std::atoi(env)) : 1;
    const char* const many = std::getenv("START_STEPS");
    const u32 steps = many ? static_cast<u32>(std::atoi(many)) : 24000;
    const auto good = vustart::Run(seed, steps, 0, true);
    std::printf("STARTS runs=%u wrong=%u unfinished=%u resumed=%u short=%llu of them wrong=%llu right after a reset=%u, entries withdrawn=%u, evicted=%u\n", good.runs, good.wrong, good.unfinished,
        good.resumed, static_cast<unsigned long long>(good.hits), static_cast<unsigned long long>(good.bad), good.afterReset, good.withdrawn, good.evicted);
    Check(good.wrong == 0 && good.unfinished == 0, "programs compute what they should, whatever happens between their starts");
    Check(good.bad == 0, "a short start finds what the long one does");
    Check(good.hits > good.runs / 4, "most starts are short");
    Check(good.resumed > good.runs / 20, "programs are resumed in their middle");
    Check(good.afterReset == 0, "nothing starts by what was known before a reset");
    const auto off = vustart::Run(seed, 3000, -1, true);
    Check(off.wrong == 0 && off.hits == 0, "without the cells every start is long");
    static constexpr const char* kBroken[] = {"another program at the address", "another address", "something in the pipeline", "a new entry of the block",
        "another configuration", "work that waits for the program", "the counts of runs"};
    for (int i = 0; i < 7; ++i)
    {
        vustart::Result bad;
        u32 tries = 0;
        for (; tries < 12 && !bad.bad && !bad.wrong; ++tries) bad = vustart::Run(seed + 100 + tries, steps, i + 1, false);
        std::printf("STARTS that do not notice %s: %s after %u runs, try %u\n", kBroken[i], bad.bad || bad.wrong ? "seen" : "NOT SEEN", bad.runs, tries);
        Check(bad.bad || bad.wrong, "the comparison notices a broken start");
    }
    mvu_aot::SetTierUpRuns(200);
    EmuConfig.Cpu.Recompiler.EnableVUAot = false;
    CpuMicroVU1.Reset();
    EmuFolders::Cache = cache;
}
