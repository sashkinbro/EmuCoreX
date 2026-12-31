// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// The geometry of draws that wait lies in the ring before any command buffer reads it. Whatever is submitted, waited for
// or asked of the ring meanwhile, nothing may be given a place that a waiting draw or one the GPU has still to make owns.

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
void GSDeviceVK::TestHeldGeometry(void (*check)(bool, const char*))
{
    if (!m_allocator) return; // said by the test before
    EndRenderPass();
    constexpr u32 SIZE = 64 * 1024, HELD = SIZE / 4;
    const bool expand = m_features.vs_expand;
    m_features.vs_expand = false; // the ring is not bound as a storage buffer here
    struct Piece { u32 at, size; u64 counter; bool held; };
    for (const bool grows : {false, true})
    {
        VKStreamBuffer& ring = m_vertex_stream_buffer;
        const bool made = ring.Create(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, SIZE, "held-geometry", grows ? SIZE * 4 : 0);
        check(made, "GS held geometry: the test creates its ring");
        if (!made) break;
        std::vector<Piece> live;
        VkBuffer buffer = ring.GetBuffer();
        u32 random = 12345, overlaps = 0, replaced = 0, stuck = 0, held = 0, held_all = 0, submits = 0, over_submits = 0, wraps = 0, since = 0, last = 0;
        const auto next = [&random](u32 limit) { random = random * 1664525 + 1013904223; return (random >> 8) % limit; };
        const auto release = [&] {
            ring.Release();
            for (Piece& piece : live)
            {
                if (piece.held) { piece.held = false; piece.counter = GetCurrentFenceCounter(); }
            }
            held = since = 0;
        };
        const auto take = [&](u32 size, bool hold) {
            if (ring.GetBuffer() != buffer)
            {
                buffer = ring.GetBuffer();
                replaced += held != 0;
                live.clear(); // the old buffer lives on for them
                last = 0;
            }
            std::erase_if(live, [&](const Piece& piece) { return !piece.held && piece.counter <= GetCompletedFenceCounter(); });
            const u32 at = ring.GetCurrentOffset();
            for (const Piece& piece : live)
                overlaps += at < piece.at + piece.size && piece.at < at + size;
            overlaps += at + size > ring.GetCurrentSize() || at % 32 != 0;
            wraps += at < last;
            last = at;
            if (hold) ring.Hold();
            ring.CommitMemory(size);
            live.push_back({at, size, GetCurrentFenceCounter(), hold});
            since += held != 0 || hold ? size : 0;
            held += hold ? size : 0;
            held_all += hold;
        };
        for (u32 step = 0; step < 24000; step++)
        {
            if (grows && step == 12000 && ring.GetCurrentSize() == SIZE)
            {
                // A quick GPU always leaves room, and the ring never has to grow: one request larger than all of it.
                release();
                if (ring.ReserveMemory(SIZE + 32, 32)) take(SIZE + 32, false);
            }
            const u32 what = next(64), size = (next(8) == 0 ? next(128) + 1 : next(24) + 1) * 32;
            if (what < 32)
            {
                if (held + size > HELD || since > SIZE / 2) release();
                if (ring.ReserveMemory(size, 32)) take(size, true); // else the queue keeps a copy
            }
            else if (what < 56)
            {
                if (since > SIZE / 2) release();
                bool there = ring.ReserveMemory(size, 32);
                if (!there)
                {
                    ExecuteCommandBuffer(false);
                    submits++;
                    there = ring.ReserveMemory(size, 32);
                }
                if (there) take(size, false);
                else if (stuck++ > 20) break;
            }
            else if (what < 61)
            {
                ExecuteCommandBuffer(what == 56);
                submits++;
                over_submits += held != 0;
            }
            else release();
        }
        release();
        std::printf("GS_HELD grows=%d overlaps=%u replaced=%u stuck=%u held=%u submits=%u while held=%u wraps=%u size=%u\n",
            grows, overlaps, replaced, stuck, held_all, submits, over_submits, wraps, ring.GetCurrentSize());
        check(overlaps == 0, "GS held geometry: nothing gets the place of what is still to be drawn");
        check(replaced == 0, "GS held geometry: the ring is not replaced under waiting draws");
        check(stuck == 0, "GS held geometry: there is room again once the draws are made");
        check(held_all > 5000 && over_submits > 500 && wraps > 100 && (!grows || ring.GetCurrentSize() > SIZE), "GS held geometry: the test comes to all of it");
        ExecuteCommandBuffer(true);
        ring.Destroy(false);
    }
    m_features.vs_expand = expand;
}
#endif
