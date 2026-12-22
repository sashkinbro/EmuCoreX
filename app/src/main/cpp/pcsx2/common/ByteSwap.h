// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include <cstdint>
#include <type_traits>

template <typename T>
T ByteSwap(T value)
{
	if constexpr (std::is_signed_v<T>)
	{
		return static_cast<T>(ByteSwap(std::make_unsigned_t<T>(value)));
	}
	else if constexpr (std::is_same_v<T, std::uint16_t>)
	{
		return __builtin_bswap16(value);
	}
	else if constexpr (std::is_same_v<T, std::uint32_t>)
	{
		return __builtin_bswap32(value);
	}
	else if constexpr (std::is_same_v<T, std::uint64_t>)
	{
		return __builtin_bswap64(value);
	}
}
