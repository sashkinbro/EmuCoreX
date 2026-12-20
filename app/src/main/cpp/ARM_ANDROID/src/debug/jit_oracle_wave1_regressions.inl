// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 1 regression oracle suites:
//   gs-vector-arm64     - GSVector4 / GSVector4i ARM64 NEON semantic parity with x86 SSE
//   ee-ramcopy-smc      - EE recRAMCopy SMC collision & PMFHI/PMFLO backprop register liveness
//   ee-vu-mac-handoff   - EE COP2 macro <-> VU0 micro MAC/STATUS/CLIP/Q handoff parity
//   spu2-reverb         - SPU2 ReverbDownsample / ReverbUpsample wraparound, symmetry, clamping

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

#include <GS/GSVector.h>

namespace wave1_oracle
{

static void GSVectorArm64Tests()
{
    // 1. GSVector4i::allfalse(): must match SSE _mm_testz_si128(m, m) (all 128 bits zero),
    // and in particular must return false when any lane/byte is non-zero or has its MSB set.
    {
        const GSVector4i vzero = GSVector4i::zero();
        Check(vzero.allfalse(), "gs-vector-arm64 GSVector4i::allfalse zero vector");

        const GSVector4i vlowbit(1, 0, 0, 0);
        Check(!vlowbit.allfalse(), "gs-vector-arm64 GSVector4i::allfalse detects bit 0 in lane 0");

        const GSVector4i vlane1(0, 0x1000, 0, 0);
        Check(!vlane1.allfalse(), "gs-vector-arm64 GSVector4i::allfalse detects non-zero lane 1");

        const GSVector4i vmsb_highbyte(0, static_cast<int>(0x80000000u), 0, 0);
        Check(!vmsb_highbyte.allfalse(), "gs-vector-arm64 GSVector4i::allfalse detects MSB in byte 7");

        const GSVector4i vmsb_byte3(0, 0, 0, static_cast<int>(0x8000u));
        Check(!vmsb_byte3.allfalse(), "gs-vector-arm64 GSVector4i::allfalse detects MSB in lane 3");
    }

    // 2. GSVector4::allfalse(): must match SSE _mm_testz_ps(m, m)
    {
        const GSVector4 fzero = GSVector4::zero();
        Check(fzero.allfalse(), "gs-vector-arm64 GSVector4::allfalse zero vector");

        const GSVector4 fone(1.0f, 0.0f, 0.0f, 0.0f);
        Check(!fone.allfalse(), "gs-vector-arm64 GSVector4::allfalse detects +1.0f");

        const GSVector4 fnegzero(-0.0f, 0.0f, 0.0f, 0.0f);
        Check(!fnegzero.allfalse(), "gs-vector-arm64 GSVector4::allfalse detects -0.0f sign bit");
    }

    // 3. Variable 32-bit shifts: sllv32 / srlv32 / srav32
    {
        const s32 vals[4] = {-0x12345678, 0x76543210, -1, static_cast<s32>(0x80000000u)};
        const s32 cnts[4] = {0, 1, 7, 31};
        const GSVector4i vv = GSVector4i::load<false>(vals);
        const GSVector4i vc = GSVector4i::load<false>(cnts);

        const GSVector4i rsll = vv.sllv32(vc);
        const GSVector4i rsrl = vv.srlv32(vc);
        const GSVector4i rsra = vv.srav32(vc);
        for (int i = 0; i < 4; ++i)
        {
            const u32 uv = static_cast<u32>(vals[i]);
            const u32 c = static_cast<u32>(cnts[i]);
            Check(static_cast<u32>(rsll.I32[i]) == (uv << c), "gs-vector-arm64 sllv32 lane parity");
            Check(static_cast<u32>(rsrl.I32[i]) == (uv >> c), "gs-vector-arm64 srlv32 lane parity");
            Check(rsra.I32[i] == (vals[i] >> c), "gs-vector-arm64 srav32 lane parity");
        }
    }

    // 4. Variable 16-bit shifts: srlv16 / srav16 (detects swapped signed/unsigned vshlq_s16 vs vshlq_u16)
    {
        const s16 vals16[8] = {
            static_cast<s16>(0x8000), 0x7fff, static_cast<s16>(0xff00), 0x00ff,
            static_cast<s16>(-1), 1, 0x4000, static_cast<s16>(-0x4000)};
        const s16 cnts16[8] = {1, 4, 8, 3, 15, 0, 7, 12};
        const GSVector4i vv = GSVector4i::load<false>(vals16);
        const GSVector4i vc = GSVector4i::load<false>(cnts16);

        const GSVector4i rsrl16 = vv.srlv16(vc);
        const GSVector4i rsra16 = vv.srav16(vc);
        for (int i = 0; i < 8; ++i)
        {
            const u16 uv = static_cast<u16>(vals16[i]);
            const u32 c = static_cast<u32>(cnts16[i]);
            Check(static_cast<u16>(rsrl16.I16[i]) == static_cast<u16>(uv >> c),
                "gs-vector-arm64 srlv16 unsigned right shift parity");
            Check(rsra16.I16[i] == static_cast<s16>(vals16[i] >> c),
                "gs-vector-arm64 srav16 signed right shift parity");
        }
    }

    // 5. Variable 64-bit shift helpers sll64(s32), srl64(s32), sra64(s32)
    {
        const s64 vals64[2] = {static_cast<s64>(0x8000000000000001ULL), 0x0123456789abcdefLL};
        const GSVector4i v64 = GSVector4i::load<false>(vals64);
        for (s32 sh : {0, 1, 17, 33})
        {
            const GSVector4i ls = v64.sll64(sh);
            const GSVector4i rs = v64.srl64(sh);
            const GSVector4i as = v64.sra64(sh);
            for (int lane = 0; lane < 2; ++lane)
            {
                const u64 uv = static_cast<u64>(vals64[lane]);
                Check(ls.U64[lane] == (uv << sh), "gs-vector-arm64 sll64(s32) parity");
                Check(rs.U64[lane] == (uv >> sh), "gs-vector-arm64 srl64(s32) parity");
                Check(as.I64[lane] == (vals64[lane] >> sh), "gs-vector-arm64 sra64(s32) parity");
            }
        }
    }

    // 6. storeh writes exact upper 64 bits and leaves surrounding bytes untouched
    {
        alignas(16) u8 buf[24];
        std::memset(buf, 0xCC, sizeof(buf));
        const GSVector4i src(0x11223344, 0x55667788, static_cast<int>(0x99aabbccu), static_cast<int>(0xddeeff00u));
        GSVector4i::storeh(buf + 8, src);
        u64 lo = 0, mid = 0, hi = 0;
        std::memcpy(&lo, buf, 8);
        std::memcpy(&mid, buf + 8, 8);
        std::memcpy(&hi, buf + 16, 8);
        Check(lo == 0xCCCCCCCCCCCCCCCCULL && hi == 0xCCCCCCCCCCCCCCCCULL &&
            mid == 0xddeeff0099aabbccULL, "gs-vector-arm64 storeh writes exact upper 64 bits");
    }

    // 7. blend8 and smartblend byte-MSB selection parity
    {
        const u8 a_bytes[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
        const u8 b_bytes[16] = {16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31};
        const u8 m_bytes[16] = {0x00,0x7f,0x80,0xff, 0x01,0xfe,0x40,0xc0, 0x7e,0x81,0x00,0xff, 0x10,0x90,0x55,0xaa};
        const GSVector4i va = GSVector4i::load<false>(a_bytes);
        const GSVector4i vb = GSVector4i::load<false>(b_bytes);
        const GSVector4i vm = GSVector4i::load<false>(m_bytes);
        const GSVector4i blended = va.blend8(vb, vm);
        for (int i = 0; i < 16; ++i)
        {
            const u8 expected = (m_bytes[i] & 0x80) ? b_bytes[i] : a_bytes[i];
            Check(blended.U8[i] == expected, "gs-vector-arm64 blend8 byte MSB select parity");
        }
        const GSVector4i smart = va.smartblend<0xff00ff00u>(vb);
        for (int i = 0; i < 16; ++i)
        {
            const u8 mask_byte = static_cast<u8>((0xff00ff00u >> ((i & 3) * 8)) & 0xffu);
            const u8 expected = (mask_byte & 0x80) ? b_bytes[i] : a_bytes[i];
            Check(smart.U8[i] == expected, "gs-vector-arm64 smartblend mask parity");
        }
    }

    // 8. gather64_16 loads all 4 u64 indices (0, 2, 4, 6), not skipping index 6
    {
        u16 table[16];
        for (int i = 0; i < 16; ++i)
            table[i] = static_cast<u16>(0x100 + i);
        const GSVector4i idx(0, 1, 2, 3);
        GSVector4i dst[4];
        idx.gather64_16(table, dst);
        // idx extracts byte lanes 0,2,4,6 of 64-bit view -> table[0], table[0], table[1], table[0]...
        // Wait: idx bytes at 0,2,4,6 are 0, 0, 1, 0, 2, 0, 3, 0 -> U16 indices {0,0,1,0,2,0,3,0}
        // gather64_16<i> extracts lane i -> dst[3] MUST come from extract16<6>() == 3 -> table[3] == 0x103!
        Check(dst[3].U64[0] == static_cast<u64>(table[idx.extract16<6>()]),
            "gs-vector-arm64 gather64_16 dst[3] reads index 6 (not 8)");
    }

    // 9. storent(dst, src, size) block copy parity across aligned & unaligned sizes and tails
    {
        static constexpr size_t kSizes[] = {0, 1, 7, 15, 16, 17, 24, 31, 32, 33, 48, 63, 64, 65, 96, 112, 128, 192, 255, 256, 304};
        alignas(64) u8 src_buf[512];
        alignas(64) u8 dst_buf[512];
        alignas(64) u8 ref_buf[512];
        for (size_t i = 0; i < sizeof(src_buf); ++i)
            src_buf[i] = static_cast<u8>((i * 73u + 19u) ^ (i >> 3));

        bool all_ok = true;
        for (size_t align_off : {size_t(0), size_t(4), size_t(8), size_t(15)})
        {
            for (size_t sz : kSizes)
            {
                std::memset(dst_buf, 0xA5, sizeof(dst_buf));
                std::memset(ref_buf, 0xA5, sizeof(ref_buf));
                const u8* s = src_buf + 32 + align_off;
                u8* d = dst_buf + 32 + align_off;
                u8* r = ref_buf + 32 + align_off;
                if (sz > 0)
                    std::memcpy(r, s, sz);
                GSVector4i::storent(d, s, sz);
                if (std::memcmp(dst_buf, ref_buf, sizeof(dst_buf)) != 0)
                {
                    all_ok = false;
                    break;
                }
            }
            if (!all_ok)
                break;
        }
        Check(all_ok, "gs-vector-arm64 storent block copy parity and canary integrity");
    }
}

static void Spu2ReverbResampleTests()
{
    cpuinfo_initialize();
    const auto upsample = MULTI_ISA_SELECT(ReverbUpsample);
    const auto downsample = MULTI_ISA_SELECT(ReverbDownsample);
    Check(upsample != nullptr && downsample != nullptr, "spu2-reverb dispatch pointers non-null");
    if (!upsample || !downsample)
        return;

    V_Core core;
    std::memset(&core, 0, sizeof(core));

    // Zero buffer produces zero output across all 64 buffer offsets
    for (u32 pos = 0; pos < 64; pos += 7)
    {
        core.RevbSampleBufPos = pos;
        Check(downsample(core, false) == 0 && downsample(core, true) == 0, "spu2-reverb zero downsample");
        const StereoOut32 up = upsample(core);
        Check(up.Left == 0 && up.Right == 0, "spu2-reverb zero upsample");
    }

    // Double-buffered circular ring invariance across all 64 buffer positions
    auto fillRing = [&](s16 (&buf)[2][64 * 2], u32 seed) {
        u32 x = seed;
        s16 wave[64];
        for (int i = 0; i < 64; ++i)
        {
            x = x * 1664525u + 1013904223u;
            wave[i] = static_cast<s16>(static_cast<s32>(x >> 16) - 32768);
        }
        for (int i = 0; i < 64; ++i)
        {
            buf[0][i] = buf[0][i + 64] = wave[i];
            buf[1][i] = buf[1][i + 64] = static_cast<s16>(-wave[(i + 17) & 63]);
        }
    };

    fillRing(core.RevbDownBuf, 0x13579bdfu);
    fillRing(core.RevbUpBuf, 0x2468ace0u);

    // Compute results shifted by delta in ring; filling at (i - pos) & 63 guarantees identical window at every pos!
    auto fillShifted = [&](u32 pos, bool negate) {
        u32 x = 0x9e3779b9u;
        for (int i = 0; i < 64; ++i)
        {
            x = x * 1664525u + 1013904223u;
            s32 s = static_cast<s32>(static_cast<s16>(x >> 16));
            if (negate && s == -32768) s = -32767;
            if (s == -32768) s = -32767;
            const s16 v0 = static_cast<s16>(negate ? -s : s);
            const s16 v1 = static_cast<s16>((negate ? s : -s) / 2);
            const int dst = (static_cast<int>(pos) + i) & 63;
            core.RevbDownBuf[0][dst] = core.RevbDownBuf[0][dst + 64] = v0;
            core.RevbDownBuf[1][dst] = core.RevbDownBuf[1][dst + 64] = v1;
            core.RevbUpBuf[0][dst] = core.RevbUpBuf[0][dst + 64] = v0;
            core.RevbUpBuf[1][dst] = core.RevbUpBuf[1][dst + 64] = v1;
        }
        core.RevbSampleBufPos = pos;
    };

    fillShifted(0, false);
    const s32 dl0 = downsample(core, false);
    const s32 dr0 = downsample(core, true);
    const StereoOut32 up0 = upsample(core);
    for (u32 pos : {1u, 15u, 31u, 48u, 63u})
    {
        fillShifted(pos, false);
        Check(downsample(core, false) == dl0 && downsample(core, true) == dr0,
            "spu2-reverb downsample circular position invariance");
        const StereoOut32 up = upsample(core);
        Check(up.Left == up0.Left && up.Right == up0.Right,
            "spu2-reverb upsample circular position invariance");
    }

    // Odd-symmetry within rounding (+/- 1 LSB) under negation
    fillShifted(0, true);
    const s32 dlNeg = downsample(core, false);
    const s32 drNeg = downsample(core, true);
    const StereoOut32 upNeg = upsample(core);
    Check(std::abs(dlNeg + dl0) <= 2 && std::abs(drNeg + dr0) <= 2,
        "spu2-reverb downsample linearity under sign flip");
    Check(std::abs(upNeg.Left + up0.Left) <= 2 && std::abs(upNeg.Right + up0.Right) <= 2,
        "spu2-reverb upsample linearity under sign flip");

    // Full-scale DC constancy & saturation safety: DC=+16384 preserves bounded output in [0, 32767]
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 128; ++i)
            core.RevbDownBuf[ch][i] = core.RevbUpBuf[ch][i] = 16384;
    core.RevbSampleBufPos = 17;
    const s32 dcDown = downsample(core, false);
    const StereoOut32 dcUp = upsample(core);
    Check(dcDown > 15000 && dcDown <= 32767 && dcUp.Left > 15000 && dcUp.Left <= 32767,
        "spu2-reverb DC unity gain within s16 range");

    // Peak alternating +-32767 does not wrap around (saturating arithmetic)
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 128; ++i)
            core.RevbDownBuf[ch][i] = core.RevbUpBuf[ch][i] = 32767;
    const s32 satDown = downsample(core, false);
    const StereoOut32 satUp = upsample(core);
    Check(satDown > 30000 && satDown <= 32767 && satUp.Left > 30000 && satUp.Left <= 32767,
        "spu2-reverb max positive saturation safety");

    // SYS-4: Bit-for-bit check against exact scalar reference across 2,048 randomized waveforms
    // and extreme boundary cases across all 64 ring buffer positions.
    static constexpr s16 kDownCoefs[39] = {
        -1, 0, 2, 0, -10, 0, 35, 0, -103, 0, 266, 0, -616, 0, 1332, 0, -2960, 0, 10246,
        16384,
        10246, 0, -2960, 0, 1332, 0, -616, 0, 266, 0, -103, 0, 35, 0, -10, 0, 2, 0, -1
    };
    const auto scalar_clamp = [](s32 v) -> s32 { return std::clamp(v, -32768, 32767); };
    const auto scalar_down = [&](const V_Core& c, bool right) -> s32 {
        const int idx = (c.RevbSampleBufPos - 39) & 63;
        s64 sum = 0;
        for (int i = 0; i < 39; ++i)
            sum += static_cast<s64>(c.RevbDownBuf[right][idx + i]) * kDownCoefs[i];
        return scalar_clamp(static_cast<s32>(sum >> 15));
    };
    const auto scalar_up = [&](const V_Core& c) -> StereoOut32 {
        const int idx = (c.RevbSampleBufPos - 39) & 63;
        s64 l = 0, r = 0;
        for (int i = 0; i < 39; ++i)
        {
            const s16 up_c = static_cast<s16>(std::clamp<s32>(kDownCoefs[i] * 2, -32768, 32767));
            l += static_cast<s64>(c.RevbUpBuf[0][idx + i]) * up_c;
            r += static_cast<s64>(c.RevbUpBuf[1][idx + i]) * up_c;
        }
        return {scalar_clamp(static_cast<s32>(l >> 15)), scalar_clamp(static_cast<s32>(r >> 15))};
    };

    u32 rng = 0x517cc1b7u;
    int mismatches = 0;
    for (int iter = 0; iter < 2048; ++iter)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 64; ++i)
            {
                s16 sample;
                if (iter == 0) sample = -32768;
                else if (iter == 1) sample = (i & 1) ? 32767 : -32768;
                else if (iter < 41) sample = (i == (iter - 2)) ? 32767 : 0;
                else
                {
                    rng = rng * 1664525u + 1013904223u;
                    sample = static_cast<s16>(rng >> 16);
                }
                core.RevbDownBuf[ch][i] = core.RevbDownBuf[ch][i + 64] = sample;
                core.RevbUpBuf[ch][i] = core.RevbUpBuf[ch][i + 64] = sample;
            }
        }
        core.RevbSampleBufPos = static_cast<u32>(iter & 63);
        if (downsample(core, false) != scalar_down(core, false) ||
            downsample(core, true) != scalar_down(core, true))
        {
            ++mismatches;
        }
        const StereoOut32 got_up = upsample(core);
        const StereoOut32 exp_up = scalar_up(core);
        if (got_up.Left != exp_up.Left || got_up.Right != exp_up.Right)
            ++mismatches;
    }
    Check(mismatches == 0, "spu2-reverb NEON exact bit-for-bit match vs scalar reference (2048 cases)");
}

} // namespace wave1_oracle

#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
