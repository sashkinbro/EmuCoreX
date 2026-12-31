// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GS/GSExtra.h"

/// Where the last few constant buffers of a stream ring lie. The layers of a group take turns (A B A B), and each turn
/// would write the same constants again, into memory that is slow to write.
///
/// The ring keeps what a command buffer has written until that one is done, and no longer. `counter` is the command
/// buffer being recorded: nothing that an earlier one has written is given out.
template <typename T>
class GSRecentConstants
{
public:
	static constexpr u32 COUNT = 4; // as many as a group has layers

	const u32* Find(const T& constants, u64 counter) const
	{
		if (counter != m_counter)
			return nullptr;
		for (u32 i = 0; i < m_count; i++)
		{
			if (BitEqual(m_constants[i], constants))
				return &m_offsets[i];
		}
		return nullptr;
	}

	void Add(const T& constants, u32 offset, u64 counter)
	{
		if (counter != m_counter)
		{
			m_counter = counter;
			m_count = m_next = 0;
		}
		m_constants[m_next] = constants;
		m_offsets[m_next] = offset;
		m_next = (m_next + 1) % COUNT;
		m_count = std::min(m_count + 1, COUNT);
	}

private:
	T m_constants[COUNT];
	u32 m_offsets[COUNT] = {};
	u32 m_count = 0;
	u32 m_next = 0;
	u64 m_counter = 0;
};
