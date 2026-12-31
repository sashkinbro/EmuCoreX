// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/EcxDefs.h"

#include <vector>

/// The descriptor sets one command buffer has been given. They are asked of the driver once and used again when the
/// buffer starts anew, by which time the GPU is done with them: a scene asks for hundreds in every frame, and the driver
/// takes longer to make one than to fill it. A set that is used again still holds what was in it, so whoever takes one
/// writes all of it, as with a new one.
template <typename Layout, typename Set>
class GSFrameDescriptorSets
{
	struct Kind
	{
		Layout layout;
		size_t used;
		std::vector<Set> sets;
	};
	std::vector<Kind> m_kinds; // a handful

	Kind* Find(Layout layout)
	{
		for (Kind& kind : m_kinds)
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			if (s_mutation == 3)
				return &kind;
#endif
			if (kind.layout == layout)
				return &kind;
		}
		return nullptr;
	}

public:
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	// Test only: 1: a set is given twice, 2: a new start is not noticed, 3: a set of another layout is given,
	// 4: the sets of a layout that is gone are kept.
	static inline int s_mutation = 0;
#endif

	/// One that nothing since the last start has. An empty one if there is none: ask the driver, then Add.
	Set Take(Layout layout)
	{
		Kind* const kind = Find(layout);
		if (!kind || kind->used == kind->sets.size())
			return Set{};
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_mutation == 1 && kind->used != 0)
			return kind->sets[kind->used - 1];
#endif
		return kind->sets[kind->used++];
	}

	/// A new one, already given out.
	void Add(Layout layout, Set set)
	{
		Kind* kind = Find(layout);
		if (!kind)
			kind = &m_kinds.emplace_back(Kind{layout, 0, {}});
		kind->sets.push_back(set);
		kind->used = kind->sets.size();
	}

	void Restart()
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_mutation == 2)
			return;
#endif
		for (Kind& kind : m_kinds)
			kind.used = 0;
	}

	/// The layout is about to be destroyed, and another may get its handle.
	void Forget(Layout layout)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_mutation == 4)
			return;
#endif
		std::erase_if(m_kinds, [layout](const Kind& kind) { return kind.layout == layout; });
	}
};
