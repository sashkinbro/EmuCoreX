// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
//
// Suite gif-kick-rand: XGKICKs with MTVU. Random packets (all formats, A+D in any place of a tag, with SIGNAL, FINISH and LABEL or
// without, wrapped at the end of the memory, too large, unfinished) through a ring that is full now and then: what goes to the GS,
// what the EE is told and where the path stands has to be what the way of a walk before and a parse behind the copy leaves.
// Then the count of the bytes that wait, with its two sides on two threads and where it runs round.

namespace gifkick
{
// One packet's tags and data in VU1's memory from `at`
void PutPacket(vumem::Rand& r, u32 at)
{
    const auto put = [&](u64 lo, u64 hi) {
        std::memcpy(VU1.Mem + (at & 0x3ff0), &lo, 8);
        std::memcpy(VU1.Mem + (at & 0x3ff0) + 8, &hi, 8);
        at += 16;
    };
    const auto any = [&] { return (static_cast<u64>(r(0x10000)) << 48) | (static_cast<u64>(r(0x10000)) << 32) | (static_cast<u64>(r(0x10000)) << 16) | r(0x10000); };
    const u32 tags = 1 + r(4), special = r(3) ? 0 : 1 + r(6);
    for (u32 t = 0; t < tags; ++t)
    {
        const u32 format = r(2) ? 0 : r(4), count = 1 + r(16), loops = r(12) == 0 ? 0 : r(40) == 0 ? r(0x8000) : 1 + r(r(3) ? 6 : 60);
        const u32 kind = r(4); // all registers A+D, some, none, the last one
        u64 regs = any();
        for (u32 i = 0; i < 16; ++i)
        {
            const u64 is = (regs >> (i * 4)) & 15;
            const bool ad = kind == 0 || (kind == 1 && is < 5) || (kind == 3 && i == count - 1);
            if (ad != (is == 14))
                regs ^= (ad ? is ^ 14 : 1ull) << (i * 4);
        }
        const bool last = t == tags - 1 && r(60);
        put(loops | (last ? 1ull << 15 : 0) | (any() & 0x03ffffffffff0000ull) | (static_cast<u64>(format) << 58) | (static_cast<u64>(count & 15) << 60), regs);
        const u32 length = format == 0 ? loops * count : format == 1 ? (loops * count + 1) / 2 : loops;
        for (u32 i = 0; i < length && i < 0x400; ++i)
        {
            static constexpr u8 kPlain[] = {0x00, 0x01, 0x47, 0x5f, 0x63, 0x64, 0x50, 0x7f, 0x20, 0x00};
            u8 address = kPlain[r(std::size(kPlain))];
            if (special && r(12) < special)
                address = static_cast<u8>(0x60 + r(3));
            put(any(), (any() & ~0xffull) | address | (r(2) ? 0x80 : 0)); // (bit 7 is not part of an address)
        }
    }
}

// The way before: GetGSPacketSize(), one or two copies, ExecuteGSPacketMTVU()
void KickBefore(u32 at)
{
    const u32 diff = 0x4000 - at, size = gifUnit.GetGSPacketSize(GIF_PATH_1, VU1.Mem, at, ~0u, true);
    if (!size)
        return;
    if (size > diff)
    {
        gifUnit.gifPath[0].CopyGSPacketData(VU1.Mem + at, diff, true);
        gifUnit.TransferGSPacketData(GIF_TRANS_XGKICK, VU1.Mem, size - diff, true);
    }
    else
        gifUnit.TransferGSPacketData(GIF_TRANS_XGKICK, VU1.Mem + at, size, true);
}

struct State
{
    std::vector<u32> where;    // of the path behind every XGKICK, and what waits
    std::vector<u64> told;     // SIGNAL, LABEL and the interrupts behind every XGKICK
    std::vector<u8> consumed;  // what the GS got
    u32 waits = 0;
    bool fine = true;
    bool operator==(const State&) const = default;
};

struct Result { u32 programs = 0, wrong = 0, firstWrong = 0, kicks = 0, refused = 0, wraps = 0, special = 0, realigned = 0, waits = 0; };

State RunOne(u32 seed, bool now, Result* count)
{
    auto& path = gifUnit.gifPath[0];
    path.Reset();
    path.readAmount.Reset(seed % 3 ? 0 : 0u - 2000); // (its counts run round)
    vu1Thread.gsSignal.store(0);
    vu1Thread.gsLabel.store(0);
    vu1Thread.mtvuInterrupts.store(0);
    GifCopyProbe probe;
    GifCopyProbe::current = &probe;
    State out;
    vumem::Rand r{seed * 2654435761u | 1u};
    for (u32 i = 0; i < 64; ++i) r(2);
    const u32 programs = 4 + r(40);
    for (u32 p = 0; p < programs; ++p)
    {
        for (u32 k = 1 + r(3); k; --k)
        {
            const u32 at = (r(3) ? r(0x400) : 0x3f0 + r(16)) * 16;
            for (u32 i = 0; i < 0x4000; i += 8)
            {
                const u64 x = i * 0x9e3779b97f4a7c15ull ^ seed;
                std::memcpy(VU1.Mem + i, &x, 8);
            }
            PutPacket(r, at);
            const u32 before = path.gsPack.size, offset = path.curOffset;
            if (now) mVU_XGKICK_(at / 16 + (r(2) ? 0x400 : 0));
            else { r(2); KickBefore(at); }
            if (count)
            {
                bool special = false;
                const u32 size = Gif_Unit::GetKickSize(VU1.Mem, at, special);
                count->kicks++;
                count->refused += !size;
                count->wraps += size && at + size > 0x4000;
                count->special += special;
                count->realigned += path.curOffset < offset;
                if (size != gifUnit.GetGSPacketSize(GIF_PATH_1, VU1.Mem, at, ~0u, true) || (size && path.gsPack.size != before + size))
                    out.fine = false;
            }
            for (const u32 v : {path.curOffset, path.curSize, path.gsPack.offset, path.gsPack.size, static_cast<u32>(path.gsPack.readAmount), static_cast<u32>(path.gifTag.isValid), static_cast<u32>(path.readAmount.Load())})
                out.where.push_back(v);
            out.told.push_back(vu1Thread.gsSignal.load());
            out.told.push_back(vu1Thread.gsLabel.load());
            out.told.push_back(vu1Thread.mtvuInterrupts.load());
            if (r(3) == 0)
                vu1Thread.mtvuInterrupts.store(0); // the EE has seen them
        }
        path.FinishGSPacketMTVU();
        if (r(4) == 0 && path.GetPendingGSPackets())
            probe.Consume(path);
    }
    while (path.GetPendingGSPackets())
        probe.Consume(path);
    out.fine &= probe.queue_ok && path.readAmount.Load() == 0;
    out.consumed = std::move(probe.consumed);
    out.waits = probe.waits;
    if (count) count->waits += probe.waits;
    GifCopyProbe::current = nullptr;
    return out;
}

Result Run(u32 from, u32 count, int mutation, u32 stopAfter)
{
    Result out;
    for (u32 seed = from; seed < from + count && out.wrong < stopAfter; ++seed)
    {
        Gif_Unit::s_kickMutation = 0;
        const State before = RunOne(seed, false, nullptr);
        Gif_Unit::s_kickMutation = mutation;
        const State now = RunOne(seed, true, mutation ? nullptr : &out);
        out.programs++;
        if ((!(before == now) || !before.fine || !now.fine) && !out.wrong++)
            out.firstWrong = seed;
    }
    Gif_Unit::s_kickMutation = 0;
    return out;
}

// One thread gives, another takes, and waits when nothing is there; the first waits when too much is.
bool Counts(u32 start)
{
    auto bytes = std::make_unique<Gif_PendingBytes>();
    bytes->Reset(start);
    constexpr u32 kPackets = 400000;
    std::vector<u32> ring(1024);
    std::atomic<bool> bad{false};
    const auto size = [](u32 i) { return 16 + i * 7 % 61 * 16; };
    std::thread taker([&] {
        for (u32 i = 0; i < kPackets; ++i)
        {
            while (bytes->Load() < static_cast<s32>(size(i))) {}
            if (bytes->Load() < 0) bad = true;
            bytes->Take(size(i));
        }
    });
    for (u32 i = 0; i < kPackets; ++i)
    {
        while (bytes->Load() > 100000) {}
        if (bytes->Load() < 0) bad = true;
        bytes->Give(size(i));
    }
    taker.join();
    return !bad && bytes->Load() == 0;
}
// The EE's part of an XGKICK, from any state of the three paths: short, and through the arbitration.
struct Lone
{
    std::vector<u32> packets;
    static inline Lone* current = nullptr;
    static void Packet(const GS_Packet& packet, GIF_PATH path)
    {
        for (const u32 v : {packet.offset, packet.size, static_cast<u32>(packet.readAmount), static_cast<u32>(path), gifRegs.stat._u32})
            current->packets.push_back(v);
    }
    static std::vector<u32> Run(u32 seed, bool& was_short)
    {
        vumem::Rand r{seed * 2654435761u | 1u};
        for (u32 i = 0; i < 64; ++i) r(2);
        Lone out;
        current = &out;
        static u8 none[0x100];
        std::memset(&cpuRegs, 0, sizeof(cpuRegs));
        cpuRegs.cycle = 1000 + r(1000);
        cpuRegs.nextEventCycle = cpuRegs.cycle + r(2000);
        cpuRegs.interrupt = r(2) ? 0 : 1u << DMAC_VIF1;
        for (auto& cycles : cpuRegs.eCycle) cycles = r(40);
        psHu32(INTC_STAT) = 0;
        psHu32(INTC_MASK) = r(2) ? 1 : 0;
        vif1Regs.stat._u32 = 0;
        vif1Regs.stat.VGW = r(2);
        gifch.chcr.STR = r(6) == 0;
        gif_fifo.fifoSize = 0;
        CSRreg._u64 = 0;
        CSRreg.FINISH = r(2);
        GSIMR._u32 = 0;
        GSIMR.FINISHMSK = r(2);
        gifUnit.gsSIGNAL.Reset();
        gifUnit.gsSIGNAL.queued = r(12) == 0;
        gifUnit.gsFINISH.gsFINISHPending = r(2);
        gifUnit.gsFINISH.gsFINISHFired = r(3) == 0;
        for (u32 i = 0; i < 3; ++i)
        {
            Gif_Path& path = gifUnit.gifPath[i];
            path.gsPack.Reset();
            path.gifTag.Reset();
            path.dmaRewind = r(3);
            path.curOffset = path.curSize = i ? r(4) * 16 : 0;
            path.state = r(3) ? (r(2) ? GIF_PATH_IDLE : GIF_PATH_WAIT) : static_cast<GIF_PATH_STATE>(r(5));
            if (i && r(8) == 0)
                path.curSize += 8; // not enough for a tag
            path.mtvu.fakePackets = 0;
        }
        gifUnit.gifPath[0].mtvu.fakePacket.Reset();
        gifUnit.gifPath[0].mtvu.fakePacket.size = ~0u;
        gifRegs.stat._u32 = 0;
        gifRegs.stat.M3R = r(4) == 0;
        gifRegs.stat.M3P = r(4) == 0;
        gifRegs.stat.IMT = r(4) == 0;
        gifRegs.stat.P1Q = r(3) == 0;
        gifRegs.stat.P2Q = r(4) == 0;
        gifRegs.stat.P3Q = r(4) == 0;
        gifRegs.stat.IP3 = r(4) == 0;
        gifRegs.stat.FQC = r(17);
        gifRegs.stat.PSE = r(16) == 0;
        gifRegs.stat.DIR = r(16) == 0;
        gifRegs.stat.APATH = r(6) ? 0 : r(4);
        gifRegs.stat.OPH = gifRegs.stat.APATH != 0;
        const u64 before = Gif_Unit::s_lonePackets;
        for (u32 kicks = 1 + r(3); kicks; --kicks)
        {
            gifUnit.TransferGSPacketData(GIF_TRANS_MTVU, none, 0);
            for (const u32 v : {gifRegs.stat._u32, vif1Regs.stat._u32, psHu32(INTC_STAT), static_cast<u32>(CSRreg._u64), static_cast<u32>(gifUnit.gsFINISH.gsFINISHFired),
                     static_cast<u32>(gifUnit.gsFINISH.gsFINISHPending), static_cast<u32>(gifUnit.gsSIGNAL.queued), static_cast<u32>(gifch.chcr.STR)})
                out.packets.push_back(v);
            for (const Gif_Path& path : gifUnit.gifPath)
            {
                for (const u32 v : {static_cast<u32>(path.state), path.curOffset, path.curSize, path.gsPack.offset, path.gsPack.size, static_cast<u32>(path.dmaRewind), path.mtvu.fakePackets})
                    out.packets.push_back(v);
            }
            const u32* const regs = reinterpret_cast<const u32*>(&cpuRegs);
            out.packets.insert(out.packets.end(), regs, regs + sizeof(cpuRegs) / 4);
            if (r(2))
                gifUnit.gsFINISH.gsFINISHPending = true;
        }
        was_short = Gif_Unit::s_lonePackets != before;
        current = nullptr;
        return out.packets;
    }
    // Programs that differ
    static u32 Compare(u32 count, int mutation, u32& shorts)
    {
        u32 wrong = 0;
        shorts = 0;
        for (u32 seed = 1; seed <= count; ++seed)
        {
            bool was_short;
            Gif_Unit::s_loneMutation = 1;
            const std::vector<u32> before = Run(seed, was_short);
            Gif_Unit::s_loneMutation = mutation;
            wrong += Run(seed, was_short) != before;
            shorts += was_short;
        }
        Gif_Unit::s_loneMutation = 0;
        return wrong;
    }
};
} // namespace gifkick

void GifKickRandTests()
{
    if (MTGS::IsOpen())
    {
        Check(false, "the XGKICK test runs without a GS thread");
        return;
    }
    const auto saved = EmuConfig;
    EmuConfig.Cpu.Recompiler.EnableVU1 = true;
    EmuConfig.Speedhacks.vuThread = true;
    EmuConfig.Gamefixes.XgKickHack = false;
    if (!SysMemory::Allocate() || !VU1.Mem)
    {
        Check(false, "allocate VU memory for the XGKICK test");
        EmuConfig = saved;
        return;
    }
    auto& path = gifUnit.gifPath[0];
    const u32 size = path.buffSize, limit = path.buffLimit;
    GifCopyTestHooks hooks{nullptr, GifCopyProbe::Wait, nullptr};
    g_gif_copy_test_hooks = &hooks;
    path.buffSize = 0x4000 * 8; // (up to three packets of 16 KB are one for the GS, and they have to fit beside each other)
    path.buffLimit = 0x4000 * 6;
    const char* const env = std::getenv("KICK_SEED");
    const char* const programs = std::getenv("KICK_COUNT");
    const u32 from = env ? static_cast<u32>(std::atoi(env)) : 1, count = programs ? static_cast<u32>(std::atoi(programs)) : 3000;
    const auto good = gifkick::Run(from, count, 0, count);
    std::printf("KICKS programs=%u wrong=%u first=%u packets=%u refused=%u wrapped=%u special=%u realigned=%u waits=%u\n", good.programs, good.wrong, good.firstWrong,
        good.kicks, good.refused, good.wraps, good.special, good.realigned, good.waits);
    Check(good.wrong == 0, "random XGKICKs leave what the walk before and the parse behind the copy leave");
    Check(good.refused > count / 20 && good.wraps > count && good.special > count && good.realigned > count / 4 && good.waits > count / 20, "every kind of packet came");
    static constexpr const char* kBroken[] = {"LABEL not looked for", "only the first A+D of a tag looked at", "the rest of a wrapped packet from the wrong place"};
    for (int i = 0; i < 3; ++i)
    {
        const auto bad = gifkick::Run(from, count, i + 1, 1);
        std::printf("KICKS with %s: noticed by program %u of %u\n", kBroken[i], bad.firstWrong, bad.programs);
        Check(bad.wrong != 0, "the programs notice the broken rule");
    }
    Check(gifkick::Counts(0) && gifkick::Counts(0u - 1000000), "bytes given on one thread and taken on another add up, also where the counts run round");
    {
        const auto cpu = std::make_unique<std::array<u8, sizeof(cpuRegs)>>();
        std::memcpy(cpu->data(), &cpuRegs, sizeof(cpuRegs));
        hooks.packet = gifkick::Lone::Packet;
        u32 shorts, ignored;
        const u32 wrong = gifkick::Lone::Compare(200000, 0, shorts);
        const u32 stays = gifkick::Lone::Compare(2000, 2, ignored), finish = gifkick::Lone::Compare(2000, 3, ignored);
        std::printf("KICKS alone: 200000 programs, %u short, %u wrong; broken rules noticed in %u and %u of 2000\n", shorts, wrong, stays, finish);
        Check(wrong == 0 && shorts > 40000 && shorts < 180000, "the short way of an XGKICK leaves what the arbitration leaves");
        Check(stays > 0 && finish > 0, "the programs notice a broken rule of the short way");
        hooks.packet = nullptr;
        std::memcpy(&cpuRegs, cpu->data(), sizeof(cpuRegs));
        gifUnit.Reset();
    }
    path.Reset();
    path.buffSize = size;
    path.buffLimit = limit;
    vu1Thread.gsSignal.store(0);
    vu1Thread.gsLabel.store(0);
    vu1Thread.mtvuInterrupts.store(0);
    g_gif_copy_test_hooks = nullptr;
    EmuConfig = saved;
}
