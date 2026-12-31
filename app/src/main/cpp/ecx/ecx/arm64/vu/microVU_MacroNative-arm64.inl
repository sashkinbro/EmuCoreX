// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

//------------------------------------------------------------------
// COP2 macro instructions compiled directly on the EE register allocator
//------------------------------------------------------------------
// microVU's emitters are written for VU micro programs: x86 style two operand code, values rotated into lane 0, partial
// writes through memory, flags in microVU's own format. An EE block needs none of that, so FMAC, MAX/MINI, conversions,
// moves, CLIP and the divide unit are emitted here, with results identical to the microVU path bit for bit.
//
// Where the time goes instead:
//  - VF registers, ACC, I and Q live in the EE vector pool and results are merged lane by lane in registers.
//  - Each cached VF knows which lanes cannot be Inf or NaN (_xmmregs::finite). Such an operand needs no clamp: with
//    round-to-zero, finite operands give finite results, so most clamps disappear.
//  - A clamped copy of a VF that is used again stays cached beside it until the VF changes.
//  - Without vuFlagHack the flags are computed where something can read them. Until then the results only leave their sign
//    and zero bits in a register (COP2_VF_STICKY, COP2LazyFlagPass), so the sticky bits lose nothing.
//  - The status flag stays in its architectural format in memory; nothing is converted at block boundaries.
//
// The microVU path stays for the settings that need it: extra/full clamping, the overflow gamefix, denormals enabled.

namespace cop2n
{
enum class Fam : u8 { Add, Sub, Mul, Madd, Msub, Max, Mini };
enum class Form : u8 { X, Y, Z, W, I, Q, Vec };

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
static bool s_disabled = false;
static u64 s_emits = 0;
static bool ReferencePath() { return s_disabled; } // the oracles want the code this replaces
#else
static constexpr bool ReferencePath() { return false; }
#endif

static bool Enabled()
{
	if (ReferencePath())
		return false;
	const FPControlRegister fpu = EmuConfig.Cpu.FPUFPCR;
	return !CHECK_VU_EXTRA_OVERFLOW(0) && !CHECK_VU_SIGN_OVERFLOW(0) && !CHECK_VUOVERFLOWHACK &&
		fpu.GetDenormalsAreZero() && fpu.GetFlushToZero() && EmuConfig.Cpu.VU0FPCR.GetDenormalsAreZero();
}

// Lane masks: the instruction has X in bit 3, everything below has X in bit 0 like the NEON lanes.
static constexpr u8 kLanes[16] = {0x0, 0x8, 0x4, 0xc, 0x2, 0xa, 0x6, 0xe, 0x1, 0x9, 0x5, 0xd, 0x3, 0xb, 0x7, 0xf};

static __fi oak::QReg Q(int reg) { return oakQRegister(reg); }
static __fi oak::SReg S(int reg) { return oakSRegister(reg); }

static constexpr int kTmp0 = 30, kTmp1 = 31, kTmp2 = 29;

static bool Clamping() { return CHECK_VU_OVERFLOW(0); }
static bool FiniteStaysFinite() { return EmuConfig.Cpu.FPUFPCR.GetRoundMode() == FPRoundMode::ChopZero; }

static OakMemOperand Vi(int reg)
{
	return mVUOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, vuRegs[0].VI[0].UL)) +
		static_cast<s64>(reg) * static_cast<s64>(sizeof(REG_VI)));
}

// A source: the host register holding it, and the lane to broadcast (-1 for the whole vector).
struct Src
{
	int host = -1;
	int vf = -1;
	int lane = -1;
	u8 finite = 0; // lanes of the operand as the instruction sees it
};

static int Hold(int vf)
{
	const int host = _allocVFtoXMMreg(vf, MODE_READ);
	xmmregs[host].needed = true;
	if (vf == 0)
		xmmregs[host].finite = 0xf;
	return host;
}

static Src Vector(int vf)
{
	Src s;
	s.vf = vf;
	s.host = Hold(vf);
	s.finite = xmmregs[s.host].finite;
	return s;
}

static Src Broadcast(int vf, int lane)
{
	Src s;
	s.vf = vf;
	s.lane = lane;
	s.host = Hold(vf);
	s.finite = ((xmmregs[s.host].finite >> lane) & 1) ? 0xf : 0;
	return s;
}

static Src FtOperand(Form form, u32 ft)
{
	switch (form)
	{
		case Form::I: return Broadcast(COP2_VF_I, 0);
		case Form::Q: return Broadcast(COP2_VF_Q, 0);
		case Form::Vec: return Vector(ft);
		default: return Broadcast(ft, static_cast<int>(form));
	}
}

static bool PoolHasRoom()
{
	int available = 0;
	for (int i = 0; i < static_cast<int>(EE_XMM_COUNT); ++i)
		available += !xmmregs[i].inuse && i != 8 && i != 9 && i != VU_HOST_XMMPQ;
	return available >= 4;
}

// microVU's clamp (x86 MINPS, MAXPS): NaN becomes +max, infinities the largest finite value. FMAX keeps a NaN and
// makes a signaling one quiet, FMINNM then takes the limit instead of it.
static void EmitClamp(int dst, int src)
{
	const int limit_max = Hold(COP2_CONST_MAX);
	const int limit_min = Hold(COP2_CONST_MIN);
	oakAsm->FMAX(Q(dst).S4(), Q(src).S4(), Q(limit_min).S4());
	oakAsm->FMINNM(Q(dst).S4(), Q(dst).S4(), Q(limit_max).S4());
}

// Makes the lanes the instruction uses finite. The VF itself keeps its bits: only a copy is clamped.
static void ClampSrc(Src& s, u8 lanes, int scratch)
{
	if (!Clamping() || (s.finite & lanes) == lanes || COP2_ORACLE_BREAK(1))
		return;
	s.finite = 0xf;

	const bool is_vf = s.vf > 0 && s.vf < 32;
	if (is_vf)
	{
		const int copy = _checkXMMreg(XMMTYPE_VFREG, COP2_CLAMPED_VF + s.vf, MODE_READ);
		if (copy >= 0)
		{
			xmmregs[copy].needed = true;
			s.host = copy;
			return;
		}
	}
	int dst = scratch;
	if (is_vf && EEINST_VFUSEDTEST(s.vf) && PoolHasRoom())
	{
		dst = _getFreeXMMreg(EE_XMM_COUNT, true);
		xmmregs[dst] = {};
		xmmregs[dst].inuse = 1;
		xmmregs[dst].type = XMMTYPE_VFREG;
		xmmregs[dst].reg = static_cast<s8>(COP2_CLAMPED_VF + s.vf);
		xmmregs[dst].mode = MODE_READ;
		xmmregs[dst].needed = 1;
		xmmregs[dst].counter = g_xmmAllocCounter++;
	}
	EmitClamp(dst, s.host);
	s.host = dst;
}

// The operand as a whole vector, broadcast into scratch if it is a single lane.
static int AsVector(const Src& s, int scratch)
{
	if (s.lane < 0)
		return s.host;
	oakAsm->DUP(Q(scratch).S4(), Q(s.host).Selem()[s.lane]);
	return scratch;
}

static void EmitMul(int dst, const Src& s, const Src& t)
{
	if (t.lane < 0)
		oakAsm->FMUL(Q(dst).S4(), Q(s.host).S4(), Q(t.host).S4());
	else
		oakAsm->FMUL(Q(dst).S4(), Q(s.host).S4(), Q(t.host).Selem()[t.lane]);
}

static void InsertLanes(int dst, int src, u8 lanes)
{
	if ((lanes & 0x3) == 0x3)
	{
		oakAsm->MOV(Q(dst).Delem()[0], Q(src).Delem()[0]);
		lanes &= ~0x3;
	}
	if ((lanes & 0xc) == 0xc)
	{
		oakAsm->MOV(Q(dst).Delem()[1], Q(src).Delem()[1]);
		lanes &= ~0xc;
	}
	for (int i = 0; i < 4; ++i)
		if (lanes & (1 << i))
			oakAsm->MOV(Q(dst).Selem()[i], Q(src).Selem()[i]);
}

// Where a result goes. The value is computed into reg() by the last instruction that reads any source, then Commit()
// makes it the new value of the VF. A full write overwrites the cached register, a three lane write takes over a fresh
// register and pulls in the one old lane, smaller ones are inserted into the old value.
class Dest
{
public:
	Dest(int vf, u8 lanes)
		: m_vf(vf)
		, m_lanes(lanes)
	{
		if (vf == 0)
		{
			m_kind = Kind::Discard;
			m_reg = kTmp0;
		}
		else if (lanes == 0xf)
		{
			m_kind = Kind::Full;
			// Only drops a clamped copy of the old value and emits nothing, see _allocVFtoXMMreg.
			m_reg = _allocVFtoXMMreg(vf, MODE_WRITE);
			xmmregs[m_reg].needed = true;
		}
		else
		{
			m_old = Hold(vf);
			m_old_finite = xmmregs[m_old].finite;
			if (std::popcount(lanes) == 3)
			{
				m_kind = Kind::Rename;
				m_reg = _getFreeXMMreg(EE_XMM_COUNT, true);
				xmmregs[m_reg] = {};
				xmmregs[m_reg].inuse = 1;
				xmmregs[m_reg].type = XMMTYPE_TEMP;
				xmmregs[m_reg].needed = 1;
				xmmregs[m_reg].counter = g_xmmAllocCounter++;
			}
			else
			{
				m_kind = Kind::Insert;
				m_reg = kTmp0;
			}
		}
	}

	int reg() const { return m_reg; }

	// Returns the register that holds the written lanes from now on.
	int Commit(u8 finite)
	{
		switch (m_kind)
		{
			case Kind::Discard:
				return m_reg;
			case Kind::Full:
				xmmregs[m_reg].finite = finite;
				return m_reg;
			case Kind::Insert:
				InsertLanes(m_old, m_reg, m_lanes);
				m_reg = _allocVFtoXMMreg(m_vf, MODE_READ | MODE_WRITE);
				break;
			case Kind::Rename:
				InsertLanes(m_reg, m_old, m_lanes ^ 0xf);
				_freeXMMregWithoutWriteback(m_old);
				_invalidateClampedVF(m_vf);
				xmmregs[m_reg].type = XMMTYPE_VFREG;
				xmmregs[m_reg].reg = static_cast<s8>(m_vf);
				xmmregs[m_reg].mode = MODE_READ | MODE_WRITE;
				break;
		}
		xmmregs[m_reg].needed = true;
		xmmregs[m_reg].finite = (m_old_finite & ~m_lanes) | (finite & m_lanes);
		return m_reg;
	}

private:
	enum class Kind : u8 { Discard, Full, Insert, Rename };
	Kind m_kind = Kind::Discard;
	int m_vf;
	int m_reg = -1;
	int m_old = -1;
	u8 m_lanes;
	u8 m_old_finite = 0;
};

//------------------------------------------------------------------
// Flags
//------------------------------------------------------------------

static bool WantsStatus() { return g_pCurInstInfo->info & EEINST_COP2_STATUS_FLAG; }
static bool WantsMac() { return g_pCurInstInfo->info & EEINST_COP2_MAC_FLAG; }
static bool WantsSticky() { return !CHECK_VU_FLAGHACK && !WantsStatus(); }
static bool WantsFlags() { return WantsStatus() || WantsMac() || WantsSticky(); }
static bool StickyPending() { return !CHECK_VU_FLAGHACK && (g_pCurInstInfo->info & EEINST_COP2_STICKY_PENDING); }
static bool WantsClip() { return !CHECK_VU_FLAGHACK || (g_pCurInstInfo->info & EEINST_COP2_CLIP_FLAG); }

// Whether a constant can stay in a register: it is in one, or there is one to spare.
static bool RoomForConst(int constant)
{
	return _checkXMMreg(XMMTYPE_VFREG, constant, MODE_READ) >= 0 || PoolHasRoom();
}

// Sign (bit 31) and zero (all bits below) of the written lanes of a result, with nothing in the other lanes; which lane a bit
// ends up in does not matter. Into `to`, or kTmp1 or kTmp2 if that is negative: returns the register, or -1 if there is no room
// for the constants. Changes kTmp1 and kTmp2 and keeps `result`.
static int EmitSignZero(int to, int result, u32 mask, bool finite)
{
	if (COP2_ORACLE_BREAK(8) || !RoomForConst(COP2_CONST_SIGN))
		return -1;
	const int sign = Hold(COP2_CONST_SIGN);
	if (!finite && !RoomForConst(COP2_CONST_NAN))
		return -1;
	const int nan = finite ? -1 : Hold(COP2_CONST_NAN);

	// One lane, or the upper two, are taken out first; the short forms of the instructions clear what is above them.
	const u8 lanes = COP2_ORACLE_BREAK(9) ? 0xf : kLanes[mask];
	const bool one = std::popcount(lanes) == 1, narrow = one || lanes == 0x3 || lanes == 0xc;
	int from = result;
	if (one)
	{
		from = kTmp1;
		oakAsm->DUP(S(from), Q(result).Selem()[std::countr_zero(lanes)]);
	}
	else if (lanes == 0xc)
	{
		from = kTmp1;
		oakAsm->DUP(oakDRegister(from), Q(result).Delem()[1]);
	}
	int signs = from;
	if (!finite)
	{
		// x86 makes a negative NaN of 0*Inf and Inf-Inf, ARM this positive one.
		signs = kTmp2;
		if (narrow)
		{
			oakAsm->CMEQ(oakDRegister(signs).S2(), oakDRegister(from).S2(), oakDRegister(nan).S2());
			oakAsm->ORR(oakDRegister(signs).B8(), oakDRegister(signs).B8(), oakDRegister(from).B8());
		}
		else
		{
			oakAsm->CMEQ(Q(signs).S4(), Q(from).S4(), Q(nan).S4());
			oakAsm->ORR(Q(signs).B16(), Q(signs).B16(), Q(from).B16());
		}
	}
	const int zero = to >= 0 ? to : signs == kTmp1 ? kTmp2 : kTmp1;
	if (one)
		oakAsm->FCMEQ(S(zero), S(from), 0.0);
	else if (narrow)
		oakAsm->FCMEQ(oakDRegister(zero).S2(), oakDRegister(from).S2(), 0.0);
	else
		oakAsm->FCMEQ(Q(zero).S4(), Q(from).S4(), 0.0);
	if (narrow)
		oakAsm->BIT(oakDRegister(zero).B8(), oakDRegister(signs).B8(), oakDRegister(sign).B8());
	else
		oakAsm->BIT(Q(zero).B16(), Q(signs).B16(), Q(sign).B16());
	if (!narrow && lanes != 0xf)
	{
		if (lanes == 0x5 || lanes == 0xa)
		{
			const int keep = zero == kTmp1 ? kTmp2 : kTmp1;
			oakAsm->MOVI(Q(keep).D2(), oak::RepImm(lanes == 0x5 ? 0x0f : 0xf0));
			oakAsm->AND(Q(zero).B16(), Q(zero).B16(), Q(keep).B16());
		}
		else
		{
			for (int i = 0; i < 4; ++i)
				if (!(lanes & (1 << i)))
					oakAsm->MOV(Q(zero).Selem()[i], oak::util::WZR);
		}
	}
	return zero;
}

// Adds the sign (bit 31) and zero (all bits below) of every written lane to COP2_VF_STICKY.
static void EmitCollectSticky(int result, u32 mask, bool finite)
{
	const bool pending = StickyPending();
	if (mask == 0)
	{
		if (!pending)
		{
			const int sticky = _allocVFtoXMMreg(COP2_VF_STICKY, MODE_WRITE);
			oakAsm->MOVI(Q(sticky).D2(), oak::RepImm{0});
		}
		return;
	}
	const int sticky = pending ? _allocVFtoXMMreg(COP2_VF_STICKY, MODE_READ | MODE_WRITE) :
								 _allocVFtoXMMreg(COP2_VF_STICKY, MODE_WRITE);
	if (const int now = EmitSignZero(pending ? -1 : sticky, result, mask, finite); now >= 0)
	{
		if (pending)
			oakAsm->ORR(Q(sticky).B16(), Q(sticky).B16(), Q(now).B16());
		return;
	}
	const int bits = pending ? kTmp2 : sticky;
	oakAsm->FCMEQ(Q(kTmp1).S4(), Q(result).S4(), 0.0);
	oakAsm->MOV(Q(bits).B16(), Q(result).B16());
	oakAsm->SRI(Q(bits).S4(), Q(kTmp1).S4(), 1);
	if (!finite)
	{
		// The NaN that x86 makes negative, see EmitFmacFlags.
		oakLoad128(Q(kTmp1), mVUOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, mVUglob)) +
			static_cast<s64>(offsetof(mVU_Globals, defNaN))));
		oakAsm->CMEQ(Q(kTmp1).S4(), Q(result).S4(), Q(kTmp1).S4());
		oakAsm->SHL(Q(kTmp1).S4(), Q(kTmp1).S4(), 31);
		oakAsm->ORR(Q(bits).B16(), Q(bits).B16(), Q(kTmp1).B16());
	}
	if (mask == 0xe)
		oakAsm->MOV(Q(bits).Selem()[3], oak::util::WZR);
	else if (mask != 0xf)
	{
		oakLoad128(Q(kTmp1), mVUmacWeightVecMem_oaknut(mask, true, 0));
		oakAsm->CMTST(Q(kTmp1).S4(), Q(kTmp1).S4(), Q(kTmp1).S4());
		oakAsm->AND(Q(bits).B16(), Q(bits).B16(), Q(kTmp1).B16());
	}
	if (pending)
		oakAsm->ORR(Q(sticky).B16(), Q(sticky).B16(), Q(bits).B16());
}

// MAC: Z in bits 0-3 and S in bits 4-7, W first. Status: Z and S of this instruction, their sticky bits are only ever set;
// U and O are never raised; I and D belong to the divide unit. mask is the instruction's (X in bit 3).
static void EmitFmacFlags(int result, u32 mask, bool finite)
{
	if (WantsSticky())
	{
		EmitCollectSticky(result, mask, finite);
		return;
	}
	const bool status = WantsStatus(), mac = WantsMac();
	if (!status && !mac)
		return;
	const int sticky = StickyPending() ? Hold(COP2_VF_STICKY) : -1;

	if (const int bits = status && !mac && mask != 0 ? EmitSignZero(-1, result, mask, finite) : -1; bits >= 0)
	{
		// All lanes together, for this instruction in the low half of X2 and for the collected ones in the high half.
		const oak::WReg now = oak::util::W0, status_w = oak::util::W1;
		const oak::XReg all = oak::util::X2;
		const int spare = bits == kTmp1 ? kTmp2 : kTmp1;
		if (sticky >= 0)
		{
			oakAsm->ZIP2(Q(spare).S4(), Q(bits).S4(), Q(sticky).S4());
			oakAsm->ZIP1(Q(bits).S4(), Q(bits).S4(), Q(sticky).S4());
			oakAsm->ORR(Q(bits).B16(), Q(bits).B16(), Q(spare).B16());
		}
		oakAsm->EXT(Q(spare).B16(), Q(bits).B16(), Q(bits).B16(), 8);
		oakAsm->ORR(oakDRegister(bits).B8(), oakDRegister(bits).B8(), oakDRegister(spare).B8());
		oakAsm->FMOV(all, oakDRegister(bits));
		if (sticky < 0)
			oakAsm->ORR(all, all, all, oak::util::LSR, 32);
		oakAsm->UBFX(now, oak::util::W2, 30, 2);
		oakLoad32(status_w, Vi(REG_STATUS_FLAG));
		oakAsm->AND(status_w, status_w, 0xff0);
		oakAsm->ORR(status_w, status_w, now);
		if (!COP2_ORACLE_BREAK(2))
			oakAsm->ORR(status_w, status_w, now, oak::util::LSL, 6);
		if (sticky >= 0)
		{
			if (!COP2_ORACLE_BREAK(6))
			{
				oakAsm->LSR(all, all, 62);
				oakAsm->ORR(status_w, status_w, oak::util::W2, oak::util::LSL, 6);
			}
			_freeXMMregWithoutWriteback(sticky);
		}
		oakStore32(status_w, Vi(REG_STATUS_FLAG));
		return;
	}

	const oak::WReg mac_w = oak::util::W0, status_w = oak::util::W1, bits_w = oak::util::W2;
	if (mask == 0)
		oakAsm->MOV(mac_w, 0);
	else
	{
		oakAsm->CMLT(Q(kTmp2).S4(), Q(result).S4(), 0);
		if (!finite)
		{
			// x86 makes a negative NaN out of 0*Inf and Inf-Inf, ARM a positive one.
			oakLoad128(Q(kTmp1), mVUOakCpuMem(static_cast<s64>(offsetof(cpuRegistersPack, mVUglob)) +
				static_cast<s64>(offsetof(mVU_Globals, defNaN))));
			oakAsm->CMEQ(Q(kTmp1).S4(), Q(result).S4(), Q(kTmp1).S4());
			oakAsm->ORR(Q(kTmp2).B16(), Q(kTmp2).B16(), Q(kTmp1).B16());
		}
		oakAsm->FCMEQ(Q(kTmp1).S4(), Q(result).S4(), 0.0);
		oakAsm->SLI(Q(kTmp1).S4(), Q(kTmp2).S4(), 4);
		oakLoad128(Q(kTmp2), mVUmacWeightVecMem_oaknut(mask, true, 0));
		oakAsm->AND(Q(kTmp1).B16(), Q(kTmp1).B16(), Q(kTmp2).B16());
		oakAsm->ADDV(S(kTmp1), Q(kTmp1).S4());
		oakAsm->FMOV(mac_w, S(kTmp1));
	}
	if (mac)
		oakStore32(mac_w, Vi(REG_MAC_FLAG));
	if (!status)
		return;
	oakLoad32(status_w, Vi(REG_STATUS_FLAG));
	oakAsm->AND(status_w, status_w, 0xff0);
	if (mask != 0)
	{
		oakAsm->MOV(bits_w, COP2_ORACLE_BREAK(2) ? 0x01 : 0x41);
		oakAsm->TST(mac_w, 0x0f);
		oakAsm->CSEL(OAK_WSCRATCH, bits_w, oak::util::WZR, oak::Cond::NE);
		oakAsm->ORR(status_w, status_w, OAK_WSCRATCH);
		oakAsm->TST(mac_w, 0xf0);
		oakAsm->CSEL(OAK_WSCRATCH, bits_w, oak::util::WZR, oak::Cond::NE);
		oakAsm->ORR(status_w, status_w, OAK_WSCRATCH, oak::util::LSL, 1);
	}
	if (sticky >= 0)
	{
		// All lanes together: bit 31 is the sign, bit 30 zero, in the order of the sticky bits 7 and 6.
		if (!COP2_ORACLE_BREAK(6))
		{
			oakAsm->EXT(Q(kTmp1).B16(), Q(sticky).B16(), Q(sticky).B16(), 8);
			oakAsm->ORR(Q(kTmp1).B16(), Q(kTmp1).B16(), Q(sticky).B16());
			oakAsm->FMOV(oak::util::X2, oakDRegister(kTmp1));
			oakAsm->ORR(oak::util::X2, oak::util::X2, oak::util::X2, oak::util::LSR, 32);
			oakAsm->LSR(bits_w, bits_w, 30);
			oakAsm->ORR(status_w, status_w, bits_w, oak::util::LSL, 6);
		}
		_freeXMMregWithoutWriteback(sticky);
	}
	oakStore32(status_w, Vi(REG_STATUS_FLAG));
}

//------------------------------------------------------------------
// FMAC
//------------------------------------------------------------------

enum : u8 { CLAMP_FT = 1, CLAMP_FS = 2, CLAMP_ACC = 4 };

// Which operands microVU clamps in macro mode; the same table is in the x86 reference model of the oracles.
static u8 ClampPlan(Fam fam, Form form, bool acc, bool all_lanes)
{
	switch (fam)
	{
		case Fam::Sub:
			return (!acc && all_lanes) ? (CLAMP_FS | CLAMP_FT) : 0;
		case Fam::Mul:
			if (!acc || form == Form::W)
				return all_lanes ? (CLAMP_FS | CLAMP_FT) : CLAMP_FS;
			return form <= Form::Z ? CLAMP_FS : 0;
		case Fam::Madd:
			if (form > Form::W)
				return 0;
			return (!acc && form == Form::W) ? (CLAMP_ACC | CLAMP_FT | CLAMP_FS) : CLAMP_FS;
		case Fam::Msub:
			return (!acc && form == Form::Vec) ? CLAMP_FS : 0;
		default:
			return 0;
	}
}

static void EmitFmac(Fam fam, Form form, bool to_acc)
{
	const u32 mask = _cX_Y_Z_W;
	const u8 lanes = kLanes[mask];
	const int fd = to_acc ? COP2_VF_ACC : static_cast<int>(_Sa_);
	const bool flags = WantsFlags();
	if (mask == 0 || (fd == 0 && !flags))
	{
		EmitFmacFlags(-1, 0, true);
		return;
	}

	const u32 fs = _Rd_, ft = _Rt_;
	if (fam == Fam::Sub && form == Form::Vec && fs == ft)
	{
		// microVU's safe subtract: x - x is +0 whatever x is.
		Dest dest(fd, lanes);
		oakAsm->MOVI(Q(dest.reg()).D2(), oak::RepImm(0));
		EmitFmacFlags(dest.Commit(0xf), mask, true);
		return;
	}

	Src s = Vector(fs);
	Src t = FtOperand(form, ft);
	const bool accumulates = fam == Fam::Madd || fam == Fam::Msub;
	Src a;
	if (accumulates)
		a = Vector(COP2_VF_ACC);

	const u8 plan = ClampPlan(fam, form, to_acc, mask == 0xf);
	if (plan & CLAMP_FS)
		ClampSrc(s, lanes, kTmp0);
	if (plan & CLAMP_FT)
	{
		// The scratch copy keeps the lane, so a broadcast stays a broadcast.
		if (t.vf == s.vf && t.finite != 0xf && s.vf >= 0 && t.lane < 0 && (plan & CLAMP_FS))
			t = s;
		else
			ClampSrc(t, 0xf, kTmp1);
	}

	u8 finite = s.finite & t.finite;
	if (accumulates)
	{
		// x * 1.0 is x once Inf and NaN are out; the addition flushes denormals itself.
		int product = kTmp0;
		if (ft == 0 && form == Form::W && (s.finite & lanes) == lanes)
			product = s.host;
		else
			EmitMul(product, s, t);
		if (plan & CLAMP_ACC)
			ClampSrc(a, lanes, kTmp1);
		finite &= a.finite;

		Dest dest(fd, lanes);
		const auto r = Q(dest.reg()).S4();
		const auto p = Q(product).S4();
		const auto acc = Q(a.host).S4();
		// The operand order decides which NaN comes out.
		if (fam == Fam::Msub)
			oakAsm->FSUB(r, acc, p);
		else if (to_acc)
			oakAsm->FADD(r, acc, p);
		else
			oakAsm->FADD(r, p, acc);
		if (!FiniteStaysFinite())
			finite = 0;
		EmitFmacFlags(dest.Commit(finite), mask, (finite & lanes) == lanes);
		return;
	}

	const int t_vector = fam == Fam::Mul ? -1 : AsVector(t, kTmp1);
	Dest dest(fd, lanes);
	switch (fam)
	{
		case Fam::Add:
			oakAsm->FADD(Q(dest.reg()).S4(), Q(s.host).S4(), Q(t_vector).S4());
			break;
		case Fam::Sub:
			oakAsm->FSUB(Q(dest.reg()).S4(), Q(s.host).S4(), Q(t_vector).S4());
			break;
		default:
			EmitMul(dest.reg(), s, t);
			break;
	}
	if (!FiniteStaysFinite())
		finite = 0;
	EmitFmacFlags(dest.Commit(finite), mask, (finite & lanes) == lanes);
}

// Outer product: FSyzx * FTzxy, always on XYZ whatever the mask field says.
static void EmitOuterProduct(bool subtract)
{
	constexpr u32 mask = 0xe;
	const u8 lanes = kLanes[mask];
	const int fd = subtract ? static_cast<int>(_Sa_) : COP2_VF_ACC;
	if (fd == 0 && !WantsFlags())
		return;
	const Src s = Vector(_Rd_), t = Vector(_Rt_);
	u8 finite = ((s.finite & 7) == 7 && (t.finite & 7) == 7) ? 0xf : 0;
	oakAsm->EXT(Q(kTmp0).B16(), Q(s.host).B16(), Q(s.host).B16(), 4);
	oakAsm->MOV(Q(kTmp0).Selem()[2], Q(s.host).Selem()[0]);
	oakAsm->EXT(Q(kTmp1).B16(), Q(t.host).B16(), Q(t.host).B16(), 12);
	oakAsm->MOV(Q(kTmp1).Selem()[0], Q(t.host).Selem()[2]);
	Src a;
	if (subtract)
	{
		oakAsm->FMUL(Q(kTmp0).S4(), Q(kTmp0).S4(), Q(kTmp1).S4());
		a = Vector(COP2_VF_ACC);
		finite &= a.finite;
	}
	if (!FiniteStaysFinite())
		finite = 0;
	Dest dest(fd, lanes);
	if (subtract)
		oakAsm->FSUB(Q(dest.reg()).S4(), Q(a.host).S4(), Q(kTmp0).S4());
	else
		oakAsm->FMUL(Q(dest.reg()).S4(), Q(kTmp0).S4(), Q(kTmp1).S4());
	EmitFmacFlags(dest.Commit(finite), mask, (finite & lanes) == lanes);
}

//------------------------------------------------------------------
// MAX, MINI, ABS, conversions, moves
//------------------------------------------------------------------

// Ordered by sign and magnitude of the raw bits. Integer order is right except for two negative values, where it is
// reversed; the larger of the two is negative exactly then.
static void EmitMaxMini(bool maximum, Form form)
{
	const u8 lanes = kLanes[_cX_Y_Z_W];
	const u32 fd = _Sa_, fs = _Rd_, ft = _Rt_;
	if (!lanes || !fd)
		return;
	const Src s = Vector(fs), t = FtOperand(form, ft);
	const int right = AsVector(t, kTmp1);
	const bool one_nonnegative = fs == 0 || (ft == 0 && form != Form::I);
	const u8 finite = s.finite & t.finite;
	Dest dest(fd, lanes);
	if (one_nonnegative)
	{
		if (maximum)
			oakAsm->SMAX(Q(dest.reg()).S4(), Q(s.host).S4(), Q(right).S4());
		else
			oakAsm->SMIN(Q(dest.reg()).S4(), Q(s.host).S4(), Q(right).S4());
	}
	else
	{
		const auto r = Q(dest.reg()), other = Q(kTmp2), both_negative = Q(kTmp1);
		if (maximum)
		{
			oakAsm->SMIN(other.S4(), Q(s.host).S4(), Q(right).S4());
			oakAsm->SMAX(r.S4(), Q(s.host).S4(), Q(right).S4());
			oakAsm->CMLT(both_negative.S4(), r.S4(), 0);
		}
		else
		{
			oakAsm->SMAX(other.S4(), Q(s.host).S4(), Q(right).S4());
			oakAsm->SMIN(r.S4(), Q(s.host).S4(), Q(right).S4());
			oakAsm->CMLT(both_negative.S4(), other.S4(), 0);
		}
		oakAsm->BIT(r.B16(), other.B16(), both_negative.B16());
	}
	dest.Commit(finite);
}

static void EmitUnary(u32 idx)
{
	const u8 lanes = kLanes[_cX_Y_Z_W];
	const u32 fs = _Rd_, ft = _Rt_;
	if (!lanes || !ft || (idx == 48 && fs == ft))
		return;
	const Src s = Vector(fs);
	static constexpr u8 kFraction[4] = {0, 4, 12, 15};
	const u32 fraction = kFraction[idx & 3];

	if (idx == 48 && lanes != 0xf) // VMOVE of some lanes
	{
		const int old = Hold(ft);
		const u8 finite = (xmmregs[old].finite & ~lanes) | (s.finite & lanes);
		InsertLanes(old, s.host, lanes);
		xmmregs[_allocVFtoXMMreg(ft, MODE_READ | MODE_WRITE)].finite = finite;
		return;
	}

	u8 finite = s.finite;
	int source = s.host;
	if (idx >= 20 && idx <= 23 && (s.finite & lanes) != lanes)
	{
		// FCVTZS saturates infinities like the PS2 but turns NaN into zero, so give NaN the largest value of its sign.
		const int limit_max = Hold(COP2_CONST_MAX), limit_min = Hold(COP2_CONST_MIN);
		oakAsm->SMIN(Q(kTmp1).S4(), Q(source).S4(), Q(limit_max).S4());
		oakAsm->UMIN(Q(kTmp1).S4(), Q(kTmp1).S4(), Q(limit_min).S4());
		source = kTmp1;
	}

	Dest dest(ft, lanes);
	const auto r = Q(dest.reg()).S4();
	const auto v = Q(source).S4();
	switch (idx)
	{
		case 16: case 17: case 18: case 19: // VITOF
			if (fraction)
				oakAsm->SCVTF(r, v, fraction);
			else
				oakAsm->SCVTF(r, v);
			finite = 0xf;
			break;
		case 20: case 21: case 22: case 23: // VFTOI
			if (fraction)
				oakAsm->FCVTZS(r, v, fraction);
			else
				oakAsm->FCVTZS(r, v);
			finite = 0;
			break;
		case 29: // VABS
			oakAsm->FABS(r, v);
			break;
		case 48: // VMOVE
			oakAsm->MOV(Q(dest.reg()).B16(), Q(source).B16());
			break;
		default: // VMR32
			oakAsm->EXT(Q(dest.reg()).B16(), Q(source).B16(), Q(source).B16(), 4);
			finite = ((finite >> 1) | (finite << 3)) & 0xf;
			break;
	}
	dest.Commit(finite);
}

//------------------------------------------------------------------
// CLIP
//------------------------------------------------------------------

static void EmitClip()
{
	if (!WantsClip())
		return;
	const int fs = Hold(_Rd_), ft = Hold(_Rt_);
	const int weights = Hold(COP2_CONST_CLIP);
	const auto limit = Q(kTmp2), positive = Q(kTmp0), negative = Q(kTmp1);
	const oak::WReg history = oak::util::W0, bits = oak::util::W1;
	// |w|, but at least the largest denormal: a value with a zero exponent never clips.
	oakAsm->DUP(limit.S4(), Q(ft).Selem()[3]);
	oakAsm->MOVI(positive.S4(), 0x7f, oak::util::MSL, 16);
	oakAsm->FABS(limit.S4(), limit.S4());
	oakAsm->SMAX(limit.S4(), limit.S4(), positive.S4());
	oakAsm->FNEG(negative.S4(), Q(fs).S4());
	oakAsm->CMGT(positive.S4(), Q(fs).S4(), limit.S4());
	oakAsm->CMGT(negative.S4(), negative.S4(), limit.S4());
	oakAsm->UZP1(positive.H8(), positive.H8(), negative.H8());
	oakLoad32(history, Vi(REG_CLIP_FLAG));
	oakAsm->AND(positive.B16(), positive.B16(), Q(weights).B16());
	oakAsm->ADDV(oak::HReg(kTmp0), positive.H8());
	oakAsm->UBFIZ(history, history, 6, 18);
	oakAsm->FMOV(bits, S(kTmp0));
	oakAsm->ORR(history, history, bits);
	oakStore32(history, Vi(REG_CLIP_FLAG));
}

//------------------------------------------------------------------
// Divide unit
//------------------------------------------------------------------

constexpr u32 kDivInvalid = 0x410; // I and its sticky bit
constexpr u32 kDivZero = 0x820;    // D and its sticky bit

static int ScalarLane(int host, u32 lane, int scratch)
{
	if (lane == 0)
		return host;
	oakAsm->DUP(S(scratch), Q(host).Selem()[lane]);
	return scratch;
}

static void EmitDivide(u32 idx)
{
	const u32 fs = _Rd_, ft = _Rt_;
	const u32 fsf = (cpuRegs.code >> 21) & 3, ftf = (cpuRegs.code >> 23) & 3;
	const bool has_numerator = idx != 57;
	const oak::WReg status = oak::util::W0, bits = oak::util::W1, sign = oak::util::W2;

	const int t_host = Hold(ft);
	const bool t_finite = (xmmregs[t_host].finite >> ftf) & 1;
	int s_host = -1;
	bool s_finite = true;
	if (has_numerator)
	{
		s_host = Hold(fs);
		s_finite = (xmmregs[s_host].finite >> fsf) & 1;
	}
	const bool operands_finite = s_finite && t_finite && FiniteStaysFinite();
	// microVU never clamps a value it took from VF0, and a quotient counts as one if its numerator was.
	const bool clamp = Clamping() && !operands_finite && (fs != 0 || !has_numerator);
	// The EE dispatcher keeps the largest and smallest finite value in the low lanes of these.
	constexpr int limit_max = 8, limit_min = 9;

	const int q = _allocVFtoXMMreg(COP2_VF_Q, MODE_WRITE);
	xmmregs[q].needed = true;
	xmmregs[q].finite = (operands_finite || clamp) ? 0xf : 0;

	const int d = ScalarLane(t_host, ftf, kTmp1);
	const int n = has_numerator ? ScalarLane(s_host, fsf, kTmp2) : -1;
	oakLoad32(status, Vi(REG_STATUS_FLAG));
	oakAsm->AND(status, status, ~0x30u);

	oak::Label done, normal, negative_done;
	if (idx == 56) // VDIV
	{
		oakAsm->FCMP(S(d), 0.0);
		oakAsm->FDIV(S(q), S(n), S(d));
	}
	else
	{
		oakAsm->FMOV(sign, S(d));
		oakAsm->FABS(S(kTmp1), S(d));
		if (idx == 57) // VSQRT
		{
			if (clamp)
				oakAsm->SMIN(Q(kTmp1).S4(), Q(kTmp1).S4(), Q(limit_max).S4()); // no sign is left
			oakAsm->FSQRT(S(q), S(kTmp1));
		}
		else // VRSQRT
		{
			oakAsm->FCMP(S(kTmp1), 0.0);
			oakAsm->FSQRT(S(kTmp1), S(kTmp1));
			oakAsm->FDIV(S(q), S(n), S(kTmp1));
		}
	}

	if (has_numerator)
	{
		if (clamp)
		{
			oakAsm->FMINNM(S(q), S(q), S(limit_max));
			oakAsm->FMAXNM(S(q), S(q), S(limit_min));
		}
		oakAsm->B(oak::Cond::NE, normal);
		// Division by zero: the largest value with the sign of the quotient (VRSQRT: of the numerator). 0/0 is invalid.
		if (idx == 56)
			oakAsm->EOR(Q(kTmp0).B16(), Q(n).B16(), Q(d).B16());
		else
			oakAsm->MOV(Q(kTmp0).B16(), Q(n).B16());
		oakAsm->FCMP(S(n), 0.0);
		oakAsm->MOV(bits, COP2_ORACLE_BREAK(3) ? kDivZero : kDivInvalid);
		oakAsm->MOV(sign, COP2_ORACLE_BREAK(3) ? kDivInvalid : kDivZero);
		oakAsm->CSEL(bits, bits, sign, oak::Cond::EQ);
		oakAsm->ORR(status, status, bits);
		oakAsm->MOVI(Q(kTmp1).S4(), 0x80, oak::util::LSL, 24);
		oakAsm->AND(Q(kTmp0).B16(), Q(kTmp0).B16(), Q(kTmp1).B16());
		oakAsm->ORR(Q(q).B16(), Q(kTmp0).B16(), Q(limit_max).B16());
		if (idx == 58)
			oakAsm->B(done);
		oakAsm->l(normal);
	}
	if (idx != 56)
	{
		// A negative operand of a root, -0 included, is invalid; the root is taken of its magnitude.
		oakAsm->TBZ(sign, 31, negative_done);
		oakAsm->MOV(bits, kDivInvalid);
		oakAsm->ORR(status, status, bits);
		oakAsm->l(negative_done);
	}
	if (idx == 58)
		oakAsm->l(done);
	oakStore32(status, Vi(REG_STATUS_FLAG));
}

//------------------------------------------------------------------
// Dispatch
//------------------------------------------------------------------

static bool EmitSpecial1(u32 fn)
{
	static constexpr Fam kBc[8] = {Fam::Add, Fam::Sub, Fam::Madd, Fam::Msub, Fam::Max, Fam::Mini, Fam::Mul, Fam::Mul};
	Fam fam;
	Form form;
	if (fn < 0x1c)
	{
		fam = kBc[fn >> 2];
		form = static_cast<Form>(fn & 3);
	}
	else
	{
		switch (fn)
		{
			case 0x1c: fam = Fam::Mul; form = Form::Q; break;
			case 0x1d: fam = Fam::Max; form = Form::I; break;
			case 0x1e: fam = Fam::Mul; form = Form::I; break;
			case 0x1f: fam = Fam::Mini; form = Form::I; break;
			case 0x20: fam = Fam::Add; form = Form::Q; break;
			case 0x21: fam = Fam::Madd; form = Form::Q; break;
			case 0x22: fam = Fam::Add; form = Form::I; break;
			case 0x23: fam = Fam::Madd; form = Form::I; break;
			case 0x24: fam = Fam::Sub; form = Form::Q; break;
			case 0x25: fam = Fam::Msub; form = Form::Q; break;
			case 0x26: fam = Fam::Sub; form = Form::I; break;
			case 0x27: fam = Fam::Msub; form = Form::I; break;
			case 0x28: fam = Fam::Add; form = Form::Vec; break;
			case 0x29: fam = Fam::Madd; form = Form::Vec; break;
			case 0x2a: fam = Fam::Mul; form = Form::Vec; break;
			case 0x2b: fam = Fam::Max; form = Form::Vec; break;
			case 0x2c: fam = Fam::Sub; form = Form::Vec; break;
			case 0x2d: fam = Fam::Msub; form = Form::Vec; break;
			case 0x2e: EmitOuterProduct(true); return true;
			case 0x2f: fam = Fam::Mini; form = Form::Vec; break;
			default: return false;
		}
	}
	if (fam == Fam::Max || fam == Fam::Mini)
		EmitMaxMini(fam == Fam::Max, form);
	else
		EmitFmac(fam, form, false);
	return true;
}

static bool EmitSpecial2(u32 idx)
{
	if (idx < 16)
	{
		static constexpr Fam kBc[4] = {Fam::Add, Fam::Sub, Fam::Madd, Fam::Msub};
		EmitFmac(kBc[idx >> 2], static_cast<Form>(idx & 3), true);
		return true;
	}
	switch (idx)
	{
		case 16: case 17: case 18: case 19: case 20: case 21: case 22: case 23: case 29: case 48: case 49:
			EmitUnary(idx);
			return true;
		case 24: case 25: case 26: case 27: EmitFmac(Fam::Mul, static_cast<Form>(idx & 3), true); return true;
		case 28: EmitFmac(Fam::Mul, Form::Q, true); return true;
		case 30: EmitFmac(Fam::Mul, Form::I, true); return true;
		case 31: EmitClip(); return true;
		case 32: EmitFmac(Fam::Add, Form::Q, true); return true;
		case 33: EmitFmac(Fam::Madd, Form::Q, true); return true;
		case 34: EmitFmac(Fam::Add, Form::I, true); return true;
		case 35: EmitFmac(Fam::Madd, Form::I, true); return true;
		case 36: EmitFmac(Fam::Sub, Form::Q, true); return true;
		case 37: EmitFmac(Fam::Msub, Form::Q, true); return true;
		case 38: EmitFmac(Fam::Sub, Form::I, true); return true;
		case 39: EmitFmac(Fam::Msub, Form::I, true); return true;
		case 40: EmitFmac(Fam::Add, Form::Vec, true); return true;
		case 41: EmitFmac(Fam::Madd, Form::Vec, true); return true;
		case 42: EmitFmac(Fam::Mul, Form::Vec, true); return true;
		case 44: EmitFmac(Fam::Sub, Form::Vec, true); return true;
		case 45: EmitFmac(Fam::Msub, Form::Vec, true); return true;
		case 46: EmitOuterProduct(false); return true;
		case 56: case 57: case 58: EmitDivide(idx); return true;
		default: return false;
	}
}

// Emits the instruction in cpuRegs.code. False: not one of ours, or the settings call for microVU's version.
static bool TryEmit()
{
	if (!Enabled())
		return false;
	const u32 fn = _Funct_;
	recBeginOaknutEmit();
	const bool emitted = fn < 0x3c ? EmitSpecial1(fn) : EmitSpecial2((cpuRegs.code & 3) | ((cpuRegs.code >> 4) & 0x7c));
	recEndOaknutEmit();
	_clearNeededXMMregs();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	s_emits += emitted;
#endif
	return emitted;
}
} // namespace cop2n

bool recCop2IsNative() { return cop2n::Enabled(); }

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" void EmuCoreXOracleSetCop2Native(bool enabled) { cop2n::s_disabled = !enabled; }
extern "C" u64 EmuCoreXOracleGetCop2NativeEmits() { return cop2n::s_emits; }
#endif
