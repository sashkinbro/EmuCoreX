// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Include after vif_rand. Suite vif-loop-rand: random streams of VIFcodes, cut anywhere into transfers, with interrupts, stalls, masked
// errors, programs that wait to be started and VUs that are busy. The loop with its short ways (NOP, STCYCL, UNPACK) has to leave behind
// every transfer what the loop leaves that takes every code by its handler, and start the programs at the same places.
// With the thread of VU1, all that has been written into its ring has to be the same, word for word.
namespace VifLoopOracle
{
struct Log
{
    std::vector<u32> words;
    template <typename T> void Put(const T& value)
    {
        static_assert(sizeof(T) % 4 == 0);
        const size_t at = words.size();
        words.resize(at + sizeof(T) / 4);
        std::memcpy(&words[at], &value, sizeof(T));
    }
};

// Notes where a program starts, and is busy for a while or not.
class NotingVU final : public BaseVUmicroCPU
{
public:
    Log* log = nullptr;
    std::mt19937 rng;
    bool stalls = false;
    explicit NotingVU(int index) { m_Idx = index; }
    const char* GetShortName() const override { return "oracle"; }
    const char* GetLongName() const override { return "VIF loop oracle"; }
    void Shutdown() override {}
    void Reset() override {}
    void SetStartPC(u32) override {}
    void Step() override {}
    void Clear(u32, u32) override {}
    void Execute(u32) override
    {
        const VIFregisters& regs = m_Idx ? vif1Regs : vif0Regs;
        log->Put(0x50726f67u);
        log->Put(regs.code);
        log->Put(regs.cycle);
        log->Put(regs.top);
        log->Put(regs.itop);
        log->Put((m_Idx ? VU1 : VU0).VI[REG_TPC].UL);
        if (rng() % 3)
            VU0.VI[REG_VPU_STAT].UL &= m_Idx ? ~0x100u : ~1u;
        if (stalls && rng() % 4 == 0)
            (m_Idx ? vif1 : vif0).SetTimingBreakStall(true); // whatever a program sets off may stall the VIF
    }
};

constexpr s32 kRingWords = 0x80000; // more than a program sends

struct Counts { u64 codes = 0, ring = 0, plain = 0, unpacks = 0, transfers = 0, stalls = 0, irqs = 0, waits = 0, starts = 0, tags = 0; };

// `plain`: that many of NOP, STCYCL and UNPACK only
std::vector<u32> Stream(std::mt19937& rng, u32 index, bool bad, Counts& counts, u32 plain = 0)
{
    std::vector<u32> out;
    const auto formats = std::array<u32, 13>{0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, 15};
    const auto sizes = std::array<u32, 16>{4, 2, 1, 0, 8, 4, 2, 0, 12, 6, 3, 0, 16, 8, 4, 2};
    u32 cl = 1, wl = 1;
    const u32 irqs = rng() % 4 || plain ? 0 : 1 + rng() % 40;
    for (u32 n = plain ? plain : 5 + rng() % 60; n; --n)
    {
        const u32 irq = irqs && rng() % irqs == 0 ? 0x80000000u : 0;
        ++counts.codes;
        counts.irqs += irq != 0;
        const u32 kind = rng() % (plain ? 75 : 100);
        if (kind < 28)
        {
            out.push_back(irq | (rng() % 3 ? 0 : rng() & 0xffffff));
            ++counts.plain;
        }
        else if (kind < 45)
        {
            wl = 1 + rng() % 5;
            cl = rng() % 3 || plain ? wl + rng() % 4 : 1 + rng() % 5; // (rows that are filled read behind the data if the mask lets them)
            if (rng() % 30 == 0 && !plain) wl = 0;
            out.push_back(irq | 0x01000000 | (rng() & 0xff0000) | wl << 8 | cl);
            ++counts.plain;
        }
        else if (kind < 75)
        {
            const u32 format = formats[rng() % formats.size()], num = rng() % 20 ? 1 + rng() % 12 : rng() % 256, rows = num ? num : 256;
            const u32 cycle = wl ? wl : 256, read = cycle <= cl ? rows : cl * (rows / cycle) + std::min(rows % cycle, cl);
            out.push_back(irq | 0x60000000 | (rng() % 4 ? 0 : 0x10000000) | format << 24 | num << 16 | (rng() & 0xc000) | rng() % (index ? 0x300 : 0xc0));
            for (u32 words = (read * sizes[format] + 3) / 4; words; --words)
                out.push_back(rng());
            ++counts.unpacks;
        }
        else if (kind < 80) out.push_back(irq | 0x06008000 | (rng() & 1)); // MSKPATH3, to mask (the other starts the GIF)
        else if (kind < 82) out.push_back(irq | 0x02000000 | (rng() & 0x3ff));
        else if (kind < 84) out.push_back(irq | 0x03000000 | (rng() & 0x3ff));
        else if (kind < 86) out.push_back(irq | 0x04000000 | (rng() & (index ? 0x3ff : 0xff)));
        else if (kind < 88) out.push_back(irq | 0x05000000 | (rng() & 3));
        else if (kind < 90) out.push_back(irq | 0x07000000 | (rng() & 0xffff));
        else if (kind < 92) { out.push_back(irq | 0x20000000); out.push_back(rng()); }
        else if (kind < 94) { out.push_back(irq | (rng() & 1 ? 0x30000000 : 0x31000000)); for (int i = 0; i < 4; ++i) out.push_back(rng()); }
        else if (kind < 95) out.push_back(irq | 0x10000000); // FLUSHE
        else if (kind < 99) out.push_back(irq | (rng() & 1 ? 0x14000000 : 0x17000000) | (rng() & 0x1ff));
        else if (bad) out.push_back(irq | (rng() & 1 ? 0x67000000 : 0x0b000000));
        else out.push_back(0);
    }
    return out;
}

std::vector<u32> RunOne(u32 seed, int rule, Counts& counts)
{
    std::mt19937 rng(seed);
    const u32 index = rng() % 4 != 0;
    const bool ring = index && rng() % 2;
    EmuConfig.Speedhacks.vuThread = ring;
    vu1Thread.Reset();
    vu1Thread.OracleClearRing(kRingWords);
    Log log;
    NotingVU vu0(0), vu1(1);
    vu0.log = vu1.log = &log;
    vu0.stalls = vu1.stalls = rng() & 1;
    vu0.rng.seed(seed + 1);
    vu1.rng.seed(seed + 2);
    const auto cpu0 = CpuVU0, cpu1 = CpuVU1;
    CpuVU0 = &vu0;
    CpuVU1 = &vu1;
    EmuConfig.Speedhacks.vu1Instant = rng() & 1;
    auto& vif = index ? vif1 : vif0;
    auto& regs = index ? vif1Regs : vif0Regs;
    std::memset(static_cast<void*>(&vif), 0, sizeof(vif));
    std::memset(static_cast<void*>(&regs), 0, sizeof(regs));
    std::memset(&cpuRegs, 0, sizeof(cpuRegs));
    gifUnit.Reset(); // (words taken for a DIRECT reach it, and a SIGNAL in them stays in CSR)
    std::memset(g_RealGSMem, 0, sizeof(g_RealGSMem));
    gifRegs.stat._u32 = 0;
    VU0.VI[REG_VPU_STAT].UL = rng() % 3 || ring ? 0 : index ? 0x100 : 1; // (never busy for the EE with a thread of its own)
    VU0.VI[REG_TPC].UL = VU1.VI[REG_TPC].UL = 0;
    (index ? vif1ch : vif0ch).chcr._u32 = 0;
    (index ? vif1ch : vif0ch).chcr.STR = rng() % 4 != 0;
    g_vif0Cycles = g_vif1Cycles = 0;
    nVif[index].bSize = 0;
    std::memset(nVif[index].buffer, 0, sizeof(nVif[index].buffer)); // (the W of a last row may come from here as well)
    regs.cycle.cl = regs.cycle.wl = 1;
    regs.err.MII = rng() % 6 == 0;
    regs.err.ME1 = 1;
    regs.itops = rng() & 0xff;
    regs.tops = rng() & 0x3ff;
    regs.mask = rng();
    regs.mode = rng() & 3;
    if (rng() % 4 == 0)
        vif.QueueMicroProgram(rng() & 0x1ff, false);
    u8* const mem = index ? VU1.Mem : VU0.Mem;
    const u32 size = index ? 0x4000 : 0x1000;
    for (u32 i = 0; i < size; i += 4) { const u32 x = i * 0x9e3779b9u ^ seed; std::memcpy(mem + i, &x, 4); }
    for (u32 i = 0; i < 4; ++i) { vif.MaskRow._u32[i] = rng(); vif.MaskCol._u32[i] = rng(); }

    std::vector<u32> stream = Stream(rng, index, rng() % 8 == 0, counts);
    const u32 length = static_cast<u32>(stream.size()), pieces = rng() % 3;
    stream.resize(length + 16); // (the last row of an UNPACK takes its W from behind the data)
    u32 at = 0;
    g_vifLoopRule = rule;
    for (u32 rounds = 0; at < length && rounds < 20000; ++rounds)
    {
        const u32 left = length - at;
        const u32 now = std::min(left, pieces == 0 ? left : static_cast<u32>(1 + rng() % (pieces == 1 ? 8 : 200)));
        const bool tag = index && left > 1 && rng() % 3 == 0;
        if (tag) { VIF1transferTag(&stream[at]); ++counts.tags; }
        else if (index) VIF1transfer(&stream[at], now, true);
        else VIF0transfer(&stream[at], now, true);
        at += (tag ? 2 : now) - vif.vifpacketsize;
        ++counts.transfers;
        log.Put(at);
        const size_t words = log.words.size();
        log.words.resize(words + sizeof(vif) / 4);
        std::memcpy(&log.words[words], &vif, sizeof(vif) / 4 * 4);
        log.Put(regs);
        log.Put(gifRegs.stat._u32);
        log.Put(cpuRegs.interrupt);
        log.Put(cpuRegs.dmastall);
        log.Put(VU0.VI[REG_VPU_STAT].UL);
        log.Put(g_vif0Cycles);
        log.Put(g_vif1Cycles);
        log.Put(nVif[index].bSize);
        if (vif.IsWaitingForVu())
        {
            ++counts.waits;
            VU0.VI[REG_VPU_STAT].UL = 0;
            vif.EndVuWait();
        }
        counts.stalls += vif.IsWaitingForStallState();
        vif.ClearStallState();
        vif.irq = 0;
        vif.ClearResumeOffset();
        if (rng() % 4 == 0)
            VU0.VI[REG_VPU_STAT].UL = 0;
    }
    g_vifLoopRule = 0;
    log.Put(at);
    if (ring)
    {
        s32 end;
        const u32* const sent = vu1Thread.OracleRing(end);
        log.Put(end);
        log.words.insert(log.words.end(), sent, sent + std::min(end, kRingWords));
        counts.ring += end;
        EmuConfig.Speedhacks.vuThread = false;
        vu1Thread.Reset();
    }
    const size_t words = log.words.size();
    log.words.resize(words + size / 4);
    std::memcpy(&log.words[words], mem, size);
    for (const u32 word : log.words) counts.starts += word == 0x50726f67u;
    CpuVU0 = cpu0;
    CpuVU1 = cpu1;
    return std::move(log.words);
}

// Long lists through the ring to its thread, round and round, against the same at once. Returns the lists that leave another memory.
u32 Around(u32 seed, u32 lists, u64& bytes, int rule = 0)
{
    resetNewVif(1);
    std::vector<u8> before(0x4000), expected(0x4000);
    u32 wrong = 0;
    Counts counts;
    EmuConfig.Speedhacks.vuThread = true;
    vu1Thread.Open();
    for (u32 list = 0; list < lists; ++list)
    {
        std::mt19937 rng(seed + list);
        std::vector<u32> stream(13);
        for (u32& word : stream) word = rng();
        stream[0] = 0x30000000; // STROW, STCOL, STMASK, STMOD
        stream[5] = 0x31000000;
        stream[10] = 0x20000000;
        stream[12] = 0x05000000 | (stream[12] & 3);
        const std::vector<u32> codes = Stream(rng, 1, false, counts, 200 + rng() % 4000);
        stream.insert(stream.end(), codes.begin(), codes.end());
        const u32 words = static_cast<u32>(stream.size()), tops = rng() & 0x3ff;
        stream.resize(words + 16);
        bytes += words * 4;
        const u32 piece = rng() & 1 ? words : 1 + rng() % 5000;
        const auto send = [&] {
            std::memset(static_cast<void*>(&vif1), 0, sizeof(vif1));
            std::memset(static_cast<void*>(&vif1Regs), 0, sizeof(vif1Regs));
            vif1Regs.cycle.cl = vif1Regs.cycle.wl = 1;
            vif1Regs.tops = tops;
            nVif[1].bSize = 0;
            std::memset(nVif[1].buffer, 0, sizeof(nVif[1].buffer));
            for (u32 at = 0; at < words; at += piece)
                VIF1transfer(&stream[at], std::min(piece, words - at), true);
        };
        std::memcpy(before.data(), VU1.Mem, 0x4000);
        EmuConfig.Speedhacks.vuThread = false;
        send();
        std::memcpy(expected.data(), VU1.Mem, 0x4000);
        std::memcpy(VU1.Mem, before.data(), 0x4000);
        EmuConfig.Speedhacks.vuThread = true;
        g_vifLoopRule = rule;
        send();
        g_vifLoopRule = 0;
        vu1Thread.WaitVU(SYNCPROF_CALLER(Internal));
        const bool bad = std::memcmp(VU1.Mem, expected.data(), 0x4000) != 0 || !vu1Thread.IsDone();
        if (bad && !wrong++ && !rule)
        {
            u32 at = 0;
            while (at < 0x4000 && VU1.Mem[at] == expected[at]) ++at;
            std::printf("VIFLOOP list %u of %u words in pieces of %u, tops %x, differs at %x (%02x, not %02x)", list, words, piece, tops, at, at < 0x4000 ? VU1.Mem[at] : 0, at < 0x4000 ? expected[at] : 0);
            for (u32 i = 0; i < std::min(words, 40u); ++i) std::printf(" %08x", stream[i]);
            std::printf("\n");
        }
        std::memcpy(VU1.Mem, expected.data(), 0x4000);
    }
    vu1Thread.Close();
    EmuConfig.Speedhacks.vuThread = false;
    resetNewVif(1);
    return wrong;
}
} // namespace VifLoopOracle

void RunVifLoopRandTests()
{
    using namespace VifLoopOracle;
    cpuinfo_initialize();
    const auto config = EmuConfig;
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.vuThread = false;
    if (!SysMemory::Allocate()) { EmuConfig = config; Check(false, "allocate memory for random VIFcodes"); return; }
    VifUnpackSSE_Init();
    EmuConfig.Cpu.Recompiler.EnableVU1 = true;
    if (vu1Thread.IsOpen() || MTGS::IsOpen()) { EmuConfig = config; Check(false, "random VIFcodes run without the other threads"); return; }
    GifCopyTestHooks hooks;
    hooks.packet = [](const GS_Packet&, GIF_PATH) {};
    g_gif_copy_test_hooks = &hooks;
    gifUnit.Reset();
    resetNewVif(0);
    resetNewVif(1);
    const char* const env = std::getenv("VIF_SEED");
    const char* const programs = std::getenv("VIF_COUNT");
    const u32 seed = env ? std::atoi(env) : 1, count = programs ? std::atoi(programs) : 20000;
    Counts counts, ignored;
    u32 wrong = 0, first = 0, same = 0;
    for (u32 i = 0; i < count; ++i)
    {
        const auto before = RunOne(seed + i, 1, counts);
        const auto now = RunOne(seed + i, 0, ignored);
        same += RunOne(seed + i, 1, ignored) == before;
        if (before != now && !wrong++)
        {
            first = seed + i;
            size_t at = 0;
            while (at < before.size() && at < now.size() && before[at] == now[at]) ++at;
            std::printf("VIFLOOP %u differs at word %zu of %zu/%zu: %08x %08x\n", first, at, before.size(), now.size(), at < before.size() ? before[at] : 0, at < now.size() ? now[at] : 0);
        }
    }
    std::printf("VIFLOOP programs=%u wrong=%u first=%u codes=%llu plain=%llu unpacks=%llu transfers=%llu stalls=%llu interrupts=%llu waits=%llu starts=%llu tags=%llu ring words=%llu\n", count, wrong, first,
        (unsigned long long)counts.codes, (unsigned long long)counts.plain, (unsigned long long)counts.unpacks, (unsigned long long)counts.transfers,
        (unsigned long long)counts.stalls, (unsigned long long)counts.irqs, (unsigned long long)counts.waits, (unsigned long long)counts.starts, (unsigned long long)counts.tags, (unsigned long long)counts.ring);
    Check(same == count, "a program does the same twice");
    Check(wrong == 0, "the short ways of the VIF loop leave what the handlers leave");
    Check(counts.stalls > count / 4 && counts.irqs > count / 4 && counts.waits > count / 40 && counts.starts > count / 2, "every kind of stop came");
    // Codes that the CPU writes into the FIFO (no DMA) while a VU or the GIF is busy: the loop has to come to an end, behind the VU.
    for (u32 index = 0; index < 2; ++index)
    {
        Log log;
        NotingVU vu(static_cast<int>(index));
        vu.log = &log;
        auto& cpu = index ? CpuVU1 : CpuVU0;
        const auto saved = cpu;
        cpu = &vu;
        auto& vif = index ? vif1 : vif0;
        auto& regs = index ? vif1Regs : vif0Regs;
        for (const u32 code : {0x10000000u, 0x14000000u, 0x15000000u, 0x17000000u, 0x11000000u})
        {
            if (!index && code == 0x11000000u) continue; // FLUSH is for VIF1
            for (const u32 state : {0u, 1u, 4u, 5u}) // busy, stopped by a T bit (MSCALF of VIF0 does not wait for the GIF without a DMA)
            {
                for (const bool gif : {false, true})
                {
                    std::memset(static_cast<void*>(&vif), 0, sizeof(vif));
                    std::memset(static_cast<void*>(&regs), 0, sizeof(regs));
                    (index ? vif1ch : vif0ch).chcr._u32 = 0;
                    VU0.VI[REG_VPU_STAT].UL = state << (index * 8);
                    gifUnit.Reset();
                    gifRegs.stat._u32 = 0;
                    const bool gifWait = gif && (code == 0x15000000u || code == 0x11000000u);
                    if (gif) { gifUnit.gifPath[GIF_PATH_2].curSize = 16; gifRegs.stat.APATH = 2; }
                    const u32 data[4] = {code, 0x04000025u, 0, 0};
                    if (index) VIF1transfer(data, 4, true); else VIF0transfer(data, 4, true);
                    const bool goes = !(state & 4) && !(gifWait && index);
                    const u32 busy = VU0.VI[REG_VPU_STAT].UL >> (index * 8) & 1;
                    const bool fine = vif.vifpacketsize == 0 && vif.cmd == 0 && !vif.IsWaitingForVu() && regs.itops == (goes ? 0x25u : 0u) && (code != 0x10000000u || !busy);
                    if (!fine)
                        std::printf("VIFLOOP FIFO vif%u code=%08x state=%u gif=%d: left=%u cmd=%x wait=%d itops=%x busy=%u\n", index, code, state, gif, vif.vifpacketsize, vif.cmd, vif.IsWaitingForVu(), regs.itops, busy);
                    Check(fine, "a code from the FIFO that has to wait comes to its end");
                }
            }
        }
        gifUnit.Reset();
        gifRegs.stat._u32 = 0;
        cpu = saved;
    }
    static constexpr const char* kBroken[] = {"a NOP that does not see MSKPATH3", "a program that waits for longer", "data taken behind a stall", "the last code not kept", "", "UNPACKs that are not counted", "UNPACKs without TOPS", "an UNPACK in a tag that begins elsewhere"};
    for (int rule = 2; rule <= 9; ++rule)
    {
        if (rule == 6) continue;
        u32 bad = 0, tried = 0;
        for (; tried < 20000 && !bad; ++tried)
            bad += RunOne(seed + tried, 1, ignored) != RunOne(seed + tried, rule, ignored);
        std::printf("VIFLOOP with %s: %s after %u\n", kBroken[rule - 2], bad ? "noticed" : "NOT noticed", tried);
        Check(bad != 0, "the programs notice the broken rule");
    }
    u64 bytes = 0;
    const u32 lists = 2000, astray = Around(seed, lists, bytes);
    std::printf("VIFLOOP round the ring: %u lists, %llu MB, wrong %u\n", lists, (unsigned long long)(bytes >> 20), astray);
    Check(astray == 0 && bytes > (100u << 20), "long lists go round the ring and leave the memory that they leave at once");
    u64 some = 0;
    Check(Around(seed, 20, some, 8) != 0, "long lists without TOPS are noticed");
    // Where the ring may be written to without another look at what has been read
    std::mt19937 rng(seed);
    u32 bad_ends = 0;
    constexpr s32 ring = VU_Thread::OracleSize();
    for (u32 i = 0; i < 2000000; ++i)
    {
        const s32 pos = rng() % 4 ? rng() % ring : ring - 1 - rng() % 3000, size = 1 + rng() % (rng() & 1 ? 40 : 5000);
        const u64 used = rng() % 3 ? rng() % ring : ring - rng() % 7000;
        const bool fits = pos + size <= ring - 1 && used + size + VU_Thread::OracleSafetyWords() < static_cast<u64>(ring);
        bad_ends += fits != (pos + size <= VU_Thread::SafeEnd(pos, used));
    }
    Check(bad_ends == 0, "the end of the free words is where the two questions put it that were asked for every packet");
    g_gif_copy_test_hooks = nullptr;
    gifUnit.Reset();
    EmuConfig = config;
}
