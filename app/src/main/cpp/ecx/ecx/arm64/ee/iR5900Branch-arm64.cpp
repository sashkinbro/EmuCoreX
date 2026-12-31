// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "R5900OpcodeTables.h"
#include "arm64/ee/iR5900-arm64.h"

namespace R5900::Dynarec::OpcodeImpl
{
/*********************************************************
* Register branch logic                                  *
* Format:  OP rs, rt, offset                             *
*********************************************************/
#ifndef BRANCH_RECOMPILE

namespace Interp = R5900::Interpreter::OpcodeImpl;

REC_SYS(BEQ);
REC_SYS(BEQL);
REC_SYS(BNE);
REC_SYS(BNEL);
REC_SYS(BLTZ);
REC_SYS(BGTZ);
REC_SYS(BLEZ);
REC_SYS(BGEZ);
REC_SYS(BGTZL);
REC_SYS(BLTZL);
REC_SYS_DEL(BLTZAL, 31);
REC_SYS_DEL(BLTZALL, 31);
REC_SYS(BLEZL);
REC_SYS(BGEZL);
REC_SYS_DEL(BGEZAL, 31);
REC_SYS_DEL(BGEZALL, 31);

#else

static void recStoreBranchLinkRA_emit_oaknut(u32 link)
{
	recBeginOaknutEmit();
	oakAsm->MOV(OAK_XSCRATCH, link);
	oakStore64(OAK_XSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[31].UD[0]))});
	recEndOaknutEmit();
}

static void recSetBranchZeroCompare_emit_oaknut(int regs)
{
	recBeginOaknutEmit();
	if (regs >= 0)
	{
		oakAsm->CMP(oakXRegister(regs), 0);
	}
	else
	{
		oakLoad64(OAK_XSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UD[0]))});
		oakAsm->CMP(OAK_XSCRATCH, 0);
	}
	recEndOaknutEmit();
}

struct RecBranchPatchpoint
{
	u8* branch;
	oak::Cond cond;
	int sign_register = -1;
};

static void recPatchSignBranch(const RecBranchPatchpoint& patch, const void* target)
{
	if (patch.sign_register < 0)
	{
		oakPatchCondBranch(patch.branch, target, patch.cond, false);
		return;
	}

	pxAssert(patch.cond == oak::Cond::GE || patch.cond == oak::Cond::LT);
	pxAssert(patch.sign_register < 32);
	const s64 displacement = static_cast<s64>(reinterpret_cast<intptr_t>(target) - reinterpret_cast<intptr_t>(patch.branch));
	pxAssert((displacement & 3) == 0);
	pxAssert(displacement >= -(1ll << 15) && displacement < (1ll << 15));
	const u32 imm14 = static_cast<u32>((displacement >> 2) & 0x3fff);
	// TBZ tests bit 63 == 0 (>= 0, Cond::GE); TBNZ tests bit 63 == 1 (< 0, Cond::LT).
	const u32 base = (patch.cond == oak::Cond::LT) ? 0xb7f80000u : 0xb6f80000u;
	const u32 encoded = base | (imm14 << 5) | static_cast<u32>(patch.sign_register);
	std::memcpy(patch.branch, &encoded, sizeof(encoded));
}

static u8* recBranchPatchpoint_emit_oaknut()
{
	u8* branch = nullptr;
	recBeginOaknutEmit();
	branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	recEndOaknutEmit();
	return branch;
}

struct RecEqBranchPatchpoint
{
	u8* branch;
	int zero_register;
};

static void recPatchEqBranch(const RecEqBranchPatchpoint& patch, const void* target, oak::Cond cond)
{
	if (patch.zero_register < 0)
	{
		oakPatchCondBranch(patch.branch, target, cond, false);
		return;
	}

	// The branch stays before either delay-slot copy, so it reads the original
	// full-width operand even when the delay slot overwrites that register.
	pxAssert(cond == oak::Cond::EQ || cond == oak::Cond::NE);
	pxAssert(patch.zero_register < 32);
	const s64 displacement = static_cast<s64>(reinterpret_cast<intptr_t>(target) - reinterpret_cast<intptr_t>(patch.branch));
	pxAssert((displacement & 3) == 0);
	pxAssert(displacement >= -(1ll << 20) && displacement < (1ll << 20));
	const u32 imm19 = static_cast<u32>((displacement >> 2) & 0x7ffff);
	const u32 encoded = 0xb4000000u | (cond == oak::Cond::NE ? 0x01000000u : 0) |
		(imm19 << 5) | static_cast<u32>(patch.zero_register);
	std::memcpy(patch.branch, &encoded, sizeof(encoded));
}

template <int Process, bool FlushBeforeCompare = true>
static RecEqBranchPatchpoint recSetBranchEQExact_emit_oaknut()
{
	if constexpr (FlushBeforeCompare)
		_eeFlushAllDirty();

	// A scalar EE GPR can be cached in either an ARM64 GPR or the low 64 bits of
	// a vector register. Flushing dirty state leaves both mappings valid, so use
	// the existing mapping instead of freeing a vector and loading it back.
	auto get_operand = [](int host_gpr, int host_xmm, int guest_gpr, const oak::XReg& scratch) {
		if (host_gpr >= 0)
			return oakXRegister(host_gpr);

		if (host_xmm >= 0)
			oakAsm->FMOV(scratch, oakDRegister(host_xmm));
		else
			oakLoad64(scratch, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[guest_gpr].UD[0]))});

		return scratch;
	};

	int zero_register = -1;
	recBeginOaknutEmit();
	auto compare_constant = [&](int host_gpr, int host_xmm, int guest_gpr, int constant_gpr) {
		const oak::XReg operand = get_operand(host_gpr, host_xmm, guest_gpr, OAK_XSCRATCH);
		const u64 constant = g_cpuConstRegs[constant_gpr].UD[0];
		if (constant == 0)
		{
			zero_register = static_cast<int>(operand.index());
		}
		else if (constant <= 4095)
		{
			oakAsm->CMP(operand, constant);
		}
		else
		{
			const int constant_xmm = _checkXMMreg(XMMTYPE_GPRREG, constant_gpr, MODE_READ);
			if (constant_xmm >= 0)
				oakAsm->FMOV(OAK_XSCRATCH2, oakDRegister(constant_xmm));
			else
				oakAsm->MOV(OAK_XSCRATCH2, constant);
			oakAsm->CMP(operand, OAK_XSCRATCH2);
		}
	};
	if constexpr ((Process & PROCESS_CONSTS) != 0)
	{
		const int regt = _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ);
		const int regtxmm = (regt < 0) ? _checkXMMreg(XMMTYPE_GPRREG, _Rt_, MODE_READ) : -1;
		compare_constant(regt, regtxmm, _Rt_, _Rs_);
	}
	else if constexpr ((Process & PROCESS_CONSTT) != 0)
	{
		const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
		const int regsxmm = (regs < 0) ? _checkXMMreg(XMMTYPE_GPRREG, _Rs_, MODE_READ) : -1;
		compare_constant(regs, regsxmm, _Rs_, _Rt_);
	}
	else
	{
		if (_Rs_ == _Rt_)
		{
			oakAsm->CMP(oak::util::XZR, oak::util::XZR);
		}
		else
		{
			const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
			const int regsxmm = (regs < 0) ? _checkXMMreg(XMMTYPE_GPRREG, _Rs_, MODE_READ) : -1;
			const int regt = _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ);
			const int regtxmm = (regt < 0) ? _checkXMMreg(XMMTYPE_GPRREG, _Rt_, MODE_READ) : -1;
			const oak::XReg lhs = get_operand(regs, regsxmm, _Rs_, OAK_XSCRATCH);
			const oak::XReg rhs = get_operand(regt, regtxmm, _Rt_, OAK_XSCRATCH2);
			oakAsm->CMP(lhs, rhs);
		}
	}
	recEndOaknutEmit();

	return {recBranchPatchpoint_emit_oaknut(), zero_register};
}

template <bool BranchOnLessThanZero, bool FlushBeforeCompare = true>
static RecBranchPatchpoint recSetBranchSignExact_emit_oaknut()
{
	const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
	const int regsxmm = _checkXMMreg(XMMTYPE_GPRREG, _Rs_, MODE_READ);
	if constexpr (FlushBeforeCompare)
		_eeFlushAllDirty();

	const oak::Cond cond = BranchOnLessThanZero ? oak::Cond::GE : oak::Cond::LT;
	if (regsxmm >= 0)
	{
		recBeginOaknutEmit();
		// EE scalar sign branches only inspect bit 63; TBZ/TBNZ handles it without CMP #0.
		oakAsm->FMOV(OAK_XSCRATCH, oakDRegister(regsxmm));
		recEndOaknutEmit();
		return {recBranchPatchpoint_emit_oaknut(), cond, static_cast<int>(OAK_XSCRATCH.index())};
	}

	if (regs >= 0)
		return {recBranchPatchpoint_emit_oaknut(), cond, regs};

	recBeginOaknutEmit();
	oakLoad64(OAK_XSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[_Rs_].UD[0]))});
	recEndOaknutEmit();

	return {recBranchPatchpoint_emit_oaknut(), cond, static_cast<int>(OAK_XSCRATCH.index())};
}

static bool recResolveTakenBeqDelayChain(u32 delay_pc, u32* branchTo)
{
	u32 cursor = delay_pc;
	bool resolved = false;

	for (int depth = 0; depth < 8; depth++)
	{
		const u32 code = *reinterpret_cast<u32*>(recGuestCode(cursor));
		const u32 opcode = code >> 26;
		const u32 rs = (code >> 21) & 0x1f;
		const u32 rt = (code >> 16) & 0x1f;
		if (opcode != 4 || rs != rt)
			break;

		*branchTo = cursor + 4 + (static_cast<s32>(static_cast<s16>(code & 0xffff)) * 4);
		cursor += 4;
		resolved = true;
	}

	return resolved && (*reinterpret_cast<u32*>(recGuestCode(cursor)) == 0);
}

static void recSuperblockZeroCompare_emit_oaknut(int rs)
{
	const int regs = _checkX86reg(X86TYPE_GPR, rs, MODE_READ);
	const int regsxmm = (regs < 0) ? _checkXMMreg(XMMTYPE_GPRREG, rs, MODE_READ) : -1;
	recBeginOaknutEmit();
	if (regs >= 0)
	{
		oakAsm->CMP(oakXRegister(regs), 0);
	}
	else if (regsxmm >= 0)
	{
		oakAsm->FMOV(OAK_XSCRATCH, oakDRegister(regsxmm));
		oakAsm->CMP(OAK_XSCRATCH, 0);
	}
	else
	{
		oakLoad64(OAK_XSCRATCH, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[rs].UD[0]))});
		oakAsm->CMP(OAK_XSCRATCH, 0);
	}
	recEndOaknutEmit();
}

static void recBEQ_const()
{
	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const u32 branchTo = ((s32)_Imm_ * 4) + pc;
		const bool taken = (g_cpuConstRegs[_Rs_].SD[0] == g_cpuConstRegs[_Rt_].SD[0]);
		recompileNextInstruction(true, false);
		if (taken)
			SetBranchImm(branchTo);
		else
			recRecordSuperblockConstFallthrough();
		return;
	}

	u32 branchTo;

	if (g_cpuConstRegs[_Rs_].SD[0] == g_cpuConstRegs[_Rt_].SD[0])
	{
		branchTo = ((s32)_Imm_ * 4) + pc;
		if (recResolveTakenBeqDelayChain(pc, &branchTo))
		{
			SetBranchImm(branchTo);
			return;
		}
	}
	else
	{
		branchTo = pc + 4;
	}

	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);
}

template <int Process>
static void recBEQ_process()
{
	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (_Rs_ == _Rt_)
	{
		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
	}
	else
	{
		if (recIsSuperblockGuardBranch(pc - 4))
		{
			const bool swap = TrySwapDelaySlot(_Rs_, _Rt_, 0, true);
			const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process, false>();
			recRecordSuperblockSideExit(SuperblockPatchKind::Eq, j32Ptr.branch, oak::Cond::EQ,
				j32Ptr.zero_register, branchTo, !swap);
			if (swap)
			{
				// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
				g_pCurInstInfo++;
			}
			else
			{
				recompileNextInstruction(true, false);
			}
			return;
		}

		const bool swap = TrySwapDelaySlot(_Rs_, _Rt_, 0, true);

		const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process>();

		if (!swap)
		{
			SaveBranchState();
			recompileNextInstruction(true, false);
		}

		SetBranchImm(branchTo);

		recPatchEqBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::NE);

		if (!swap)
		{
			// recopy the next inst
			pc -= 4;
			LoadBranchState();
			recompileNextInstruction(true, false);
		}

		SetBranchImm(pc);
	}
}

void recBEQ()
{
	if (_Rs_ == _Rt_ && recHasTailAt(pc - 4)) // a jump
	{
		const u32 jump_pc = pc - 4;
		recompileNextInstruction(true, false);
		recEnterTail(jump_pc, 0);
		return;
	}

	// prefer using the host register over an immediate, it'll be smaller code.
	if (GPR_IS_CONST2(_Rs_, _Rt_))
		recBEQ_const();
	else if (GPR_IS_CONST1(_Rs_) && _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ) < 0)
		recBEQ_process<PROCESS_CONSTS>();
	else if (GPR_IS_CONST1(_Rt_) && _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ) < 0)
		recBEQ_process<PROCESS_CONSTT>();
	else
		recBEQ_process<0>();
}

//// BNE
static void recBNE_const()
{
	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const u32 branchTo = ((s32)_Imm_ * 4) + pc;
		const bool taken = (g_cpuConstRegs[_Rs_].SD[0] != g_cpuConstRegs[_Rt_].SD[0]);
		recompileNextInstruction(true, false);
		if (taken)
			SetBranchImm(branchTo);
		else
			recRecordSuperblockConstFallthrough();
		return;
	}

	u32 branchTo;

	if (g_cpuConstRegs[_Rs_].SD[0] != g_cpuConstRegs[_Rt_].SD[0])
		branchTo = ((s32)_Imm_ * 4) + pc;
	else
		branchTo = pc + 4;

	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);
}

template <int Process>
static void recBNE_process()
{
	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (_Rs_ == _Rt_)
	{
		recompileNextInstruction(true, false);
		SetBranchImm(pc);
		return;
	}

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const bool swap = TrySwapDelaySlot(_Rs_, _Rt_, 0, true);
		const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process, false>();
		recRecordSuperblockSideExit(SuperblockPatchKind::Eq, j32Ptr.branch, oak::Cond::NE,
			j32Ptr.zero_register, branchTo, !swap);
		if (swap)
		{
			// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
			g_pCurInstInfo++;
		}
		else
		{
			recompileNextInstruction(true, false);
		}
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, _Rt_, 0, true);

	const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process>();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	recPatchEqBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::EQ);

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

void recBNE()
{
	if (GPR_IS_CONST2(_Rs_, _Rt_))
		recBNE_const();
	else if (GPR_IS_CONST1(_Rs_) && _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ) < 0)
		recBNE_process<PROCESS_CONSTS>();
	else if (GPR_IS_CONST1(_Rt_) && _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ) < 0)
		recBNE_process<PROCESS_CONSTT>();
	else
		recBNE_process<0>();
}

//// BEQL
static void recBEQL_const()
{
	if (recIsSuperblockGuardBranch(pc - 4) && (g_cpuConstRegs[_Rs_].SD[0] == g_cpuConstRegs[_Rt_].SD[0]) != true)
	{
		recRecordSuperblockConstFallthrough();
		recSkipLikelySlot();
		return;
	}

	if (g_cpuConstRegs[_Rs_].SD[0] == g_cpuConstRegs[_Rt_].SD[0])
	{
		u32 branchTo = ((s32)_Imm_ * 4) + pc;
		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
	}
	else
	{
		SetBranchImm(pc + 4);
	}
}

template <int Process>
static void recBEQL_process()
{
	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const RecEqBranchPatchpoint patch = recSetBranchEQExact_emit_oaknut<Process, false>();
		recRecordSuperblockSideExit(SuperblockPatchKind::Eq, patch.branch, oak::Cond::EQ, patch.zero_register, branchTo, true);
		recSkipLikelySlot();
		return;
	}

	const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process>();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	recPatchEqBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::NE);

	LoadBranchState();
	SetBranchImm(pc);
}

void recBEQL()
{
	if (GPR_IS_CONST2(_Rs_, _Rt_))
		recBEQL_const();
	else if (GPR_IS_CONST1(_Rs_) && _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ) < 0)
		recBEQL_process<PROCESS_CONSTS>();
	else if (GPR_IS_CONST1(_Rt_) && _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ) < 0)
		recBEQL_process<PROCESS_CONSTT>();
	else
		recBEQL_process<0>();
}

//// BNEL
static void recBNEL_const()
{
	if (recIsSuperblockGuardBranch(pc - 4) && (g_cpuConstRegs[_Rs_].SD[0] == g_cpuConstRegs[_Rt_].SD[0]) != false)
	{
		recRecordSuperblockConstFallthrough();
		recSkipLikelySlot();
		return;
	}

	if (g_cpuConstRegs[_Rs_].SD[0] != g_cpuConstRegs[_Rt_].SD[0])
	{
		u32 branchTo = ((s32)_Imm_ * 4) + pc;
		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
	}
	else
	{
		SetBranchImm(pc + 4);
	}
}

template <int Process>
static void recBNEL_process()
{
	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const RecEqBranchPatchpoint patch = recSetBranchEQExact_emit_oaknut<Process, false>();
		recRecordSuperblockSideExit(SuperblockPatchKind::Eq, patch.branch, oak::Cond::NE, patch.zero_register, branchTo, true);
		recSkipLikelySlot();
		return;
	}

	const RecEqBranchPatchpoint j32Ptr = recSetBranchEQExact_emit_oaknut<Process>();

	SaveBranchState();
	SetBranchImm(pc + 4);

	recPatchEqBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::NE);

	// recopy the next inst
	LoadBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);
}

void recBNEL()
{
	if (GPR_IS_CONST2(_Rs_, _Rt_))
		recBNEL_const();
	else if (GPR_IS_CONST1(_Rs_) && _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ) < 0)
		recBNEL_process<PROCESS_CONSTS>();
	else if (GPR_IS_CONST1(_Rt_) && _checkX86reg(X86TYPE_GPR, _Rt_, MODE_READ) < 0)
		recBNEL_process<PROCESS_CONSTT>();
	else
		recBNEL_process<0>();
}

/*********************************************************
* Register branch logic                                  *
* Format:  OP rs, offset                                 *
*********************************************************/

////////////////////////////////////////////////////
//void recBLTZAL()
//{
//	_eeFlushAllUnused();
//	iFlushCall(FLUSH_EVERYTHING);
//	branch = 2;
//}

////////////////////////////////////////////////////
void recBLTZAL()
{
	EE::Profiler.EmitOp(eeOpcode::BLTZAL);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	_eeOnWriteReg(31, 0);
	_eeFlushAllDirty();

	_deleteEEreg(31, 0);
	recStoreBranchLinkRA_emit_oaknut(pc + 4);

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] < 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<true>();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBGEZAL()
{
	EE::Profiler.EmitOp(eeOpcode::BGEZAL);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	_eeOnWriteReg(31, 0);
	_eeFlushAllDirty();

	_deleteEEreg(31, 0);
	recStoreBranchLinkRA_emit_oaknut(pc + 4);

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] >= 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<false>();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBLTZALL()
{
	EE::Profiler.EmitOp(eeOpcode::BLTZALL);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	_eeOnWriteReg(31, 0);
	_eeFlushAllDirty();

	_deleteEEreg(31, 0);
	recStoreBranchLinkRA_emit_oaknut(pc + 4);

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] < 0))
			SetBranchImm(pc + 4);
		else
		{
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<true, false>();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	LoadBranchState();
	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBGEZALL()
{
	EE::Profiler.EmitOp(eeOpcode::BGEZALL);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	_eeOnWriteReg(31, 0);
	_eeFlushAllDirty();

	_deleteEEreg(31, 0);
	recStoreBranchLinkRA_emit_oaknut(pc + 4);

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] >= 0))
			SetBranchImm(pc + 4);
		else
		{
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<false, false>();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	LoadBranchState();
	SetBranchImm(pc);
}


//// BLEZ
void recBLEZ()
{
	EE::Profiler.EmitOp(eeOpcode::BLEZ);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (recIsSuperblockGuardBranch(pc - 4))
		{
			const bool taken = (g_cpuConstRegs[_Rs_].SD[0] <= 0);
			recompileNextInstruction(true, false);
			if (taken)
				SetBranchImm(branchTo);
			else
				recRecordSuperblockConstFallthrough();
			return;
		}

		if (!(g_cpuConstRegs[_Rs_].SD[0] <= 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
		recSuperblockZeroCompare_emit_oaknut(_Rs_);
		u8* j32Ptr = recBranchPatchpoint_emit_oaknut();
		recRecordSuperblockSideExit(SuperblockPatchKind::Cond, j32Ptr, oak::Cond::LE,
			-1, branchTo, !swap);
		if (swap)
		{
			// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
			g_pCurInstInfo++;
		}
		else
		{
			recompileNextInstruction(true, false);
		}
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
	const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
	_eeFlushAllDirty();

	recSetBranchZeroCompare_emit_oaknut(regs);

	u8* j32Ptr = recBranchPatchpoint_emit_oaknut();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	oakPatchCondBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::GT, false);

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

//// BGTZ
void recBGTZ()
{
	EE::Profiler.EmitOp(eeOpcode::BGTZ);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (recIsSuperblockGuardBranch(pc - 4))
		{
			const bool taken = (g_cpuConstRegs[_Rs_].SD[0] > 0);
			recompileNextInstruction(true, false);
			if (taken)
				SetBranchImm(branchTo);
			else
				recRecordSuperblockConstFallthrough();
			return;
		}

		if (!(g_cpuConstRegs[_Rs_].SD[0] > 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
		recSuperblockZeroCompare_emit_oaknut(_Rs_);
		u8* j32Ptr = recBranchPatchpoint_emit_oaknut();
		recRecordSuperblockSideExit(SuperblockPatchKind::Cond, j32Ptr, oak::Cond::GT,
			-1, branchTo, !swap);
		if (swap)
		{
			// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
			g_pCurInstInfo++;
		}
		else
		{
			recompileNextInstruction(true, false);
		}
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
	const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
	_eeFlushAllDirty();

	recSetBranchZeroCompare_emit_oaknut(regs);

	u8* j32Ptr = recBranchPatchpoint_emit_oaknut();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	oakPatchCondBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::LE, false);

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBLTZ()
{
	EE::Profiler.EmitOp(eeOpcode::BLTZ);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (recIsSuperblockGuardBranch(pc - 4))
		{
			const bool taken = (g_cpuConstRegs[_Rs_].SD[0] < 0);
			recompileNextInstruction(true, false);
			if (taken)
				SetBranchImm(branchTo);
			else
				recRecordSuperblockConstFallthrough();
			return;
		}

		if (!(g_cpuConstRegs[_Rs_].SD[0] < 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
		recSuperblockZeroCompare_emit_oaknut(_Rs_);
		u8* const j32Ptr = recBranchPatchpoint_emit_oaknut();
		recRecordSuperblockSideExit(SuperblockPatchKind::Cond, j32Ptr, oak::Cond::LT,
			-1, branchTo, !swap);
		if (swap)
		{
			// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
			g_pCurInstInfo++;
		}
		else
		{
			recompileNextInstruction(true, false);
		}
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<true>();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBGEZ()
{
	EE::Profiler.EmitOp(eeOpcode::BGEZ);

	u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (recIsSuperblockGuardBranch(pc - 4))
		{
			const bool taken = (g_cpuConstRegs[_Rs_].SD[0] >= 0);
			recompileNextInstruction(true, false);
			if (taken)
				SetBranchImm(branchTo);
			else
				recRecordSuperblockConstFallthrough();
			return;
		}

		if (!(g_cpuConstRegs[_Rs_].SD[0] >= 0))
			branchTo = pc + 4;

		recompileNextInstruction(true, false);
		SetBranchImm(branchTo);
		return;
	}

	if (recIsSuperblockGuardBranch(pc - 4))
	{
		const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);
		recSuperblockZeroCompare_emit_oaknut(_Rs_);
		u8* const j32Ptr = recBranchPatchpoint_emit_oaknut();
		recRecordSuperblockSideExit(SuperblockPatchKind::Cond, j32Ptr, oak::Cond::GE,
			-1, branchTo, !swap);
		if (swap)
		{
			// TrySwapDelaySlot already advanced pc past the delay slot; only advance g_pCurInstInfo.
			g_pCurInstInfo++;
		}
		else
		{
			recompileNextInstruction(true, false);
		}
		return;
	}

	const bool swap = TrySwapDelaySlot(_Rs_, 0, 0, true);

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<false>();

	if (!swap)
	{
		SaveBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	if (!swap)
	{
		// recopy the next inst
		pc -= 4;
		LoadBranchState();
		recompileNextInstruction(true, false);
	}

	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBLTZL()
{
	EE::Profiler.EmitOp(eeOpcode::BLTZL);

	const u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] < 0))
			SetBranchImm(pc + 4);
		else
		{
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<true>();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	LoadBranchState();
	SetBranchImm(pc);
}


////////////////////////////////////////////////////
void recBGEZL()
{
	EE::Profiler.EmitOp(eeOpcode::BGEZL);

	const u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] >= 0))
			SetBranchImm(pc + 4);
		else
		{
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const RecBranchPatchpoint j32Ptr = recSetBranchSignExact_emit_oaknut<false>();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	recPatchSignBranch(j32Ptr, oakGetCurrentCodePointer());

	LoadBranchState();
	SetBranchImm(pc);
}



/*********************************************************
* Register branch logic  Likely                          *
* Format:  OP rs, offset                                 *
*********************************************************/

////////////////////////////////////////////////////
void recBLEZL()
{
	EE::Profiler.EmitOp(eeOpcode::BLEZL);

	const u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] <= 0))
			SetBranchImm(pc + 4);
		else
		{
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
	_eeFlushAllDirty();

	recSetBranchZeroCompare_emit_oaknut(regs);

	u8* j32Ptr = recBranchPatchpoint_emit_oaknut();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	oakPatchCondBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::GT, false);

	LoadBranchState();
	SetBranchImm(pc);
}

////////////////////////////////////////////////////
void recBGTZL()
{
	EE::Profiler.EmitOp(eeOpcode::BGTZL);

	const u32 branchTo = ((s32)_Imm_ * 4) + pc;

	if (GPR_IS_CONST1(_Rs_))
	{
		if (!(g_cpuConstRegs[_Rs_].SD[0] > 0))
			SetBranchImm(pc + 4);
		else
		{
			_clearNeededXMMregs();
			recompileNextInstruction(true, false);
			SetBranchImm(branchTo);
		}
		return;
	}

	const int regs = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
	_eeFlushAllDirty();

	recSetBranchZeroCompare_emit_oaknut(regs);

	u8* j32Ptr = recBranchPatchpoint_emit_oaknut();

	SaveBranchState();
	recompileNextInstruction(true, false);
	SetBranchImm(branchTo);

	oakPatchCondBranch(j32Ptr, oakGetCurrentCodePointer(), oak::Cond::LE, false);

	LoadBranchState();
	SetBranchImm(pc);
}

#endif

} // namespace R5900::Dynarec::OpcodeImpl
