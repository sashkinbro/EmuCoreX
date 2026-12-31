// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Draws whose registers repeat in turn (GS/GSDrawWeave.h) are made in groups. Scripts of random pieces go through
// the real packet parser with and without groups; what reaches Draw(), or the steps of a group, is painted by the
// exact rasterizer of the layers' suite with everything a renderer would decide by the vertices mixed into the
// colours. Same picture, same registers afterwards, and groups where they are due.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include "GS/GSDrawWeave.h"

namespace
{
struct GSDrawWeaveOracle final : GSDrawLayersOracle
{
    struct Kept
    {
        std::vector<GSVertex> vertices;
        std::vector<u16> indices;
        GSDrawingContext context;
        GIFRegPRIM prim;
        u32 traits;
    };
    std::vector<Kept> kept;
    std::unique_ptr<GSDrawWeave::State> spare = std::make_unique<GSDrawWeave::State>();
    std::mt19937 rng;
    u64 bounds = 0, bounds_wrong = 0, bounded_parts = 0;
    u32 captured = 0, not_plain = 0, fail = 0; // one of so many draws is not plain, one of so many groups fails
    bool capturing = false, faults = false;

    void Start(bool buffering, bool layers, bool weave, u32 seed)
    {
        if (m_weave)
            spare = std::move(m_weave);
        if (weave)
        {
            m_weave = std::move(spare);
            m_weave->groups = m_weave->grouped = m_weave->made = m_weave->drawn = m_weave->alone = m_weave->spilled = m_weave->bounded = 0;
        }
        Begin(buffering, layers);
        std::memset(m_mem.vm8(), 0x35, 4 * 1024 * 1024);
        rng.seed(seed);
        faults = false;
    }
    void End() { DrainBackQueue(); }

    static u32 Mix(u32 a, u32 b) { return (a ^ b) * 0x9e3779b1u + (a >> 15); }

    // What a renderer decides for a whole draw by its vertices.
    u32 Traits()
    {
        const u32 alpha = (m_vt.m_max.c.a <= 128) | (m_vt.m_min.c.a >= 128) << 1 | (m_vt.m_min.c.a == m_vt.m_max.c.a) << 2;
        u32 t = Mix(alpha, static_cast<u32>(GSVector4i(m_vt.m_min.p).z) >= (1u << 23));
        for (int i = 0; i < 4; i++)
            t = Mix(t, m_vt.m_max.c.U32[i] > 0);
        if (PRIM->TME)
        {
            t = Mix(t, m_vt.IsLinear() | m_vt.IsRealLinear() << 1);
            const GIFRegTEX1& tex1 = m_context->TEX1;
            if (tex1.MXL > 0 && tex1.MMIN >= 2 && tex1.MMIN <= 5 && m_vt.m_lod.y > 0)
            {
                const GSVector2i levels = GSDrawWeave::MipLevels(tex1, m_vt.m_lod, PRIM->FST);
                t = Mix(t, 1 + levels.x * 8 + levels.y);
            }
            if (GSLocalMemory::m_psm[m_context->TEX0.PSM].pal > 0)
            {
                m_mem.m_clut.Read32(m_context->TEX0, m_draw_env->TEXA);
                for (u32 i = 0; i < 16; i++)
                    t = Mix(t, m_mem.m_clut[i]);
            }
        }
        if (texture_alpha && PRIM->TME)
        {
            // Known when the texture is.
            CalcAlphaMinMax(0x40, 0xc0);
            const auto& a = GetAlphaMinMax();
            t = Mix(t, (a.max == 0) | (a.max < 128) << 1 | (a.max <= 128) << 2 | (a.min < 128) << 3 | (a.min <= 128) << 4);
        }
        return t;
    }
    bool texture_alpha = false;

    void Paint(const GSVertex* vertices, const u16* indices, u32 count, u32 traits)
    {
        u32 texture = traits;
        if (PRIM->TME) // the texture as it is now
            for (u32 i = 0; i < 64; i++)
                texture = Mix(texture, m_mem.vm32()[(m_context->TEX0.TBP0 * 64 + i) & 0xfffff]);
        for (u32 i = 0; i + 2 < count; i += 3)
        {
            const GSVertex* v[3] = {&vertices[indices[i]], &vertices[indices[i + 1]], &vertices[indices[i + 2]]};
            salt = PRIM->TME ? Mix(Mix(texture, v[2]->ST.U32[0]), v[2]->ST.U32[1]) : 0;
            Triangle(v, v[2]->RGBAQ.U32[0] ^ (traits & 0x7f0f0f0f));
        }
        salt = 0;
    }

    void Draw() override
    {
        if (capturing)
        {
            captured++;
            if (!RoundsTexels())
            {
                // The bounds may have been put together from those of the pieces: count them again.
                const GSVector4 min_p = m_vt.m_min.p, max_p = m_vt.m_max.p, min_t = m_vt.m_min.t, max_t = m_vt.m_max.t;
                const GSVector4i min_c = m_vt.m_min.c, max_c = m_vt.m_max.c;
                m_fused_trace.Invalidate();
                m_vt.Update(m_vertex.buff, m_index.buff, m_vertex.tail, m_index.tail, GS_TRIANGLE_CLASS);
                const auto same = [](const auto& a, const auto& b) { return std::memcmp(&a, &b, sizeof(a)) == 0; };
                bounds_wrong += !(same(min_p, m_vt.m_min.p) && same(max_p, m_vt.m_max.p) && same(min_t, m_vt.m_min.t) &&
                                  same(max_t, m_vt.m_max.t) && same(min_c, m_vt.m_min.c) && same(max_c, m_vt.m_max.c));
                bounds++;
            }
            Kept k;
            k.vertices.assign(m_vertex.buff, m_vertex.buff + m_vertex.next);
            k.indices.assign(m_index.buff, m_index.buff + m_index.tail);
            k.context = *m_context;
            k.prim = *PRIM;
            k.traits = Traits();
            kept.back() = std::move(k);
            // The renderer may write into what it was given.
            std::memset(m_vertex.buff, 0xee, m_vertex.next * sizeof(GSVertex));
            std::memset(m_index.buff, 0xee, m_index.tail * sizeof(u16));
            return;
        }
        draws++;
        Paint(m_vertex.buff, m_index.buff, m_index.tail, Traits());
    }

    bool WeaveAllowed() const override { return true; }
    bool WeaveDrawWasPlain() override { return not_plain == 0 || rng() % not_plain != 0; }
    void WeaveBeginPart(u32 part) override
    {
        faults |= part != (part == 0 ? 0 : kept.size());
        faults |= part != 0 && failed; // nothing may be asked of the renderer after a part that it refused
        if (part == 0)
            kept.clear();
        failed = false;
        kept.emplace_back();
        capturing = true;
        captured = 0;
    }
    bool failed = false;
    bool WeaveEndPart(u32 part, u32, bool holds) override
    {
        faults |= captured > 1;
        capturing = false;
        failed = !holds || (fail != 0 && rng() % (fail * 2) == 0);
        return !failed;
    }
    bool WeaveEmit(const GSDrawWeave::Step* steps, u32 count) override
    {
        if (failed || (fail != 0 && rng() % fail == 0))
            return false;
        GSDrawingContext* const context = m_context;
        const GIFRegPRIM* const prim = PRIM;
        std::vector<u32> painted(kept.size());
        for (u32 i = 0; i < count; i++)
        {
            const GSDrawWeave::Step& s = steps[i];
            Kept& k = kept[s.part];
            if (s.first + s.count > k.indices.size())
            {
                faults = true;
                continue;
            }
            for (u32 j = s.first; j < s.first + s.count; j++)
                faults |= k.indices[j] >= k.vertices.size();
            m_context = &k.context;
            PRIM = &k.prim;
            Paint(k.vertices.data(), k.indices.data() + s.first, s.count, k.traits);
            painted[s.part] += s.count;
            draws++;
        }
        for (u32 i = 0; i < kept.size(); i++)
            faults |= painted[i] != kept[i].indices.size();
        m_context = context;
        PRIM = prim;
        return true;
    }

    struct Registers
    {
        std::array<u64, 11 + 2 * 12> r;
        std::array<u32, 2> palettes;
        GSVertex v;
        bool operator==(const Registers& o) const { return r == o.r && palettes == o.palettes && std::memcmp(&v, &o.v, sizeof(v)) == 0; }
    };
    Registers Now() const
    {
        Registers n{};
        std::memcpy(n.r.data(), &m_env, 88);
        for (u32 i = 0; i < 2; i++)
            std::memcpy(n.r.data() + 11 + 12 * i, &m_env.CTXT[i], 96);
        const auto decision = m_mem.m_clut.GetDecision();
        n.palettes = {decision.cbp[0], decision.cbp[1]};
        n.v = m_v;
        return n;
    }
    const GSDrawWeave::State& Weave() const { return *m_weave; }
};

enum GSWeaveKind : u32
{
    WEAVE_TWO, WEAVE_THREE, WEAVE_FOUR, WEAVE_FIVE, WEAVE_ONE, WEAVE_K, WEAVE_LEVELS, WEAVE_ALPHAS, WEAVE_PALETTES, WEAVE_PALETTE_IN_FRAME,
    WEAVE_UPLOADS, WEAVE_MOVES, WEAVE_BROKEN, WEAVE_CONTEXTS, WEAVE_NOT_PLAIN, WEAVE_FAILS, WEAVE_FLAT, WEAVE_SAME_PLACE, WEAVE_LONG, WEAVE_PALETTE_LEFT, WEAVE_TEXTURE_ALPHA, WEAVE_SHORT, WEAVE_KINDS
};
const char* const s_weave_kinds[] = {"two layers", "three layers", "four layers", "five layers, more than are looked for", "one layer, which the parser joins already",
    "another K for each piece and no levels", "pieces of several texture levels", "pieces with several ranges of alpha", "a palette load for each layer",
    "palettes inside the frame", "textures and palettes that change in between", "copies inside local memory in between", "an order that breaks at times",
    "layers in both contexts", "draws that are not plain at times", "groups that fail at times", "pieces of one depth at times", "all pieces at one place",
    "more pieces than a group takes", "a layer that takes the palette of the one before it, and groups that fail",
    "alpha that is on another side of one with that of the texture", "short runs, each with textures of its own"};

constexpr u32 WEAVE_SHORT_RUN = 5; // rounds; the first run is twice as long
std::vector<GIFPackedReg> MakeWeaveScript(GSWeaveKind kind, u32 seed, u32 rounds)
{
    std::mt19937 rng(seed * 7919 + kind);
    GSLayerScript s;
    const u64 rect = u64(GSDrawLayersOracle::SIZE - 1) << 16;
    const u64 rect2 = rect | rect << 32;
    s.Regs({{0x1a, 1}, {0x46, 1}, {0x18, 0x0000800000008000ull}, {0x19, 0x0000800000008000ull}, {0x40, rect2}, {0x41, rect2},
        {0x08, 5}, {0x09, 5}, {0x14, 0x61}, {0x15, 0x61}, {0x4a, 0}, {0x4b, 0}, {0x4c, 1ull << 16}, {0x4d, 1ull << 16}, {0x3b, 0x8000000080ull}});
    const u32 layers = kind == WEAVE_ONE ? 1 : kind == WEAVE_THREE ? 3 : kind == WEAVE_FOUR ? 4 : kind == WEAVE_FIVE ? 5 : 2 + (kind != WEAVE_TWO && seed % 4 == 0);
    const bool palettes = kind == WEAVE_PALETTES || kind == WEAVE_PALETTE_IN_FRAME || kind == WEAVE_UPLOADS || kind == WEAVE_PALETTE_LEFT;
    struct Layer { u64 prim, tex0, alpha, test, zbuf, clut; } layer[5];
    for (u32 i = 0; i < 5; i++)
    {
        const u64 context = kind == WEAVE_CONTEXTS ? i & 1 : 0;
        const bool texture = i != 1 || (seed & 1);
        layer[i].prim = 0xc | (texture ? 0x10 : 0) | (i ? 0x40 : (seed & 2) << 5) | context << 9;
        layer[i].tex0 = (0x2000ull + i * 0x100) | 1ull << 14 | (palettes ? 0x14ull << 20 : 0) | 6ull << 26 | 6ull << 30 | 1ull << 34;
        layer[i].clut = kind == WEAVE_PALETTE_IN_FRAME ? 0x10 + i : 0x3000 + i * 4;
        if (palettes)
            layer[i].tex0 |= layer[i].clut << 37 | (kind == WEAVE_PALETTE_LEFT && i == seed / 2 % layers ? 0 : 1ull << 61); // CLD 1: load it with every write
        layer[i].alpha = i == 0 ? 0x44 : i == 1 ? 0x48 : 0x58;
        layer[i].test = i == 0 && (seed & 4) ? 0x5000b | 0x30 << 4 : 0x50000;
        layer[i].zbuf = 64 | (i && (seed & 8) ? 1ull << 32 : 0);
    }
    const auto upload = [&](u32 block) {
        s.Regs({{0x50, u64(block) << 32 | 1ull << 48}, {0x51, 0}, {0x52, 8 | 8ull << 32}, {0x53, 0}});
        s.out.push_back(GSLayerScript::Quad(16 | 1ull << 15 | 2ull << 58, 0));
        for (u32 i = 0; i < 16; i++)
            s.out.push_back(GSLayerScript::Quad(rng() | u64(rng()) << 32, rng() | u64(rng()) << 32));
    };
    for (u32 i = 0; i < 5; i++)
        upload(layer[i].clut), upload(0x2000 + i * 0x100);

    const u32 vertices = kind == WEAVE_LONG && seed % 2 ? 40 : 4 + rng() % 4;
    std::vector<std::array<u32, 4>> v(vertices);
    for (u32 n = 0; n < rounds; n++)
    {
        const u32 spread = kind == WEAVE_LONG ? 6 : 16, cx = rng() % 40, cy = rng() % 40;
        const bool flat = kind == WEAVE_FLAT && rng() % 5 == 0, same = kind == WEAVE_SAME_PLACE && n;
        const u32 depth = ((n % 3 == 0 && kind == WEAVE_ALPHAS) || (kind == WEAVE_FLAT && seed % 2) ? 0x800000 : 500) + rng() % 0x700000;
        for (u32 i = 0; i < vertices; i++)
        {
            if (!same)
                v[i][0] = 0x8000 + (cx + rng() % spread) * 16 + rng() % 16, v[i][1] = 0x8000 + (cy + rng() % spread) * 16 + rng() % 16;
            v[i][2] = flat ? depth : depth + i * (1 + rng() % 0x1000);
            v[i][3] = rng() & 0x7fffffffu;
        }
        const u32 alphas = kind == WEAVE_ALPHAS ? rng() % 4 : kind == WEAVE_TEXTURE_ALPHA ? 3 + (rng() % 60 == 0) : 0;
        const float q = kind == WEAVE_LEVELS ? std::exp2(-static_cast<float>(rng() % 5)) : 1.0f;
        const u32 k = rng() % 0xfff;
        for (u32 i = 0; i < layers; i++)
        {
            if (kind == WEAVE_BROKEN && rng() % 23 == 0)
                continue;
            const Layer& l = layer[kind == WEAVE_BROKEN && rng() % 31 == 0 ? 4 : i];
            const u32 c = l.prim >> 9 & 1;
            if (kind == WEAVE_UPLOADS && rng() % 11 == 0)
                upload(rng() % 2 ? l.clut : (l.tex0 & 0x3fff));
            if (kind == WEAVE_MOVES && rng() % 11 == 0)
                s.Regs({{0x50, (0x2000ull + rng() % 3 * 0x100) | 1ull << 16 | (l.tex0 & 0x3fff) << 32 | 1ull << 48}, {0x51, 8ull << 32}, {0x52, 8 | 8ull << 32}, {0x53, 2}});
            const u64 tex1 = kind == WEAVE_K ? 0x61 | u64(k) << 32 | u64(k & 3) << 19 : kind == WEAVE_LEVELS ? 3ull << 2 | 1 << 5 | u64(4 + (seed & 1)) << 6 : 0x61;
            s.Regs({{0x00, l.prim}, {0x06 + c, l.tex0 + (kind == WEAVE_SHORT ? std::max(n / WEAVE_SHORT_RUN, 1u) * 0x20 : 0)}, {0x14 + c, tex1}, {0x42 + c, l.alpha}, {0x47 + c, l.test}, {0x4e + c, l.zbuf}});
            s.Tag(vertices, 3, 0x512);
            for (u32 j = 0; j < vertices; j++)
            {
                u32 rgba = v[j][3] ^ (i * 0x00331177);
                if (alphas) rgba = (rgba & 0xffffff) | (alphas == 1 ? 0x80u : alphas == 2 ? 0x90u + j : alphas == 3 ? 0x20u + j : 0x60u + j) << 24;
                const float st = (0.1f + 0.07f * j) * q;
                u32 st_bits, q_bits;
                std::memcpy(&st_bits, &st, 4);
                std::memcpy(&q_bits, &q, 4);
                s.out.push_back(GSLayerScript::Quad(st_bits | u64(st_bits) << 32, q_bits));
                s.out.push_back(GSLayerScript::Quad((rgba & 255) | u64(rgba >> 8 & 255) << 32, (rgba >> 16 & 255) | u64(rgba >> 24) << 32));
                s.out.push_back(GSLayerScript::Quad(v[j][0] | u64(v[j][1]) << 32, v[j][2]));
            }
        }
    }
    return s.out;
}

void GSWeaveOrderTests()
{
    std::mt19937 rng(5);
    auto order = std::make_unique<GSDrawWeave::Order>();
    u32 wrong_order = 0, too_late = 0, wrong_depth = 0;
    for (u32 test = 0; test < 600; test++)
    {
        order->Clear();
        const u32 count = 1 + rng() % GSDrawWeave::MAX_ROUNDS, range = 20 + rng() % (test % 5 == 0 ? 60000 : 2000), size = 1 + rng() % 300;
        const int from = test % 7 == 0 ? -20000 : -20;
        std::vector<GSVector4i> area(count);
        u32 depth = 0;
        for (u32 i = 0; i < count; i++)
        {
            const int x = from + static_cast<int>(rng() % range), y = from + static_cast<int>(rng() % range);
            area[i] = GSVector4i(x, y, x + 1 + static_cast<int>(rng() % size), y + 1 + static_cast<int>(rng() % size));
            order->Add(area[i]);
        }
        for (u32 i = 0; i < count; i++)
        {
            bool needed = order->Level(i) == 0;
            for (u32 j = 0; j < i; j++)
            {
                if (area[i].x < area[j].z && area[j].x < area[i].z && area[i].y < area[j].w && area[j].y < area[i].w)
                {
                    wrong_order += order->Level(j) >= order->Level(i);
                    needed |= order->Level(j) + 1 == order->Level(i);
                }
            }
            // Sides past what 16 bits hold are taken as its end and may meet where the areas do not.
            too_late += !needed && test % 5 != 0;
            depth = std::max(depth, order->Level(i) + 1);
        }
        wrong_depth += depth != order->Depth() || count != order->Count();
    }
    std::printf("GS_DRAW_WEAVE order wrong=%u late=%u depth=%u\n", wrong_order, too_late, wrong_depth);
    Check(wrong_order == 0, "gs-draw-weave pieces that meet keep their order");
    Check(too_late == 0, "gs-draw-weave a piece waits only for those it meets");
    Check(wrong_depth == 0, "gs-draw-weave the number of levels is right");
}

// The constants at an offset must be the ones asked for. What a command buffer has written is overwritten once the next
// one records, which the ring only does when the first is done: the rule does not know when that is.
void GSRecentConstantsTests()
{
    using Constants = GSHWDrawConfig::PSConstantBuffer;
    std::mt19937 rng(20261231);
    GSRecentConstants<Constants> recent;
    std::vector<Constants> ring;
    u32 wrong = 0, reused = 0, missed = 0;
    std::vector<u32> last; // what was written in this command buffer, the newest at the end
    u64 counter = 1;
    for (u32 i = 0; i < 200000; i++)
    {
        if (rng() % 64 == 0)
        {
            counter++;
            ring.clear();
            last.clear();
        }
        // Few kinds, which differ in one byte
        const u32 kind = rng() % (i % 3 ? 4 : 7);
        Constants c;
        reinterpret_cast<u8*>(&c)[kind * (sizeof(c) - 1) / 6] = 1;
        const auto newest = std::find(last.rbegin(), last.rend(), kind);
        if (const u32* const at = recent.Find(c, counter))
        {
            reused++;
            wrong += *at >= ring.size() || !(ring[*at] == c);
        }
        else
        {
            missed += newest - last.rbegin() < GSRecentConstants<Constants>::COUNT && newest != last.rend();
            recent.Add(c, static_cast<u32>(ring.size()), counter);
            ring.push_back(c);
            last.push_back(kind);
        }
    }
    std::printf("GS_DRAW_WEAVE constants reused=%u wrong=%u missed=%u\n", reused, wrong, missed);
    Check(wrong == 0 && reused > 100000, "gs-draw-weave constants are reused only where they still lie");
    Check(missed == 0, "gs-draw-weave the last four constants are found");
}

// Indices of every count a piece may have: what is written, what is left alone, and what may be written behind them.
void GSWeaveIndicesTests()
{
    std::mt19937 rng(20261231);
    u32 wrong = 0, past = 0;
    for (u32 test = 0; test < 40000; test++)
    {
        const u32 count = test < 4000 ? 1 + test % 80 : 1 + rng() % 400, at = rng() % 8, from = rng() % 8, base = test % 3 ? rng() % 16384 : 0u - rng() % 16384;
        std::vector<u16> in(count + 16), added(count + 32, 0xabcd), copied(count + 32, 0xabcd);
        for (u16& i : in)
            i = static_cast<u16>(rng());
        // Exactly as long as it says, for the reads: a page that may not be touched would tell, here the copy tells.
        GSDrawWeave::AddToIndices(added.data() + at, in.data() + from, count, base);
        GSDrawWeave::CopyIndices(copied.data() + at, in.data() + from, count);
        for (u32 i = 0; i < count; i++)
        {
            wrong += added[at + i] != static_cast<u16>(in[from + i] + base);
            wrong += copied[at + i] != in[from + i];
        }
        for (u32 i = 0; i < added.size(); i++)
        {
            past += (i < at || i >= at + count) && added[i] != 0xabcd;
            past += (i < at || i >= at + ((count + 7) & ~7u)) && copied[i] != 0xabcd;
        }
    }
    std::printf("GS_DRAW_WEAVE indices wrong=%u past=%u\n", wrong, past);
    Check(wrong == 0, "gs-draw-weave the indices of a piece are taken over and moved");
    Check(past == 0, "gs-draw-weave nothing is written further behind them than is said");
}

// One changed bit of any register makes the registers of two draws different, wherever it is. The bits of the transfers,
// those that TEX1 does not have, K and L without levels and what is made from the registers do not.
void GSWeaveSameRegistersTests()
{
    std::mt19937_64 rng(20261231);
    u32 wrong = 0, same = 0, other = 0;
    const auto one = std::make_unique<GSDrawingEnvironment>(), two = std::make_unique<GSDrawingEnvironment>();
    for (u32 round = 0; round < 16; round++)
    {
        for (size_t i = 0; i < sizeof(*one) / 8; i++)
            reinterpret_cast<u64*>(one.get())[i] = rng();
        for (u32 i = 0; i < 2; i++)
            one->CTXT[i].TEX1.MXL = (round >> i) & 1;
        for (size_t bit = 0; bit < sizeof(*one) * 8; bit++)
        {
            std::memcpy(static_cast<void*>(two.get()), one.get(), sizeof(*one));
            reinterpret_cast<u8*>(two.get())[bit / 8] ^= 1 << (bit % 8);
            const size_t reg = bit / 64;
            bool expected = reg >= offsetof(GSDrawingEnvironment, BITBLTBUF) / 8;
            for (u32 i = 0; i < 2; i++)
            {
                const size_t first = offsetof(GSDrawingEnvironment, CTXT) / 8 + i * sizeof(GSDrawingContext) / 8;
                if (reg < first || reg >= first + offsetof(GSDrawingContext, scissor) / 8)
                    continue;
                const u32 at = bit % 64;
                expected = false;
                if (reg == first + offsetof(GSDrawingContext, TEX1) / 8)
                {
                    const bool level = at == 19 || at == 20 || (at >= 32 && at < 44);
                    const bool none = at == 1 || (at >= 10 && at < 19) || (at >= 21 && at < 32) || at >= 44;
                    expected = one->CTXT[i].TEX1.MXL == 0 && (level || none);
                    if (one->CTXT[i].TEX1.MXL != 0 && none)
                        continue; // either answer is right
                }
            }
            (expected ? same : other)++;
            wrong += GSDrawWeave::SameRegisters(*one, *two) != expected;
            wrong += GSDrawWeave::SameRegisters(*two, *one) != expected;
        }
        wrong += !GSDrawWeave::SameRegisters(*one, *one);
    }
    std::printf("GS_DRAW_WEAVE registers same=%u other=%u wrong=%u\n", same, other, wrong);
    Check(wrong == 0 && same > 1000 && other > 1000, "gs-draw-weave every register of a draw has a say in whether it repeats");
}
} // namespace

static void GSDrawWeaveTests()
{
    GSWeaveSameRegistersTests();
    GSWeaveOrderTests();
    GSWeaveIndicesTests();
    GSRecentConstantsTests();
    const auto saved = GSConfig;
    auto state = std::make_unique<GSDrawWeaveOracle>();
    for (u32 kind = 0; kind < WEAVE_KINDS; kind++)
    {
        u32 wrong = 0, wrong_layers = 0, registers = 0, faults = 0;
        u64 plain_draws = 0, weave_draws = 0, groups = 0, grouped = 0, spilled = 0, alone = 0;
        const u32 scripts = kind == WEAVE_LONG ? 12 : 160;
        for (u32 seed = 1; seed <= scripts; seed++)
        {
            const u32 rounds = kind == WEAVE_LONG ? 1300 : kind == WEAVE_SHORT ? 10 * WEAVE_SHORT_RUN : 4 + seed % 40;
            const auto script = MakeWeaveScript(static_cast<GSWeaveKind>(kind), seed, rounds);
            const u32 split = seed % 3 == 0 ? 7 : ~0u >> 8;
            state->not_plain = kind == WEAVE_NOT_PLAIN ? 9 : 0;
            state->texture_alpha = kind == WEAVE_TEXTURE_ALPHA;
                state->fail = kind == WEAVE_FAILS || kind == WEAVE_PALETTE_LEFT ? 5 : 0;
            for (u32 layers = 0; layers < 2; layers++)
            {
                state->Start(layers, layers, false, seed); state->Play(script, split); state->End();
                const auto expected = state->color, expected_z = state->depth;
                const auto expected_registers = state->Now();
                plain_draws += state->draws;
                state->Start(layers, layers, true, seed); state->Play(script, split); state->End();
                const bool same = state->color == expected && state->depth == expected_z;
                (layers ? wrong_layers : wrong) += !same;
                registers += !(state->Now() == expected_registers);
                faults += state->faults;
                weave_draws += state->draws;
                groups += state->Weave().groups;
                grouped += state->Weave().grouped;
                spilled += state->Weave().spilled;
                state->bounded_parts += state->Weave().bounded;
                alone += state->Weave().alone;
                if (!same || state->faults)
                    std::printf("GS_DRAW_WEAVE kind=%u seed=%u layers=%u rounds=%u same=%u faults=%u\n", kind, seed, layers, rounds, same, state->faults);
            }
        }
        std::printf("GS_DRAW_WEAVE %-44s draws plain=%llu now=%llu groups=%llu pieces=%llu alone=%llu failed=%llu wrong=%u+%u registers=%u faults=%u of %u\n",
            s_weave_kinds[kind], (unsigned long long)plain_draws, (unsigned long long)weave_draws, (unsigned long long)groups,
            (unsigned long long)grouped, (unsigned long long)alone, (unsigned long long)spilled, wrong, wrong_layers, registers, faults, scripts);
        char name[200];
        std::snprintf(name, sizeof(name), "gs-draw-weave picture is that of the draws in their own order: %s", s_weave_kinds[kind]);
        Check(wrong + wrong_layers == 0, name);
        std::snprintf(name, sizeof(name), "gs-draw-weave registers and palettes afterwards are the same: %s", s_weave_kinds[kind]);
        Check(registers == 0, name);
        std::snprintf(name, sizeof(name), "gs-draw-weave every step is a part's own range, and all of it is drawn: %s", s_weave_kinds[kind]);
        Check(faults == 0, name);
        if (kind == WEAVE_FIVE || kind == WEAVE_ONE || kind == WEAVE_PALETTE_IN_FRAME)
        {
            std::snprintf(name, sizeof(name), "gs-draw-weave no groups: %s", s_weave_kinds[kind]);
            Check(groups == 0, name);
        }
        else
        {
            std::snprintf(name, sizeof(name), "gs-draw-weave groups are made: %s", s_weave_kinds[kind]);
            Check(groups >= scripts / 4 && grouped > groups * 2, name);
        }
        if (kind == WEAVE_SHORT)
        {
            // Two rounds of a run tell what repeats, and the last one does not look back at the registers of the others.
            // Before the first group it takes one round more, and then a run this short would have none: 6 rounds of
            // each layer would be grouped and not 22, less those of runs whose pieces are not alike.
            const u64 layers_seen = plain_draws / (10 * WEAVE_SHORT_RUN);
            Check(grouped > layers_seen * 14, "gs-draw-weave after the first group no round of a short run is lost");
        }
        if (kind == WEAVE_FAILS)
            Check(spilled > 0 && alone > 0, "gs-draw-weave a group that fails is drawn piece by piece");
    }
    std::printf("GS_DRAW_WEAVE bounds of groups checked=%llu from the pieces=%llu wrong=%llu\n", (unsigned long long)state->bounds,
        (unsigned long long)state->bounded_parts, (unsigned long long)state->bounds_wrong);
    Check(state->bounds > 1000 && state->bounded_parts > 1000, "gs-draw-weave groups get their bounds from the pieces");
    Check(state->bounds_wrong == 0, "gs-draw-weave the bounds of a group are those of its vertices");
    GSConfig = saved;
}
#endif
