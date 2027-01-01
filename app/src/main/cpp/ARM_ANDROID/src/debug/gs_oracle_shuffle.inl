// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// A byte of the depth copied into the alpha of the picture by strips of 8 pixels, the way Kya: Dark Lineage makes its
// fog: every pixel has to get the byte of its own place, at any scale, or a line shows where the fog ends.

struct ShuffleCopy
{
    const char* what;
    u32 top, bottom; // rows drawn, in rows of 16 bits: two of them are one row of the picture
    u32 tex_top, tex_bottom; // rows read, in 1/16
};

constexpr ShuffleCopy SHUFFLE_COPIES[] = {
    {"895 rows from 895, as Kya does", 0, 895, 8, 895 * 16 + 8},
    {"895 rows from 895, whole rows", 0, 895, 0, 895 * 16},
    {"896 rows from 896", 0, 896, 8, 896 * 16 + 8},
    {"896 rows from 896, whole rows", 0, 896, 0, 896 * 16},
    {"893 rows from 893", 0, 893, 8, 893 * 16 + 8},
    {"889 rows from 889", 0, 889, 8, 889 * 16 + 8},
};

// The last draw waits in the parser until something else comes, and the end of a frame does not hurry one that is not
// on the screen.
void ShuffleFinish()
{
    g_gs_renderer->Flush(GSState::GSFlushReason::CONTEXTCHANGE);
    GSFlushPendingDraws();
    g_gs_device->FlushDeferredDraws();
}

int RunShuffle()
{
    constexpr u32 COLOR = 0x1000, DEPTH = 0x3000, ROWS = 448;
    int failed = 0;
    for (const GSHalfPixelOffset offset : {GSHalfPixelOffset::Off, GSHalfPixelOffset::Normal, GSHalfPixelOffset::Special,
             GSHalfPixelOffset::SpecialAggressive, GSHalfPixelOffset::Native, GSHalfPixelOffset::NativeWTexOffset})
    {
        GSConfig.UserHacks_HalfPixelOffset = offset;
        for (const ShuffleCopy& copy : SHUFFLE_COPIES)
        {
            GSreset(true);
            std::memset(g_gs_renderer->m_mem.vm8(), 0, 4 * 1024 * 1024);
            g_gs_renderer->m_mem.MarkAllPagesWritten();
            Writes w;
            Prologue(w);
            Write(w, 0x4c, (COLOR / 32) | 8ull << 16); // FRAME_1: 512 wide, CT32
            Write(w, 0x4e, (DEPTH / 32) | 1ull << 24); // ZBUF_1: Z24
            Write(w, 0x40, 511ull << 16 | 447ull << 48); // SCISSOR_1
            Sprite(w, 0x00102030, 0, 0, 512, ROWS, 1);
            for (u32 row = 0; row < ROWS; row++)
            {
                // Of triangles, like the world of a game: plain sprites are written to memory and make no target.
                const u32 z = (row * 3 % 125 + 1) << 8 | 0x55;
                Write(w, 0x00, 4); // strip
                Write(w, 0x01, 0x3f80000000102030ull);
                Write(w, 0x05, XY(0, row, z)); Write(w, 0x05, XY(512, row, z)); Write(w, 0x05, XY(0, row + 1, z)); Write(w, 0x05, XY(512, row + 1, z));
            }
            Send(w);
            ShuffleFinish();
            const std::vector<u32> depth = WeaveTarget(DEPTH, true);

            w.clear();
            Write(w, 0x47, 0); // TEST_1
            Write(w, 0x4e, (DEPTH / 32) | 1ull << 24 | 1ull << 32); // no depth writes
            Write(w, 0x4c, (COLOR / 32) | 8ull << 16 | 2ull << 24 | 0x3fffull << 32); // FRAME_1: CT16, the high byte only
            Write(w, 0x40, 511ull << 16 | static_cast<u64>(copy.bottom - 1) << 48);
            Write(w, 0x3b, 0); // TEXA
            Write(w, 0x08, 1ull << 2); // CLAMP_1
            Write(w, 0x14, 0); // TEX1_1
            Write(w, 0x06, DEPTH | 8ull << 14 | 0x32ull << 20 | 10ull << 26 | 10ull << 30 | 1ull << 34 | 1ull << 35); // TEX0_1: Z16, DECAL
            Write(w, 0x00, 6 | 1ull << 4 | 1ull << 8); // sprites with UV
            for (u32 x = 0; x < 512; x += 16)
            {
                Write(w, 0x01, 0x3f8000005a5a5a5aull);
                Write(w, 0x03, (x * 16 + 8) | static_cast<u64>(copy.tex_top) << 16); Write(w, 0x05, XY(x + 8, copy.top, 0));
                Write(w, 0x03, (x * 16 + 136) | static_cast<u64>(copy.tex_bottom) << 16); Write(w, 0x05, XY(x + 16, copy.bottom, 0));
            }
            Send(w);
            ShuffleFinish();
            const std::vector<u32> color = WeaveTarget(COLOR, false);

            const float scale = GSConfig.UpscaleMultiplier;
            GSTextureCache::Target* const ct = g_texture_cache->GetTargetWithSharedBits(COLOR, 0);
            const u32 width = ct ? ct->m_texture->GetWidth() : 0;
            const u32 columns = static_cast<u32>(512 * scale), rows = static_cast<u32>(copy.bottom / 2 * scale);
            u32 wrong = 0, first = 0, got = 0, wanted = 0, kinds = 0;
            const bool whole = width >= columns && color.size() == depth.size() && color.size() >= static_cast<size_t>(width) * rows;
            for (u32 y = 0; whole && y < rows; y++)
            {
                for (u32 x = 0; x < columns; x++)
                {
                    float z;
                    std::memcpy(&z, &depth[static_cast<size_t>(y) * width + x], 4);
                    const u32 want = static_cast<u32>(static_cast<double>(z) * 4294967296.0) >> 8 & 0xff;
                    const u32 have = color[static_cast<size_t>(y) * width + x] >> 24;
                    kinds |= want;
                    if (want != have && wrong++ == 0)
                        first = y, got = have, wanted = want;
                }
            }
            const bool good = whole && wrong == 0 && kinds == 0x7f;
            failed += !good;
            std::printf("GS_SHUFFLE %s scale %.2f offset %d: %s, %u pixels wrong, first in row %u of %u (%u, not %u), bits seen %02x\n", good ? "ok  " : "FAIL", scale, static_cast<int>(offset), copy.what,
                wrong, first, rows, got, wanted, kinds);
            if (!whole)
                std::printf("GS_SHUFFLE no targets: width %u, color %zu, depth %zu\n", width, color.size(), depth.size());
        }
    }
    GSConfig.UserHacks_HalfPixelOffset = GSHalfPixelOffset::Off;
    std::printf("GS_SHUFFLE failed=%d\n", failed);
    return failed != 0;
}
