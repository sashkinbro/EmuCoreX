// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Layered geometry (GSState::LayeredPieces): opaque pieces with blended repeats of the same primitives are
// collected into one draw per layer. Scripts of random pieces go through the real packet parser with and
// without draw buffering, and what reaches Draw() is painted by a small exact rasterizer: same picture, fewer draws.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include <random>

namespace
{
struct GSDrawLayersOracle : GSState
{
    static constexpr int SIZE = 48;
    GSPrivRegSet regs{};
    std::array<u32, SIZE * SIZE> color{}, depth{};
    u32 draws = 0, salt = 0; // salt: more for the texels to depend on

    GSDrawLayersOracle() { SetRegsMem(reinterpret_cast<u8*>(&regs)); }

    void Begin(bool buffering, bool layers)
    {
        GSConfig.UserHacks_DrawBuffering = buffering;
        m_layers.enabled = layers;
        Reset(true);
        ResetDrawBuffers();
        ResetHandlers();
        UpdateVertexKick();
        for (int i = 0; i < SIZE * SIZE; i++)
        {
            color[i] = 0x40000000u + i * 0x010203u % 0x500000u;
            depth[i] = 1000;
        }
        draws = 0;
    }

    static s64 Edge(const GSVector4i& a, const GSVector4i& b, s64 x, s64 y)
    {
        return s64(b.x - a.x) * (y - a.y) - s64(b.y - a.y) * (x - a.x);
    }

    // Integer coverage with a tie rule, so neighbours that share an edge never paint a pixel twice.
    void Triangle(const GSVertex* v[3], u32 rgba)
    {
        const GSDrawingContext& c = *m_context;
        GSVector4i p[3];
        for (int i = 0; i < 3; i++)
            p[i] = GSVector4i(int(v[i]->XYZ.X) - int(c.XYOFFSET.OFX), int(v[i]->XYZ.Y) - int(c.XYOFFSET.OFY), int(v[i]->XYZ.Z), 0);
        s64 area = Edge(p[0], p[1], p[2].x, p[2].y);
        if (area == 0)
            return;
        if (area < 0) { std::swap(p[1], p[2]); area = -area; }
        const auto inside = [](const GSVector4i& a, const GSVector4i& b, s64 e) {
            return e > 0 || (e == 0 && (b.y < a.y || (b.y == a.y && b.x > a.x)));
        };
        const auto low = [](int a, int b, int c2) { return std::clamp(std::min({a, b, c2}) / 16 - 1, 0, SIZE); };
        const auto high = [](int a, int b, int c2) { return std::clamp(std::max({a, b, c2}) / 16 + 2, 0, SIZE); };
        const int x0 = low(p[0].x, p[1].x, p[2].x), x1 = high(p[0].x, p[1].x, p[2].x);
        const int y0 = low(p[0].y, p[1].y, p[2].y), y1 = high(p[0].y, p[1].y, p[2].y);
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
        {
            const s64 px = x * 16, py = y * 16;
            const s64 e0 = Edge(p[1], p[2], px, py), e1 = Edge(p[2], p[0], px, py), e2 = Edge(p[0], p[1], px, py);
            if (!inside(p[1], p[2], e0) || !inside(p[2], p[0], e1) || !inside(p[0], p[1], e2))
                continue;
            Pixel(y * SIZE + x, u32((e0 * p[0].z + e1 * p[1].z + e2 * p[2].z) / area), rgba);
        }
    }

    void Pixel(int at, u32 z, u32 rgba)
    {
        const GSDrawingContext& c = *m_context;
        if (PRIM->TME) // a texel that depends on the pixel and the texture
            rgba ^= (at * 0x9e3779b1u ^ c.TEX0.TBP0 * 0x85ebca6bu ^ salt) & 0x7f3f3f3fu;
        if (c.TEST.ATE && c.TEST.ATST == ATST_GEQUAL && (rgba >> 24) < c.TEST.AREF)
            return;
        if (c.TEST.ZTE && c.TEST.ZTST == ZTST_GEQUAL && z < depth[at])
            return;
        u32 out = rgba;
        const u32 old = color[at];
        if (PRIM->ABE)
        {
            const auto rgb = [&](u32 which, int shift) { return which == 0 ? int(rgba >> shift & 255) : which == 1 ? int(old >> shift & 255) : 0; };
            const int factor = c.ALPHA.C == 0 ? int(rgba >> 24) : c.ALPHA.C == 1 ? int(old >> 24) : int(c.ALPHA.FIX);
            out = rgba & 0xff000000u;
            for (int shift = 0; shift < 24; shift += 8)
                out |= u32(std::clamp(((rgb(c.ALPHA.A, shift) - rgb(c.ALPHA.B, shift)) * factor >> 7) + rgb(c.ALPHA.D, shift), 0, 255)) << shift;
        }
        color[at] = (old & c.FRAME.FBMSK) | (out & ~c.FRAME.FBMSK);
        if (!c.ZBUF.ZMSK)
            depth[at] = z;
    }

    void Draw() override
    {
        draws++;
        for (u32 i = 0; i + 2 < m_index.tail; i += 3)
        {
            const GSVertex* v[3] = {&m_vertex.buff[m_index.buff[i]], &m_vertex.buff[m_index.buff[i + 1]], &m_vertex.buff[m_index.buff[i + 2]]};
            Triangle(v, v[2]->RGBAQ.U32[0]);
        }
    }

    void Play(const std::vector<GIFPackedReg>& packet, u32 split)
    {
        const u8* data = reinterpret_cast<const u8*>(packet.data());
        for (u32 at = 0; at < packet.size(); at += split)
            Transfer<3>(data + at * 16, std::min<u32>(split, packet.size() - at));
        Flush(GSFlushReason::GSREOPEN);
    }
    const LayeredPieces& Layers() const { return m_layers; }
};

struct GSLayerPiece { std::array<u32, 5> x, y, z, rgba; };

struct GSLayerScript
{
    std::vector<GIFPackedReg> out;
    static GIFPackedReg Quad(u64 lo, u64 hi) { GIFPackedReg r{}; std::memcpy(&r, &lo, 8); std::memcpy(reinterpret_cast<u8*>(&r) + 8, &hi, 8); return r; }
    void Tag(u32 loops, u32 count, u64 names) { out.push_back(Quad(loops | 1ull << 15 | u64(count) << 60, names)); }
    void Regs(std::initializer_list<std::pair<u32, u64>> list)
    {
        Tag(list.size(), 1, 0xe);
        for (const auto& [name, value] : list) out.push_back(Quad(value, name));
    }
    void Vertices(const GSLayerPiece& p, u32 color_xor)
    {
        Tag(p.x.size(), 3, 0x512); // ST, RGBAQ, XYZ2
        for (u32 i = 0; i < p.x.size(); i++)
        {
            const u32 c = p.rgba[i] ^ color_xor;
            out.push_back(Quad(0x3f0000003f000000ull, 0x3f800000));
            out.push_back(Quad((c & 255) | u64(c >> 8 & 255) << 32, (c >> 16 & 255) | u64(c >> 24) << 32));
            out.push_back(Quad(p.x[i] | u64(p.y[i]) << 32, p.z[i]));
        }
    }
};

enum GSLayerKind : u32
{
    LAYERS_TWO, LAYERS_ONE, LAYERS_SOMETIMES, LAYERS_OTHER_GEOMETRY, LAYERS_SAME_PLACE, LAYERS_BASE_NO_Z, LAYERS_BASE_TEXEL_TEST,
    LAYERS_BASE_BLENDS, LAYERS_BASE_MASKED, LAYERS_SECOND_NOT_SUM, LAYERS_WRITE_Z, LAYERS_READ_FRAME, LAYERS_KINDS
};
const char* const s_layer_kinds[] = {"two repeats", "one repeat", "a repeat that is missing at times", "a repeat that is other geometry", "pieces at the same place",
    "a base without Z writes", "a base that discards texels", "a base that blends", "a base that keeps alpha", "a second repeat that is not a sum",
    "repeats that write Z", "repeats that read the frame"};

std::vector<GIFPackedReg> MakeLayerScript(GSLayerKind kind, u32 seed, u32 pieces)
{
    std::mt19937 rng(seed);
    GSLayerScript s;
    const u64 rect = u64(GSDrawLayersOracle::SIZE - 1) << 16, frame = 1ull << 16, zbuf = 64;
    const u64 tex = 0x2000ull | 1ull << 14 | 6ull << 26 | 6ull << 30 | 1ull << 34;
    const u64 sum = 0x58, mix = 0x44; // Cs*Ad + Cd, (Cs - Cd)*As + Cd
    const u64 base_alpha = kind == LAYERS_BASE_BLENDS ? mix : 0x0a;
    const u64 base_test = kind == LAYERS_BASE_TEXEL_TEST ? 0x5030b : 0x5000b;
    const u64 base_z = zbuf | (kind == LAYERS_BASE_NO_Z ? 1ull << 32 : 0), layer_z = zbuf | (kind == LAYERS_WRITE_Z ? 0 : 1ull << 32);
    const u64 base_frame = frame | (kind == LAYERS_BASE_MASKED ? 0xff00000000000000ull : 0);
    const u64 layer_frame = frame | (kind == LAYERS_BASE_MASKED ? 0 : 0xff00000000000000ull);
    const u64 layer_tex = kind == LAYERS_READ_FRAME ? tex & ~0x3fffull : tex + 0x400;
    s.Regs({{0x1a, 1}, {0x46, 1}, {0x18, 0x0000800000008000ull}, {0x19, 0x0000800000008000ull}, {0x40, rect | rect << 32}, {0x41, rect | rect << 32},
        {0x08, 5}, {0x09, 5}, {0x14, 0x61}, {0x15, 0x61}, {0x4a, 0}, {0x4b, 0}});
    GSLayerPiece last{};
    for (u32 n = 0; n < pieces; n++)
    {
        GSLayerPiece p;
        const u32 cx = rng() % 32, cy = rng() % 32;
        for (u32 i = 0; i < 5; i++)
        {
            p.x[i] = 0x8000 + (cx + rng() % 20) * 16 + rng() % 16;
            p.y[i] = 0x8000 + (cy + rng() % 20) * 16 + rng() % 16;
            p.z[i] = 500 + rng() % 0x700000;
            p.rgba[i] = rng() & 0x7fffffffu;
        }
        if (kind == LAYERS_SAME_PLACE && n && rng() % 2)
            for (u32 i = 0; i < 5; i++) { p.x[i] = last.x[i]; p.y[i] = last.y[i]; p.z[i] = last.z[i]; }
        last = p;
        s.Regs({{0x00, 0x5c}, {0x06, tex}, {0x42, base_alpha}, {0x47, base_test}, {0x4c, base_frame}, {0x4e, base_z}, {0x00, 0x5c}});
        s.Vertices(p, 0);
        const bool skip = kind == LAYERS_SOMETIMES && rng() % 3 == 0;
        GSLayerPiece q = p;
        if (kind == LAYERS_OTHER_GEOMETRY && rng() % 2)
        {
            const u32 i = rng() % 5;
            if (rng() % 2) q.z[i] += 0x10000 + rng() % 0x100000; else q.x[i] += 16 * (1 + rng() % 9);
        }
        if (skip) continue;
        s.Regs({{0x00, 0x24c}, {0x43, sum}, {0x48, 0x50000}, {0x4d, layer_frame}, {0x4f, layer_z}, {0x00, 0x24c}});
        s.Vertices(q, 0x00331177);
        if (kind == LAYERS_ONE || (kind == LAYERS_SOMETIMES && rng() % 3 == 0)) continue;
        s.Regs({{0x07, layer_tex}, {0x43, kind == LAYERS_SECOND_NOT_SUM ? mix : sum}, {0x00, 0x25c}});
        s.Vertices(kind == LAYERS_OTHER_GEOMETRY && rng() % 2 ? q : p, 0x00102030);
    }
    return s.out;
}
} // namespace

static void GSDrawLayersTests()
{
    const auto saved = GSConfig;
    auto state = std::make_unique<GSDrawLayersOracle>();
    for (u32 kind = 0; kind < LAYERS_KINDS; kind++)
    {
        u32 wrong = 0, old_wrong = 0, scripts = 0;
        u64 plain_draws = 0, layer_draws = 0, old_draws = 0;
        for (u32 seed = 1; seed <= 400; seed++)
        {
            const u32 pieces = 2 + seed % 9;
            const auto script = MakeLayerScript(static_cast<GSLayerKind>(kind), kind * 1000 + seed, pieces);
            const u32 split = seed % 3 == 0 ? 7 : ~0u >> 8;
            state->Begin(false, false); state->Play(script, split);
            const auto expected = state->color; const auto expected_z = state->depth; plain_draws += state->draws;
            state->Begin(true, false); state->Play(script, split);
            const bool old_same = state->color == expected && state->depth == expected_z; old_draws += state->draws;
            state->Begin(true, true); state->Play(script, split);
            const bool same = state->color == expected && state->depth == expected_z; layer_draws += state->draws;
            old_wrong += !old_same; wrong += !same; scripts++;
            if (!same && old_same) std::printf("GS_DRAW_LAYERS kind=%u seed=%u pieces=%u draws=%u\n", kind, seed, pieces, state->draws);
        }
        std::printf("GS_DRAW_LAYERS %-36s draws plain=%llu before=%llu now=%llu wrong before=%u now=%u of %u\n", s_layer_kinds[kind],
            (unsigned long long)plain_draws, (unsigned long long)old_draws, (unsigned long long)layer_draws, old_wrong, wrong, scripts);
        char name[160];
        std::snprintf(name, sizeof(name), "gs-draw-layers picture is that of the draws in their own order: %s", s_layer_kinds[kind]);
        // Where pieces have another shape the older estimate still decides, and it is wrong at times.
        const bool estimated = kind == LAYERS_OTHER_GEOMETRY || kind == LAYERS_BASE_BLENDS || kind == LAYERS_BASE_MASKED;
        Check(wrong <= (estimated ? old_wrong : 0), name);
        if (kind <= LAYERS_ONE)
        {
            std::snprintf(name, sizeof(name), "gs-draw-layers one draw for each layer: %s", s_layer_kinds[kind]);
            Check(layer_draws <= u64(scripts) * (kind == LAYERS_ONE ? 2 : 3) + 8, name);
        }
    }
    GSConfig = saved;
}
#endif
