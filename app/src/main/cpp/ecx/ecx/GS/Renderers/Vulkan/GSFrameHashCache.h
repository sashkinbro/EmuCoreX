// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include "common/EcxTypes.h"

#include <cstddef>
#include <utility>
#include <vector>

// A map for what lives as long as one command buffer and is asked for by almost every draw: entries lie in one array
// (a hit is one or two cache lines), nothing is erased one by one, and clearing does not touch the entries.
template <typename Key, typename Value, typename Hash>
class GSFrameHashCache
{
public:
	/// The pointer is good until the next Insert() or Clear().
	const Value* Find(const Key& key) const
	{
		if (m_count == 0)
			return nullptr;
		const Slot& slot = m_slots[Place(m_slots, key)];
		return slot.round == m_round ? &slot.value : nullptr;
	}

	/// The key must not be in the map.
	void Insert(const Key& key, const Value& value)
	{
		if ((m_count + 1) * 2 > m_slots.size())
			Grow();
		m_slots[Place(m_slots, key)] = Slot{m_round, key, value};
		m_count++;
	}

	void Clear()
	{
		m_round++;
		m_count = 0;
	}

	size_t Size() const { return m_count; }

private:
	static constexpr size_t MIN_SLOTS = 64; // a power of two, as every size

	struct Slot
	{
		u64 round = 0; // the entry is there when this is the current one
		Key key{};
		Value value{};
	};

	/// The slot the key is in, or the free one it would go to. At most half of the slots are taken, so there is one.
	size_t Place(const std::vector<Slot>& slots, const Key& key) const
	{
		const size_t mask = slots.size() - 1;
		size_t at = Hash()(key) & mask;
		while (slots[at].round == m_round && !(slots[at].key == key))
			at = (at + 1) & mask;
		return at;
	}

	void Grow()
	{
		std::vector<Slot> bigger(m_slots.empty() ? MIN_SLOTS : m_slots.size() * 2);
		for (const Slot& slot : m_slots)
		{
			if (slot.round == m_round)
				bigger[Place(bigger, slot.key)] = slot;
		}
		m_slots = std::move(bigger);
	}

	std::vector<Slot> m_slots;
	u64 m_round = 1;
	size_t m_count = 0;
};
