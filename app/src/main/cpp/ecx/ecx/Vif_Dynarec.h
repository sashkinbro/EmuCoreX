// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "Vif.h"
#include "Vif_Dma.h"
#include "Vif_HashBucket.h"
#include "VU.h"

typedef u32 (*nVifCall)(void*, const void*);
// `vif` is the unit the routine was made for (MTVU_VifX): it holds the row and the columns.
typedef void (*nVifrecCall)(uptr dest, uptr src, void* vif);

extern void _nVifUnpack(int idx, const u8* data, uint mode, bool isFill);
extern void dVifReset(int idx);
extern void dVifRelease(int idx);
extern void VifUnpackSSE_Init();

_vifT extern void dVifUnpack(const u8* data, bool isFill);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern int g_vifRecentRule; // what a test breaks, see Vif_Dynarec-arm64.cpp
extern int g_vifLoopRule; // see Vif_Transfer.cpp
#define VIF_RULE(n) (g_vifRecentRule != (n))
#else
#define VIF_RULE(n) true
static constexpr int g_vifLoopRule = 0;
#endif

// All that an UNPACK depends on, but for the rows and columns. The thread of the EE makes it when it sends an UNPACK to
// the thread of VU1, which then has only to find the routine of the key.
struct nVifUnpackKey
{
	u32 hash_key; // the type and num, as in nVifBlock
	u32 key0;     // the mask, 0 if it is not used
	u32 key1;     // wl, cl, the alignment and the mode, as in nVifBlock
	u32 addr;     // as in the tag, in bytes

	__fi u64 TypeAndMask() const
	{
		u64 both;
		std::memcpy(&both, this, sizeof(both));
		return both;
	}

	static __fi nVifUnpackKey Make(const vifStruct& vif, const VIFregisters& vifRegs, bool isFill)
	{
		const u8 upkType = (vif.cmd & 0x1f) | (vif.usn << 5);
		const bool doMask = isFill || (vif.cmd & 0x10);

		nVifUnpackKey key;
		// Performance note: initial code was using u8/u16 field of the struct
		// directly. However reading back the data (as u32) in HashBucket.find
		// leads to various memory stalls. So it is way faster to manually build the data
		// in u32 (aka ARM64 host register).
		//
		// Warning the order of data in hash_key/key0/key1 depends on the nVifBlock struct
		key.hash_key = (u32)upkType << 8 | (vifRegs.num & 0xFF);
		key.key1 = ((u32)vifRegs.cycle.wl << 24) | ((u32)vifRegs.cycle.cl << 16) | ((u32)(vif.start_aligned & 0xFF) << 8) | ((u32)vifRegs.mode & 0xFF);
		if ((upkType & 0xf) != 9)
			key.key1 &= 0xFFFF01FF;
		// Zero out the mask parameter if it's unused -- games leave random junk
		// values here which cause false recblock cache misses.
		key.key0 = doMask && VIF_RULE(8) ? vifRegs.mask : 0;
		key.addr = vif.tag.addr;
		return key;
	}

	__fi bool IsFill() const
	{
		const u32 wl = key1 >> 24, cl = (key1 >> 16) & 0xFF;
		return cl < (wl ? wl : 256);
	}

	// What the unpackers without a routine read of the unit.
	__fi void Apply(vifStruct& vif, VIFregisters& vifRegs) const
	{
		vif.tag.addr = addr;
		vif.cmd = (hash_key >> 8) & 0x1f;
		vif.usn = static_cast<u8>((hash_key >> 13) & 1);
		vif.cl = 0; // (a routine and the loops start a whole UNPACK)
		vif.start_aligned = static_cast<u8>(key1 >> 8);
		vifRegs.cycle.wl = static_cast<u8>(key1 >> 24);
		vifRegs.cycle.cl = static_cast<u8>(key1 >> 16);
		vifRegs.mode = key1 & 0xFF;
		vifRegs.num = (hash_key & 0xFF) ? (hash_key & 0xFF) : 256;
		vifRegs.mask = key0;
	}
};
static_assert(sizeof(nVifUnpackKey) == 16);

// An UNPACK in the thread of VU1.
extern void dVifUnpackMTVU(const nVifUnpackKey& key, const u8* data, vifStruct& vif);

// The routines a game has just used, found by a hash of the whole key. The buckets (512 KB of pointers, by num and type only)
// and their chains cost two cache misses for nearly every packet; this is one line that is mostly still in the cache.
struct nVifRecent
{
	static constexpr u32 BITS = 10;
	struct alignas(32) Entry
	{
		u32 hash_key, key0, key1, length;
		uptr startPtr;

		// Two loads and two comparisons for all of the key.
		__fi bool Is(u64 type_and_mask, u32 other) const
		{
			u64 both[2];
			std::memcpy(both, this, sizeof(both));
			return both[0] == type_and_mask && static_cast<u32>(both[1]) == other;
		}
	};
	Entry entries[1u << BITS];

	// The type and num are the low half of type_and_mask, of which they use 16 bits, the mask is the high one.
	__fi Entry& Slot(u64 type_and_mask, u32 key1)
	{
		return entries[((type_and_mask ^ (static_cast<u64>(key1) << 16)) * 0x9E3779B97F4A7C15ull) >> (64 - BITS)];
	}
	// No key has this hash_key, it is a 16-bit one.
	void Reset()
	{
		for (Entry& e : entries)
			e.hash_key = ~0u;
	}
};

struct nVifStruct
{
	// Buffer for partial transfers (should always be first to ensure alignment)
	// Maximum buffer size is 256 (vifRegs.Num max range) * 16 (quadword)
	alignas(16) u8 buffer[256*16];
	u32            bSize; // Size of 'buffer'

	// VIF0 or VIF1 - provided for debugging helpfulness only, and is generally unused.
	// (templates are used for most or all VIF indexing)
	u32                     idx;

	u8*                     recWritePtr; // current write pos into the reserve
	u8*                     recEndPtr;

	HashBucket              vifBlocks;   // Vif Blocks
	nVifRecent              recent;


	nVifStruct() { recent.Reset(); }
};

extern void resetNewVif(int idx);

alignas(64) extern nVifStruct nVif[2];
alignas(16) extern nVifCall nVifUpk[(2 * 2 * 16) * 4]; // ([USN][Masking][Unpack Type]) [curCycle]
alignas(16) extern u32      nVifMask[3][4][4];         // [MaskNumber][CycleNumber][Vector]

static constexpr bool newVifDynaRec = 1; // Use code in Vif_Dynarec.inl
