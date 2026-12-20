// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/GSVector.h"
#include "SPU2/defs.h"

#if defined(ARCH_ARM64)
#include <arm_neon.h>
#endif

MULTI_ISA_UNSHARED_START

static constexpr u32 NUM_TAPS = 39;
// 39 tap filter, the 0's could be optimized out
static constexpr std::array<s16, 48> filter_down_coefs alignas(32) = {
	-1,
	0,
	2,
	0,
	-10,
	0,
	35,
	0,
	-103,
	0,
	266,
	0,
	-616,
	0,
	1332,
	0,
	-2960,
	0,
	10246,
	16384,
	10246,
	0,
	-2960,
	0,
	1332,
	0,
	-616,
	0,
	266,
	0,
	-103,
	0,
	35,
	0,
	-10,
	0,
	2,
	0,
	-1,
};

static constexpr std::array<s16, 48> make_up_coefs()
{
	std::array<s16, 48> ret = {};

	for (u32 i = 0; i < NUM_TAPS; i++)
	{
		ret[i] = static_cast<s16>(std::clamp<s32>(filter_down_coefs[i] * 2, INT16_MIN, INT16_MAX));
	}

	return ret;
}

static constexpr std::array<s16, 48> filter_up_coefs alignas(32) = make_up_coefs();

s32 __forceinline ReverbDownsample_reference(V_Core& core, bool right)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;
	s32 out = 0;

	for (u32 i = 0; i < NUM_TAPS; i++)
	{
		out += core.RevbDownBuf[right][index + i] * filter_down_coefs[i];
	}

	out >>= 15;

	return clamp_mix(out);
}

#if _M_SSE >= 0x501
s32 __forceinline ReverbDownsample_avx(V_Core& core, bool right)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;

	auto c = GSVector8i::load<true>(&filter_down_coefs[0]);
	auto s = GSVector8i::load<false>(&core.RevbDownBuf[right][index]);
	auto acc = s.mul16hrs(c);

	c = GSVector8i::load<true>(&filter_down_coefs[16]);
	s = GSVector8i::load<false>(&core.RevbDownBuf[right][index + 16]);
	acc = acc.adds16(s.mul16hrs(c));

	c = GSVector8i::load<true>(&filter_down_coefs[32]);
	s = GSVector8i::load<false>(&core.RevbDownBuf[right][index + 32]);
	acc = acc.adds16(s.mul16hrs(c));

	acc = acc.adds16(acc.ba());

	acc = acc.hadds16(acc);
	acc = acc.hadds16(acc);
	acc = acc.hadds16(acc);

	return acc.I16[0];
}
#endif

s32 __forceinline ReverbDownsample_sse(V_Core& core, bool right)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;

	auto c = GSVector4i::load<true>(&filter_down_coefs[0]);
	auto s = GSVector4i::load<false>(&core.RevbDownBuf[right][index]);
	auto acc = s.mul16hrs(c);

	c = GSVector4i::load<true>(&filter_down_coefs[8]);
	s = GSVector4i::load<false>(&core.RevbDownBuf[right][index + 8]);
	acc = acc.adds16(s.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_down_coefs[16]);
	s = GSVector4i::load<false>(&core.RevbDownBuf[right][index + 16]);
	acc = acc.adds16(s.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_down_coefs[24]);
	s = GSVector4i::load<false>(&core.RevbDownBuf[right][index + 24]);
	acc = acc.adds16(s.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_down_coefs[32]);
	s = GSVector4i::load<false>(&core.RevbDownBuf[right][index + 32]);
	acc = acc.adds16(s.mul16hrs(c));

	acc = acc.hadds16(acc);
	acc = acc.hadds16(acc);
	acc = acc.hadds16(acc);

	return acc.I16[0];
}

#if defined(ARCH_ARM64)
static constexpr std::array<s16, 20> filter_even_coefs alignas(16) = {
	-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246,
	10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1,
};

s32 __forceinline ReverbDownsample_neon(V_Core& core, bool right)
{
	const int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;
	const s16* p = &core.RevbDownBuf[right][index];

	const int16x8_t c0 = vld1q_s16(&filter_even_coefs[0]);
	const int16x8_t c1 = vld1q_s16(&filter_even_coefs[8]);
	const int16x4_t c2 = vld1_s16(&filter_even_coefs[16]);

	const int16x8x2_t m0 = vld2q_s16(p + 0);
	const int16x8x2_t m1 = vld2q_s16(p + 16);
	const int16x4x2_t m2 = vld2_s16(p + 32);

	int32x4_t acc = vmull_s16(vget_low_s16(m0.val[0]), vget_low_s16(c0));
	acc = vmlal_high_s16(acc, m0.val[0], c0);
	acc = vmlal_s16(acc, vget_low_s16(m1.val[0]), vget_low_s16(c1));
	acc = vmlal_high_s16(acc, m1.val[0], c1);
	acc = vmlal_s16(acc, m2.val[0], c2);

	const s32 sum = vaddvq_s32(acc) + (static_cast<s32>(vgetq_lane_s16(m1.val[1], 1)) << 14);
	return clamp_mix(sum >> 15);
}
#endif

s32 ReverbDownsample(V_Core& core, bool right)
{
#if _M_SSE >= 0x501
	return ReverbDownsample_avx(core, right);
#elif defined(ARCH_ARM64)
	return ReverbDownsample_neon(core, right);
#else
	return ReverbDownsample_sse(core, right);
#endif
}

StereoOut32 __forceinline ReverbUpsample_reference(V_Core& core)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;
	s32 l = 0, r = 0;

	for (u32 i = 0; i < NUM_TAPS; i++)
	{
		l += core.RevbUpBuf[0][index + i] * filter_up_coefs[i];
		r += core.RevbUpBuf[1][index + i] * filter_up_coefs[i];
	}

	l >>= 15;
	r >>= 15;

	return {clamp_mix(l), clamp_mix(r)};
}

#if _M_SSE >= 0x501
StereoOut32 __forceinline ReverbUpsample_avx(V_Core& core)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;

	auto c = GSVector8i::load<true>(&filter_up_coefs[0]);
	auto l = GSVector8i::load<false>(&core.RevbUpBuf[0][index]);
	auto r = GSVector8i::load<false>(&core.RevbUpBuf[1][index]);

	auto lacc = l.mul16hrs(c);
	auto racc = r.mul16hrs(c);

	c = GSVector8i::load<true>(&filter_up_coefs[16]);
	l = GSVector8i::load<false>(&core.RevbUpBuf[0][index + 16]);
	r = GSVector8i::load<false>(&core.RevbUpBuf[1][index + 16]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	c = GSVector8i::load<true>(&filter_up_coefs[32]);
	l = GSVector8i::load<false>(&core.RevbUpBuf[0][index + 32]);
	r = GSVector8i::load<false>(&core.RevbUpBuf[1][index + 32]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	lacc = lacc.adds16(lacc.ba());
	racc = racc.adds16(racc.ba());

	lacc = lacc.hadds16(lacc);
	lacc = lacc.hadds16(lacc);
	lacc = lacc.hadds16(lacc);

	racc = racc.hadds16(racc);
	racc = racc.hadds16(racc);
	racc = racc.hadds16(racc);

	return {lacc.I16[0], racc.I16[0]};
}
#endif

StereoOut32 __forceinline ReverbUpsample_sse(V_Core& core)
{
	int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;

	auto c = GSVector4i::load<true>(&filter_up_coefs[0]);
	auto l = GSVector4i::load<false>(&core.RevbUpBuf[0][index]);
	auto r = GSVector4i::load<false>(&core.RevbUpBuf[1][index]);

	auto lacc = l.mul16hrs(c);
	auto racc = r.mul16hrs(c);

	c = GSVector4i::load<true>(&filter_up_coefs[8]);
	l = GSVector4i::load<false>(&core.RevbUpBuf[0][index + 8]);
	r = GSVector4i::load<false>(&core.RevbUpBuf[1][index + 8]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_up_coefs[16]);
	l = GSVector4i::load<false>(&core.RevbUpBuf[0][index + 16]);
	r = GSVector4i::load<false>(&core.RevbUpBuf[1][index + 16]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_up_coefs[24]);
	l = GSVector4i::load<false>(&core.RevbUpBuf[0][index + 24]);
	r = GSVector4i::load<false>(&core.RevbUpBuf[1][index + 24]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	c = GSVector4i::load<true>(&filter_up_coefs[32]);
	l = GSVector4i::load<false>(&core.RevbUpBuf[0][index + 32]);
	r = GSVector4i::load<false>(&core.RevbUpBuf[1][index + 32]);
	lacc = lacc.adds16(l.mul16hrs(c));
	racc = racc.adds16(r.mul16hrs(c));

	lacc = lacc.hadds16(lacc);
	lacc = lacc.hadds16(lacc);
	lacc = lacc.hadds16(lacc);

	racc = racc.hadds16(racc);
	racc = racc.hadds16(racc);
	racc = racc.hadds16(racc);

	return {lacc.I16[0], racc.I16[0]};
}

#if defined(ARCH_ARM64)
StereoOut32 __forceinline ReverbUpsample_neon(V_Core& core)
{
	const int index = (core.RevbSampleBufPos - NUM_TAPS) & 63;
	const s16* pl = &core.RevbUpBuf[0][index];
	const s16* pr = &core.RevbUpBuf[1][index];

	const int16x8_t c0 = vld1q_s16(&filter_even_coefs[0]);
	const int16x8_t c1 = vld1q_s16(&filter_even_coefs[8]);
	const int16x4_t c2 = vld1_s16(&filter_even_coefs[16]);

	const int16x8x2_t ml0 = vld2q_s16(pl + 0);
	const int16x8x2_t ml1 = vld2q_s16(pl + 16);
	const int16x4x2_t ml2 = vld2_s16(pl + 32);

	const int16x8x2_t mr0 = vld2q_s16(pr + 0);
	const int16x8x2_t mr1 = vld2q_s16(pr + 16);
	const int16x4x2_t mr2 = vld2_s16(pr + 32);

	int32x4_t lacc = vmull_s16(vget_low_s16(ml0.val[0]), vget_low_s16(c0));
	int32x4_t racc = vmull_s16(vget_low_s16(mr0.val[0]), vget_low_s16(c0));
	lacc = vmlal_high_s16(lacc, ml0.val[0], c0);
	racc = vmlal_high_s16(racc, mr0.val[0], c0);
	lacc = vmlal_s16(lacc, vget_low_s16(ml1.val[0]), vget_low_s16(c1));
	racc = vmlal_s16(racc, vget_low_s16(mr1.val[0]), vget_low_s16(c1));
	lacc = vmlal_high_s16(lacc, ml1.val[0], c1);
	racc = vmlal_high_s16(racc, mr1.val[0], c1);
	lacc = vmlal_s16(lacc, ml2.val[0], c2);
	racc = vmlal_s16(racc, mr2.val[0], c2);

	const s64 lsum = (static_cast<s64>(vaddvq_s32(lacc)) << 1) + static_cast<s64>(vgetq_lane_s16(ml1.val[1], 1)) * 32767;
	const s64 rsum = (static_cast<s64>(vaddvq_s32(racc)) << 1) + static_cast<s64>(vgetq_lane_s16(mr1.val[1], 1)) * 32767;
	return {clamp_mix(static_cast<s32>(lsum >> 15)), clamp_mix(static_cast<s32>(rsum >> 15))};
}
#endif

StereoOut32 ReverbUpsample(V_Core& core)
{
#if _M_SSE >= 0x501
	return ReverbUpsample_avx(core);
#elif defined(ARCH_ARM64)
	return ReverbUpsample_neon(core);
#else
	return ReverbUpsample_sse(core);
#endif
}

MULTI_ISA_UNSHARED_END
