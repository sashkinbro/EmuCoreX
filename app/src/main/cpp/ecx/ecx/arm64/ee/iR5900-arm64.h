// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

bool recCop2IsNative(); // COP2 arithmetic is compiled by microVU_MacroNative-arm64.inl with the current settings

#include "Config.h"
#include "R5900.h"
#include "R5900_Profiler-arm64.h"
#include "VU.h"
#include "arm64/ee/iCore-arm64.h"

#include "common/emitter/x86emitter.h"

// Register containing a pointer to our fastmem (4GB) area

// Compiles blocks the game is known to need, until the given tick. For the time between frames.
void recCompileListedUntil(u64 deadline);

extern u32 maxrecmem;
extern u32 pc;             // recompiler pc
extern int g_branch;       // set for branch
extern u32 target;         // branch target
extern u32 s_nBlockCycles; // cycles of current block recompiling
extern bool s_nBlockInterlocked; // Current block has VU0 interlocking

// Called behind the delay slot of a JAL: the block goes on with the function called, see EeInline.
bool recEnterInline(u32 call_pc);
// Called behind the delay slot of a J or a JAL (with where the function returns to, otherwise 0): the block goes on where it
// jumps to, up to the next branch, see EeTail.
bool recEnterTail(u32 jump_pc, u32 ret_pc);
bool recHasTailAt(u32 jump_pc);

// Several loads and stores by the same guest register share a host register with the address it stands for in this process:
// each of them is a single instruction then. Returns that register for the current instruction, or -1 if it has to compute
// its address itself. Call it before a register is picked for the value.
int recHostPointer();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
bool EmuCoreXOraclePointerRule(int rule); // is that one broken? see EmuCoreXOracleSetPointerRule
#endif
u32 recPointerUses(u32 base, bool quad); // from the current instruction on, until the guest register changes
bool recFitsPointer(u32 code, bool& quad); // is it a load or store whose displacement fits into the instruction?

namespace oaknut
{
	enum class Cond;
}

//////////////////////////////////////////////////////////////////////////////////////////
//

#define REC_FUNC(f) \
	void rec##f() \
	{ \
		recCall(Interp::f); \
	}

#define REC_FUNC_DEL(f, delreg) \
	void rec##f() \
	{ \
		if ((delreg) > 0) \
			_deleteEEreg(delreg, 1); \
		recCall(Interp::f); \
	}

#define REC_SYS(f) \
	void rec##f() \
	{ \
		recBranchCall(Interp::f); \
	}

#define REC_SYS_DEL(f, delreg) \
	void rec##f() \
	{ \
		if ((delreg) > 0) \
			_deleteEEreg(delreg, 1); \
		recBranchCall(Interp::f); \
	}

extern bool g_recompilingDelaySlot;
extern bool g_cpuFlushedPC, g_cpuFlushedCode;
u32 recNextGuestPc(); // where the guest goes on after the instruction that is compiled; not pc at the end of a function that was taken in

// Used for generating backpatch thunks for fastmem.
u8* recBeginThunk();
u8* recEndThunk();

// used when processing branches
bool TrySwapDelaySlot(u32 rs, u32 rt, u32 rd, bool allow_loadstore);
void SaveBranchState();
void LoadBranchState();

void recompileNextInstruction(bool delayslot, bool swapped_delay_slot);
void SetBranchReg();
void SetBranchImm(u32 imm);
void SetBranchCallImm(u32 imm, u32 ret_pc);
void SetBranchCallReg(u32 ret_pc);
void SetBranchReturn(bool from_pin);
bool recReturnsFromPin();

enum class SuperblockPatchKind : u8
{
	Eq,
	Cond,
};

bool recIsSuperblockGuardBranch(u32 branch_pc);
void recSkipLikelySlot();
void recRecordSuperblockSideExit(SuperblockPatchKind kind, u8* branch_site, oaknut::Cond cond,
	int reg_operand, u32 branch_to, bool need_delay_slot);
void recRecordSuperblockConstFallthrough();

void iFlushCall(int flushtype);
void recEmitExceptionExit();
void recBranchCall(void (*func)());
void recCall(void (*func)());
u32 scaleblockcycles_clear();

// RECCYCLE delta-cycle helpers: keep cpuRegs.cycle in memory consistent with W24 delta.
void recFlushReccycle();
void recReloadReccycle();

namespace R5900
{
	namespace Dynarec
	{
		extern void recDoBranchImmOaknut(u32 branchTo, oaknut::Cond skipCond, bool isLikely = false, bool swappedDelaySlot = false);
	} // namespace Dynarec
} // namespace R5900

////////////////////////////////////////////////////////////////////
// Constant Propagation - From here to the end of the header!

#define GPR_IS_CONST1(reg) (EE_CONST_PROP && (reg) < 32 && (g_cpuHasConstReg & (1 << (reg))))
#define GPR_IS_CONST2(reg1, reg2) (EE_CONST_PROP && (g_cpuHasConstReg & (1 << (reg1))) && (g_cpuHasConstReg & (1 << (reg2))))
#define GPR_IS_DIRTY_CONST(reg) (EE_CONST_PROP && (reg) < 32 && (g_cpuHasConstReg & (1 << (reg))) && (!(g_cpuFlushedConstReg & (1 << (reg)))))
#define GPR_SET_CONST(reg) \
	{ \
		if ((reg) < 32) \
		{ \
			g_cpuHasConstReg |= (1 << (reg)); \
			g_cpuFlushedConstReg &= ~(1 << (reg)); \
		} \
	}

#define GPR_DEL_CONST(reg) \
	{ \
		if ((reg) < 32) \
			g_cpuHasConstReg &= ~(1 << (reg)); \
	}

alignas(16) extern GPR_reg64 g_cpuConstRegs[32];
extern u32 g_cpuHasConstReg, g_cpuFlushedConstReg;

enum : int
{
	EE_HOST_RAX = 0,
	EE_HOST_RCX = 1,
	EE_HOST_RDX = 2,
	EE_HOST_RBX = 3,
	EE_HOST_REX = 4,
};

// finds where the GPR is stored and moves lower 32 bits to EAX
void _eeMoveGPRtoR(int to, int fromgpr, bool allow_preload = true);

void _eeFlushAllDirty();
void _eeOnWriteReg(int reg, int signext);

// totally deletes from const, xmm, and mmx entries
// if flush is 1, also flushes to memory
// if 0, only flushes if not an xmm reg (used when overwriting lower 64bits of reg)
void _deleteEEreg(int reg, int flush);
void _deleteEEreg128(int reg);

void _flushEEreg(int reg, bool clear = false);

int _eeTryRenameReg(int to, int from, int fromx86, int other, int xmminfo);

//////////////////////////////////////
// Templates for code recompilation //
//////////////////////////////////////

typedef void (*R5900FNPTR)();
typedef void (*R5900FNPTR_INFO)(int info);

#define EERECOMPILE_CODE0(fn, xmminfo) \
	void rec##fn(void) \
	{ \
		EE::Profiler.EmitOp(eeOpcode::fn); \
		eeRecompileCode0(rec##fn##_const, rec##fn##_consts, rec##fn##_constt, rec##fn##_, (xmminfo)); \
	}
#define EERECOMPILE_CODERC0(fn, xmminfo) \
	void rec##fn(void) \
	{ \
		EE::Profiler.EmitOp(eeOpcode::fn); \
		eeRecompileCodeRC0(rec##fn##_const, rec##fn##_consts, rec##fn##_constt, rec##fn##_, (xmminfo)); \
	}

#define EERECOMPILE_CODEX(codename, fn, xmminfo) \
	void rec##fn(void) \
	{ \
		EE::Profiler.EmitOp(eeOpcode::fn); \
		codename(rec##fn##_const, rec##fn##_, (xmminfo)); \
	}

#define EERECOMPILE_CODEI(codename, fn, xmminfo) \
	void rec##fn(void) \
	{ \
		EE::Profiler.EmitOp(eeOpcode::fn); \
		codename(rec##fn##_const, rec##fn##_, (xmminfo)); \
	}

//
// MMX/XMM caching helpers
//

// rd = rs op rt
void eeRecompileCodeRC0(R5900FNPTR constcode, R5900FNPTR_INFO constscode, R5900FNPTR_INFO consttcode, R5900FNPTR_INFO noconstcode, int xmminfo);
// rt = rs op imm16
void eeRecompileCodeRC1(R5900FNPTR constcode, R5900FNPTR_INFO noconstcode, int xmminfo);
// rd = rt op sa
void eeRecompileCodeRC2(R5900FNPTR constcode, R5900FNPTR_INFO noconstcode, int xmminfo);

#define FPURECOMPILE_CONSTCODE(fn, xmminfo) \
	void rec##fn(void) \
	{ \
		if (CHECK_FPU_FULL) \
			eeFPURecompileCode(DOUBLE::rec##fn##_xmm, R5900::Interpreter::OpcodeImpl::COP1::fn, xmminfo); \
		else \
			eeFPURecompileCode(rec##fn##_xmm, R5900::Interpreter::OpcodeImpl::COP1::fn, xmminfo); \
	}

// rd = rs op rt (all regs need to be in xmm)
int eeRecompileCodeXMM(int xmminfo);
void eeFPURecompileCode(R5900FNPTR_INFO xmmcode, R5900FNPTR fpucode, int xmminfo);

// The sources of the FPU instruction being compiled which cannot be Inf or NaN (exponent 255).
enum : u8
{
	EE_FPU_FINITE_S = 1,
	EE_FPU_FINITE_T = 2,
	EE_FPU_FINITE_ACC = 4,
};
extern u8 g_eeFpuFiniteSources;

// Code that seldom runs, kept out of the block. The caller leaves one instruction free at `branch_site` for the
// conditional branch, and at the end of its own code calls recAddColdCode: `emit` runs once the block is complete and has to
// jump to `back` by itself. Ask recHasColdRoom before leaving the code out: a block has a limited number of these.
struct EeColdCode
{
	void (*emit)(const EeColdCode& code);
	u8* branch_site;
	const u8* back;
	oaknut::Cond cond;
	u8 args[4];
};
bool recHasColdRoom();
void recAddColdCode(const EeColdCode& code);

// Host pointer to the guest instruction at a PC. PSM() only drops the top three address bits, which
// turns the RAM mirror at 0x30000000 (a valid PC for recLUT) into hardware registers and returns null.
void* recGuestCode(u32 guest_pc);

#if defined(ARCH_ARM64) && defined(__ANDROID__)
struct FusedUnalignedPairInfo
{
	u8 rs;
	u8 rt;
	u8 bits; // 32 or 64
	s32 lo_imm;
	u32 const_addr;
	bool is_const_addr;
	bool is_load;
	bool hi_first;
};
bool recCanFuseUnalignedPair(u32 first_code, u32 second_code, FusedUnalignedPairInfo& out);
void recEmitFusedUnalignedPair(u32 first_pc, const FusedUnalignedPairInfo& info);
#endif
