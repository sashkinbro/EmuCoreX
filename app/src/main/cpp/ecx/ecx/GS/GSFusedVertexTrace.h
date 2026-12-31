// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include "GS/GSRegs.h"
#include "GS/GSVector.h"
#include "GS/Renderers/Common/GSVertex.h"
#include <algorithm>
#include <cfloat>

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern thread_local bool g_gsFusedTraceEnabled;
extern thread_local bool g_gsFusedTraceObserve;
extern thread_local u32 g_gsFusedTraceMutation;
extern thread_local u64 g_gsFusedTraceStats[4];
#endif

// Adapted from the ARM64 GSVertexKick fused-FMM family. Integer bounds and
// masked IEEE quotients retain the legacy FMM's operations; no Q approximation.
namespace GSFusedVertexTrace
{
    struct Accumulator
    {
        GSVector4i pmin, pmax, tmin, tmax, tnan, cmin, cmax;

        __forceinline_odr void Reset(bool tme, bool fst)
        {
            pmin = cmin = GSVector4i::xffffffff();
            pmax = cmax = tnan = GSVector4i::zero();
            tmin = tme && !fst ? GSVector4i::cast(GSVector4(FLT_MAX)) : GSVector4i::xffffffff();
            tmax = tme && !fst ? GSVector4i::cast(GSVector4(-FLT_MAX)) : GSVector4i::zero();
        }

        __forceinline_odr void Color(const GSVector4i& m0)
        {
            cmin = cmin.min_u8(m0);
            cmax = cmax.max_u8(m0);
        }

        __forceinline_odr void Vertex(const GSVertex& vertex, bool tme, bool fst, bool color)
        {
            const GSVector4i m0(vertex.m[0]), m1(vertex.m[1]);
            const GSVector4i p = m1.upl16().blend32<0xc>(m1.ywyw());
            pmin = pmin.min_u32(p); pmax = pmax.max_u32(p);
            if (tme)
            {
                if (fst)
                {
                    tmin = tmin.min_u16(m1); tmax = tmax.max_u16(m1);
                }
                else
                {
                    const GSVector4 raw = GSVector4::cast(m0);
                    // Duplicate only S/T for division, like one legacy pair
                    // containing this vertex twice. Never divide RGBA padding.
                    const GSVector4 stq = (raw.xyxy() / raw.wwww()).xyww(raw);
                    const GSVector4i nan = GSVector4i::cast(stq != stq);
                    const GSVector4 keep = GSVector4::cast(~nan);
                    const GSVector4 lo = GSVector4::cast(tmin), hi = GSVector4::cast(tmax);
                    tmin = GSVector4i::cast(lo.blend32(lo.min(stq), keep));
                    tmax = GSVector4i::cast(hi.blend32(hi.max(stq), keep));
                    tnan |= nan;
                }
            }
            if (color) Color(m0);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if (g_gsFusedTraceObserve) ++g_gsFusedTraceStats[3];
#endif
        }

#if defined(ARCH_ARM64)
        /// The same as Vertex() for each of them, two at a time and with one division for the two.
        template <bool tme, bool fst, bool color>
        __forceinline_odr void Pairs(const GSVertex* RESTRICT at, const GSVertex* const end)
        {
            const uint32x4_t ones = vdupq_n_u32(0xffffffffu), none = vdupq_n_u32(0);
            // X and Y (U and V too) in 16 bits, Z and the fog in 32.
            uint16x8_t lo16 = vreinterpretq_u16_u32(ones), hi16 = vreinterpretq_u16_u32(none);
            uint32x4_t lo32 = ones, hi32 = none;
            uint8x16_t lo8 = vreinterpretq_u8_u32(ones), hi8 = vreinterpretq_u8_u32(none);
            float32x4_t stLow = vdupq_n_f32(FLT_MAX), stHigh = vdupq_n_f32(-FLT_MAX), qLow = stLow, qHigh = stHigh;
            uint32x4_t stIs = ones, qIs = ones; // a number, not a NaN
            // The last of an odd count goes twice: that changes no bound.
            for (; at < end; at += 2)
            {
                const GSVertex& other = at[at + 1 < end];
                const uint32x4_t a0 = vreinterpretq_u32_s32(GSVector4i(at->m[0])), a1 = vreinterpretq_u32_s32(GSVector4i(at->m[1]));
                const uint32x4_t b0 = vreinterpretq_u32_s32(GSVector4i(other.m[0])), b1 = vreinterpretq_u32_s32(GSVector4i(other.m[1]));
                lo16 = vminq_u16(lo16, vminq_u16(vreinterpretq_u16_u32(a1), vreinterpretq_u16_u32(b1)));
                hi16 = vmaxq_u16(hi16, vmaxq_u16(vreinterpretq_u16_u32(a1), vreinterpretq_u16_u32(b1)));
                lo32 = vminq_u32(lo32, vminq_u32(a1, b1));
                hi32 = vmaxq_u32(hi32, vmaxq_u32(a1, b1));
                if constexpr (color)
                {
                    lo8 = vminq_u8(lo8, vminq_u8(vreinterpretq_u8_u32(a0), vreinterpretq_u8_u32(b0)));
                    hi8 = vmaxq_u8(hi8, vmaxq_u8(vreinterpretq_u8_u32(a0), vreinterpretq_u8_u32(b0)));
                }
                if constexpr (tme && !fst)
                {
                    const float32x4_t st = vreinterpretq_f32_u64(vzip1q_u64(vreinterpretq_u64_u32(a0), vreinterpretq_u64_u32(b0)));
                    const uint32x4_t cq = vzip2q_u32(a0, b0);
                    const float32x4_t q = vreinterpretq_f32_u32(vzip2q_u32(cq, cq));
                    // A NaN that a division makes is a quiet one, and these two pass over those. A Q can hold any.
                    const float32x4_t part = vdivq_f32(st, q);
                    stLow = vminnmq_f32(stLow, part);
                    stHigh = vmaxnmq_f32(stHigh, part);
                    stIs = vandq_u32(stIs, vceqq_f32(part, part));
                    const uint32x4_t number = vceqq_f32(q, q);
                    qLow = vbslq_f32(number, vminq_f32(qLow, q), qLow);
                    qHigh = vbslq_f32(number, vmaxq_f32(qHigh, q), qHigh);
                    qIs = vandq_u32(qIs, number);
                }
            }
            Accumulator sum;
            sum.pmin = GSVector4i(vreinterpretq_s32_u32(vcombine_u32(vget_low_u32(vmovl_u16(vget_low_u16(lo16))), vget_low_u32(vuzp2q_u32(lo32, lo32)))));
            sum.pmax = GSVector4i(vreinterpretq_s32_u32(vcombine_u32(vget_low_u32(vmovl_u16(vget_low_u16(hi16))), vget_low_u32(vuzp2q_u32(hi32, hi32)))));
            sum.cmin = GSVector4i(vreinterpretq_s32_u8(lo8));
            sum.cmax = GSVector4i(vreinterpretq_s32_u8(hi8));
            if constexpr (tme && fst)
            {
                sum.tmin = GSVector4i(vreinterpretq_s32_u16(lo16));
                sum.tmax = GSVector4i(vreinterpretq_s32_u16(hi16));
            }
            else if constexpr (tme)
            {
                sum.tmin = GSVector4i(vreinterpretq_s32_f32(vcombine_f32(vmin_f32(vget_low_f32(stLow), vget_high_f32(stLow)),
                    vmin_f32(vget_low_f32(qLow), vget_high_f32(qLow)))));
                sum.tmax = GSVector4i(vreinterpretq_s32_f32(vcombine_f32(vmax_f32(vget_low_f32(stHigh), vget_high_f32(stHigh)),
                    vmax_f32(vget_low_f32(qHigh), vget_high_f32(qHigh)))));
                sum.tnan = GSVector4i(vreinterpretq_s32_u32(vmvnq_u32(vcombine_u32(vand_u32(vget_low_u32(stIs), vget_high_u32(stIs)),
                    vand_u32(vget_low_u32(qIs), vget_high_u32(qIs))))));
            }
            Join(sum, tme, fst);
        }
#endif

        /// Vertex() for each of them.
        __forceinline_odr void Vertices(const GSVertex* at, const GSVertex* const end, bool tme, bool fst, bool color)
        {
            if (at >= end)
                return;
#if defined(ARCH_ARM64)
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if (g_gsFusedTraceObserve) g_gsFusedTraceStats[3] += static_cast<u64>(end - at);
#endif
            if (tme && !fst)
                color ? Pairs<true, false, true>(at, end) : Pairs<true, false, false>(at, end);
            else if (tme)
                color ? Pairs<true, true, true>(at, end) : Pairs<true, true, false>(at, end);
            else
                color ? Pairs<false, false, true>(at, end) : Pairs<false, false, false>(at, end);
#else
            for (; at < end; ++at)
                Vertex(*at, tme, fst, color);
#endif
        }

        /// The bounds of the vertices of both, for the same kind of texture coordinates.
        __forceinline_odr void Join(const Accumulator& other, bool tme, bool fst)
        {
            pmin = pmin.min_u32(other.pmin); pmax = pmax.max_u32(other.pmax);
            cmin = cmin.min_u8(other.cmin); cmax = cmax.max_u8(other.cmax);
            if (!tme)
                return;
            if (fst)
            {
                tmin = tmin.min_u16(other.tmin); tmax = tmax.max_u16(other.tmax);
                return;
            }
            // Neither has a NaN in it, Vertex() keeps them out.
            tmin = GSVector4i::cast(GSVector4::cast(tmin).min(GSVector4::cast(other.tmin)));
            tmax = GSVector4i::cast(GSVector4::cast(tmax).max(GSVector4::cast(other.tmax)));
            tnan |= other.tnan;
        }
    };

    __forceinline_odr u32 Key(const GIFRegPRIM& prim)
    {
        return prim.TME | (prim.FST << 1) | (prim.IIP << 2);
    }

    struct State
    {
        Accumulator acc;
        u32 watermark = 0, indices = 0, vertexEnd = 0, key = 0;
        bool valid = false;

        __forceinline_odr void Invalidate() { valid = false; }
        /// True when these are the bounds of a draw of so many vertices and indices.
        __forceinline_odr bool Covers(u32 vertexCount, u32 indexCount, u32 drawKey) const
        {
            return valid && indices == indexCount && vertexEnd <= vertexCount && watermark <= vertexEnd && key == drawKey;
        }
        __forceinline_odr void Rewind(u32 first) { watermark = std::min(watermark, first); }

        __forceinline_odr void Triangle(const GSVertex* vertices, u32 first, u32 indexEnd, u32 drawKey)
        {
            const bool tme = (drawKey & 1) != 0, fst = (drawKey & 2) != 0;
            if (indexEnd == 3)
            {
                acc.Reset(tme, fst); watermark = first; vertexEnd = 0;
                key = drawKey; indices = 0; valid = true;
            }
            if (!valid || indices + 3 != indexEnd || key != drawKey)
            {
                valid = false;
                return;
            }
            const u32 last = first + 2;
            for (u32 at = std::max(first, watermark); at <= last; ++at)
                acc.Vertex(vertices[at], tme, fst, (drawKey & 4) != 0);
            // Flat color belongs to every provoking index, including an index
            // whose position/texture has already been included by a prior prim.
            if (!(drawKey & 4)) acc.Color(GSVector4i(vertices[last].m[0]));
            watermark = last + 1; vertexEnd = std::max(vertexEnd, watermark); indices = indexEnd;
        }

        /// The same as Triangle() after each triangle of a run, once at its end. The indices of the run are
        /// [firstIndex, indexEnd), `before` and `next` are the vertices that belonged to triangles before it and after it.
        /// A triangle that is taken leaves no gap, and nothing moves a vertex of it: the run is the vertices up to `next`.
        __forceinline_odr void Triangles(const GSVertex* vertices, const u16* index, u32 firstIndex, u32 indexEnd,
            u32 before, u32 next, u32 drawKey)
        {
            if (firstIndex == indexEnd)
                return;
            const bool tme = (drawKey & 1) != 0, fst = (drawKey & 2) != 0;
            const u32 first = index[firstIndex];
            if (firstIndex == 0)
            {
                acc.Reset(tme, fst); watermark = first; vertexEnd = 0;
                key = drawKey; indices = 0; valid = true;
            }
            if (!valid || indices != firstIndex || key != drawKey)
            {
                valid = false;
                return;
            }
            acc.Vertices(vertices + std::max(first, std::min(watermark, before)), vertices + next, tme, fst, (drawKey & 4) != 0);
            if (!(drawKey & 4))
            {
                for (u32 i = firstIndex + 2; i < indexEnd; i += 3)
                    acc.Color(GSVector4i(vertices[index[i]].m[0]));
            }
            watermark = next; vertexEnd = std::max(vertexEnd, next); indices = indexEnd;
        }
    };

    template<class Trace>
    __forceinline_odr void Finish(const Accumulator& a, bool tme, bool fst, bool color,
        const GIFRegXYOFFSET& offset, u32 tw, u32 th, Trace& trace)
    {
        const GSVector4 o(offset), scale(1.0f / 16, 1.0f / 16, 2.0f, 1.0f);
        trace.m_min.p = (GSVector4(a.pmin) - o) * scale;
        trace.m_max.p = (GSVector4(a.pmax) - o) * scale;
        trace.m_min.p = trace.m_min.p.template insert32<0, 2>(GSVector4::load(static_cast<float>(static_cast<u32>(a.pmin.template extract32<2>()))));
        trace.m_max.p = trace.m_max.p.template insert32<0, 2>(GSVector4::load(static_cast<float>(static_cast<u32>(a.pmax.template extract32<2>()))));
        if (tme)
        {
            if (fst)
            {
                const GSVector4i lo(a.tmin.U16[4], a.tmin.U16[5], a.tmin.U16[4], a.tmin.U16[5]);
                const GSVector4i hi(a.tmax.U16[4], a.tmax.U16[5], a.tmax.U16[4], a.tmax.U16[5]);
                const GSVector4 s = GSVector4(1.0f / 16, 1.0f).xxyy();
                trace.m_min.t = GSVector4(lo) * s; trace.m_max.t = GSVector4(hi) * s;
                // The legacy FST kernel deliberately leaves nan untouched.
            }
            else
            {
                const GSVector4 s(1 << tw, 1 << th, 1, 1);
                trace.m_min.t = GSVector4::cast(a.tmin) * s; trace.m_max.t = GSVector4::cast(a.tmax) * s;
                trace.nan.value = GSVector4::cast(a.tnan).mask() & ~4u;
            }
        }
        else
        {
            trace.m_min.t = trace.m_max.t = GSVector4::zero(); trace.nan.value = 0;
        }
        trace.m_min.c = color ? a.cmin.zzzz().u8to32() : GSVector4i::zero();
        trace.m_max.c = color ? a.cmax.zzzz().u8to32() : GSVector4i::zero();
    }
}
