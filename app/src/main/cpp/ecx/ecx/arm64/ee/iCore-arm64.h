// SPDX-FileCopyrightText: 2002-2025 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/emitter/x86emitter.h"
#include "VUmicro.h"

// Namespace Note : iCore32 contains all of the Register Allocation logic, in addition to a handful
// of utility functions for emitting frequent code.

////////////////////////////////////////////////////////////////////////////////
// Shared Register allocation flags (apply to ARM64 host GPR/vector registers).

#define MODE_READ        1
#define MODE_WRITE       2
#define MODE_CALLEESAVED  0x20 // can't flush reg to mem
#define MODE_COP2 0x40 // don't allow using reserved VU registers
#define MODE_LOW32 0x80 // with MODE_READ: the reader looks at the low 32 bits only

#define PROCESS_EE_XMM 0x01

#define PROCESS_EE_S   0x02 // S is valid, otherwise take from mem
#define PROCESS_EE_T   0x04 // T is valid, otherwise take from mem
#define PROCESS_EE_D   0x08 // D is valid, otherwise take from mem

#define PROCESS_EE_LO  0x10 // lo reg is valid
#define PROCESS_EE_HI  0x20 // hi reg is valid
#define PROCESS_EE_ACC 0x10 // acc reg is valid

// 5 bits per host register field (supports ARM64 X0-X31 / V0-V31, including callee-saved X20-X23).
// Bit 31 remains unused so signed `int info` stays non-negative.
#define EEREC_S    (((info) >>  6) & 0x1f)
#define EEREC_T    (((info) >> 11) & 0x1f)
#define EEREC_D    (((info) >> 16) & 0x1f)
#define EEREC_LO   (((info) >> 21) & 0x1f)
#define EEREC_HI   (((info) >> 26) & 0x1f)
#define EEREC_ACC  (((info) >> 21) & 0x1f)

#define PROCESS_EE_SET_S(reg)   ((((reg) & 0x1f) <<  6) | PROCESS_EE_S)
#define PROCESS_EE_SET_T(reg)   ((((reg) & 0x1f) << 11) | PROCESS_EE_T)
#define PROCESS_EE_SET_D(reg)   ((((reg) & 0x1f) << 16) | PROCESS_EE_D)
#define PROCESS_EE_SET_LO(reg)  ((((reg) & 0x1f) << 21) | PROCESS_EE_LO)
#define PROCESS_EE_SET_HI(reg)  ((((reg) & 0x1f) << 26) | PROCESS_EE_HI)
#define PROCESS_EE_SET_ACC(reg) ((((reg) & 0x1f) << 21) | PROCESS_EE_ACC)

// special info not related to above flags
#define PROCESS_CONSTS 1
#define PROCESS_CONSTT 2

// XMM caching helpers
enum xmminfo : u16 
{
	XMMINFO_READLO = 0x001,
	XMMINFO_READHI = 0x002,
	XMMINFO_WRITELO = 0x004,
	XMMINFO_WRITEHI = 0x008,
	XMMINFO_WRITED = 0x010,
	XMMINFO_READD = 0x020,
	XMMINFO_READS = 0x040,
	XMMINFO_READT = 0x080,
	XMMINFO_READACC = 0x200,
	XMMINFO_WRITEACC = 0x400,
	XMMINFO_WRITET = 0x800,

	XMMINFO_LOW32 = 0x100, // reads only the low 32 bits of its operands

	XMMINFO_64BITOP = 0x1000,
	XMMINFO_FORCEREGS = 0x2000,
	XMMINFO_FORCEREGT = 0x4000,
	XMMINFO_NORENAME = 0x8000 // disables renaming of Rs to Rt in Rt = Rs op imm
};

////////////////////////////////////////////////////////////////////////////////
//   ARM64 Host Register Allocation Tools

enum x86type : u8 
{
	X86TYPE_TEMP = 0,
	X86TYPE_GPR = 1,
	X86TYPE_FPRC = 2,
	X86TYPE_VIREG = 3,
	X86TYPE_PCWRITEBACK = 4,
	X86TYPE_PSX = 5,
	X86TYPE_PSX_PCWRITEBACK = 6,
	// The numbers in between are XMMTYPE_ ones, and EEINST keeps both kinds in the same fields.
	X86TYPE_POINTER = 9, // where a guest register points to in this process, see recHostPointer
	X86TYPE_POINTER16 = 10, // the same rounded down to 16 bytes
};

struct _x86regs
{
	u8 inuse;
	s8 reg;
	u8 mode;
	u8 needed;
	u8 type; // X86TYPE_
	u8 looppin;
	u16 counter;
	u32 low32; // the upper half does not hold the sign of the lower one yet (_finishLow32X86reg)
};

extern thread_local _x86regs x86regs[iREGCNT_GPR], s_saveX86regs[iREGCNT_GPR];

// EE registers that keep a host register of their own through all blocks, calls and returns. At a block boundary only the
// host register is right: the memory may hold an older value. Whatever calls C++ code that may look at guest registers between
// two blocks needs recStoreEePins before and recLoadEePins after it. Inside a block the allocator treats such a register like any other, except that
// it lives nowhere else and its host register takes nothing else. The last four are registers that C++ code changes: a flush
// for a call inside a block writes them to memory, and the end of the block loads them again.
struct EePin
{
	u8 guest;
	u8 host;
};
static constexpr EePin kEePins[] = {{29, 25}, {16, 28}, {4, 22}, {2, 23}, {31, 26}, // sp, s0, a0, v0, ra
	{3, 15}, {5, 14}, {17, 13}, {18, 12}}; // v1, a1, s1, s2
extern int g_eePinCount; // how many of them are in use; changes only when the whole code is dropped
extern thread_local bool g_noEePins; // this thread is building code that is not EE code

// The IOP builds its code with the same allocator, on its own thread or inside an event of the EE. It keeps nothing for the
// EE: its unaligned loads and stores alone need three of the registers which the pins would take away.
struct ScopedNoEePins
{
	const bool saved = g_noEePins;
	ScopedNoEePins() { g_noEePins = true; }
	~ScopedNoEePins() { g_noEePins = saved; }
	ScopedNoEePins(const ScopedNoEePins&) = delete;
	ScopedNoEePins& operator=(const ScopedNoEePins&) = delete;
};

static __fi int _eePinHost(int guest)
{
	if (g_noEePins)
		return -1;
	for (int p = 0; p < g_eePinCount; ++p)
	{
		if (kEePins[p].guest == guest)
			return kEePins[p].host;
	}
	return -1;
}

static __fi bool _isEePinHost(int host)
{
	if (g_noEePins)
		return false;
	for (int p = 0; p < g_eePinCount; ++p)
	{
		if (kEePins[p].host == host)
			return true;
	}
	return false;
}

bool _isAllocatableX86reg(int x86reg);
void _initX86regs();
int _getFreeX86reg(int mode, int type = X86TYPE_TEMP);
bool _hasFreeX86reg(); // without evicting another one
void _dropPointers(int reg); // the guest register changes
int _allocX86reg(int type, int reg, int mode);
int _allocCalleeSavedTempX86reg();

// The 32-bit instructions of the EE sign-extend their results, but the upper half is often never read. After an instruction
// that left a 32-bit result in a host register of a GPR this either extends it at once or notes that it is still to be done:
// whoever reads all of the register, or stores it, gets it extended first.
void _finishLow32X86reg(int x86reg);
int _checkX86reg(int type, int reg, int mode);
bool _hasX86reg(int type, int reg, int required_mode = 0);
void _addNeededX86reg(int type, int reg);
void _clearNeededX86regs();
void _freeX86reg(int x86reg);
void _freeX86regWithoutWriteback(int x86reg);
void _freeX86regs();
void _flushX86regs(bool skip_pins = false); // registers that stay in their host registers past the end of the block
bool _isLoopPinnedGPR(int gprreg);
void _flushConstRegs(bool delete_const);
void _flushConstReg(int reg);
void _validateRegs();
void _writebackX86Reg(int x86reg);

void mVUFreeCOP2GPR(int hostreg);
bool mVUIsReservedCOP2(int hostreg);

////////////////////////////////////////////////////////////////////////////////
//   XMM (128-bit) Register Allocation Tools

#define XMMTYPE_TEMP   0 // has to be 0
#define XMMTYPE_GPRREG X86TYPE_GPR
#define XMMTYPE_FPREG  6
#define XMMTYPE_FPACC  7
#define XMMTYPE_VFREG  8

// XMMTYPE_VFREG registers beyond VF0-VF31. The ones from COP2_CONST_MAX on are never written back, and only the native
// COP2 compiler uses those from COP2_VF_Q on; see _freeNativeCop2Regs.
enum : int
{
	COP2_VF_ACC = 32,
	COP2_VF_I = 33,
	COP2_VF_Q = 34,
	COP2_VF_TRACKED = 35, // what EEINST::vfregs covers
	COP2_CONST_MAX = 35, // the largest finite value in every lane
	COP2_CONST_MIN = 36, // its negative
	COP2_CONST_CLIP = 37, // bit weights of VCLIP
	COP2_VF_STICKY = 38, // sign and zero of the FMAC results whose flags are still to be committed, see COP2LazyFlagPass
	COP2_CONST_SIGN = 39, // the sign bit in every lane
	COP2_CLAMPED_VF = 40, // + VF number: a copy of that VF without Inf and NaN
	COP2_CONST_NAN = 75, // the NaN ARM makes of an invalid operation, in every lane
};

// lo and hi regs
#define XMMGPR_LO  33
#define XMMGPR_HI  32

// HI and LO are represented as pseudo GPRs 32 and 33 by the register allocator.
// Compute their contiguous cpuRegisters offset arithmetically instead of indexing
// past GPR.r[32], which is undefined behavior and can fold to the wrong register.
static constexpr s64 eeGpr128Offset(u32 reg)
{
	return static_cast<s64>(offsetof(cpuRegistersPack, cpuRegs.GPR.r[0])) +
		static_cast<s64>(reg) * static_cast<s64>(sizeof(GPR_reg));
}
#define XMMFPU_ACC 32

enum : int
{
	DELETE_REG_FREE = 0,
	DELETE_REG_FLUSH = 1,
	DELETE_REG_FLUSH_AND_FREE = 2,
	DELETE_REG_FREE_NO_WRITEBACK = 3
};

struct _xmmregs
{
	u8 inuse;
	s8 reg;
	u8 type;
	u8 mode;
	u8 needed;
	u8 finite; // XMMTYPE_VFREG, FPREG and FPACC: lanes that cannot be Inf or NaN, X in bit 0. Cleared whenever the value may change.
	u16 counter;
};

void _initXMMregs();
int _getFreeXMMreg(u32 maxreg = EE_XMM_COUNT, bool for_vf = false);
int _allocTempXMMreg(XMMSSEType type);
int _allocFPtoXMMreg(int fpreg, int mode);
int _allocGPRtoXMMreg(int gprreg, int mode);
int _allocFPACCtoXMMreg(int mode);
void _reallocateXMMreg(int xmmreg, int newtype, int newreg, int newmode, bool writeback = true);
int _checkXMMreg(int type, int reg, int mode);
bool _hasXMMreg(int type, int reg, int required_mode = 0);
void _addNeededFPtoXMMreg(int fpreg);
void _addNeededFPACCtoXMMreg();
void _addNeededGPRtoX86reg(int gprreg);
void _addNeededPSXtoX86reg(int gprreg);
void _addNeededGPRtoXMMreg(int gprreg);
void _clearNeededXMMregs();
void _deleteGPRtoX86reg(int reg, int flush);
void _deletePSXtoX86reg(int reg, int flush);
void _deleteGPRtoXMMreg(int reg, int flush);
void _deleteFPtoXMMreg(int reg, int flush);
void _freeXMMreg(int xmmreg);
void _freeXMMregWithoutWriteback(int xmmreg);
void _writebackXMMreg(int xmmreg);
int _allocVFtoXMMreg(int vfreg, int mode);
void mVUFreeCOP2XmmReg(int hostreg);
void _flushCOP2regs();
void _dropCachedVF(int vfreg); // forgets a VF without writing it back
void _invalidateClampedVF(int vfreg);
void _freeNativeCop2Regs();

// COP2_ORACLE_BREAK(n) is true while the oracles check that they notice rule n being broken. Constant false in the app.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern int g_cop2OracleBreak;
#define COP2_ORACLE_BREAK(rule) (g_cop2OracleBreak == (rule))
#else
#define COP2_ORACLE_BREAK(rule) false
#endif
void _flushXMMreg(int xmmreg);
void _flushXMMregs();

//////////////////////
// Instruction Info //
//////////////////////
// Liveness information for the noobs :)
// Let's take I instructions that read from RN register set and write to
// WN register set.
// 1/ EEINST_USED will be set in register N of instruction I1, if and only if RN or WN is used in the insruction I2 with I2 >= I1.
// In others words, it will be set on [I0, ILast] with ILast the last instruction that use the register.
// 2/ EEINST_LASTUSE will be set in register N the last instruction that use the register.
// Note: EEINST_USED will be cleared after EEINST_LASTUSE
// My guess: both variable allow to detect register that can be flushed for free
//
// 3/ EEINST_LIVE* is cleared when register is written. And set again when register is read.
// My guess: the purpose is to detect the usage hole in the flow

#define EEINST_LIVE     1 // if var is ever used (read or write)
#define EEINST_LASTUSE   8 // if var isn't written/read anymore
#define EEINST_XMM    0x20 // var will be used in ARM64 vector ops
#define EEINST_USED   0x40
// HI and LO only: this half is written again before anything reads it, whatever way the block goes on.
#define EEINST_HILO_DEAD_LOW  0x02
#define EEINST_HILO_DEAD_HIGH 0x04
#define EEINST_HILO_DEAD (EEINST_HILO_DEAD_LOW | EEINST_HILO_DEAD_HIGH)

#define EEINST_COP2_DENORMALIZE_STATUS_FLAG 0x100
#define EEINST_COP2_NORMALIZE_STATUS_FLAG 0x200
#define EEINST_COP2_STATUS_FLAG 0x400
#define EEINST_COP2_STICKY_PENDING 0x100 // without vuFlagHack: COP2_VF_STICKY holds results from before this instruction
#define EEINST_COP2_MAC_FLAG 0x800
#define EEINST_COP2_CLIP_FLAG 0x1000
#define EEINST_COP2_SYNC_VU0 0x2000
#define EEINST_COP2_FINISH_VU0 0x4000
#define EEINST_COP2_FLUSH_VU0_REGISTERS 0x8000

struct EEINST
{
	u16 info; // extra info, if 1 inst is COP1, 2 inst is COP2. Also uses EEINST_XMM
	u8 regs[34]; // includes HI/LO (HI=32, LO=33)
	u8 fpuregs[33]; // ACC=32
	u8 vfregs[COP2_VF_TRACKED]; // ACC=32, I=33, Q=34
	u8 viregs[16];

	// uses XMMTYPE_ flags; if type == XMMTYPE_TEMP, not used
	u8 writeType[3], writeReg[3]; // reg written in this inst, 0 if no reg
	u8 readType[4], readReg[4];
};

extern thread_local EEINST* g_pCurInstInfo; // info for the cur instruction
extern void _recClearInst(EEINST* pinst);

// returns the number of insts + 1 until written (0 if not written)
extern u32 _recIsRegReadOrWritten(EEINST* pinst, int size, u8 xmmtype, u8 reg);

extern void _recFillRegister(EEINST& pinst, int type, int reg, int write);

// If unset, values which are not live will not be written back to memory.
// Tends to break stuff at the moment.
#define EE_WRITE_DEAD_VALUES 1

/// Returns true if the register is used later in the block, and this isn't the last instruction to use it.
/// In other words, the register is worth keeping in a host register/caching it.
static __fi bool EEINST_USEDTEST(u32 reg)
{
	return (g_pCurInstInfo->regs[reg] & (EEINST_USED | EEINST_LASTUSE)) == EEINST_USED;
}

/// Returns true if the register is used later in the block as an XMM/128-bit value.
static __fi bool EEINST_XMM_USEDTEST(u32 reg)
{
	return (g_pCurInstInfo->regs[reg] & (EEINST_USED | EEINST_XMM | EEINST_LASTUSE)) == (EEINST_USED | EEINST_XMM);
}

/// Returns true if the specified VF register is used later in the block.
static __fi bool EEINST_VFUSEDTEST(u32 reg)
{
	return reg < COP2_VF_TRACKED && (g_pCurInstInfo->vfregs[reg] & (EEINST_USED | EEINST_LASTUSE)) == EEINST_USED;
}

/// Returns true if the specified VI register is used later in the block.
static __fi bool EEINST_VIUSEDTEST(u32 reg)
{
	return (g_pCurInstInfo->viregs[reg] & (EEINST_USED | EEINST_LASTUSE)) == EEINST_USED;
}

/// Returns true if the value should be computed/written back.
/// Basically, this means it's either used before it's overwritten, or not overwritten by the end of the block.
static __fi bool EEINST_LIVETEST(u32 reg)
{
	return EE_WRITE_DEAD_VALUES || ((g_pCurInstInfo->regs[reg] & EEINST_LIVE) != 0);
}

/// Returns true if one of the halves (EEINST_HILO_DEAD_*) of HI or LO may still be read. EEINST_LIVE cannot tell: a write of
/// the low half clears it for both.
static __fi bool EEINST_HILO_WANTED(u32 reg, u32 halves)
{
	return (~g_pCurInstInfo->regs[reg] & halves) != 0;
}

/// Returns true if the register can be renamed into another.
static __fi bool EEINST_RENAMETEST(u32 reg)
{
	return (reg == 0 || !EEINST_USEDTEST(reg) || !EEINST_LIVETEST(reg));
}

static __fi bool FPUINST_ISLIVE(u32 reg)   { return !!(g_pCurInstInfo->fpuregs[reg] & EEINST_LIVE); }
static __fi bool FPUINST_LASTUSE(u32 reg)  { return !!(g_pCurInstInfo->fpuregs[reg] & EEINST_LASTUSE); }

/// Returns true if the register is used later in the block, and this isn't the last instruction to use it.
/// In other words, the register is worth keeping in a host register/caching it.
static __fi bool FPUINST_USEDTEST(u32 reg)
{
	return (g_pCurInstInfo->fpuregs[reg] & (EEINST_USED | EEINST_LASTUSE)) == EEINST_USED;
}

/// Returns true if the value should be computed/written back.
static __fi bool FPUINST_LIVETEST(u32 reg)
{
	return EE_WRITE_DEAD_VALUES || FPUINST_ISLIVE(reg);
}

/// Returns true if the register can be renamed into another.
static __fi bool FPUINST_RENAMETEST(u32 reg)
{
	return (!FPUINST_USEDTEST(reg) || !FPUINST_LIVETEST(reg));
}

extern _xmmregs xmmregs[EE_XMM_COUNT], s_saveXMMregs[EE_XMM_COUNT];

extern thread_local u8* j8Ptr[32];   // depreciated item.  use local u8* vars instead.
extern thread_local u32* j32Ptr[32]; // depreciated item.  use local u32* vars instead.

extern thread_local u16 g_x86AllocCounter;
extern u16 g_xmmAllocCounter;

// allocates only if later insts use this register
int _allocIfUsedGPRtoX86(int gprreg, int mode);
int _allocIfUsedVItoX86(int vireg, int mode);
int _allocIfUsedGPRtoXmmReg(int gprreg, int mode);
int _allocIfUsedFPUtoXmmReg(int fpureg, int mode);

//////////////////////////////////////////////////////////////////////////
// iFlushCall / _psxFlushCall Parameters

#define FLUSH_NONE             0x000 // frees caller saved registers
#define FLUSH_CONSTANT_REGS    0x001
#define FLUSH_FLUSH_XMM        0x002
#define FLUSH_FREE_XMM         0x004 // both flushes and frees
#define FLUSH_ALL_X86          0x020 // flush ARM64 host GPRs
#define FLUSH_FREE_TEMP_X86    0x040 // flush and free temporary ARM64 host GPRs
#define FLUSH_FREE_NONTEMP_X86 0x080 // free all ARM64 host GPRs, except temporary
#define FLUSH_FREE_VU0         0x100 // free all vu0 related regs
#define FLUSH_PC               0x200 // program counter
//#define FLUSH_CAUSE            0x000 // disabled for now: cause register, only the branch delay bit
#define FLUSH_CODE             0x800 // opcode for interpreter

#define FLUSH_EVERYTHING   0x1ff
//#define FLUSH_EXCEPTION		0x1ff   // will probably do this totally differently actually
#define FLUSH_INTERPRETER  0xfff
#define FLUSH_FULLVTLB FLUSH_NODESTROY

// no freeing, used when callee won't destroy xmm regs
#define FLUSH_NODESTROY (FLUSH_CONSTANT_REGS | FLUSH_FLUSH_XMM | FLUSH_ALL_X86)

