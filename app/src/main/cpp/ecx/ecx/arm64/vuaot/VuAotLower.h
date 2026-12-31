// SPDX-FileCopyrightText: 2026 ARMSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+
// Adapted for EmuCoreX oaknut from ARMSX2 aa52a1fdc7cd03fb02bd404ebaa9940944e7fc60.

#pragma once

// Lowering of one microVU block's body, from vu-aot's per-node IR
// (ir::BuildNodeLocal) to AArch64 through the oaknut region adapter.
//
// Every piece of VU state has a home: the place it lives whenever control is
// at a node boundary. By default the homes are microVU's own block-boundary
// locations (VF/VI/ACC/I/R in VURegs, status instances in w20-w23, MAC and
// clip instances at [x24], Q/P in the lanes of q28, the divide flags, VI
// backup and kick address in microVU's fields), so the body can run inside
// microVU's block framing. Regions move some homes into host registers for
// the whole region (HomeMap).
//
// Inside a node, values live in host registers chosen by a local allocator:
// an incoming value is read from its home where it is first used and kept;
// a result stays in a register until its last use; the final value of each
// piece of state is moved to its home at the end of the node. A result that
// is the final value of a register-homed variable is computed straight into
// its home. Spills go to microVU's NEON backup area, which nothing else uses
// while a block body runs.
//
// Each operation emits the arithmetic microVU's emitter for it emits in the
// shipped configuration (same operations, operand order and clamp
// placement), so the upstream operation order is preserved; the register
// choice and the moves around them are free. Local microVU equivalence must
// be checked independently, including its opcode-specific rounding choices.
//
// Supported: VU1, clamp modes 0-3, no clamp-affecting gamefixes.

#include "VuAotConstants.h"
#include "VuAotIR.h"

#include <bitset>
#include <memory>
#include <string>
#include <utility>
#include <atomic>
#include <vector>

namespace vuaot
{
	// One flag per IR variable, used for region liveness.
	using LiveSet = std::bitset<ir::var::Count>;

	struct LowerEnv
	{
		u32 vuIndex = 1;
		// Offsets from gprMVUFlag (x24, &mVU.macFlag[0]) of microVU's fields.
		s32 offDivFlag = 0;
		s32 offVIbackup = 0;
		s32 offVIxgkick = 0;
		s32 offBranch = 0;
		s32 offNeonBackup = 48;         // mVU.neonBackup: the spill area
		const void* xgkickFn = nullptr; // void mVU_XGKICK_(u32 addr)
		const void* vifTop = nullptr;   // &VIFregisters.top
		const void* vifItop = nullptr;  // &VIFregisters.itop
		bool clampOverflow = true;      // CHECK_VU_OVERFLOW (clamp modes 1-3)
		bool clampExtra = false;        // CHECK_VU_EXTRA_OVERFLOW (modes 2-3): every FMAC step clamps its operands
		bool clampSign = false;         // CHECK_VU_SIGN_OVERFLOW (mode 3): those clamps preserve the sign; no result clamp
		bool softwareFlush = false;     // !FPCR.DAZ: the divide unit's denormal flush in software
		// List-schedule each node's operations for an in-order core
		// (Cortex-A55/A53) before lowering.
		bool schedule = false;
		// microVU's micro mode keeps VURegs::Mem in x29 (gprVUMem) for the
		// whole dispatch: memory operations address off it.
		bool vuMemPinned = false;
		// ... with the memory mapped a second time behind itself: an offset below its size needs no wrap.
		bool vuMemTwice = false;
		// Region mode: the sticky half of STATUS is the OR of every FMAC's zero
		// and sign lanes since the last reset, but only the instances somebody
		// reads (a reader, a bail or exit to microVU, a program end) are ever
		// seen. An FMAC whose instance is not read adds its lanes to vector
		// accumulators (HomeMap::saZ / saS) instead of packing a status word, and
		// the chain's word lives in HomeMap::stkReg, short of the bits the
		// accumulators still owe it. An instance somebody reads gets the exact
		// word microVU would have built (the node lowering folds the accumulators
		// in); the nodes' STATUS ring variables then carry only those instances.
		bool stickyAcc = false;
		// Relaxation 3 (BuildOptions::dropSticky): a STATUS update builds the instance from the
		// bits above the sticky byte of the one it depends on and its own pack, no sticky byte, and
		// a divide's flags carry the instance's I / D bits without the sticky I / D bits.
		bool dropSticky = false;
		// Test only: break relaxation 3 on purpose (1: the bits above the sticky byte are dropped too,
		// 2: the update's own pack is left out, 3: a divide's own I / D bits are left out).
		int dropStickyMutation = 0;
		// Testing: allocate from at most this many NEON / general registers
		// (0 = all), to reach spills and early write-backs in small programs.
		u32 poolLimitV = 0, poolLimitG = 0;
	};

	enum class HomeKind : u8
	{
		Mem,  // microVU's boundary location
		VReg, // a NEON register (VF / ACC: the whole vector)
		GReg, // a general register (VI, I, R, flag instances, divide flags, VI backup, kick address)
	};

	struct Home
	{
		HomeKind kind = HomeKind::Mem;
		u8 reg = 0;
	};

	// The status instances always live in w20-w23 and Q/P in q28's lanes, as
	// microVU keeps them; the map ignores those variables.
	struct HomeMap
	{
		Home home[ir::var::Count];
		// Register holding VURegs::Mem, or -1.
		s8 memBase = -1;
		// Register holding mVU.cycles (region mode), or -1.
		s8 cycles = -1;
		// A register holding the clamped copy of a vector register the region
		// never writes (1..31 VF, 32 ACC), or -1. Filled by the region's entry
		// loader; never stored back.
		s8 clampHome[33] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
			-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
		// Or a slot (0-7) of the top of microVU's backup area holding that
		// clamped copy, filled where the map is entered.
		s8 clampSlot[33] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
			-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

		// A register holding VF0 (+0, +0, +0, +1.0) for the whole map, or -1.
		s8 vf0Reg = -1;

		// Vector homes (bit r: VF r, bit 32: ACC) whose w lane the region never
		// writes: it stays in microVU's location, which stays valid, and the
		// register's w lane holds nothing at a node boundary. A write of x, y and
		// z then goes whole into the register; a node reading w loads it into the
		// register first; boundary stores write x, y and z only.
		u64 wMem = 0;
		bool WMem(u32 r) const { return (wMem >> r) & 1; }

		// LowerEnv::stickyAcc: the general register holding the status chain's
		// word (without the sticky bits the accumulators still owe it), and the
		// zero / sign accumulators. Fixed for every map of a region and taken from
		// the allocation pools, not the home lists; filled by the region's node
		// entries from microVU, never stored back. -1: none.
		s8 stkReg = -1, saZ = -1, saS = -1;

		u32 VRegMask() const;   // NEON registers taken by homes
		u32 GRegMask() const;   // general registers taken by homes
		// VRegMask() / GRegMask(), cached by Seal() once the homes are chosen
		// (the lowering reads them for every node).
		u32 vRegs = 0, gRegs = 0;
		void Seal()
		{
			vRegs = VRegMask();
			gRegs = GRegMask();
		}
	};

	struct LowerResult
	{
		bool ok = false;
		std::string why;   // why the block was declined (nothing emitted)
		u32 bytes = 0;     // host code emitted
	};

	enum class LowerMode : u8
	{
		// Inside microVU's framing: the branch value / jump target is stored
		// to mVU.branch for microVU's tail.
		Framed,
		// Inside a vu-aot region: the branch condition is left sign-extended in
		// w8, or a JR/JALR's target byte address (the region's tail compares
		// it); nothing is stored to mVU.branch.
		Region,
	};

	// Debugging: when set, the lowering records where each IR instruction's
	// code starts.
	extern thread_local std::vector<std::pair<const u8*, ir::ValueId>>* g_lowerMarks;

	// Checks the IR can be lowered, then emits it at armAsm's cursor. Emits
	// nothing when it declines.
	LowerResult LowerNodeBody(const ir::Function& f, const LowerEnv& env);
	// checkOnly: decide only, emit nothing.
	LowerResult LowerNode(const ir::Function& f, const LowerEnv& env, const HomeMap& homes, LowerMode mode, bool checkOnly = false);

	// Region boundary helpers: move every register-homed variable between its
	// register and microVU's boundary location (and the cycle counter between
	// its register and mVU.cycles when `cyclesOff` is given).
	void EmitLoadHomes(const HomeMap& homes, const LowerEnv& env, s32 cyclesOff);
	// After EmitLoadHomes and the clamp bounds: the clamped homes.
	void EmitClampHomes(const HomeMap& homes, const LowerEnv& env);

	// The accumulators of the sticky zero and sign flags (HomeMap::saZ / saS) are the least of the results since they were cleared,
	// lane by lane: saZ of them as unsigned numbers, which is 0 once one of them was +0, and saS as signed ones, which is negative
	// once one of them was, and 0x80000000 once one was -0. (A result is never denormal: VU arithmetic flushes them.)
	void EmitClearAcc(int z, int s);
	// Their pack into dst: lane l's zero at bit l, its sign at bit l + 4. t and w are free vector registers.
	void EmitReduceAcc(int dst, int z, int s, int t, int w);
	// A region node's lowering, analysed once when the region is built and
	// emitted once its homes are known.
	class NodeLowering
	{
	public:
		// Whether the node lowers inside a region (checked against microVU's
		// boundary homes; null if not). Adds to `counts` how many clamped uses
		// of each vector register's incoming value it has (index 1..31 VF,
		// 32 ACC), as the lowering would clamp them. `f` must outlive the
		// result.
		// `liveOut` (var::Count flags, or null for all): the variables live at
		// the node's end; the others' final values are neither computed nor
		// stored.
		static std::unique_ptr<NodeLowering> Check(const ir::Function& f, const LowerEnv& env, u32 counts[33], const LiveSet* liveOut = nullptr);
		// Whether Check would succeed, without its analysis (a region decides
		// node or exit with this, then analyses the nodes once it knows their
		// liveness).
		static bool Lowerable(const ir::Function& f, const LowerEnv& env);
		// Emits the node against the region's homes (at most once).
		LowerResult Emit(const HomeMap& homes);

		// LowerEnv::stickyAcc. Whether the node can leave the accumulators
		// holding bits the chain word lacks, for a node entered with none
		// ([0]) or possibly some ([1]); the region's dataflow over the node
		// links. Valid after Check.
		struct ChainEffect
		{
			bool dirtyOut[2] = {false, false};
			// Status updates the node accumulates instead of packing.
			u32 accumulated = 0;
			// Times the node folds the accumulators in (a reduce), entered clean / dirty.
			u32 reduces[2] = {0, 0};
		};
		ChainEffect Chain() const;
		// Whether the accumulators may hold such bits when the node is entered
		// (default yes). Set before Emit.
		void SetDirtyIn(bool dirty);
		// Test only: MAC words of one lane made in general registers (Lowerer::MacLane), and the rule broken on purpose
		// (1: a NaN of an invalid operation is not negative, 2: -0 is not zero, -1: every word is made with vectors).
		static inline std::atomic<u64> macLanes{0};
		static inline std::atomic<int> macMutation{0};
		// Test only: CLIPs that took the limit of another one, and what is broken on purpose (1: the limit of any w,
		// 2: the older half of the history is lost, 3: FMAND with a made mask reads the lanes one too low).
		static inline std::atomic<u64> clipShared{0};
		// Test only: results known to be no NaN, and the rule broken on purpose (1: every result is said to be none,
		// 2: the accumulators miss a NaN's sign), 3: an integer operation's constant operand is off by one bit.
		// Updates that leave the NaN to the result their ACC goes into, and runs of updates that leave the lanes outside their field
		// alone (4: any later update takes the NaN over, 5: also a product that may be another NaN, 6: the accumulators keep what
		// the run put into those lanes).
		static inline std::atomic<u64> noNans{0}, nansLater{0}, laneRuns{0};
		static inline std::atomic<int> nanMutation{0};
		// Test only: a vector register (1) or a general one (2) that a kick's call does not keep.
		static inline std::atomic<int> kickMutation{0};
		// Test only: the call changes every register it may.
		static inline std::atomic<bool> kickClobbers{false};
		static inline std::atomic<int> clipMutation{0};
		// Test only: loads and stores through a pointer that another one made, steps of a VI taken together, and what is broken on
		// purpose (1: the steps of the VI are left out of the offset, 2: the wrap comes at half of the memory, 3: a step is lost in a
		// sum, 4: a lane that comes out of another vector's register is read after that register got its new value; -1: every address is
		// made by itself).
		static inline std::atomic<u64> memShared{0}, stepsMerged{0}, lanesKept{0};
		static inline std::atomic<int> memMutation{0};
		// vectors stored whole at the end of a block though several values made them; 1: never, 2: put together in a register that is
		// still needed, 3: the wrong lanes
		static inline std::atomic<u64> joined{0};
		static inline std::atomic<int> joinMutation{0};
		~NodeLowering();
		struct Impl;

	private:
		explicit NodeLowering(std::unique_ptr<Impl> impl);
		std::unique_ptr<Impl> impl_;
	};
	void EmitStoreHomes(const HomeMap& homes, const LowerEnv& env, s32 cyclesOff);
	// Moves the variables in `live` (null: all) from where `from` keeps them to
	// where `to` does (registers, microVU's locations), and fills `to`'s clamped
	// homes. The cycle counter and memory base are the same in every map. Uses
	// v0 and w16 as scratch.
	void EmitHomeTransfer(const HomeMap& from, const HomeMap& to, const LiveSet* live, const LowerEnv& env);
} // namespace vuaot
