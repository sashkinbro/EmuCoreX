// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// ee-blocklist: the list of a game's EE blocks and compiling them ahead (EeBlockList).
// The file: what was recorded comes back in the same order, and a damaged, cut or foreign file is refused as a whole.
// The code: the programs of ee-event-rand with compiling ahead, at the start and between events. Every program runs
// twice, so that the second run starts from a list. The list also keeps blocks of other programs at the same addresses,
// like code a game has since replaced. The result must be the interpreter's, and the second run must find its code ready.
// Included from jit_oracle.cpp's anonymous namespace, after ee-event-rand.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

namespace eeblocklist
{
static u32 s_needed;

static void Compiled(u32) { ++s_needed; }

static std::vector<u8> ReadAll(const std::string& path)
{
    std::vector<u8> data;
    if (FILE* const file = std::fopen(path.c_str(), "rb"))
    {
        for (int c; (c = std::fgetc(file)) != EOF;)
            data.push_back(static_cast<u8>(c));
        std::fclose(file);
    }
    return data;
}

static void WriteAll(const std::string& path, const std::vector<u8>& data)
{
    if (FILE* const file = std::fopen(path.c_str(), "wb"))
    {
        std::fwrite(data.data(), 1, data.size(), file);
        std::fclose(file);
    }
}

static bool Same(const std::vector<EeBlockList::Entry>& a, const std::vector<EeBlockList::Entry>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
}

// Opens another list and then this one again, so that it comes from the file.
static const std::vector<EeBlockList::Entry>& Reopen(const std::string& path)
{
    EeBlockList::Open("");
    EeBlockList::Open(path);
    return EeBlockList::Entries();
}

static void TestFile(const std::string& path)
{
    std::mt19937 rng(20261229);
    std::vector<u32> code(1024);
    for (u32& word : code)
        word = rng();

    std::remove(path.c_str());
    EeBlockList::Open(path);
    bool ok = EeBlockList::Entries().empty();
    for (u32 i = 0; i < 5000; ++i)
        ok &= EeBlockList::Record(0x00100000 + i * 0x40, 1 + i % 16, code.data());
    const std::vector<EeBlockList::Entry> recorded = EeBlockList::Entries();
    ok &= recorded.size() == 5000 && !EeBlockList::Record(0x00100000, 1, code.data()) && EeBlockList::Entries().size() == 5000;
    code[0] ^= 1; // other code at the same address is another block
    ok &= EeBlockList::Record(0x00100000, 1, code.data()) && EeBlockList::Entries().size() == 5001;
    Check(ok, "ee-blocklist records a block once for each code it had");

    const std::vector<EeBlockList::Entry> all = EeBlockList::Entries();
    Check(Same(Reopen(path), all), "ee-blocklist comes back from the file in the same order");

    for (const auto& [pc, words] : std::initializer_list<std::pair<u32, u32>>{{0x000ffffc, 1}, {0x02000000, 1},
             {0x00100002, 1}, {0x00100000, 0}, {0x00100ffc, 2}, {0x00100000, 1025}, {0x80100000, 1}, {0xffffffff, 1}})
        EeBlockList::Record(pc, words, code.data());
    Check(EeBlockList::Entries().size() == all.size(), "ee-blocklist refuses blocks outside of the game's memory");

    const std::vector<u8> good = ReadAll(path);
    ok = good.size() > 1000;
    u32 refused = 0, tried = 0;
    const auto refuse = [&](const std::vector<u8>& data) {
        EeBlockList::Open("");
        WriteAll(path, data);
        ++tried;
        refused += Reopen(path).empty();
    };
    for (u32 i = 0; ok && i < 200; ++i)
    {
        std::vector<u8> bad = good;
        const size_t at = i < 32 ? i : rng() % bad.size();
        if (at >= 12 && at < 16) // reserved
            continue;
        bad[at] ^= 1 << rng() % 8;
        refuse(bad);
    }
    for (const size_t size : {size_t(0), size_t(1), size_t(23), size_t(24), good.size() / 2, good.size() - 1})
        refuse(std::vector<u8>(good.begin(), good.begin() + std::min(size, good.size())));
    std::vector<u8> longer = good;
    longer.push_back(0);
    refuse(longer);
    std::printf("ee-blocklist: %u damaged files, %u refused\n", tried, refused);
    Check(ok && tried > 150 && refused == tried, "ee-blocklist refuses damaged files");
    EeBlockList::Open("");
    WriteAll(path, good);
    Check(Same(Reopen(path), all), "ee-blocklist takes the undamaged file again");
}

static void TestPrograms(const std::string& path)
{
    const char* const text = std::getenv("BLOCKLIST_N");
    const u32 programs = text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : 1200;
    u64 first = 0, second = 0, start = 0, spare = 0;
    u32 bad = 0;
    EmuCoreXEEOracleSetCompileCallback(Compiled);
    EmuConfig.Cpu.Recompiler.EnableEEPrecompile = true;
    for (u32 seed = 1; seed <= programs && bad < 5; ++seed)
    {
        if (seed % 8 == 1)
        {
            EeBlockList::Open("");
            std::remove(path.c_str());
        }
        EmuCoreXOracleSetEeBlockListPath(path.c_str());
        for (u32 run = 0; run < 2; ++run)
        {
            u32 counts[2];
            EmuCoreXOracleTakeEeAheadCounts(counts);
            s_needed = 0;
            eeeventrand::s_ahead = run == 1 && seed % 3 != 0; // also in the spare time between frames
            bad += !eeeventrand::RunOne(seed, 0, true, nullptr);
            EmuCoreXOracleTakeEeAheadCounts(counts);
            (run ? second : first) += s_needed - std::min(s_needed, counts[0] + counts[1]);
            start += counts[0];
            spare += counts[1];
        }
    }
    eeeventrand::s_ahead = false;
    EmuConfig.Cpu.Recompiler.EnableEEPrecompile = false;
    EmuCoreXEEOracleSetCompileCallback(nullptr);
    EmuCoreXOracleSetEeBlockListPath(nullptr);
    EeBlockList::Open("");
    std::remove(path.c_str());
    std::printf("ee-blocklist: %u programs, compiled when needed %llu without a list and %llu with one, ahead %llu, in spare time %llu\n",
        programs, (unsigned long long)first, (unsigned long long)second, (unsigned long long)start, (unsigned long long)spare);
    Check(bad == 0, "ee-blocklist programs compiled ahead end like in the interpreter");
    Check(start > programs && spare > programs / 4, "ee-blocklist compiles ahead at the start and in spare time");
    Check(second * 2 < first, "ee-blocklist leaves less to compile when a block is needed");
}

static void Run()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    TestFile("ee-blocklist/file.bin");
    TestPrograms("ee-blocklist/run.bin");
}
} // namespace eeblocklist

#endif
