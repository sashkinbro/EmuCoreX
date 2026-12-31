// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// mtgs-queue: how GIF packets get from the EE to the GS thread, without a GS behind it.
// One thread puts packets of every size, in one piece or several, into the three path buffers and queues them, with
// calls between them. The GS thread's own loop reads them. Both stop now and then, so the buffers and the queue run
// full and empty and start over at every offset, and each side sleeps and is woken up.
// Every packet must arrive once, in order and whole, and nothing may be left after a wait.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)

namespace mtgsqueue
{
static std::atomic<u64> s_packets, s_calls;
static u64 s_wrong, s_first_wrong;
static u32 s_slow; // the reader stops at one packet of this many
static std::mt19937 s_reader_rng;

static u64 Word(u64 number, u32 index) { return (number * 0x9e3779b97f4a7c15ull) ^ (index * 0xc2b2ae3d27d4eb4full); }
// Not all of a large packet: the ends and every 16th.
static u32 Next(u32 i, u32 size) { return i < 4 || i + 5 > size ? i + 1 : std::min(i + 16, size - 4); }

static void Packet(const u128* data, u32 size)
{
    const u64 number = s_packets.load(std::memory_order_relaxed);
    bool ok = true;
    for (u32 i = 0; i < size; i = Next(i, size))
    {
        u64 got[2];
        std::memcpy(got, &data[i], 16);
        ok &= (i == 0 || got[0] == Word(number, i)) && got[1] == (number << 32 | size);
    }
    if (!ok && !s_wrong++)
        s_first_wrong = number;
    if (s_slow && s_reader_rng() % s_slow == 0)
        std::this_thread::sleep_for(std::chrono::microseconds(s_reader_rng() % 3000));
    s_packets.store(number + 1, std::memory_order_release);
}

// The packet of this number, as Packet() wants it.
static void Fill(std::vector<u128>& data, u64 number, u32 size)
{
    for (u32 i = 1; i < size; i = Next(i, size))
    {
        const u64 word[2] = {Word(number, i), number << 32 | size};
        std::memcpy(&data[i], word, 16);
    }
    const u64 tag[2] = {(size - 1) | 1ull << 15 | 2ull << 58, number << 32 | size}; // one IMAGE tag with EOP
    std::memcpy(&data[0], tag, 16);
}

// The part of the VU thread: XGKICKs of path 1. The EE has queued each of them by its place before it is made.
struct Kicks
{
    std::vector<std::pair<u32, u32>> list; // number, size
    std::atomic<u32> queued{0};
    void Work(u32 seed, u32 slow)
    {
        std::mt19937 rng(seed);
        std::vector<u128> data(0x400);
        Gif_Path& path = gifUnit.gifPath[GIF_PATH_1];
        for (u32 at = 0; at < list.size(); ++at)
        {
            while (queued.load(std::memory_order_acquire) <= at)
                std::this_thread::yield();
            const auto [number, size] = list[at];
            Fill(data, number, size);
            path.CopyGSPacketData(reinterpret_cast<u8*>(data.data()), size * 16);
            path.ExecuteGSPacketMTVU();
            path.FinishGSPacketMTVU();
            vu1Thread.semaXGkick.Post();
            if (slow && rng() % slow == 0)
                std::this_thread::sleep_for(std::chrono::microseconds(rng() % 2000));
        }
    }
};

// `broken`: the last quadword of a packet is written after the packet has been queued.
// `slow_kicks`: 0 no XGKICKs, else the VU thread stops at one of this many.
static bool RunOne(u32 seed, u32 packets, u32 slow_reader, u32 slow_writer, bool broken, u32 slow_kicks = 0)
{
    std::mt19937 rng(seed);
    s_reader_rng.seed(seed + 1);
    s_packets = s_calls = 0;
    s_wrong = 0;
    s_slow = slow_reader;
    for (Gif_Path& path : gifUnit.gifPath)
        path.Reset();
    EmuCoreXOracleOpenMtgsQueue(Packet, rng() & MTGS::RingBufferMask);
    const bool saved_thread = EmuConfig.Speedhacks.vuThread, saved_vu1 = EmuConfig.Cpu.Recompiler.EnableVU1;
    Kicks kicks;
    std::thread vu;
    if (slow_kicks)
    {
        EmuConfig.Speedhacks.vuThread = EmuConfig.Cpu.Recompiler.EnableVU1 = true;
        std::mt19937 choice(seed + 2);
        for (u32 number = 0; number < packets; ++number)
            if (choice() % 3)
                kicks.list.emplace_back(number, 2 + choice() % (choice() % 16 ? 40 : 0x3f0));
        vu = std::thread([&] { kicks.Work(seed + 3, slow_kicks); });
    }
    u32 kick = 0;
    std::vector<u128> data(0x4000);
    u64 calls = 0, waits = 0, left = 0, restarts = 0;
    bool whole = true;
    for (u64 number = 0; number < packets; ++number)
    {
        if (kick < kicks.list.size() && kicks.list[kick].first == number)
        {
            GS_Packet fake;
            Gif_AddGSPacketMTVU(fake, GIF_PATH_1);
            kicks.queued.store(++kick, std::memory_order_release);
            if (rng() % 300 == 0)
            {
                ++waits;
                MTGS::WaitGS(false, false, false, rng() & 1);
                left += s_packets.load(std::memory_order_acquire) != number + 1;
            }
            continue;
        }
        const u32 kind = rng() % 64;
        const u32 size = 2 + (kind == 0 ? rng() % 0x3000 : kind < 12 ? rng() % 0x400 : rng() % 40);
        const GIF_PATH index = static_cast<GIF_PATH>(slow_kicks ? 1 + rng() % 2 : rng() % 3);
        Gif_Path& path = gifUnit.gifPath[index];
        Fill(data, number, size);
        const u128 last = data[size - 1];
        if (broken)
            std::memset(&data[size - 1], 0, 16);

        gifRegs.stat.APATH = index + 1;
        const u32 before = path.curSize;
        GS_Packet packet;
        bool done = false;
        for (u32 at = 0; at < size;)
        {
            const u32 part = rng() % 4 ? size - at : 1 + rng() % (size - at);
            path.CopyGSPacketData(reinterpret_cast<u8*>(&data[at]), part * 16);
            at += part;
            packet = path.ExecuteGSPacket(done);
            whole &= done == (at == size);
        }
        restarts += path.curSize < before;
        whole &= packet.size == size * 16;
        Gif_AddCompletedGSPacket(packet, index);
        if (broken)
        {
            MTGS::RunOnGSThread([] {});
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            std::memcpy(&path.buffer[packet.offset + packet.size - 16], &last, 16);
        }
        if (rng() % 50 == 0)
        {
            ++calls;
            MTGS::RunOnGSThread([number] { s_calls += s_packets.load(std::memory_order_relaxed) == number + 1; });
        }
        if (rng() % 300 == 0)
        {
            ++waits;
            MTGS::WaitGS(false, false, false, rng() & 1);
            left += s_packets.load(std::memory_order_acquire) != number + 1;
        }
        if (slow_writer && rng() % slow_writer == 0)
            std::this_thread::sleep_for(std::chrono::microseconds(rng() % 500));
    }
    if (vu.joinable())
        vu.join();
    MTGS::WaitGS(false);
    bool empty = vu1Thread.semaXGkick.TryTakeAll() == 0;
    EmuConfig.Speedhacks.vuThread = saved_thread;
    EmuConfig.Cpu.Recompiler.EnableVU1 = saved_vu1;
    for (Gif_Path& path : gifUnit.gifPath)
        empty &= path.getReadAmount() == 0;
    EmuCoreXOracleCloseMtgsQueue();
    std::printf("mtgs-queue seed %u: packets %llu of %u, wrong %llu (first %llu), calls in order %llu of %llu, left after a wait %llu of %llu, buffers started over %llu times, %s\n",
        seed, (unsigned long long)s_packets.load(), packets, (unsigned long long)s_wrong, (unsigned long long)s_first_wrong,
        (unsigned long long)s_calls.load(), (unsigned long long)calls, (unsigned long long)left, (unsigned long long)waits,
        (unsigned long long)restarts, empty ? "empty at the end" : "NOT EMPTY at the end");
    return s_packets == packets && s_calls == calls && !s_wrong && !left && whole && empty && (broken || restarts > (slow_kicks ? 1 : 3));
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const char* const text = std::getenv("MTGSQUEUE_N");
    const u32 rounds = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 2;
    bool ok = true;
    for (u32 round = 0; round < rounds; ++round)
    {
        const u32 seed = 1 + round * 8 + static_cast<u32>(StressSalt() >> 32);
        ok &= RunOne(seed, 60000, 0, 0, false); // as fast as both can
        ok &= RunOne(seed + 1, 40000, 200, 0, false); // the queue runs full
        ok &= RunOne(seed + 2, 20000, 0, 10, false); // the queue runs empty
        ok &= RunOne(seed + 3, 40000, 400, 100, false);
        ok &= RunOne(seed + 4, 60000, 0, 0, false, ~0u); // with XGKICKs of a VU thread between them
        ok &= RunOne(seed + 5, 40000, 200, 0, false, 400);
        ok &= RunOne(seed + 6, 20000, 0, 10, false, 20);
    }
    Check(ok, "mtgs-queue brings every packet once, in order and whole");
    Check(!RunOne(99, 20000, 0, 0, true), "mtgs-queue notices a packet sent before it is written");
}
} // namespace mtgsqueue

#endif
