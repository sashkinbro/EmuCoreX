// SPDX-License-Identifier: GPL-3.0+
extern "C" void EmuCoreXOracleMaskedFill(GSVector4i* data, u32 vectors, u32 mask, u32 color, bool reference);

// GSLocalMemory::FillPages against a plain fill, between writes of every kind. `unmarked` makes some writes that do not
// mark their pages, which must be noticed. Returns the number of steps after which the memories differed.
static u32 GSFillPagesRun(u32 seed, u32 steps, bool unmarked, u64& filled, u64& asked)
{
    std::mt19937 rng(seed);
    auto memory = std::make_unique<GSLocalMemory>();
    std::vector<u32> model(GSLocalMemory::m_vmsize / 4);
    const auto word = [&](u32 page, u32 i) -> u32& { return model[(page % GS_MAX_PAGES) * (GS_PAGE_SIZE / 4) + i]; };
    static constexpr u32 keeps[] = {0, 0xff000000u, 0x00ffffffu, 0x80008000u, 0x7fff7fffu, 0x0f0f0f0fu, 0xff0000ffu};
    static constexpr u32 colors[] = {0, 0x80808080u, 0xffffffffu, 0x12345678u};
    u32 wrong = 0;
    for (u32 step = 0; step < steps; ++step)
    {
        // Few pages, at the end of memory so that ranges wrap
        const u32 first = GS_MAX_PAGES - 6 + rng() % 10;
        const u32 kind = rng() % 16;
        if (kind < 12)
        {
            const u32 count = 1 + rng() % 8, keep = keeps[rng() % std::size(keeps)];
            const u32 color = colors[rng() % std::size(colors)] & ~keep;
            memory->FillPages(first, count, keep, color, [&](u8* start, u32 pages) {
                EmuCoreXOracleMaskedFill(reinterpret_cast<GSVector4i*>(start), pages * (GS_PAGE_SIZE / 16), keep, color, false);
                filled += pages;
            });
            asked += count;
            for (u32 p = 0; p < count; ++p)
                for (u32 i = 0; i < GS_PAGE_SIZE / 4; ++i)
                    word(first + p, i) = (word(first + p, i) & keep) | color;
        }
        else if (kind < 15)
        {
            // One 8x8 block, through the real writer
            const u32 page = first % GS_MAX_PAGES, mask = keeps[rng() % std::size(keeps)] ^ 0xffffffffu;
            alignas(32) u32 texels[64];
            for (u32& texel : texels) texel = rng();
            const GSOffset off = memory->GetOffset(page * GS_BLOCKS_PER_PAGE, 1, PSMCT32);
            const int x = (rng() % 8) * 8, y = (rng() % 4) * 8;
            memory->WritePixel32(reinterpret_cast<u8*>(texels), 32, off, GSVector4i(x, y, x + 8, y + 8), mask);
            for (int py = 0; py < 8; ++py)
            {
                const auto pa = off.paMulti(0, y + py);
                for (int px = 0; px < 8; ++px)
                {
                    u32& value = model[pa.value(x + px)];
                    value = (value & ~mask) | (texels[py * 8 + px] & mask);
                }
            }
        }
        else if (unmarked)
        {
            const u32 page = first % GS_MAX_PAGES;
            memory->vm32()[page * (GS_PAGE_SIZE / 4) + 5] ^= 0x01010101u;
            word(page, 5) ^= 0x01010101u;
        }
        else if (rng() % 8 == 0)
        {
            // A state was loaded
            for (u32& value : model) value = 0x55aa55aau;
            std::memcpy(memory->vm8(), model.data(), GSLocalMemory::m_vmsize);
            memory->MarkAllPagesWritten();
        }
        // Only the pages in use can differ
        wrong += std::memcmp(memory->vm8() + (GS_MAX_PAGES - 6) * GS_PAGE_SIZE, &word(GS_MAX_PAGES - 6, 0), 6 * GS_PAGE_SIZE) != 0 ||
            std::memcmp(memory->vm8(), model.data(), 12 * GS_PAGE_SIZE) != 0;
    }
    wrong += std::memcmp(memory->vm8(), model.data(), GSLocalMemory::m_vmsize) != 0;
    return wrong;
}

static void GSFillPagesTests()
{
    u64 filled = 0, asked = 0, ignored = 0;
    u32 wrong = 0, noticed = 0;
    for (u32 seed = 1; seed <= 24; ++seed)
        wrong += GSFillPagesRun(seed, 2000, false, filled, asked);
    for (u32 seed = 1; seed <= 24; ++seed)
        noticed += GSFillPagesRun(seed, 3000, true, ignored, ignored) != 0;
    std::printf("GS_FILL_PAGES filled %llu of %llu pages; writes without a mark noticed in %u of 24 runs\n",
        static_cast<unsigned long long>(filled), static_cast<unsigned long long>(asked), noticed);
    Check(wrong == 0, "GS page fill leaves the same memory as a plain fill between any writes");
    Check(filled < asked, "GS page fill leaves pages alone that hold the value already");
    Check(noticed == 24, "GS page fill test notices a write that does not mark its page");
}

void GSMaskedFillTests()
{
    GSFillPagesTests();
    u32 random = 0x76543210 ^ static_cast<u32>(StressSalt() >> 33);
    const auto next = [&]() { random ^= random << 13; random ^= random >> 17; random ^= random << 5; return random; };
    bool exact = true, guards = true;
    for (u32 test = 0; test < 4096; ++test)
    {
        const u32 count = test % 513, offset = test % 8;
        std::vector<GSVector4i> initial(count + 16), output;
        for (auto& vector : initial)
            for (u32& word : vector.U32) word = next();
        output = initial;
        u32 mask = next(), color = next();
        if (test < 32) mask = 1u << test;
        if ((test & 63) == 32) mask = 0;
        if ((test & 63) == 33) mask = 0xffffffffu;
        if ((test & 63) == 34) color = 0;
        if ((test & 63) == 35) color = 0xffffffffu;
        EmuCoreXOracleMaskedFill(output.data() + offset, count, mask, color, false);
        for (u32 i = 0; i < initial.size(); ++i)
            for (u32 lane = 0; lane < 4; ++lane)
            {
                const bool active = i >= offset && i < offset + count;
                const u32 old = initial[i].U32[lane];
                const u32 expected = active ? (old & mask) | color : old;
                exact &= output[i].U32[lane] == expected;
                if (!active) guards &= output[i].U32[lane] == old;
            }
    }
    Check(exact, "GS masked fill preserves arbitrary color/mask bits across empty, bulk and tail lengths");
    Check(guards, "GS masked fill preserves guards at every vector offset and tail length");
    for (u32 bytes : {8192u, 32768u, 65536u, 131072u, 524288u, 2097152u})
    {
        const u32 count = bytes / 16, repeats = (32 * 1024 * 1024) / bytes;
        std::vector<GSVector4i> memory(count, GSVector4i(0x12345678));
        double samples[2][9]{};
        for (u32 round = 0; round < 9; ++round)
            for (u32 j = 0; j < 2; ++j)
            {
                const u32 reference = (round + j) & 1;
                const auto start = std::chrono::steady_clock::now();
                for (u32 rep = 0; rep < repeats; ++rep)
                    EmuCoreXOracleMaskedFill(memory.data(), count, 0xff000000u, 0x00aabbccu, reference != 0);
                samples[reference][round] = std::chrono::duration<double, std::nano>(
                    std::chrono::steady_clock::now() - start).count() / (repeats * count);
            }
        for (auto& values : samples) std::sort(std::begin(values), std::end(values));
        std::printf("GS_MASKED_FILL bytes=%u current_ns_per16=%.4f reference_ns_per16=%.4f ratio=%.4f\n",
            bytes, samples[0][4], samples[1][4], samples[0][4] / samples[1][4]);
        Check(std::all_of(memory.begin(), memory.end(), [](const GSVector4i& value) {
            return value.U32[0] == 0x12aabbccu && value.U32[1] == 0x12aabbccu &&
                value.U32[2] == 0x12aabbccu && value.U32[3] == 0x12aabbccu;
        }), "GS masked fill benchmark preserves all output bits");
    }
}
