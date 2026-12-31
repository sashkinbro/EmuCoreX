// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/vuaot/VuAotRegion.h"
#include "arm64/vuaot/VuAotBackground.h"
#include "arm64/vuaot/VuAotOaknut.h"
#include "microVU_Persist-arm64.h"
#include "microVU_ProgCache-arm64.h"
#include "common/Path.h"
#include "common/FileSystem.h"
#include "common/Error.h"
#include "fmt/format.h"
#include "microVU-arm64.h"
#include "JitProfiler.h"

#include <unordered_set>
#include <atomic>
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include <chrono>
#endif

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include "common/AlignedMalloc.h"
#include "common/Perf.h"
#include "common/StringUtil.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "GS/GSXXH.h"
#include "VUmicro.h"
#include "OpcodeFamilies.h"

alignas(64) vuRegistersPack g_vuRegistersPack;
VU_Thread& vu1Thread = g_vuRegistersPack.vu1Thread;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static std::atomic<int> s_vuSharedIrOverride[2] = {-1, -1};
static std::atomic<u64> s_vuSharedIrInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrBytes[2] = {};
static std::atomic<u64> s_vuSharedIrImmediates[2] = {};
static std::atomic<u64> s_vuSharedIrTransfers[2] = {};
static std::atomic<u64> s_vuSharedIrMfirTransfers[2] = {};
static std::atomic<u64> s_vuSharedIrMr32Transfers[2] = {};
static std::atomic<u64> s_vuSharedIrAbsInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrItofInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrFtoiInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrMaxMinInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrMaxMinBroadcastInstructions[2] = {};
static std::atomic<u64> s_vuSharedIrClipInstructions[2] = {};
extern "C" void EmuCoreXOracleGetVuIrClipCounts(u64* vu0, u64* vu1)
{
	if (vu0) *vu0 = s_vuSharedIrClipInstructions[0].load(std::memory_order_relaxed);
	if (vu1) *vu1 = s_vuSharedIrClipInstructions[1].load(std::memory_order_relaxed);
}
static std::atomic<u64> s_vuSharedIrMaxMinIInstructions[2] = {};
extern "C" void EmuCoreXOracleSetVUIR(u32 index, int enabled)
{
	if (index < 2) s_vuSharedIrOverride[index].store(enabled < 0 ? -1 : (enabled != 0), std::memory_order_relaxed);
}
extern "C" u64 EmuCoreXOracleVUIRInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRBytes(u32 index)
{
	return index < 2 ? s_vuSharedIrBytes[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRImmediateInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrImmediates[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRTransferInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrTransfers[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRMfirInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrMfirTransfers[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRMr32Instructions(u32 index)
{
	return index < 2 ? s_vuSharedIrMr32Transfers[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRAbsInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrAbsInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRItofInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrItofInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRFtoiInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrFtoiInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRMaxMinInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrMaxMinInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRMaxMinBroadcastInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrMaxMinBroadcastInstructions[index].load(std::memory_order_relaxed) : 0;
}
extern "C" u64 EmuCoreXOracleVUIRMaxMinIInstructions(u32 index)
{
	return index < 2 ? s_vuSharedIrMaxMinIInstructions[index].load(std::memory_order_relaxed) : 0;
}
#endif

bool mVUSharedIrEnabled(u32 index)
{
#if defined(__ANDROID__) && defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && \
	defined(EMUCOREX_ENABLE_EXPERIMENTAL_IR) && EMUCOREX_ENABLE_EXPERIMENTAL_IR
	if (index >= 2) return false;
	const int override_value = s_vuSharedIrOverride[index].load(std::memory_order_relaxed);
	if (override_value >= 0) return override_value != 0;
	static const std::array<bool, 2> enabled = []() {
		std::array<bool, 2> result{};
		for (u32 vu = 0; vu < 2; ++vu)
		{
			char value[PROP_VALUE_MAX] = {};
			const char* property = vu ? "debug.emucorex.vu1_ir" : "debug.emucorex.vu0_ir";
			result[vu] = __system_property_get(property, value) > 0 && value[0] == '1';
			__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u enabled=%u property=%s", vu, result[vu] ? 1u : 0u, property);
		}
		return result;
	}();
	return enabled[index];
#else
	return false;
#endif
}

void mVURecordSharedIr(u32 index, u32 host_bytes, bool immediate, bool transfer)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	const u64 bytes = s_vuSharedIrBytes[index].fetch_add(host_bytes, std::memory_order_relaxed) + host_bytes;
	const u64 count = s_vuSharedIrInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
	const u64 immediates = immediate ? s_vuSharedIrImmediates[index].fetch_add(1, std::memory_order_relaxed) + 1 :
		s_vuSharedIrImmediates[index].load(std::memory_order_relaxed);
	const u64 transfers = transfer ? s_vuSharedIrTransfers[index].fetch_add(1, std::memory_order_relaxed) + 1 :
		s_vuSharedIrTransfers[index].load(std::memory_order_relaxed);
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_instructions=%llu native_bytes=%llu bound_vi=1 immediate_instructions=%llu vf_to_vi_transfer_instructions=%llu",
			index, static_cast<unsigned long long>(count), static_cast<unsigned long long>(bytes),
			static_cast<unsigned long long>(immediates), static_cast<unsigned long long>(transfers));
#endif
#endif
}

void mVURecordSharedMfir(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrMfirTransfers[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_mfir_transfers=%llu last_native_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedMr32(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrMr32Transfers[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_mr32_transfers=%llu last_native_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedAbs(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrAbsInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_vabs=%llu last_native_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedItof(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrItofInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_itof=%llu last_native_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedFtoi(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrFtoiInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_ftoi=%llu last_native_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedMaxMin(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrMaxMinInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_maxmin=%llu last_body_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

void mVURecordSharedMaxMinBroadcast(u32 index, u32 host_bytes, u32 selector, bool maximum)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrMaxMinBroadcastInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_maxmin_broadcast=%llu last_body_bytes=%u selector=%u maximum=%u",
			index, static_cast<unsigned long long>(count), host_bytes, selector, maximum ? 1u : 0u);
#endif
#else
	(void)index;
	(void)host_bytes;
	(void)selector;
	(void)maximum;
#endif
}

void mVURecordSharedMaxMinI(u32 index, u32 host_bytes, bool maximum)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrMaxMinIInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_maxmin_i=%llu last_body_bytes=%u maximum=%u",
			index, static_cast<unsigned long long>(count), host_bytes, maximum ? 1u : 0u);
#endif
#else
	(void)index;
	(void)host_bytes;
	(void)maximum;
#endif
}

void mVURecordSharedClip(u32 index, u32 host_bytes)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (index >= 2) return;
	const u64 count = s_vuSharedIrClipInstructions[index].fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
	if ((count & (count - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "VUIR", "core=%u compiled_clip=%llu last_body_bytes=%u",
			index, static_cast<unsigned long long>(count), host_bytes);
#endif
#else
	(void)index;
	(void)host_bytes;
#endif
}

//------------------------------------------------------------------
// Micro VU - Main Functions
//------------------------------------------------------------------

// Only run this once per VU! ;)
void mVUinit(microVU& mVU, uint vuIndex)
{
	std::memset(&mVU.prog, 0, sizeof(mVU.prog));

	mVU.index        =  vuIndex;
	mVU.cop2         =  0;
	mVU.vuMemSize    = (mVU.index ? 0x4000 : 0x1000);
	mVU.microMemSize = (mVU.index ? 0x4000 : 0x1000);
	mVU.progSize     = (mVU.index ? 0x4000 : 0x1000) / 4;
	mVU.progMemMask  =  mVU.progSize-1;
	mVU.cache        = vuIndex ? SysMemory::GetVU1Rec() : SysMemory::GetVU0Rec();
	mVU.prog.x86end  = (vuIndex ? SysMemory::GetVU1RecEnd() : SysMemory::GetVU0RecEnd()) - (mVUcacheSafeZone * _1mb);

	mVU.regAlloc.reset(new microRegAlloc(mVU.index));
}

// Resets Rec Data
void mVUreset(microVU& mVU, bool resetReserve, bool vu1Idle)
{
	if (THREAD_VU1 && !vu1Idle)
	{
		DevCon.Warning("mVU Reset");
		// If MTVU is toggled on during gameplay we need to flush the running VU1 program, else it gets in a mess
		if (VU0.VI[REG_VPU_STAT].UL & 0x100)
		{
			CpuVU1->Execute(vu1RunCycles);
		}
		VU0.VI[REG_VPU_STAT].UL &= ~0x100;
	}
	// A pending program can still execute during the MTVU-toggle drain above.
	// Keep its region nodes and bail targets alive until that execution ends.
	mvu_aot::Reset(mVU);
	// Snapshot the immutable baseline episodes before the cache is overwritten.
	mVUProgCache::SaveAllPrograms(mVU);
	mVUPersist::SyncRecordingFromConfig(EmuConfig.Cpu.Recompiler.EnableVUAot || EmuConfig.Cpu.Recompiler.EnableVUProgramCache);
	if (!mVUPersist::IsRecordingEnabled())
		mVUProgCache::Close(mVU);
	u8* const old_start = mVU.prog.x86start;
	u8* const old_high_water = mVU.prog.x86ptr;
	const u64 discarded_host_bytes = (old_start && old_high_water > old_start) ?
		static_cast<u64>(old_high_water - old_start) : 0;
	JitProfiler::RecordCodeCacheReset(mVU.index ? 3 : 2, discarded_host_bytes);

    oakSetAsmPtr(mVU.cache, mVU.index ? HostMemoryMap::mVU1recSize : HostMemoryMap::mVU0recSize);
    oakStartBlock();
    ////
	mVUdispatcherAB(mVU);
	mVUdispatcherCD(mVU);
	mVUGenerateWaitMTVU(mVU);
	mVUGenerateCopyPipelineState(mVU);
	mVUGenerateBudgetExitStub(mVU);
	mVUGenerateCompareState(mVU);
    ////
    mVU.prog.x86start = oakEndBlock();

	mVU.regs().nextBlockCycles = 0;
	memset(&mVU.prog.lpState, 0, sizeof(mVU.prog.lpState));
	mVU.divFlag = 0; // (no divide is under way in the state above)

	// Program Variables
	mVU.prog.cleared  =  1;
	mVU.prog.isSame   = -1;
	mVU.prog.cur      = NULL;
	mVU.prog.total    =  0;
	mVU.prog.curFrame =  0;
	mVU.prog.clearQuick();

	// Setup Dynarec Cache Limits for Each Program
//	mVU.prog.x86start = xGetAlignedCallTarget();
	mVU.prog.x86ptr   = mVU.prog.x86start;
	SysMemory::DiscardCodeCachePages(mVU.prog.x86ptr, old_high_water);

	// Program objects have one owner regardless of how many start-PC lists
	// reference them. Drifted programs are no longer hash-addressable, but stay
	// alive until reset because quick/list entries may still use their ranges.
	for (auto& entry : mVU.contentPrograms)
		mVUdeleteProg(mVU, entry.second);
	mVU.contentPrograms.clear();
	for (microProgram*& prog : mVU.orphanedPrograms)
		mVUdeleteProg(mVU, prog);
	mVU.orphanedPrograms.clear();

    u32 i, e = (mVU.progSize >> 1); // mVU.progSize / 2
	for ( i = 0; i < e; ++i)
	{
		if (!mVU.prog.prog[i])
		{
			mVU.prog.prog[i] = new std::deque<microProgram*>();
			continue;
		}
		mVU.prog.prog[i]->clear();
	}
	mVUProgCache::Rekey(mVU);
	mVUProgCache::Init(mVU);
}

// Free Allocated Resources
void mVUclose(microVU& mVU)
{
	mvu_aot::Reset(mVU);
	mVUProgCache::SaveAllPrograms(mVU);
	mVUProgCache::Close(mVU);
	for (auto& entry : mVU.contentPrograms)
		mVUdeleteProg(mVU, entry.second);
	mVU.contentPrograms.clear();
	for (microProgram*& prog : mVU.orphanedPrograms)
		mVUdeleteProg(mVU, prog);
	mVU.orphanedPrograms.clear();
	mVU.prog.clearQuick();

	// Per-PC lists are non-owning shells.
    u32 i, e = (mVU.progSize >> 1); // mVU.progSize / 2
	for (i = 0; i < e; ++i)
	{
		if (!mVU.prog.prog[i])
			continue;
		safe_delete(mVU.prog.prog[i]);
	}
}

static __fi bool mVUProgRangesOverlap(const microProgram* prog, u32 addr, u32 size)
{
	// Unknown coverage must be invalidated conservatively. A quick-cached
	// program should always have at least one range, but stale code is much
	// worse than an unnecessary cache miss if that invariant is ever broken.
	if (!prog || !prog->ranges || prog->ranges->empty())
		return true;

	const u64 write_start = addr;
	const u64 write_end = write_start + size;
	for (const microRange& range : *prog->ranges)
	{
		if (range.start < 0 || range.end <= range.start)
			return true;
		const u64 range_start = static_cast<u32>(range.start);
		const u64 range_end = static_cast<u32>(range.end);
		if (range_start < write_end && write_start < range_end)
			return true;
	}
	return false;
}

// Clears Block Data in specified range
__fi void mVUclear(mV, u32 addr, u32 size)
{
	++mVU.microMemWriteGeneration;

	if (doWholeProgCompare)
	{
		if (!mVU.prog.cleared)
		{
			mVU.prog.cleared = 1;
			std::memset(&mVU.prog.lpState, 0, sizeof(mVU.prog.lpState));
			mVU.prog.clearQuick();
		}
		return;
	}

	// Partial-program mode only invalidates entries whose compiled code can
	// observe the write. Unrelated boot/menu/gameplay programs remain on the
	// quick path instead of forcing another walk through an ever-growing list.
	microProgManager& programs = mVU.prog;
	u32 active_count = programs.activeQuickCount;
	for (u32 i = 0; i < active_count;)
	{
		microProgramQuick& quick = programs.quick[programs.activeQuick[i]];
		pxAssert(quick.prog);
		if (mVUProgRangesOverlap(quick.prog, addr, size))
		{
			quick.prog = nullptr;
			// Slot order has no execution meaning. Recheck the swapped entry.
			programs.activeQuick[i] = programs.activeQuick[--active_count];
		}
		else
			++i;
	}
	programs.activeQuickCount = active_count;

	// lpState is a carried entry-search key and becomes invalid after every
	// micro-memory write, including writes disjoint from cached code. Do not set
	// cleared here: surviving quick entries do not pass through mVUsearchProg(),
	// so the full-invalidation latch would remain stale on that path.
	std::memset(&programs.lpState, 0, sizeof(programs.lpState));
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" __attribute__((noinline)) void EmuCoreXOracleClearVUQuick(microVU* mVU, u32 addr, u32 size)
{
	mVUclear(*mVU, addr, size);
}

extern "C" void EmuCoreXOracleSetVUQuick(microVU* mVU, u32 slot, microProgram* prog)
{
	mVU->prog.cacheQuick(slot, prog);
}

extern "C" void EmuCoreXOracleResetVUQuick(microVU* mVU)
{
	mVU->prog.clearQuick();
}

extern "C" const void* EmuCoreXOracleGetVUQuick(u32 index, u32 start_pc)
{
	return (index ? microVU1 : microVU0).prog.quick[start_pc >> 3].prog;
}
#include "microVU_QuickCacheTests-arm64.inl"
#endif

//------------------------------------------------------------------
// Micro VU - Private Functions
//------------------------------------------------------------------

// Deletes a program
__ri void mVUdeleteProg(microVU& mVU, microProgram*& prog)
{
	mVUPersist::OnProgramDeleted(*prog);
    u32 i, e = (mVU.progSize >> 1); // mVU.progSize / 2
	for (i = 0; i < e; ++i)
	{
		safe_delete(prog->block[i]);
	}
	safe_delete(prog->ranges);
	safe_aligned_free(prog);
}

static __fi MvuContentKey mVUcomputeContentKey(const microVU& mVU, u32 startPC)
{
	const XXH128_hash_t hash = XXH3_128bits(mVU.regs().Micro, mVU.microMemSize);
	return {hash.low64, hash.high64, startPC};
}

static __fi void mVUcontentMapInsert(microVU& mVU, microProgram* prog)
{
	[[maybe_unused]] const bool inserted = mVU.contentPrograms.emplace(prog->contentKey, prog).second;
	pxAssert(inserted);
}

static __fi void mVUlistPushUnique(microProgramList* list, microProgram* prog)
{
	for (microProgram* existing : *list)
	{
		if (existing == prog)
			return;
	}
	list->push_front(prog);
}

// Creates a new Micro Program
__ri microProgram* mVUcreateProg(microVU& mVU, int startPC, const MvuContentKey& contentKey)
{
	mvu_aot::ObserveImage(mVU);
	auto* prog = (microProgram*)_aligned_malloc(sizeof(microProgram), 64);
	memset(prog, 0, sizeof(microProgram));
	prog->idx = mVU.prog.total++;
	prog->ranges = new std::deque<microRange>();
	prog->startPC = startPC;
	if(doWholeProgCompare)
		mVUcacheProg(mVU, *prog); // Cache Micro Program
	prog->contentKey = contentKey;
	prog->contentWriteGeneration = mVU.microMemWriteGeneration;
	prog->contentKeyValid = true;
	mVUcontentMapInsert(mVU, prog);
	return prog;
}

static __fi void mVUcontentMapRefreshOrEvict(microVU& mVU, microProgram& prog, const MvuContentKey& liveKey)
{
	auto it = mVU.contentPrograms.find(prog.contentKey);
	if (it != mVU.contentPrograms.end() && it->second == &prog)
	{
		mVU.contentPrograms.erase(it);

		const bool inserted = mVU.contentPrograms.emplace(liveKey, &prog).second;
		if (inserted)
		{
			prog.contentKey = liveKey;
			prog.contentWriteGeneration = mVU.microMemWriteGeneration;
			return;
		}

		// Another program already owns this exact full-memory image. Existing
		// per-PC lists may still reference this range-specialized variant.
		mVU.orphanedPrograms.push_back(&prog);
	}
	else
	{
		pxAssert(false);
	}
	prog.contentKeyValid = false;
}

// Caches Micro Program
__ri void mVUcacheProg(microVU& mVU, microProgram& prog)
{
	if (!doWholeProgCompare)
	{
		auto cmpOffset = [&](void* x) { return (u8*)x + mVUrange.start; };
		memcpy(cmpOffset(prog.data), cmpOffset(mVU.regs().Micro), (mVUrange.end - mVUrange.start));
	}
	else
	{
		if (!mVU.index)
			memcpy(prog.data, mVU.regs().Micro, 0x1000);
		else
			memcpy(prog.data, mVU.regs().Micro, 0x4000);
	}

	// A program can survive a write outside its compiled ranges. If it later
	// expands into the modified area, its cached ranges no longer represent the
	// full-memory image under which it was indexed. Remove that mixed instance
	// from hash lookup while keeping existing range/list references alive.
	if (prog.contentKeyValid && prog.contentWriteGeneration != mVU.microMemWriteGeneration)
	{
		const MvuContentKey liveKey = mVUcomputeContentKey(mVU, prog.startPC);
		if (!(liveKey == prog.contentKey))
			mVUcontentMapRefreshOrEvict(mVU, prog, liveKey);
		else
			prog.contentWriteGeneration = mVU.microMemWriteGeneration;
	}
}

// Generate Hash for partial program based on compiled ranges...
u64 mVUrangesHash(microVU& mVU, microProgram& prog)
{
	union
	{
		u64 v64;
		u32 v32[2];
	} hash = {0};

	std::deque<microRange>::const_iterator it(prog.ranges->begin());
    int i, s, e;
	for (; it != prog.ranges->end(); ++it)
	{
		if ((it[0].start < 0) || (it[0].end < 0))
		{
			DevCon.Error("microVU%d: Negative Range![%d][%d]", mVU.index, it[0].start, it[0].end);
		}
        s = it[0].start >> 2; // it[0].start / 4
        e = it[0].end >> 2;   // it[0].end / 4
		for (i = s; i < e; ++i)
		{
			hash.v32[0] -= prog.data[i];
			hash.v32[1] ^= prog.data[i];
		}
	}
	return hash.v64;
}

// Prints the ratio of unique programs to total programs
void mVUprintUniqueRatio(microVU& mVU)
{
	std::vector<u64> v;
    u32 pc, e = mProgSize >> 1; // mProgSize / 2
	for (pc = 0; pc < e; ++pc)
	{
		microProgramList* list = mVU.prog.prog[pc];
		if (!list)
			continue;
		auto it(list->begin());
		for (; it != list->end(); ++it)
		{
			v.push_back(mVUrangesHash(mVU, *it[0]));
		}
	}
	u32 total = v.size();
	sortVector(v);
	makeUnique(v);
	if (!total)
		return;
}

// Compare Cached microProgram to mVU.regs().Micro
__fi bool mVUcmpProg(microVU& mVU, microProgram& prog)
{
	if (doWholeProgCompare)
	{
		if (memcmp((u8*)prog.data, mVU.regs().Micro, mVU.microMemSize))
			return false;
	}
	else
	{
		for (const auto& range : *prog.ranges)
		{
#if defined(ECX_DEVBUILD) || defined(_DEBUG)
			if ((range.start < 0) || (range.end < 0))
				DevCon.Error("microVU%d: Negative Range![%d][%d]", mVU.index, range.start, range.end);
#endif
			auto cmpOffset = [&](void* x) { return (u8*)x + range.start; };

			if (memcmp(cmpOffset(prog.data), cmpOffset(mVU.regs().Micro), (range.end - range.start)))
				return false;
		}
	}
	mVU.prog.cleared = 0;
	mVU.prog.cur = &prog;
	mVU.prog.isSame = doWholeProgCompare ? 1 : -1;
	return true;
}

// Searches for Cached Micro Program and sets prog.cur to it (returns entry-point to program)
_mVUt __fi void* mVUsearchProg(u32 startPC, uptr pState)
{
	microVU& mVU = mVUx;

    u32 start_pc_8 = startPC >> 3; // startPC / 8
    u32 regs_start_pc_8 = mVU.regs().start_pc >> 3; // mVU.regs().start_pc / 8

	microProgramQuick& quick = mVU.prog.quick[regs_start_pc_8];
	microProgramList*  list  = mVU.prog.prog [regs_start_pc_8];

	if (!quick.prog) // If null, we need to search for new program
	{
		// Walk the per-PC MRU list first: mVUcmpProg's range memcmp is cheap and
		// early-exits, so the common re-entry case resolves without hashing the
		// whole micro memory (4/16 KB per miss, thousands of misses per frame).
		auto it(list->begin());
		for (; it != list->end(); ++it)
		{
			bool b = mVUcmpProg(mVU, *it[0]);

			if (b)
			{
				microBlockManager* block = it[0]->block[start_pc_8];
				mVU.prog.cacheQuick(regs_start_pc_8, it[0]);
				list->erase(it);
				list->push_front(quick.prog);

				// Sanity check, in case for some reason the program compilation aborted half way through (JALR for example)
				if (block == nullptr)
				{
					void* entryPoint = mVUblockFetch(mVU, startPC, pState);
					return entryPoint;
				}
				return mVUentryGet(mVU, block, startPC, pState);
			}
		}

		// Deque miss - only now pay the whole-microMem hash. An exact full-memory
		// and entry-PC hit is O(1) and always safe. Keeping entry PCs separate
		// preserves microVU's indirect-jump partitioning and prevents one giant
		// program from being invalidated by every upload.
		const MvuContentKey liveKey = mVUcomputeContentKey(mVU, regs_start_pc_8);
		auto contentIt = mVU.contentPrograms.find(liveKey);
		if (contentIt != mVU.contentPrograms.end())
		{
			microProgram* shared = contentIt->second;
			mVUlistPushUnique(list, shared);
			mVU.prog.cleared = 0;
			mVU.prog.isSame = 1;
			mVU.prog.cur = shared;
			mVU.prog.cacheQuick(regs_start_pc_8, shared);
			microBlockManager* block = shared->block[start_pc_8];
			if (block == nullptr)
				return mVUblockFetch(mVU, startPC, pState);
			return mVUentryGet(mVU, block, startPC, pState);
		}

		// If cleared and program not found, make a new program instance
		if (microProgram* restored = mVUProgCache::TryLoadProgram(mVU, liveKey))
		{
			mVUlistPushUnique(list, restored);
			mVU.prog.cleared = 0;
			mVU.prog.isSame = 1;
			mVU.prog.cur = restored;
			mVU.prog.cacheQuick(regs_start_pc_8, restored);
			microBlockManager* block = restored->block[start_pc_8];
			return block ? mVUentryGet(mVU, block, startPC, pState) : mVUblockFetch(mVU, startPC, pState);
		}
		mVU.prog.cleared = 0;
		mVU.prog.isSame  = 1;
		mVU.prog.cur     = mVUcreateProg(mVU, regs_start_pc_8, liveKey);
		void* entryPoint = mVUblockFetch(mVU,  startPC, pState);
		mVU.prog.cacheQuick(regs_start_pc_8, mVU.prog.cur);
		list->push_front(mVU.prog.cur);
		//mVUprintUniqueRatio(mVU);
		return entryPoint;
	}

	// If list.quick, then we've already found and recompiled the program ;)
	mVU.prog.isSame = -1;
	mVU.prog.cur = quick.prog;
	// Because the VU's can now run in sections and not whole programs at once
	// we need to resolve the current block so it gets the right program back
	microBlockManager* block = mVU.prog.cur->block[start_pc_8];

	// Sanity check, in case for some reason the program compilation aborted half way through
	if (block == nullptr)
	{
		void* entryPoint = mVUblockFetch(mVU, startPC, pState);
		return entryPoint;
	}
	return mVUentryGet(mVU, block, startPC, pState);
}

#include "arm64/vuaot/microVU_VuAotRuntime-arm64.inl"
#include "microVU_Persist-arm64.inl"
#include "microVU_ProgCache-arm64.inl"

//------------------------------------------------------------------
// recMicroVU0 / recMicroVU1
//------------------------------------------------------------------

recMicroVU0 CpuMicroVU0;
recMicroVU1 CpuMicroVU1;

recMicroVU0::recMicroVU0() { m_Idx = 0; IsInterpreter = false; }
recMicroVU1::recMicroVU1() { m_Idx = 1; IsInterpreter = false; }

void recMicroVU0::Reserve()
{
	mVUinit(microVU0, 0);
}
void recMicroVU1::Reserve()
{
	mVUinit(microVU1, 1);
	vu1Thread.Open();
}

void recMicroVU0::Shutdown()
{
	mVUclose(microVU0);
}
void recMicroVU1::Shutdown()
{
	if (vu1Thread.IsOpen())
		vu1Thread.WaitVU();
	mVUclose(microVU1);
}

void recMicroVU0::Reset()
{
	mVUreset(microVU0, true);
}

void recMicroVU0::Step()
{
}

void recMicroVU1::Reset()
{
	vu1Thread.WaitVU();
	vu1Thread.Get_MTVUChanges();
	mVUreset(microVU1, true);
}

static void mVUSelectInterpreter(microVU& mVU, u32 startPC)
{
	VURegs& vu = mVU.regs();
	// A resumed program keeps its interpreter pipeline even if the policy
	// changed while it was suspended. Only a completed program can hand off.
	if (vu.flags & VUFLAG_INTERPRETER)
		return;
	const u32 core = mVU.index ? OpcodeFamilies::CORE_VU1 : OpcodeFamilies::CORE_VU0;
	if (!OpcodeFamilies::g_familyMask[core])
		return; // Avoid the scanner's work buffers on the normal JIT path.
#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
	extern bool EmuCoreXOracleAllowVU1Fallback(u32 startPC);
	if (mVU.index && !EmuCoreXOracleAllowVU1Fallback(startPC))
		return;
#endif
	if (!OpcodeFamilies::VURegionShouldInterpret(core,
		startPC, mVU.microMemSize, mVU.progMemMask, reinterpret_cast<const u32*>(vu.Micro)))
		return;
	vu.flags |= VUFLAG_INTERPRETER;
	vu.macflag = vu.VI[REG_MAC_FLAG].UL;
	vu.statusflag = vu.VI[REG_STATUS_FLAG].UL;
	vu.clipflag = vu.VI[REG_CLIP_FLAG].UL;
	vu.q.UL = vu.VI[REG_Q].UL;
	vu.p.UL = vu.VI[REG_P].UL;
	vu.branch = vu.ebit = 0;
	vu.takedelaybranch = false;
	vu.fdiv = {};
	vu.efu = {};
	if (mVU.index)
		CpuIntVU1.Reset();
	else
		CpuIntVU0.Reset();
}

static void mVUExecuteInterpreter(microVU& mVU, u32 cycles)
{
	VURegs& vu = mVU.regs();
	// Execute owns TPC conversion, FPCR and cycle accounting. Do not enter
	// the generated dispatcher or call mVUcleanUp on this path.
	if (mVU.index)
		CpuIntVU1.Execute(cycles);
	else
		CpuIntVU0.Execute(cycles);
	if (!(VU0.VI[REG_VPU_STAT].UL & (mVU.index ? 0x100 : 1)))
	{
		vu.flags &= ~VUFLAG_INTERPRETER;
		// Both engines have drained their pipelines at E. Publish the final
		// architectural flags to all JIT instances for the next program.
		const u32 status = vu.VI[REG_STATUS_FLAG].UL;
		const u32 microStatus = VUDenormalizeStatus(status);
		std::fill_n(vu.micro_statusflags, 4, microStatus);
		std::fill_n(vu.micro_macflags, 4, vu.VI[REG_MAC_FLAG].UL);
		std::fill_n(vu.micro_clipflags, 4, vu.VI[REG_CLIP_FLAG].UL);
		vu.pending_q = vu.VI[REG_Q].UL;
		vu.pending_p = vu.VI[REG_P].UL;
		std::memset(&mVU.prog.lpState, 0, sizeof(mVU.prog.lpState));
	}
}

void recMicroVU0::SetStartPC(u32 startPC)
{
	VU0.start_pc = startPC;
	mVUSelectInterpreter(microVU0, startPC);
}

void recMicroVU0::Execute(u32 cycles)
{
	VU0.flags &= ~VUFLAG_MFLAGSET;

	if (!(VU0.VI[REG_VPU_STAT].UL & 1))
		return;
	if (VU0.flags & VUFLAG_INTERPRETER)
	{
		mVUExecuteInterpreter(microVU0, cycles);
		return;
	}

	VU0.VI[REG_TPC].UL <<= 3;

	((mVUrecCall)microVU0.startFunct)(VU0.VI[REG_TPC].UL, cycles);
	VU0.VI[REG_TPC].UL >>= 3;
	if (microVU0.regs().flags & 0x4)
	{
		microVU0.regs().flags &= ~0x4;
		hwIntcIrq(6);
	}
}

void recMicroVU1::SetStartPC(u32 startPC)
{
	mvu_aot::BeforeProgram(microVU1);
	VU1.start_pc = startPC;
	mVUSelectInterpreter(microVU1, startPC);
}

void recMicroVU1::Step()
{
}

void recMicroVU1::Execute(u32 cycles)
{

	if (!THREAD_VU1)
	{
		if (!(VU0.VI[REG_VPU_STAT].UL & 0x100))
			return;
	}
	if (VU1.flags & VUFLAG_INTERPRETER)
	{
		pxAssert(!THREAD_VU1);
		mVUExecuteInterpreter(microVU1, cycles);
		return;
	}
	VU1.VI[REG_TPC].UL <<= 3;
	((mVUrecCall)microVU1.startFunct)(VU1.VI[REG_TPC].UL, cycles);
	VU1.VI[REG_TPC].UL >>= 3;
	if (microVU1.regs().flags & 0x4 && !THREAD_VU1)
	{
		microVU1.regs().flags &= ~0x4;
		hwIntcIrq(7);
	}
}

void recMicroVU0::Clear(u32 addr, u32 size)
{
	mVUclear(microVU0, addr, size);
}
void recMicroVU1::Clear(u32 addr, u32 size)
{
	mVUclear(microVU1, addr, size);
}

void recMicroVU1::ResumeXGkick()
{
	if (!(VU0.VI[REG_VPU_STAT].UL & 0x100))
		return;
	((mVUrecCallXG)microVU1.startFunctXG)();
}

bool SaveStateBase::vuJITFreeze()
{
	if (IsSaving())
		vu1Thread.WaitVU();

	Freeze(microVU0.prog.lpState);
	Freeze(microVU1.prog.lpState);
	return IsOkay();
}

static void VU_JitGetBlockProfiles(int vuIndex, std::vector<JitBlockProfile>& outBlocks)
{
	microVU& mVU = (vuIndex == 0) ? microVU0 : microVU1;
	std::unordered_set<microProgram*> visited_programs;
	for (int i = 0; i < mProgSizeHalf; i++)
	{
		microProgramList* programs = mVU.prog.prog[i];
		if (!programs) continue;

		for (microProgram* prog : *programs)
		{
			if (!prog || !visited_programs.insert(prog).second)
				continue;

			for (int j = 0; j < mProgSizeHalf; j++)
			{
				microBlockManager* mgr = prog->block[j];
				if (!mgr) continue;

				u32 variant_index = 0;
				auto traverseList = [&](microBlockLink* listHead, bool exact_list) {
					for (microBlockLink* link = listHead; link != nullptr; link = link->next)
					{
						microBlock& b = link->block;
						JitBlockProfile p;
						p.startpc = j * 8;
						p.size = b.guest_size;
						p.host_size = b.host_size;
						p.execution_count = b.execution_count;
						p.type = (vuIndex == 0) ? 2 : 3; // VU0 or VU1
						p.state_hash = b.pState.quick64[0];
						p.variant_index = variant_index++;
						p.flags = static_cast<u32>(b.pState.needExactMatch) |
						          (static_cast<u32>(b.pState.blockType) << 8) |
						          (exact_list ? (1u << 16) : 0u) |
						          (static_cast<u32>(b.pState.vi15v) << 17);
						outBlocks.push_back(p);
					}
				};
				traverseList(mgr->getQBlockList(), false);
				traverseList(mgr->getFBlockList(), true);
			}
		}
	}
}

void VU0_JitGetBlockProfiles(std::vector<JitBlockProfile>& outBlocks)
{
	VU_JitGetBlockProfiles(0, outBlocks);
}

void VU1_JitGetBlockProfiles(std::vector<JitBlockProfile>& outBlocks)
{
	VU_JitGetBlockProfiles(1, outBlocks);
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
extern "C" void EmuCoreXOracleTestLazyJumpCache(void (*check)(bool, const char*))
{
	bool ok = (sizeof(microJumpCache) == 16u && kMicroJumpCacheEntries * sizeof(microJumpCache) == 32768u);
	microJumpCache* jc = mVUAllocJumpCache();
	ok &= (jc != nullptr);
	if (jc)
	{
		for (size_t i = 0; i < kMicroJumpCacheEntries; ++i)
			if (jc[i].prog != nullptr || jc[i].x86ptrStart != nullptr) { ok = false; break; }

		const size_t probes[] = {0u, 511u, 1024u, 2047u};
		for (size_t p : probes)
		{
			jc[p].prog = reinterpret_cast<microProgram*>(0x1000u + p);
			jc[p].x86ptrStart = reinterpret_cast<void*>(0x2000u + p);
		}
		for (size_t p : probes)
		{
			if (jc[p].prog != reinterpret_cast<microProgram*>(0x1000u + p) ||
				jc[p].x86ptrStart != reinterpret_cast<void*>(0x2000u + p))
				ok = false;
			if (p > 0 && (jc[p - 1].prog != nullptr || jc[p - 1].x86ptrStart != nullptr))
				ok = false;
			if (p + 1 < kMicroJumpCacheEntries && (jc[p + 1].prog != nullptr || jc[p + 1].x86ptrStart != nullptr))
				ok = false;
		}
		mVUFreeJumpCache(jc);
		ok &= (jc == nullptr);
	}
	mVUFreeJumpCache(jc);
	check(ok, "vu-wave2b-opt VU-5 lazy microJumpCache zero-init and sparse isolation");

	bool stress_ok = true;
	for (u32 iter = 0; iter < 128; ++iter)
	{
		microJumpCache* tmp = mVUAllocJumpCache();
		if (!tmp) { stress_ok = false; break; }
		const size_t idx = (iter * 19u) & (kMicroJumpCacheEntries - 1u);
		tmp[idx].x86ptrStart = reinterpret_cast<void*>(static_cast<uintptr_t>(0x3000u + iter));
		if (tmp[idx].x86ptrStart != reinterpret_cast<void*>(static_cast<uintptr_t>(0x3000u + iter)))
			stress_ok = false;
		mVUFreeJumpCache(tmp);
		if (tmp != nullptr) { stress_ok = false; break; }
	}
	check(stress_ok, "vu-wave2b-opt VU-5 128 alloc/touch/free cycles");
}

extern "C" bool EmuCoreXOracleVuAotHasPublishedJobs1()
{
	return mvu_aot::HasPublishedJobs(microVU1);
}

extern "C" void EmuCoreXOracleVuAotReset1()
{
	mvu_aot::Reset(microVU1);
}
#endif
