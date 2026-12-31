// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "arm64/OaknutHelpers-arm64.h"
#include "common/Assertions.h"

// Every potential jump point in the PS2's addressable memory has a BASEBLOCK
// associated with it. So that means a BASEBLOCK for every 4 bytes of PS2
// addressable memory.  Yay!
struct BASEBLOCK
{
	uptr m_pFnptr;

	__inline uptr GetFnptr() const { return m_pFnptr; }
	void __inline SetFnptr(uptr ptr) { m_pFnptr = ptr; }
};

// extra block info (only valid for start of fn)
struct BASEBLOCKEX
{
	uptr fnptr;
	u32 startpc;
	u32 size;    // The size in dwords (equivalent to the number of instructions)
	u32 x86size; // The size in byte of the translated x86 instructions
	u64 execution_count;
	uptr backedge_site;
	uptr backedge_stub;
	uptr cold_fnptr;
	u32 cold_size;

#ifdef ECX_DEVBUILD
	// Could be useful to instrument the block
	//u32 visited; // number of times called
	//u64 ltime; // regs it assumes to have set already
#endif
};

// Blocks ordered by startpc. Only small keys are moved to keep the order: a game that loads
// new code compiles thousands of blocks in a row, and moving the records themselves for each
// of them took longer than compiling. A record stays at its address until it is erased.
class BaseBlockArray
{
	struct Key
	{
		u32 startpc;
		u32 slot;
	};

	static constexpr u32 CHUNK_BLOCKS = 1024;

	// The free part of the table (gap) stays where the last block went in: new code is mostly
	// compiled close to it, so only the few keys in between are moved.
	std::vector<Key> keys;
	u32 count = 0;
	u32 gap = 0;

	std::vector<std::unique_ptr<BASEBLOCKEX[]>> chunks;
	std::vector<u32> free_slots;
	u32 used_slots = 0;

	__fi BASEBLOCKEX& record(u32 slot) const
	{
		return chunks[slot / CHUNK_BLOCKS][slot % CHUNK_BLOCKS];
	}

	__fi const Key& key(u32 idx) const
	{
		return keys[idx < gap ? idx : idx + (keys.size() - count)];
	}

	void moveGap(u32 idx)
	{
		const u32 gap_size = static_cast<u32>(keys.size()) - count;
		if (idx < gap)
			std::memmove(&keys[idx + gap_size], &keys[idx], (gap - idx) * sizeof(Key));
		else if (idx > gap)
			std::memmove(&keys[gap], &keys[gap + gap_size], (idx - gap) * sizeof(Key));
		gap = idx;
	}

	u32 takeSlot()
	{
		if (!free_slots.empty())
		{
			const u32 slot = free_slots.back();
			free_slots.pop_back();
			return slot;
		}

		if (used_slots == chunks.size() * CHUNK_BLOCKS)
			chunks.push_back(std::make_unique<BASEBLOCKEX[]>(CHUNK_BLOCKS));
		return used_slots++;
	}

public:
	explicit BaseBlockArray(u32 size)
		: keys(size)
	{
	}

	BASEBLOCKEX* insert(u32 startpc, uptr fnptr)
	{
		u32 imin = 0, imax = count;
		while (imin < imax)
		{
			const u32 imid = (imin + imax) >> 1;
			if (key(imid).startpc > startpc)
				imax = imid;
			else
				imin = imid + 1;
		}

		if (count == keys.size())
		{
			moveGap(count);
			keys.resize(keys.size() * 2);
		}

		const u32 slot = takeSlot();
		moveGap(imin);
		keys[gap++] = {startpc, slot};
		count++;

		BASEBLOCKEX& block = record(slot);
		block = {};
		block.startpc = startpc;
		block.fnptr = fnptr;
		return &block;
	}

	__fi BASEBLOCKEX& operator[](int idx) const
	{
		return record(key(idx).slot);
	}

	[[nodiscard]] __fi u32 startpc(int idx) const
	{
		return key(idx).startpc;
	}

	void clear()
	{
		count = 0;
		gap = 0;
		free_slots.clear();
		used_slots = 0;
	}

	[[nodiscard]] __fi u32 size() const
	{
		return count;
	}

	void erase(s32 first, s32 last)
	{
		for (s32 idx = first; idx < last; idx++)
			free_slots.push_back(key(idx).slot);
		moveGap(last);
		gap = first;
		count -= last - first;
	}
};

class BaseBlocks
{
protected:
	// `unlinked` is where the jump at `site` goes while its target has no code: a stub that stores the target in
	// the guest pc first, or 0 for a jump whose block has stored it already.
	struct LinkSite
	{
		uptr site;
		uptr unlinked;
		bool tested; // the branch before `site` leaves for `unlinked` when an event is due, see PatchTestedExit
		bool follows; // no jump: the code of the target begins at `site`, see LinkFollowing
	};
	typedef std::multimap<u32, LinkSite>::iterator linkiter_t;

	// switch to a hash map later?
	std::multimap<u32, LinkSite> links;
	// Keep target lookup for relinking and source lookup for retiring patch records.
	std::multimap<uptr, linkiter_t> source_links;
	uptr recompiler;
	uptr dispatcher_reg;
	BaseBlockArray blocks;

public:
	BaseBlocks()
		: recompiler(0)
		, dispatcher_reg(0)
		, blocks(0x4000)
	{
	}

	void SetJITCompile(const void *recompiler_)
	{
		recompiler = reinterpret_cast<uptr>(recompiler_);
	}

	// Where a jump of a removed block goes, should the block still be running.
	[[nodiscard]] uptr RetiredTarget(const LinkSite& link) const
	{
		return link.unlinked ? link.unlinked : dispatcher_reg ? dispatcher_reg : recompiler;
	}

	// An exit is `b.pl unlinked` for an event that is due, then a jump to the target. While the target is close, one branch
	// does for both: `b.mi target`, with the jump behind it leading to `unlinked`. Both words are always written.
	static void PatchTestedExit(uptr site, uptr unlinked, uptr target);

	static void Patch(const LinkSite& link, uptr target)
	{
		if (link.follows)
		{
			if (target != link.site)
				oakEmitJmpPtr(reinterpret_cast<void*>(link.site), reinterpret_cast<const void*>(target), true);
		}
		else if (link.tested)
			PatchTestedExit(link.site, link.unlinked, target);
		else
			oakPatchBranchPreserveLink(reinterpret_cast<void*>(link.site), reinterpret_cast<const void*>(target), true);
	}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static inline bool s_oracleKeepBranch = false; // the oracles want to notice an exit that stays with a removed block
	static inline u64 s_oracleShortExits = 0;
#endif

	void SetDispatcherReg(const void *dispatcher_reg_)
	{
		dispatcher_reg = reinterpret_cast<uptr>(dispatcher_reg_);
	}

	BASEBLOCKEX* New(u32 startpc, uptr fnptr);
	[[nodiscard]] int LastIndex(u32 startpc) const;
	//BASEBLOCKEX* GetByX86(uptr ip);

	[[nodiscard]] __fi int Index(u32 startpc) const
	{
		const int idx = LastIndex(startpc);
		if (idx < 0)
			return -1;

		const u32 block_startpc = blocks.startpc(idx);
		const u32 block_size = blocks[idx].size;

		if ((startpc < block_startpc) ||
			(block_size && (startpc >= block_startpc + (block_size << 2))))
			return -1;
		else
			return idx;
	}

	[[nodiscard]] __fi u32 GetBlockCount() const
	{
		return blocks.size();
	}

	__fi BASEBLOCKEX* operator[](int idx)
	{
		if (idx < 0 || idx >= (int)blocks.size())
			return nullptr;

		return &blocks[idx];
	}

	__fi BASEBLOCKEX* Get(u32 startpc)
	{
		return (*this)[Index(startpc)];
	}

	__fi void Remove(int first, int last)
	{
		pxAssert(first <= last);
		int idx = first;
		do
		{
			pxAssert(idx <= last);

			if (IsDevBuild)
			{
				// Clear the first instruction to 0xcc (breakpoint), as a way to assert if some
				// static jumps get left behind to this block.  Note: Do not clear more than the
				// first byte, since this code is called during exception handlers and event handlers
				// both of which expect to be able to return to the recompiled code.
				// Before the links: a call right before this block gets its jump there.

				BASEBLOCKEX effu(blocks[idx]);
				memset((void*)effu.fnptr, 0xcc, 1);
			}

			//u32 startpc = blocks[idx].startpc;
			auto range = links.equal_range(blocks[idx].startpc);
			for (auto i = range.first; i != range.second; ++i) {
//                *(u32 *) i->second = recompiler - (i->second + 4);
                Patch(i->second, i->second.unlinked ? i->second.unlinked : recompiler);
            }

			if (blocks[idx].backedge_site && blocks[idx].backedge_stub)
			{
				oakEmitJmpPtr(reinterpret_cast<void*>(blocks[idx].backedge_site),
					reinterpret_cast<const void*>(blocks[idx].backedge_stub), true);
			}
		} while (idx++ < last);

		// Link values are patch addresses inside the source block's generated code. Remove
		// outgoing records owned by invalidated blocks so later relinks never walk or patch
		// dead JIT code and the multimap cannot grow for the whole session.
		for (int block_index = first; block_index <= last; block_index++)
		{
			const uptr source_begin = blocks[block_index].fnptr;
			const uptr source_end = source_begin + blocks[block_index].x86size;
			for (auto link = source_links.lower_bound(source_begin);
				link != source_links.end() && link->first < source_end;)
			{
				// Patch retired outgoing links (including BL/RET .resume targets) to
				// DispatcherReg so an in-flight return landing on a removed caller safely
				// dispatches cpuRegs.pc instead of jumping to a stale target or tripping
				// recRecompile's JITCompile assert.
				Patch(link->second->second, RetiredTarget(link->second->second));
				links.erase(link->second);
				link = source_links.erase(link);
			}
			if (blocks[block_index].cold_fnptr && blocks[block_index].cold_size)
			{
				const uptr cold_begin = blocks[block_index].cold_fnptr;
				const uptr cold_end = cold_begin + blocks[block_index].cold_size;
				for (auto link = source_links.lower_bound(cold_begin);
					link != source_links.end() && link->first < cold_end;)
				{
					Patch(link->second->second, RetiredTarget(link->second->second));
					links.erase(link->second);
					link = source_links.erase(link);
				}
			}
		}
		blocks.erase(first, last + 1);
	}

	void Link(u32 pc, s32* jumpptr, const void* unlinked = nullptr, bool tested = false);
	void LinkCall(u32 pc, s32* jumpptr, const void* unlinked = nullptr);
	// The block for `pc`, compiled next, begins at `site`, where the block before it comes to its end or a call of it returns
	// to. Once that code is removed, a jump takes the place of its first instruction. The link outlives the block before
	// it: calls which that one made may still be under way.
	void LinkFollowing(u32 pc, u8* site, const void* unlinked);

	__fi void Reset()
	{
		blocks.clear();
		source_links.clear();
		links.clear();
	}
};

#define PC_GETBLOCK_(x, reclut) ((BASEBLOCK*)(reclut[((u32)(x)) >> 16] + (x) * (sizeof(BASEBLOCK) >> 2))) // (sizeof(BASEBLOCK) / 4)

/**
 * Add a page to the recompiler lookup table
 *
 * Will associate `reclut[pagebase + pageidx]` with `mapbase[mappage << 14]`
 * Will associate `hwlut[pagebase + pageidx]` with `pageidx << 16`
 */
static inline void recLUT_SetPage(uptr reclut[0x10000], u32 hwlut[0x10000],
                                  BASEBLOCK* mapbase, uint pagebase, uint pageidx, uint mappage)
{
	// this value is in 64k pages!
	uint page = pagebase + pageidx;

	pxAssert(page < 0x10000);
	reclut[page] = (uptr)&mapbase[((s32)mappage - (s32)page) << 14];
	if (hwlut)
		hwlut[page] = 0u - (pagebase << 16);
}

static_assert(sizeof(BASEBLOCK) == 8, "BASEBLOCK is not 8 bytes");
