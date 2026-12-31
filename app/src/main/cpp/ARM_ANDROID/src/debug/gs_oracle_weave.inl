// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Draws made in groups (GS/GSDrawWeave.h) on the real renderer: random scenes of pieces whose layers repeat in turn
// are drawn with and without groups, and the targets have to be the same pixel by pixel, as the GPU holds them (the
// upscaled ones) and as the console would read them.

struct WeaveScene
{
    std::mt19937 rng;
    Writes setup;
    std::vector<Writes> packets;
    bool wraps = false; // colors do, instead of being clamped
    std::vector<bool> registers; // of each packet: nothing but registers
    std::string what;

    u32 Of(u32 n) { return rng() % n; }
    bool In(u32 n) { return rng() % n == 0; }

    struct Layer
    {
        u64 prim, tex0, tex1, clamp, alpha, test, fba, frame, zbuf, mip1;
        u32 alpha_kind;
        bool fst;
    };

    static constexpr u32 SIZE = 256;
    static constexpr u32 FIRST_GROWING = 1000000, FIRST_PASSES = 2000000, FIRST_UNSEEN = 3000000;

    void Texels(u32 bp, u32 bw, u32 psm, u32 width, u32 height, u32 bytes)
    {
        std::vector<u8> data(std::max(bytes, 16u));
        const u32 kind = Of(3);
        for (u32 i = 0; i < data.size(); i++)
            data[i] = kind == 0 ? rng() : kind == 1 ? (i & 4 ? 0x80 : 0) + (rng() & 0x3f) : (i & 3) == 3 ? (In(2) ? 0x80 : 0) : rng();
        Writes w;
        Write(w, 0x50, static_cast<u64>(bp) << 32 | static_cast<u64>(bw) << 48 | static_cast<u64>(psm) << 56);
        Write(w, 0x51, 0); Write(w, 0x52, width | static_cast<u64>(height) << 32); Write(w, 0x53, 0);
        Regs(w);
        Writes image(1 + data.size() / 16);
        image[0] = {data.size() / 16 | 1ull << 15 | 2ull << 58, 0};
        std::memcpy(image.data() + 1, data.data(), data.size());
        packets.push_back(std::move(image));
    }
    void Texture(u32 psm, u32 bp)
    {
        // 64x64 and its smaller levels, 0x40 blocks apart
        for (u32 level = 0; level < 4; level++)
        {
            const u32 side = 64 >> level;
            Texels(bp + level * 0x40, 1, psm, side, side, side * side * (psm == 0 ? 4 : psm == 0x13 ? 1 : 2) / (psm == 0x14 ? 4 : 1));
        }
    }
    void Regs(const Writes& writes)
    {
        Writes p;
        p.push_back({writes.size() | 1ull << 15 | 1ull << 60, 0xe});
        p.insert(p.end(), writes.begin(), writes.end());
        packets.push_back(std::move(p));
    }

    // Small draws to a few targets in turn, each of which may also be what a draw to another one reads. A queue that
    // brings the draws of a target together must keep every such pair in its order.
    void Passes()
    {
        struct Target { u32 page, width, psm; };
        constexpr std::array<Target, 5> targets{{{0, 4, 0}, {0x60, 4, 0}, {0x80, 1, 2}, {0x88, 1, 0}, {0x90, 1, 2}}};
        const u32 count = 2 + Of(4), rounds = 60 + Of(160), few = 2 + Of(12);
        what = fmt::format("passes: targets={} rounds={} reads 1/{}", count, rounds, few);
        Texture(0, 0x2000);
        Texture(2, 0x2200);
        const auto points = [&](Writes& to, u32 side, bool whole) {
            const u32 size = whole ? side : 4 + Of(side / 2), x = whole ? 0 : Of(side - size), y = whole ? 0 : Of(side - size), z = Of(0x4000);
            for (u32 i = 0; i < 4; i++)
            {
                const float s = i & 2 ? 0.95f : 0.05f, t = i & 1 ? 0.95f : 0.05f;
                u64 st = 0;
                std::memcpy(&st, &s, 4); std::memcpy(reinterpret_cast<u8*>(&st) + 4, &t, 4);
                Write(to, 0x02, st); Write(to, 0x01, (rng() & 0xffffffffu) | 0x3f800000ull << 32);
                Write(to, 0x05, (0x8000 + (x + (i & 2 ? size : 0)) * 16) | static_cast<u64>(0x8000 + (y + (i & 1 ? size : 0)) * 16) << 16 | static_cast<u64>(z) << 32);
            }
        };
        const auto place = [&](Writes& to, u32 t, bool depth) {
            const u64 last = targets[t].width * 64 - 1;
            Write(to, 0x18, 0x0000800000008000ull); Write(to, 0x40, last << 16 | last << 48);
            Write(to, 0x4c, targets[t].page | static_cast<u64>(targets[t].width) << 16 | static_cast<u64>(targets[t].psm) << 24);
            Write(to, 0x4e, 0x40ull | static_cast<u64>(!depth) << 32);
            Write(to, 0x47, 1ull << 16 | static_cast<u64>(depth ? 2 : 1) << 17);
        };
        for (u32 t = 0; t < count; t++)
        {
            Writes w;
            Write(w, 0x1a, 1); Write(w, 0x46, 1); Write(w, 0x45, 0); Write(w, 0x49, 0); Write(w, 0x4a, 0); Write(w, 0x3b, 0x0000008000000000ull);
            place(w, t, false);
            if (t == 0) Write(w, 0x4e, 0x40);
            Write(w, 0x00, 4);
            points(w, targets[t].width * 64, true);
            Regs(w);
        }
        for (u32 n = 0, t = 0; n < rounds; n++)
        {
            t = In(3) ? t : Of(count);
            const u32 from = (t + 1 + Of(count - 1)) % count;
            const bool target = In(few), texture = target || !In(4);
            Writes w;
            place(w, t, t == 0 && !In(3));
            Write(w, 0x00, 4 | (texture ? 0x10 : 0) | (In(3) ? 0x40 : 0) | (In(2) ? 8 : 0));
            if (target)
            {
                const u64 log = targets[from].width == 4 ? 8 : 6;
                Write(w, 0x06, targets[from].page * 32 | static_cast<u64>(targets[from].width) << 14 | static_cast<u64>(targets[from].psm) << 20 | log << 26 | log << 30 | 1ull << 34 | static_cast<u64>(Of(2)) << 35);
            }
            else
            {
                const bool wide = In(2);
                Write(w, 0x06, (wide ? 0x2000 : 0x2200) | 1ull << 14 | (wide ? 0ull : 2ull) << 20 | 6ull << 26 | 6ull << 30 | 1ull << 34);
            }
            Write(w, 0x14, Of(2) << 5 | Of(2) << 6); Write(w, 0x08, 5); Write(w, 0x42, In(2) ? 0x44 : 0x48);
            points(w, targets[t].width * 64, In(6));
            Regs(w);
        }
        registers.resize(packets.size());
    }

    WeaveScene(u32 seed)
    {
        rng.seed(seed * 2654435761u);
        if (seed >= FIRST_PASSES && seed < FIRST_UNSEEN)
        {
            Passes();
            return;
        }
        // The scenes from here on start with a low target, and all but the first layer reach lower and lower: the target
        // grows between the pieces of a group.
        const bool grows = seed >= FIRST_GROWING && seed < FIRST_UNSEEN;
        // And in these the alpha of the target is 0 as long as no clear says otherwise, and a layer adds Cs * Ad to the
        // color: the renderer goes all the way with it and then sees that it changes nothing.
        const bool unseen = seed >= FIRST_UNSEEN;
        const u32 frame_psm = std::array<u32, 6>{0, 0, 0, 0, 1, 2}[Of(6)] * !unseen;
        const u32 z_psm = std::array<u32, 4>{0, 0, 1, 2}[Of(4)];
        const u32 layers = 2 + Of(3);
        const bool rising = In(4); // the alpha of the target gets above 0x7f in the middle of a group, and draws ask for it
        const bool over = In(4); // depths that the format does not hold
        const bool tame = !In(3); // only what the renderer does in one pass that reads no target
        const u64 rect = static_cast<u64>(SIZE - 1) << 16;
        const u32 high_z = z_psm == 0 ? In(2) ? 0x40000000u : 0x900000u : z_psm == 1 ? 0x900000u : 0x4000u;
        const u32 z_base = z_psm != 2 && In(3) ? 0x1000u : high_z, z_range = z_psm == 2 ? 0x4000u : 0x200000u;
        const bool same_vertices = !In(4) && !grows, flat = In(3), breaks = In(6), uploads = In(8), clears = In(6), reads = In(12), long_quads = In(4);
        Writes w;
        Write(w, 0x1a, 1); Write(w, 0x18, 0x0000800000008000ull); Write(w, 0x19, 0x0000800000008000ull);
        Write(w, 0x40, rect | rect << 32); Write(w, 0x41, rect | rect << 32);
        wraps = In(6);
        Write(w, 0x46, !wraps); Write(w, 0x45, In(6)); Write(w, 0x44, 0x5371426053714260ull); Write(w, 0x49, 0);
        Write(w, 0x3b, 0x0000008000000000ull | (In(2) ? 0x20 : 0) | (In(4) ? 1ull << 15 : 0)); Write(w, 0x3d, 0x406080);
        const auto clear = [&](Writes& to, u32 color) {
            Write(to, 0x4c, static_cast<u64>(SIZE / 64) << 16 | static_cast<u64>(frame_psm) << 24);
            Write(to, 0x4e, 0x40 | static_cast<u64>(z_psm) << 24);
            Write(to, 0x47, 1ull << 16 | 1ull << 17);
            Write(to, 0x4a, 0);
            Write(to, 0x00, 6); Write(to, 0x01, color | 0x3f800000ull << 32);
            Write(to, 0x05, 0x8000 | 0x8000ull << 16); Write(to, 0x05, (0x8000 + SIZE * 16) | static_cast<u64>(0x8000 + (grows ? 32 : SIZE) * 16) << 16);
        };
        clear(w, unseen ? rng() & 0xffffff : rising ? rng() & 0x7fffffff : rng());
        Regs(w);

        std::array<Layer, 5> layer;
        for (u32 i = 0; i < 5; i++)
        {
            Layer& l = layer[i];
            const u32 context = 0;
            const bool texture = !In(4), blend = i ? !In(5) : In(3);
            const u32 tex_psm = std::array<u32, 3>{0, 0x13, 0x14}[Of(3)], bp = 0x2000 + i * 0x200, cbp = 0x3000 + i * 0x20;
            const bool mip = texture && In(3);
            l.fst = !mip && In(3);
            l.prim = (In(6) ? 3u : 4u) | (In(5) ? 0 : 8) | (texture ? 0x10 : 0) | (In(6) ? 0x20 : 0) | (blend ? 0x40 : 0) | (l.fst ? 0x100 : 0) | context << 9;
            l.tex0 = bp | 1ull << 14 | static_cast<u64>(tex_psm) << 20 | 6ull << 26 | 6ull << 30 | static_cast<u64>(!In(4)) << 34 | static_cast<u64>(std::array<u32, 4>{0, 0, 1, 2}[Of(4)]) << 35;
            if (tex_psm)
                l.tex0 |= static_cast<u64>(cbp) << 37 | (In(3) ? 1ull << 61 : 4ull << 61);
            const u32 mmin = mip ? 2 + Of(4) : Of(2), mxl = mip ? 3 : 0;
            l.tex1 = (mip && In(4)) | mxl << 2 | Of(2) << 5 | mmin << 6 | static_cast<u64>(Of(2)) << 19;
            l.clamp = Of(2) | Of(2) << 2;
            l.mip1 = (bp + 0x40) | 1ull << 14 | static_cast<u64>(bp + 0x80) << 20 | 1ull << 34 | static_cast<u64>(bp + 0xc0) << 40 | 1ull << 54;
            // Mostly what games use, sometimes anything.
            const std::array<u64, 7> usual{0x44, 0x48, 0x68 | static_cast<u64>(Of(256)) << 32, 0x58, 0x52, 0x42, 0x64 | 0x60ull << 32};
            l.alpha = In(5) ? (rng() & 0xaa ? (Of(3) | Of(3) << 2 | Of(3) << 4 | Of(3) << 6) : 0x44) | static_cast<u64>(Of(256)) << 32 : usual[Of(7)];
            if (tame) l.alpha = std::array<u64, 3>{0x44, 0x48, 0x68 | static_cast<u64>(Of(129)) << 32}[Of(3)];
            l.test = 1ull << 16 | static_cast<u64>(In(5) ? 1 + Of(3) : 2) << 17;
            if (In(2)) l.test |= 1 | (In(4) ? Of(8) : 5u) << 1 | static_cast<u64>(In(2) ? 0x80 : Of(160)) << 4 | static_cast<u64>(Of(4)) << 12;
            if (In(tame ? 12 : 4)) l.test |= 1ull << 14 | static_cast<u64>(Of(2)) << 15;
            l.fba = In(5);
            l.frame = static_cast<u64>(SIZE / 64) << 16 | static_cast<u64>(frame_psm) << 24 | (In(4) ? 0xff000000ull << 32 : !tame && In(12) ? static_cast<u64>(rng()) << 32 : 0);
            l.zbuf = 0x40 | static_cast<u64>(z_psm) << 24 | (i && !In(4) ? 1ull << 32 : 0);
            l.alpha_kind = Of(5);
            if (rising)
            {
                l.alpha_kind = i ? 5 : 1;
                l.fba = 0;
                l.frame &= 0xffffffff;
                if (i == 0)
                    l.test = (l.test & ~0xf000ull) | 1ull << 14 | static_cast<u64>(In(4)) << 15;
                else
                    l.test &= ~(1ull << 14);
            }
            if (unseen)
            {
                l.frame |= 0xff000000ull << 32;
                if (i == 1 + seed % (layers - 1))
                {
                    l.prim |= 0x40;
                    l.alpha = 0x58;
                    l.test &= ~(1ull << 14);
                    l.zbuf |= 1ull << 32;
                }
            }
            Texture(tex_psm, bp);
            if (tex_psm)
                Texels(cbp, 1, 0, tex_psm == 0x13 ? 16 : 8, tex_psm == 0x13 ? 16 : 2, tex_psm == 0x13 ? 1024 : 64);
        }
        what = fmt::format("layers={} frame={} z={} zbase={:x} same={} flat={} breaks={} uploads={} clears={} reads={} rising={} over={}", layers, frame_psm, z_psm, z_base, same_vertices, flat, breaks, uploads, clears, reads, rising, over);
        for (u32 i = 0; i < layers; i++)
            what += fmt::format(" | prim {:x} tex0 {:x} tex1 {:x} alpha {:x} test {:x} fba {} fbmsk {:x} zmsk {} a{}", layer[i].prim, layer[i].tex0, layer[i].tex1, layer[i].alpha, layer[i].test, layer[i].fba, layer[i].frame >> 32, layer[i].zbuf >> 32, layer[i].alpha_kind);

        struct Point { u32 x, y, z, rgba; float s, t, q; };
        const u32 rounds = 20 + Of(80), points = 4 + (long_quads ? Of(12) : 0);
        std::vector<Point> v(points);
        for (u32 n = 0; n < rounds; n++)
        {
            for (u32 i = 0; i < layers; i++)
            {
                if (i == 0 || !same_vertices)
                {
                    const u32 cx = Of(SIZE - 40), anywhere = Of(SIZE - 40), size = 6 + Of(n % 8 == 0 ? 120 : 50);
                    const u32 cy = !grows ? anywhere : i == 0 ? anywhere % 16 : std::min(anywhere % 32 + n / 8 * 40, SIZE - 40);
                    const u32 z = (z_base + Of(z_range)) | (over && In(3) ? z_psm == 1 ? 0x1000000u : z_psm == 2 ? 0x10000u : 0 : 0);
                    const float lod = static_cast<float>(Of(5)), q = std::exp2(-lod);
                    for (u32 j = 0; j < points; j++)
                    {
                        Point& p = v[j];
                        p.x = 0x8000 + (cx + (j / 2) * size * 2 / points) * 16 + Of(16);
                        p.y = 0x8000 + (cy + (j & 1) * size) * 16 + Of(16);
                        p.z = flat && n % 3 ? z : z + Of(0x400);
                        p.rgba = rng();
                        p.q = q * (0.8f + 0.02f * Of(20));
                        p.s = (0.02f + 0.9f * (j / 2) / points * 2) * p.q;
                        p.t = (0.03f + 0.9f * (j & 1)) * p.q;
                    }
                }
                if (breaks && In(29))
                    continue;
                const Layer& l = layer[breaks && In(37) ? 4 : i];
                if (uploads && In(23))
                    Texture(static_cast<u32>(l.tex0 >> 20) & 0x3f, l.tex0 & 0x3fff);
                if (clears && In(41))
                {
                    Writes c;
                    clear(c, rng());
                    Regs(c);
                }
                if (reads && In(31))
                {
                    // What the console waits for: a corner of the frame, back in local memory at another place.
                    Writes c;
                    Write(c, 0x50, static_cast<u64>(SIZE / 64) << 16 | static_cast<u64>(frame_psm) << 24 | static_cast<u64>(l.tex0 & 0x3fff) << 32 | 1ull << 48 | static_cast<u64>(frame_psm) << 56);
                    Write(c, 0x51, 0); Write(c, 0x52, 32 | 32ull << 32); Write(c, 0x53, 2);
                    Regs(c);
                }
                Writes r;
                Write(r, 0x00, l.prim); Write(r, 0x06, l.tex0); Write(r, 0x14, l.tex1); Write(r, 0x08, l.clamp); Write(r, 0x34, l.mip1);
                Write(r, 0x42, l.alpha); Write(r, 0x47, l.test); Write(r, 0x4a, l.fba); Write(r, 0x4c, l.frame); Write(r, 0x4e, l.zbuf);
                Regs(r);
                registers.resize(packets.size());
                registers.back() = true;
                Writes p;
                p.push_back({points | 1ull << 15 | 3ull << 60, l.fst ? 0x513ull : 0x512ull}); // UV or ST, RGBAQ, XYZ2
                for (const Point& at : v)
                {
                    u32 s, t, q, c = at.rgba ^ (i * 0x00331177);
                    const u32 a = c >> 24;
                    c = (c & 0xffffff) | (l.alpha_kind == 0 ? 0x80 : l.alpha_kind == 1 ? a & 0x7f : l.alpha_kind == 2 ? a | 0x80 : l.alpha_kind == 3 ? a : l.alpha_kind == 4 ? (n & 1) * 0x80 : n % 24 < 14 ? a & 0x7f : a | 0x80) << 24;
                    std::memcpy(&s, &at.s, 4); std::memcpy(&t, &at.t, 4); std::memcpy(&q, &at.q, 4);
                    if (l.fst)
                        p.push_back({static_cast<u64>(static_cast<u32>(at.s / at.q * 1024)) | static_cast<u64>(static_cast<u32>(at.t / at.q * 1024)) << 32, 0});
                    else
                        p.push_back({s | static_cast<u64>(t) << 32, q});
                    p.push_back({(c & 255) | static_cast<u64>(c >> 8 & 255) << 32, (c >> 16 & 255) | static_cast<u64>(c >> 24) << 32});
                    p.push_back({at.x | static_cast<u64>(at.y) << 32, at.z});
                }
                packets.push_back(std::move(p));
            }
        }
        registers.resize(packets.size());
    }
};

constexpr u32 SIZE_OF_FRAME = 256;
struct WeaveResult
{
    std::vector<u32> color, depth, memory;
    bool operator==(const WeaveResult&) const = default;
};

std::vector<u32> WeaveTarget(u32 bp, bool depth)
{
    std::vector<u32> out;
    GSTextureCache::Target* const target = g_texture_cache->GetTargetWithSharedBits(bp, depth ? 0x30 : 0);
    if (!target || !target->m_texture)
        return out;
    GSTexture* const tex = target->m_texture;
    const GSVector4i rect(tex->GetRect());
    auto download = g_gs_device->CreateDownloadTexture(rect.z, rect.w, tex->GetFormat());
    if (!download)
        return out;
    download->CopyFromTexture(rect, tex, rect, 0);
    download->Flush();
    if (!download->Map(rect))
        return out;
    const u32 words = GSTexture::GetCompressedBytesPerBlock(tex->GetFormat()) / 4;
    out.resize(static_cast<size_t>(rect.z) * rect.w * words);
    for (int y = 0; y < rect.w; y++)
        std::memcpy(out.data() + static_cast<size_t>(y) * rect.z * words, download->GetMapPointer() + y * download->GetMapPitch(), rect.z * words * 4);
    download->Unmap();
    return out;
}

WeaveResult WeavePlay(const WeaveScene& scene, bool groups, size_t limit = ~size_t(0), bool queue = false)
{
    GSreset(true);
    // A reset keeps the memory, and scenes change textures of their own.
    std::memset(g_gs_renderer->m_mem.vm8(), 0, 4 * 1024 * 1024);
    g_gs_renderer->m_mem.MarkAllPagesWritten();
    if (std::getenv("PURGE")) g_gs_device->PurgePool();
    if (const char* unset = std::getenv("UNSET")) GSDevice::s_unset_content = static_cast<u32>(std::strtoul(unset, nullptr, 16));
    GSState::s_weave_off = !groups;
    if (std::getenv("NOHOLD")) GSDevice::s_refuse_to_hold = 1;
    GSConfig.CoalesceRenderPasses = queue; // draws wait then for others of the same target
    static const bool each = std::getenv("QFLUSH") != nullptr;
    for (size_t i = 0; i < std::min(limit, scene.packets.size()); i++)
    {
        Transfer(scene.packets[i].data(), scene.packets[i].size());
        if (each) g_gs_device->FlushDeferredDraws();
    }
    GSFlushPendingDraws();
    g_gs_device->FlushDeferredDraws();
    WeaveResult result;
    Writes w;
    Write(w, 0x50, 16ull << 16);
    Write(w, 0x51, 0); Write(w, 0x52, 1024 | 512ull << 32); Write(w, 0x53, 1);
    Send(w);
    result.memory.assign(1024 * 512 + 4, 0);
    GSInitAndReadFIFO(reinterpret_cast<u8*>(result.memory.data()), 1024 * 512 / 4);
    // After it, as the last draw may have waited in the parser until then.
    result.color = WeaveTarget(0, false);
    result.depth = WeaveTarget(0x40 * 32, true);
    GSState::s_weave_off = false;
    return result;
}

// Scenes that came out wrong once, and the scale where they did. They stay what they were as long as WeaveScene does.
constexpr std::pair<float, u32> KNOWN_SCENES[] = {{1, 77}, {1, 678}, {1, 1330}, {1, 1999}, {1, 3892}, {1, 7867}, {1.25f, 5776}, {1.25f, 5778}, {1.25f, 8280}, {3, 4629}};

// Without a count, those.
int RunWeave(u32 first, u32 count)
{
    std::vector<u32> seeds;
    for (u32 seed = first; seed < first + count; seed++)
        seeds.push_back(seed);
    for (const auto& [scale, seed] : KNOWN_SCENES)
    {
        if (count == 0 && scale == GSConfig.UpscaleMultiplier)
            seeds.push_back(seed);
    }
    const bool known = count == 0;
    count = static_cast<u32>(seeds.size());
    const bool control = GSState::s_weave_off; // the same twice, to know that the scenes themselves are steady
    u32 queued = 0, wrong = 0, idle_wrong = 0, unset_wrong = 0, unsteady = 0, with_groups = 0, empty = 0;
    u64 groups = 0, pieces = 0, steps = 0, spilled = 0;
    std::printf("GS_WEAVE driver %s\n", g_gs_device->GetName().c_str());
    for (const u32 seed : seeds)
    {
        const WeaveScene scene(seed);
        const bool queue = known ? std::getenv("QUEUE") != nullptr : (seed % 2 != 0 || (seed >= WeaveScene::FIRST_PASSES && seed < WeaveScene::FIRST_UNSEEN)); // every other scene also goes through the queue of passes
        queued += queue;
        // At times there is no room to keep the geometry of a group, or only that of some of its layers.
        GSDevice::s_refuse_to_hold = seed / 2 % 4 == 0 ? 1 : seed / 2 % 4 == 1 ? 3 : 0;
        if (const char* times = std::getenv("STEADY"))
        {
            // Which beginnings of the scene come out differently from one time to the next?
            const int n = std::atoi(times);
            if (const char* only = std::getenv("AT"))
            {
                const size_t limit = std::atoi(only);
                const WeaveResult x = WeavePlay(scene, false, limit);
                const WeaveResult y = WeavePlay(scene, std::getenv("GROUPS") != nullptr, limit, queue);
                const u32 width = static_cast<u32>(SIZE_OF_FRAME * GSConfig.UpscaleMultiplier);
                u32 n = 0, x0 = ~0u, y0 = ~0u, x1 = 0, y1 = 0;
                for (u32 i = 0; i < x.color.size(); i++)
                {
                    if (x.color[i] == y.color[i]) continue;
                    if (n++ < 6) std::printf("GS_STEADY at %u,%u %08x %08x\n", i % width, i / width, x.color[i], y.color[i]);
                    x0 = std::min(x0, i % width); x1 = std::max(x1, i % width); y0 = std::min(y0, i / width); y1 = std::max(y1, i / width);
                }
                std::printf("GS_STEADY %u pixels in %u,%u..%u,%u\n", n, x0, y0, x1, y1);
                continue;
            }
            for (size_t limit = 40; limit <= scene.packets.size(); limit += 1 + (limit - 40) / 8)
            {
                std::string line;
                std::vector<WeaveResult> seen;
                for (int i = 0; i < n; i++)
                {
                    const WeaveResult now = WeavePlay(scene, false, limit);
                    size_t at = 0;
                    while (at < seen.size() && (seen[at].color != now.color || seen[at].depth != now.depth)) at++;
                    if (at == seen.size()) seen.push_back(now);
                    line += static_cast<char>('a' + at);
                }
                std::printf("GS_STEADY seed %u packets %zu: %s\n", seed, limit, line.c_str());
            }
        }
        // Registers alone draw nothing: with and without those after a draw the targets have to be the same.
        std::vector<size_t> cuts;
        for (size_t i = scene.packets.size() / 8; i < scene.packets.size(); i++)
        {
            if (scene.registers[i] && !scene.registers[i - 1])
                cuts.push_back(i);
        }
        for (u32 i = 0; i < (scene.wraps ? 16 : 2) && !cuts.empty(); i++)
        {
            const size_t cut = cuts[(seed * 7919 + i * 104729) % cuts.size()];
            const WeaveResult a = WeavePlay(scene, !control, cut, queue), b = WeavePlay(scene, !control, cut + 1, queue);
            const bool same = a == b;
            idle_wrong += !same;
            if (!same)
            {
                const auto count = [](const std::vector<u32>& x, const std::vector<u32>& y) {
                    u32 n = x.size() != y.size() ? 1000000 : 0;
                    for (size_t j = 0; j < std::min(x.size(), y.size()); j++) n += x[j] != y[j];
                    return n;
                };
                size_t at = 0;
                while (at + 1 < a.color.size() && a.color[at] == b.color[at]) at++;
                std::printf("GS_IDLE seed %u: registers of packet %zu change color %u (%08x %08x) depth %u memory %u: %s\n", seed, cut, count(a.color, b.color),
                    a.color.empty() ? 0 : a.color[at], b.color.empty() ? 0 : b.color[at], count(a.depth, b.depth), count(a.memory, b.memory), scene.what.c_str());
                // A driver that draws the same commands in two ways is not our fault, but nothing is to hide behind it.
                const bool settles = WeavePlay(scene, !control, cut, queue) == WeavePlay(scene, !control, cut + 1, queue);
                std::printf("GS_IDLE   %s\n", settles ? "the same when played again" : "every time");
                idle_wrong -= settles;
                unsteady += settles;
            }
        }
        // What a target holds before anything is drawn or loaded there is not for the game to see.
        {
            std::vector<u32> a, b;
            const auto differ = [&] {
                GSDevice::s_unset_content = 0x7f123456;
                a = WeavePlay(scene, !control, ~size_t(0), queue).memory;
                GSDevice::s_unset_content = 0x10fedcba;
                b = WeavePlay(scene, !control, ~size_t(0), queue).memory;
                GSDevice::s_unset_content = 0;
                return a != b;
            };
            const bool once = differ(), always = once && differ();
            unsteady += once && !always;
            u32 n = 0, at = 0;
            for (u32 i = 0; i < std::min(a.size(), b.size()); i++)
            {
                if (a[i] != b[i] && n++ == 0)
                    at = i;
            }
            if (always)
            {
                unset_wrong++;
                std::printf("GS_UNSET seed %u: %u words of memory, first in block %x: %08x %08x: %s\n", seed, n, at / 64, a[at], b[at], scene.what.c_str());
            }
        }
        const WeaveResult plain = WeavePlay(scene, false);
        const GSDrawWeave::State* const state = g_gs_renderer->GetWeave();
        Require(state != nullptr, "The renderer makes no groups");
        const u64 g0 = state->groups, p0 = state->grouped, s0 = state->drawn, f0 = state->spilled;
        const WeaveResult woven = WeavePlay(scene, !control, ~size_t(0), queue);
        const u64 made = state->groups - g0;
        groups += made; pieces += state->grouped - p0; steps += state->drawn - s0; spilled += state->spilled - f0;
        with_groups += made != 0;
        empty += plain.color.empty();
        const auto differ = [](const std::vector<u32>& a, const std::vector<u32>& b, u32& most) {
            u32 n = a.size() != b.size();
            for (size_t i = 0; i < std::min(a.size(), b.size()); i++)
            {
                if (a[i] == b[i]) continue;
                n++;
                for (u32 s = 0; s < 32; s += 8)
                    most = std::max<u32>(most, std::abs(static_cast<int>(a[i] >> s & 255) - static_cast<int>(b[i] >> s & 255)));
            }
            return n;
        };
        u32 most_color = 0, most_depth = 0, most_memory = 0;
        const u32 color = differ(plain.color, woven.color, most_color), depth = differ(plain.depth, woven.depth, most_depth), memory = differ(plain.memory, woven.memory, most_memory);
        if (color || depth || memory)
        {
            wrong++;
            std::printf("GS_WEAVE seed %u queue %d groups %llu color %u (%u) depth %u (%u) memory %u (%u) of %zu: %s\n", seed, queue, static_cast<unsigned long long>(made), color, most_color, depth, most_depth, memory, most_memory, plain.color.size(), scene.what.c_str());
            // The shortest beginning of the scene that shows it.
            size_t good = 0, bad = scene.packets.size();
            while (bad - good > 1)
            {
                const size_t half = (good + bad) / 2;
                const WeaveResult a = WeavePlay(scene, false, half), b = WeavePlay(scene, !control, half, queue);
                (a.color == b.color && a.depth == b.depth ? good : bad) = half;
            }
            const WeaveResult a = WeavePlay(scene, false, bad);
            const u64 g1 = state->groups, p1 = state->grouped, m1 = state->made;
            const WeaveResult b = WeavePlay(scene, !control, bad, queue);
            const auto first_at = [&](const char* name, const std::vector<u32>& x, const std::vector<u32>& y) {
                const u32 width = static_cast<u32>(SIZE_OF_FRAME * GSConfig.UpscaleMultiplier);
                u32 n = 0, x0 = ~0u, y0 = ~0u, x1 = 0, y1 = 0, at = ~0u;
                for (u32 i = 0; i < std::min(x.size(), y.size()); i++)
                {
                    if (x[i] == y[i]) continue;
                    if (n++ == 0) at = i;
                    x0 = std::min(x0, i % width); x1 = std::max(x1, i % width); y0 = std::min(y0, i / width); y1 = std::max(y1, i / width);
                }
                if (n) std::printf("GS_WEAVE   %s: %u pixels in %u,%u..%u,%u, first %08x and with groups %08x\n", name, n, x0, y0, x1, y1, x[at], y[at]);
            };
            std::printf("GS_WEAVE   seen after %zu of %zu packets, groups %llu parts %llu pieces %llu\n", bad, scene.packets.size(),
                static_cast<unsigned long long>(state->groups - g1), static_cast<unsigned long long>(state->made - m1), static_cast<unsigned long long>(state->grouped - p1));
            first_at("color", a.color, b.color);
            first_at("depth", a.depth, b.depth);
        }
    }
    std::printf("GS_WEAVE constants written %llu, reused %llu\n", static_cast<unsigned long long>(GSDeviceVK::s_constants_written), static_cast<unsigned long long>(GSDeviceVK::s_constants_reused));
    std::printf("GS_WEAVE scenes=%u wrong=%u idle_wrong=%u grouped=%u empty=%u groups=%llu pieces=%llu steps=%llu failed=%llu held=%llu scale=%.2f\n", count, wrong, idle_wrong, with_groups, empty,
        static_cast<unsigned long long>(groups), static_cast<unsigned long long>(pieces), static_cast<unsigned long long>(steps), static_cast<unsigned long long>(spilled), static_cast<unsigned long long>(GSDevice::s_held_draws), GSConfig.UpscaleMultiplier);
    std::printf("GS_UNSET scenes=%u wrong=%u unsteady=%u\n", count, unset_wrong, unsteady);
    return wrong != 0 || idle_wrong != 0 || unset_wrong != 0 || unsteady > 1 + count / 100 || GSDevice::s_held_draws < queued * 4 || empty != 0 || (first < WeaveScene::FIRST_PASSES && with_groups < (known ? (count + 1) / 2 : count / 20));
}
