// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "Common.h"
#include "R5900OpcodeTables.h"
#include "arm64/OaknutHelpers-arm64.h"
#include "arm64/ee/iR5900-arm64.h"
#include "arm64/ee/iR5900LoadStore-arm64.h"

#define REC_STORES
#define REC_LOADS

static int RETURN_READ_IN_RAX()
{
	return EE_HOST_RAX;
}

namespace R5900::Dynarec::OpcodeImpl
{

/*********************************************************
* Load and store for GPR                                 *
* Format:  OP rt, offset(base)                           *
*********************************************************/
#ifndef LOADSTORE_RECOMPILE

namespace Interp = R5900::Interpreter::OpcodeImpl;

REC_FUNC_DEL(LB, _Rt_);
REC_FUNC_DEL(LBU, _Rt_);
REC_FUNC_DEL(LH, _Rt_);
REC_FUNC_DEL(LHU, _Rt_);
REC_FUNC_DEL(LW, _Rt_);
REC_FUNC_DEL(LWU, _Rt_);
REC_FUNC_DEL(LWL, _Rt_);
REC_FUNC_DEL(LWR, _Rt_);
REC_FUNC_DEL(LD, _Rt_);
REC_FUNC_DEL(LDR, _Rt_);
REC_FUNC_DEL(LDL, _Rt_);
REC_FUNC_DEL(LQ, _Rt_);
REC_FUNC(SB);
REC_FUNC(SH);
REC_FUNC(SW);
REC_FUNC(SWL);
REC_FUNC(SWR);
REC_FUNC(SD);
REC_FUNC(SDL);
REC_FUNC(SDR);
REC_FUNC(SQ);
REC_FUNC(LWC1);
REC_FUNC(SWC1);
REC_FUNC(LQC2);
REC_FUNC(SQC2);

#else

using namespace Interpreter::OpcodeImpl;

static void recMoveGPRtoOakW(oak::WReg to, int fromgpr)
{
	if (fromgpr == 0)
	{
		oakAsm->MOV(to, 0);
		return;
	}

	if (GPR_IS_CONST1(fromgpr))
	{
		oakAsm->MOV(to, g_cpuConstRegs[fromgpr].UL[0]);
		return;
	}

	const int gprreg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ | MODE_LOW32);
	if (gprreg >= 0)
	{
		oakAsm->MOV(to, oakWRegister(gprreg));
		return;
	}

	const int xmmreg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ);
	if (xmmreg >= 0)
	{
		oakAsm->FMOV(to, oakSRegister(xmmreg));
		return;
	}

	oakLoad32(to, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[fromgpr].UL[0]))});
}

static void recMoveGPRtoOakX(oak::XReg to, int fromgpr)
{
	if (fromgpr == 0)
	{
		oakAsm->MOV(to, 0);
		return;
	}

	if (GPR_IS_CONST1(fromgpr))
	{
		oakAsm->MOV(to, g_cpuConstRegs[fromgpr].UD[0]);
		return;
	}

	const int gprreg = _checkX86reg(X86TYPE_GPR, fromgpr, MODE_READ);
	if (gprreg >= 0)
	{
		oakAsm->MOV(to, oakXRegister(gprreg));
		return;
	}

	const int xmmreg = _checkXMMreg(XMMTYPE_GPRREG, fromgpr, MODE_READ);
	if (xmmreg >= 0)
	{
		oakAsm->FMOV(to, oakDRegister(xmmreg));
		return;
	}

	oakLoad64(to, {oak::util::X27, static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[fromgpr].UD[0]))});
}

static void recLoadAddressToECX_emit_oaknut(bool align16)
{
	_freeX86reg(EE_HOST_RCX);

	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	if (_Rs_ != 0)
	{
		const int base = !GPR_IS_CONST1(_Rs_) && _Imm_ >= -4095 && _Imm_ <= 4095
			? _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32) : -1;
		if (base >= 0)
		{
			oakAddSignedImm(addr, oakWRegister(base), _Imm_, oak::util::W4);
		}
		else
		{
			recMoveGPRtoOakW(addr, _Rs_);
			oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		}
	}
	else
	{
		oakAsm->MOV(addr, static_cast<u32>(_Imm_));
	}

	if (align16)
		oakAsm->AND(addr, addr, oak::BitImm32(~0x0fu));

	recEndOaknutEmit();
}

static u32 recLoadStoreGuestPC()
{
	return g_recompilingDelaySlot ? pc : (pc - 4);
}

} // namespace R5900::Dynarec::OpcodeImpl

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// 1: a pointer stays when its guest register changes, 2: the displacement is lost when an access turns out not to be memory,
// 3: the pointer of 128-bit accesses is not rounded, 4: no pointers.
static int s_oraclePointerRule = 0;
static u64 s_oraclePointers = 0;
bool EmuCoreXOraclePointerRule(int rule) { return s_oraclePointerRule == rule; }
extern "C" u64 EmuCoreXOracleSetPointerRule(int rule)
{
	s_oraclePointerRule = rule;
	return s_oraclePointers;
}
#endif

int recHostPointer()
{
	using namespace R5900::Dynarec::OpcodeImpl;
	bool quad;
	if (_Rs_ == 0 || GPR_IS_CONST1(_Rs_) || !CHECK_FASTMEM || !recFitsPointer(static_cast<u32>(cpuRegs.code), quad) ||
		vtlb_IsFaultingPC(recLoadStoreGuestPC()))
	{
		return -1;
	}
	const int type = quad ? X86TYPE_POINTER16 : X86TYPE_POINTER;
	const int known = _checkX86reg(type, _Rs_, MODE_READ);
	if (known >= 0)
		return known;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_oraclePointerRule == 4)
		return -1;
#endif
	if (recPointerUses(_Rs_, quad) < 2 || !_hasFreeX86reg())
		return -1;

	const int host = _getFreeX86reg(0, type);
	x86regs[host] = {};
	x86regs[host].inuse = 1;
	x86regs[host].type = static_cast<u8>(type);
	x86regs[host].reg = static_cast<s8>(_Rs_);
	x86regs[host].mode = MODE_READ;
	x86regs[host].needed = 1;

	recBeginOaknutEmit();
	oak::WReg base = oakWRegister(host);
	if (const int cached = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32); cached >= 0)
		base = oakWRegister(cached);
	else
		recMoveGPRtoOakW(base, _Rs_);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_oraclePointers++;
	if (s_oraclePointerRule == 3)
		quad = false;
#endif
	if (quad)
	{
		oakAsm->AND(oakWRegister(host), base, oak::BitImm32(~0x0fu));
		base = oakWRegister(host);
	}
	oakAsm->ADD(oakXRegister(host), oak::util::X19, base, oak::util::UXTW);
	recEndOaknutEmit();
	return host;
}

namespace R5900::Dynarec::OpcodeImpl
{

// EE timer/counter count reads can require an immediate event test to deliver overflow IRQs.
static bool recLoadNeedsEEHwCounterEventTest()
{
	if (!GPR_IS_CONST1(_Rs_))
		return false;

	const u32 srcadr = g_cpuConstRegs[_Rs_].UL[0] + _Imm_;
	switch (srcadr)
	{
		case 0x10000000u: // RCNT0_COUNT
		case 0x10000800u: // RCNT1_COUNT
		case 0x10001000u: // RCNT2_COUNT
		case 0x10001800u: // RCNT3_COUNT
			return true;
		default:
			return false;
	}
}

static void recForceEEHwCounterEventTest()
{
	const u32 after = std::exchange(pc, recNextGuestPc());
	iFlushCall(FLUSH_INTERPRETER);
	pc = after;
	g_branch = 2;
}

//////////////////////////////////////////////////////////////////////////////////////////
//

static void recStoreAddressToECX_emit_oaknut(bool align16)
{
	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	if (_Rs_ != 0)
	{
		// Small displacements need no scratch register, so a cached base can
		// feed ADD/SUB directly even when it occupies W4.
		const int base = !GPR_IS_CONST1(_Rs_) && _Imm_ >= -4095 && _Imm_ <= 4095
			? _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32) : -1;
		if (base >= 0)
		{
			oakAddSignedImm(addr, oakWRegister(base), _Imm_, oak::util::W4);
		}
		else
		{
			recMoveGPRtoOakW(addr, _Rs_);
			oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		}
	}
	else
	{
		oakAsm->MOV(addr, static_cast<u32>(_Imm_));
	}

	if (align16)
		oakAsm->AND(addr, addr, oak::BitImm32(~0x0fu));

	recEndOaknutEmit();
}

static int recPrepareStoreAddressToECX_emit_oaknut(bool align16, int value_reg = -1)
{
	if (value_reg == EE_HOST_RCX)
	{
		_freeX86reg(EE_HOST_RDX);
		recBeginOaknutEmit();
		oakAsm->MOV(oakXRegister(EE_HOST_RDX), oakXRegister(EE_HOST_RCX));
		recEndOaknutEmit();
		value_reg = EE_HOST_RDX;
	}

	_freeX86reg(EE_HOST_RCX);
	recStoreAddressToECX_emit_oaknut(align16);
	return value_reg;
}

static bool recIsZeroStoreGPR(int gpr, u32 bits)
{
	if (gpr == 0)
		return true;
	if (!GPR_IS_CONST1(gpr))
		return false;

	switch (bits)
	{
		case 8: return (g_cpuConstRegs[gpr].UL[0] & 0xffu) == 0;
		case 16: return (g_cpuConstRegs[gpr].UL[0] & 0xffffu) == 0;
		case 32: return g_cpuConstRegs[gpr].UL[0] == 0;
		case 64: return g_cpuConstRegs[gpr].UD[0] == 0;
		default: return false;
	}
}

// Keeps a base which the block reads again in a host register, or every access would load it from cpuRegs.
// Must come before the instruction picks a register for its value, and before it emits any branch.
static void recCacheLoadStoreBase(bool rt_is_fpr)
{
	if (_Rs_ == 0 || GPR_IS_CONST1(_Rs_) || (!rt_is_fpr && _Rs_ == _Rt_))
		return;

	// The slow path flushes everything before its call.
	if (!CHECK_FASTMEM || vtlb_IsFaultingPC(recLoadStoreGuestPC()))
		return;

	// Without EEINST_LIVE the next use overwrites it.
	if (!EEINST_USEDTEST(_Rs_) || EEINST_XMM_USEDTEST(_Rs_) || !(g_pCurInstInfo->regs[_Rs_] & EEINST_LIVE))
		return;

	if (_hasX86reg(X86TYPE_GPR, _Rs_) || _hasXMMreg(XMMTYPE_GPRREG, _Rs_))
		return;

	_allocX86reg(X86TYPE_GPR, _Rs_, MODE_READ);
}

static int recReadNonQuadWithAddress(u32 bits, bool sign, bool xmm, const vtlb_ReadRegAllocCallback& alloc_cb)
{
	if (_Rt_ != 0 || xmm)
	{
		if (const int pointer = recHostPointer(); pointer >= 0)
			return vtlb_DynGenReadPointer(bits, sign, xmm, pointer, _Imm_, alloc_cb);
	}

	recCacheLoadStoreBase(xmm);

	if ((_Rt_ != 0 || xmm) && !GPR_IS_CONST1(_Rs_) && _Imm_ == 0 && _Rs_ != 0 &&
		CHECK_FASTMEM && !vtlb_IsFaultingPC(recLoadStoreGuestPC()))
	{
		const int base = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32);
		if (base >= 0)
		{
			_addNeededX86reg(X86TYPE_GPR, _Rs_);
			return vtlb_DynGenReadNonQuad(bits, sign, xmm, base, alloc_cb);
		}
	}

	recLoadAddressToECX_emit_oaknut(false);
	return vtlb_DynGenReadNonQuad(bits, sign, xmm, EE_HOST_RCX, alloc_cb);
}

static void recWriteNonQuadGpr_emit_oaknut(u32 bits)
{
	if (const int pointer = recHostPointer(); pointer >= 0)
	{
		const int value = recIsZeroStoreGPR(_Rt_, bits) ? 31 : _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | (bits <= 32 ? MODE_LOW32 : 0));
		vtlb_DynGenWritePointer(bits, false, pointer, _Imm_, value);
		return;
	}

	recCacheLoadStoreBase(false);

	const bool try_direct_base = !GPR_IS_CONST1(_Rs_) && _Imm_ == 0 && _Rs_ != 0 &&
		CHECK_FASTMEM && !vtlb_IsFaultingPC(recLoadStoreGuestPC());
	if (try_direct_base)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int regt = recIsZeroStoreGPR(_Rt_, bits) ? 31 : _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | (bits <= 32 ? MODE_LOW32 : 0));
	if (GPR_IS_CONST1(_Rs_))
	{
		vtlb_DynGenWrite_Const(bits, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, regt);
		return;
	}

	if (try_direct_base)
	{
		const int base = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32);
		if (base >= 0)
		{
			vtlb_DynGenWrite(bits, false, base, regt);
			return;
		}
	}

	const int value_reg = recPrepareStoreAddressToECX_emit_oaknut(false, regt);
	vtlb_DynGenWrite(bits, false, EE_HOST_RCX, value_reg);
}


//////////////////////////////////////////////////////////////////////////////////////////
//
static void recLB_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(8, true, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(8, true, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLB()
{
	recLB_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LB);
}

static void recLBU_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(8, false, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(8, false, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLBU()
{
	recLBU_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LBU);
}

static void recLH_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(16, true, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(16, true, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLH()
{
	recLH_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LH);
}

static void recLHU_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(16, false, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(16, false, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLHU()
{
	recLHU_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LHU);
}

static void recLW_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(32, true, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(32, true, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLW()
{
	recLW_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LW);
}

static void recLWU_emit_oaknut()
{
	const bool needs_event_test = recLoadNeedsEEHwCounterEventTest();
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(32, false, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(32, false, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
	if (needs_event_test)
		recForceEEHwCounterEventTest();
}

void recLWU()
{
	recLWU_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LWU);
}

static void recLD_emit_oaknut()
{
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocX86reg(X86TYPE_GPR, _Rt_, MODE_WRITE); } : nullptr;
	const int x86reg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadNonQuad_Const(64, false, false, g_cpuConstRegs[_Rs_].UL[0] + _Imm_, alloc_cb) :
		recReadNonQuadWithAddress(64, false, false, alloc_cb);
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeX86reg(x86reg);
}

void recLD()
{
	recLD_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LD);
}

static void recLQ_emit_oaknut()
{
	vtlb_ReadRegAllocCallback alloc_cb = _Rt_ ? []() { return _allocGPRtoXMMreg(_Rt_, MODE_WRITE); } : nullptr;
	if (_Rt_)
	{
		if (const int pointer = recHostPointer(); pointer >= 0)
		{
			vtlb_DynGenReadPointer(128, false, true, pointer, _Imm_, alloc_cb);
			return;
		}
	}

	recCacheLoadStoreBase(false);

	const int xmmreg = GPR_IS_CONST1(_Rs_) ?
		vtlb_DynGenReadQuad_Const(128, (g_cpuConstRegs[_Rs_].UL[0] + _Imm_) & ~0x0f, _Rt_ ? alloc_cb : nullptr) :
		(recLoadAddressToECX_emit_oaknut(true), vtlb_DynGenReadQuad(128, EE_HOST_RCX, _Rt_ ? alloc_cb : nullptr));
	pxAssert(!_Rt_ || !GPR_IS_CONST1(_Rt_));
	if (!_Rt_)
		_freeXMMreg(xmmreg);
}

void recLQ()
{
	recLQ_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LQ);
}

static void recSB_emit_oaknut()
{
	recWriteNonQuadGpr_emit_oaknut(8);
}

void recSB()
{
	recSB_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SB);
}

static void recSH_emit_oaknut()
{
	recWriteNonQuadGpr_emit_oaknut(16);
}

void recSH()
{
	recSH_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SH);
}

static void recSW_emit_oaknut()
{
	recWriteNonQuadGpr_emit_oaknut(32);
}

void recSW()
{
	recSW_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SW);
}

static void recSD_emit_oaknut()
{
	recWriteNonQuadGpr_emit_oaknut(64);
}

void recSD()
{
	recSD_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SD);
}

static void recSQ_emit_oaknut()
{
	if (const int pointer = recHostPointer(); pointer >= 0)
	{
		vtlb_DynGenWritePointer(128, true, pointer, _Imm_, _allocGPRtoXMMreg(_Rt_, MODE_READ));
		return;
	}

	recCacheLoadStoreBase(false);

	const int regt = _allocGPRtoXMMreg(_Rt_, MODE_READ);
	if (GPR_IS_CONST1(_Rs_))
		vtlb_DynGenWrite_Const(128, true, (g_cpuConstRegs[_Rs_].UL[0] + _Imm_) & ~0x0f, regt);
	else
	{
		recPrepareStoreAddressToECX_emit_oaknut(true);
		vtlb_DynGenWrite(128, true, EE_HOST_RCX, regt);
	}
}

void recSQ()
{
	recSQ_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SQ);
}

////////////////////////////////////////////////////

static void recLWL_emit_oaknut()
{
#ifdef REC_LOADS
	_freeX86reg(EE_HOST_RAX);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);
	if (_Rs_)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int temp = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);

	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	const oak::WReg temp_w = oakWRegister(temp);
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);

	oakAsm->MOV(temp_w, addr);
	oakAsm->AND(temp_w, temp_w, oak::BitImm32(3));
	oakAsm->LSL(temp_w, temp_w, 3);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));

	recEndOaknutEmit();

	vtlb_DynGenReadNonQuad(32, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

	if (!_Rt_)
	{
		_freeX86reg(temp);
		return;
	}

	// mask off bytes loaded
	const int treg = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | MODE_WRITE);
	recBeginOaknutEmit();

	oakAsm->MOV(oakWRegister(EE_HOST_RCX), temp_w);
	oakAsm->MOV(oakWRegister(EE_HOST_RDX), 0x00ffffffu);
	oakAsm->LSR(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RCX));
	oakAsm->AND(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(treg));

	// OR in bytes loaded
	oakAsm->NEG(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX));
	oakAsm->ADD(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX), 24);
	oakAsm->LSL(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RCX));
	oakAsm->ORR(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RDX));
	oakAsm->SXTW(oakXRegister(treg), oakWRegister(EE_HOST_RAX));

	recEndOaknutEmit();
	_freeX86reg(temp);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);

	recCall(LWL);
#endif
}

void recLWL()
{
	recLWL_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LWL);
}

////////////////////////////////////////////////////
static void recLWR_emit_oaknut()
{
#ifdef REC_LOADS
	_freeX86reg(EE_HOST_RAX);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);
	if (_Rs_)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int temp = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);

	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	const oak::WReg temp_w = oakWRegister(temp);
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);

	oakAsm->MOV(temp_w, addr);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));

	recEndOaknutEmit();

	vtlb_DynGenReadNonQuad(32, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

	if (!_Rt_)
	{
		_freeX86reg(temp);
		return;
	}

	const int treg = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | MODE_WRITE);

	recBeginOaknutEmit();

	oakAsm->AND(temp_w, temp_w, oak::BitImm32(3));

	oak::Label nomask;
	oakAsm->CBZ(temp_w, nomask);
	oakAsm->LSL(temp_w, temp_w, 3);
	// mask off bytes loaded
	oakAsm->MOV(oakWRegister(EE_HOST_RCX), 24);
	oakAsm->SUB(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX), temp_w);
	oakAsm->MOV(oakWRegister(EE_HOST_RDX), 0xffffff00u);
	oakAsm->LSL(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RCX));
	oakAsm->AND(oakWRegister(EE_HOST_RDX), oakWRegister(treg), oakWRegister(EE_HOST_RDX));

	// OR in bytes loaded
	oakAsm->MOV(oakWRegister(EE_HOST_RCX), temp_w);
	oakAsm->LSR(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RCX));
	oakAsm->ORR(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RDX));
	oakAsm->BFI(oakXRegister(treg), oakXRegister(EE_HOST_RAX), 0, 32);

	oak::Label end;
	oakAsm->B(end);
	oakAsm->l(nomask);
	// NOTE: This might look wrong, but it's correct - see interpreter.
	oakAsm->SXTW(oakXRegister(treg), oakWRegister(EE_HOST_RAX));
	oakAsm->l(end);

	recEndOaknutEmit();
	_freeX86reg(temp);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);

	recCall(LWR);
#endif
}

void recLWR()
{
	recLWR_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LWR);
}

////////////////////////////////////////////////////

static void recSWL_emit_oaknut()
{
#ifdef REC_STORES
	_addNeededX86reg(X86TYPE_GPR, _Rs_);

	if (!GPR_IS_CONST1(_Rt_))
		_allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ);
	else
		_addNeededX86reg(X86TYPE_GPR, _Rt_);

	const int temp = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	_freeX86reg(EE_HOST_RAX);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	// The full-width branch must also write back dirty cached registers.
	if (!CHECK_FASTMEM || vtlb_IsFaultingPC(recLoadStoreGuestPC()))
		iFlushCall(FLUSH_FULLVTLB);

	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	const oak::WReg temp_w = oakWRegister(temp);
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	oakAsm->MOV(temp_w, addr);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));
	oakAsm->AND(temp_w, temp_w, oak::BitImm32(3));
	oakAsm->CMP(temp_w, 3);
	u8* skip_branch = oakGetCurrentCodePointer();
	oakAsm->NOP();

	recEndOaknutEmit();

	recBeginOaknutEmit();
	oakAsm->LSL(temp_w, temp_w, 3);
	recEndOaknutEmit();

	vtlb_DynGenReadNonQuad(32, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

	recBeginOaknutEmit();

	oakAsm->MOV(oakWRegister(EE_HOST_RCX), temp_w);
	oakAsm->MOV(oakWRegister(EE_HOST_RDX), 0xffffff00u);
	oakAsm->LSL(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RCX));
	oakAsm->AND(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RAX));

	if (_Rt_)
	{
		oakAsm->NEG(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX));
		oakAsm->ADD(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX), 24);
		recMoveGPRtoOakW(oakWRegister(EE_HOST_RAX), _Rt_);
		oakAsm->LSR(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RCX));
		oakAsm->ORR(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RAX));
	}

	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));

	recEndOaknutEmit();

	u8* end_branch = nullptr;
	recBeginOaknutEmit();
	end_branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	u8* skip_target = oakGetCurrentCodePointer();
	recMoveGPRtoOakW(oakWRegister(EE_HOST_RDX), _Rt_);
	recEndOaknutEmit();
	u8* end_target = oakGetCurrentCodePointer();
	oakPatchCondBranch(skip_branch, skip_target, oak::Cond::EQ, false);
	oakEmitJmpPtr(end_branch, end_target, false);

	_freeX86reg(temp);
	vtlb_DynGenWrite(32, false, EE_HOST_RCX, EE_HOST_RDX);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(SWL);
#endif
}

void recSWL()
{
	recSWL_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SWL);
}

////////////////////////////////////////////////////
static void recSWR_emit_oaknut()
{
#ifdef REC_STORES
	_addNeededX86reg(X86TYPE_GPR, _Rs_);

	if (!GPR_IS_CONST1(_Rt_))
		_allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ);
	else
		_addNeededX86reg(X86TYPE_GPR, _Rt_);

	const int temp = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	// The full-width branch must also write back dirty cached registers.
	if (!CHECK_FASTMEM || vtlb_IsFaultingPC(recLoadStoreGuestPC()))
		iFlushCall(FLUSH_FULLVTLB);

	recBeginOaknutEmit();

	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	const oak::WReg temp_w = oakWRegister(temp);
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	oakAsm->MOV(temp_w, addr);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));
	oakAsm->ANDS(temp_w, temp_w, oak::BitImm32(3));
	u8* skip_branch = oakGetCurrentCodePointer();
	oakAsm->NOP();

	recEndOaknutEmit();

	recBeginOaknutEmit();
	oakAsm->LSL(temp_w, temp_w, 3);
	recEndOaknutEmit();

	vtlb_DynGenReadNonQuad(32, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

	recBeginOaknutEmit();

	oakAsm->MOV(oakWRegister(EE_HOST_RCX), 24);
	oakAsm->SUB(oakWRegister(EE_HOST_RCX), oakWRegister(EE_HOST_RCX), temp_w);
	oakAsm->MOV(oakWRegister(EE_HOST_RDX), 0x00ffffffu);
	oakAsm->LSR(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RCX));
	oakAsm->AND(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RAX));

	if (_Rt_)
	{
		oakAsm->MOV(oakWRegister(EE_HOST_RCX), temp_w);
		recMoveGPRtoOakW(oakWRegister(EE_HOST_RAX), _Rt_);
		oakAsm->LSL(oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RAX), oakWRegister(EE_HOST_RCX));
		oakAsm->ORR(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RAX));
	}

	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	oakAsm->AND(addr, addr, oak::BitImm32(~3u));

	recEndOaknutEmit();

	u8* end_branch = nullptr;
	recBeginOaknutEmit();
	end_branch = oakGetCurrentCodePointer();
	oakAsm->NOP();
	u8* skip_target = oakGetCurrentCodePointer();
	recMoveGPRtoOakW(oakWRegister(EE_HOST_RDX), _Rt_);
	recEndOaknutEmit();
	u8* end_target = oakGetCurrentCodePointer();
	oakPatchCondBranch(skip_branch, skip_target, oak::Cond::EQ, false);
	oakEmitJmpPtr(end_branch, end_target, false);

	_freeX86reg(temp);
	vtlb_DynGenWrite(32, false, EE_HOST_RCX, EE_HOST_RDX);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(SWR);
#endif
}

void recSWR()
{
	recSWR_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SWR);
}

////////////////////////////////////////////////////

namespace
{
    enum class SHIFTV
    {
        xSHL,
        xSHR,
        xSAR
    };
} // namespace

template <SHIFTV Direction>
static void oakShiftX(oak::XReg dst, oak::XReg src, int amount)
{
	if constexpr (Direction == SHIFTV::xSHR)
		oakAsm->LSR(dst, src, amount);
	else if constexpr (Direction == SHIFTV::xSAR)
		oakAsm->ASR(dst, src, amount);
	else
		oakAsm->LSL(dst, src, amount);
}

template <SHIFTV Direction>
static void oakShiftX(oak::XReg dst, oak::XReg src, oak::XReg amount)
{
	if constexpr (Direction == SHIFTV::xSHR)
		oakAsm->LSR(dst, src, amount);
	else if constexpr (Direction == SHIFTV::xSAR)
		oakAsm->ASR(dst, src, amount);
	else
		oakAsm->LSL(dst, src, amount);
}

template <SHIFTV MaskShift, SHIFTV Shift>
static void ldlrhelper_const_emit_oaknut(int maskamt, int amt, oak::XReg value, oak::XReg rt)
{
	oakAsm->MOV(OAK_XSCRATCH, UINT64_C(0xffffffffffffffff));
	oakShiftX<MaskShift>(OAK_XSCRATCH, OAK_XSCRATCH, maskamt);
	oakAsm->AND(rt, rt, OAK_XSCRATCH);
	oakShiftX<Shift>(value, value, amt);
	oakAsm->ORR(rt, rt, value);
}

template <SHIFTV MaskShift, SHIFTV Shift>
static void ldlrhelper_emit_oaknut(oak::XReg maskamt, oak::XReg amt, oak::XReg value, oak::XReg rt)
{
	oakAsm->MOV(OAK_XSCRATCH, UINT64_C(0xffffffffffffffff));
	oakShiftX<MaskShift>(OAK_XSCRATCH, OAK_XSCRATCH, maskamt);
	oakAsm->AND(rt, rt, OAK_XSCRATCH);
	oakShiftX<Shift>(value, value, amt);
	oakAsm->ORR(rt, rt, value);
}

static void recLDL_emit_oaknut()
{
	if (!_Rt_)
		return;

#ifdef REC_LOADS
	// Allocating Rt for a write clears its constant flag. Snapshot the base
	// first, including Rs==Rt, so the merge never uses an unset dynamic shift.
	const bool constant_base = GPR_IS_CONST1(_Rs_);
	const u32 constant_address = constant_base ? g_cpuConstRegs[_Rs_].UL[0] + _Imm_ : 0;
	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);
	if (_Rs_)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int temp1 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	_freeX86reg(EE_HOST_RAX);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	if (constant_base)
	{
		u32 srcadr = constant_address;
		srcadr &= ~0x07;
		vtlb_DynGenReadNonQuad_Const(64, false, false, srcadr, RETURN_READ_IN_RAX);
	}
	else
	{
		_freeX86reg(EE_HOST_RCX);
		recBeginOaknutEmit();

		const oak::WReg addr = oakWRegister(EE_HOST_RCX);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		oakAsm->MOV(oakWRegister(temp1), addr);
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));

		recEndOaknutEmit();

		vtlb_DynGenReadNonQuad(64, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);
	}

	const int treg = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | MODE_WRITE);
	recBeginOaknutEmit();

	if (constant_base)
	{
		u32 shift = constant_address;
		shift = ((shift & 0x7) + 1) * 8;
		if (shift != 64)
		{
			ldlrhelper_const_emit_oaknut<SHIFTV::xSHR, SHIFTV::xSHL>(shift, 64 - shift, oakXRegister(EE_HOST_RAX), oakXRegister(treg));
		}
		else
		{
			oakAsm->MOV(oakXRegister(treg), oakXRegister(EE_HOST_RAX));
		}
	}
	else
	{
		const oak::WReg temp1_w = oakWRegister(temp1);
		const oak::XReg temp1_x = oakXRegister(temp1);
		oakAsm->AND(temp1_w, temp1_w, oak::BitImm32(0x7));
		oakAsm->CMP(temp1_w, 7);
		oakAsm->CSEL(oakXRegister(treg), oakXRegister(EE_HOST_RAX), oakXRegister(treg), oak::Cond::EQ);
		oak::Label skip;
		oakAsm->B(oak::Cond::EQ, skip);
		// Calculate the shift from top bit to lowest.
		oakAsm->ADD(temp1_w, temp1_w, 1);
		oakAsm->MOV(oakWRegister(EE_HOST_RDX), 64);
		oakAsm->LSL(temp1_w, temp1_w, 3);
		oakAsm->SUB(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), temp1_w);
		ldlrhelper_emit_oaknut<SHIFTV::xSHR, SHIFTV::xSHL>(temp1_x, oakXRegister(EE_HOST_RDX), oakXRegister(EE_HOST_RAX), oakXRegister(treg));
		oakAsm->l(skip);
	}

	recEndOaknutEmit();
	_freeX86reg(temp1);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(LDL);
#endif

}

static void recLDR_emit_oaknut();

void recLDR()
{
	recLDR_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LDR);
}

void recLDL()
{
	recLDL_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LDL);
}

////////////////////////////////////////////////////
static void recLDR_emit_oaknut()
{
	if (!_Rt_)
		return;

#ifdef REC_LOADS
	const bool constant_base = GPR_IS_CONST1(_Rs_);
	const u32 constant_address = constant_base ? g_cpuConstRegs[_Rs_].UL[0] + _Imm_ : 0;
	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);
	if (_Rs_)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int temp1 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	_freeX86reg(EE_HOST_RAX);
	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	if (constant_base)
	{
		u32 srcadr = constant_address;
		srcadr &= ~0x07;
		vtlb_DynGenReadNonQuad_Const(64, false, false, srcadr, RETURN_READ_IN_RAX);
	}
	else
	{
		_freeX86reg(EE_HOST_RCX);
		recBeginOaknutEmit();

		const oak::WReg addr = oakWRegister(EE_HOST_RCX);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		oakAsm->MOV(oakWRegister(temp1), addr);
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));

		recEndOaknutEmit();

		vtlb_DynGenReadNonQuad(64, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);
	}

	const int treg = _allocX86reg(X86TYPE_GPR, _Rt_, MODE_READ | MODE_WRITE);
	recBeginOaknutEmit();

	if (constant_base)
	{
		u32 shift = constant_address;
		shift = (shift & 0x7) * 8;
		if (shift != 0)
		{
			ldlrhelper_const_emit_oaknut<SHIFTV::xSHL, SHIFTV::xSHR>(64 - shift, shift, oakXRegister(EE_HOST_RAX), oakXRegister(treg));
		}
		else
		{
			oakAsm->MOV(oakXRegister(treg), oakXRegister(EE_HOST_RAX));
		}
	}
	else
	{
		const oak::WReg temp1_w = oakWRegister(temp1);
		const oak::XReg temp1_x = oakXRegister(temp1);
		oakAsm->ANDS(temp1_w, temp1_w, oak::BitImm32(0x7));
		oakAsm->CSEL(oakXRegister(treg), oakXRegister(EE_HOST_RAX), oakXRegister(treg), oak::Cond::EQ);
		oak::Label skip;
		oakAsm->B(oak::Cond::EQ, skip);
		// Calculate the shift from top bit to lowest.
		oakAsm->MOV(oakWRegister(EE_HOST_RDX), 64);
		oakAsm->LSL(temp1_w, temp1_w, 3);
		oakAsm->SUB(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), temp1_w);
		ldlrhelper_emit_oaknut<SHIFTV::xSHL, SHIFTV::xSHR>(oakXRegister(EE_HOST_RDX), temp1_x, oakXRegister(EE_HOST_RAX), oakXRegister(treg));
		oakAsm->l(skip);
	}

	recEndOaknutEmit();
	_freeX86reg(temp1);
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(LDR);
#endif

}

////////////////////////////////////////////////////

template <SHIFTV MaskShift, SHIFTV Shift>
static void sdlrhelper_const_emit_oaknut(int maskamt, int amt, oak::XReg value, oak::XReg rt)
{
	oakAsm->MOV(OAK_XSCRATCH, UINT64_C(0xffffffffffffffff));
	oakShiftX<MaskShift>(OAK_XSCRATCH, OAK_XSCRATCH, maskamt);
	oakAsm->AND(OAK_XSCRATCH, OAK_XSCRATCH, value);
	oakShiftX<Shift>(rt, rt, amt);
	oakAsm->ORR(rt, rt, OAK_XSCRATCH);
}

template <SHIFTV MaskShift, SHIFTV Shift>
static void sdlrhelper_emit_oaknut(oak::XReg maskamt, oak::XReg amt, oak::XReg value, oak::XReg rt)
{
	oakAsm->MOV(OAK_XSCRATCH, UINT64_C(0xffffffffffffffff));
	oakShiftX<MaskShift>(OAK_XSCRATCH, OAK_XSCRATCH, maskamt);
	oakAsm->AND(OAK_XSCRATCH, OAK_XSCRATCH, value);
	oakShiftX<Shift>(rt, rt, amt);
	oakAsm->ORR(rt, rt, OAK_XSCRATCH);
}

#if defined(ARCH_ARM64) && defined(__ANDROID__)
template <bool Left>
static void recSDLR_fastmem_emit_oaknut()
{
	// These owned temporaries survive a first-fault helper under the local
	// AAPCS ABI. Unlike an untracked scratch, the shift is part of its site.
	const int shift_reg = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	const int source_reg = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
	const oak::WReg addr = oakWRegister(EE_HOST_RCX);
	const oak::WReg shift_w = oakWRegister(shift_reg);
	const oak::XReg shift_x = oakXRegister(shift_reg);
	const oak::XReg source = oakXRegister(source_reg);
	const oak::XReg old = oakXRegister(EE_HOST_RAX);
	recBeginOaknutEmit();
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	recMoveGPRtoOakX(source, _Rt_);
	if constexpr (Left)
	{
		oakAsm->MVN(shift_w, addr);
		oakAsm->UBFIZ(shift_w, shift_w, 3, 3);
	}
	else
		oakAsm->UBFIZ(shift_w, addr, 3, 3);
	oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));
	recEndOaknutEmit();

	vtlb_DynGenRead64ForUnalignedStore(EE_HOST_RCX, shift_reg);

	recBeginOaknutEmit();
	oakAsm->MOV(OAK_XSCRATCH, UINT64_C(0xffffffffffffffff));
	if constexpr (Left)
	{
		oakAsm->LSR(OAK_XSCRATCH, OAK_XSCRATCH, shift_x);
		oakAsm->LSR(source, source, shift_x);
	}
	else
	{
		oakAsm->LSL(OAK_XSCRATCH, OAK_XSCRATCH, shift_x);
		oakAsm->LSL(source, source, shift_x);
	}
	oakAsm->BIC(old, old, OAK_XSCRATCH);
	oakAsm->ORR(source, source, old);
	// The unallocated address register can be clobbered by the read thunk.
	recMoveGPRtoOakW(addr, _Rs_);
	oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
	oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));
	recEndOaknutEmit();
	vtlb_DynGenWrite(64, false, EE_HOST_RCX, source_reg);
	_freeX86reg(source_reg);
	_freeX86reg(shift_reg);
}
#endif

static void recSDL_emit_oaknut()
{
#ifdef REC_STORES
	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);

	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	if (GPR_IS_CONST1(_Rs_))
	{
		u32 adr = g_cpuConstRegs[_Rs_].UL[0] + _Imm_;
		u32 aligned = adr & ~0x07;
		u32 shift = ((adr & 0x7) + 1) * 8;
		recBeginOaknutEmit();
		if (shift == 64)
		{
			recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
		}
		else
		{
			recEndOaknutEmit();
			vtlb_DynGenReadNonQuad_Const(64, false, false, aligned, RETURN_READ_IN_RAX);
			recBeginOaknutEmit();
			recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
			sdlrhelper_const_emit_oaknut<SHIFTV::xSHL, SHIFTV::xSHR>(shift, 64 - shift, oakXRegister(EE_HOST_RAX), oakXRegister(EE_HOST_RDX));
		}
		recEndOaknutEmit();
		vtlb_DynGenWrite_Const(64, false, aligned, EE_HOST_RDX);
	}
	else
	{
		if (_Rs_)
			_addNeededX86reg(X86TYPE_GPR, _Rs_);

		_freeX86reg(EE_HOST_RCX);
		_freeX86reg(EE_HOST_RDX);

#if defined(ARCH_ARM64) && defined(__ANDROID__)
		if (CHECK_FASTMEM && !vtlb_IsFaultingPC(recLoadStoreGuestPC()))
		{
			recSDLR_fastmem_emit_oaknut<true>();
			return;
		}
#endif

		const int temp1 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
		const int temp2 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);

		// Full-width stores also need dirty register writeback; the alignment
		// branch must not skip the flush while its tracker state is discarded.
		if (!CHECK_FASTMEM || vtlb_IsFaultingPC(recLoadStoreGuestPC()))
			iFlushCall(FLUSH_FULLVTLB);

		recBeginOaknutEmit();

		const oak::WReg addr = oakWRegister(EE_HOST_RCX);
		const oak::WReg temp1_w = oakWRegister(temp1);
		const oak::XReg temp1_x = oakXRegister(temp1);
		const oak::XReg temp2_x = oakXRegister(temp2);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
		oakAsm->MOV(temp1_w, addr);
		oakAsm->MOV(temp2_x, oakXRegister(EE_HOST_RDX));
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));
		oakAsm->AND(temp1_w, temp1_w, oak::BitImm32(0x7));
		oakAsm->CMP(temp1_w, 7);
		u8* skip_branch = oakGetCurrentCodePointer();
		oakAsm->NOP();

		recEndOaknutEmit();

		recBeginOaknutEmit();
		oakAsm->ADD(temp1_w, temp1_w, 1);
		recEndOaknutEmit();

		vtlb_DynGenReadNonQuad(64, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

		recBeginOaknutEmit();

		oakAsm->MOV(oakWRegister(EE_HOST_RDX), 64);
		oakAsm->LSL(temp1_w, temp1_w, 3);
		oakAsm->SUB(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), temp1_w);
		sdlrhelper_emit_oaknut<SHIFTV::xSHL, SHIFTV::xSHR>(temp1_x, oakXRegister(EE_HOST_RDX), oakXRegister(EE_HOST_RAX), temp2_x);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));

		recEndOaknutEmit();

		u8* skip_target = oakGetCurrentCodePointer();
		oakPatchCondBranch(skip_branch, skip_target, oak::Cond::EQ, false);

		vtlb_DynGenWrite(64, false, EE_HOST_RCX, temp2);
		_freeX86reg(temp2);
		_freeX86reg(temp1);
	}
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(SDL);
#endif
}

void recSDL()
{
	recSDL_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SDL);
}

////////////////////////////////////////////////////
static void recSDR_emit_oaknut()
{
#ifdef REC_STORES
	// avoid flushing and immediately reading back
	if (_Rt_)
		_addNeededX86reg(X86TYPE_GPR, _Rt_);

	_freeX86reg(EE_HOST_RCX);
	_freeX86reg(EE_HOST_RDX);

	if (GPR_IS_CONST1(_Rs_))
	{
		u32 adr = g_cpuConstRegs[_Rs_].UL[0] + _Imm_;
		u32 aligned = adr & ~0x07;
		u32 shift = (adr & 0x7) * 8;
		recBeginOaknutEmit();
		if (shift == 0)
		{
			recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
		}
		else
		{
			recEndOaknutEmit();
			vtlb_DynGenReadNonQuad_Const(64, false, false, aligned, RETURN_READ_IN_RAX);
			recBeginOaknutEmit();
			recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
			sdlrhelper_const_emit_oaknut<SHIFTV::xSHR, SHIFTV::xSHL>(64 - shift, shift, oakXRegister(EE_HOST_RAX), oakXRegister(EE_HOST_RDX));
		}
		recEndOaknutEmit();

		vtlb_DynGenWrite_Const(64, false, aligned, EE_HOST_RDX);
	}
	else
	{
		if (_Rs_)
			_addNeededX86reg(X86TYPE_GPR, _Rs_);

		_freeX86reg(EE_HOST_RCX);
		_freeX86reg(EE_HOST_RDX);

#if defined(ARCH_ARM64) && defined(__ANDROID__)
		if (CHECK_FASTMEM && !vtlb_IsFaultingPC(recLoadStoreGuestPC()))
		{
			recSDLR_fastmem_emit_oaknut<false>();
			return;
		}
#endif

		const int temp1 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);
		const int temp2 = _allocX86reg(X86TYPE_TEMP, 0, MODE_CALLEESAVED);

		// Full-width stores also need dirty register writeback; the alignment
		// branch must not skip the flush while its tracker state is discarded.
		if (!CHECK_FASTMEM || vtlb_IsFaultingPC(recLoadStoreGuestPC()))
			iFlushCall(FLUSH_FULLVTLB);

		recBeginOaknutEmit();

		const oak::WReg addr = oakWRegister(EE_HOST_RCX);
		const oak::WReg temp1_w = oakWRegister(temp1);
		const oak::XReg temp1_x = oakXRegister(temp1);
		const oak::XReg temp2_x = oakXRegister(temp2);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		recMoveGPRtoOakX(oakXRegister(EE_HOST_RDX), _Rt_);
		oakAsm->MOV(temp1_w, addr);
		oakAsm->MOV(temp2_x, oakXRegister(EE_HOST_RDX));
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));
		oakAsm->ANDS(temp1_w, temp1_w, oak::BitImm32(0x7));
		u8* skip_branch = oakGetCurrentCodePointer();
		oakAsm->NOP();

		recEndOaknutEmit();

		vtlb_DynGenReadNonQuad(64, false, false, EE_HOST_RCX, RETURN_READ_IN_RAX);

		recBeginOaknutEmit();

		oakAsm->MOV(oakWRegister(EE_HOST_RDX), 64);
		oakAsm->LSL(temp1_w, temp1_w, 3);
		oakAsm->SUB(oakWRegister(EE_HOST_RDX), oakWRegister(EE_HOST_RDX), temp1_w);
		sdlrhelper_emit_oaknut<SHIFTV::xSHR, SHIFTV::xSHL>(oakXRegister(EE_HOST_RDX), temp1_x, oakXRegister(EE_HOST_RAX), temp2_x);
		recMoveGPRtoOakW(addr, _Rs_);
		oakAddSignedImm(addr, addr, _Imm_, oak::util::W4);
		oakAsm->AND(addr, addr, oak::BitImm32(~0x07u));
		oakAsm->MOV(oakXRegister(EE_HOST_RDX), temp2_x);

		recEndOaknutEmit();

		u8* skip_target = oakGetCurrentCodePointer();
		oakPatchCondBranch(skip_branch, skip_target, oak::Cond::EQ, false);

		vtlb_DynGenWrite(64, false, EE_HOST_RCX, temp2);
		_freeX86reg(temp2);
		_freeX86reg(temp1);
	}
#else
	iFlushCall(FLUSH_INTERPRETER);
	_deleteEEreg(_Rs_, 1);
	_deleteEEreg(_Rt_, 1);
	recCall(SDR);
#endif
}

void recSDR()
{
	recSDR_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SDR);
}

//////////////////////////////////////////////////////////////////////////////////////////
/*********************************************************
* Load and store for COP1                                *
* Format:  OP rt, offset(base)                           *
*********************************************************/

////////////////////////////////////////////////////

static void recLWC1_emit_oaknut()
{
#ifndef FPU_RECOMPILE
	recCall(::R5900::Interpreter::OpcodeImpl::LWC1);
#else
	const vtlb_ReadRegAllocCallback alloc_cb = []() { return _allocFPtoXMMreg(_Rt_, MODE_WRITE); };
	if (GPR_IS_CONST1(_Rs_))
	{
		const u32 addr = g_cpuConstRegs[_Rs_].UL[0] + _Imm_;
		vtlb_DynGenReadNonQuad_Const(32, false, true, addr, alloc_cb);
	}
	else
	{
		recReadNonQuadWithAddress(32, false, true, alloc_cb);
	}

#endif
}

void recLWC1()
{
	recLWC1_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::LWC1);
}

//////////////////////////////////////////////////////

static void recSWC1_emit_oaknut()
{
#ifndef FPU_RECOMPILE
	recCall(::R5900::Interpreter::OpcodeImpl::SWC1);
#else
	if (const int pointer = recHostPointer(); pointer >= 0)
	{
		vtlb_DynGenWritePointer(32, true, pointer, _Imm_, _allocFPtoXMMreg(_Rt_, MODE_READ));
		return;
	}

	recCacheLoadStoreBase(true);

	const bool try_direct_base = !GPR_IS_CONST1(_Rs_) && _Imm_ == 0 && _Rs_ != 0 &&
		CHECK_FASTMEM && !vtlb_IsFaultingPC(recLoadStoreGuestPC());
	if (try_direct_base)
		_addNeededX86reg(X86TYPE_GPR, _Rs_);

	const int regt = _allocFPtoXMMreg(_Rt_, MODE_READ);
	if (GPR_IS_CONST1(_Rs_))
	{
		const u32 addr = g_cpuConstRegs[_Rs_].UL[0] + _Imm_;
		vtlb_DynGenWrite_Const(32, true, addr, regt);
	}
	else if (try_direct_base)
	{
		const int base = _checkX86reg(X86TYPE_GPR, _Rs_, MODE_READ | MODE_LOW32);
		if (base >= 0)
			vtlb_DynGenWrite(32, true, base, regt);
		else
		{
			recPrepareStoreAddressToECX_emit_oaknut(false);
			vtlb_DynGenWrite(32, true, EE_HOST_RCX, regt);
		}
	}
	else
	{
		recPrepareStoreAddressToECX_emit_oaknut(false);

		vtlb_DynGenWrite(32, true, EE_HOST_RCX, regt);
	}

#endif
}

void recSWC1()
{
	recSWC1_emit_oaknut();
	EE::Profiler.EmitOp(eeOpcode::SWC1);
}

#endif

} // namespace R5900::Dynarec::OpcodeImpl

#if defined(ARCH_ARM64) && defined(__ANDROID__)
bool recCanFuseUnalignedPair(u32 first_code, u32 second_code, FusedUnalignedPairInfo& out)
{
	const u32 op1 = (first_code >> 26) & 0x3fu;
	const u32 op2 = (second_code >> 26) & 0x3fu;

	u8 bits = 0;
	bool is_load = false;
	bool hi_first = false;

	if (op1 == 0x22u && op2 == 0x26u)      { bits = 32; is_load = true;  hi_first = true;  } // LWL + LWR
	else if (op1 == 0x26u && op2 == 0x22u) { bits = 32; is_load = true;  hi_first = false; } // LWR + LWL
	else if (op1 == 0x1Au && op2 == 0x1Bu) { bits = 64; is_load = true;  hi_first = true;  } // LDL + LDR
	else if (op1 == 0x1Bu && op2 == 0x1Au) { bits = 64; is_load = true;  hi_first = false; } // LDR + LDL
	else if (op1 == 0x2Au && op2 == 0x2Eu) { bits = 32; is_load = false; hi_first = true;  } // SWL + SWR
	else if (op1 == 0x2Eu && op2 == 0x2Au) { bits = 32; is_load = false; hi_first = false; } // SWR + SWL
	else if (op1 == 0x2Cu && op2 == 0x2Du) { bits = 64; is_load = false; hi_first = true;  } // SDL + SDR
	else if (op1 == 0x2Du && op2 == 0x2Cu) { bits = 64; is_load = false; hi_first = false; } // SDR + SDL
	else
		return false;

#ifndef REC_LOADS
	if (is_load)
		return false;
#endif
#ifndef REC_STORES
	if (!is_load)
		return false;
#endif

	const u32 rs1 = (first_code >> 21) & 0x1fu;
	const u32 rs2 = (second_code >> 21) & 0x1fu;
	const u32 rt1 = (first_code >> 16) & 0x1fu;
	const u32 rt2 = (second_code >> 16) & 0x1fu;
	if (rs1 != rs2 || rt1 != rt2)
		return false;

	if (is_load && (rt1 == 0u || rt1 == rs1))
		return false;

	const s32 imm1 = static_cast<s16>(first_code & 0xffffu);
	const s32 imm2 = static_cast<s16>(second_code & 0xffffu);
	const s32 width_minus_1 = (bits == 64) ? 7 : 3;
	const s32 diff = hi_first ? (imm1 - imm2) : (imm2 - imm1);
	if (diff != width_minus_1)
		return false;

	const s32 lo_imm = hi_first ? imm2 : imm1;
	const bool is_const_addr = (rs1 == 0u) || GPR_IS_CONST1(rs1);
	u32 const_addr = 0;
	if (is_const_addr)
	{
		const_addr = (rs1 == 0u ? 0u : g_cpuConstRegs[rs1].UL[0]) + static_cast<u32>(lo_imm);
		const u32 hi_addr = const_addr + static_cast<u32>(width_minus_1);
		if (vtlb_private::vtlbdata.vmap[const_addr >> vtlb_private::VTLB_PAGE_BITS].isHandler(const_addr) ||
			vtlb_private::vtlbdata.vmap[hi_addr >> vtlb_private::VTLB_PAGE_BITS].isHandler(hi_addr))
			return false;
	}

	out.rs = static_cast<u8>(rs1);
	out.rt = static_cast<u8>(rt1);
	out.bits = bits;
	out.lo_imm = lo_imm;
	out.const_addr = const_addr;
	out.is_const_addr = is_const_addr;
	out.is_load = is_load;
	out.hi_first = hi_first;
	return true;
}

void recEmitFusedUnalignedPair(u32 first_pc, const FusedUnalignedPairInfo& info)
{
	if (info.is_load)
	{
		if (info.rs)
			_addNeededX86reg(X86TYPE_GPR, info.rs);
		_freeX86reg(EE_HOST_RCX);
		const int dst = _allocX86reg(X86TYPE_GPR, info.rt, MODE_WRITE);

		recBeginOaknutEmit();
		if (info.is_const_addr)
		{
			oakAsm->MOV(oak::util::W1, info.const_addr);
		}
		else
		{
			R5900::Dynarec::OpcodeImpl::recMoveGPRtoOakW(oak::util::W1, info.rs);
			if (info.lo_imm != 0)
				oakAddSignedImm(oak::util::W1, oak::util::W1, info.lo_imm, oak::util::W4);
		}
		recEndOaknutEmit();

		vtlb_DynGenUnalignedPairRead(info.bits, first_pc, dst, info.hi_first);
		EE::Profiler.EmitMem();
	}
	else
	{
		if (info.rs)
			_addNeededX86reg(X86TYPE_GPR, info.rs);
		if (info.rt)
			_addNeededX86reg(X86TYPE_GPR, info.rt);
		_freeX86reg(EE_HOST_RCX);
		_freeX86reg(EE_HOST_RDX);

		recBeginOaknutEmit();
		if (info.is_const_addr)
		{
			oakAsm->MOV(oak::util::W1, info.const_addr);
		}
		else
		{
			R5900::Dynarec::OpcodeImpl::recMoveGPRtoOakW(oak::util::W1, info.rs);
			if (info.lo_imm != 0)
				oakAddSignedImm(oak::util::W1, oak::util::W1, info.lo_imm, oak::util::W4);
		}
		if (info.bits == 32)
			R5900::Dynarec::OpcodeImpl::recMoveGPRtoOakW(oak::util::W2, info.rt);
		else
			R5900::Dynarec::OpcodeImpl::recMoveGPRtoOakX(oak::util::X2, info.rt);
		recEndOaknutEmit();

		vtlb_DynGenUnalignedPairWrite(info.bits, first_pc, info.hi_first);
		EE::Profiler.EmitMem();
	}
}
#endif
