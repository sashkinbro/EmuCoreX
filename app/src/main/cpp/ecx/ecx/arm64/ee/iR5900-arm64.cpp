// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "IopThread/IopThreadVm.h"
#include "CDVD/CDVD.h"
#include "DebugTools/Breakpoints.h"
#include "Elfheader.h"
#include "GS.h"
#include "Memory.h"
#include "Patch.h"
#include "R3000A.h"
#include "R5900OpcodeTables.h"
#include "OpcodeFamilies.h"
#include "VMManager.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "vtlb.h"
#include "arm64/ee/BaseblockEx-arm64.h"
#include "arm64/ee/EeBlockList-arm64.h"
#include "arm64/ee/iR5900-arm64.h"
#include "arm64/ee/iFPU-arm64.h"
#include "arm64/ee/EeWaitLoop.h"
#include "arm64/ee/iR5900Analysis-arm64.h"
#include "arm64/ee/EeIrLifter-arm64.h"
#include "arm64/ee/EeIrLower-arm64.h"
#include "JitProfiler.h"
#include "HangTrace.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include <unordered_map>
#include <vector>
#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "common/AlignedMalloc.h"
#include "common/HostSys.h"
#include "common/FastJmp.h"
#include "common/HeapArray.h"
#include "common/Perf.h"
#include "arm64/vu/microVU_Misc-arm64.h"

// Only for MOVQ workaround.

using namespace R5900;

static bool eeRecNeedsReset = false;
static bool eeCpuExecuting = false;
static bool eeRecExitRequested = false;

#define PC_GETBLOCK(x) PC_GETBLOCK_(x, recLUT)

u32 maxrecmem = 0;
alignas(16) static uptr recLUT[_64kb];
alignas(16) static u32 hwLUT[_64kb];

static __fi u32 HWADDR(u32 mem) { return hwLUT[mem >> 16] + mem; }

void* recGuestCode(u32 guest_pc) { return vtlb_GetPhyPtr(HWADDR(guest_pc) & 0x1fffffff); }
// Every PSM() in this file reads the code being compiled.
#undef PSM
#define PSM(mem) recGuestCode(mem)

u32 s_nBlockCycles = 0; // cycles of current block recompiling
bool s_nBlockInterlocked = false; // Block is VU0 interlocked
u32 pc; // recompiler pc
int g_branch; // set for branch
alignas(16) GPR_reg64 g_cpuConstRegs[32] = {};
u32 g_cpuHasConstReg = 0, g_cpuFlushedConstReg = 0;
bool g_cpuFlushedPC, g_cpuFlushedCode, g_recompilingDelaySlot, g_maySignalException;

eeProfiler EE::Profiler;

////////////////////////////////////////////////////////////////
// Static Private Variables - R5900 Dynarec

#define ARM64_RECOMPILER

static DynamicHeapArray<u8, 4096> recRAMCopy;
static DynamicHeapArray<u8, 4096> recLutReserve_RAM;
static size_t recLutSize;
static bool extraRam;
// Monotonic production compile counts; the self-test accessor reads snapshots
// so each oracle case can assert exact per-form deltas.
static u64 s_cop1_mfc1_compiles = 0;
static u64 s_cop1_mtc1_compiles = 0;
static u64 s_cop1_cfc1_compiles = 0;
static u64 s_cop1_ctc1_compiles = 0;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u64 s_cop1_mov_s_compiles = 0;
static u64 s_cop1_unary_compiles = 0;
static u64 s_cop1_max_s_compiles = 0, s_cop1_min_s_compiles = 0;
static u64 s_direct_scalar_store_compiles = 0;
static u64 s_direct_scalar_load_compiles = 0;
static u64 s_cop1_bc1_compiles = 0;
#endif

static BASEBLOCK* recRAM = nullptr; // and the ptr to the blocks here
static BASEBLOCK* recROM = nullptr; // and here
static BASEBLOCK* recROM1 = nullptr; // also here
static BASEBLOCK* recROM2 = nullptr; // also here

static BaseBlocks recBlocks;
static u8* recPtr = nullptr;
// SL-10: 1 MiB slabs inside EErecSize (64 MiB). Hot code grows up from the slab's start; cold exit
// stubs go into chunks taken from its end when needed, so the split follows what games emit.
// Everything in a slab is < 1 MiB apart, so CBZ/CBNZ/B.cond (+/-1 MiB) from any hot site reach any
// cold stub of the slab in a single instruction. s_hotLimit is the start of the lowest cold chunk.
static constexpr size_t kEeSlabSize = 1024 * 1024;
static constexpr size_t kEeColdChunkSize = 80 * 1024;
// Room for a block to start. A longer one moves on by itself (recAbandonBlockCompile), so this
// only has to hold a manual-page check with its literals (up to ~8.5 KiB) and one compile step.
static constexpr size_t kEeHotBlockReserve = 32 * 1024;
static constexpr size_t kEeColdBlockReserve = 16 * 1024;
// Room the compile loop wants before each step. One step emits at most one instruction and
// its delay slot for both branch directions, each with a full register flush and block exit.
// That is a few KiB; long blocks are bounded by checking before every step, not by this value.
static constexpr size_t kEeCompileStepReserve = 16 * 1024;
static constexpr size_t kEeThunkReserve = _4kb;
static_assert(kEeHotBlockReserve >= kEeCompileStepReserve + 12 * 1024);
static u8* s_slabBase = nullptr;
static u8* s_hotLimit = nullptr;
static u8* s_coldPtr = nullptr;
static u8* s_coldLimit = nullptr;
static u8* s_eeRecHighWater = nullptr;
// Tail of the cache behind the last whole slab. Fastmem thunks go here when the last slab is
// full and the pending reset cannot run yet, because only a block compile can perform it.
static u8* s_thunkSpillPtr = nullptr;
static bool s_thunkInSpill = false;
// A block that did not fit even an empty slab: its next compile stops at s_oversizedBlockEnd.
static u32 s_oversizedBlockPc = 0;
static u32 s_oversizedBlockEnd = 0;
// What the slabs hold, reported when the cache is reset. Updated only while compiling.
static u64 s_leftSlabsHotBytes = 0; // the current slab is not included
static u64 s_coldBytes = 0;
static u32 s_slabNumber = 0;
static u32 s_fullResets = 0;
EEINST* s_pInstCache = nullptr;
static u32 s_nInstCacheSize = 0;

static BASEBLOCK* s_pCurBlock = nullptr;
static BASEBLOCKEX* s_pCurBlockEx = nullptr;
u32 s_nEndBlock = 0; // what pc the current block ends
u32 s_branchTo;
static bool s_nBlockFF;

// SL-1: Loop-carried GPR residency for single-block self-loops (callee-saved X20-X23).
static constexpr int kMaxLoopPins = 4;
static constexpr u8 kLoopPinHostRegs[kMaxLoopPins] = {20, 21, 22, 23};
struct LoopPinEntry
{
	u8 guest;
	u8 host;
	bool written;
};
static LoopPinEntry s_loopPins[kMaxLoopPins + std::size(kEePins)] = {};
static int s_loopPinCount = 0;
static u32 s_loopPinGuestMask = 0;
static u32 s_loopStartPc = 0;
static u8* s_loopHeaderPtr = nullptr;
static u8* s_loopBackedgeSite = nullptr;
static u8* s_loopBackedgeStub = nullptr;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u64 s_oracleSelfLoopCompiledBlocks = 0;
static u64 s_oracleSelfLoopTotalPins = 0;
static u64 s_oracleSelfLoopBackedgesEmitted = 0;
#endif

bool _isLoopPinnedGPR(int gprreg)
{
	return gprreg > 0 && gprreg < 32 && (s_loopPinGuestMask & (1u << gprreg)) != 0;
}

static void recResetSelfLoopState()
{
	s_loopPinCount = 0;
	s_loopPinGuestMask = 0;
	s_loopStartPc = 0;
	s_loopHeaderPtr = nullptr;
	s_loopBackedgeSite = nullptr;
	s_loopBackedgeStub = nullptr;
}

// EE-7 / SL-03: Superblocks across forward conditional branches (BEQ/BNE/BLTZ/BGEZ/BLEZ/BGTZ)
// with out-of-line cold exit stubs emitted at the tail of each host block.
static constexpr int kMaxSuperblockSideExits = 4;
static constexpr u32 kMaxSuperblockInsts = 48;
// Each side exit stub is one compile step at most: a delay slot, a register flush and a block exit.
// A fresh chunk therefore holds the stubs of any block, whatever kEeColdBlockReserve assumes.
static constexpr int kMaxColdCodes = 32; // see recAddColdCode
static constexpr size_t kMaxColdCodeSize = 128;
static_assert(kMaxSuperblockSideExits * kEeCompileStepReserve + kMaxColdCodes * kMaxColdCodeSize <= kEeColdChunkSize);
static_assert(kMaxColdCodes * kMaxColdCodeSize < kEeColdBlockReserve);

struct SuperblockExitStub
{
	SuperblockPatchKind kind = SuperblockPatchKind::Cond;
	u8* branch_site = nullptr;
	oak::Cond cond = oak::Cond::AL;
	int reg_operand = -1;
	u32 branch_to = 0;
	u32 delay_pc = 0;
	bool need_delay_slot = false;
	_x86regs saved_x86regs[iREGCNT_GPR];
	_xmmregs saved_xmmregs[EE_XMM_COUNT];
	GPR_reg64 saved_const_regs[32];
	u32 saved_has_const = 0;
	u32 saved_flushed_const = 0;
	u32 saved_block_cycles = 0;
	EEINST* saved_inst_info = nullptr;
	bool saved_flushed_pc = false;
	bool saved_flushed_code = false;
};

static u32 s_sbGuardPcs[kMaxSuperblockSideExits] = {};
static int s_sbGuardCount = 0;
static bool s_sbEmittingColdStubs = false;
static SuperblockExitStub s_sbExitStubs[kMaxSuperblockSideExits];
static int s_sbExitStubCount = 0;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u64 s_oracleSbBlocks = 0;
static u64 s_oracleSbGuards = 0;
static u64 s_oracleSbColdStubs = 0;
static u64 s_oracleSbConstFallthroughs = 0;
static u64 s_oracleSbColdBlocks = 0;
static u64 s_oracleSbColdMinDisp = ~0ull;
static u64 s_oracleSbColdMaxDisp = 0;
static u64 s_oracleHotAbandons = 0;
static u64 s_oracleHotTruncations = 0;
static u64 s_oracleSlabOverruns = 0;
static u64 s_oracleThunkSpills = 0;
static u64 s_oracleMaxStepBytes = 0;
static u64 s_oracleMaxColdBytes = 0;
static bool s_oracleLastSlab = false;
static u32 s_oracleHotRoom = 0;
static u32 s_oracleSlabSize = 0;
#endif

static EeColdCode s_coldCodes[kMaxColdCodes];
static int s_coldCodeCount = 0;

// Short functions without a branch are compiled into the block that calls them, which then goes on behind the call. So the
// registers stay where they are, and there is no jump there and back with the return stack.
struct EeInline
{
	u32 call_pc;
	u32 target;
	u32 insts; // before the JR
};
static constexpr int kMaxInlines = 4;
static constexpr u32 kMaxInlineInsts = 24;
static EeInline s_inlines[kMaxInlines];
static int s_inlineCount = 0;
static int s_inlineCurrent = -1; // while its instructions are compiled
static u32 s_blockInsts = 0; // with those of the functions

// A block that ends with a J, a JAL or a BEQ of a register with itself goes on where that jumps to, up to the next branch, which ends it. So the registers stay
// where they are, and there is one way out and in less, with one look for events less. The code there gets a block of its own
// as well when something else jumps to it.
struct EeTail
{
	u32 jump_pc;
	u32 target;
	u32 insts; // with the branch and its delay slot, 0 for no tail
};
static constexpr u32 kMaxTailInsts = 24;
static EeTail s_tail = {};
static bool s_inTail = false; // while its instructions are compiled
static u8* s_tailReturnSite = nullptr; // the jump back behind the JAL
static u32 s_tailReturnPc = 0;

// A block that ends with a call: the code for the return comes right behind the call instruction, where the host comes back
// to, so there is no jump to it. All else that belongs to the call is cold code.
struct EeFollow
{
	u32 pc; // 0 for none
	u32 target; // of a JAL, 0 for a JALR
	const u8* again; // the call itself, after its events
	u8* call_site;
	u8 link; // the host register with the return address
	const void* unlinked; // where to go while `pc` has no code
};
static EeFollow s_follow = {};

// The code a block has taken from elsewhere: when that is cleared, the block has to go too. By the page of the function.
struct EeInlineUse
{
	u32 start, end;
	u32 user;
};
static std::unordered_map<u32, std::vector<EeInlineUse>> s_inlineUses;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static int s_oracleInline = 0; // 1: none, 2: a block stays when the function changes, 3: also behind stores, 4: a timer read by the last instruction of a function goes on behind the function
static u64 s_oracleInlined = 0;
extern "C" u64 EmuCoreXOracleSetInline(int rule)
{
	s_oracleInline = rule;
	return s_oracleInlined;
}
static u32 s_oracleTailInsts = kMaxTailInsts;
static u64 s_oracleTails = 0;
extern "C" u64 EmuCoreXOracleSetTailInsts(u32 most)
{
	s_oracleTailInsts = std::min(most, kMaxTailInsts);
	return s_oracleTails;
}
#endif

static void recResetSuperblockState()
{
	s_inlineCount = 0;
	s_inlineCurrent = -1;
	s_tail = {};
	s_inTail = false;
	s_tailReturnSite = nullptr;
	s_follow = {};
	s_sbGuardCount = 0;
	s_sbExitStubCount = 0;
	s_sbEmittingColdStubs = false;
	s_coldCodeCount = 0;
	R5900::Dynarec::OpcodeImpl::COP1::recFpuForgetCompare();
}

bool recHasColdRoom()
{
	return s_coldCodeCount < kMaxColdCodes;
}

void recAddColdCode(const EeColdCode& code)
{
	pxAssert(recHasColdRoom());
	s_coldCodes[s_coldCodeCount++] = code;
}

static void recEmitColdCodes()
{
	for (int i = 0; i < s_coldCodeCount; i++)
	{
		const EeColdCode code = s_coldCodes[i];
		u8* const start = oakGetCurrentCodePointer();
		oakPatchCondBranch(code.branch_site, start, code.cond, false);
		recBeginOaknutEmit();
		code.emit(code);
		recEndOaknutEmit();
		pxAssert(static_cast<size_t>(oakGetCurrentCodePointer() - start) <= kMaxColdCodeSize);
	}
	s_coldCodeCount = 0;
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u64 s_oracleLikelyGuards = 0;
extern "C" u64 EmuCoreXOracleGetLikelyGuards()
{
	return s_oracleLikelyGuards;
}
#else
static bool s_likelyGuards = true;
#endif

static bool recIsLikelyBranch(u32 code)
{
	const u32 op = code >> 26, rs = code >> 21 & 31, rt = code >> 16 & 31;
	return (op >= 20 && op <= 23) || (op == 1 && (rt & ~0x11u) == 2) || (op == 17 && rs == 8 && (rt == 2 || rt == 3));
}

// The exit of a likely branch is recorded: only that runs the delay slot.
void recSkipLikelySlot()
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleInline == 6)
	{
		recompileNextInstruction(true, false);
		return;
	}
	s_oracleLikelyGuards++;
#endif
	pc += 4;
	g_pCurInstInfo++;
}

bool recIsSuperblockGuardBranch(u32 branch_pc)
{
	if (s_sbEmittingColdStubs || s_sbGuardCount == 0)
		return false;
	for (int k = 0; k < s_sbGuardCount; ++k)
	{
		if (s_sbGuardPcs[k] == branch_pc)
			return true;
	}
	return false;
}

void recRecordSuperblockSideExit(SuperblockPatchKind kind, u8* branch_site, oak::Cond cond,
	int reg_operand, u32 branch_to, bool need_delay_slot)
{
	pxAssert(s_sbExitStubCount < kMaxSuperblockSideExits);
	SuperblockExitStub& stub = s_sbExitStubs[s_sbExitStubCount++];
	stub.kind = kind;
	stub.branch_site = branch_site;
	stub.cond = cond;
	stub.reg_operand = reg_operand;
	stub.branch_to = branch_to;
	stub.delay_pc = pc;
	stub.need_delay_slot = need_delay_slot;
	std::memcpy(stub.saved_x86regs, x86regs, sizeof(x86regs));
	std::memcpy(stub.saved_xmmregs, xmmregs, sizeof(xmmregs));
	std::memcpy(stub.saved_const_regs, g_cpuConstRegs, sizeof(g_cpuConstRegs));
	stub.saved_has_const = g_cpuHasConstReg;
	stub.saved_flushed_const = g_cpuFlushedConstReg;
	stub.saved_block_cycles = s_nBlockCycles;
	stub.saved_inst_info = g_pCurInstInfo;
	stub.saved_flushed_pc = g_cpuFlushedPC;
	stub.saved_flushed_code = g_cpuFlushedCode;
}

void recRecordSuperblockConstFallthrough()
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleSbConstFallthroughs++;
#endif
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static bool s_oracleNoOverlap = false; // blocks end where another one starts
extern "C" void EmuCoreXOracleSetNoOverlap(bool off)
{
	s_oracleNoOverlap = off;
}
#endif

static bool recIsSuperblockBlocker(u32 code)
{
	if (OpcodeFamilies::EEShouldInterpret(code))
		return true;
	const u32 op = code >> 26;
	if (op == 16) // COP0
		return true;
	if (op == 47 && CHECK_CACHE) // CACHE
		return true;
	if (op == 0)
	{
		const u32 funct = code & 0x3fu;
		if (funct == 12 || funct == 13) // SYSCALL, BREAK
			return true;
	}
	return false;
}

static bool recIsBranch(u32 code)
{
	const u32 op = code >> 26, rt = code >> 16 & 31;
	return (op == 0 && ((code & 63) == 8 || (code & 63) == 9)) || op == 2 || op == 3 || (op >= 4 && op <= 7) ||
		(op >= 20 && op <= 23) || (op == 1 && (rt < 4 || (rt >= 16 && rt < 20))) ||
		((op >= 16 && op <= 18) && (code >> 21 & 31) == 8);
}

// The guest register an instruction changes, 0 for none.
static u32 recWrittenGPR(u32 code)
{
	const u32 op = code >> 26, rs = code >> 21 & 31, rt = code >> 16 & 31, rd = code >> 11 & 31;
	switch (op)
	{
		case 0: case 28:
			return rd;
		case 1: // BLTZAL and the like
			return rt >= 16 && rt < 20 ? 31 : 0;
		case 3:
			return 31;
		case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15: // immediate
		case 24: case 25: case 26: case 27: // DADDI DADDIU LDL LDR
		case 30: case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39: case 55: // loads
			return rt;
		case 16: case 17: case 18: // MFC, DMFC, CFC and QMFC2
			return rs < 4 ? rt : 0;
		default:
			return 0;
	}
}

static std::vector<u32> s_blockPcs; // the instructions of the block in the order they run

bool recFitsPointer(u32 code, bool& quad)
{
	const s32 offset = static_cast<s16>(code);
	quad = false;
	s32 size = 0;
	switch (code >> 26)
	{
		case 32: case 36: case 40: size = 1; break; // LB LBU SB
		case 33: case 37: case 41: size = 2; break; // LH LHU SH
		case 35: case 39: case 43: case 49: case 57: size = 4; break; // LW LWU SW LWC1 SWC1
		case 55: case 63: size = 8; break; // LD SD
		case 30: case 31: case 54: case 62: // LQ SQ LQC2 SQC2: the sum is rounded down, so both parts can be
			quad = true;
			return (offset & 15) == 0 && offset >= -256;
		default: return false;
	}
	return (offset >= -256 && offset <= 255) || (offset >= 0 && (offset & (size - 1)) == 0 && offset / size <= 4095);
}

u32 recPointerUses(u32 base, bool quad)
{
	if (s_sbEmittingColdStubs)
		return 0;
	u32 uses = 0;
	const u32 first = static_cast<u32>(g_pCurInstInfo - s_pInstCache) - 1;
	for (u32 k = first; k < s_blockPcs.size() && k < first + 64; ++k)
	{
		const u32 code = *reinterpret_cast<const u32*>(PSM(s_blockPcs[k]));
		bool is_quad;
		// Without a displacement the usual way needs no more instructions.
		if ((code >> 21 & 31) == base && recFitsPointer(code, is_quad) && is_quad == quad &&
			(quad || static_cast<s16>(code) != 0) && !vtlb_IsFaultingPC(s_blockPcs[k]))
		{
			uses++;
		}
		if (recWrittenGPR(code) == base)
			break;
	}
	return uses;
}

// A store that might change code. Not one to the stack or by $gp.
static bool recMayWriteCode(u32 code)
{
	const u32 op = code >> 26, rs = code >> 21 & 31;
	const bool store = op == 31 || (op >= 40 && op <= 46) || op == 57 || op == 62 || op == 63;
	return store && rs != 28 && rs != 29;
}

// A function called behind a store may have been changed by it, and would be taken in as it was before the block ran.
static bool recWritesBeforeCall(u32 call_pc, u32 startpc)
{
	const auto writes = [](u32 pc, u32 end) {
		for (; pc < end; pc += 4)
		{
			if (recMayWriteCode(*reinterpret_cast<const u32*>(PSM(pc))))
				return true;
		}
		return false;
	};
	return writes(startpc, call_pc + 8) || std::any_of(s_inlines, s_inlines + s_inlineCount,
		[&](const EeInline& in) { return writes(in.target, in.target + in.insts * 4 + 8); });
}

static bool recFindInline(u32 call_pc, u32 startpc, EeInline& found)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleInline == 1)
		return false;
#endif
	const auto fits = [](u32 code) { return !recIsBranch(code) && !recIsSuperblockBlocker(code); };
	const u32 code = *reinterpret_cast<const u32*>(PSM(call_pc));
	const u32 target = (code & 0x03ffffff) << 2 | ((call_pc + 4) & 0xf0000000);
	const u32 host_page = target & ~static_cast<u32>(__pagemask);
	if (((call_pc + 4) & 0xffc) == 0 || ((call_pc + 8) & 0xffc) == 0 || HWADDR(target) >= Ps2MemSize::MainRam ||
		(target >= startpc && target < call_pc + 8) || !fits(*reinterpret_cast<const u32*>(PSM(call_pc + 4))) ||
		host_page == (0x00081000u & ~static_cast<u32>(__pagemask)) || host_page == (0x800010c0u & ~static_cast<u32>(__pagemask)) ||
		mmap_GetRamPageInfo(HWADDR(target)) == ProtMode_Manual || isBreakpointNeeded(call_pc + 4) != 0)
	{
		return false;
	}
	for (u32 n = 0; n <= kMaxInlineInsts; ++n)
	{
		const u32 pc = target + n * 4;
		if (((pc + 4) & 0xffc) == 0 || isBreakpointNeeded(pc) != 0 || isMemcheckNeeded(pc) != 0)
			return false;
		const u32 word = *reinterpret_cast<const u32*>(PSM(pc));
		const u32 op = word >> 26;
		if (word == 0x03e00008) // JR $ra
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			if (s_oracleInline != 3)
#endif
			if (recWritesBeforeCall(call_pc, startpc))
				return false;
			// Not sceMpegIsEnd, which skipMPEG_By_Pattern may replace.
			if (n == 1 && (*reinterpret_cast<const u32*>(PSM(target)) & 0xffe0ffff) == 0x8c800040)
				return false;
			if (!fits(*reinterpret_cast<const u32*>(PSM(pc + 4))) || isBreakpointNeeded(pc + 4) != 0 || isMemcheckNeeded(pc + 4) != 0)
				return false;
			found = {call_pc, target, n};
			return true;
		}
		// $ra has to stay as it is; a store of it does no harm but is rare in such a function.
		const bool link = ((op == 0 || op == 28) && (word >> 11 & 31) == 31) || (op != 17 && op != 18 && (word >> 16 & 31) == 31);
		if (!fits(word) || link)
			return false;
	}
	return false;
}

static void recPushTailReturn_emit_oaknut(u32 ret_pc);

#if !defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u32 s_tailLimit = kMaxTailInsts;
static u32 recTailLimit() { return s_tailLimit; }
#endif

// Something else than the code in memory runs when a block starts here.
static bool recHasHookAt(u32 pc)
{
	const u32 at = HWADDR(pc);
	return at == EELOAD_START || (g_eeloadMain && at == HWADDR(g_eeloadMain)) || (g_eeloadExec && at == HWADDR(g_eeloadExec)) ||
		at == VMManager::Internal::GetCurrentELFEntryPoint();
}

// Of a J, a JAL or a branch
static u32 recJumpTarget(u32 pc, u32 code)
{
	const u32 op = code >> 26;
	return op == 2 || op == 3 ? (code & 0x03ffffff) << 2 | ((pc + 4) & 0xf0000000) : pc + 4 + (static_cast<s16>(code) << 2);
}

// A conditional branch that a block can go on behind, see take_guard.
static bool recMayPassBranch(u32 code, u32 slot)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	const bool likely_too = s_oracleInline != 7;
#else
	const bool likely_too = s_likelyGuards;
#endif
	const u32 op = code >> 26, rs = code >> 21 & 31, rt = code >> 16 & 31, slot_op = slot >> 26;
	if (op == 4 || op == 5)
		return rs != rt;
	if (op == 6 || op == 7 || (op == 1 && rt < 2))
		return true;
	const bool bc1 = op == 17 && rs == 8 && rt < 4;
	if (!likely_too || !(bc1 || ((op == 20 || op == 21) && rs != rt)))
		return false;
	// COP2MicroFinishPass takes every instruction for one that runs.
	return !recIsLikelyBranch(code) || (slot_op != 18 && slot_op != 54 && slot_op != 62);
}

static bool recFindTail(u32 jump_pc, u32 startpc, EeTail& found)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleInline == 1)
		return false;
	const u32 most = s_oracleTailInsts;
#else
	const u32 most = recTailLimit();
#endif
	const auto stops = [](u32 pc) { return isBreakpointNeeded(pc) != 0 || isMemcheckNeeded(pc) != 0; };
	const u32 code = *reinterpret_cast<const u32*>(PSM(jump_pc));
	const u32 target = recJumpTarget(jump_pc, code);
	const u32 host_page = target & ~static_cast<u32>(__pagemask);
	const u32 slot = *reinterpret_cast<const u32*>(PSM(jump_pc + 4));
	if (((jump_pc + 4) & 0xffc) == 0 || HWADDR(target) >= Ps2MemSize::MainRam || recIsBranch(slot) || recIsSuperblockBlocker(slot) ||
		stops(jump_pc + 4) || recHasHookAt(target) ||
		host_page == (0x00081000u & ~static_cast<u32>(__pagemask)) || host_page == (0x800010c0u & ~static_cast<u32>(__pagemask)) ||
		mmap_GetRamPageInfo(HWADDR(target)) == ProtMode_Manual)
	{
		return false;
	}
	// Not sceMpegIsEnd, which skipMPEG_By_Pattern may replace.
	if ((*reinterpret_cast<const u32*>(PSM(target)) & 0xffe0ffff) == 0x8c800040)
		return false;
	// Branches that may be passed get exits like those in front of the jump, and the last one ends the block.
	const int guards_before = s_sbGuardCount;
	int guards = 0;
	bool ends = false;
	for (u32 n = 0; n + 2 <= most; ++n)
	{
		const u32 pc = target + n * 4;
		if (((pc + 4) & 0xffc) == 0 || stops(pc) || stops(pc + 4))
			break;
		const u32 word = *reinterpret_cast<const u32*>(PSM(pc));
		if (recIsSuperblockBlocker(word))
			break;
		if (!recIsBranch(word))
			continue;
		const u32 last = *reinterpret_cast<const u32*>(PSM(pc + 4)), end = pc + 8;
		if (recIsBranch(last) || recIsSuperblockBlocker(last))
			break;
		// A loop has a block of its own, from its first turn on. And a block has nothing twice.
		const u32 op = word >> 26;
		if (op != 0 && recJumpTarget(pc, word) == target)
			break;
		if (HWADDR(target) < HWADDR(jump_pc) + 8 && HWADDR(end) > HWADDR(startpc))
			break;
		if (!recMayPassBranch(word, last) || recJumpTarget(pc, word) < pc + 16)
		{
			// The block of the target would end here too. If it could take the function called here in, it is better than a tail.
			EeInline call;
			ends = op != 3 || !recFindInline(pc, target, call);
			if (ends)
				found = {jump_pc, target, n + 2};
			break;
		}
		if (guards_before + guards >= kMaxSuperblockSideExits)
			break;
		s_sbGuardPcs[guards_before + guards++] = pc;
		n++;
	}
	// A tail that stops earlier than that block has as many ways out and in as before, and the code twice.
	if (!ends)
		return false;
	s_sbGuardCount = guards_before + guards;
	bool writes = recWritesBeforeCall(jump_pc, startpc);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	writes = writes && s_oracleInline != 3;
#endif
	const u32 found_start = HWADDR(target), found_end = found_start + found.insts * 4;
	for (int k = 0; k < s_inlineCount && !writes; ++k) // guards are known by their address
	{
		const u32 start = HWADDR(s_inlines[k].target);
		writes = start < found_end && start + s_inlines[k].insts * 4 + 8 > found_start;
	}
	if (writes)
	{
		found = {};
		s_sbGuardCount = guards_before;
	}
	return !writes;
}

bool recHasTailAt(u32 jump_pc)
{
	return s_tail.insts != 0 && s_tail.jump_pc == jump_pc && !s_inTail;
}

bool recEnterTail(u32 jump_pc, u32 ret_pc)
{
	if (!recHasTailAt(jump_pc))
		return false;
	pxAssert(s_inlineCurrent < 0 && !s_sbEmittingColdStubs);
	if (ret_pc != 0)
		recPushTailReturn_emit_oaknut(ret_pc);
	s_inTail = true;
	pc = s_tail.target;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleTails++;
#endif
	return true;
}

bool recEnterInline(u32 call_pc)
{
	for (int k = 0; k < s_inlineCount; ++k)
	{
		if (s_inlines[k].call_pc == call_pc)
		{
			pxAssert(s_inlineCurrent < 0 && !s_sbEmittingColdStubs);
			s_inlineCurrent = k;
			pc = s_inlines[k].target;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			s_oracleInlined++;
#endif
			return true;
		}
	}
	return false;
}

u32 recNextGuestPc()
{
	if (s_inlineCurrent < 0)
		return pc;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleInline == 4)
		return pc;
#endif
	const EeInline& in = s_inlines[s_inlineCurrent];
	return pc == in.target + in.insts * 4 + 8 ? in.call_pc + 8 : pc; // behind the delay slot of its JR
}

// Is there another instruction of the same stretch of code at pc?
static bool recHasNextInstruction()
{
	if (s_inTail)
		return pc < s_tail.target + s_tail.insts * 4;
	if (s_inlineCurrent < 0)
		return pc < s_nEndBlock;
	const EeInline& in = s_inlines[s_inlineCurrent];
	return pc < in.target + in.insts * 4;
}

// A block has to end where another one starts, or where a side exit of its own goes to. If it can go on to its next branch in
// a few instructions, it takes them along: the registers stay where they are, for the price of some code twice.
static bool recRunsIntoBranch(u32 i)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleNoOverlap)
		return false;
#endif
	constexpr u32 kMaxShared = 24;
	for (u32 n = 0; n < kMaxShared; ++n, i += 4)
	{
		if ((i & 0xffc) == 0 || ((i + 4) & 0xffc) == 0 || isBreakpointNeeded(i) != 0 || isMemcheckNeeded(i) != 0)
			return false;
		const u32 code = *reinterpret_cast<const u32*>(PSM(i));
		if (recIsSuperblockBlocker(code))
			return false;
		if (recIsBranch(code))
			return true;
	}
	return false;
}

static void recEmitSuperblockSideExits()
{
	if (s_sbExitStubCount == 0)
		return;

	const u32 saved_final_pc = pc;
	s_sbEmittingColdStubs = true;

	for (int k = 0; k < s_sbExitStubCount; ++k)
	{
		const SuperblockExitStub& stub = s_sbExitStubs[k];
		u8* const stub_entry = oakGetCurrentCodePointer();

		switch (stub.kind)
		{
			case SuperblockPatchKind::Eq:
				if (stub.reg_operand < 0)
				{
					oakPatchCondBranch(stub.branch_site, stub_entry, stub.cond, false);
				}
				else
				{
					pxAssert(stub.cond == oak::Cond::EQ || stub.cond == oak::Cond::NE);
					pxAssert(stub.reg_operand < 32);
					const s64 displacement = static_cast<s64>(
						reinterpret_cast<intptr_t>(stub_entry) - reinterpret_cast<intptr_t>(stub.branch_site));
					pxAssert((displacement & 3) == 0);
					pxAssert(displacement >= -(1ll << 20) && displacement < (1ll << 20));
					const u32 imm19 = static_cast<u32>((displacement >> 2) & 0x7ffffu);
					const u32 encoded = 0xb4000000u | (stub.cond == oak::Cond::NE ? 0x01000000u : 0u) |
						(imm19 << 5) | static_cast<u32>(stub.reg_operand);
					std::memcpy(stub.branch_site, &encoded, sizeof(encoded));
				}
				break;

			case SuperblockPatchKind::Cond:
				oakPatchCondBranch(stub.branch_site, stub_entry, stub.cond, false);
				break;
		}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		{
			const s64 disp = static_cast<s64>(
				reinterpret_cast<intptr_t>(stub_entry) - reinterpret_cast<intptr_t>(stub.branch_site));
			const u64 adisp = static_cast<u64>(disp < 0 ? -disp : disp);
			if (adisp < s_oracleSbColdMinDisp)
				s_oracleSbColdMinDisp = adisp;
			if (adisp > s_oracleSbColdMaxDisp)
				s_oracleSbColdMaxDisp = adisp;
		}
#endif

		std::memcpy(x86regs, stub.saved_x86regs, sizeof(x86regs));
		std::memcpy(xmmregs, stub.saved_xmmregs, sizeof(xmmregs));
		std::memcpy(g_cpuConstRegs, stub.saved_const_regs, sizeof(g_cpuConstRegs));
		g_cpuHasConstReg = stub.saved_has_const;
		g_cpuFlushedConstReg = stub.saved_flushed_const;
		s_nBlockCycles = stub.saved_block_cycles;
		g_pCurInstInfo = stub.saved_inst_info;
		g_cpuFlushedPC = stub.saved_flushed_pc;
		g_cpuFlushedCode = stub.saved_flushed_code;
		pc = stub.delay_pc;
		g_branch = 0;

		if (stub.need_delay_slot)
			recompileNextInstruction(true, false);

		SetBranchImm(stub.branch_to);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleSbColdStubs++;
#endif
	}

	pc = saved_final_pc;
	s_sbEmittingColdStubs = false;
}

// save states for branches
GPR_reg64 s_saveConstRegs[32];
static u32 s_saveHasConstReg = 0, s_saveFlushedConstReg = 0;
static EEINST* s_psaveInstInfo = nullptr;

static u32 s_savenBlockCycles = 0;

static void iBranchTest(u32 newpc = 0xffffffff, bool pc_in_w0 = false);
static void recStoreGuestPc_emit_oaknut(u32 guest_pc);
static const void* recUnlinkedStub_emit_oaknut(u32 guest_pc, const void* dispatcher);
static void ClearRecLUT(BASEBLOCK* base, int count);
static u32 scaleblockcycles();
static u8* recEventBranchPatchpoint_emit_oaknut();
static u8* recBlockLinkPatchpoint_emit_oaknut();
static void recJumpDispatcherEvent_emit_oaknut();
static void iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(u32 scaled_cycles);
void recExitExecutionImmediate();
static void recExitExecution();



void _eeFlushAllDirty()
{
	_flushXMMregs();
	_flushX86regs(true);

	// flush constants, do them all at once for slightly better codegen
	_flushConstRegs(false);
}

static void eeMoveGPRZeroToR_emit_oaknut(int to)
{
	recBeginOaknutEmit();
	const oak::WReg to_w = oakWRegister(to);
	oakAsm->EOR(to_w, to_w, to_w);
	recEndOaknutEmit();
}

static void eeMoveGPRConstToR_emit_oaknut(int to, int fromgpr)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oakWRegister(to), g_cpuConstRegs[fromgpr].UL[0]);
	recEndOaknutEmit();
}

static void eeMoveGPRCachedGprToR_emit_oaknut(int to, int x86reg)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oakWRegister(to), oakWRegister(x86reg));
	recEndOaknutEmit();
}

static void eeMoveGPRCachedXmmToR_emit_oaknut(int to, int xmmreg)
{
	recBeginOaknutEmit();
	oakAsm->FMOV(oakWRegister(to), oakSRegister(xmmreg));
	recEndOaknutEmit();
}

static void eeMoveGPRMemoryToR_emit_oaknut(int to, int fromgpr)
{
	const s64 offset = static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + fromgpr * sizeof(GPR_reg));
	recBeginOaknutEmit();
	oakLoad32(oakWRegister(to), {oak::util::X27, offset});
	recEndOaknutEmit();
}

void _eeMoveGPRtoR(int to, int fromgpr, bool allow_preload)
{
	if (fromgpr == 0)
	{
		eeMoveGPRZeroToR_emit_oaknut(to);
	}
	else if (GPR_IS_CONST1(fromgpr))
	{
		eeMoveGPRConstToR_emit_oaknut(to, fromgpr);
	}
	else
	{
		int x86reg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ | MODE_LOW32);
		int xmmreg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ);

		if (allow_preload && x86reg < 0 && xmmreg < 0)
		{
			if (EEINST_XMM_USEDTEST(fromgpr))
				xmmreg = _allocGPRtoXMMreg(fromgpr, MODE_READ);
			else if (EEINST_USEDTEST(fromgpr))
				x86reg = _allocX86reg(X86TYPE_GPR, fromgpr, MODE_READ | MODE_LOW32);
		}

		if (x86reg >= 0)
		{
			eeMoveGPRCachedGprToR_emit_oaknut(to, x86reg);
		}
		else if (xmmreg >= 0)
		{
			eeMoveGPRCachedXmmToR_emit_oaknut(to, xmmreg);
		}
		else
		{
			eeMoveGPRMemoryToR_emit_oaknut(to, fromgpr);
		}
	}
}

// RECCYCLE sync helpers: keep cpuRegs.cycle in memory consistent with W24 delta.
// W24 = cpuRegs.cycle - cpuRegs.nextEventCycle (pinned across blocks).
void recFlushReccycle()
{
	// cpuRegs.cycle = nextEventCycle + RECCYCLE
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->ADD(OAK_WSCRATCH2, OAK_WSCRATCH, oak::util::W24);
	oakStore32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
}

void recReloadReccycle()
{
	// RECCYCLE = cpuRegs.cycle - cpuRegs.nextEventCycle
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakLoad32(OAK_WSCRATCH2, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->SUB(oak::util::W24, OAK_WSCRATCH, OAK_WSCRATCH2);
}

static void recBranchCallScheduleImmediateTest_emit_oaknut()
{
	recBeginOaknutEmit();
	recFlushReccycle();
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	recReloadReccycle();
	recEndOaknutEmit();
}

// Use this to call into interpreter functions that require an immediate branchtest
// to be done afterward (anything that throws an exception or enables interrupts, etc).
void recBranchCall(void (*func)())
{
	// In order to make sure a branch test is performed, the nextBranchCycle is set
	// to the current cpu cycle.
	recBranchCallScheduleImmediateTest_emit_oaknut();
	recCall(func);
	g_branch = 2;
}

void recCall(void (*func)())
{
	iFlushCall(FLUSH_INTERPRETER);
	recBeginOaknutEmit();
	recFlushReccycle();
	oakEmitCall(reinterpret_cast<void*>(func));
	recReloadReccycle();
	recEndOaknutEmit();
}

// EmuCoreX: delegates the instruction currently being recompiled to the EE
// interpreter. Same contract as recCall(), but fixes up cpuRegs.pc when
// recompiling a delay slot (the interpreter expects pc to already point past
// the instruction it executes).
static void recInterpretCurrentInstruction(void (*func)())
{
	iFlushCall(FLUSH_INTERPRETER);
	if (g_recompilingDelaySlot)
	{
		recBeginOaknutEmit();
		oakAsm->MOV(OAK_WSCRATCH, pc + 4);
		oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
		recEndOaknutEmit();
	}
	recBeginOaknutEmit();
	recFlushReccycle();
	oakEmitCall(reinterpret_cast<void*>(func));
	recReloadReccycle();
	recEndOaknutEmit();
}

// =====================================================================================================
//  R5900 Dispatchers
// =====================================================================================================

static void recRecompile(const u32 startpc);
static void dyna_block_discard(u32 start, u32 sz);
static void dyna_page_reset(u32 start, u32 sz);

static const void* DispatcherEvent = nullptr;
static const void* DispatcherReg = nullptr;
static const void* ExitEventOrReg = nullptr;
static const void* ExitEvent = nullptr;
static const void* JITCompile = nullptr;
static const void* EnterRecompiledCode = nullptr;
static const void* DispatchBlockDiscard = nullptr;
static const void* DispatchPageReset = nullptr;
static const void* ReturnMissJr = nullptr; // a guest return to W0
static const void* ReturnEvent = nullptr;
static const void* CallEvent = nullptr;

// Frames of the host return stack that are kept over an event test. In between a call only pushes: it costs at least one
// cycle, and events are never further apart than eeWaitCycles, which bounds the stack without a test in every call.
static constexpr u32 kMaxEeCallStackDepth = 256;
// The guest pc of the frame below the first one. No return goes there, so a return needs no test for an empty stack.
static constexpr u32 kNoReturnPc = 1;
static constexpr u32 kMaxEeCallStackBytes = kMaxEeCallStackDepth * 16;

// What the host return stack did at run time, counted by the generated code (ee-retstack-rand).
enum OracleRetCount : u32
{
	kRetFrame0, // returns that found their frame 0..3 below the newest one
	kRetFrame3 = kRetFrame0 + 3,
	kRetNone,
	kRetEvent,
	kCallEvent,
	kRetCounts,
};

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u64 s_oracleEeRetStackCallImm = 0;
static u64 s_oracleEeRetStackCallReg = 0;
static u64 s_oracleEeRetStackReturns = 0;
static u64 s_oracleEeRetStackReenters = 0;

static u64 s_oracleRetCounts[kRetCounts] = {};
static void (*s_oracleEventCallback)() = nullptr;
// Set while the suite checks that it notices rule n being broken.
static int s_oracleRetBreak = 0;
#define RETSTACK_ORACLE_BREAK(rule) (s_oracleRetBreak == (rule))
extern "C" void EmuCoreXOracleSetEeEventCallback(void (*callback)(), int break_rule)
{
	s_oracleEventCallback = callback;
	s_oracleRetBreak = break_rule;
	std::memset(s_oracleRetCounts, 0, sizeof(s_oracleRetCounts));
}
extern "C" const u64* EmuCoreXOracleGetEeRetCounts()
{
	return s_oracleRetCounts;
}
static bool s_oracleFollow = true;
static u64 s_oracleFollowed = 0;
// Whether the code for returns comes right behind the calls. Returns how often it has so far.
extern "C" u64 EmuCoreXOracleSetFollow(bool on)
{
	s_oracleFollow = on;
	return s_oracleFollowed;
}
#else
#define RETSTACK_ORACLE_BREAK(rule) false
#endif

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" int EmuCoreXOracleSkipEvents();
static constexpr u32 kOracleSpoiledPc = 0x0bad0bac;

static u64 s_oracleEePinChecks = 0;
static int s_oracleEePins = -1;
extern "C" void EmuCoreXOracleSetEePins(int count) // for the next reset; -1: as set outside
{
	s_oracleEePins = count;
}
extern "C" u64 EmuCoreXOracleGetEePinChecks()
{
	return s_oracleEePinChecks;
}
// The memory of a pin says nothing between two blocks. Every block of the tests spoils it on entry, so that code which reads
// it without storing the register goes wrong at once.
static void recSpoilEePins_emit_oaknut()
{
	if (g_eePinCount == 0)
		return;
	oakMoveAddressToReg(OAK_XSCRATCH, &s_oracleEePinChecks);
	oakAsm->LDR(OAK_XSCRATCH2, OAK_XSCRATCH);
	oakAsm->ADD(OAK_XSCRATCH2, OAK_XSCRATCH2, 1);
	oakAsm->STR(OAK_XSCRATCH2, OAK_XSCRATCH);
	oakAsm->MOV(OAK_XSCRATCH, 0x5011ed005011ed00);
	for (int p = 0; p < g_eePinCount; ++p)
		oakStore64(OAK_XSCRATCH, {oak::util::X27, eeGpr128Offset(kEePins[p].guest)});
}
static void (*s_oracleCompileCallback)(u32) = nullptr;
extern "C" void EmuCoreXEEOracleSetCompileCallback(void (*callback)(u32))
{
	s_oracleCompileCallback = callback;
}

// Self-test hook: request a recompiler exit at the end of the next block so
// the oracle can execute a straight-line program as one clean block.
extern "C" void EmuCoreXEEForceExitAfterFirstBlock()
{
	eeRecExitRequested = true;
	cpuRegs.nextEventCycle = 0;
}

// Same as above, but lets the recompiler run until the cycle budget is spent,
// so multi-block programs (branches, calls) complete before exiting.
extern "C" void EmuCoreXEEForceExitAfterCycles(u32 budget)
{
	eeRecExitRequested = true;
	cpuRegs.nextEventCycle = cpuRegs.cycle + budget;
}
#endif

// Loads the registers of kEePins from memory. Changes nothing else.
static void recLoadEePins(int only_guest = -1)
{
	for (int p = 0; p < g_eePinCount; ++p)
	{
		if (only_guest < 0 || only_guest == kEePins[p].guest)
			oakLoad64(oakXRegister(kEePins[p].host), {oak::util::X27, eeGpr128Offset(kEePins[p].guest)});
	}
}

// Stores the registers of kEePins to memory, for C++ code that runs between two blocks. Changes nothing else.
static void recStoreEePins(int only_guest = -1)
{
	for (int p = 0; p < g_eePinCount; ++p)
	{
		if (only_guest < 0 || only_guest == kEePins[p].guest)
			oakStore64(oakXRegister(kEePins[p].host), {oak::util::X27, eeGpr128Offset(kEePins[p].guest)});
	}
}

// The host register has the value, the memory may have an older one.
static void recMarkEePin(int p)
{
	_x86regs& reg = x86regs[kEePins[p].host];
	reg.inuse = 1;
	reg.type = X86TYPE_GPR;
	reg.reg = static_cast<s8>(kEePins[p].guest);
	reg.mode = MODE_READ | MODE_WRITE;
	reg.needed = 0;
	reg.looppin = 0;
	reg.low32 = 0;
	reg.counter = g_x86AllocCounter++;
}

static _x86regs s_settledEePins[std::size(kEePins)];

// Puts every pin into its host register and takes it away from the allocator, so that a flush leaves it alone. Leaves the
// flags alone. Returns the pins that go on as they are when recTakeBackEePins is called: those which were there already (for
// them this emitted nothing, so it is true on a path that jumps over this code too), and constants that the memory has not
// seen. Those never come up behind a jump, since everything but the pins is written before it.
static u32 recSettleEePins(bool loop_backedge = false)
{
	u32 kept = 0;
	if (RETSTACK_ORACLE_BREAK(5))
		return 0;
	for (int p = 0; p < g_eePinCount; ++p)
	{
		const int g = kEePins[p].guest;
		const int h = kEePins[p].host;
		if (loop_backedge && _isLoopPinnedGPR(g))
			continue; // the loop carries it, changed or not
		if (x86regs[h].inuse)
		{
			pxAssert(x86regs[h].type == X86TYPE_GPR && x86regs[h].reg == g && !x86regs[h].low32 && !GPR_IS_CONST1(g));
			s_settledEePins[p] = x86regs[h];
			x86regs[h].inuse = 0;
			kept |= 1u << p;
			continue;
		}

		recBeginOaknutEmit();
		if (GPR_IS_CONST1(g))
		{
			oakAsm->MOV(oakXRegister(h), g_cpuConstRegs[g].UD[0]);
			if (!(g_cpuFlushedConstReg & (1u << g)))
			{
				g_cpuFlushedConstReg |= 1u << g;
				recMarkEePin(p);
				s_settledEePins[p] = x86regs[h];
				x86regs[h].inuse = 0;
				kept |= 1u << p;
			}
		}
		else
		{
			int xmm = -1;
			for (u32 i = 0; i < EE_XMM_COUNT; ++i)
			{
				if (xmmregs[i].inuse && xmmregs[i].type == XMMTYPE_GPRREG && xmmregs[i].reg == g)
					xmm = static_cast<int>(i);
			}
			if (xmm >= 0)
				oakAsm->FMOV(oakXRegister(h), oakDRegister(xmm));
			else if (!RETSTACK_ORACLE_BREAK(15))
				recLoadEePins(g); // a call has taken the register
		}
		recEndOaknutEmit();
	}
	return kept;
}

static void recTakeBackEePins(u32 kept)
{
	for (int p = 0; p < g_eePinCount; ++p)
	{
		if (kept & (1u << p))
			x86regs[kEePins[p].host] = s_settledEePins[p];
	}
}

// Everything a block still holds goes to memory, and the pins to their host registers. The way out of every block.
static void recFlushForBlockExit()
{
	const u32 kept = recSettleEePins();
	iFlushCall(FLUSH_EVERYTHING);
	recTakeBackEePins(kept);
}

static void recEventTest()
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	// Differential oracle: leave recompiled code without running the event
	// scheduler, which would otherwise execute uninitialized devices.
	if (EmuCoreXOracleSkipEvents() && eeRecExitRequested)
	{
		eeRecExitRequested = false;
		recExitExecution();
		return;
	}
#endif

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleEventCallback)
		s_oracleEventCallback();
	else
#endif
		cpuEventTestFor(IopThread::GetMode())();

	if (eeRecExitRequested)
	{
		eeRecExitRequested = false;
		recExitExecution();
	}
}

static void oakLoadCurrentPc()
{
	oakLoad32(oak::util::W0, {oak::util::X27, offsetof(cpuRegistersPack, cpuRegs.pc)});
}

// Changes X16 and X17 only. Nothing in the app.
static void oakEmitOracleRetCount([[maybe_unused]] u32 which)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	oakMoveAddressToReg(OAK_XSCRATCH, &s_oracleRetCounts[which]);
	oakAsm->LDR(OAK_XSCRATCH2, OAK_XSCRATCH);
	oakAsm->ADD(OAK_XSCRATCH2, OAK_XSCRATCH2, 1);
	oakAsm->STR(OAK_XSCRATCH2, OAK_XSCRATCH);
#endif
}

// W0 still has the guest pc when the code of the target begins: JITCompile takes it from there, the memory may have an old one.
static void oakEmitDispatcherRegBodyFromW0()
{
	using namespace oak::util;

	oakMoveAddressToReg(OAK_XSCRATCH2, &recLUT);
	oakAsm->LSR(W1, W0, 16);
	oakAsm->LDR(X1, OAK_XSCRATCH2, X1, oak::IndexExt::LSL, 3);
	oakAsm->LSR(W2, W0, 2);
	oakAsm->LDR(X2, X1, X2, oak::IndexExt::LSL, 3);
	oakAsm->BR(X2);
}

static void oakEmitDispatcherRegCallFromW0()
{
	using namespace oak::util;

	oakMoveAddressToReg(OAK_XSCRATCH2, &recLUT);
	oakAsm->LSR(W1, W0, 16);
	oakAsm->LDR(X1, OAK_XSCRATCH2, X1, oak::IndexExt::LSL, 3);
	oakAsm->LSR(W2, W0, 2);
	oakAsm->LDR(X2, X1, X2, oak::IndexExt::LSL, 3);
	oakAsm->BLR(X2);
}

static void oakEmitDispatcherRegBody()
{
	oakLoadCurrentPc();
	oakEmitDispatcherRegBodyFromW0();
}

static const void* _DynGen_JITCompileOaknut()
{
	pxAssertMsg(DispatcherReg != NULL, "Please compile the DispatcherReg subroutine *before* JITCompile.");

	oakAlignAsmPtr();
	u8* retval = oakGetCurrentCodePointer();

	// Only the lookup of a target leads here, with the guest pc in W0.
	oakStore32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	// ELF entry callbacks can change nextEventCycle while resetting execution caches.
	recFlushReccycle();
	if (!RETSTACK_ORACLE_BREAK(10))
		recStoreEePins();
	oakLoadCurrentPc();
	oakEmitCall(reinterpret_cast<const void*>(recRecompile));
	recReloadReccycle();
	recLoadEePins();
	oakEmitDispatcherRegBody();

	return retval;
}

static const void* _DynGen_DispatcherRegOaknut()
{
	u8* retval = oakGetCurrentCodePointer();
	oakEmitDispatcherRegBody();
	return retval;
}

static void oakEmitDispatcherEventTest()
{
	using namespace oak::util;

	// Sync cpuRegs.cycle from RECCYCLE before calling event test:
	// cpuRegs.cycle = nextEventCycle + RECCYCLE (W24)
	oakLoad32(OAK_WSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->ADD(OAK_WSCRATCH2, OAK_WSCRATCH, W24);
	oakStore32(OAK_WSCRATCH2, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});

	if (!RETSTACK_ORACLE_BREAK(9))
		recStoreEePins();
	oakEmitCall(reinterpret_cast<const void*>(recEventTest));

	// Reload RECCYCLE from memory after event processing:
	// RECCYCLE = cpuRegs.cycle - cpuRegs.nextEventCycle
	oakLoad32(OAK_WSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakLoad32(OAK_WSCRATCH2, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->SUB(W24, OAK_WSCRATCH, OAK_WSCRATCH2);

	// Too many frames: the callers further out are hardly coming back. They are only a forecast, any return finds its way.
	oak::Label few;
	oakLoad64(OAK_XSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, eeHostStackLimit))});
	oakAsm->CMP(SP, OAK_XSCRATCH);
	oakAsm->B(RETSTACK_ORACLE_BREAK(7) ? oak::Cond::AL : oak::Cond::HS, few);
	oakLoad64(OAK_XSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, eeHostStackBase))});
	oakAsm->MOV(SP, OAK_XSCRATCH);
	oakAsm->l(few);

	recLoadEePins(); // a loaded state or a hook may have changed them
}

static const void* _DynGen_DispatcherEventOaknut()
{
	u8* retval = oakGetCurrentCodePointer();
	oakEmitDispatcherEventTest();
	return retval;
}

// Called by a block's exit with its target in memory and in W16, everything flushed. By the flags of the cycle count: MI
// looks the target up, for it has no code yet; PL runs the events. If they left the guest pc alone it returns to the exit,
// whose own jump the host predicts, unlike the one all lookups share. It returns with MI: should the events have removed
// the target, the exit's jump leads here again and must not run them twice.
static const void* _DynGen_ExitEventOrRegOaknut()
{
	using namespace oak::util;
	u8* retval = oakGetCurrentCodePointer();
	oakEmitCondBranch(oak::Cond::MI, DispatcherReg);
	ExitEvent = oakGetCurrentCodePointer(); // for an exit that always runs the events
	oakAsm->MOV(X20, X30);
	oakAsm->MOV(W21, OAK_WSCRATCH);
	oakEmitDispatcherEventTest();
	oakLoadCurrentPc();
	oakAsm->CMP(W0, W21);
	oak::Label moved;
	if (!RETSTACK_ORACLE_BREAK(4))
		oakAsm->B(oak::Cond::NE, moved);
	oakAsm->MOV(OAK_WSCRATCH, -1);
	oakAsm->TST(OAK_WSCRATCH, OAK_WSCRATCH);
	oakAsm->RET(X20);
	oakAsm->l(moved);
	oakEmitDispatcherRegBodyFromW0();
	return retval;
}

static const void* _DynGen_EnterRecompiledCodeOaknut()
{
	using namespace oak::util;

	pxAssertMsg(DispatcherReg, "Dynamically generated dispatchers are required prior to generating EnterRecompiledCode!");

	oakAlignAsmPtr();
	u8* retval = oakGetCurrentCodePointer();

	static constexpr u32 stack_size = 16;

	oakAsm->SUB(SP, SP, stack_size);

	oakMoveAddressToReg(X27, &g_cpuRegistersPack);
	oakMoveAddressToReg(OAK_XVUCLAMP, &g_cpuRegistersPack.mVUglob);
	oakAsm->MOV(OAK_XSCRATCH, SP);
	oakStore64(OAK_XSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, eeHostStackBase))});
	oakAsm->SUB(OAK_XSCRATCH, OAK_XSCRATCH, kMaxEeCallStackBytes);
	oakStore64(OAK_XSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, eeHostStackLimit))});

	if (CHECK_FASTMEM)
		oakLoad64(oak::util::X19, {X27, offsetof(cpuRegistersPack, vtlbdata.fastmem_base)});

	// Pinned FPU clamp constants in callee-saved NEON registers (v8/v9 = s8/s9)
	// These survive all C function calls per AAPCS64 and provide zero-cost
	// clamp bounds for FMINNM/FMAXNM without per-instruction materialization.
	oakAsm->MOV(OAK_WSCRATCH, 0x7f7fffff);
	oakAsm->FMOV(oak::SReg(8), OAK_WSCRATCH);  // s8 = +FLT_MAX
	oakAsm->MOV(OAK_WSCRATCH, 0xff7fffff);
	oakAsm->FMOV(oak::SReg(9), OAK_WSCRATCH);  // s9 = -FLT_MAX

	// Pinned RECCYCLE register (X24): holds delta = cpuRegs.cycle - cpuRegs.nextEventCycle
	// Negative (MI) = no events pending, positive (PL) = events need processing.
	// Eliminates 2 memory loads + 1 store + 1 ALU per block (saves 4 insn/block).
	oakLoad32(OAK_WSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakLoad32(OAK_WSCRATCH2, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->SUB(W24, OAK_WSCRATCH, OAK_WSCRATCH2);
	recLoadEePins();

	oakAsm->MOV(OAK_WSCRATCH, kNoReturnPc);
	oakMoveAddressToReg(OAK_XSCRATCH2, ReturnMissJr);
	oakAsm->STP(OAK_XSCRATCH, OAK_XSCRATCH2, SP);

	oakEmitJmp(DispatcherReg);

	return retval;
}

// A block that checks its own code brings its guest pc in W5: a block that was jumped to does not have it in memory.
static const void* _DynGen_DispatchBlockDiscardOaknut()
{
	u8* retval = oakGetCurrentCodePointer();
	oakStore32(oak::util::W5, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	recStoreEePins();
	oakEmitCall(reinterpret_cast<const void*>(dyna_block_discard));
	recLoadEePins();
	oakEmitJmp(DispatcherReg);
	return retval;
}

static const void* _DynGen_DispatchPageResetOaknut()
{
	u8* retval = oakGetCurrentCodePointer();
	oakStore32(oak::util::W5, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	recStoreEePins();
	oakEmitCall(reinterpret_cast<const void*>(dyna_page_reset));
	recLoadEePins();
	oakEmitJmp(DispatcherReg);
	return retval;
}

// A guest return whose target (W0) is not the newest frame of the host return stack. Usually only a call or a return in
// between went another way, so the frame is a little deeper, or was never pushed. The other frames then still belong to
// the callers further out: they stay, unless the stack is full, which means that nobody is coming back for them.
static const void* _DynGen_ReturnMissJrOaknut()
{
	using namespace oak::util;
	constexpr int kFramesSearched = 4;
	oak::Label found[kFramesSearched], none, keep;
	u8* retval = oakGetCurrentCodePointer();
	oakStore32(W0, {X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	oakLoad64(OAK_XSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, eeHostStackBase))});
	oakAsm->MOV(X2, SP); // SP as the second operand of SUB would be encoded as XZR
	oakAsm->SUB(X2, OAK_XSCRATCH, X2); // bytes in use
	for (int i = 0; i < kFramesSearched; ++i)
	{
		oakAsm->CMP(X2, i * 16);
		oakAsm->B(oak::Cond::LS, none);
		oakAsm->LDR(OAK_WSCRATCH2, SP, i * 16);
		oakAsm->CMP(W0, OAK_WSCRATCH2);
		oakAsm->B(RETSTACK_ORACLE_BREAK(1) && i == 1 ? oak::Cond::AL : oak::Cond::EQ, found[i]);
	}
	oakAsm->l(none);
	oakAsm->CMP(X2, kMaxEeCallStackBytes);
	oakAsm->B(oak::Cond::LO, keep);
	oakAsm->MOV(SP, OAK_XSCRATCH);
	oakAsm->l(keep);
	oakEmitOracleRetCount(kRetNone);
	oakEmitDispatcherRegBodyFromW0();
	for (int i = 0; i < kFramesSearched; ++i)
	{
		oakAsm->l(found[i]);
		oakEmitOracleRetCount(kRetFrame0 + i);
		oakAsm->LDR(X30, SP, i * 16 + 8);
		oakAsm->ADD(SP, SP, (i + 1) * 16);
		oakAsm->RET();
	}
	return retval;
}

// The event test of a guest return to W0: afterwards the return goes on through the host return stack, like any other.
static const void* _DynGen_ReturnEventOaknut()
{
	u8* retval = oakGetCurrentCodePointer();
	oakStore32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	oakEmitDispatcherEventTest();
	oakEmitOracleRetCount(kRetEvent);
	oakLoadCurrentPc();
	oakEmitJmp(ReturnMissJr);
	return retval;
}

// The event test of a guest call, called by its block when it has flushed everything: returns the guest PC in W0. Keeps W21.
static const void* _DynGen_CallEventOaknut()
{
	using namespace oak::util;
	u8* retval = oakGetCurrentCodePointer();
	oakAsm->MOV(X20, X30);
	oakEmitDispatcherEventTest();
	oakEmitOracleRetCount(kCallEvent);
	oakLoadCurrentPc();
	oakAsm->RET(X20);
	return retval;
}

const void* g_eeVu0FinishThunk = nullptr;
const void* g_eeVu0SyncThunk[2] = {};

// COP2 instructions have to wait for a VU0 micro program, but there is hardly ever one running. Blocks therefore only test
// the flag and call here when it is set. Every register the block allocator hands out survives the call, so a block keeps
// its cached values; it only has to write back the VU0 registers itself.
static void _DynGen_Vu0ThunkCall(void (*emit_call)())
{
	using namespace oak::util;
	constexpr u32 kGprArea = 14 * 8;
	constexpr u32 kFrame = kGprArea + 28 * 16;
	static_assert(kFrame % 16 == 0);
	// Q8 and Q9 hold their constants in the half that C code preserves.
	static constexpr u8 kVectors[28] = {0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29};
	const auto each_pair = [](bool save) {
		for (u32 i = 0; i < 14; i += 2)
		{
			const oak::XReg a = oakXRegister(3 + i), b = i == 12 ? X30 : oakXRegister(4 + i);
			if (save)
				oakAsm->STP(a, b, SP, oak::SOffset<10, 3>(i * 8));
			else
				oakAsm->LDP(a, b, SP, oak::SOffset<10, 3>(i * 8));
		}
		for (u32 i = 0; i < 28; i += 2)
		{
			const oak::QReg a = oakQRegister(kVectors[i]), b = oakQRegister(kVectors[i + 1]);
			if (save)
				oakAsm->STP(a, b, SP, oak::SOffset<11, 4>(kGprArea + i * 16));
			else
				oakAsm->LDP(a, b, SP, oak::SOffset<11, 4>(kGprArea + i * 16));
		}
	};
	oakAsm->SUB(SP, SP, kFrame);
	each_pair(true);
	emit_call();
	recReloadReccycle(); // the call moves cpuRegs.cycle and nextEventCycle
	each_pair(false);
	oakAsm->ADD(SP, SP, kFrame);
	oakAsm->RET();
}

static void _DynGen_Vu0ThunksOaknut()
{
	using namespace oak::util;
	oakAlignAsmPtr();
	g_eeVu0FinishThunk = oakGetCurrentCodePointer();
	recFlushReccycle();
	_DynGen_Vu0ThunkCall([]() { oakEmitCall(reinterpret_cast<const void*>(_vu0FinishMicro)); });

	static bool s_interlocked;
	for (const bool interlocked : {false, true})
	{
		s_interlocked = interlocked;
		oakAlignAsmPtr();
		g_eeVu0SyncThunk[interlocked] = oakGetCurrentCodePointer();
		oak::Label run;
		recFlushReccycle(); // leaves cpuRegs.cycle in W17
		oakLoad32(OAK_WSCRATCH, {X27, static_cast<s64>(offsetof(cpuRegistersPack, vuRegs[0].cycle))});
		oakAsm->SUB(OAK_WSCRATCH, OAK_WSCRATCH2, OAK_WSCRATCH);
		oakAsm->CMP(OAK_WSCRATCH, 4);
		oakAsm->B(oak::Cond::GE, run);
		oakAsm->RET();
		oakAsm->l(run);
		_DynGen_Vu0ThunkCall([]() {
			oakMoveAddressToReg(X0, &CpuVU0);
			oakAsm->LDR(X0, X0);
			oakAsm->MOV(W1, s_interlocked ? 1 : 0);
			oakEmitCall(reinterpret_cast<const void*>(BaseVUmicroCPU::ExecuteBlockJIT));
		});
	}
}

static void _DynGen_DispatchersOaknut()
{
	const u8* start = oakGetCurrentCodePointer();

	DispatcherEvent = _DynGen_DispatcherEventOaknut();
	DispatcherReg = _DynGen_DispatcherRegOaknut();
	ExitEventOrReg = _DynGen_ExitEventOrRegOaknut();

	JITCompile = _DynGen_JITCompileOaknut();
	ReturnMissJr = _DynGen_ReturnMissJrOaknut(); // before the code that puts its address on the stack
	EnterRecompiledCode = _DynGen_EnterRecompiledCodeOaknut();
	DispatchBlockDiscard = _DynGen_DispatchBlockDiscardOaknut();
	DispatchPageReset = _DynGen_DispatchPageResetOaknut();
	ReturnEvent = _DynGen_ReturnEventOaknut();
	CallEvent = _DynGen_CallEventOaknut();
	_DynGen_Vu0ThunksOaknut();

	recBlocks.SetJITCompile(DispatcherReg); // for a link that names no way of its own: JITCompile needs the pc in W0
	recBlocks.SetDispatcherReg(DispatcherReg);

	Perf::any.Register(start, static_cast<u32>(oakGetCurrentCodePointer() - start), "EE Dispatcher Oaknut");
}


//////////////////////////////////////////////////////////////////////////////////////////
//

static __ri void ClearRecLUT(BASEBLOCK* base, int memsize)
{
	for (int i = 0; i < memsize / (int)sizeof(uptr); i++)
		base[i].SetFnptr((uptr)JITCompile);
}

static void recReserveRAM()
{
	recLutSize = (Ps2MemSize::ExposedRam + Ps2MemSize::Rom + Ps2MemSize::Rom1 + Ps2MemSize::Rom2) * wordsize / 4;

	if (recRAMCopy.size() != Ps2MemSize::ExposedRam)
		recRAMCopy.resize(Ps2MemSize::ExposedRam);

	if (recLutReserve_RAM.size() != recLutSize)
		recLutReserve_RAM.resize(recLutSize);

	BASEBLOCK* basepos = reinterpret_cast<BASEBLOCK*>(recLutReserve_RAM.data());
	recRAM = basepos;
	basepos += (Ps2MemSize::ExposedRam / 4);
	recROM = basepos;
	basepos += (Ps2MemSize::Rom / 4);
	recROM1 = basepos;
	basepos += (Ps2MemSize::Rom1 / 4);
	recROM2 = basepos;
	basepos += (Ps2MemSize::Rom2 / 4);

	for (int i = 0; i < 0x10000; i++)
		recLUT_SetPage(recLUT, 0, 0, 0, i, 0);

	for (int i = 0x0000; i < (int)(Ps2MemSize::ExposedRam / 0x10000); i++)
	{
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0x0000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0x2000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0x3000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0x8000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0xa000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0xb000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0xc000, i, i);
		recLUT_SetPage(recLUT, hwLUT, recRAM, 0xd000, i, i);
	}

	for (int i = 0x1fc0; i < 0x2000; i++)
	{
		recLUT_SetPage(recLUT, hwLUT, recROM, 0x0000, i, i - 0x1fc0);
		recLUT_SetPage(recLUT, hwLUT, recROM, 0x8000, i, i - 0x1fc0);
		recLUT_SetPage(recLUT, hwLUT, recROM, 0xa000, i, i - 0x1fc0);
	}

	for (int i = 0x1e00; i < 0x1e40; i++)
	{
		recLUT_SetPage(recLUT, hwLUT, recROM1, 0x0000, i, i - 0x1e00);
		recLUT_SetPage(recLUT, hwLUT, recROM1, 0x8000, i, i - 0x1e00);
		recLUT_SetPage(recLUT, hwLUT, recROM1, 0xa000, i, i - 0x1e00);
	}

	for (int i = 0x1e40; i < 0x1e80; i++)
	{
		recLUT_SetPage(recLUT, hwLUT, recROM2, 0x0000, i, i - 0x1e40);
		recLUT_SetPage(recLUT, hwLUT, recROM2, 0x8000, i, i - 0x1e40);
		recLUT_SetPage(recLUT, hwLUT, recROM2, 0xa000, i, i - 0x1e40);
	}
}

static void recEnterSlab(u8* base)
{
	s_slabBase = base;
	recPtr = base;
	s_coldLimit = base + kEeSlabSize;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleSlabSize != 0)
		s_coldLimit = base + s_oracleSlabSize;
#endif
	s_hotLimit = s_coldLimit - kEeColdChunkSize;
	s_coldPtr = s_hotLimit;
	s_slabNumber++;
}

static void recInitSlabsFrom(u8* after_dispatchers)
{
	const uintptr_t aligned = (reinterpret_cast<uintptr_t>(after_dispatchers) + 4095u) & ~uintptr_t{4095u};
	u8* const first_slab = reinterpret_cast<u8*>(aligned);
	const size_t slab_count = static_cast<size_t>(SysMemory::GetEERecEnd() - first_slab) / kEeSlabSize;
	s_thunkSpillPtr = first_slab + slab_count * kEeSlabSize;
	s_thunkInSpill = false;
	pxAssertRel(slab_count > 0 && s_thunkSpillPtr + kEeHotBlockReserve <= SysMemory::GetEERecEnd(),
		"EE code cache is too small for its dispatchers");
	s_leftSlabsHotBytes = 0;
	s_coldBytes = 0;
	s_slabNumber = 0;
	recEnterSlab(first_slab);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	// One-shot placement, so a reset under test comes back to a normal empty cache.
	if (s_oracleLastSlab)
		recEnterSlab(first_slab + (slab_count - 1) * kEeSlabSize);
	if (s_oracleHotRoom != 0)
		recPtr = s_hotLimit - s_oracleHotRoom;
	s_oracleLastSlab = false;
	s_oracleHotRoom = 0;
#endif
	s_eeRecHighWater = recPtr;
}

static void recLeaveSlabOrRequestReset()
{
	u8* const next_slab = s_slabBase + kEeSlabSize;
	if (next_slab + kEeSlabSize > SysMemory::GetEERecEnd())
	{
		if (!std::exchange(eeRecNeedsReset, true))
			s_fullResets++;
		return;
	}
	s_leftSlabsHotBytes += static_cast<u64>(recPtr - s_slabBase);
	recEnterSlab(next_slab);
}

static bool recNeedsColdChunk()
{
	return static_cast<size_t>(s_coldLimit - s_coldPtr) < kEeColdBlockReserve;
}

static bool recSlabHasRoom()
{
	return static_cast<size_t>(s_hotLimit - recPtr) >= kEeHotBlockReserve + (recNeedsColdChunk() ? kEeColdChunkSize : 0);
}

static void recAdvanceSlabOrRequestReset()
{
	const bool need_chunk = recNeedsColdChunk();
	if (!recSlabHasRoom())
	{
		recLeaveSlabOrRequestReset();
	}
	else if (need_chunk)
	{
		s_coldLimit = s_hotLimit;
		s_hotLimit -= kEeColdChunkSize;
		s_coldPtr = s_hotLimit;
	}
}

// One line per reset of a used cache: how much of it was hot and cold code, and how often it has
// been reset because it was full. Read it with: logcat -s EmuCoreX | grep EE_JIT_RESET
static void recLogSlabUse()
{
	if (!s_slabBase || (recPtr == s_slabBase && s_leftSlabsHotBytes == 0))
		return;
	const u32 hot_kb = static_cast<u32>((s_leftSlabsHotBytes + static_cast<u64>(recPtr - s_slabBase)) >> 10);
	const u32 cold_kb = static_cast<u32>(s_coldBytes >> 10);
	__android_log_print(ANDROID_LOG_INFO, "EmuCoreX", "EE_JIT_RESET hot_kb=%u cold_kb=%u slabs=%u full_resets=%u",
		hot_kb, cold_kb, s_slabNumber, s_fullResets);
}

static void recReserve()
{
	recPtr = SysMemory::GetEERec();
	s_slabBase = nullptr;
	s_hotLimit = nullptr;
	s_coldPtr = nullptr;
	s_coldLimit = nullptr;
	s_eeRecHighWater = nullptr;
	recReserveRAM();

	pxAssertRel(!s_pInstCache, "InstCache not allocated");
	s_nInstCacheSize = 128;
	s_pInstCache = (EEINST*)malloc(sizeof(EEINST) * s_nInstCacheSize);
	if (!s_pInstCache)
		pxFailRel("Failed to allocate R5900 InstCache array");
}

// Manual protection follows the host page size. This matters on Android devices
// with 16 KiB pages, where protecting one host page covers four PS2 4 KiB pages.
alignas(16) static u16 manual_page[Ps2MemSize::TotalRam >> __pageshift];
alignas(16) static u32 manual_slow_page[Ps2MemSize::TotalRam >> __pageshift];
static void recListReset();

alignas(16) static u8 manual_counter[Ps2MemSize::TotalRam >> __pageshift];

////////////////////////////////////////////////////
static int recWantedEePins()
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleEePins >= 0)
		return s_oracleEePins;
#endif
	return static_cast<int>(std::size(kEePins));
}

static void recResetRaw()
{
	u8* const old_high_water = s_eeRecHighWater ? s_eeRecHighWater : recPtr;
	u8* const cache_start = SysMemory::GetEERec();
	const u64 discarded_host_bytes = (old_high_water && old_high_water > cache_start) ?
		static_cast<u64>(old_high_water - cache_start) : 0;
	JitProfiler::RecordCodeCacheReset(0, discarded_host_bytes);
	recLogSlabUse();
	if (CHECK_EXTRAMEM != extraRam)
	{
		recReserveRAM();
		extraRam = !extraRam;
	}

	EE::Profiler.Reset();
	g_eePinCount = recWantedEePins();

    oakSetAsmPtr(SysMemory::GetEERec(), _4kb);
    oakStartBlock();

	_DynGen_DispatchersOaknut();

	recPtr = oakEndBlock();

    // recVTLB => iR5900LoadStore
    recPtr = vtlb_DynGenDispatchers(recPtr);
	recInitSlabsFrom(recPtr);
	SysMemory::DiscardCodeCachePages(s_slabBase, old_high_water);

	ClearRecLUT(reinterpret_cast<BASEBLOCK*>(recLutReserve_RAM.data()), recLutSize);
	recRAMCopy.fill(0);

	maxrecmem = 0;

	if (s_pInstCache)
		memset(s_pInstCache, 0, sizeof(EEINST) * s_nInstCacheSize);

	recBlocks.Reset();
	recForgetWaitLoops();
	s_inlineUses.clear();
	vtlb_ClearLoadStoreInfo();
	recListReset();

	g_branch = 0;
	recResetSelfLoopState();
	recResetSuperblockState();

	memset(manual_page, 0, sizeof(manual_page));
	memset(manual_slow_page, 0, sizeof(manual_slow_page));
	memset(manual_counter, 0, sizeof(manual_counter));
}

void recShutdown()
{
	recRAMCopy.deallocate();
	recLutReserve_RAM.deallocate();

	recBlocks.Reset();

	recRAM = recROM = recROM1 = recROM2 = nullptr;

	safe_free(s_pInstCache);
	s_nInstCacheSize = 0;

	recPtr = nullptr;
	s_slabBase = nullptr;
	s_hotLimit = nullptr;
	s_coldPtr = nullptr;
	s_coldLimit = nullptr;
	s_eeRecHighWater = nullptr;
	s_thunkSpillPtr = nullptr;
}

void recStep()
{
}

static fastjmp_buf m_SetJmp_StateCheck;

static void recExitExecution()
{
	recExitExecutionImmediate();
}

void recExitExecutionImmediate()
{
	fastjmp_jmp(&m_SetJmp_StateCheck, 1);
}

static void recSafeExitExecution()
{
	// If we're currently processing events, we can't safely jump out of the recompiler here, because we'll
	// leave things in an inconsistent state. So instead, we flag it for exiting once cpuEventTest() returns.
	// Exiting in the middle of a rec block with the registers unsaved would be a bad idea too..
	eeRecExitRequested = true;

	// Force an event test at the end of this block.
	if (!eeEventTestIsActive)
	{
		// EE is running.
		cpuRegs.nextEventCycle = 0;
	}
	else
	{
		// IOP might be running, so break out if so.
		if (psxRegs.iopCycleEE > 0)
		{
			psxRegs.iopBreak += psxRegs.iopCycleEE; // record the number of cycles the IOP didn't run.
			psxRegs.iopCycleEE = 0;
		}
	}
}

static void recResetEE()
{
	if (eeCpuExecuting)
	{
		// get outta here as soon as we can
		eeRecNeedsReset = true;
		recSafeExitExecution();
		return;
	}

	recResetRaw();
}

static void recCancelInstruction()
{
	pxFailRel("recCancelInstruction() called, this should never happen!");
}

static void recCompileListed();

static void recExecute()
{
	// Reset before we try to execute any code, if there's one pending.
	// We need to do this here, because if we reset while we're executing, it sets the "needs reset"
	// flag, which triggers a JIT exit (the fastjmp_set below), and eventually loops back here.
	// When recRecompile triggers a mid-execution cache reset (jmp_res == 2), unwind any live
	// BL/RET host stack frames cleanly and re-enter EnterRecompiledCode with an empty stack.
	for (;;)
	{
		if (eeRecNeedsReset)
		{
			eeRecNeedsReset = false;
			recResetRaw();
		}
		recCompileListed();

		// setjmp will save the register context and will return 0
		// A call to longjmp will restore the context (included the eip/rip)
		// but will return the longjmp 2nd parameter (here 1 exit, 2 re-enter)
		const int jmp_res = fastjmp_set(&m_SetJmp_StateCheck);
		if (jmp_res == 0)
		{
			eeCpuExecuting = true;
			((void (*)())EnterRecompiledCode)();
		}

		eeCpuExecuting = false;
		if (jmp_res == 2)
			continue;
		break;
	}

	EeBlockList::Save();

	EE::Profiler.Print();
}

////////////////////////////////////////////////////
void R5900::Dynarec::OpcodeImpl::recSYSCALL()
{
	EE::Profiler.EmitOp(eeOpcode::SYSCALL);
	if (GPR_IS_CONST1(3))
	{
		// If it's FlushCache or iFlushCache, we can skip it since we don't support cache in the JIT.
		if (g_cpuConstRegs[3].UC[0] == 0x64 || g_cpuConstRegs[3].UC[0] == 0x68)
		{
			// Emulate the amount of cycles it takes for the exception handlers to run
			// This number was found by using github.com/F0bes/flushcache-cycles
			s_nBlockCycles += 5650;
			return;
		}
	}

	// x86: iR5900.cpp:792 recCall(Interpreter SYSCALL); the interpreter raises the exception.
	recCall(R5900::Interpreter::OpcodeImpl::SYSCALL);
	g_branch = 2; // Indirect branch with event check.
}

////////////////////////////////////////////////////
void R5900::Dynarec::OpcodeImpl::recBREAK()
{
	EE::Profiler.EmitOp(eeOpcode::BREAK);

	// x86: iR5900.cpp:799 recCall(Interpreter BREAK)
	recCall(R5900::Interpreter::OpcodeImpl::BREAK);
	g_branch = 2; // Indirect branch with event check.
}

// Size is in dwords (4 bytes)
void recClear(u32 addr, u32 size)
{
	if ((addr) >= maxrecmem || !(recLUT[(addr) >> 16] + (addr & ~0xFFFFUL)))
		return;

	addr = HWADDR(addr);

	std::vector<u32> users;
	for (u32 page = addr >> 12; !s_inlineUses.empty() && page <= (addr + (size << 2) - 1) >> 12; ++page)
	{
		const auto uses = s_inlineUses.find(page);
		if (uses == s_inlineUses.end())
			continue;
		std::erase_if(uses->second, [&](const EeInlineUse& use) {
			if (use.end <= addr || use.start >= addr + (size << 2))
				return false;
			users.push_back(use.user);
			return true;
		});
		if (uses->second.empty())
			s_inlineUses.erase(uses);
	}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleInline == 2)
		users.clear();
#endif
	for (const u32 user : users)
		recClear(user, 1);

    u32 addr_size = addr + (size << 2); // // size * 4
	int blockidx = recBlocks.LastIndex(addr_size - 4);

	if (blockidx == -1)
		return;

	// Blocks may overlap, so a block that ends before `addr` does not mean that the ones before it do. None is longer than
	// its page, but for a delay slot: the first word of a page may belong to any block of the page before.
	const u32 lowest = addr < 4 ? 0 : (addr - 4) & ~0xfffu;
	for (; blockidx >= 0; --blockidx)
	{
		const BASEBLOCKEX* const block = recBlocks[blockidx];
		if (block->startpc < lowest)
			break;
		BASEBLOCK* const entry = PC_GETBLOCK(block->startpc);
		if (entry == s_pCurBlock || block->startpc + (block->size << 2) <= addr)
			continue;
		entry->SetFnptr((uptr)JITCompile);
		recBlocks.Remove(blockidx, blockidx);
	}
}


static int* s_pCode;

void SetBranchReg()
{
	g_branch = 1;
	pxAssert(!x86regs[EE_HOST_RAX].inuse);
	recFlushForBlockExit();

	iBranchTest(0xffffffff, true);
}

void SetBranchImm(u32 imm)
{
	g_branch = 1;

	pxAssert(imm);

	if (s_loopPinCount > 0 && s_loopHeaderPtr != nullptr && s_loopBackedgeSite == nullptr &&
		imm == s_loopStartPc && !(EmuConfig.Speedhacks.WaitLoop && s_nBlockFF && imm == s_branchTo))
	{
		const u32 kept = recSettleEePins(true);
		for (u32 i = 0; i < iREGCNT_GPR; ++i)
		{
			// What is left in the registers of kEePins belongs to the loop, also without the mark: that is lost when the guest
			// register becomes a constant and is written again. Nothing but the host register has its value then, and the way
			// out of the loop jumps over a store from here.
			if (x86regs[i].inuse && !x86regs[i].looppin && !_isEePinHost(static_cast<int>(i)))
				_freeX86reg(static_cast<int>(i));
		}
		for (u32 i = 0; i < EE_XMM_COUNT; ++i)
		{
			if (xmmregs[i].inuse)
				_freeXMMreg(static_cast<int>(i));
		}

		// Flush and delete non-pinned constant registers only.
		for (u32 r = 1; r < 32; ++r)
		{
			if ((s_loopPinGuestMask & (1u << r)) != 0)
				continue;
			if (GPR_IS_CONST1(r))
			{
				_flushConstReg(static_cast<int>(r));
				GPR_DEL_CONST(r);
			}
		}

		bool pin_dirty[std::size(s_loopPins)] = {};
		for (int p = 0; p < s_loopPinCount; ++p)
		{
			const u8 g = s_loopPins[p].guest;
			const u8 h = s_loopPins[p].host;
			pin_dirty[p] = s_loopPins[p].written;

			if (x86regs[h].inuse && x86regs[h].type == X86TYPE_GPR && x86regs[h].reg == g && !GPR_IS_CONST1(g))
			{
				if (x86regs[h].mode & MODE_WRITE)
					pin_dirty[p] = true;
				continue;
			}

			// Do not mark x86regs[h].inuse = 1 here: on swap==true conditional branches,
			// the sibling not-taken exit skips over this repair code and must not assume
			// host register h holds guest register g.
			if (GPR_IS_CONST1(g))
			{
				if (GPR_IS_DIRTY_CONST(g))
					pin_dirty[p] = true;
				recBeginOaknutEmit();
				oakAsm->MOV(oakXRegister(h), g_cpuConstRegs[g].UD[0]);
				recEndOaknutEmit();
				g_cpuFlushedConstReg |= (1u << g);
				GPR_DEL_CONST(g);
			}
			else
			{
				recBeginOaknutEmit();
				oakLoad64(oakXRegister(h), {oak::util::X27, eeGpr128Offset(g)});
				recEndOaknutEmit();
			}
		}

		iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(scaleblockcycles());
		u8* event_branch = recEventBranchPatchpoint_emit_oaknut();

		// Round again without an event; otherwise the stub, which is right behind. Removing the block turns the branch
		// into a jump to the stub.
		s_loopBackedgeSite = event_branch;
		oakPatchCondBranch(event_branch, s_loopHeaderPtr, oak::Cond::MI, false);
		s_loopBackedgeStub = oakGetCurrentCodePointer();

		recBeginOaknutEmit();
		for (int p = 0; p < s_loopPinCount; ++p)
		{
			if (pin_dirty[p])
				oakStore64(oakXRegister(s_loopPins[p].host), {oak::util::X27, eeGpr128Offset(s_loopPins[p].guest)});
		}
		oakAsm->MOV(OAK_WSCRATCH, imm);
		oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
		oakAsm->CMP(oak::util::W24, 0);
		oakEmitCondBranch(oak::Cond::PL, DispatcherEvent);
		oakEmitJmp(DispatcherReg);
		recEndOaknutEmit();

		recTakeBackEePins(kept);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleSelfLoopBackedgesEmitted++;
#endif
		return;
	}

	// end the current block
	recFlushForBlockExit();
	iBranchTest(imm);
}

// The link of a call is needed twice, for $ra and for the frame of the host return stack. If the exit still has to write it,
// this keeps the flush from doing so, and recLink_emit_oaknut writes both from one register. If $ra has a host register of
// its own, the frame is made from that one.
static bool recTakeLink(u32 ret_pc)
{
	if (!GPR_IS_CONST1(31) || g_cpuConstRegs[31].UD[0] != ret_pc || _isLoopPinnedGPR(31))
		return false;
	if (_eePinHost(31) >= 0)
		return true;
	if (g_cpuFlushedConstReg & (1u << 31))
		return false;
	g_cpuFlushedConstReg |= 1u << 31;
	return true;
}

// After the flush. Returns the register with the link.
static oak::XReg recLink_emit_oaknut(u32 ret_pc, bool link_taken)
{
	if (const int pin = _eePinHost(31); link_taken && pin >= 0)
	{
		if (RETSTACK_ORACLE_BREAK(8))
		{
			recBeginOaknutEmit();
			oakAsm->MOV(oakXRegister(pin), 0);
			recEndOaknutEmit();
		}
		return oakXRegister(pin);
	}
	recBeginOaknutEmit();
	oakAsm->MOV(OAK_WSCRATCH2, ret_pc);
	if (link_taken && !RETSTACK_ORACLE_BREAK(8))
		oakStore64(OAK_XSCRATCH2, {oak::util::X27, eeGpr128Offset(31)});
	recEndOaknutEmit();
	return OAK_XSCRATCH2;
}

// After the events of a call that came late: goes on with it if they left its target in W0. The frame must name the
// place where the call returns to, whatever the events did to $ra.
static void recCallAfterEvent_emit_oaknut(oak::WReg target, oak::XReg link, u32 ret_pc, const u8* call)
{
	oakAsm->CMP(oak::util::W0, target);
	oakAsm->MOV(OAK_WSCRATCH2, ret_pc);
	if (link.index() != OAK_XSCRATCH2.index())
		oakAsm->CCMP(link, OAK_XSCRATCH2, 0, oak::Cond::EQ);
	oakEmitCondBranch(oak::Cond::EQ, call);
	oakEmitJmp(DispatcherReg); // an interrupt came first
}

// A JAL whose function goes on in the same block: the frame of the host return stack, for the JR of the function. A BL makes
// it, over the one jump that is there for the way back: the host counts its calls and returns too, and without it would
// guess this return and those of all the callers wrong.
static void recPushTailReturn_emit_oaknut(u32 ret_pc)
{
	const bool link_taken = recTakeLink(ret_pc);
	if (const int pin = _eePinHost(31); link_taken && pin >= 0)
	{
		// No flush comes before the function: $ra goes into its register here.
		pxAssert(!x86regs[pin].inuse);
		recBeginOaknutEmit();
		oakAsm->MOV(oakXRegister(pin), ret_pc);
		recEndOaknutEmit();
		GPR_DEL_CONST(31);
		for (int p = 0; p < g_eePinCount; ++p)
		{
			if (kEePins[p].guest == 31)
				recMarkEePin(p);
		}
	}
	const oak::XReg link = recLink_emit_oaknut(ret_pc, link_taken);
	oak::Label function;
	recBeginOaknutEmit();
	oakAsm->BL(function);
	recEndOaknutEmit();
	s_tailReturnSite = recBlockLinkPatchpoint_emit_oaknut();
	s_tailReturnPc = ret_pc;
	recBeginOaknutEmit();
	oakAsm->l(function);
	oakAsm->STP(link, oak::util::X30, oak::util::SP, oak::PreIndexed{}, oak::SOffset<10, 3>(-16));
	recEndOaknutEmit();
}

static bool recCanFollow(u32 ret_pc)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleFollow == 0)
		return false;
#endif
	return !s_sbEmittingColdStubs && recHasColdRoom() && (ret_pc & 0xfff) != 0 && !EmuConfig.Gamefixes.GoemonTlbHack &&
		!HangTrace::IsActive() && PC_GETBLOCK(ret_pc)->GetFnptr() == reinterpret_cast<uptr>(JITCompile) &&
		HWADDR(ret_pc) != VMManager::Internal::GetCurrentELFEntryPoint() &&
		(!g_eeloadMain || HWADDR(ret_pc) != HWADDR(g_eeloadMain)) && (!g_eeloadExec || HWADDR(ret_pc) != HWADDR(g_eeloadExec));
}

static void recEmitTailReturn();

// The cold part of a call whose return code follows it: its events first.
static void recEmitFollowedCall(const EeColdCode&)
{
	EeFollow& f = s_follow;
	if (f.target)
		recStoreGuestPc_emit_oaknut(f.target);
	else
	{
		oakAsm->MOV(oak::util::W21, oakWRegister(EE_HOST_RAX));
		if (RETSTACK_ORACLE_BREAK(12))
			oakAsm->ADD(oak::util::W21, oak::util::W21, 8);
		oakStore32(oak::util::W21, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	}
	oakEmitCall(CallEvent);
	if (f.target)
		oakAsm->MOV(OAK_WSCRATCH, f.target);
	if (RETSTACK_ORACLE_BREAK(2))
	{
		oakAsm->MOV(OAK_WSCRATCH2, f.pc);
		oakEmitJmp(f.again);
	}
	recCallAfterEvent_emit_oaknut(f.target ? OAK_WSCRATCH : oak::util::W21, oakXRegister(f.link), f.pc, f.again);
	f.unlinked = recUnlinkedStub_emit_oaknut(f.pc, DispatcherReg);
	if (f.target)
		recBlocks.LinkCall(HWADDR(f.target), reinterpret_cast<s32*>(f.call_site), recUnlinkedStub_emit_oaknut(f.target, DispatcherReg));
	recEmitTailReturn();
}

static void recEmitTailReturn()
{
	if (!s_tailReturnSite)
		return;
	recBlocks.Link(HWADDR(s_tailReturnPc), reinterpret_cast<s32*>(s_tailReturnSite), recUnlinkedStub_emit_oaknut(s_tailReturnPc, DispatcherReg));
	s_tailReturnSite = nullptr;
}

void SetBranchCallImm(u32 imm, u32 ret_pc)
{
	// JAL .+8 (get-PC idiom), self-loop pins, and WaitLoop must stay on plain SetBranchImm
	// so they never push an unmatched host return frame.
	if (imm == ret_pc ||
		(s_loopPinCount > 0 && s_loopHeaderPtr != nullptr && s_loopBackedgeSite == nullptr && imm == s_loopStartPc) ||
		(EmuConfig.Speedhacks.WaitLoop && s_nBlockFF && imm == s_branchTo))
	{
		SetBranchImm(imm);
		return;
	}

	g_branch = 1;
	pxAssert(imm);

	const bool link_taken = recTakeLink(ret_pc);
	recFlushForBlockExit();
	const oak::XReg link = recLink_emit_oaknut(ret_pc, link_taken);
	const bool follow = recCanFollow(ret_pc);

	iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(scaleblockcycles());
	u8* event_branch = recEventBranchPatchpoint_emit_oaknut();

	oak::Label resume_label;
	recBeginOaknutEmit();
	const u8* const call_after_event = oakGetCurrentCodePointer(); // with the link in its register
	oakAsm->ADR(OAK_XSCRATCH, resume_label);
	oakAsm->STP(link, OAK_XSCRATCH, oak::util::SP, oak::PreIndexed{}, oak::SOffset<10, 3>(-16));
	recEndOaknutEmit();

	u8* call_patch = recBlockLinkPatchpoint_emit_oaknut();

	recBeginOaknutEmit();
	oakAsm->l(resume_label);
	recEndOaknutEmit();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleEeRetStackCallImm++;
#endif
	if (follow)
	{
		s_follow = {ret_pc, imm, call_after_event, call_patch, static_cast<u8>(link.index()), nullptr};
		recAddColdCode({recEmitFollowedCall, event_branch, call_after_event, oak::Cond::PL, {}});
		return;
	}
	u8* resume_patch = recBlockLinkPatchpoint_emit_oaknut();
	recBlocks.Link(HWADDR(ret_pc), reinterpret_cast<s32*>(resume_patch), recUnlinkedStub_emit_oaknut(ret_pc, DispatcherReg));

	const void* const unlinked = recUnlinkedStub_emit_oaknut(imm, DispatcherReg);
	recBlocks.LinkCall(HWADDR(imm), reinterpret_cast<s32*>(call_patch), unlinked);

	oakPatchCondBranch(event_branch, oakGetCurrentCodePointer(), oak::Cond::PL, false);
	recBeginOaknutEmit();
	recStoreGuestPc_emit_oaknut(imm);
	oakEmitCall(CallEvent);
	oakAsm->MOV(OAK_WSCRATCH, imm);
	if (RETSTACK_ORACLE_BREAK(2))
	{
		oakAsm->MOV(OAK_WSCRATCH2, ret_pc);
		oakEmitJmp(call_after_event);
	}
	recCallAfterEvent_emit_oaknut(OAK_WSCRATCH, link, ret_pc, call_after_event);
	recEndOaknutEmit();
}

void SetBranchCallReg(u32 ret_pc)
{
	g_branch = 1;
	pxAssert(!x86regs[EE_HOST_RAX].inuse);
	const bool link_taken = recTakeLink(ret_pc);
	recFlushForBlockExit();
	const oak::XReg link = recLink_emit_oaknut(ret_pc, link_taken);
	const bool follow = recCanFollow(ret_pc);

	iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(scaleblockcycles());
	u8* event_branch = recEventBranchPatchpoint_emit_oaknut();

	oak::Label resume_label;
	recBeginOaknutEmit();
	const u8* const call_after_event = oakGetCurrentCodePointer(); // with the link in its register
	oakAsm->ADR(OAK_XSCRATCH, resume_label);
	oakAsm->STP(link, OAK_XSCRATCH, oak::util::SP, oak::PreIndexed{}, oak::SOffset<10, 3>(-16));
	oakEmitDispatcherRegCallFromW0();
	oakAsm->l(resume_label);
	recEndOaknutEmit();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleEeRetStackCallReg++;
#endif
	if (follow)
	{
		s_follow = {ret_pc, 0, call_after_event, nullptr, static_cast<u8>(link.index()), nullptr};
		recAddColdCode({recEmitFollowedCall, event_branch, call_after_event, oak::Cond::PL, {}});
		return;
	}

	u8* resume_patch = recBlockLinkPatchpoint_emit_oaknut();
	recBlocks.Link(HWADDR(ret_pc), reinterpret_cast<s32*>(resume_patch), recUnlinkedStub_emit_oaknut(ret_pc, DispatcherReg));

	oakPatchCondBranch(event_branch, oakGetCurrentCodePointer(), oak::Cond::PL, false);
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::W21, oakWRegister(EE_HOST_RAX));
	if (RETSTACK_ORACLE_BREAK(12))
		oakAsm->ADD(oak::util::W21, oak::util::W21, 8);
	oakStore32(oak::util::W21, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	oakEmitCall(CallEvent);
	recCallAfterEvent_emit_oaknut(oak::util::W21, link, ret_pc, call_after_event);
	recEndOaknutEmit();
}

// Whether a return whose delay slot comes next can take its target from the host register of $ra, after the slot.
bool recReturnsFromPin()
{
	const u32 slot = memRead32(pc), op = slot >> 26;
	return _eePinHost(31) >= 0 && op != 16 && !(op == 0 && ((slot & 63) == 12 || (slot & 63) == 13)) &&
		(recWrittenGPR(slot) != 31 || RETSTACK_ORACLE_BREAK(13));
}

void SetBranchReturn(bool from_pin)
{
	g_branch = 1;
	pxAssert(from_pin || !x86regs[EE_HOST_RAX].inuse);

	recFlushForBlockExit();
	const oak::WReg target = oakWRegister(from_pin ? _eePinHost(31) : EE_HOST_RAX);

	iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(scaleblockcycles());
	u8* event_branch = recEventBranchPatchpoint_emit_oaknut();

	oak::Label ret_miss;
	recBeginOaknutEmit();
	oakAsm->LDP(OAK_XSCRATCH2, oak::util::X30, oak::util::SP, oak::PostIndexed{}, oak::SOffset<10, 3>(16));
	oakAsm->CMP(target, OAK_WSCRATCH2);
	oakAsm->B(oak::Cond::NE, ret_miss);
	oakAsm->RET();
	oakAsm->l(ret_miss); // the frame stays
	oakAsm->STP(OAK_XSCRATCH2, oak::util::X30, oak::util::SP, oak::PreIndexed{}, oak::SOffset<10, 3>(-16));
	if (from_pin)
		oakAsm->MOV(oak::util::W0, target);
	oakEmitJmp(ReturnMissJr);
	recEndOaknutEmit();

	oakPatchCondBranch(event_branch, oakGetCurrentCodePointer(), oak::Cond::PL, false);
	recBeginOaknutEmit();
	if (from_pin)
		oakAsm->MOV(oak::util::W0, target);
	oakEmitJmp(ReturnEvent);
	recEndOaknutEmit();

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleEeRetStackReturns++;
#endif
}

u8* recBeginThunk()
{
	// Move on when the slab is full; if no slab remains, request a reset. The reset waits for the
	// next block compile, and compiled blocks can keep faulting until then.
	if (recPtr + kEeThunkReserve > s_hotLimit)
		recLeaveSlabOrRequestReset();
	s_thunkInSpill = recPtr + kEeThunkReserve > s_hotLimit;
	if (s_thunkInSpill)
	{
		if (s_thunkSpillPtr + kEeThunkReserve > SysMemory::GetEERecEnd())
			pxFailRel("EE code cache has no room left for fastmem thunks");
		oakSetAsmPtr(s_thunkSpillPtr, kEeThunkReserve);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleThunkSpills++;
#endif
		return oakStartBlock();
	}

	oakSetAsmPtr(recPtr, kEeThunkReserve);
	recPtr = oakStartBlock();
	return recPtr;
}

u8* recEndThunk()
{
	u8* block_end = oakEndBlock();

	pxAssert(s_thunkInSpill || block_end <= s_hotLimit);
	pxAssert(block_end <= SysMemory::GetEERecEnd());
	(s_thunkInSpill ? s_thunkSpillPtr : recPtr) = block_end;
	if (block_end > s_eeRecHighWater)
		s_eeRecHighWater = block_end;
	return block_end;
}

bool TrySwapDelaySlot(u32 rs, u32 rt, u32 rd, bool allow_loadstore)
{
#if 1
	if (g_recompilingDelaySlot)
		return false;

	const u32 opcode_encoded = *(u32*)PSM(pc);
	if (opcode_encoded == 0)
	{
		recompileNextInstruction(true, true);
		return true;
	}

	//std::string disasm;
	//disR5900Fasm(disasm, opcode_encoded, pc, false);

	const u32 opcode_rs = ((opcode_encoded >> 21) & 0x1F);
	const u32 opcode_rt = ((opcode_encoded >> 16) & 0x1F);
	const u32 opcode_rd = ((opcode_encoded >> 11) & 0x1F);

	// The link of a JALR is written before its delay slot runs, so a slot that reads or writes that register stays behind it.
	if (rd != 0 && (rd == opcode_rs || rd == opcode_rt || (rd == opcode_rd && ((opcode_encoded >> 26) == 0 || (opcode_encoded >> 26) == 28))))
		return false;

	switch (opcode_encoded >> 26)
	{
		case 8: // ADDI
		case 9: // ADDIU
		case 10: // SLTI
		case 11: // SLTIU
		case 12: // ANDIU
		case 13: // ORI
		case 14: // XORI
		case 24: // DADDI
		case 25: // DADDIU
		{
			if ((rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && (rd == opcode_rs || rd == opcode_rt)))
				goto is_unsafe;
		}
		break;

		case 26: // LDL
		case 27: // LDR
		case 30: // LQ
		case 31: // SQ
		case 32: // LB
		case 33: // LH
		case 34: // LWL
		case 35: // LW
		case 36: // LBU
		case 37: // LHU
		case 38: // LWR
		case 39: // LWU
		case 40: // SB
		case 41: // SH
		case 42: // SWL
		case 43: // SW
		case 44: // SDL
		case 45: // SDR
		case 46: // SWR
		case 55: // LD
		case 63: // SD
		{
			// We can't allow loadstore swaps for BC0x/BC2x, since they could affect the condition.
			if (!allow_loadstore || (rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && (rd == opcode_rs || rd == opcode_rt)))
				goto is_unsafe;
		}
		break;

		case 15: // LUI
		{
			if ((rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && rd == opcode_rt))
				goto is_unsafe;
		}
		break;

		case 49: // LWC1
		case 57: // SWC1
		case 54: // LQC2
		case 62: // SQC2
			if (!allow_loadstore)
				goto is_unsafe;
			break;

		case 0: // SPECIAL
		{
			switch (opcode_encoded & 0x3F)
			{
				case 0: // SLL
				case 2: // SRL
				case 3: // SRA
				case 4: // SLLV
				case 6: // SRLV
				case 7: // SRAV
				case 10: // MOVZ
				case 11: // MOVN
				case 20: // DSLLV
				case 22: // DSRLV
				case 23: // DSRAV
				case 24: // MULT
				case 25: // MULTU
				case 32: // ADD
				case 33: // ADDU
				case 34: // SUB
				case 35: // SUBU
				case 36: // AND
				case 37: // OR
				case 38: // XOR
				case 39: // NOR
				case 42: // SLT
				case 43: // SLTU
				case 44: // DADD
				case 45: // DADDU
				case 46: // DSUB
				case 47: // DSUBU
				case 56: // DSLL
				case 58: // DSRL
				case 59: // DSRA
				case 60: // DSLL32
				case 62: // DSRL32
				case 63: // DSRA32
				{
					if ((rs != 0 && rs == opcode_rd) || (rt != 0 && rt == opcode_rd) || (rd != 0 && (rd == opcode_rs || rd == opcode_rt)))
						goto is_unsafe;
				}
				break;

				case 15: // SYNC
				case 26: // DIV
				case 27: // DIVU
					break;

				default:
					goto is_unsafe;
			}
		}
		break;

		case 16: // COP0
		{
			switch ((opcode_encoded >> 21) & 0x1F)
			{
				case 0: // MFC0
				case 2: // CFC0
				{
					if ((rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && rd == opcode_rt))
						goto is_unsafe;
				}
				break;

				case 4: // MTC0
				case 6: // CTC0
					break;

				case 16: // TLB (technically would be safe, but we don't use it anyway)
				default:
					goto is_unsafe;
			}
			break;
		}
		break;

		case 17: // COP1
		{
			switch ((opcode_encoded >> 21) & 0x1F)
			{
				case 0: // MFC1
				case 2: // CFC1
				{
					if ((rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && rd == opcode_rt))
						goto is_unsafe;
				}
				break;

				case 6: // CTC1: writes the flags that we may be comparing
					goto is_unsafe;

				case 4: // MTC1
				case 16: // S
				{
					const u32 funct = (opcode_encoded & 0x3F);
					if (funct == 48 || funct == 50 || funct == 52 || funct == 54) // C.F, C.EQ, C.LT, C.LE
					{
						// affects flags that we're comparing
						goto is_unsafe;
					}
				}
					[[fallthrough]];

				case 20: // W
				{
				}
				break;

				default:
					goto is_unsafe;
			}
		}
		break;

		case 18: // COP2
		{
			switch ((opcode_encoded >> 21) & 0x1F)
			{
				case 8: // BC2XX
					goto is_unsafe;

				case 1: // QMFC2
				case 2: // CFC2
				{
					if ((rs != 0 && rs == opcode_rt) || (rt != 0 && rt == opcode_rt) || (rd != 0 && rd == opcode_rt))
						goto is_unsafe;
				}
				break;

				case 6: // CTC2
				{
					if (opcode_rd == REG_CMSAR1 || opcode_rd == REG_FBRST)
						goto is_unsafe;
				}
				break;

				default:
					break;
			}

		}
		break;

		case 28: // MMI
		{
			switch (opcode_encoded & 0x3F)
			{
				case 8: // MMI0
				case 9: // MMI1
				case 10: // MMI2
				case 40: // MMI3
				case 41: // MMI3
				case 52: // PSLLH
				case 54: // PSRLH
				case 55: // LSRAH
				case 60: // PSLLW
				case 62: // PSRLW
				case 63: // PSRAW
				{
					if ((rs != 0 && rs == opcode_rd) || (rt != 0 && rt == opcode_rd) || (rd != 0 && rd == opcode_rd))
						goto is_unsafe;
				}
				break;

				default:
					goto is_unsafe;
			}
		}
		break;

		default:
			goto is_unsafe;
	}

	recompileNextInstruction(true, true);
	return true;

is_unsafe:
	return false;
#else
	return false;
#endif
}

void SaveBranchState()
{
	s_savenBlockCycles = s_nBlockCycles;
	memcpy(s_saveConstRegs, g_cpuConstRegs, sizeof(g_cpuConstRegs));
	s_saveHasConstReg = g_cpuHasConstReg;
	s_saveFlushedConstReg = g_cpuFlushedConstReg;
	s_psaveInstInfo = g_pCurInstInfo;

	memcpy(s_saveX86regs, x86regs, sizeof(x86regs));
	memcpy(s_saveXMMregs, xmmregs, sizeof(xmmregs));
}

void LoadBranchState()
{
	s_nBlockCycles = s_savenBlockCycles;

	memcpy(g_cpuConstRegs, s_saveConstRegs, sizeof(g_cpuConstRegs));
	g_cpuHasConstReg = s_saveHasConstReg;
	g_cpuFlushedConstReg = s_saveFlushedConstReg;
	g_pCurInstInfo = s_psaveInstInfo;

	memcpy(x86regs, s_saveX86regs, sizeof(x86regs));
	memcpy(xmmregs, s_saveXMMregs, sizeof(xmmregs));
}

static void iFlushCallPcWriteback_emit_oaknut(u32 value)
{
	recBeginOaknutEmit();
	oakAsm->MOV(OAK_WSCRATCH, value);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	recEndOaknutEmit();
}

static void iFlushCallCodeWriteback_emit_oaknut(u32 value)
{
	recBeginOaknutEmit();
	oakAsm->MOV(OAK_WSCRATCH, value);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.code))});
	recEndOaknutEmit();
}

void iFlushCall(int flushtype)
{
	// Free ARM64 host registers that are not saved across function calls:
	for (u32 i = 0; i < iREGCNT_GPR; i++)
	{
		if (!x86regs[i].inuse)
			continue;

		if (oakIsCallerSaved(i) ||
			((flushtype & FLUSH_FREE_VU0) && x86regs[i].type == X86TYPE_VIREG) ||
			((flushtype & FLUSH_FREE_NONTEMP_X86) && x86regs[i].type != X86TYPE_TEMP) ||
			((flushtype & FLUSH_FREE_TEMP_X86) && x86regs[i].type == X86TYPE_TEMP))
		{
			_freeX86reg(i);
		}
	}

	for (u32 i = 0; i < EE_XMM_COUNT; i++)
	{
		if (!xmmregs[i].inuse)
			continue;

		if (oakIsCallerSavedXmm(i) ||
			(flushtype & FLUSH_FREE_XMM) ||
			((flushtype & FLUSH_FREE_VU0) && xmmregs[i].type == XMMTYPE_VFREG))
		{
			_freeXMMreg(i);
		}
	}

	if (flushtype & FLUSH_ALL_X86)
		_flushX86regs();

	if (flushtype & FLUSH_FLUSH_XMM)
		_flushXMMregs();

	if (flushtype & FLUSH_CONSTANT_REGS)
		_flushConstRegs(true);

	if ((flushtype & FLUSH_PC) && !g_cpuFlushedPC)
	{
		iFlushCallPcWriteback_emit_oaknut(pc);
		g_cpuFlushedPC = true;
	}

	if ((flushtype & FLUSH_CODE) && !g_cpuFlushedCode)
	{
		iFlushCallCodeWriteback_emit_oaknut(cpuRegs.code);
		g_cpuFlushedCode = true;
	}

#if 0
	if ((flushtype == FLUSH_CAUSE) && !g_maySignalException)
	{
		if (g_recompilingDelaySlot)
			xOR(ptr32[&cpuRegs.CP0.n.Cause], 1 << 31); // BD
		g_maySignalException = true;
	}
#endif
}

// Note: scaleblockcycles() scales s_nBlockCycles respective to the EECycleRate value for manipulating the cycles of current block recompiling.
// s_nBlockCycles is 3 bit fixed point.  Divide by 8 when done!
// Scaling blocks under 40 cycles seems to produce countless problem, so let's try to avoid them.

#define DEFAULT_SCALED_BLOCKS() (s_nBlockCycles >> 3)

static u32 scaleblockcycles_calculation()
{
	const bool lowcycles = (s_nBlockCycles <= 40);
	const s8 cyclerate = EmuConfig.Speedhacks.EECycleRate;
	u32 scale_cycles = 0;

	if (cyclerate == 0 || lowcycles || cyclerate < -99 || cyclerate > 3)
		scale_cycles = DEFAULT_SCALED_BLOCKS();

	else if (cyclerate > 1)
		scale_cycles = s_nBlockCycles >> (2 + cyclerate);

	else if (cyclerate == 1)
		scale_cycles = DEFAULT_SCALED_BLOCKS() / 1.3f; // Adds a mild 30% increase in clockspeed for value 1.

	else if (cyclerate == -1) // the mildest value.
		// These values were manually tuned to yield mild speedup with high compatibility
		scale_cycles = (s_nBlockCycles <= 80 || s_nBlockCycles > 168 ? 5 : 7) * s_nBlockCycles / 32;

	else
		scale_cycles = ((5 + (-2 * (cyclerate + 1))) * s_nBlockCycles) >> 5;

	// Ensure block cycle count is never less than 1.
	return (scale_cycles < 1) ? 1 : scale_cycles;
}

static u32 scaleblockcycles()
{
	const u32 scaled = scaleblockcycles_calculation();

	return scaled;
}
u32 scaleblockcycles_clear()
{
	u32 scaled = scaleblockcycles_calculation();

	const s8 cyclerate = EmuConfig.Speedhacks.EECycleRate;
	const bool lowcycles = (s_nBlockCycles <= 40);

	if (!lowcycles && cyclerate > 1)
	{
		s_nBlockCycles &= (0x1 << (cyclerate + 2)) - 1;
	}
	else
	{
		s_nBlockCycles &= 0x7;
	}

	return scaled;
}

// Generates dynarec code for Event tests followed by a block dispatch (branch).
// Parameters:
//   newpc - address to jump to at the end of the block.  If newpc == 0xffffffff then
//   the jump is assumed to be to a register (dynamic).  For any other value the
//   jump is assumed to be static, in which case the block will be "hardlinked" after
//   the first time it's dispatched.
//
//   noDispatch - When set true, then jump to Dispatcher.  Used by the recs
//   for blocks which perform exception checks without branching (it's enabled by
//   setting "g_branch = 2";
static u8* recEventBranchPatchpoint_emit_oaknut()
{
	u8* branch = nullptr;
	recBeginOaknutEmit();
	branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return branch;
}

static u8* recBlockLinkPatchpoint_emit_oaknut()
{
	u8* link_patch = nullptr;
	recBeginOaknutEmit();
	link_patch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return link_patch;
}

static void recStoreGuestPc_emit_oaknut(u32 guest_pc)
{
	oakAsm->MOV(OAK_WSCRATCH, guest_pc);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
}

// Stores the guest pc and goes to `dispatcher`. Leaves the flags alone.
static const void* recUnlinkedStub_emit_oaknut(u32 guest_pc, const void* dispatcher)
{
	recBeginOaknutEmit();
	const u8* const stub = oakGetCurrentCodePointer();
	recStoreGuestPc_emit_oaknut(guest_pc);
	oakEmitJmp(dispatcher);
	recEndOaknutEmit();
	return stub;
}

static void recJumpDispatcherEvent_emit_oaknut()
{
	recBeginOaknutEmit();
	oakEmitJmp(DispatcherEvent);
	recEndOaknutEmit();
}

static void iBranchTestWaitLoopCycles_emit_oaknut(u32 scaled_cycles)
{
	recBeginOaknutEmit();
	// Update RECCYCLE delta with block cycles
	if (scaled_cycles <= 4095)
		oakAsm->ADDS(oak::util::W24, oak::util::W24, (int)scaled_cycles);
	else
	{
		oakAsm->MOV(OAK_WSCRATCH, scaled_cycles);
		oakAsm->ADDS(oak::util::W24, oak::util::W24, OAK_WSCRATCH);
	}
	// If MI (delta < 0, cycle < nextEvent): clamp delta to 0 (fast-forward to nextEvent)
	oakAsm->CSEL(oak::util::W24, oak::util::WZR, oak::util::W24, oak::Cond::MI);
	// DispatcherEvent will sync cycle from W24 and call recEventTest
	recEndOaknutEmit();
}

static void iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(u32 scaled_cycles)
{
	// Delta-cycle optimization: RECCYCLE (W24) = cycle - nextEventCycle.
	// Instead of 5 insns (load cycle, add, store, load nextEvent, sub),
	// just ADDS W24, W24, #scaled_cycles (1 insn).
	// Result: MI = no events (negative), PL = events pending (positive/zero).
	recBeginOaknutEmit();
		if (scaled_cycles <= 4095)
			oakAsm->ADDS(oak::util::W24, oak::util::W24, (int)scaled_cycles);
		else
		{
			oakAsm->MOV(OAK_WSCRATCH, scaled_cycles);
			oakAsm->ADDS(oak::util::W24, oak::util::W24, OAK_WSCRATCH);
		}
	recEndOaknutEmit();
}

static void iBranchTest(u32 newpc, bool pc_in_w0)
{
	// Check the Event scheduler if our "cycle target" has been reached.
	// Equiv code to:
	//    cpuRegs.cycle += blockcycles;
	//    if ( cpuRegs.cycle > g_nextEventCycle ) { DoEvents(); }

	if (EmuConfig.Speedhacks.WaitLoop && s_nBlockFF && newpc == s_branchTo)
	{
		iBranchTestWaitLoopCycles_emit_oaknut(scaleblockcycles());

		recBeginOaknutEmit();
		recStoreGuestPc_emit_oaknut(newpc);
		oakEmitCall(ExitEvent);
		recEndOaknutEmit();
		recBlocks.Link(HWADDR(newpc), reinterpret_cast<s32*>(recBlockLinkPatchpoint_emit_oaknut()), DispatcherReg);
	}
	else
	{
		iBranchTestUpdateCycleAndCompareEvent_emit_oaknut(scaleblockcycles());

		u8* event_branch = recEventBranchPatchpoint_emit_oaknut();

		if (newpc == 0xffffffff) {
			// Indirect exit (JR/JALR): inline the DispatcherReg lookup here
			// (same recLUT walk, same JITCompile-stub semantics after recClear)
			// to save the extra taken branch. The event test above still runs
			// first; the PL path goes to DispatcherEvent, which falls through
			// into DispatcherReg exactly as before.
			recBeginOaknutEmit();
			if (pc_in_w0)
				oakEmitDispatcherRegBodyFromW0();
			else
				oakEmitDispatcherRegBody();
			recEndOaknutEmit();

			oakPatchCondBranch(event_branch, oakGetCurrentCodePointer(), oak::Cond::PL, false);
			if (pc_in_w0)
			{
				recBeginOaknutEmit();
				if (RETSTACK_ORACLE_BREAK(12))
					oakAsm->ADD(oak::util::W0, oak::util::W0, 8);
				oakStore32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
				recEndOaknutEmit();
			}
			recJumpDispatcherEvent_emit_oaknut();
        }
		else {
//            recBlocks.Link(HWADDR(newpc), xJcc32(Jcc_Signed));
			u8* link_patch = recBlockLinkPatchpoint_emit_oaknut();

			// The next block gets its pc from the code. Only an event, or a target without code yet, needs it in memory;
			// the flags of the cycle count still tell the two apart. After the events the exit starts over, now without one.
			recBeginOaknutEmit();
			const u8* const stub = oakGetCurrentCodePointer();
			recStoreGuestPc_emit_oaknut(newpc);
			oakEmitCall(ExitEventOrReg);
			oakEmitJmp(event_branch);
			recEndOaknutEmit();
			pxAssert(event_branch + 4 == link_patch);
			recBlocks.Link(HWADDR(newpc), reinterpret_cast<s32*>(link_patch), stub, true);
        }
	}
}

// opcode 'code' modifies:
// 1: status
// 2: MAC
// 4: clip
int cop2flags(u32 code)
{
	if (code >> 26 != 022)
		return 0; // not COP2
	if ((code >> 25 & 1) == 0)
		return 0; // a branch or transfer instruction

	switch (code >> 2 & 15)
	{
		case 15:
			switch (code >> 6 & 0x1f)
			{
				case 4: // ITOF*
				case 5: // FTOI*
				case 12: // MOVE MR32
				case 13: // LQI SQI LQD SQD
				case 15: // MTIR MFIR ILWR ISWR
				case 16: // RNEXT RGET RINIT RXOR
					return 0;
				case 7: // MULAq, ABS, MULAi, CLIP
					if ((code & 3) == 1) // ABS
						return 0;
					if ((code & 3) == 3) // CLIP
						return 4;
					return 3;
				case 11: // SUBA, MSUBA, OPMULA, NOP
					if ((code & 3) == 3) // NOP
						return 0;
					return 3;
				case 14: // DIV, SQRT, RSQRT, WAITQ
					if ((code & 3) == 3) // WAITQ
						return 0;
					return 1; // but different timing, ugh
				default:
					break;
			}
			break;
		case 4: // MAXbc
		case 5: // MINbc
		case 12: // IADD, ISUB, IADDI
		case 13: // IAND, IOR
		case 14: // VCALLMS, VCALLMSR
			return 0;
		case 7:
			if ((code & 1) == 1) // MAXi, MINIi
				return 0;
			return 3;
		case 10:
			if ((code & 3) == 3) // MAX
				return 0;
			return 3;
		case 11:
			if ((code & 3) == 3) // MINI
				return 0;
			return 3;
		default:
			break;
	}
	return 3;
}

int COP2DivUnitTimings(u32 code)
{
	// Note: Cycles are off by 1 since the check ignores the actual op, so they are off by 1
	switch (code & 0x3FF)
	{
		case 0x3BC: // DIV
		case 0x3BD: // SQRT
			return 6;
		case 0x3BE: // RSQRT
			return 12;
		default:
			return 0; // Used mainly for WAITQ
	}
}

bool COP2IsQOP(u32 code)
{
	if (_Opcode_ != 022) // Not COP2 operation
		return false;

	if ((code & 0x3f) == 0x20) // VADDq
		return true;
	if ((code & 0x3f) == 0x21) // VMADDq
		return true;
	if ((code & 0x3f) == 0x24) // VSUBq
		return true;
	if ((code & 0x3f) == 0x25) // VMSUBq
		return true;
	if ((code & 0x3f) == 0x1C) // VMULq
		return true;
	if ((code & 0x7FF) == 0x1FC) // VMULAq
		return true;
	if ((code & 0x7FF) == 0x23C) // VADDAq
		return true;
	if ((code & 0x7FF) == 0x23D) // VMADDAq
		return true;
	if ((code & 0x7FF) == 0x27C) // VSUBAq
		return true;
	if ((code & 0x7FF) == 0x27D) // VMSUBAq
		return true;

	return false;
}


void dynarecCheckBreakpoint()
{
	u32 pc = cpuRegs.pc;
	if (CBreakPoints::CheckSkipFirst(BREAKPOINT_EE, pc) != 0)
		return;

	const int bpFlags = isBreakpointNeeded(pc);
	bool hit = false;
	//check breakpoint at current pc
	if (bpFlags & 1)
	{
		auto cond = CBreakPoints::GetBreakPointCondition(BREAKPOINT_EE, pc);
		if (cond == NULL || cond->Evaluate())
		{
			hit = true;
		}
	}
	//check breakpoint in delay slot
	if (bpFlags & 2)
	{
		auto cond = CBreakPoints::GetBreakPointCondition(BREAKPOINT_EE, pc + 4);
		if (cond == NULL || cond->Evaluate())
			hit = true;
	}

	if (!hit)
		return;

	CBreakPoints::SetBreakpointTriggered(true, BREAKPOINT_EE);
	VMManager::SetPaused(true);
	recExitExecution();
}

void dynarecMemcheck(size_t i)
{
	const u32 op = memRead32(cpuRegs.pc);
	const OPCODE& opcode = GetInstruction(op);
	if (CBreakPoints::CheckSkipFirst(BREAKPOINT_EE, pc) != 0)
		return;

	auto mc = CBreakPoints::GetMemChecks(BREAKPOINT_EE)[i];

	if (mc.hasCond)
	{
		if (!mc.cond.Evaluate())
			return;
	}

	CBreakPoints::SetBreakpointTriggered(true, BREAKPOINT_EE);
	VMManager::SetPaused(true);
	recExitExecution();
}

static void recMemcheckStandardizeAddress_emit_oaknut()
{
	recBeginOaknutEmit();
	oakEmitCall(reinterpret_cast<const void*>(standardizeBreakpointAddress));
	recEndOaknutEmit();
}

static void recMemcheckHit_emit_oaknut(size_t index)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::X0, static_cast<u64>(index));
	recFlushReccycle(); // the debugger may pause and exit via fastjmp
	oakEmitCall(reinterpret_cast<void*>(dynarecMemcheck));
	recReloadReccycle();
	recEndOaknutEmit();
}

static void recBreakpointCheck_emit_oaknut()
{
	recBeginOaknutEmit();
	recFlushReccycle();
	oakEmitCall(reinterpret_cast<void*>(dynarecCheckBreakpoint));
	recReloadReccycle();
	recEndOaknutEmit();
}

static void recMemcheckAdjustAddress_emit_oaknut(s16 offset, u32 bits)
{
	recBeginOaknutEmit();
	if (offset > 0)
		oakAsm->ADD(oak::util::W0, oak::util::W0, static_cast<u32>(offset));
	else if (offset < 0)
		oakAsm->SUB(oak::util::W0, oak::util::W0, static_cast<u32>(-offset));

	if (bits == 128)
	{
		oakAsm->LSR(oak::util::W0, oak::util::W0, 4);
		oakAsm->LSL(oak::util::W0, oak::util::W0, 4);
	}
	recEndOaknutEmit();
}

static void recMemcheckPrepareRange_emit_oaknut(u32 bits)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::W1, oak::util::W0);
	oakAsm->ADD(oak::util::W2, oak::util::W0, bits >> 3);
	recEndOaknutEmit();
}

static u8* recMemcheckBranchPatchpoint_emit_oaknut()
{
	u8* branch = nullptr;
	recBeginOaknutEmit();
	branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return branch;
}

static u8* recMemcheckCompareEnd_emit_oaknut(u32 end)
{
	u8* branch = nullptr;
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::W0, end);
	oakAsm->CMP(oak::util::W1, oak::util::W0);
	branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return branch;
}

static u8* recMemcheckCompareStart_emit_oaknut(u32 start)
{
	u8* branch = nullptr;
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::W0, start);
	oakAsm->CMP(oak::util::W0, oak::util::W2);
	branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return branch;
}

static void recManualPageInitArgsAndPmap_emit_oaknut(u32 startpc, u32 inpage_ptr, u32 inpage_words)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::W5, startpc);
	oakAsm->MOV(oak::util::W0, inpage_ptr);
	oakAsm->MOV(oak::util::W1, inpage_words);
	oakLoad64(oak::util::X17, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, vtlbdata.pmap))});
	recEndOaknutEmit();
}

static void recManualPageCompareWord_emit_oaknut(u32 lpc_addr)
{
	recBeginOaknutEmit();
	oakAsm->MOV(oak::util::X16, lpc_addr);
	oakAsm->ADD(oak::util::X16, oak::util::X17, oak::util::X16);
	oakAsm->LDR(oak::util::W2, oak::util::X16);
	oakAsm->MOV(oak::util::W3, *static_cast<u32*>(vtlb_GetPhyPtr(lpc_addr)));
	oakAsm->CMP(oak::util::W2, oak::util::W3);
	oakEmitCondBranch(oak::Cond::NE, DispatchBlockDiscard);
	recEndOaknutEmit();
}

// NEON compare of 4*chunks guest words against an inline literal pool (skipped by a
// branch). Any mismatch leaves a non-zero lane in the OR-reduced XOR and takes the
// same discard handler as the scalar path. Needs X17 = pmap; clobbers X16, W2 and
// Q29-Q31 (W0/W1 stay intact for dyna_block_discard).
static void recManualPageCompareRun_emit_oaknut(u32 lpc_addr, u32 chunks)
{
	recBeginOaknutEmit();
	oak::Label after;
	oakAsm->MOV(oak::util::X16, lpc_addr);
	oakAsm->ADD(oak::util::X16, oak::util::X17, oak::util::X16);
	oakAsm->B(after);
	const void* pool = oakGetCurrentCodePointer();
	const u32* src = static_cast<const u32*>(vtlb_GetPhyPtr(lpc_addr));
	for (u32 i = 0; i < chunks * 4; i++)
		oakAsm->dw(src[i]);
	oakAsm->l(after);
	for (u32 c = 0; c < chunks; c++)
	{
		const void* lit = static_cast<const u8*>(pool) + c * 16;
		if (c == 0)
		{
			oakAsm->LDR(OAK_QSCRATCH3, oak::util::X16);
			oakAsm->LDR(OAK_QSCRATCH2, lit);
			oakAsm->EOR(OAK_QSCRATCH3.B16(), OAK_QSCRATCH3.B16(), OAK_QSCRATCH2.B16());
		}
		else
		{
			oakAsm->LDR(OAK_QSCRATCH, oak::util::X16, c * 16);
			oakAsm->LDR(OAK_QSCRATCH2, lit);
			oakAsm->EOR(OAK_QSCRATCH.B16(), OAK_QSCRATCH.B16(), OAK_QSCRATCH2.B16());
			oakAsm->ORR(OAK_QSCRATCH3.B16(), OAK_QSCRATCH3.B16(), OAK_QSCRATCH.B16());
		}
	}
	oakAsm->UMAXV(OAK_SSCRATCH3, OAK_QSCRATCH3.S4());
	oakAsm->FMOV(oak::util::W2, OAK_SSCRATCH3);
	oakEmitCbnz(oak::util::W2, DispatchBlockDiscard);
	recEndOaknutEmit();
}

static void recManualPageAddAndResetOnCarry_emit_oaknut(u16* counter, u32 size)
{
	recBeginOaknutEmit();
	oakMoveAddressToReg(oak::util::X16, counter);
	oakAsm->LDRH(oak::util::W4, oak::util::X16);
	oakAsm->MOV(OAK_WSCRATCH2, size);
	oakAsm->ADD(oak::util::W4, oak::util::W4, OAK_WSCRATCH2);
	oakAsm->STRH(oak::util::W4, oak::util::X16);
	// LDRH widens the value, so a 32-bit ADDS carry does not describe a
	// 16-bit overflow. Compare the widened sum with 0x10000 explicitly.
	oakAsm->CMP(oak::util::W4, 0x10000);
	oakEmitCondBranch(oak::Cond::CS, DispatchPageReset);
	recEndOaknutEmit();
}

static void recManualPageAddAndResetOnCarrySlow_emit_oaknut(u32* counter, u32 size)
{
	recBeginOaknutEmit();
	oakMoveAddressToReg(oak::util::X16, counter);
	oakAsm->LDR(oak::util::W4, oak::util::X16);
	oakAsm->MOV(OAK_WSCRATCH2, size);
	oakAsm->ADDS(oak::util::W4, oak::util::W4, OAK_WSCRATCH2);
	oakAsm->STR(oak::util::W4, oak::util::X16);
	oakEmitCondBranch(oak::Cond::CS, DispatchPageReset);
	recEndOaknutEmit();
}

void recMemcheck(u32 op, u32 bits, bool store)
{
	iFlushCall(FLUSH_EVERYTHING | FLUSH_PC);

	// Do not preload the register: this path calls outside the JIT and the cache can be clobbered.
	_eeMoveGPRtoR(EE_HOST_RAX, (op >> 21) & 0x1F, false);
	recMemcheckAdjustAddress_emit_oaknut(static_cast<s16>(op), bits);

	recMemcheckStandardizeAddress_emit_oaknut();
	recMemcheckPrepareRange_emit_oaknut(bits);

	// ecx = access address
	// edx = access address+size

	auto checks = CBreakPoints::GetMemChecks(BREAKPOINT_EE);
	for (size_t i = 0; i < checks.size(); i++)
	{
		if (checks[i].result == 0)
			continue;
		if ((checks[i].memCond & MEMCHECK_WRITE) == 0 && store)
			continue;
		if ((checks[i].memCond & MEMCHECK_READ) == 0 && !store)
			continue;

		// logic: memAddress < bpEnd && bpStart < memAddress+memSize

		u8* next1 = recMemcheckCompareEnd_emit_oaknut(standardizeBreakpointAddress(checks[i].end));

		u8* next2 = recMemcheckCompareStart_emit_oaknut(standardizeBreakpointAddress(checks[i].start));

		// hit the breakpoint
		if (checks[i].result & MEMCHECK_BREAK)
		{
			recMemcheckHit_emit_oaknut(i);
		}

		oakPatchCondBranch(next1, oakGetCurrentCodePointer(), oak::Cond::GE, false);
		oakPatchCondBranch(next2, oakGetCurrentCodePointer(), oak::Cond::GE, false);
	}
}

void encodeBreakpoint()
{
	if (isBreakpointNeeded(pc) != 0)
	{
		iFlushCall(FLUSH_EVERYTHING | FLUSH_PC);
		recBreakpointCheck_emit_oaknut();
	}
}

void encodeMemcheck()
{
	const int needed = isMemcheckNeeded(pc);
	if (needed == 0)
		return;

	const u32 op = memRead32(needed == 2 ? pc + 4 : pc);
	const OPCODE& opcode = GetInstruction(op);

	const bool store = (opcode.flags & IS_STORE) != 0;
	switch (opcode.flags & MEMTYPE_MASK)
	{
		case MEMTYPE_BYTE:
			recMemcheck(op, 8, store);
			break;
		case MEMTYPE_HALF:
			recMemcheck(op, 16, store);
			break;
		case MEMTYPE_WORD:
			recMemcheck(op, 32, store);
			break;
		case MEMTYPE_DWORD:
			recMemcheck(op, 64, store);
			break;
		case MEMTYPE_QWORD:
			recMemcheck(op, 128, store);
			break;
	}
}

// From the middle of a block, everything flushed: the registers of kEePins are where the allocator left them, or only in memory.
void recEmitExceptionExit()
{
	recBeginOaknutEmit();
	recLoadEePins();
	oakEmitJmp(DispatcherEvent);
	recEndOaknutEmit();
}

static void recompileDelaySlotClearCauseBd_emit_oaknut()
{
	recBeginOaknutEmit();
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.CP0.n.Cause))});
	oakAsm->LSL(OAK_WSCRATCH, OAK_WSCRATCH, 1);
	oakAsm->LSR(OAK_WSCRATCH, OAK_WSCRATCH, 1);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.CP0.n.Cause))});
	recEndOaknutEmit();
}

void recompileNextInstruction(bool delayslot, bool swapped_delay_slot)
{
	const u32 profiler_pc = pc;
	if (EmuConfig.EnablePatches)
		Patch::ApplyDynamicPatches(pc);

	// add breakpoint
	if (!delayslot)
	{
		encodeBreakpoint();
		encodeMemcheck();
	}
	else
	{

		_clearNeededX86regs();
		_clearNeededXMMregs();
	}

	s_pCode = (int*)PSM(pc);
	pxAssert(s_pCode);

#if 0
	// acts as a tag for delimiting recompiled instructions when viewing ARM64 disasm.
	if (IsDevBuild)
		xNOP();
	if (IsDebugBuild)
		xMOV(eax, pc);
#endif

	const int old_code = cpuRegs.code;
	EEINST* old_inst_info = g_pCurInstInfo;

	cpuRegs.code = *(int*)s_pCode;
	const u32 this_code = static_cast<u32>(cpuRegs.code);
	if (recIsBranch(this_code)) // the delay slot comes after the link
		_dropPointers(static_cast<int>(recWrittenGPR(this_code)));
	JitProfiler::OpcodeRangeScope profiler_scope;
	if (JitProfiler::IsActive())
		profiler_scope.Begin(0, HWADDR(profiler_pc), static_cast<u32>(cpuRegs.code));

	if (!delayslot)
	{
		pc += 4;
		g_cpuFlushedPC = false;
		g_cpuFlushedCode = false;
	}
	else
	{
		// increment after recompiling so that pc points to the branch during recompilation
		g_recompilingDelaySlot = true;
	}

	g_pCurInstInfo++;

    // pc might be past s_nEndBlock if the last instruction in the block is a DI.
    const u32 inst_index = static_cast<u32>(g_pCurInstInfo - s_pInstCache);
    const u32 s_nEndBlock_pc = s_blockInsts - inst_index + 1;
    if (inst_index <= s_blockInsts && (g_pCurInstInfo + s_nEndBlock_pc) <= s_pInstCache + s_nInstCacheSize)
    {
        int i, count;
        for (i = 0; i < iREGCNT_GPR; ++i)
        {
            if (x86regs[i].inuse)
            {
                count = _recIsRegReadOrWritten(g_pCurInstInfo, s_nEndBlock_pc, x86regs[i].type, x86regs[i].reg);
                if (count > 0)
                    x86regs[i].counter = 1000 - count;
                else
                    x86regs[i].counter = 0;
            }
        }

        for (i = 0; i < EE_XMM_COUNT; ++i)
        {
            if (xmmregs[i].inuse)
            {
                count = _recIsRegReadOrWritten(g_pCurInstInfo, s_nEndBlock_pc, xmmregs[i].type, xmmregs[i].reg);
                if (count > 0)
                    xmmregs[i].counter = 1000 - count;
                else
                    xmmregs[i].counter = 0;
            }
        }
    }

	if (g_pCurInstInfo->info & EEINST_COP2_FLUSH_VU0_REGISTERS)
	{
		_flushCOP2regs();
	}

	const OPCODE& opcode = GetCurrentInstruction();

	//pxAssert( !(g_pCurInstInfo->info & EEINSTINFO_NOREC) );
	// if this instruction is a jump or a branch, exit right away
	if (delayslot)
	{
		bool check_branch_delay = false;
		switch (_Opcode_)
		{
			case 0:
				switch (_Funct_)
				{
					case 8: // jr
					case 9: // jalr
						check_branch_delay = true;
						break;
				}
				break;

			case 1:
				switch (_Rt_)
				{
					case 0:
					case 1:
					case 2:
					case 3:
					case 0x10:
					case 0x11:
					case 0x12:
					case 0x13:
						check_branch_delay = true;
						break;
				}
				break;

			case 2:
			case 3:
			case 4:
			case 5:
			case 6:
			case 7:
			case 0x14:
			case 0x15:
			case 0x16:
			case 0x17:
				check_branch_delay = true;
				break;

			case 0x11:
				if (_Rs_ == 8) // COP1 bc1f/bc1t/bc1fl/bc1tl
					check_branch_delay = true;
				break;
		}
		// Check for branch in delay slot, new code by FlatOut.
		// Gregory tested this in 2017 using the ps2autotests suite and remarked "So far we return 1 (even with this PR), and the HW 2.
		// Original PR and discussion at https://github.com/PCSX2/pcsx2/pull/1783 so we don't forget this information.
		if (check_branch_delay)
		{
			_clearNeededX86regs();
			_clearNeededXMMregs();
			pc += 4;
			g_cpuFlushedPC = false;
			g_cpuFlushedCode = false;
			if (g_maySignalException) {
				recompileDelaySlotClearCauseBd_emit_oaknut();
            }

			g_recompilingDelaySlot = false;
			return;
		}
	}
	// cpuRegs.IsDelaySlot stays 0 here: nothing reads it, exceptions get the branch state as an argument.

	if (cpuRegs.code == 0x00000000)
	{
		// Note: Tests on a ps2 suggested more like 5 cycles for a NOP. But there's many factors in this..
		s_nBlockCycles += 9 * (2 - ((cpuRegs.CP0.n.Config >> 18) & 0x1));
	}
	else
	{
		//If the COP0 DIE bit is disabled, cycles should be doubled.
		s_nBlockCycles += opcode.cycles * (2 - ((cpuRegs.CP0.n.Config >> 18) & 0x1));
		if (OpcodeFamilies::EEShouldInterpret(cpuRegs.code))
		{
			// EmuCoreX: user forced this opcode (or its family) onto the
			// interpreter. Branches execute their own delay slot and set
			// cpuRegs.pc to the target, so end the block right away and let
			// the dispatcher continue from the interpreter's pc. The immediate
			// branch test matches recBranchCall() semantics for exception
			// raising / interrupt enabling opcodes (SYSCALL, EI, ...).
			recBranchCallScheduleImmediateTest_emit_oaknut();
			recInterpretCurrentInstruction(opcode.interpret);
			g_branch = 2;
		}
		else
		{
#if defined(ARCH_ARM64) && defined(__ANDROID__)
			bool fused_pair = false;
			const u32 op1 = static_cast<u32>(cpuRegs.code) >> 26;
			if (!delayslot && !swapped_delay_slot && CHECK_FASTMEM && recHasNextInstruction() &&
				(op1 == 0x22u || op1 == 0x26u || op1 == 0x1Au || op1 == 0x1Bu ||
				 op1 == 0x2Au || op1 == 0x2Eu || op1 == 0x2Cu || op1 == 0x2Du) &&
				!vtlb_IsFaultingPC(profiler_pc) && !vtlb_IsFaultingPC(pc) &&
				isBreakpointNeeded(profiler_pc) == 0 && isBreakpointNeeded(pc) == 0 &&
				isMemcheckNeeded(profiler_pc) == 0 && isMemcheckNeeded(pc) == 0 &&
				!(g_pCurInstInfo[1].info & EEINST_COP2_FLUSH_VU0_REGISTERS))
			{
				if (EmuConfig.EnablePatches)
					Patch::ApplyDynamicPatches(pc);
				const u32 second_code = *reinterpret_cast<const u32*>(PSM(pc));
				FusedUnalignedPairInfo pair{};
				if (!OpcodeFamilies::EEShouldInterpret(second_code) &&
					recCanFuseUnalignedPair(static_cast<u32>(cpuRegs.code), second_code, pair))
				{
					g_pCurInstInfo++;
					pc += 4;
					s_nBlockCycles += GetInstruction(second_code).cycles * (2 - ((cpuRegs.CP0.n.Config >> 18) & 0x1));
					recEmitFusedUnalignedPair(profiler_pc, pair);
					fused_pair = true;
				}
			}
			if (!fused_pair)
#endif
			opcode.recompile();
		}
	}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (!EmuCoreXOraclePointerRule(1))
#endif
	_dropPointers(static_cast<int>(recWrittenGPR(this_code)));

	if (!swapped_delay_slot)
	{
		_clearNeededX86regs();
		_clearNeededXMMregs();
	}
	_validateRegs();

	if (delayslot)
	{
		pc += 4;
		g_cpuFlushedPC = false;
		g_cpuFlushedCode = false;
		if (g_maySignalException) {
			recompileDelaySlotClearCauseBd_emit_oaknut();
        }
		g_recompilingDelaySlot = false;
	}

	g_maySignalException = false;

	cpuRegs.code = *s_pCode;

	if (swapped_delay_slot)
	{
		cpuRegs.code = old_code;
		g_pCurInstInfo = old_inst_info;
	}
}


// Called when a block under manual protection fails it's pre-execution integrity check.
// (meaning the actual code area has been modified -- ie dynamic modules being loaded or,
//  less likely, self-modifying code)
void dyna_block_discard(u32 start, u32 sz)
{
#ifdef ECX_DEVBUILD
	eeRecPerfLog.Write(Color_StrongGray, "Clearing Manual Block @ 0x%08X  [size=%d]", start, sz * 4);
#endif
	recClear(start, sz);
}

// called when a page under manual protection has been run enough times to be a candidate
// for being reset under the faster vtlb write protection.  All blocks in the page are cleared
// and the block is re-assigned for write protection.
void dyna_page_reset(u32 start, u32 sz)
{
	const u32 page_start = start & ~static_cast<u32>(__pagemask);
	const u32 page_index = page_start >> __pageshift;
	recClear(page_start, __pagesize / sizeof(u32));
	manual_page[page_index] = 0;
	manual_slow_page[page_index] = 0;

	// A busy mixed code/data page gets a long probation interval instead of
	// becoming permanently slow. After that interval, retry normal protection.
	if (manual_counter[page_index] > 3)
		manual_counter[page_index] = 0;
	manual_counter[page_index]++;
	mmap_MarkCountedRamPage(start);
}

static vtlb_ProtectionMode memory_protect_recompiled_code(u32 startpc, u32 size)
{
	u32 inpage_ptr = HWADDR(startpc);
	const u32 inpage_sz = size << 2; // size * 4
	const u32 host_page_index = inpage_ptr >> __pageshift;

	// The kernel context register is stored @ 0x800010C0-0x80001300
	// The EENULL thread context register is stored @ 0x81000-....
	// Compare at host-page granularity: on 16 KiB Android systems, neighbouring
	// PS2 4 KiB pages share the same mprotect unit and must remain manual too.
	const u32 startpc_host_page = startpc & ~static_cast<u32>(__pagemask);
	const bool contains_thread_stack =
		startpc_host_page == (0x00081000u & ~static_cast<u32>(__pagemask)) ||
		startpc_host_page == (0x800010c0u & ~static_cast<u32>(__pagemask));

	// note: blocks are guaranteed to reside within the confines of a single page.
	const vtlb_ProtectionMode PageType = contains_thread_stack ? ProtMode_Manual : mmap_GetRamPageInfo(inpage_ptr);

	switch (PageType)
	{
		case ProtMode_NotRequired:
			break;

		case ProtMode_None:
		case ProtMode_Write:
			mmap_MarkCountedRamPage(inpage_ptr);
			manual_page[host_page_index] = 0;
			manual_slow_page[host_page_index] = 0;
			break;

		case ProtMode_Manual:
			recManualPageInitArgsAndPmap_emit_oaknut(startpc, inpage_ptr, inpage_sz >> 2);

            u32 lpc_addr;
			u32 lpc = inpage_ptr;
			u32 stg = inpage_sz;

			if (stg >= 16)
			{
				const u32 chunks = stg >> 4;
				recManualPageCompareRun_emit_oaknut(lpc & 0x1fffffff, chunks);
				stg -= chunks * 16;
				lpc += chunks * 16;
			}

			while (stg > 0)
			{

                lpc_addr = lpc & 0x1fffffff;

				recManualPageCompareWord_emit_oaknut(lpc_addr);

				stg -= 4;
				lpc += 4;
			}

			// Tweakpoint!  3 is a 'magic' number representing the number of times a counted block
			// is re-protected before the recompiler gives up and sets it up as an uncounted (permanent)
			// manual block.  Higher thresholds result in more recompilations for blocks that share code
			// and data on the same page.  Side effects of a lower threshold: over extended gameplay
			// with several map changes, a game's overall performance could degrade.

			// (ideally, perhaps, manual_counter should be reset to 0 every few minutes?)

			if (!contains_thread_stack && manual_counter[host_page_index] <= 3)
			{
				// Counted blocks add a weighted (by block size) value into manual_page each time they're
				// run.  If the block gets run a lot, it resets and re-protects itself in the hope
				// that whatever forced it to be manually-checked before was a 1-time deal.

				// Counted blocks have a secondary threshold check in manual_counter, which forces a block
				// to 'uncounted' mode if it's recompiled several times.  This protects against excessive
				// recompilation of blocks that reside on the same codepage as data.

				// fixme? Currently this algo is kinda dumb and results in the forced recompilation of a
				// lot of blocks before it decides to mark a 'busy' page as uncounted.  There might be
				// be a more clever approach that could streamline this process, by doing a first-pass
				// test using the vtlb memory protection (without recompilation!) to reprotect a counted
				// block.  But unless a new algo is relatively simple in implementation, it's probably
				// not worth the effort (tests show that we have lots of recompiler memory to spare, and
				// that the current amount of recompilation is fairly cheap).

				recManualPageAddAndResetOnCarry_emit_oaknut(&manual_page[host_page_index], size);

#ifdef ECX_DEVBUILD
				// note: clearcnt is measured per-page, not per-block!
				eeRecPerfLog.Write("Manual block @ %08X : size =%3d  page/offs = 0x%05X/0x%03X  inpgsz = %d  clearcnt = %d",
					startpc, size, host_page_index, inpage_ptr & __pagemask, inpage_sz, manual_counter[host_page_index]);
#endif
			}
			else
			{
				if (!contains_thread_stack)
				{
					// Do not leave pages in per-execution memcmp mode forever. A 32-bit
					// weighted counter makes the retry rare for genuinely busy pages.
					recManualPageAddAndResetOnCarrySlow_emit_oaknut(&manual_slow_page[host_page_index], size);
				}
#ifdef ECX_DEVBUILD
				eeRecPerfLog.Write("Uncounted Manual block @ 0x%08X : size =%3d page/offs = 0x%05X/0x%03X  inpgsz = %d",
					startpc, size, host_page_index, inpage_ptr & __pagemask, inpage_sz);
#endif
			}
			break;
	}

	return PageType;
}

static bool recIsDelaySlotBranch(u32 code)
{
	const u32 op = code >> 26;
	const u32 rs = (code >> 21) & 0x1fu;
	const u32 rt = (code >> 16) & 0x1fu;
	const u32 funct = code & 0x3fu;
	switch (op)
	{
		case 0:
			return funct == 8 || funct == 9; // JR, JALR
		case 1:
			return rt <= 3 || (rt >= 0x10 && rt <= 0x13);
		case 2:
		case 3:
		case 4:
		case 5:
		case 6:
		case 7:
		case 0x14:
		case 0x15:
		case 0x16:
		case 0x17:
			return true;
		case 0x10:
		case 0x11:
		case 0x12:
			return rs == 8; // BC0/BC1/BC2
		default:
			return false;
	}
}

static bool recTrySelectAndEmitSelfLoopPins(u32 startpc, u32 end_pc)
{
	const u32 inst_count = (end_pc - startpc) >> 2;
	if (inst_count < 2 || inst_count > 256)
		return false;

	bool has_calleesaved_pressure = false;
	bool branch_links_ra = false;

	for (u32 k = 0; k < inst_count; ++k)
	{
		const u32 cur_pc = startpc + (k << 2);
		const u32 code = *reinterpret_cast<const u32*>(PSM(cur_pc));
		const u32 op = code >> 26;
		const u32 rs = (code >> 21) & 0x1fu;
		const u32 rt = (code >> 16) & 0x1fu;
		const u32 funct = code & 0x3fu;

		if (OpcodeFamilies::EEShouldInterpret(code))
			return false;
		if (isBreakpointNeeded(cur_pc) != 0 || isMemcheckNeeded(cur_pc) != 0)
			return false;

		if (op == 0 && (funct == 12 || funct == 13)) // SYSCALL, BREAK
			return false;
		if (op == 16 && rs != 0 && rs != 2 && rs != 8) // COP0 ERET/MTC0/CTC0/TLB*/EI/DI
			return false;
		if (op == 47 && CHECK_CACHE) // CACHE when cache emulation enabled
			return false;
		if (k == inst_count - 1 && recIsDelaySlotBranch(code))
			return false;

		if (op == 26 || op == 27 || op == 34 || op == 38 ||
			op == 42 || op == 44 || op == 45 || op == 46 ||
			(op == 18 && rs == 6))
		{
			has_calleesaved_pressure = true;
		}
		if (k == inst_count - 2)
		{
			if (op == 3 || (op == 1 && rt >= 16 && rt <= 19))
				branch_links_ra = true;
		}
	}

	u32 read_count[32] = {};
	u32 write_count[32] = {};
	bool xmm_used[32] = {};

	for (u32 k = 0; k <= inst_count; ++k)
	{
		const EEINST& inst = s_pInstCache[k];
		for (u32 g = 1; g < 32; ++g)
		{
			if (inst.regs[g] & EEINST_XMM)
				xmm_used[g] = true;
		}
		if (k == 0)
			continue;
		for (int i = 0; i < 4; ++i)
		{
			if (inst.readType[i] == XMMTYPE_GPRREG && inst.readReg[i] > 0 && inst.readReg[i] < 32)
				read_count[inst.readReg[i]]++;
		}
		for (int i = 0; i < 3; ++i)
		{
			if (inst.writeType[i] == XMMTYPE_GPRREG && inst.writeReg[i] > 0 && inst.writeReg[i] < 32)
				write_count[inst.writeReg[i]]++;
		}
	}

	struct Candidate
	{
		u8 guest;
		u32 score;
		bool written;
	};
	Candidate candidates[32];
	int num_candidates = 0;
	for (u32 g = 1; g < 32; ++g)
	{
		if (!(s_pInstCache[0].regs[g] & EEINST_LIVE))
			continue;
		if (xmm_used[g])
			continue;
		if (branch_links_ra && g == 31)
			continue;
		if (read_count[g] == 0 && write_count[g] == 0)
			continue;

		const bool written = write_count[g] > 0;
		const u32 score = (written ? 1000u : 0u) + read_count[g] * 4u + write_count[g] * 4u;
		candidates[num_candidates++] = {static_cast<u8>(g), score, written};
	}

	if (num_candidates == 0)
		return false;

	std::sort(candidates, candidates + num_candidates, [](const Candidate& a, const Candidate& b) {
		if (a.score != b.score)
			return a.score > b.score;
		return a.guest < b.guest;
	});

	// Host registers for the loop; instructions with pressure need two of them for themselves.
	u8 hosts[kMaxLoopPins];
	int host_count = 0;
	for (const u8 h : kLoopPinHostRegs)
	{
		if (!_isEePinHost(h))
			hosts[host_count++] = h;
	}
	if (has_calleesaved_pressure)
		host_count = std::max(host_count - 2, 0);

	int pin_count = 0;
	int hosts_used = 0;
	recBeginOaknutEmit();
	for (int c = 0; c < num_candidates; ++c)
	{
		const u8 g = candidates[c].guest;
		int h = _eePinHost(g);
		if (h >= 0)
		{
			// It is in its register already. A loop that changes it need not store it every time around, unless code
			// that the loop calls may change the register.
			if (!candidates[c].written || oakIsCallerSaved(h))
				continue;
		}
		else
		{
			if (hosts_used == host_count)
				continue;
			h = hosts[hosts_used++];
			oakLoad64(oakXRegister(h), {oak::util::X27, eeGpr128Offset(g)});
		}
		s_loopPins[pin_count++] = {g, static_cast<u8>(h), candidates[c].written};
		s_loopPinGuestMask |= (1u << g);

		x86regs[h].inuse = 1;
		x86regs[h].type = X86TYPE_GPR;
		x86regs[h].reg = static_cast<s8>(g);
		// Mark written pins dirty upfront so branch-likely exit paths (where the write
		// only executes in the taken delay slot) always spill on exit.
		x86regs[h].mode = MODE_READ | (candidates[c].written ? MODE_WRITE : 0);
		x86regs[h].needed = 0;
		x86regs[h].looppin = 1;
		x86regs[h].counter = g_x86AllocCounter++;
	}
	recEndOaknutEmit();
	if (pin_count == 0)
		return false;
	s_loopPinCount = pin_count;
	s_loopHeaderPtr = oakGetCurrentCodePointer();
	s_loopStartPc = startpc;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oracleSelfLoopCompiledBlocks++;
	s_oracleSelfLoopTotalPins += static_cast<u64>(pin_count);
#endif
	return true;
}

// Skip MPEG Game-Fix
static void skipMPEGReturnTrue_emit_oaknut()
{
	recBeginOaknutEmit();
	recStoreEePins(31);
	oakAsm->MOV(OAK_WSCRATCH, 1);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[2].UL[0]))});
	oakAsm->MOV(OAK_WSCRATCH, 0);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[2].UL[1]))});
	oakLoad32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[31].UL[0]))});
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	recLoadEePins(2);
	recEndOaknutEmit();
}

static bool skipMPEG_By_Pattern(u32 sPC)
{

	if (!CHECK_SKIPMPEGHACK)
		return 0;

	// sceMpegIsEnd: lw reg, 0x40(a0); jr ra; lw v0, 0(reg)
	if ((s_nEndBlock == sPC + 12) && (memRead32(sPC + 4) == 0x03e00008))
	{
		const u32 code = memRead32(sPC);
		const u32 p1 = 0x8c800040;
		const u32 p2 = 0x8c020000 | (code & 0x1f0000) << 5;
		if ((code & 0xffe0ffff) != p1)
			return 0;
		if (memRead32(sPC + 8) != p2)
			return 0;
		skipMPEGReturnTrue_emit_oaknut();
		iBranchTest();
		g_branch = 1;
		pc = s_nEndBlock;
		return 1;
	}
	return 0;
}

static u8* recSkipTimeoutLoop_emit_oaknut(u32 startpc, s32 reg)
{
	const s64 v0_offset = static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0].UL[0]) + reg * sizeof(GPR_reg));
	u8* link_patch = nullptr;

	recBeginOaknutEmit();
	// Events come in the middle of the loop, which then goes on from its start. An interrupt returns to the pc in memory,
	// and a block that was jumped to does not have its own there.
	if (!RETSTACK_ORACLE_BREAK(3))
		recStoreGuestPc_emit_oaknut(startpc);
	recStoreEePins(reg); // the loop counts in memory
	// Flush RECCYCLE to memory so cycle is up-to-date
	recFlushReccycle();
	oakLoad32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakLoad32(oak::util::W1, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.nextEventCycle))});
	oakAsm->CMP(oak::util::W0, oak::util::W1);

	oak::Label not_dispatcher;
	oakAsm->B(oak::Cond::CC, not_dispatcher);
	oakAsm->ADD(oak::util::W0, oak::util::W0, 8);
	oakStore32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	recReloadReccycle();
	oakEmitJmp(DispatcherEvent);

	oakAsm->l(not_dispatcher);
	oakLoad32(oak::util::W2, {oak::util::X27, v0_offset});
	oakAsm->ADD(oak::util::W3, oak::util::W0, oak::util::W2, oak::AddSubShift::LSL, 3);
	oakAsm->CMP(oak::util::W1, oak::util::W3);
	oakAsm->CSEL(oak::util::W3, oak::util::W1, oak::util::W3, oak::Cond::CC);
	oakStore32(oak::util::W3, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.cycle))});
	oakAsm->SUB(oak::util::W3, oak::util::W3, oak::util::W0);
	oakAsm->LSR(oak::util::W3, oak::util::W3, 3);
	oakAsm->SUBS(oak::util::W2, oak::util::W2, oak::util::W3);
	oakStore32(oak::util::W2, {oak::util::X27, v0_offset});
	recReloadReccycle();
	if (!RETSTACK_ORACLE_BREAK(6))
		recLoadEePins(reg);
	oakEmitCondBranch(oak::Cond::NE, DispatcherEvent);
	oakAsm->MOV(OAK_WSCRATCH, s_nEndBlock);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	link_patch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();

	return link_patch;
}

// At the start of a wait loop of several blocks: if a turn of it changes nothing, the time of the next event has come.
static void recSkipWaitLoop(EeWaitLoop* loop)
{
	constexpr u32 kWorthIt = 64; // cycles to the event; a call costs about as much as a turn of a small loop
	const u32 startpc = loop->start;
	recBeginOaknutEmit();
	oak::Label run, run_after_call;
	oakAsm->CMN(oak::util::W24, kWorthIt);
	oakAsm->B(oak::Cond::PL, run);
	oakMoveAddressToReg(oak::util::X0, loop);
	oakAsm->LDR(oak::util::W1, oak::util::X0);
	oakAsm->SUBS(oak::util::W1, oak::util::W1, 1);
	oakAsm->STR(oak::util::W1, oak::util::X0);
	oakAsm->B(oak::Cond::PL, run);
	recStoreEePins();
	oakEmitCall(reinterpret_cast<const void*>(recTurnOfWaitLoop));
	recLoadEePins();
	oakAsm->CBZ(oak::util::W0, run_after_call);
	oakAsm->MOV(oak::util::W24, oak::util::WZR);
	recStoreGuestPc_emit_oaknut(startpc);
	oakEmitCall(ExitEvent);
	recEndOaknutEmit();
	// The events may have brought other code here, so not into this block but to whatever is at its address now.
	recBlocks.Link(HWADDR(startpc), reinterpret_cast<s32*>(recBlockLinkPatchpoint_emit_oaknut()), DispatcherReg);
	recBeginOaknutEmit();
	oakAsm->l(run_after_call);
	oakAsm->l(run);
	recEndOaknutEmit();
}

static bool recSkipTimeoutLoop(u32 startpc, s32 reg, bool is_timeout_loop)
{
	if (!EmuConfig.Speedhacks.WaitLoop || !is_timeout_loop)
		return false;

	// basically, if the time it takes the loop to run is shorter than the
	// time to the next event, then we want to skip ahead to the event, but
	// update v0 to reflect how long the loop would have run for.

	// if (cycle >= nextEventCycle) { jump to dispatcher, we're running late }
	// new_cycles = min(v0 * 8, nextEventCycle)
	// new_v0 = (new_cycles - cycles) / 8
	// if new_v0 > 0 { jump to dispatcher because loop exited early }
	// else new_v0 is 0, so exit loop


	// TODO: In the case where nextEventCycle < cycle because it's overflowed, tack 8
	// cycles onto the event count, so hopefully it'll wrap around. This is pretty
	// gross, but until we switch to 64-bit counters, not many better options.
//	not_dispatcher.SetTarget();

//	recBlocks.Link(HWADDR(s_nEndBlock), xJcc32());
	u8* link_patch = recSkipTimeoutLoop_emit_oaknut(startpc, reg);
	recBlocks.Link(HWADDR(s_nEndBlock), reinterpret_cast<s32*>(link_patch), DispatcherReg);

	g_branch = 1;
	pc = s_nEndBlock;

	return true;
}

static void recEELoadMainHook_emit_oaknut()
{
	recBeginOaknutEmit();
	recFlushReccycle(); // the hook may move nextEventCycle (ELF entry callbacks)
	recStoreEePins();
	oakEmitCall(reinterpret_cast<void*>(eeloadHook));
	recReloadReccycle();
	recLoadEePins();
	recEndOaknutEmit();
}

static void recEELoadExecHook_emit_oaknut()
{
	recBeginOaknutEmit();
	recFlushReccycle();
	recStoreEePins();
	oakEmitCall(reinterpret_cast<void*>(eeloadHook2));
	recReloadReccycle();
	recLoadEePins();
	recEndOaknutEmit();
}

static void recGoemonPreloadTlb_emit_oaknut()
{
	recBeginOaknutEmit();
	recStoreEePins();
	oakEmitCall(reinterpret_cast<void*>(GoemonPreloadTlb));
	recLoadEePins();
	recEndOaknutEmit();
}

static void recGoemonUnloadTlb_emit_oaknut()
{
	recBeginOaknutEmit();
	recStoreEePins();
	oakLoad32(oak::util::W0, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[4].UL[0]))});
	oakEmitCall(reinterpret_cast<void*>(GoemonUnloadTlb));
	recLoadEePins();
	recEndOaknutEmit();
}

static u8* recShortBlockLink_emit_oaknut(u32 scaled_cycles)
{
	u8* link_patch = nullptr;
	recBeginOaknutEmit();
	// Update RECCYCLE for the linked block (JITCompile / event handlers call recFlushReccycle).
	if (scaled_cycles <= 4095)
		oakAsm->ADD(oak::util::W24, oak::util::W24, (int)scaled_cycles);
	else
	{
		oakAsm->MOV(OAK_WSCRATCH, scaled_cycles);
		oakAsm->ADD(oak::util::W24, oak::util::W24, OAK_WSCRATCH);
	}
	link_patch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return link_patch;
}

// Experimental IR remains available for separate research builds. App Debug and
// Release builds keep it disabled even when stale properties or oracle overrides
// request it; native self-tests alone must never enable the gameplay IR route.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static int s_oracleEeIrModeOverride = -1;
static int s_oracleEeIrFastLoadOverride = -1;
static int s_oracleEeIrColdContextOverride = -1;
static int s_oracleEeIrRegisterAllocationOverride = -1;
static u32 s_oracleEeIrLastFrameSize = 0;
static u64 s_fast_scalar_load_compiles = 0;
static u64 s_cold_context_load_compiles = 0;
static u64 s_cop1_lwc1_compiles = 0, s_cop1_swc1_compiles = 0;
extern "C" void EmuCoreXOracleSetEeIrMode(int mode)
{
	if (mode >= -1 && mode <= 1)
		s_oracleEeIrModeOverride = mode;
}

extern "C" void EmuCoreXOracleGetEeIrCop1Counts(u64* mfc1, u64* mtc1, u64* cfc1, u64* ctc1)
{
	if (mfc1) *mfc1 = s_cop1_mfc1_compiles;
	if (mtc1) *mtc1 = s_cop1_mtc1_compiles;
	if (cfc1) *cfc1 = s_cop1_cfc1_compiles;
	if (ctc1) *ctc1 = s_cop1_ctc1_compiles;
}
extern "C" u64 EmuCoreXOracleGetEeIrMovCounts() { return s_cop1_mov_s_compiles; }
static u64 s_cop1_compare_compiles[4] = {};
static u64 s_cop1_compare_fusions = 0;
extern "C" u64 EmuCoreXOracleEeIrCompareFusions() { return s_cop1_compare_fusions; }
extern "C" void EmuCoreXOracleGetEeIrCompareCounts(u64* clear, u64* equal, u64* less, u64* less_equal)
{
	if (clear) *clear = s_cop1_compare_compiles[0];
	if (equal) *equal = s_cop1_compare_compiles[1];
	if (less) *less = s_cop1_compare_compiles[2];
	if (less_equal) *less_equal = s_cop1_compare_compiles[3];
}
extern "C" void EmuCoreXOracleGetEeIrCop1MemoryCounts(u64* lwc1, u64* swc1)
{
	if (lwc1) *lwc1 = s_cop1_lwc1_compiles;
	if (swc1) *swc1 = s_cop1_swc1_compiles;
}
extern "C" u64 EmuCoreXOracleGetEeIrUnaryCounts() { return s_cop1_unary_compiles; }
extern "C" void EmuCoreXOracleGetEeIrCop1MaxMinCounts(u64* max_s, u64* min_s)
{
	if (max_s) *max_s = s_cop1_max_s_compiles;
	if (min_s) *min_s = s_cop1_min_s_compiles;
}
extern "C" void EmuCoreXOracleSetEeIrRegisterAllocation(int mode)
{
	if (mode >= -1 && mode <= 1)
		s_oracleEeIrRegisterAllocationOverride = mode;
}
extern "C" u32 EmuCoreXOracleGetEeIrLastFrameSize() { return s_oracleEeIrLastFrameSize; }
extern "C" u64 EmuCoreXOracleGetEeIrDirectStoreCounts() { return s_direct_scalar_store_compiles; }
extern "C" u64 EmuCoreXOracleGetEeIrDirectLoadCounts() { return s_direct_scalar_load_compiles; }
extern "C" void EmuCoreXOracleSetEeIrFastLoads(int mode)
{
	if (mode >= -1 && mode <= 1)
		s_oracleEeIrFastLoadOverride = mode;
}
extern "C" u64 EmuCoreXOracleGetEeIrFastLoadCounts() { return s_fast_scalar_load_compiles; }
extern "C" void EmuCoreXOracleSetEeIrColdContext(int mode)
{
	if (mode >= -1 && mode <= 1)
		s_oracleEeIrColdContextOverride = mode;
}
extern "C" u64 EmuCoreXOracleGetEeIrColdContextCompiles() { return s_cold_context_load_compiles; }
extern "C" u64 EmuCoreXOracleGetEeIrBc1Counts() { return s_cop1_bc1_compiles; }
extern "C" bool EmuCoreXOracleGetEeCompiledBlock(u32 guest_pc, const void** host, u32* bytes)
{
	if (host)
		*host = nullptr;
	if (bytes)
		*bytes = 0;

	const BASEBLOCKEX* const block = recBlocks.Get(HWADDR(guest_pc));
	if (!block || block->startpc != HWADDR(guest_pc) || !block->fnptr || block->x86size == 0)
		return false;

	if (host)
		*host = reinterpret_cast<const void*>(block->fnptr);
	if (bytes)
		*bytes = block->x86size;
	return true;
}
extern "C" void EmuCoreXOracleResetEeSelfLoopStats()
{
	s_oracleSelfLoopCompiledBlocks = 0;
	s_oracleSelfLoopTotalPins = 0;
	s_oracleSelfLoopBackedgesEmitted = 0;
}
extern "C" void EmuCoreXOracleGetEeSelfLoopStats(u64* blocks, u64* pins, u64* backedges)
{
	if (blocks) *blocks = s_oracleSelfLoopCompiledBlocks;
	if (pins) *pins = s_oracleSelfLoopTotalPins;
	if (backedges) *backedges = s_oracleSelfLoopBackedgesEmitted;
}
// Guest instructions of the block at this address, 0 if there is none.
extern "C" u32 EmuCoreXOracleGetEeBlockSize(u32 guest_pc)
{
	const BASEBLOCKEX* const block = recBlocks.Get(HWADDR(guest_pc));
	return (block && block->startpc == HWADDR(guest_pc)) ? block->size : 0;
}
extern "C" bool EmuCoreXOracleGetEeBlockBackedge(u32 guest_pc, uptr* site, uptr* stub)
{
	if (site) *site = 0;
	if (stub) *stub = 0;
	const BASEBLOCKEX* const block = recBlocks.Get(HWADDR(guest_pc));
	if (!block || block->startpc != HWADDR(guest_pc))
		return false;
	if (site) *site = block->backedge_site;
	if (stub) *stub = block->backedge_stub;
	return true;
}
extern "C" void EmuCoreXOracleResetEeRetStackStats()
{
	s_oracleEeRetStackCallImm = 0;
	s_oracleEeRetStackCallReg = 0;
	s_oracleEeRetStackReturns = 0;
	s_oracleEeRetStackReenters = 0;
}
extern "C" void EmuCoreXOracleGetEeRetStackStats(u64* call_imm, u64* call_reg, u64* ret_sites, u64* reenters)
{
	if (call_imm) *call_imm = s_oracleEeRetStackCallImm;
	if (call_reg) *call_reg = s_oracleEeRetStackCallReg;
	if (ret_sites) *ret_sites = s_oracleEeRetStackReturns;
	if (reenters) *reenters = s_oracleEeRetStackReenters;
}
extern "C" void EmuCoreXOracleForceNextRecompileReset()
{
	eeRecNeedsReset = true;
}
// Places the next (reset) code cache at its last slab and/or with only hot_room bytes left in the
// slab beside its first cold chunk, and shrinks every slab so that this room is hot_size at most
// (0 keeps the normal value for each).
extern "C" void EmuCoreXOracleSetEeSlabLayout(bool last_slab, u32 hot_room, u32 hot_size)
{
	s_oracleLastSlab = last_slab;
	s_oracleHotRoom = hot_room;
	s_oracleSlabSize = hot_size ? hot_size + static_cast<u32>(kEeColdChunkSize) : 0;
}
struct EmuCoreXOracleEeSlabStats
{
	u64 abandons, truncations, overruns, thunk_spills, max_step_bytes, max_cold_bytes, step_reserve, cold_reserve;
	u64 hot_bytes, cold_bytes, slabs, slab_size, full_resets;
};
extern "C" void EmuCoreXOracleGetEeSlabStats(EmuCoreXOracleEeSlabStats* stats, bool reset)
{
	*stats = {s_oracleHotAbandons, s_oracleHotTruncations, s_oracleSlabOverruns, s_oracleThunkSpills,
		s_oracleMaxStepBytes, s_oracleMaxColdBytes, kEeCompileStepReserve, kEeColdBlockReserve,
		s_leftSlabsHotBytes + static_cast<u64>(recPtr - s_slabBase), s_coldBytes, s_slabNumber, kEeSlabSize, s_fullResets};
	if (reset)
	{
		s_oracleHotAbandons = s_oracleHotTruncations = s_oracleSlabOverruns = s_oracleThunkSpills = 0;
		s_oracleMaxStepBytes = s_oracleMaxColdBytes = 0;
	}
}
extern "C" void EmuCoreXOracleResetEeSuperblockStats()
{
	s_oracleSbBlocks = 0;
	s_oracleSbGuards = 0;
	s_oracleSbColdStubs = 0;
	s_oracleSbConstFallthroughs = 0;
	s_oracleSbColdBlocks = 0;
	s_oracleSbColdMinDisp = ~0ull;
	s_oracleSbColdMaxDisp = 0;
}
extern "C" void EmuCoreXOracleGetEeSuperblockStats(u64* superblocks, u64* guard_branches,
	u64* cold_stubs, u64* const_fallthroughs)
{
	if (superblocks) *superblocks = s_oracleSbBlocks;
	if (guard_branches) *guard_branches = s_oracleSbGuards;
	if (cold_stubs) *cold_stubs = s_oracleSbColdStubs;
	if (const_fallthroughs) *const_fallthroughs = s_oracleSbConstFallthroughs;
}
extern "C" void EmuCoreXOracleGetEeSuperblockColdMetrics(u64* cold_blocks, u64* min_disp, u64* max_disp)
{
	if (cold_blocks) *cold_blocks = s_oracleSbColdBlocks;
	if (min_disp) *min_disp = (s_oracleSbColdBlocks > 0) ? s_oracleSbColdMinDisp : 0;
	if (max_disp) *max_disp = s_oracleSbColdMaxDisp;
}
#endif

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) || 	(defined(EMUCOREX_ENABLE_EXPERIMENTAL_IR) && EMUCOREX_ENABLE_EXPERIMENTAL_IR)
#define EMUCOREX_EE_IR_COMPILED 1
#endif

#ifdef EMUCOREX_EE_IR_COMPILED
static bool EeIrEnabled()
{
#if defined(__ANDROID__) && defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && \
	defined(EMUCOREX_ENABLE_EXPERIMENTAL_IR) && EMUCOREX_ENABLE_EXPERIMENTAL_IR
	if (s_oracleEeIrModeOverride >= 0)
		return s_oracleEeIrModeOverride == 1;
	static const bool s_enabled = []() {
		char value[PROP_VALUE_MAX] = {};
		const bool enabled = __system_property_get("debug.emucorex.ee_ir", value) > 0 && value[0] == '1';
		__android_log_print(ANDROID_LOG_INFO, "EEIR", "enabled=%u property=debug.emucorex.ee_ir", enabled ? 1u : 0u);
		return enabled;
	}();
	return s_enabled;
#else
	return false;
#endif
}

// Debug aid: restrict the IR path to a physical PC range for bisection.
static bool EeIrInRange(u32 phys)
{
#if defined(__ANDROID__) && defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static const u32 s_min = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_min", value) > 0 ? static_cast<u32>(strtoul(value, nullptr, 16)) : 0u;
	}();
	static const u32 s_max = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_max", value) > 0 ? static_cast<u32>(strtoul(value, nullptr, 16)) : 0xffffffffu;
	}();
	static const bool s_logged = []() {
		__android_log_print(ANDROID_LOG_INFO, "EEIR", "physical_pc_range=[%08x,%08x)", s_min, s_max);
		return true;
	}();
	(void)s_logged;
	return phys >= s_min && phys < s_max;
#else
	(void)phys;
	return true;
#endif
}

// Exit hooks for the inline IR body: reuse the legacy block tail so pc
// storage, event tests and block linking behave exactly like a legacy block.
static void EeIrGuestExitHook(void* ctx, u32 guest_pc, bool annulled_delay_slot)
{
	const u32 saved_cycles = s_nBlockCycles;
	if (annulled_delay_slot)
		s_nBlockCycles -= *static_cast<const u32*>(ctx);
	SetBranchImm(guest_pc);
	s_nBlockCycles = saved_cycles;
}

static void EeIrIndirectExitHook(void* ctx)
{
	// The target address arrives in W16.
	g_branch = 1;
	recBeginOaknutEmit();
	oakStore32(oak::util::W16, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	recEndOaknutEmit();
	recFlushForBlockExit();
	iBranchTest();
}

static void EeIrBeforeMemoryHook(void* ctx, u32 guest_pc, bool delay_slot)
{
	// Match the legacy VTLB emitters: cpuRegs.pc holds the faulting
	// instruction address and IsDelaySlot marks delay-slot accesses, so a TLB
	// exception reports the correct EPC/BD to the guest handler.
	recBeginOaknutEmit();
	oakAsm->MOV(OAK_WSCRATCH, guest_pc);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.pc))});
	oakAsm->MOV(OAK_WSCRATCH, delay_slot ? 1u : 0u);
	oakStore32(OAK_WSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.IsDelaySlot))});
	recEndOaknutEmit();
}

static void EeIrBeforeHelperHook(void* ctx)
{
	recFlushReccycle();
}

static void EeIrAfterHelperHook(void* ctx)
{
	recReloadReccycle();
}

static void EeIrAfterMemoryHook(void* ctx)
{
	// A successful access in a delay slot must not leave BD state behind
	// for a later legacy instruction or an event-handler exception.
	oakStore32(oak::util::WZR, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.IsDelaySlot))});
}

// Compiles one guest block through the shared IR. Returns false when the block
// needs the legacy recompiler (unsupported opcode, trap, different block
// boundary, ...). Nothing is emitted before CanLower passes, so a false return
// leaves the code buffer untouched.
static bool TryCompileEeIrBlock(const u32 startpc)
{
	const u32 insts = (s_nEndBlock - startpc) >> 2;
	if (insts == 0 || insts > 4096)
		return false;
	for (u32 guest_pc = startpc; guest_pc < s_nEndBlock; guest_pc += 4)
	{
		if (OpcodeFamilies::EEShouldInterpret(*reinterpret_cast<const u32*>(PSM(guest_pc))))
			return false;
	}

	bool quad_memory = true;
#if defined(__ANDROID__)
	static const bool enable_quad_memory = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_quad", value) == 0 || value[0] != '0';
	}();
	quad_memory = enable_quad_memory;
#endif
	ir::Function fn;
	u32 end = 0;
	std::string error;
	if (!EeIr::LiftBlock(reinterpret_cast<const u32*>(PSM(startpc)), {startpc, insts, quad_memory}, fn, &end, &error))
		return false;

	if (end != s_nEndBlock)
		return false;

	if (!EeIr::CanLower(fn, true, &error))
		return false;

	// Cycle accounting must match the legacy loop exactly.
	u32 delay_cycles = 0;
	for (u32 cycle_pc = startpc; cycle_pc < s_nEndBlock; cycle_pc += 4)
	{
		cpuRegs.code = *reinterpret_cast<const u32*>(PSM(cycle_pc));
		const OPCODE& opcode = GetCurrentInstruction();
		const u32 cycles = (cpuRegs.code == 0 ? 9 : opcode.cycles) * (2 - ((cpuRegs.CP0.n.Config >> 18) & 0x1));
		s_nBlockCycles += cycles;
		delay_cycles = cycles;
	}

	EeIr::LowerHooks hooks;
	hooks.ctx = &delay_cycles;
	hooks.guest_exit = &EeIrGuestExitHook;
	hooks.indirect_exit = &EeIrIndirectExitHook;
	hooks.before_memory = &EeIrBeforeMemoryHook;
	hooks.before_helper = &EeIrBeforeHelperHook;
	hooks.after_helper = &EeIrAfterHelperHook;
	hooks.after_memory = &EeIrAfterMemoryHook;
	// These two memory hooks emit integer state stores only; C-helper hooks
	// retain the full caller-save clobber contract.
	hooks.memory_preserves_vectors = true;
	hooks.ee_fastmem_abi = true;

	EeIr::LowerOutput out;
	EeIr::LowerOptions options;
	options.inline_body = true;
	options.hooks = &hooks;
#if defined(__ANDROID__)
	static const bool allocate_registers = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_regalloc", value) == 0 || value[0] != '0';
	}();
	options.allocate_registers = allocate_registers;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleEeIrRegisterAllocationOverride >= 0)
		options.allocate_registers = s_oracleEeIrRegisterAllocationOverride == 1;
#endif
	static const bool allocate_vector_registers = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_vector_regalloc", value) == 0 || value[0] != '0';
	}();
	options.allocate_vector_registers = allocate_vector_registers;
	static const bool optimize_ir = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_optimize", value) == 0 || value[0] != '0';
	}();
	options.optimize_ir = optimize_ir;
	static const bool inline_division = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_native_div", value) == 0 || value[0] != '0';
	}();
	options.inline_division = inline_division;
	static const bool direct_quad_memory = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_direct_quad", value) == 0 || value[0] != '0';
	}();
	options.direct_quad_memory = direct_quad_memory;
	static const bool direct_ee_loads = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_direct_loads", value) == 0 || value[0] != '0';
	}();
	options.direct_ee_loads = direct_ee_loads;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static const bool fastmem_ee_loads = []() {
		char value[PROP_VALUE_MAX] = {};
		// Measured Load32 path within opt-in EE IR; zero retains the VTLB A/B baseline.
		return __system_property_get("debug.emucorex.ee_ir_fastmem", value) == 0 || value[0] != '0';
	}();
	options.fastmem_ee_loads = s_oracleEeIrFastLoadOverride >= 0 ? s_oracleEeIrFastLoadOverride == 1 : fastmem_ee_loads;
	static const bool cold_context = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_cold_context", value) > 0 && value[0] == '1';
	}();
	options.fastmem_ee_cold_context = s_oracleEeIrColdContextOverride >= 0 ? s_oracleEeIrColdContextOverride == 1 : cold_context;
#endif
	static const bool direct_ee_stores = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_direct_stores", value) == 0 || value[0] != '0';
	}();
	options.direct_ee_stores = direct_ee_stores;
	static const bool direct_quad_vectors = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_direct_vectors", value) == 0 || value[0] != '0';
	}();
	options.direct_quad_vectors = direct_quad_vectors;
	static const bool reuse_spill_slots = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_spill_reuse", value) == 0 || value[0] != '0';
	}();
	options.reuse_spill_slots = reuse_spill_slots;
	static const bool forward_quad_state = []() {
		char value[PROP_VALUE_MAX] = {};
		return __system_property_get("debug.emucorex.ee_ir_quad_forward", value) == 0 || value[0] != '0';
	}();
	options.forward_quad_state = forward_quad_state;
#endif
	if (!EeIr::LowerBlock(fn, options, nullptr, 0, &out, &error))
	{
		Console.Warning("EE IR: %s", error.c_str());
		return false;
	}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_direct_scalar_store_compiles += out.direct_ee_store_operations;
	s_cop1_compare_fusions += out.fused_ee_cop1_compares;
	s_oracleEeIrLastFrameSize = out.frame_size;
	s_direct_scalar_load_compiles += out.direct_ee_load_operations;
	s_fast_scalar_load_compiles += out.fastmem_ee_load_operations;
	s_cold_context_load_compiles += out.cold_context_ee_load_operations;
	if (out.cold_context_ee_load_operations && (s_cold_context_load_compiles & (s_cold_context_load_compiles - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "EEIR", "compiled_cold_context_loads=%llu", static_cast<unsigned long long>(s_cold_context_load_compiles));
	if (out.fastmem_ee_load_operations && (s_fast_scalar_load_compiles & (s_fast_scalar_load_compiles - 1)) == 0)
		__android_log_print(ANDROID_LOG_INFO, "EEIR", "compiled_fast_loads=%llu", static_cast<unsigned long long>(s_fast_scalar_load_compiles));
#endif
#if defined(__ANDROID__)
	// Process-local compilation counts prove that the enabled path is used,
	// without instrumenting every execution of a hot guest block.
	static u64 compiled_blocks = 0;
	static u64 guest_instructions = 0;
	static u64 native_bytes = 0;
	static u64 division_pairs = 0;
	static u64 quad_operations = 0;
	static u64 direct_quad_operations = 0, direct_quad_vector_operations = 0;
	static u64 vector_alu_operations = 0, packed_word_shifts = 0, vector_compare_minmax = 0;
	static u64 vector_shuffles = 0, fused_multiply_pairs = 0;
	static u64 merge_memory_instructions = 0;
	static u64 direct_ee_load_operations = 0;
	static u64 direct_ee_store_operations = 0;
	static u64 packed_narrow_operations = 0, packed_saturating_operations = 0;
	static u64 packed_permutation_operations = 0;
	static u64 hilo_bank1_instructions = 0, multiply_accumulate_instructions = 0, plzcw_instructions = 0;
	static u64 full_hilo_reads = 0, full_hilo_writes = 0, widening_products = 0, variable_shifts = 0;
	for (u32 pc = startpc; pc < s_nEndBlock; pc += 4)
	{
		const u32 word = *reinterpret_cast<const u32*>(PSM(pc));
		const u32 op = word >> 26;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (op == 0x11 && ((word >> 21) & 31u) == 16 && ((word >> 6) & 31u) == 0)
		{
			const u32 funct = word & 63u;
			if (funct == 0x30 || funct == 0x32 || funct == 0x34 || funct == 0x36)
			{
				const u32 kind = (funct - 0x30) / 2;
				const u64 count = ++s_cop1_compare_compiles[kind];
				if ((count & (count - 1)) == 0)
				{
					static constexpr const char* names[] = {"c_f", "c_eq_s", "c_lt_s", "c_le_s"};
					__android_log_print(ANDROID_LOG_INFO, "EEIR", "compiled_%s=%llu",
						names[kind], static_cast<unsigned long long>(count));
				}
			}
		}
		if (op == 0x31 || op == 0x39)
		{
			const bool store = op == 0x39;
			const u64 count = store ? ++s_cop1_swc1_compiles : ++s_cop1_lwc1_compiles;
			if ((count & (count - 1)) == 0)
				__android_log_print(ANDROID_LOG_INFO, "EEIR", "compiled_%s=%llu",
					store ? "swc1" : "lwc1", static_cast<unsigned long long>(count));
		}
#endif
		if (op == 0x11)
		{
			const u32 rs = (word >> 21) & 0x1f;
			switch (rs)
			{
				case 0x00: ++s_cop1_mfc1_compiles; break;
				case 0x02: ++s_cop1_cfc1_compiles; break;
				case 0x04: ++s_cop1_mtc1_compiles; break;
				case 0x06: ++s_cop1_ctc1_compiles; break;
			}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			const u32 rt = (word >> 16) & 0x1f;
			if (rs == 0x08 && rt <= 3)
				++s_cop1_bc1_compiles;
			if (rs == 0x10 && (word & 0x3f) == 0x06)
				++s_cop1_mov_s_compiles;
			if (rs == 0x10 && ((word & 0x3f) == 0x05 || (word & 0x3f) == 0x07))
				++s_cop1_unary_compiles;
			if (rs == 0x10 && (word & 0x3f) == 0x28)
				++s_cop1_max_s_compiles;
			if (rs == 0x10 && (word & 0x3f) == 0x29)
				++s_cop1_min_s_compiles;
#endif
		}
		if (op == 0x1c)
		{
			const u32 group = word & 0x3f;
			if (group == 0x10 || group == 0x11 || group == 0x12 || group == 0x13 ||
				group == 0x18 || group == 0x19 || group == 0x1a || group == 0x1b || group == 0x20 || group == 0x21)
				++hilo_bank1_instructions;
			if (group == 0x00 || group == 0x01 || group == 0x20 || group == 0x21)
				++multiply_accumulate_instructions;
			if (group == 0x04)
				++plzcw_instructions;
		}
		if (op == 0x1a || op == 0x1b || op == 0x22 || op == 0x26 ||
			op == 0x2a || op == 0x2c || op == 0x2d || op == 0x2e)
			++merge_memory_instructions;
	}
	static u64 vector_register_values = 0, vector_save_values = 0;
	for (const ir::Block& block : fn.blocks)
		for (const ir::Inst& inst : block.insts)
		{
			if (inst.type == ir::Type::V4U32 && (inst.op == ir::Op::ReadHi || inst.op == ir::Op::ReadLo))
				++full_hilo_reads;
			if ((inst.op == ir::Op::WriteHi || inst.op == ir::Op::WriteLo) && fn.ValueType(inst.args[0]) == ir::Type::V4U32)
				++full_hilo_writes;
			if (inst.op == ir::Op::VMulWidenLoS || inst.op == ir::Op::VMulWidenHiS ||
				inst.op == ir::Op::VMulWidenLoU || inst.op == ir::Op::VMulWidenHiU)
				++widening_products;
			if (inst.op == ir::Op::VShlEach || inst.op == ir::Op::VShrUEach || inst.op == ir::Op::VShrSEach)
				++variable_shifts;
			if (inst.op == ir::Op::DivS || inst.op == ir::Op::DivU)
				++division_pairs;
			if (inst.op == ir::Op::Load128 || inst.op == ir::Op::Store128)
				++quad_operations;
			if (inst.type == ir::Type::V4U32 && (inst.op == ir::Op::Add || inst.op == ir::Op::Sub ||
				inst.op == ir::Op::And || inst.op == ir::Op::Or || inst.op == ir::Op::Xor || inst.op == ir::Op::Not))
				++vector_alu_operations;
			if ((inst.op == ir::Op::VShl || inst.op == ir::Op::VShrU || inst.op == ir::Op::VShrS) && (inst.imm == 0 || inst.imm == 32))
				++packed_word_shifts;
			if (ir::IsPackedIntegerOp(inst.op) && (inst.imm == 8 || inst.imm == 16))
				++packed_narrow_operations;
			if (inst.op == ir::Op::VAddSatS || inst.op == ir::Op::VAddSatU || inst.op == ir::Op::VSubSatS ||
				inst.op == ir::Op::VSubSatU || inst.op == ir::Op::VAbsSatS)
				++packed_saturating_operations;
			if (inst.type == ir::Type::V4U32 && (inst.op == ir::Op::VMinS || inst.op == ir::Op::VMinU ||
				inst.op == ir::Op::VMaxS || inst.op == ir::Op::VMaxU || inst.op == ir::Op::VCmpEq || inst.op == ir::Op::VCmpNe ||
				inst.op == ir::Op::VCmpLtS || inst.op == ir::Op::VCmpLtU || inst.op == ir::Op::VCmpLeS || inst.op == ir::Op::VCmpLeU))
				++vector_compare_minmax;
			if (inst.op == ir::Op::VShuffle || inst.op == ir::Op::VShuffle2)
				++vector_shuffles;
			if (ir::IsPackedLanePermutationOp(inst.op) || inst.op == ir::Op::VShuffleBytes)
				++packed_permutation_operations;
		}
	fused_multiply_pairs += out.fused_multiply_pairs;
	direct_quad_operations += out.direct_quad_operations;
	direct_ee_load_operations += out.direct_ee_load_operations;
	direct_ee_store_operations += out.direct_ee_store_operations;
	direct_quad_vector_operations += out.direct_quad_vector_operations;
	vector_register_values += out.vector_register_values;
	vector_save_values += out.vector_save_values;
	++compiled_blocks;
	guest_instructions += insts;
	native_bytes += out.host_size;
	if ((compiled_blocks <= 1024 && (compiled_blocks & (compiled_blocks - 1)) == 0) ||
		(compiled_blocks % 4096) == 0)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		const unsigned long long cop1_mov_s_compiles = static_cast<unsigned long long>(s_cop1_mov_s_compiles);
		const unsigned long long cop1_max_s_compiles = static_cast<unsigned long long>(s_cop1_max_s_compiles);
		const unsigned long long cop1_min_s_compiles = static_cast<unsigned long long>(s_cop1_min_s_compiles);
#else
		constexpr unsigned long long cop1_mov_s_compiles = 0;
		constexpr unsigned long long cop1_max_s_compiles = 0, cop1_min_s_compiles = 0;
#endif
		__android_log_print(ANDROID_LOG_INFO, "EEIR",
			"compiled_blocks=%llu guest_instructions=%llu native_bytes=%llu last_pc=%08x regalloc=%u optimize=%u registers=%u spills=%u frame=%u native_div=%u division_pairs=%llu quad=%u quad_operations=%llu direct_quad=%llu spill_reuse=%u slots=%u vector_alu=%llu quad_forward=%u vector_regalloc=%u vector_registers=%llu vector_homes=%llu direct_vectors=%u direct_vector_quad=%llu packed_word_shifts=%llu vector_compare_minmax=%llu vector_shuffles=%llu fused_multiply_pairs=%llu merge_memory=%llu direct_reads=%u direct_read_operations=%llu packed_narrow=%llu packed_saturating=%llu packed_permutations=%llu hilo_bank1=%llu multiply_accumulate=%llu plzcw=%llu full_hilo_reads=%llu full_hilo_writes=%llu widening_products=%llu variable_shifts=%llu cop1_mfc1=%llu cop1_mtc1=%llu cop1_cfc1=%llu cop1_ctc1=%llu cop1_mov_s=%llu cop1_max_s=%llu cop1_min_s=%llu direct_stores=%u direct_store_operations=%llu",
			static_cast<unsigned long long>(compiled_blocks),
			static_cast<unsigned long long>(guest_instructions),
			static_cast<unsigned long long>(native_bytes), startpc, options.allocate_registers ? 1u : 0u,
			options.optimize_ir ? 1u : 0u, out.register_values, out.spill_values, out.frame_size,
			options.optimize_ir && options.inline_division ? 1u : 0u, static_cast<unsigned long long>(division_pairs),
			quad_memory ? 1u : 0u, static_cast<unsigned long long>(quad_operations),
			static_cast<unsigned long long>(direct_quad_operations), options.optimize_ir && options.reuse_spill_slots ? 1u : 0u, out.spill_slots,
			static_cast<unsigned long long>(vector_alu_operations), options.optimize_ir && options.forward_quad_state ? 1u : 0u,
			options.allocate_registers && options.allocate_vector_registers ? 1u : 0u,
			static_cast<unsigned long long>(vector_register_values), static_cast<unsigned long long>(vector_save_values),
			options.direct_quad_vectors ? 1u : 0u, static_cast<unsigned long long>(direct_quad_vector_operations),
			static_cast<unsigned long long>(packed_word_shifts), static_cast<unsigned long long>(vector_compare_minmax),
			static_cast<unsigned long long>(vector_shuffles), static_cast<unsigned long long>(fused_multiply_pairs),
			static_cast<unsigned long long>(merge_memory_instructions),
			options.optimize_ir && options.direct_ee_loads && (!CHECK_CACHE || CHECK_EEREC) ? 1u : 0u,
			static_cast<unsigned long long>(direct_ee_load_operations),
			static_cast<unsigned long long>(packed_narrow_operations), static_cast<unsigned long long>(packed_saturating_operations), static_cast<unsigned long long>(packed_permutation_operations),
			static_cast<unsigned long long>(hilo_bank1_instructions), static_cast<unsigned long long>(multiply_accumulate_instructions), static_cast<unsigned long long>(plzcw_instructions),
			static_cast<unsigned long long>(full_hilo_reads), static_cast<unsigned long long>(full_hilo_writes),
			static_cast<unsigned long long>(widening_products), static_cast<unsigned long long>(variable_shifts),
			static_cast<unsigned long long>(s_cop1_mfc1_compiles), static_cast<unsigned long long>(s_cop1_mtc1_compiles),
			static_cast<unsigned long long>(s_cop1_cfc1_compiles), static_cast<unsigned long long>(s_cop1_ctc1_compiles),
			cop1_mov_s_compiles,
			cop1_max_s_compiles, cop1_min_s_compiles,
			options.optimize_ir && options.direct_ee_stores && (!CHECK_CACHE || CHECK_EEREC) ? 1u : 0u,
			static_cast<unsigned long long>(direct_ee_store_operations));
	}
#endif

	return true;
}
#endif // EMUCOREX_EE_IR_COMPILED

// Drops a block whose hot code ran out of room before any of it became reachable. It has no
// links yet (only the exits at the end of a block make them) and stale fastmem records are
// replaced when code is emitted over them, so the block entry is all there is to undo.
static void recAbandonBlockCompile(const u32 startpc, const u8* hot_start)
{
	s_eeRecHighWater = std::max(s_eeRecHighWater, oakEndBlock());
	const int index = recBlocks.Index(HWADDR(startpc));
	recBlocks.Remove(index, index);
	recResetSelfLoopState();
	recResetSuperblockState();
	s_pCurBlock = nullptr;
	s_pCurBlockEx = nullptr;

	if (hot_start == s_slabBase)
	{
		// It had the whole slab. Compile it again as two blocks, cut at the instruction reached.
		s_oversizedBlockPc = startpc;
		s_oversizedBlockEnd = pc;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleHotTruncations++;
#endif
	}
	else
	{
		recLeaveSlabOrRequestReset();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleHotAbandons++;
#endif
	}
}

static bool recTryCompileBlock(const u32 startpc, const bool here = false);
static EeFollow s_followed = {}; // of the last block, for recCompileFollowing
static void recCompileFollowing();

// Compiling ahead. The blocks a game runs are listed (EeBlockList), and the listed ones are compiled before the game gets
// to them: all that are in RAM when the cache is new, which is before the game starts and after a state is loaded, and
// the ones the game loads later in the time a frame has to spare.
static bool s_listBlocks = false;
static bool s_listPending = false; // the cache is new and nothing has been compiled ahead into it
static u32 s_listFullResets = 0;
struct ListedBlock
{
	u32 seen = 0; // the frame since which guest memory holds this block, 0 when it does not
	u8 attempts = 0;
};
static std::vector<ListedBlock> s_listed;
static std::array<u32, (EeBlockList::END_PC >> 12)> s_listPageChanged;
static size_t s_listCursor = 0;
static u32 s_listFrame = 0;

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static u32 s_oracleAheadCounts[2] = {}; // compiled at the start, in spare time
static u32* s_oracleAhead = nullptr; // the one that counts at present
#define AHEAD_ORACLE_BEGIN(kind) (s_oracleAhead = &s_oracleAheadCounts[kind])
#define AHEAD_ORACLE_END() (++*std::exchange(s_oracleAhead, nullptr))
extern "C" void EmuCoreXOracleTakeEeAheadCounts(u32* counts)
{
	std::memcpy(counts, s_oracleAheadCounts, sizeof(s_oracleAheadCounts));
	std::memset(s_oracleAheadCounts, 0, sizeof(s_oracleAheadCounts));
}
#else
#define AHEAD_ORACLE_BEGIN(kind) ((void)0)
#define AHEAD_ORACLE_END() ((void)0)
#endif

static void recListReset()
{
	// A cache that has filled up would be filled again by the same blocks.
	s_listPending = (s_listFullResets == s_fullResets);
	s_listFullResets = s_fullResets;
	s_listed.clear();
	s_listPageChanged.fill(0);
	s_listCursor = 0;
	s_listFrame = 1;
	s_listBlocks = false;
}

// Room for blocks nobody has asked for yet: the first half of the cache.
static bool recHasRoomAhead()
{
	return !eeRecNeedsReset && recPtr < SysMemory::GetEERec() + HostMemoryMap::EErecSize / 2;
}

static void recCompileListed()
{
	if (!std::exchange(s_listPending, false))
		return;
	s_listBlocks = EmuConfig.Cpu.Recompiler.EnableEEPrecompile && !EmuConfig.Gamefixes.GoemonTlbHack &&
				   !HangTrace::IsActive() && EeBlockList::SelectGame();
	if (!s_listBlocks)
		return;

	const size_t count = EeBlockList::Entries().size();
	const u64 start = GetCPUTicks();
	const u8* const code_start = recPtr;
	size_t made = 0;
	for (size_t i = 0; i < count && recHasRoomAhead(); i++)
	{
		const EeBlockList::Entry e = EeBlockList::Entries()[i];
		if (PC_GETBLOCK(e.pc)->GetFnptr() == (uptr)JITCompile && EeBlockList::HashCode(PSM(e.pc), e.words) == e.hash)
		{
			AHEAD_ORACLE_BEGIN(0);
			recRecompile(e.pc);
			AHEAD_ORACLE_END();
			made++;
		}
	}
	Console.WriteLnFmt("EE: {} of {} listed blocks compiled ahead in {} ms, {} KB", made, count,
		(GetCPUTicks() - start) * 1000 / GetTickFrequency(), (recPtr - code_start) / 1024);
}

void recCompileListedUntil(u64 deadline)
{
	if (!s_listBlocks || !eeCpuExecuting)
		return;

	// Code that has just appeared may be part of a page that is still being loaded. Every write to a page with compiled
	// code costs a fault, so wait until nothing has changed in the page for a while.
	constexpr u32 SETTLED_FRAMES = 20;
	constexpr u8 MAX_ATTEMPTS = 2; // code that keeps being overwritten and is not run again
	constexpr u32 CHECK_TIME = 16;
	constexpr size_t PER_FRAME = 2048; // hashing a long list whole in every frame would cost more than it brings
	const u32 frame = ++s_listFrame;
	const size_t count = EeBlockList::Entries().size();
	s_listed.resize(count);
	for (size_t n = 0; n < std::min(count, PER_FRAME) && recHasRoomAhead(); n++)
	{
		if (n % CHECK_TIME == 0 && GetCPUTicks() >= deadline)
			break;
		s_listCursor = (s_listCursor + 1 < count) ? s_listCursor + 1 : 0;
		const EeBlockList::Entry e = EeBlockList::Entries()[s_listCursor];
		ListedBlock& b = s_listed[s_listCursor];
		if (b.attempts >= MAX_ATTEMPTS || PC_GETBLOCK(e.pc)->GetFnptr() != (uptr)JITCompile)
			continue;
		if (EeBlockList::HashCode(PSM(e.pc), e.words) != e.hash)
		{
			b.seen = 0;
			continue;
		}
		u32& page_changed = s_listPageChanged[e.pc >> 12];
		if (b.seen == 0)
			b.seen = page_changed = frame;
		else if (frame - page_changed >= SETTLED_FRAMES)
		{
			b.attempts++;
			AHEAD_ORACLE_BEGIN(1);
			recRecompile(e.pc);
			AHEAD_ORACLE_END();
			if (GetCPUTicks() >= deadline)
				break;
		}
	}
}

static void recRecompile(const u32 startpc)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oracleCompileCallback)
		s_oracleCompileCallback(startpc);
#endif

	pxAssert(startpc);
	s_followed = {};
	while (!recTryCompileBlock(startpc))
	{
	}
	while (s_followed.pc)
		recCompileFollowing();
}

// The code for the return from the call the last block ended with. If it cannot come right here, a jump to it does.
static void recCompileFollowing()
{
	const EeFollow f = s_followed;
	s_followed = {};
	u8* const site = recPtr;
	if (!eeRecNeedsReset && recSlabHasRoom() && PC_GETBLOCK(f.pc)->GetFnptr() == reinterpret_cast<uptr>(JITCompile))
	{
		if (!RETSTACK_ORACLE_BREAK(14))
			recBlocks.LinkFollowing(HWADDR(f.pc), site, f.unlinked);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleFollowed++;
		if (s_oracleCompileCallback)
			s_oracleCompileCallback(f.pc);
		if (s_oracleAhead)
			++*s_oracleAhead;
#endif
		// Should it not fit, it starts over elsewhere, and its removal has left the jump here.
		for (bool here = true; !recTryCompileBlock(f.pc, here); here = false)
		{
		}
		return;
	}
	recPtr += 4;
	s_eeRecHighWater = std::max(s_eeRecHighWater, recPtr);
	recBlocks.Link(HWADDR(f.pc), reinterpret_cast<s32*>(site), f.unlinked);
	HostSys::FlushInstructionCache(site, 4);
}

// Returns false when the block did not fit and has to be compiled again.
static bool recTryCompileBlock(const u32 startpc, const bool here)
{
	u32 i = 0;
	u32 willbranch3 = 0;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	const u8* oracle_step_start = nullptr;
#endif

	// Advance to the next 1 MiB slab if needed; reset only when slabs are exhausted.
	recAdvanceSlabOrRequestReset();

	if (HWADDR(startpc) == VMManager::Internal::GetCurrentELFEntryPoint())
		VMManager::Internal::EntryPointCompilingOnCPUThread();

	if (eeRecNeedsReset)
	{
		eeRecNeedsReset = false;
		recResetRaw();
		if (eeCpuExecuting)
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			s_oracleEeRetStackReenters++;
#endif
			fastjmp_jmp(&m_SetJmp_StateCheck, 2);
		}
	}

	// Emit the hot block body inside [s_slabBase, s_hotLimit).
	pxAssert(recPtr < s_hotLimit);
	oakSetAsmPtr(recPtr, s_hotLimit - recPtr);
	u8* const hot_start = here ? oakStartBlockHere() : oakStartBlock();
	recPtr = hot_start;
	JitProfiler::BlockCompileScope compile_scope(0, HWADDR(startpc));

	s_pCurBlock = PC_GETBLOCK(startpc);

	pxAssert(s_pCurBlock->GetFnptr() == (uptr)JITCompile);

	s_pCurBlockEx = recBlocks.Get(HWADDR(startpc));
	pxAssert(!s_pCurBlockEx || s_pCurBlockEx->startpc != HWADDR(startpc));

	s_pCurBlockEx = recBlocks.New(HWADDR(startpc), (uptr)recPtr);

	pxAssert(s_pCurBlockEx);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	// A block that was jumped to finds the pc of some earlier block in memory. In the tests every block spoils it first,
	// so that code which reads it without storing it goes wrong at once, not only when an event comes at the right moment.
	if (EmuCoreXOracleSkipEvents())
	{
		recBeginOaknutEmit();
		recStoreGuestPc_emit_oaknut(kOracleSpoiledPc);
		recSpoilEePins_emit_oaknut();
		recEndOaknutEmit();
	}
#endif

	if (HangTrace::IsActive())
	{
		const u32 first_code = memRead32(startpc);
		HangTrace::EmitBlockTrace(HangTrace::CPU_EE, HWADDR(startpc), first_code);
	}

	if (HWADDR(startpc) == EELOAD_START)
	{
		// The EELOAD _start function is the same across all BIOS versions
		const u32 mainjump = memRead32(EELOAD_START + 0x9c);
		if (mainjump >> 26 == 3) // JAL
			g_eeloadMain = ((EELOAD_START + 0xa0) & 0xf0000000U) | (mainjump << 2 & 0x0fffffffU);
	}

	if (g_eeloadMain && HWADDR(startpc) == HWADDR(g_eeloadMain))
	{
		recEELoadMainHook_emit_oaknut();
		if (VMManager::Internal::IsFastBootInProgress())
		{
			// There are four known versions of EELOAD, identifiable by the location of the 'jal' to the EELOAD function which
			// calls ExecPS2(). The function itself is at the same address in all BIOSs after v1.00-v1.10.
			const u32 typeAexecjump = memRead32(EELOAD_START + 0x470); // v1.00, v1.01?, v1.10?
			const u32 typeBexecjump = memRead32(EELOAD_START + 0x5B0); // v1.20, v1.50, v1.60 (3000x models)
			const u32 typeCexecjump = memRead32(EELOAD_START + 0x618); // v1.60 (3900x models)
			const u32 typeDexecjump = memRead32(EELOAD_START + 0x600); // v1.70, v1.90, v2.00, v2.20, v2.30
			if ((typeBexecjump >> 26 == 3) || (typeCexecjump >> 26 == 3) || (typeDexecjump >> 26 == 3)) // JAL to 0x822B8
				g_eeloadExec = EELOAD_START + 0x2B8;
			else if (typeAexecjump >> 26 == 3) // JAL to 0x82170
				g_eeloadExec = EELOAD_START + 0x170;
			else // There might be other types of EELOAD, because these models' BIOSs have not been examined: 18000, 3500x, 3700x, 5500x, and 7900x. However, all BIOS versions have been examined except for v1.01 and v1.10.
				Console.WriteLn("recRecompile: Could not enable launch arguments for fast boot mode; unidentified BIOS version! Please report this to the ECX developers.");
		}
	}

	if (g_eeloadExec && HWADDR(startpc) == HWADDR(g_eeloadExec)) {
		recEELoadExecHook_emit_oaknut();
    }

	g_branch = 0;
	recResetSelfLoopState();
	recResetSuperblockState();

	// reset recomp state variables
	s_nBlockCycles = 0;
	s_nBlockInterlocked = false;
	pc = startpc;
	g_cpuHasConstReg = g_cpuFlushedConstReg = 1;
	pxAssert(g_cpuConstRegs[0].UD[0] == 0);

	_initX86regs();
	_initXMMregs();
	for (int p = 0; p < g_eePinCount; ++p)
		recMarkEePin(p);


	if (EmuConfig.Gamefixes.GoemonTlbHack)
	{
		if (pc == 0x33ad48 || pc == 0x35060c)
		{
			// 0x33ad48 and 0x35060c are the return address of the function (0x356250) that populate the TLB cache
			recGoemonPreloadTlb_emit_oaknut();
		}
		else if (pc == 0x3563b8)
		{
			// Game will unmap some virtual addresses. If a constant address were hardcoded in the block, we would be in a bad situation.
			eeRecNeedsReset = true;
			// 0x3563b8 is the start address of the function that invalidate entry in TLB cache
			recGoemonUnloadTlb_emit_oaknut();
		}
	}

	// go until the next branch
	i = startpc;
	s_nEndBlock = 0xffffffff;
	s_branchTo = -1;

	// Timeout loop speedhack.
	// God of War 2 and other games (e.g. NFS series) have these timeout loops which just spin for a few thousand
	// iterations, usually after kicking something which results in an IRQ, but instead of cancelling the loop,
	// they just let it finish anyway. Such loops look like:
	//
	//   00186D6C addiu  v0,v0, -0x1
	//   00186D70 nop
	//   00186D74 nop
	//   00186D78 nop
	//   00186D7C nop
	//   00186D80 bne    v0, zero, ->$0x00186D6C
	//   00186D84 nop
	//
	// Skipping them entirely seems to have no negative effects, but we skip cycles based on the incoming value
	// if the register being decremented, which appears to vary. So far I haven't seen any which increment instead
	// of decrementing, so we'll limit the test to that to be safe.
	//
	s32 timeout_reg = -1;
	bool is_timeout_loop = true;

	const u32 sb_start_host_page = startpc & ~static_cast<u32>(__pagemask);
	const bool sb_contains_thread_stack =
		sb_start_host_page == (0x00081000u & ~static_cast<u32>(__pagemask)) ||
		sb_start_host_page == (0x800010c0u & ~static_cast<u32>(__pagemask));
	bool sb_allow_extend =
		!EmuConfig.Gamefixes.GoemonTlbHack &&
		!HangTrace::IsActive() &&
		!(g_eeloadMain && HWADDR(startpc) == HWADDR(g_eeloadMain)) &&
		!(g_eeloadExec && HWADDR(startpc) == HWADDR(g_eeloadExec)) &&
		!sb_contains_thread_stack &&
		mmap_GetRamPageInfo(HWADDR(startpc)) != ProtMode_Manual;
	u32 sb_min_forward_target = 0xffffffffu;
	bool shares = false; // from here to the next branch, which ends the block
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	const bool likely_guards = s_oracleInline != 1 && s_oracleInline != 7;
#else
	const bool likely_guards = s_likelyGuards;
#endif
	const u32 oversized_end = (startpc == s_oversizedBlockPc) ? s_oversizedBlockEnd : 0xffffffffu;
	// The block goes on behind the branch at i, which gets an exit of its own.
	const auto take_guard = [&](u32 btarget, bool likely) {
		if (!sb_allow_extend || shares || s_sbGuardCount >= kMaxSuperblockSideExits || ((i + 8 - startpc) >> 2) >= kMaxSuperblockInsts ||
			btarget < i + 16 || i + 8 >= sb_min_forward_target || ((i + 4) & 0xffc) == 0 || ((i + 8) & 0xffc) == 0 ||
			PC_GETBLOCK(i + 4)->GetFnptr() != (uptr)JITCompile || PC_GETBLOCK(i + 8)->GetFnptr() != (uptr)JITCompile ||
			isBreakpointNeeded(i + 4) != 0 || isMemcheckNeeded(i + 4) != 0 || isBreakpointNeeded(i + 8) != 0 || isMemcheckNeeded(i + 8) != 0)
		{
			return false;
		}
		const u32 slot = *reinterpret_cast<const u32*>(PSM(i + 4)), op = slot >> 26;
		if (recIsDelaySlotBranch(slot) || recIsSuperblockBlocker(slot))
			return false;
		// COP2MicroFinishPass takes every instruction for one that runs.
		if (likely && (op == 18 || op == 54 || op == 62))
			return false;
		s_sbGuardPcs[s_sbGuardCount++] = i;
		sb_min_forward_target = std::min(sb_min_forward_target, btarget);
		is_timeout_loop = false;
		i += 8;
		return true;
	};

	// compile breakpoints as individual blocks
	const int n1 = isBreakpointNeeded(i);
	const int n2 = isMemcheckNeeded(i);
	const int n = std::max<int>(n1, n2);
	if (n != 0)
	{
		s_nEndBlock = i + (n << 2); // n * 4
		goto StartRecomp;
	}

	while (1)
	{
		BASEBLOCK* pblock = PC_GETBLOCK(i);

		// stop before breakpoints
		if (isBreakpointNeeded(i) != 0 || isMemcheckNeeded(i) != 0)
		{
			s_nEndBlock = i;
			break;
		}

		if (i != startpc) // Block size truncation checks.
		{
			if ((i & 0xffc) == 0x0) // breaks blocks at 4k page boundaries
			{
				willbranch3 = 1;
				s_nEndBlock = i;

#ifdef ECX_DEVBUILD
				eeRecPerfLog.Write("Pagesplit @ %08X : size=%d insts", startpc, (i - startpc) / 4);
#endif
				break;
			}

			if (i >= oversized_end || (!shares && pblock->GetFnptr() != (uptr)JITCompile && !(shares = recRunsIntoBranch(i))))
			{
				willbranch3 = 1;
				s_nEndBlock = i;
				break;
			}

			if (s_sbGuardCount > 0 && !shares && !(i == sb_min_forward_target && (shares = recRunsIntoBranch(i))) &&
				(i >= sb_min_forward_target || ((i - startpc) >> 2) >= kMaxSuperblockInsts))
			{
				willbranch3 = 1;
				s_nEndBlock = i;
				break;
			}
		}

		//HUH ? PSM ? whut ? THIS IS VIRTUAL ACCESS GOD DAMMIT
		cpuRegs.code = *(int*)PSM(i);

		if (recIsSuperblockBlocker(static_cast<u32>(cpuRegs.code)))
		{
			if (s_sbGuardCount > 0)
			{
				willbranch3 = 1;
				s_nEndBlock = i;
				break;
			}
			sb_allow_extend = false;
		}

		if (is_timeout_loop)
		{
			if ((cpuRegs.code >> 26) == 8 || (cpuRegs.code >> 26) == 9)
			{
				// addi/addiu
				if (timeout_reg >= 0 || _Rs_ != _Rt_ || _Imm_ >= 0)
					is_timeout_loop = false;
				else
					timeout_reg = _Rs_;
			}
			else if ((cpuRegs.code >> 26) == 5)
			{
				// bne
				if (timeout_reg != static_cast<s32>(_Rs_) || _Rt_ != 0 || memRead32(i + 4) != 0)
					is_timeout_loop = false;
			}
			else if (cpuRegs.code != 0)
			{
				is_timeout_loop = false;
			}
		}

		switch (cpuRegs.code >> 26)
		{
			case 0: // special
				if (_Funct_ == 8 || _Funct_ == 9) // JR, JALR
				{
					s_nEndBlock = i + 8;
					goto StartRecomp;
				}
				else if (_Funct_ == 12 || _Funct_ == 13) // SYSCALL, BREAK
				{
					s_nEndBlock = i + 4; // No delay slot.
					goto StartRecomp;
				}
				break;

			case 1: // regimm

				if (_Rt_ < 4 || (_Rt_ >= 16 && _Rt_ < 20))
				{
					// branches
					const u32 btarget = (_Imm_ << 2) + i + 4; // _Imm_ * 4
					if (_Rt_ < 2 && take_guard(btarget, false)) // BLTZ, BGEZ
						continue;

					s_branchTo = btarget;
					if (s_branchTo > startpc && s_branchTo < i)
						s_nEndBlock = s_branchTo;
					else
						s_nEndBlock = i + 8;

					goto StartRecomp;
				}
				break;

			case 3: // JAL
				if (sb_allow_extend && !shares && s_inlineCount < kMaxInlines && oversized_end == 0xffffffffu &&
					((i + 8 - startpc) >> 2) < kMaxSuperblockInsts && (s_sbGuardCount == 0 || i + 8 < sb_min_forward_target) &&
					recFindInline(i, startpc, s_inlines[s_inlineCount]))
				{
					s_inlineCount++;
					is_timeout_loop = false;
					i += 8;
					continue;
				}
				[[fallthrough]];
			case 2: // J
				s_branchTo = (_InstrucTarget_ << 2) | ((i + 4) & 0xf0000000);
				s_nEndBlock = i + 8;
				if (sb_allow_extend && !shares && oversized_end == 0xffffffffu)
					recFindTail(i, startpc, s_tail);
				goto StartRecomp;

			// branches
			case 4:
			case 5:
			case 6:
			case 7:
			case 20:
			case 21:
			case 22:
			case 23:
				{
					const u32 bop = static_cast<u32>(cpuRegs.code) >> 26;
					const u32 btarget = (_Imm_ << 2) + i + 4; // _Imm_ * 4
					const bool eligible_op = ((bop == 4 || bop == 5 || ((bop == 20 || bop == 21) && likely_guards)) && _Rs_ != _Rt_) ||
						bop == 6 || bop == 7;
					if (eligible_op && take_guard(btarget, bop >= 20))
						continue;

					s_branchTo = btarget;
					if (s_branchTo > startpc && s_branchTo < i)
						s_nEndBlock = s_branchTo;
					else
					{
						s_nEndBlock = i + 8;
						if (bop == 4 && _Rs_ == _Rt_ && sb_allow_extend && !shares && oversized_end == 0xffffffffu)
							recFindTail(i, startpc, s_tail);
					}

					goto StartRecomp;
				}

			case 16: // cp0
				if (_Rs_ == 16)
				{
					if (_Funct_ == 24) // eret
					{
						s_nEndBlock = i + 4;
						goto StartRecomp;
					}
				}
				// Fall through!
				// COP0's branch opcodes line up with COP1 and COP2's

			case 17: // cp1
			case 18: // cp2
				if (_Rs_ == 8)
				{
					// BC1F, BC1T, BC1FL, BC1TL
					// BC2F, BC2T, BC2FL, BC2TL
					if (_Opcode_ == 17 && _Rt_ < 4 && likely_guards && take_guard((_Imm_ << 2) + i + 4, _Rt_ >= 2))
						continue;

					s_branchTo = (_Imm_ << 2) + i + 4; // _Imm_ * 4
					if (s_branchTo > startpc && s_branchTo < i)
						s_nEndBlock = s_branchTo;
					else
						s_nEndBlock = i + 8;

					goto StartRecomp;
				}
				break;
		}

		i += 4;
	}

StartRecomp:
	// A loop that starts further on cuts the block there.
	while (s_inlineCount > 0 && s_inlines[s_inlineCount - 1].call_pc + 8 > s_nEndBlock)
	{
		const u32 call_pc = s_inlines[s_inlineCount - 1].call_pc;
		if (call_pc < s_nEndBlock) // at the delay slot
			s_nEndBlock = call_pc == startpc ? call_pc + 8 : call_pc;
		s_inlineCount--;
	}

	// The idea here is that as long as a loop doesn't write to a register it's already read
	// (excepting registers initialised with constants or memory loads) or use any instructions
	// which alter the machine state apart from registers, it will do the same thing on every
	// iteration.
	s_nBlockFF = false;
	if (s_branchTo == startpc && s_sbGuardCount == 0 && s_inlineCount == 0)
	{
		s_nBlockFF = true;

		u32 reads = 0, loads = 1;

		for (i = startpc; i < s_nEndBlock; i += 4)
		{
			if (i == s_nEndBlock - 8)
				continue;
			cpuRegs.code = *(u32*)PSM(i);
			// nop
			if (cpuRegs.code == 0)
				continue;
			// cache, sync
			else if (_Opcode_ == 057 || (_Opcode_ == 0 && _Funct_ == 017))
				continue;
			// imm arithmetic
			else if ((_Opcode_ & 070) == 010 || (_Opcode_ & 076) == 030)
			{
				if (loads & 1 << _Rs_)
				{
					loads |= 1 << _Rt_;
					continue;
				}
				else
					reads |= 1 << _Rs_;
				if (reads & 1 << _Rt_)
				{
					s_nBlockFF = false;
					break;
				}
			}
			// common register arithmetic instructions
			else if (_Opcode_ == 0 && (_Funct_ & 060) == 040 && (_Funct_ & 076) != 050)
			{
				if (loads & 1 << _Rs_ && loads & 1 << _Rt_)
				{
					loads |= 1 << _Rd_;
					continue;
				}
				else
					reads |= 1 << _Rs_ | 1 << _Rt_;
				if (reads & 1 << _Rd_)
				{
					s_nBlockFF = false;
					break;
				}
			}
			// loads
			else if ((_Opcode_ & 070) == 040 || (_Opcode_ & 076) == 032 || _Opcode_ == 067)
			{
				if (loads & 1 << _Rs_)
				{
					loads |= 1 << _Rt_;
					continue;
				}
				else
					reads |= 1 << _Rs_;
				if (reads & 1 << _Rt_)
				{
					s_nBlockFF = false;
					break;
				}
			}
			// mfc*, cfc*
			else if ((_Opcode_ & 074) == 020 && _Rs_ < 4)
			{
				loads |= 1 << _Rt_;
			}
			else
			{
				s_nBlockFF = false;
				break;
			}
		}
	}
	else
	{
		is_timeout_loop = false;
	}

	// rec info //
	bool has_cop2_instructions = false;
	std::vector<u32>& trace = s_blockPcs;
	{
		// The instructions in the order they run, with the functions behind their calls.
		trace.clear();
		int next_inline = 0;
		for (u32 at = startpc; at < s_nEndBlock; at += 4)
		{
			trace.push_back(at);
			if (next_inline < s_inlineCount && at == s_inlines[next_inline].call_pc + 4)
			{
				const EeInline& in = s_inlines[next_inline++];
				for (u32 n = 0; n < in.insts; ++n)
					trace.push_back(in.target + n * 4);
				trace.push_back(in.target + in.insts * 4 + 4);
			}
		}
		for (u32 n = 0; n < s_tail.insts; ++n)
			trace.push_back(s_tail.target + n * 4);
		s_blockInsts = static_cast<u32>(trace.size());
        const u32 block_offset = s_blockInsts;
		if (s_nInstCacheSize < block_offset + 1)
		{
			const u32 required_size = block_offset + 1;
			const u32 new_size = std::max(required_size, s_nInstCacheSize << 1); // s_nInstCacheSize * 2
			
			EEINST* new_cache = (EEINST*)malloc(sizeof(EEINST) * new_size);
			if (!new_cache)
				pxFailRel("Failed to allocate R5900 InstCache array");
			
			if (s_pInstCache && s_nInstCacheSize > 0)
			{
				memcpy(new_cache, s_pInstCache, sizeof(EEINST) * s_nInstCacheSize);
			}
			
			free(s_pInstCache);
			s_pInstCache = new_cache;
			s_nInstCacheSize = new_size;
		}

		EEINST* pcur = s_pInstCache + block_offset;
		_recClearInst(pcur);
		pcur->info = 0;

		for (u32 k = s_blockInsts; k > 0; --k)
		{
			i = trace[k - 1] + 4;
			if (s_sbGuardCount > 0)
			{
				for (int g = 0; g < s_sbGuardCount; ++g)
				{
					// The slot of a likely one is left out when the block goes on, so what it writes may still be read.
					if (i == s_sbGuardPcs[g] + 8 || (i == s_sbGuardPcs[g] + 4 && recIsLikelyBranch(*reinterpret_cast<const u32*>(PSM(i - 4)))))
					{
						for (u32 r = 0; r < std::size(pcur->regs); ++r)
							pcur->regs[r] |= EEINST_LIVE;
						pcur->regs[XMMGPR_HI] &= ~EEINST_HILO_DEAD;
						pcur->regs[XMMGPR_LO] &= ~EEINST_HILO_DEAD;
						for (u32 r = 0; r < std::size(pcur->fpuregs); ++r)
							pcur->fpuregs[r] |= EEINST_LIVE;
						for (u32 r = 0; r < std::size(pcur->vfregs); ++r)
							pcur->vfregs[r] |= EEINST_LIVE;
						for (u32 r = 0; r < std::size(pcur->viregs); ++r)
							pcur->viregs[r] |= EEINST_LIVE;
						break;
					}
				}
			}

			cpuRegs.code = *(int*)PSM(i - 4);
			pcur[-1] = pcur[0];
			recBackpropBSC(cpuRegs.code, pcur - 1, pcur);
			if (recIsBranch(cpuRegs.code))
				recBackpropHiLoBranch(pcur - 1, pcur);
			recBackpropHiLoTrap(cpuRegs.code, pcur - 1);
			pcur--;

			has_cop2_instructions |= (_Opcode_ == 022 || _Opcode_ == 066 || _Opcode_ == 076);
		}
	}

	// eventually we'll want to have a vector of passes or something.
	if (has_cop2_instructions)
	{
		const auto run_flag_pass = [](u32 start, u32 end, EEINST* insts) {
			if (EmuConfig.Speedhacks.vuFlagHack)
				COP2FlagHackPass().Run(start, end, insts);
			else if (recCop2IsNative())
				COP2LazyFlagPass().Run(start, end, insts);
		};
		for (u32 first = 0; first < s_blockInsts;)
		{
			u32 last = first;
			const auto ends_here = [&](u32 k) {
				return k + 1 == s_blockInsts || trace[k + 1] != trace[k] + 4 ||
					std::any_of(s_sbGuardPcs, s_sbGuardPcs + s_sbGuardCount, [&](u32 guard) { return trace[k] == guard + 4; });
			};
			while (!ends_here(last))
				++last;
			EEINST* const insts = s_pInstCache + 1 + first;
			COP2MicroFinishPass().Run(trace[first], trace[last] + 4, insts);
			run_flag_pass(trace[first], trace[last] + 4, insts);
			first = last + 1;
		}
	}

	// Detect and handle self-modified code
	const vtlb_ProtectionMode page_prot = memory_protect_recompiled_code(startpc, (s_nEndBlock - startpc) >> 2);
	for (int k = 0; k < s_inlineCount; ++k)
		memory_protect_recompiled_code(s_inlines[k].target, s_inlines[k].insts + 2);
	if (s_tail.insts)
		memory_protect_recompiled_code(s_tail.target, s_tail.insts);

	// Skip Recompilation if sceMpegIsEnd Pattern detected
	const bool doRecompilation = !skipMPEG_By_Pattern(startpc) && !recSkipTimeoutLoop(startpc, timeout_reg, is_timeout_loop);

	if (doRecompilation)
	{
		// Finally: Generate ARM64 recompiled code!
		g_pCurInstInfo = s_pInstCache;
		EeWaitLoop* wait_loop = nullptr;
		if (EmuConfig.Speedhacks.WaitLoop && !s_nBlockFF && !EmuConfig.Gamefixes.GoemonTlbHack && !HangTrace::IsActive() &&
			n == 0 && recIsWaitLoop(startpc) && (wait_loop = recNewWaitLoop(startpc)))
		{
			recSkipWaitLoop(wait_loop);
		}
		bool ir_compiled = false;
#ifdef EMUCOREX_EE_IR_COMPILED
		if (s_sbGuardCount == 0 && s_inlineCount == 0 && s_tail.insts == 0 && g_eePinCount == 0 && EeIrEnabled() && EeIrInRange(HWADDR(startpc)))
		{
			ir_compiled = TryCompileEeIrBlock(startpc);
			if (ir_compiled)
			{
				// The IR body already emitted every exit through the hooks.
				pc = s_nEndBlock;
				g_branch = 1;
				willbranch3 = 0;
			}
		}
#endif
		if (!ir_compiled)
		{
			if (s_branchTo == startpc && willbranch3 == 0 && s_inlineCount == 0 &&
				!(EmuConfig.Speedhacks.WaitLoop && s_nBlockFF) && !wait_loop &&
				page_prot != ProtMode_Manual &&
				!EmuConfig.Gamefixes.GoemonTlbHack &&
				!HangTrace::IsActive() &&
				!(g_eeloadMain && HWADDR(startpc) == HWADDR(g_eeloadMain)) &&
				!(g_eeloadExec && HWADDR(startpc) == HWADDR(g_eeloadExec)))
			{
				recTrySelectAndEmitSelfLoopPins(startpc, s_nEndBlock);
			}

			while (!g_branch && (s_inlineCurrent >= 0 || s_inTail || pc < s_nEndBlock))
			{
				const EeInline* const in = s_inlineCurrent >= 0 ? &s_inlines[s_inlineCurrent] : nullptr;
				u8* const step_start = oakGetCurrentCodePointer();
				if (s_hotLimit - step_start < static_cast<ptrdiff_t>(kEeCompileStepReserve)) [[unlikely]]
				{
					// Cutting the block here is not possible: the analysis passes assumed its full
					// length (VU0 status may be denormalized until a later instruction).
					if (in)
						pc = in->call_pc + 8;
					else if (s_inTail)
						pc = s_tail.jump_pc + 8;
					recAbandonBlockCompile(startpc, hot_start);
					return false;
				}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				if (oracle_step_start)
					s_oracleMaxStepBytes = std::max(s_oracleMaxStepBytes, static_cast<u64>(step_start - oracle_step_start));
				oracle_step_start = step_start;
#endif
				const bool returns = in && pc == in->target + in->insts * 4;
				if (returns) // only the delay slot is left of the JR
				{
					s_nBlockCycles += GetInstruction(*reinterpret_cast<const u32*>(PSM(pc))).cycles *
						(2 - ((cpuRegs.CP0.n.Config >> 18) & 0x1));
					pc += 4;
				}
				recompileNextInstruction(false, false); // For the love of recursion, batman!
				if (returns)
				{
					pc = in->call_pc + 8;
					s_inlineCurrent = -1;
				}
			}

			// An instruction in a function that was taken in may end the block (a read of a timer). The guest goes on inside
			// of the function; what this block covers ends behind the call.
			if (s_inlineCurrent >= 0)
			{
				pc = s_inlines[s_inlineCurrent].call_pc + 8;
				s_inlineCurrent = -1;
			}
			else if (s_inTail)
			{
				pc = s_tail.jump_pc + 8;
				s_inTail = false;
			}

			if (g_branch && s_sbGuardCount > 0)
				willbranch3 = 0;
		}
	}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_sbGuardCount > 0)
	{
		s_oracleSbBlocks++;
		s_oracleSbGuards += static_cast<u64>(s_sbGuardCount);
	}
#endif

	pxAssert((pc - startpc) >> 2 <= 0xffff);
	s_pCurBlockEx->size = (pc - startpc) >> 2;

	if (HWADDR(pc) <= Ps2MemSize::ExposedRam)
	{
		BASEBLOCKEX* oldBlock;
		int ii = recBlocks.LastIndex(HWADDR(pc) - 4);
		while ((oldBlock = recBlocks[ii--]))
		{
			if (oldBlock == s_pCurBlockEx)
				continue;
			if (oldBlock->startpc >= HWADDR(pc))
				continue;
			if (oldBlock->startpc + 4 < (HWADDR(startpc) & ~0xfffu)) // the rest of the page, and a branch with its slot here
				break;
			if ((oldBlock->startpc + (oldBlock->size << 2)) <= HWADDR(startpc)) // oldBlock->size * 4
				continue;

			if (memcmp(&recRAMCopy[oldBlock->startpc], PSM(oldBlock->startpc), oldBlock->size << 2)) // oldBlock->size * 4
			{
				recClear(startpc, (pc - startpc) >> 2); // (pc - startpc) / 4
				s_pCurBlockEx = recBlocks.Get(HWADDR(startpc));
				pxAssert(s_pCurBlockEx->startpc == HWADDR(startpc));
				break;
			}
		}

		memcpy(&recRAMCopy[HWADDR(startpc)], PSM(startpc), pc - startpc);
	}

	s_pCurBlock->SetFnptr((uptr)recPtr);

	const u32 physical_end = HWADDR(pc - 4) + 4;
	if (!(physical_end & 0x10000000))
		maxrecmem = std::max(physical_end, maxrecmem);
	for (int k = 0; k < s_inlineCount + (s_tail.insts != 0); ++k)
	{
		const u32 start = HWADDR(k < s_inlineCount ? s_inlines[k].target : s_tail.target);
		const u32 end = start + (k < s_inlineCount ? s_inlines[k].insts * 4 + 8 : s_tail.insts * 4);
		maxrecmem = std::max(end, maxrecmem);
		std::vector<EeInlineUse>& uses = s_inlineUses[start >> 12];
		if (std::none_of(uses.begin(), uses.end(), [&](const EeInlineUse& use) { return use.start == start && use.user == startpc; }))
			uses.push_back({start, end, startpc});
	}

	if (g_branch == 2)
	{
		// Branch type 2 - This is how I "think" this works (air):
		// Performs a branch/event test but does not actually "break" the block.
		// This allows exceptions to be raised, and is thus sufficient for
		// certain types of things like SYSCALL, EI, etc.  but it is not sufficient
		// for actual branching instructions.

		recFlushForBlockExit();
		iBranchTest();
	}
	else
	{
		if (g_branch)
			pxAssert(!willbranch3);

		if (willbranch3 || !g_branch)
		{

			recFlushForBlockExit();

			// Split Block concatenation mode.
			// This code is run when blocks are split either to keep block sizes manageable
			// or because we're crossing a 4k page protection boundary in ps2 mem.  The latter
			// case can result in very short blocks which should not issue branch tests for
			// performance reasons.

			const int numinsts = (pc - startpc) >> 2; // (pc - startpc) / 4
			if (numinsts > 6)
				SetBranchImm(pc);
			else
			{
//				recBlocks.Link(HWADDR(pc), xJcc32());
				u8* link_patch = recShortBlockLink_emit_oaknut(scaleblockcycles());
				recBlocks.Link(HWADDR(pc), reinterpret_cast<s32*>(link_patch), recUnlinkedStub_emit_oaknut(pc, DispatcherReg));
			}
		}
	}

	if (!s_follow.pc) // else its call is the last instruction, and this is cold code
		recEmitTailReturn();

	u8* const hot_end = oakEndBlock();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (oracle_step_start) // the last step includes the exits emitted after the loop
		s_oracleMaxStepBytes = std::max(s_oracleMaxStepBytes, static_cast<u64>(hot_end - oracle_step_start));
#endif
	s_pCurBlockEx->x86size = static_cast<u32>(hot_end - hot_start);
	s_pCurBlockEx->backedge_site = reinterpret_cast<uptr>(s_loopBackedgeSite);
	s_pCurBlockEx->backedge_stub = reinterpret_cast<uptr>(s_loopBackedgeStub);
	s_pCurBlockEx->cold_fnptr = 0;
	s_pCurBlockEx->cold_size = 0;
	recPtr = hot_end;
	if (hot_end > s_eeRecHighWater)
		s_eeRecHighWater = hot_end;

	// SL-10: Emit cold exit stubs into the slab's current cold chunk so hot blocks
	// stay tightly packed in L1i and branch displacements stay < 1 MiB.
	if (s_sbExitStubCount > 0 || s_coldCodeCount > 0)
	{
		pxAssert(s_coldPtr < s_coldLimit);
		oakSetAsmPtr(s_coldPtr, s_coldLimit - s_coldPtr);
		u8* const cold_start = oakStartBlock();
		[[maybe_unused]] const bool side_exits = s_sbExitStubCount > 0;
		recEmitSuperblockSideExits();
		recEmitColdCodes(); // after the side exits: their delay slots may add some
		u8* const cold_end = oakEndBlock();
		HostSys::FlushInstructionCache(hot_start, static_cast<size_t>(hot_end - hot_start));
		s_pCurBlockEx->cold_fnptr = reinterpret_cast<uptr>(cold_start);
		s_pCurBlockEx->cold_size = static_cast<u32>(cold_end - cold_start);
		s_coldPtr = cold_end;
		s_coldBytes += s_pCurBlockEx->cold_size;
		if (cold_end > s_eeRecHighWater)
			s_eeRecHighWater = cold_end;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleSbColdBlocks += side_exits;
		s_oracleMaxColdBytes = std::max(s_oracleMaxColdBytes, static_cast<u64>(cold_end - cold_start));
#endif
	}

	if (hot_end > s_hotLimit || s_coldPtr > s_coldLimit) [[unlikely]]
	{
		// The reserves should make this impossible. If they ever do not, other blocks' code may be
		// overwritten, but nothing has run since: drop the whole cache and compile again.
		Console.Error("EE: block %08X overran its code slab (hot %u, cold %u bytes)", startpc,
			s_pCurBlockEx->x86size, s_pCurBlockEx->cold_size);
		eeRecNeedsReset = true;
		recResetSelfLoopState();
		recResetSuperblockState();
		s_pCurBlock = nullptr;
		s_pCurBlockEx = nullptr;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		s_oracleSlabOverruns++;
#endif
		return false;
	}
	if (startpc == s_oversizedBlockPc)
		s_oversizedBlockPc = 0;
	if (s_listBlocks)
		EeBlockList::Record(startpc, s_pCurBlockEx->size, PSM(startpc));

#if 0
	// Example: Dump both arm64/EE code
	if (startpc == 0x456630) {
		iDumpBlock(s_pCurBlockEx->startpc, s_pCurBlockEx->size*4, s_pCurBlockEx->fnptr, s_pCurBlockEx->x86size);
	}
#endif
	Perf::ee.RegisterPC((void*)s_pCurBlockEx->fnptr, s_pCurBlockEx->x86size, s_pCurBlockEx->startpc);
	compile_scope.Finish(s_pCurBlockEx->size, s_pCurBlockEx->x86size,
		reinterpret_cast<const void*>(s_pCurBlockEx->fnptr), hot_end);

	pxAssert((g_cpuHasConstReg & g_cpuFlushedConstReg) == g_cpuHasConstReg);

	s_followed = s_follow;
	recResetSelfLoopState();
	recResetSuperblockState();
	s_pCurBlock = nullptr;
	s_pCurBlockEx = nullptr;
	return true;
}

void EE_JitGetBlockProfiles(std::vector<JitBlockProfile>& outBlocks)
{
	for (u32 i = 0; i < recBlocks.GetBlockCount(); i++)
	{
		BASEBLOCKEX* b = recBlocks[i];
		if (!b) continue;
		JitBlockProfile p;
		p.startpc = b->startpc;
		p.size = b->size;
		p.host_size = b->x86size;
		p.execution_count = b->execution_count;
		p.type = 0; // EE
		outBlocks.push_back(p);
	}
}

R5900cpu recCpu = {
	recReserve,
	recShutdown,

	recResetEE,
	recStep,
	recExecute,

	recSafeExitExecution,
	recCancelInstruction,
	recClear};
