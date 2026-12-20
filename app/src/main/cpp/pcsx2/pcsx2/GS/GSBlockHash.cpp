// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/GSBlockHash.h"
#include "GS/GSXXH.h"

#include <cstdint>
#include <cstring>

#if defined(__aarch64__) && defined(__linux__)
#include <arm_acle.h>
#include <arm_neon.h>
#include <asm/hwcap.h>
#include <sys/auxv.h>
#define GS_BLOCK_HASH_AARCH64_LINUX 1
#else
#define GS_BLOCK_HASH_AARCH64_LINUX 0
#endif

namespace
{
static constexpr size_t kGSBlockHashBytes = 256;

static inline u64 SplitMix64(u64 x)
{
	x += 0x9E3779B97F4A7C15ull;
	x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
	x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
	return x ^ (x >> 31);
}

#if GS_BLOCK_HASH_AARCH64_LINUX
__attribute__((target("+aes"))) static inline uint8x16_t MakeConst128(u64 lo, u64 hi)
{
	const uint64x2_t v = {lo, hi};
	return vreinterpretq_u8_u64(v);
}

__attribute__((target("+aes"))) static u64 Hash256AESImpl(const u8* block)
{
	uint8x16_t s0 = MakeConst128(0x243F6A8885A308D3ull, 0x13198A2E03707344ull); // pi
	uint8x16_t s1 = MakeConst128(0x9E3779B97F4A7C15ull, 0xF39CC0605CEDC834ull); // phi
	uint8x16_t s2 = MakeConst128(0xB7E151628AED2A6Aull, 0xBF7158809CF4F3C7ull); // e
	uint8x16_t s3 = MakeConst128(0x6A09E667F3BCC908ull, 0xBB67AE8584CAA73Bull); // sqrt2/3

	for (size_t off = 0; off < kGSBlockHashBytes; off += 64)
	{
		const uint8x16_t d0 = vld1q_u8(block + off + 0);
		const uint8x16_t d1 = vld1q_u8(block + off + 16);
		const uint8x16_t d2 = vld1q_u8(block + off + 32);
		const uint8x16_t d3 = vld1q_u8(block + off + 48);

		s0 = vaesmcq_u8(vaeseq_u8(s0, d0));
		s1 = vaesmcq_u8(vaeseq_u8(s1, d1));
		s2 = vaesmcq_u8(vaeseq_u8(s2, d2));
		s3 = vaesmcq_u8(vaeseq_u8(s3, d3));
	}

	const uint8x16_t k0 = MakeConst128(0xA4093822299F31D0ull, 0x082EFA98EC4E6C89ull);
	const uint8x16_t k1 = MakeConst128(0x452821E638D01377ull, 0xBE5466CF34E90C6Cull);
	const uint8x16_t k2 = MakeConst128(0xC0AC29B7C97C50DDull, 0x3F84D5B5B5470917ull);
	const uint8x16_t k3 = MakeConst128(0x9216D5D98979FB1Bull, 0xD1310BA698DFB5ACull);
	const uint8x16_t kFinal = MakeConst128(0x2FFD72DBD01ADFB7ull, 0xB8E1AFED6A267E96ull);

	// Extra round per lane ensures full 2-round diffusion even for the final 64 bytes.
	s0 = vaesmcq_u8(vaeseq_u8(s0, k0));
	s1 = vaesmcq_u8(vaeseq_u8(s1, k1));
	s2 = vaesmcq_u8(vaeseq_u8(s2, k2));
	s3 = vaesmcq_u8(vaeseq_u8(s3, k3));

	s0 = vaesmcq_u8(vaeseq_u8(s0, s2));
	s1 = vaesmcq_u8(vaeseq_u8(s1, s3));
	s0 = vaesmcq_u8(vaeseq_u8(s0, s1));
	s0 = vaeseq_u8(s0, kFinal);

	const uint64x2_t folded = vreinterpretq_u64_u8(s0);
	return vgetq_lane_u64(folded, 0) ^ vgetq_lane_u64(folded, 1);
}

__attribute__((target("+aes"))) static u64 Hash256MaskedAESImpl(const u8* block, u32 fmsk)
{
	uint8x16_t s0 = MakeConst128(0x243F6A8885A308D3ull, 0x13198A2E03707344ull);
	uint8x16_t s1 = MakeConst128(0x9E3779B97F4A7C15ull, 0xF39CC0605CEDC834ull);
	uint8x16_t s2 = MakeConst128(0xB7E151628AED2A6Aull, 0xBF7158809CF4F3C7ull);
	uint8x16_t s3 = MakeConst128(0x6A09E667F3BCC908ull, 0xBB67AE8584CAA73Bull);
	const uint8x16_t mask = vreinterpretq_u8_u32(vdupq_n_u32(fmsk));

	for (size_t off = 0; off < kGSBlockHashBytes; off += 64)
	{
		const uint8x16_t d0 = vandq_u8(vld1q_u8(block + off + 0), mask);
		const uint8x16_t d1 = vandq_u8(vld1q_u8(block + off + 16), mask);
		const uint8x16_t d2 = vandq_u8(vld1q_u8(block + off + 32), mask);
		const uint8x16_t d3 = vandq_u8(vld1q_u8(block + off + 48), mask);

		s0 = vaesmcq_u8(vaeseq_u8(s0, d0));
		s1 = vaesmcq_u8(vaeseq_u8(s1, d1));
		s2 = vaesmcq_u8(vaeseq_u8(s2, d2));
		s3 = vaesmcq_u8(vaeseq_u8(s3, d3));
	}

	const uint8x16_t k0 = MakeConst128(0xA4093822299F31D0ull, 0x082EFA98EC4E6C89ull);
	const uint8x16_t k1 = MakeConst128(0x452821E638D01377ull, 0xBE5466CF34E90C6Cull);
	const uint8x16_t k2 = MakeConst128(0xC0AC29B7C97C50DDull, 0x3F84D5B5B5470917ull);
	const uint8x16_t k3 = MakeConst128(0x9216D5D98979FB1Bull, 0xD1310BA698DFB5ACull);
	const uint8x16_t kFinal = MakeConst128(0x2FFD72DBD01ADFB7ull, 0xB8E1AFED6A267E96ull);

	s0 = vaesmcq_u8(vaeseq_u8(s0, k0));
	s1 = vaesmcq_u8(vaeseq_u8(s1, k1));
	s2 = vaesmcq_u8(vaeseq_u8(s2, k2));
	s3 = vaesmcq_u8(vaeseq_u8(s3, k3));

	s0 = vaesmcq_u8(vaeseq_u8(s0, s2));
	s1 = vaesmcq_u8(vaeseq_u8(s1, s3));
	s0 = vaesmcq_u8(vaeseq_u8(s0, s1));
	s0 = vaeseq_u8(s0, kFinal);

	const uint64x2_t folded = vreinterpretq_u64_u8(s0);
	return vgetq_lane_u64(folded, 0) ^ vgetq_lane_u64(folded, 1);
}

__attribute__((target("+crc"))) static u64 Hash256CRC32Impl(const u8* block)
{
	u32 c0 = 0x243F6A88u;
	u32 c1 = 0x85A308D3u;
	u32 c2 = 0x13198A2Eu;
	u32 c3 = 0x03707344u;

	for (size_t off = 0; off < kGSBlockHashBytes; off += 32)
	{
		u64 w0, w1, w2, w3;
		std::memcpy(&w0, block + off + 0, 8);
		std::memcpy(&w1, block + off + 8, 8);
		std::memcpy(&w2, block + off + 16, 8);
		std::memcpy(&w3, block + off + 24, 8);
		c0 = __crc32cd(c0, w0);
		c1 = __crc32cd(c1, w1);
		c2 = __crc32cd(c2, w2);
		c3 = __crc32cd(c3, w3);
	}

	const u64 hi = static_cast<u64>(c0 ^ (c2 * 0x9E3779B1u));
	const u64 lo = static_cast<u64>(c1 ^ (c3 * 0x85EBCA77u));
	return SplitMix64((hi << 32) | lo);
}

__attribute__((target("+crc"))) static u64 Hash256MaskedCRC32Impl(const u8* block, u32 fmsk)
{
	u32 c0 = 0x243F6A88u;
	u32 c1 = 0x85A308D3u;
	u32 c2 = 0x13198A2Eu;
	u32 c3 = 0x03707344u;
	const u64 fmsk64 = (static_cast<u64>(fmsk) << 32) | static_cast<u64>(fmsk);

	for (size_t off = 0; off < kGSBlockHashBytes; off += 32)
	{
		u64 w0, w1, w2, w3;
		std::memcpy(&w0, block + off + 0, 8);
		std::memcpy(&w1, block + off + 8, 8);
		std::memcpy(&w2, block + off + 16, 8);
		std::memcpy(&w3, block + off + 24, 8);
		c0 = __crc32cd(c0, w0 & fmsk64);
		c1 = __crc32cd(c1, w1 & fmsk64);
		c2 = __crc32cd(c2, w2 & fmsk64);
		c3 = __crc32cd(c3, w3 & fmsk64);
	}

	const u64 hi = static_cast<u64>(c0 ^ (c2 * 0x9E3779B1u));
	const u64 lo = static_cast<u64>(c1 ^ (c3 * 0x85EBCA77u));
	return SplitMix64((hi << 32) | lo);
}
#endif

using HashFn = u64 (*)(const u8*);
using MaskedHashFn = u64 (*)(const u8*, u32);

struct CapState
{
	bool has_aes = false;
	bool has_crc32 = false;
	GSBlockHashBackend backend = GSBlockHashBackend::XXH3;
	HashFn hash_fn = &GSBlockHash256_XXH3;
	MaskedHashFn masked_hash_fn = &GSBlockHash256Masked_XXH3;

	CapState()
	{
#if GS_BLOCK_HASH_AARCH64_LINUX
		const unsigned long hwcap = getauxval(AT_HWCAP);
#ifdef HWCAP_AES
		has_aes = (hwcap & HWCAP_AES) != 0;
#endif
#ifdef HWCAP_CRC32
		has_crc32 = (hwcap & HWCAP_CRC32) != 0;
#endif
		if (has_aes)
		{
			backend = GSBlockHashBackend::AES;
			hash_fn = &Hash256AESImpl;
			masked_hash_fn = &Hash256MaskedAESImpl;
		}
		else if (has_crc32)
		{
			backend = GSBlockHashBackend::CRC32;
			hash_fn = &Hash256CRC32Impl;
			masked_hash_fn = &Hash256MaskedCRC32Impl;
		}
#endif
	}
};

static const CapState& GetCapState()
{
	static const CapState s_caps;
	return s_caps;
}
} // namespace

GSBlockHashBackend GSBlockHashGetActiveBackend()
{
	return GetCapState().backend;
}

const char* GSBlockHashBackendName(GSBlockHashBackend backend)
{
	switch (backend)
	{
		case GSBlockHashBackend::AES:
			return "AES";
		case GSBlockHashBackend::CRC32:
			return "CRC32";
		case GSBlockHashBackend::XXH3:
		default:
			return "XXH3";
	}
}

bool GSBlockHashHasHardwareAES()
{
	return GetCapState().has_aes;
}

bool GSBlockHashHasHardwareCRC32()
{
	return GetCapState().has_crc32;
}

u64 GSBlockHash256_XXH3(const u8* block)
{
	return GSXXH3_64bits(block, kGSBlockHashBytes);
}

u64 GSBlockHash256Masked_XXH3(const u8* block, u32 fmsk)
{
	alignas(16) u32 masked[kGSBlockHashBytes / sizeof(u32)];
	u32 src[kGSBlockHashBytes / sizeof(u32)];
	std::memcpy(src, block, kGSBlockHashBytes);
	for (size_t i = 0; i < kGSBlockHashBytes / sizeof(u32); ++i)
		masked[i] = src[i] & fmsk;
	return GSXXH3_64bits(masked, kGSBlockHashBytes);
}

u64 GSBlockHash256_CRC32(const u8* block)
{
#if GS_BLOCK_HASH_AARCH64_LINUX
	if (GetCapState().has_crc32)
		return Hash256CRC32Impl(block);
#endif
	return GSBlockHash256_XXH3(block);
}

u64 GSBlockHash256Masked_CRC32(const u8* block, u32 fmsk)
{
#if GS_BLOCK_HASH_AARCH64_LINUX
	if (GetCapState().has_crc32)
		return Hash256MaskedCRC32Impl(block, fmsk);
#endif
	return GSBlockHash256Masked_XXH3(block, fmsk);
}

u64 GSBlockHash256_AES(const u8* block)
{
#if GS_BLOCK_HASH_AARCH64_LINUX
	if (GetCapState().has_aes)
		return Hash256AESImpl(block);
#endif
	return GSBlockHash256_XXH3(block);
}

u64 GSBlockHash256Masked_AES(const u8* block, u32 fmsk)
{
#if GS_BLOCK_HASH_AARCH64_LINUX
	if (GetCapState().has_aes)
		return Hash256MaskedAESImpl(block, fmsk);
#endif
	return GSBlockHash256Masked_XXH3(block, fmsk);
}

u64 GSBlockHash256(const u8* block)
{
	return GetCapState().hash_fn(block);
}

u64 GSBlockHash256Masked(const u8* block, u32 fmsk)
{
	return GetCapState().masked_hash_fn(block, fmsk);
}
