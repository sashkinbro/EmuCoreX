// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

#include <cstring>

#if defined(ARCH_ARM64)
#include <arm_neon.h>
#endif

/// memcpy() for appending packets to a buffer that is larger than the caches; `dest` should be aligned to 16.
///
/// The usual memcpy() finishes with stores that overlap the ones before them. While a core streams writes to cold
/// memory (a Cortex-A76 does after a few consecutive lines), writing to a line again makes it wait for that line:
/// 80 bytes take 39 ns that way and 5 ns when every byte is written once.
__fi static void StreamCopy(void* dest, const void* src, size_t size)
{
#if defined(ARCH_ARM64)
	u8* d = static_cast<u8*>(dest);
	const u8* s = static_cast<const u8*>(src);
	for (; size >= 64; size -= 64, d += 64, s += 64)
	{
		// Not intrinsics: the compiler turns this loop into a call to memcpy()
		__asm__ volatile("ldp q0, q1, [%1]\n"
						 "ldp q2, q3, [%1, #32]\n"
						 "stp q0, q1, [%0]\n"
						 "stp q2, q3, [%0, #32]\n"
			: : "r"(d), "r"(s) : "v0", "v1", "v2", "v3", "memory");
	}
	if (size & 32)
	{
		__asm__ volatile("ldp q0, q1, [%1]\n"
						 "stp q0, q1, [%0]\n"
			: : "r"(d), "r"(s) : "v0", "v1", "memory");
		d += 32;
		s += 32;
	}
	if (size & 16)
	{
		vst1q_u8(d, vld1q_u8(s));
		d += 16;
		s += 16;
	}
	if (size & 15) [[unlikely]]
	{
		if (size & 8)
		{
			std::memcpy(d, s, 8);
			d += 8;
			s += 8;
		}
		if (size & 4)
		{
			std::memcpy(d, s, 4);
			d += 4;
			s += 4;
		}
		if (size & 2)
		{
			std::memcpy(d, s, 2);
			d += 2;
			s += 2;
		}
		if (size & 1)
			*d = *s;
	}
#else
	std::memcpy(dest, src, size);
#endif
}
