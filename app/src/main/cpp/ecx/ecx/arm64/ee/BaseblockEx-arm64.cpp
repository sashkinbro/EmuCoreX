// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/ee/BaseblockEx-arm64.h"
#include "common/HostSys.h"

BASEBLOCKEX* BaseBlocks::New(u32 startpc, uptr fnptr)
{
	std::pair<linkiter_t, linkiter_t> range = links.equal_range(startpc);
	for (auto i = range.first; i != range.second; ++i) {
//        *(u32 *) i->second = fnptr - (i->second + 4);
        Patch(i->second, fnptr);
    }

	return blocks.insert(startpc, fnptr);
}

int BaseBlocks::LastIndex(u32 startpc) const
{
	if (0 == blocks.size())
		return -1;

	int imin = 0, imax = blocks.size() - 1;

	while (imin != imax)
	{
		const int imid = (imin + imax + 1) >> 1;

		if (blocks.startpc(imid) > startpc)
			imax = imid - 1;
		else
			imin = imid;
	}

	return imin;
}

#if 0
BASEBLOCKEX* BaseBlocks::GetByX86(uptr ip)
{
	if (0 == blocks.size())
		return 0;

	int imin = 0, imax = blocks.size() - 1;

	while(imin != imax) {
		const int imid = (imin+imax+1)>>1;

		if (blocks[imid].fnptr > ip)
			imax = imid - 1;
		else
			imin = imid;
	}

	if (ip < blocks[imin].fnptr ||
		ip >= blocks[imin].fnptr + blocks[imin].x86size)
		return 0;

	return &blocks[imin];
}
#endif

void BaseBlocks::PatchTestedExit(uptr site, uptr unlinked, uptr target)
{
	void* const test = reinterpret_cast<void*>(site - 4);
	const s64 distance = static_cast<s64>(target - (site - 4));
	const bool close = target != unlinked && distance >= -(1ll << 20) && distance < (1ll << 20);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleShortExits += close;
	if (!close && s_oracleKeepBranch)
		return;
#endif
	oakPatchCondBranch(test, reinterpret_cast<const void*>(close ? target : unlinked), close ? oak::Cond::MI : oak::Cond::PL, false);
	oakEmitJmpPtr(reinterpret_cast<void*>(site), reinterpret_cast<const void*>(close ? unlinked : target), false);
	HostSys::FlushInstructionCache(test, 8);
}

void BaseBlocks::Link(u32 pc, s32* jumpptr, const void* unlinked, bool tested)
{
	BASEBLOCKEX* targetblock = Get(pc);
	if (tested)
	{
		const bool found = targetblock && targetblock->startpc == pc;
		PatchTestedExit(reinterpret_cast<uptr>(jumpptr), reinterpret_cast<uptr>(unlinked),
			found ? targetblock->fnptr : reinterpret_cast<uptr>(unlinked));
	}
	else if (targetblock && targetblock->startpc == pc) {
//        *jumpptr = (s32) (targetblock->fnptr - (sptr) (jumpptr + 1));
        oakEmitJmpPtr(jumpptr, (void*)targetblock->fnptr);
    }
	else {
//        *jumpptr = (s32) (recompiler - (sptr) (jumpptr + 1));
        oakEmitJmpPtr(jumpptr, unlinked ? unlinked : (void*)recompiler);
    }
	const auto link = links.emplace(pc, LinkSite{reinterpret_cast<uptr>(jumpptr), reinterpret_cast<uptr>(unlinked), tested, false});
	source_links.emplace(reinterpret_cast<uptr>(jumpptr), link);
}

void BaseBlocks::LinkFollowing(u32 pc, u8* site, const void* unlinked)
{
	const auto link = links.emplace(pc, LinkSite{reinterpret_cast<uptr>(site), reinterpret_cast<uptr>(unlinked), false, true});
	source_links.emplace(reinterpret_cast<uptr>(site), link);
}

void BaseBlocks::LinkCall(u32 pc, s32* jumpptr, const void* unlinked)
{
	BASEBLOCKEX* targetblock = Get(pc);
	if (targetblock && targetblock->startpc == pc)
		oakEmitCallPtr(jumpptr, (void*)targetblock->fnptr);
	else
		oakEmitCallPtr(jumpptr, unlinked ? unlinked : (void*)recompiler);
	const auto link = links.emplace(pc, LinkSite{reinterpret_cast<uptr>(jumpptr), reinterpret_cast<uptr>(unlinked), false, false});
	source_links.emplace(reinterpret_cast<uptr>(jumpptr), link);
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// Returns how many exits got a single branch so far.
extern "C" u64 EmuCoreXOracleSetKeepBranch(bool keep)
{
	BaseBlocks::s_oracleKeepBranch = keep;
	return BaseBlocks::s_oracleShortExits;
}
#endif
