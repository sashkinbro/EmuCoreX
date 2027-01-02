// SPDX-FileCopyrightText: 2026 ARMSX2 Dev Team
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Adapted for EmuCoreX oaknut from ARMSX2 aa52a1fdc7cd03fb02bd404ebaa9940944e7fc60.

#include "VuAotRegion.h"
#include "VuAotCompileObserve.h"

#include "VuAotIR.h"

#include "VU.h"
#include "common/Assertions.h"
#include "VuAotOaknut.h"



#include <algorithm>
#include <cstdio>
#include <bitset>
#include <cstring>
#include <unordered_map>

namespace vuaot
{


	namespace
	{
		constexpr int kCMax = 25, kCMin = 26;
		constexpr int kCyclesReg = 28;
		// A bail record: PC (u32), the signed distance from the record to the
		// region's one microProgram word (s32), the block's microBlock (its
		// pipeline state), then the address of microVU's own code for the block
		// once compiled.
		constexpr s32 kBailSlot = 16;
		constexpr u32 kBailRecordSize = 24;
		constexpr int kMemBaseReg = 27;
		constexpr int kVHomeRegs[] = {31, 30, 29, 27, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15};
		constexpr int kGHomeRegs[] = {26, 15, 14, 13, 12, 11};
		// With the sticky accumulators (LowerEnv::stickyAcc) these registers, the
		// top of the allocation pools, are reserved for the whole region.
		constexpr int kSaZReg = 14, kSaSReg = 13, kStkReg = 10;

		// The ring slot holding a block's newest STATUS instance when it is entered
		// with this key: the slot before the one the next status write takes.
		int StatusHead(const PipeState& k)
		{
			const int next = (k.needExactMatch & 1) ? 0 : ((k.flagInfo >> 2) & 3);
			return (next - 1) & 3;
		}

		oaknut::WReg W(int n) { return oaknut::WReg(n); }
		a64::VRegister Q(int n) { return a64::VRegister(n); }
		s32 G(const void* p) { return static_cast<s32>(reinterpret_cast<const u8*>(p) - reinterpret_cast<const u8*>(&mVUglob)); }

		bool GHomeable(u32 v)
		{
			using namespace ir;
			return (v >= var::VI(1) && v <= var::VI(15)) || v == var::I || v == var::R || (v >= var::M(0) && v <= var::C(3)) ||
				   v == var::DIVFLAG || v == var::VIBACKUP || v == var::XGKADDR;
		}

		u32 VecKey(u32 v)
		{
			using namespace ir;
			if (v < 128)
				return (v / 4) * 4;
			if (v < 132)
				return var::ACC(0);
			return v;
		}

		// A block a region can hold: it ends in a branch, a conditional branch,
		// a JR/JALR, or a program end (a plain E bit, or one on B/BAL), and
		// nothing in it needs microVU's run-time checks (T/D/M bits, branches
		// in delay slots).
		bool Internal(const BlockResult& b, bool nativeEnd)
		{
			switch (b.endKind)
			{
				case BlockEnd::Branch:
				case BlockEnd::CondBranch:
				case BlockEnd::Jump:
					if (b.eBitOnBranch)
						return false;
					break;
				case BlockEnd::EBit:
					if (!nativeEnd)
						return false;
					break;
				default:
					return false;
			}
			if (b.tBitOnBranch || !b.tBitExits.empty() || b.entry.blockType != 0)
				return false;
			for (const MvuOp& o : b.ops)
			{
				if (o.lOp.badBranch || o.lOp.evilBranch || o.uOp.tBit || o.uOp.dBit || o.uOp.mBit)
					return false;
				if (o.uOp.eBit && b.endKind != BlockEnd::EBit)
					return false;
			}
			return true;
		}

		bool ConstJump(const BlockResult& b, u32& target)
		{
			const MvuOp& o = b.ops[b.branchIndex];
			if (!o.lOp.constJump.isValid)
				return false;
			target = (o.lOp.constJump.regValue * 8) & (0x4000 - 8);
			return true;
		}

		a64::Condition Not(a64::Condition c) { return static_cast<a64::Condition>(static_cast<int>(c) ^ 1); }

		a64::Condition BranchCond(u32 kind)
		{
			switch (kind)
			{
				case 3: return a64::eq; // IBEQ
				case 4: return a64::ge; // IBGEZ
				case 5: return a64::gt; // IBGTZ
				case 6: return a64::le; // IBLEZ
				case 7: return a64::lt; // IBLTZ
				default: return a64::ne; // IBNE
			}
		}
	} // namespace

	class RegionBuilder
	{
	public:
		RegionBuilder(RegionTier& tier, const MvuEmitEnv& env, const LowerEnv& le)
			: t_(tier)
			, env_(env)
			, le_(le)
		{
		}

		bool Run(const BlockResult& root, std::string* why);

	private:
		struct Node
		{
			u32 pc = 0;
			PipeState key;
			BlockResult br;
			ir::Function fn;
			void* blk = nullptr;
			u32 clamped[33] = {}; // clamped uses of each incoming vector register (NodeLowering::Check)
			std::unique_ptr<NodeLowering> low; // analysed lowering of fn (refers to fn: Nodes do not move)
			LiveSet liveOut;
			LiveSet liveIn;
			// What the node's operations and its end read of the incoming state, and what its
			// end writes (a value that is not the variable's own incoming one). `useAll` is
			// microVU's reading of the block; `useNoChain` leaves out a status update's read of
			// the previous instance, which the sticky accumulators carry in a register instead.
			LiveSet useAll, useNoChain, def;
			// The same reads without the end's renames (a variable handed on as another one's value,
			// the ring reorder at a link): for the region liveness a rename is a copy, whose source is
			// read only if its destination is live. `copies`: (destination, source) of each.
			LiveSet useOps, useOpsNoChain;
			std::vector<std::pair<u32, u32>> copies;
			// Checkpoints: what a bail to microVU's block for this node needs exact (see
			// ComputeHandoffMasks). All variables unless the ring instances the block hides are dead.
			LiveSet bailMask;
			// With the flag hack microVU goes on from a bail in any variant of the next block, whatever instance that one takes
			// for the newest (Moves): the bail puts the newest into every instance nobody wants for itself.
			u8 bailCopies = 0;
			// The newest STATUS instance is only wanted on the ways out behind this node, which make it
			// themselves (RegionTier::lazyHead).
			bool lazyHead = false;
			int map = 0;
			int taken = 0x7fffffff, fall = 0x7fffffff; // >= 0: node; < 0: exit -(k+1)
			std::vector<std::pair<u32, int>> jumps;    // JR/JALR: recorded target PC -> node / exit
			a64::Label head;
			void* entry = nullptr;
			// The cycle budget is tested only at checkpoints (loop heads) and at
			// entries from microVU, against what the run can spend before the next
			// test; short of it, the run goes on in microVU's own code for this
			// block (bail).
			bool checkpoint = false;
			u32 need = 1;                  // budget that guarantees no microVU test fails before the next test
			a64::Label bail, rec;
			// Variant merging (RegionTier::merge): the node whose body this one runs (itself
			// unless `alias`). An alias keeps its identity (block, key, entry stub, bail record)
			// and nothing else: the region's analyses and its code see only its representative.
			int rep = 0;
			bool alias = false;
			// A loop of one block: `twin` runs its rounds while another one follows for certain, `twinOf` is the way back (AddTwins).
			int twin = -1, twinOf = -1;
		};
		struct Exit
		{
			u32 pc = 0;
			PipeState key;
			void* known = nullptr;
			a64::Label jump, far;
			std::vector<std::unique_ptr<a64::Label>> stubs; // per home map: store that map's homes, then leave
		};
		struct Edge // a link between nodes of different home maps
		{
			int map, to;
			int moved; // >= 0: the link also moves the newest STATUS instance from there (Moves)
			std::unique_ptr<a64::Label> label;
		};
		std::vector<Edge> edges_;
		struct HeadExit // a link out of the region that makes the newest STATUS instance first
		{
			int from, target;
			std::unique_ptr<a64::Label> label;
		};
		std::vector<HeadExit> headExits_;
		bool LazyHead(const Node& n) const { return acc_ && t_.lazyHead && RegionTier::headMutation >= 0 && n.br.endKind != BlockEnd::EBit && !JumpsAtRunTime(n); }
		void EmitHead(int instance);
		// With the flag hack a block is found by a key without its place in the STATUS ring, so the block at the other end
		// of a link may take another instance for the newest than the one that is. microVU goes on from an older one then;
		// here the newest goes to where the block takes it from.
		bool Moves(const Node& n, int t) const
		{
			return t >= 0 && t != 0x7fffffff && RegionTier::headMutation != 4 && n.fn.statusHeadOut >= 0 && nodes_[t]->fn.statusHead >= 0 &&
				   nodes_[t]->fn.statusHead != n.fn.statusHeadOut;
		}
		// What is wanted at the head of t, seen from the end of n. With the accumulators the link makes the instance itself.
		LiveSet OverLink(const Node& n, int t, LiveSet wanted, bool made) const
		{
			if (Moves(n, t) && wanted.test(ir::var::S(static_cast<u32>(nodes_[t]->fn.statusHead))))
			{
				wanted.reset(ir::var::S(static_cast<u32>(nodes_[t]->fn.statusHead)));
				if (!made)
					wanted.set(ir::var::S(static_cast<u32>(n.fn.statusHeadOut)));
			}
			return wanted;
		}
		bool LazyBails() const { return acc_ && t_.lazyHead && RegionTier::headMutation >= 0; }
		// Whether the link has to do it: somebody behind it reads the instance where the block has it.
		bool MovesLive(const Node& n, int t) const
		{
			if (!Moves(n, t))
				return false;
			const Node& to = *nodes_[t];
			const u32 s = ir::var::S(static_cast<u32>(to.fn.statusHead));
			return to.liveIn.test(s) || (to.checkpoint && to.bailMask.test(s) && !LazyBails());
		}
		void EmitMove(int from, int to);

		RegionTier& t_;
		const MvuEmitEnv& env_;
		LowerEnv le_;
		bool acc_ = false;
		std::vector<std::unique_ptr<Node>> nodes_;
		std::vector<std::unique_ptr<Exit>> exits_;
		std::vector<HomeMap> maps_; // per map: the homes its nodes keep variables in
		bool hasMem_ = false;

		ir::BuildOptions BuildOpts() const
		{
			ir::BuildOptions bo;
			bo.vuIndex = env_.vuIndex;
			bo.clampIImmediate = env_.clampOverflow; // Local doIbit clamps in sign mode too.
			bo.clampExtra = env_.clampExtra;
			bo.clampSign = env_.clampSign;
			bo.dropSticky = le_.dropSticky;
			bo.remapAtLeave = true;
			bo.regionEnds = true;
			return bo;
		}

		// Builds the node's IR and checks that it lowers.
		bool Lowerable(BlockResult& br, Node& n) const
		{
			if (!Internal(br, t_.emitEndTail != nullptr))
				return false;
			n.fn = ir::BuildNodeLocal(br, BuildOpts());
			return NodeLowering::Lowerable(n.fn, le_);
		}

		int AddExit(u32 pc, const PipeState& st, void* known)
		{
			for (size_t k = 0; k < exits_.size(); k++)
				if (exits_[k]->pc == pc && exits_[k]->key == st && exits_[k]->known == known)
					return -static_cast<int>(k) - 1;
			auto e = std::make_unique<Exit>();
			e->pc = pc;
			e->key = st;
			e->known = known;
			exits_.push_back(std::move(e));
			return -static_cast<int>(exits_.size());
		}

		int Visit(u32 pc, const PipeState& st);
		void Expand(int id);
		void DrainExpand();
		std::vector<int> expandWorklist_;
		void AssignHomes();
		void ChooseHomes(int map, const std::vector<u32>& weight);
		void ChooseWMem(const std::vector<u32>& weight);
		void PlanChecks();
		void MergeVariants();
		void AddTwins();
		void DropTwins();
		void EmitTwinTest(const Node& n, a64::Label& own, bool head);
		void EmitTwin(const Node& n);
		static u64 CodeHash(const Node& n);
		static bool SameCode(const Node& a, const Node& b);
		bool JumpsAtRunTime(const Node& n) const { return n.br.endKind == BlockEnd::Jump && n.taken == 0x7fffffff; }
		void ScanUseDef(Node& n) const;
		void ComputeHandoffMasks();
		void ComputeLiveness();
		u8 WalkCurrentStatus(Node& n, u8 out, bool relax);
		void RelaxStatus();
		bool WantsAcc() const;
		void FindLoops(std::vector<int>& comp, std::vector<u8>& cyclic, int& ncomp) const;
		void ComputeDirty();
		bool AccPays();
		void DirtyIn(const std::vector<NodeLowering::ChainEffect>& eff, std::vector<u8>& in) const;
		void Emit(const u8*& regionEnd);
		void EmitEnd(const Node& n);
		void EmitJump(int idx);
		std::vector<int> pendingJumps_; // JR nodes whose recorded targets are resolved after the static walk
		void Jump(int from, int target, int next);
		a64::Label* Target(int from, int target, bool arrived = false); // arrived: the newest STATUS instance was moved already
	};

	// Whether a value of a node is a few integer operations on what comes in: then the node's head can have it, and before the
	// node runs it is known what it will be. `left`: how many operations it may still be.
	static bool KnownAtHead(const ir::Function& f, ir::ValueId v, int& left)
	{
		using namespace ir;
		const Inst& x = f.insts[v];
		switch (x.op)
		{
			case Op::LiveIn:
				return (x.var >= var::VI(1) && x.var <= var::VI(15)) || x.var == var::VIBACKUP;
			case Op::IConst:
				return true;
			case Op::IAlu:
			case Op::IncVI:
			case Op::Cond:
				if (--left < 0)
					return false;
				for (ValueId a : x.args)
					if (a && !KnownAtHead(f, a, left))
						return false;
				return true;
			default:
				return false;
		}
	}

	// ... and its low 16 bits there (what is above them is anything), with W0 to W7 free.
	static int EmitAtHead(const ir::Function& f, ir::ValueId v, const HomeMap& homes, const LowerEnv& le, int& next)
	{
		using namespace ir;
		const Inst& x = f.insts[v];
		if (x.op == Op::LiveIn && homes.home[x.var].kind == HomeKind::GReg)
			return homes.home[x.var].reg;
		const auto fresh = [&] {
			pxAssertRel(next < 8, "vu-aot region: too many operations for a node's head");
			return next++;
		};
		if (x.op == Op::LiveIn)
		{
			const int d = fresh();
			if (x.var == var::VIBACKUP)
				armAsm->Ldr(W(d), a64::MemOperand(a64::x24, le.offVIbackup));
			else
				armAsm->Ldrh(W(d), a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, VI) + (x.var - var::VI(0)) * sizeof(REG_VI))));
			return d;
		}
		if (x.op == Op::IConst)
		{
			const int d = fresh();
			armAsm->Mov(W(d), static_cast<u32>(x.imm));
			return d;
		}
		const int a = EmitAtHead(f, x.args[0], homes, le, next);
		if (x.op == Op::Cond && (x.args.size() < 2 || !x.args[1]))
			return a;
		if (x.op == Op::IncVI)
		{
			const int d = fresh();
			if (x.imm > 0)
				armAsm->Add(W(d), W(a), 1);
			else
				armAsm->Sub(W(d), W(a), 1);
			return d;
		}
		const LOp op = static_cast<LOp>(x.sub);
		if (x.op == Op::IAlu && op != LOp::IADD && op != LOp::ISUB && op != LOp::IAND && op != LOp::IOR)
		{
			const int d = fresh();
			if (op == LOp::ISUBIU)
				armAsm->Sub(W(d), W(a), static_cast<u32>(x.imm));
			else
				armAsm->Add(W(d), W(a), static_cast<u32>(x.imm));
			return d;
		}
		const int b = EmitAtHead(f, x.args[1], homes, le, next);
		const int d = fresh();
		if (x.op == Op::Cond)
			armAsm->Eor(W(d), W(a), W(b));
		else if (op == LOp::IADD)
			armAsm->Add(W(d), W(a), W(b));
		else if (op == LOp::ISUB)
			armAsm->Sub(W(d), W(a), W(b));
		else if (op == LOp::IAND)
			armAsm->And(W(d), W(a), W(b));
		else
			armAsm->Orr(W(d), W(a), W(b));
		return d;
	}

	// microVU's normBranchCompile / condBranch: search, else compile now.
	// Iterative via expandWorklist_ so deep chains (e.g. The Getaway) do not overflow a 1 MiB thread stack.
	int RegionBuilder::Visit(u32 pc, const PipeState& st)
	{
		pc &= 0x4000 - 8;
		if (void* blk = env_.searchBlock(env_.vuIndex, pc, st.bytes))
		{
			for (size_t i = 0; i < nodes_.size(); i++)
				if (nodes_[i]->blk == blk)
					return static_cast<int>(i);
			return AddExit(pc, st, env_.blockEntry(blk));
		}
		BlockResult br = t_.an_->Analyze(pc, st);
		auto n = std::make_unique<Node>();
		if (!Lowerable(br, *n))
			return AddExit(pc, st, nullptr);
		const int id = static_cast<int>(nodes_.size());
		n->pc = pc;
		n->key = st;
		n->br = std::move(br);
		n->blk = env_.addBlock(env_.vuIndex, pc, st.bytes);
		n->rep = id;
		nodes_.push_back(std::move(n));
		expandWorklist_.push_back(id);
		return id;
	}

	void RegionBuilder::Expand(int id)
	{
		expandWorklist_.push_back(id);
		DrainExpand();
	}

	void RegionBuilder::DrainExpand()
	{
		while (!expandWorklist_.empty())
		{
			const int id = expandWorklist_.back();
			expandWorklist_.pop_back();
			const BlockResult& b = nodes_[id]->br;
			const PipeState end = b.end;
			const u32 takenPC = b.takenPC, fallPC = b.fallPC;
			if (b.endKind == BlockEnd::EBit)
				continue;
			if (b.endKind == BlockEnd::Jump)
			{
				// A constant target is a plain link to microVU too (normJump ->
				// normBranchCompile). Otherwise microVU links at run time, after the
				// static closure: so do the recorded targets.
				u32 target;
				if (ConstJump(b, target))
				{
					const int t = Visit(target, end);
					nodes_[id]->taken = t;
				}
				else
					pendingJumps_.push_back(id);
				continue;
			}
			// Push taken first when preserving DFS order (fall is popped before taken).
			if (b.endKind == BlockEnd::CondBranch)
			{
				const size_t before = expandWorklist_.size();
				const int f = Visit(fallPC, end);
				nodes_[id]->fall = f;
				const int t = Visit(takenPC, end);
				nodes_[id]->taken = t;
				if (expandWorklist_.size() - before == 2)
					std::swap(expandWorklist_[before], expandWorklist_[before + 1]);
			}
			else
			{
				const int t = Visit(takenPC, end);
				nodes_[id]->taken = t;
			}
		}
	}

	// Where the cycle budget is tested. microVU tests it at every block's entry
	// (mVUtestCycles: break when it is below 1, then spend the block's cycles).
	// A run that starts a stretch of blocks with at least the most any path
	// through the stretch spends before its last block, plus one, passes every
	// one of those tests, so only the stretch's head needs one. Stretches end at
	// checkpoints (the targets of the region's back edges, so every cycle passes
	// through one) and at exits, where microVU's own blocks test again. Every
	// entry from microVU is tested the same way.
	void RegionBuilder::PlanChecks()
	{
		const size_t NN = nodes_.size();
		std::vector<std::vector<int>> succ(NN);
		for (size_t i = 0; i < NN; i++)
		{
			const Node& n = *nodes_[i];
			if (n.alias)
				continue;
			if (n.taken >= 0 && n.taken != 0x7fffffff)
				succ[i].push_back(n.taken);
			if (n.fall >= 0 && n.fall != 0x7fffffff)
				succ[i].push_back(n.fall);
			for (const auto& j : n.jumps)
				if (j.second >= 0)
					succ[i].push_back(j.second);
		}
		// back edges of a depth-first walk from the root
		std::vector<u8> state(NN, 0); // 0 new, 1 on stack, 2 done
		std::vector<std::pair<int, size_t>> st;
		for (size_t root = 0; root < NN; root++)
		{
			if (state[root] || nodes_[root]->alias)
				continue;
			st.push_back({static_cast<int>(root), 0});
			state[root] = 1;
			while (!st.empty())
			{
				const int v = st.back().first;
				const size_t k = st.back().second;
				if (k < succ[v].size())
				{
					st.back().second++;
					const int w = succ[v][k];
					if (state[w] == 1)
						nodes_[w]->checkpoint = true;
					else if (state[w] == 0)
					{
						state[w] = 1;
						st.push_back({w, 0});
					}
					continue;
				}
				state[v] = 2;
				st.pop_back();
			}
		}
		// need(n) = max(1, cycles(n) + need(s)) over successors s that are
		// not checkpoints; the stretch below a node is acyclic.
		std::vector<s64> need(NN, -1);
		std::vector<std::pair<int, size_t>> walk;
		for (size_t root = 0; root < NN; root++)
		{
			if (need[root] >= 0 || nodes_[root]->alias)
				continue;
			walk.push_back({static_cast<int>(root), 0});
			while (!walk.empty())
			{
				const int v = walk.back().first;
				size_t& k = walk.back().second;
				bool descended = false;
				while (k < succ[v].size())
				{
					const int w = succ[v][k];
					if (!nodes_[w]->checkpoint && need[w] < 0)
					{
						walk.push_back({w, 0});
						descended = true;
						break;
					}
					k++;
				}
				if (descended)
					continue;
				s64 m = 1;
				for (int w : succ[v])
					if (!nodes_[w]->checkpoint)
						m = std::max<s64>(m, static_cast<s64>(nodes_[v]->br.cycles) + need[w]);
				need[v] = m;
				walk.pop_back();
				if (!walk.empty())
					walk.back().second++;
			}
		}
		for (size_t i = 0; i < NN; i++)
			if (!nodes_[i]->alias)
				nodes_[i]->need = static_cast<u32>(std::min<s64>(need[i], 0x7fffffff));
	}

	// The IR of a node, hashed: everything the lowering reads (MergeVariants confirms a match
	// with SameCode).
	u64 RegionBuilder::CodeHash(const Node& n)
	{
		using namespace ir;
		u64 h = 1469598103934665603ull;
		const auto mix = [&h](u64 v) {
			h ^= v;
			h *= 1099511628211ull;
			h ^= h >> 29;
		};
		const Function& f = n.fn;
		mix(n.pc);
		mix(n.br.cycles);
		mix(static_cast<u64>(n.br.endKind) | (static_cast<u64>(n.br.branchKind) << 8));
		mix(f.insts.size());
		for (const Inst& x : f.insts)
		{
			mix(static_cast<u64>(x.op) | (static_cast<u64>(x.type) << 8) | (static_cast<u64>(x.mask) << 16) | (static_cast<u64>(x.lane) << 24) |
				(static_cast<u64>(x.sub) << 32) | (static_cast<u64>(x.dead) << 48));
			mix(static_cast<u64>(x.var) | (static_cast<u64>(static_cast<u32>(x.imm)) << 32));
			mix(static_cast<u64>(x.word) | (static_cast<u64>(static_cast<u32>(x.block)) << 32));
			for (ValueId a : x.args)
				mix(a);
		}
		mix(f.blocks.size());
		mix(f.leaveArgs.size());
		mix(static_cast<u64>(static_cast<u32>(f.statusHead)) | (static_cast<u64>(static_cast<u32>(f.statusHeadOut)) << 32));
		return h;
	}

	bool RegionBuilder::SameCode(const Node& a, const Node& b)
	{
		using namespace ir;
		if (a.pc != b.pc || a.br.cycles != b.br.cycles || a.br.endKind != b.br.endKind || a.br.branchKind != b.br.branchKind)
			return false;
		const Function& f = a.fn;
		const Function& g = b.fn;
		if (f.insts.size() != g.insts.size() || f.blocks.size() != g.blocks.size() || f.entryBlocks != g.entryBlocks ||
			f.unsupported != g.unsupported || f.leaveArgs != g.leaveArgs || f.statusHead != g.statusHead || f.statusHeadOut != g.statusHeadOut)
			return false;
		const EndInfo& e = f.end;
		const EndInfo& d = g.end;
		if (e.valid != d.valid || e.fS != d.fS || e.fM != d.fM || e.fC != d.fC || e.qInst != d.qInst || e.pInst != d.pInst || e.tpc != d.tpc)
			return false;
		for (size_t i = 0; i < f.insts.size(); i++)
		{
			const Inst& x = f.insts[i];
			const Inst& y = g.insts[i];
			if (x.op != y.op || x.type != y.type || x.mask != y.mask || x.lane != y.lane || x.sub != y.sub || x.var != y.var || x.imm != y.imm ||
				x.pc != y.pc || x.word != y.word || x.block != y.block || x.dead != y.dead || x.args.size() != y.args.size() ||
				!std::equal(x.args.begin(), x.args.end(), y.args.begin()))
				return false;
		}
		for (size_t i = 0; i < f.blocks.size(); i++)
		{
			const Block& x = f.blocks[i];
			const Block& y = g.blocks[i];
			if (x.node != y.node || x.phis != y.phis || x.insts != y.insts || x.preds != y.preds || x.succs != y.succs ||
				x.dispatchTargets != y.dispatchTargets || x.term != y.term || x.cond != y.cond || x.cycles != y.cycles)
				return false;
		}
		return true;
	}

	// Variant merging (RegionTier::merge). Nodes share one body when they have the same
	// IR (SameCode) and, link by link, their successors are in one class (or are the
	// same exit): the coarsest partition with that property. The first member's body
	// serves the whole class; each node keeps only its entry stub, its bail record (an
	// entry's budget bail resumes microVU's code for its own block) and its
	// registration in microVU's block manager.
	//
	// A loop head (its budget bail resumes microVU's code for its own block) and a
	// JR/JALR with run-time targets (its tail uses microVU's jump cache for its block)
	// name their own block, so they stay classes of one. Every cycle passes through a
	// loop head, so the loop heads PlanChecks found stay valid for the merged graph.
	// The class's need (PlanChecks) is part of the first split.
	void RegionBuilder::MergeVariants()
	{
		const size_t NN = nodes_.size();
		std::vector<int> cls(NN, -1);
		int ncls = 0;
		{
			std::unordered_map<u64, std::vector<int>> buckets;
			buckets.reserve(NN);
			for (size_t i = 0; i < NN; i++)
			{
				const Node& n = *nodes_[i];
				if (n.checkpoint || JumpsAtRunTime(n))
				{
					cls[i] = ncls++;
					continue;
				}
				std::vector<int>& b = buckets[CodeHash(n) ^ (static_cast<u64>(n.need) << 40)];
				for (int j : b)
					if (nodes_[j]->need == n.need && SameCode(*nodes_[j], n))
					{
						cls[i] = cls[j];
						break;
					}
				if (cls[i] < 0)
				{
					cls[i] = ncls++;
					b.push_back(static_cast<int>(i));
				}
			}
		}
		if (ncls == static_cast<int>(NN))
			return;
		// Refine by the successors' classes until nothing splits.
		struct VecHash
		{
			size_t operator()(const std::vector<s64>& v) const
			{
				u64 h = 1469598103934665603ull;
				for (s64 x : v)
				{
					h ^= static_cast<u64>(x);
					h *= 1099511628211ull;
				}
				return static_cast<size_t>(h ^ (h >> 31));
			}
		};
		std::vector<s64> sig;
		std::unordered_map<std::vector<s64>, int, VecHash> ids;
		std::vector<int> next(NN);
		const auto succClass = [&](int t) -> s64 { return (t >= 0 && t != 0x7fffffff) ? cls[t] : (static_cast<s64>(t) - (1ll << 40)); };
		for (; !t_.mergeIgnoreLinksMutation;)
		{
			ids.clear();
			ids.reserve(NN);
			for (size_t i = 0; i < NN; i++)
			{
				const Node& n = *nodes_[i];
				sig.clear();
				sig.push_back(cls[i]);
				sig.push_back(succClass(n.taken));
				sig.push_back(succClass(n.fall));
				for (const auto& j : n.jumps)
				{
					sig.push_back(j.first);
					sig.push_back(succClass(j.second));
				}
				const auto it = ids.emplace(sig, static_cast<int>(ids.size())).first;
				next[i] = it->second;
			}
			const int n2 = static_cast<int>(ids.size());
			cls.swap(next);
			if (n2 == ncls)
				break;
			ncls = n2;
		}
		// The first node of each class (the root is always its class's first) is its
		// representative; every link is redirected to representatives.
		std::vector<int> first(ncls, -1);
		std::vector<int> size(ncls, 0);
		for (size_t i = 0; i < NN; i++)
		{
			if (first[cls[i]] < 0)
				first[cls[i]] = static_cast<int>(i);
			size[cls[i]]++;
		}
		const auto redirect = [&](int& t) {
			if (t >= 0 && t != 0x7fffffff)
				t = first[cls[t]];
		};
		u32 merged = 0;
		for (size_t i = 0; i < NN; i++)
		{
			Node& n = *nodes_[i];
			n.rep = first[cls[i]];
			n.alias = n.rep != static_cast<int>(i);
			merged += n.alias ? 1 : 0;
			redirect(n.taken);
			redirect(n.fall);
			for (auto& j : n.jumps)
				redirect(j.second);
		}
		for (int c = 0; c < ncls; c++)
			t_.mergeClasses_ += size[c] > 1 ? 1 : 0;
		t_.merged_ += merged;
	}

	namespace
	{
		// The twelve flag-ring instances (status, MAC, clip).
		LiveSet RingBits()
		{
			LiveSet r;
			for (u32 k = 0; k < 4; k++)
			{
				r.set(ir::var::S(k));
				r.set(ir::var::M(k));
				r.set(ir::var::C(k));
			}
			return r;
		}

		// The ring instances a program end hands microVU: one of each flag (fS /
		// fM / fC, broadcast to the whole ring by mVUendProgram); the other
		// instances are overwritten there. A MAC index past the ring reads the clip
		// instance there (microVU's layout).
		LiveSet EndRingBits(const ir::EndInfo& e)
		{
			using namespace ir;
			LiveSet m;
			m.set(var::S(e.fS & 3));
			if (e.fM < 4)
				m.set(var::M(e.fM));
			else
				m.set(var::C((e.fM - 4) & 3));
			if (e.fC < 4)
				m.set(var::C(e.fC));
			return m;
		}
	} // namespace

	// What a node reads of the incoming state and what it writes. A node's incoming
	// uses are the incoming values it reads (other than passing its own variable
	// through), including those its end moves to another variable (the ring
	// reorder at a link).
	void RegionBuilder::ScanUseDef(Node& n) const
	{
		using namespace ir;
		const Function& f = n.fn;
		n.useAll.reset();
		n.useNoChain.reset();
		n.def.reset();
		n.useOps.reset();
		n.useOpsNoChain.reset();
		n.copies.clear();
		for (const Block& bl : f.blocks)
		{
			if (bl.node < 0)
				continue;
			for (ValueId id : bl.insts)
			{
				const Inst& x = f.insts[id];
				if (x.op == Op::Leave)
				{
					for (u32 k : f.leaveArgs)
					{
						const ValueId a = x.args[k];
						if (!a)
							continue;
						const Inst& ai = f.insts[a];
						const bool passThrough = k < var::Count && ai.op == Op::LiveIn && ai.var == k;
						if (k < var::Count && !passThrough)
							n.def.set(k);
						if (!passThrough && ai.op == Op::LiveIn && ai.var < var::Count)
						{
							n.useAll.set(ai.var);
							n.useNoChain.set(ai.var);
							if (k < var::Count)
								n.copies.push_back({k, ai.var});
							else
							{
								n.useOps.set(ai.var);
								n.useOpsNoChain.set(ai.var);
							}
						}
					}
					continue;
				}
				// (with the sticky accumulators a status update reads the chain
				// word, not the previous instance: only readers use an instance)
				const bool chain = x.op == Op::StatusUpd || x.op == Op::StatusDiv || x.op == Op::StatusSet;
				for (size_t k = 0; k < x.args.size(); k++)
				{
					const ValueId a = x.args[k];
					if (a && f.insts[a].op == Op::LiveIn && f.insts[a].var < var::Count)
					{
						n.useAll.set(f.insts[a].var);
						n.useOps.set(f.insts[a].var);
						if (!(chain && k == 0))
						{
							n.useNoChain.set(f.insts[a].var);
							n.useOpsNoChain.set(f.insts[a].var);
						}
					}
				}
			}
		}
	}

	// A bail at a checkpoint hands the run to microVU's own code for the node's block,
	// which carries on through its blocks from there. The flag-ring copies handed over
	// only have to be the ones that code can still READ: those that, on some path from
	// the head, a reader or the first status update of a chain reads before anything
	// overwrites them. Where the continuation leaves the region (a link out, a JR
	// fallback) all twelve are live, since what follows is not analysed. A program end
	// overwrites the whole ring with its broadcast, so only the copies it keeps (fS,
	// fM, fC) survive to it. The other copies are saved as they are, stale, and the
	// next dispatch resumes in a block that overwrites them before it reads them.
	//
	// The analysis is the region's liveness over the ring bits alone, with microVU's
	// reads (useAll: the status chain's read of the previous instance included) and a
	// link into a checkpoint as an ordinary edge, since microVU's continuation passes
	// through the same blocks.
	void RegionBuilder::ComputeHandoffMasks()
	{
		const LiveSet ring = RingBits();
		const size_t NN = nodes_.size();
		std::vector<LiveSet> in(NN);
		for (bool changed = true; changed;)
		{
			changed = false;
			for (size_t ii = NN; ii-- > 0;)
			{
				const Node& n = *nodes_[ii];
				if (n.alias)
					continue;
				LiveSet o;
				const auto edge = [&](int t) {
					if (t == 0x7fffffff)
						return;
					o |= (t < 0) ? ring : OverLink(n, t, in[t], false);
				};
				if (n.br.endKind == BlockEnd::EBit)
					o = n.fn.end.valid ? EndRingBits(n.fn.end) : ring;
				else if (n.br.endKind == BlockEnd::Jump && n.taken == 0x7fffffff)
				{
					o |= ring; // the fallback to microVU's dispatch
					for (const auto& j : n.jumps)
						edge(j.second);
				}
				else
				{
					edge(n.taken);
					if (n.br.endKind == BlockEnd::CondBranch)
						edge(n.fall);
				}
				const LiveSet ni = (n.useAll & ring) | (o & ~n.def);
				if (ni != in[ii])
				{
					in[ii] = ni;
					changed = true;
				}
			}
		}
		for (size_t i = 0; i < NN; i++)
		{
			Node& n = *nodes_[i];
			n.bailMask.set();
			n.bailCopies = 0;
			if (!n.checkpoint || !t_.handoffLiveness)
				continue;
			LiveSet need = in[i];
			switch (t_.handoffMutation)
			{
				case RegionTier::HandoffMutation::IgnoreReads:
					need &= ~n.def;
					break;
				case RegionTier::HandoffMutation::AllDead:
					need.reset();
					break;
				default:
					break;
			}
			n.bailMask = ~ring | need;
			if (n.fn.statusHead < 0 || !env_.flagHack || RegionTier::headMutation == 5)
				continue;
			for (u32 s = 0; s < 4; s++)
				if (static_cast<int>(s) != n.fn.statusHead && !in[i].test(ir::var::S(s)))
					n.bailCopies |= static_cast<u8>(1u << s);
			n.bailMask.set(ir::var::S(static_cast<u32>(n.fn.statusHead)));
		}
	}

	// One node of RelaxStatus, backwards: which of the four STATUS instances have to come in with
	// a right current half when those of `out` have to leave with one (bit k: instance k). With
	// `relax` the updates whose current half nobody reads become sticky-only ones.
	u8 RegionBuilder::WalkCurrentStatus(Node& n, u8 out, bool relax)
	{
		using namespace ir;
		Function& f = n.fn;
		static thread_local std::vector<u8> need;
		need.assign(f.insts.size(), 0);
		u8 in = 0;
		for (size_t b = f.blocks.size(); b-- > 0;)
		{
			const Block& bl = f.blocks[b];
			if (bl.node < 0)
				continue;
			for (size_t i = bl.insts.size(); i-- > 0;)
			{
				const ValueId id = bl.insts[i];
				Inst& x = f.insts[id];
				size_t from = 0;
				switch (x.op)
				{
					case Op::Leave:
						for (size_t k = 0; k < x.args.size(); k++)
						{
							bool wanted = true;
							for (u32 s = 0; s < 4; s++)
								if (k == var::S(s))
								{
									wanted = (out >> s) & 1;
									if (wanted && !x.args[k])
										in |= static_cast<u8>(1u << s); // the instance passes through
								}
							if (wanted)
								need[x.args[k]] = 1;
						}
						continue;
					case Op::StatusUpd:
						if (x.imm & 1)
						{
							if (!need[id] && relax)
							{
								x.imm &= ~1;
								t_.NoteStatusRelaxed();
							}
						}
						else if (need[id])
							need[x.args[0]] = 1;
						from = 1;
						break;
					case Op::StatusDiv:
					case Op::StatusSet:
						if (need[id])
							need[x.args[0]] = 1;
						from = 1;
						break;
					case Op::FlagRead:
						// (an FSAND of sticky bits alone reads nothing of the current half)
						if (static_cast<LOp>(x.sub) == LOp::FSAND && !(x.imm & 0x3f))
							from = 1;
						if (RegionTier::statusMutation == 1)
							from = 1;
						break;
					default:
						break;
				}
				for (size_t k = from; k < x.args.size(); k++)
					need[x.args[k]] = 1;
			}
		}
		for (size_t v = 1; v < f.insts.size(); v++)
			if (need[v] && f.insts[v].op == Op::LiveIn)
				for (u32 s = 0; s < 4; s++)
					if (f.insts[v].var == var::S(s))
						in |= static_cast<u8>(1u << s);
		return in;
	}

	// A STATUS update has two halves: the current flags of its own result, and the sticky ones,
	// which only collect. microVU keeps the current half right in the last updates of every block
	// (the next one may read it, and links are made block by block). Here the readers are known:
	// an FSAND / FSEQ / FSOR in some node, an exit to microVU and a program end (the instance it
	// leaves). An update whose current half is overwritten on every path before any of them only
	// has to collect, which the accumulators do in three or four instructions, not twenty.
	//
	// A bail at a checkpoint goes on in microVU's code for the same blocks, so it reads what the
	// nodes from there read (as in ComputeHandoffMasks). The sticky half, and the divide's bits
	// above both, are the same either way.
	void RegionBuilder::RelaxStatus()
	{
		using namespace ir;
		if (!t_.relaxStatus || RegionTier::statusMutation < 0)
			return;
		const size_t NN = nodes_.size();
		std::vector<u8> in(NN, 0), out(NN, 0);
		const u8 exits = RegionTier::statusMutation == 2 ? 0 : 15;
		for (bool changed = true; changed;)
		{
			changed = false;
			for (size_t ii = NN; ii-- > 0;)
			{
				Node& n = *nodes_[ii];
				if (n.alias)
					continue;
				u8 o = 0;
				const auto edge = [&](int t) {
					if (t == 0x7fffffff)
						return;
					u8 wanted = t < 0 ? exits : in[t];
					if (Moves(n, t) && ((wanted >> nodes_[t]->fn.statusHead) & 1))
						wanted = static_cast<u8>((wanted & ~(1u << nodes_[t]->fn.statusHead)) | (1u << n.fn.statusHeadOut));
					o |= wanted;
				};
				if (n.br.endKind == BlockEnd::EBit)
				{
					o = n.fn.end.valid ? static_cast<u8>(1u << (n.fn.end.fS & 3)) : 15;
					if (RegionTier::statusMutation == 3)
						o = 0;
				}
				else if (n.br.endKind == BlockEnd::Jump && n.taken == 0x7fffffff)
				{
					o = exits; // the fallback to microVU's dispatch
					for (const auto& j : n.jumps)
						edge(j.second);
				}
				else
				{
					edge(n.taken);
					if (n.br.endKind == BlockEnd::CondBranch)
						edge(n.fall);
				}
				const u8 ni = WalkCurrentStatus(n, o, false);
				changed |= ni != in[ii] || o != out[ii];
				in[ii] = ni;
				out[ii] = o;
			}
		}
		for (size_t i = 0; i < NN; i++)
			if (!nodes_[i]->alias)
				WalkCurrentStatus(*nodes_[i], out[i], true);
	}

	// Which variables each node's end must hand on. Between the budget tests nothing
	// outside the region sees the state, so a final value that every path overwrites
	// before the next observation is dead. The observations are exits to microVU
	// (links, JR fallbacks, program ends) and the heads of checkpoints (a bail there
	// hands the run to microVU's block, which needs what ComputeHandoffMasks says).
	void RegionBuilder::ComputeLiveness()
	{
		using namespace ir;
		using Bits = LiveSet;
		const size_t NN = nodes_.size();
		std::vector<Bits> in(NN), out(NN);
		std::vector<u8> observe(NN, 0);
		Bits all;
		all.set();
		std::vector<Bits> obsMask(NN); // what an observation at the node's end sees
		std::vector<std::vector<int>> succ(NN);
		for (size_t i = 0; i < NN; i++)
		{
			Node& n = *nodes_[i];
			if (n.alias)
				continue;
			// (the newest STATUS instance is not one of them where the way out makes it)
			Bits given;
			if (LazyHead(n))
				given.set(var::S(static_cast<u32>(n.fn.statusHeadOut)));
			const auto edge = [&](int t) {
				if (t == 0x7fffffff)
					return;
				if (t < 0)
				{
					observe[i] = 1;
					obsMask[i] |= all & ~given;
				}
				else if (nodes_[t]->checkpoint && n.twinOf < 0) // (behind a twin the test passes)
				{
					// the bail sees what microVU's block needs; the run that does not bail
					// goes on into the node, so its uses count too
					observe[i] = 1;
					obsMask[i] |= Moves(n, t) ? OverLink(n, t, nodes_[t]->bailMask, acc_) : nodes_[t]->bailMask & ~given;
					succ[i].push_back(t);
				}
				else
					succ[i].push_back(t);
			};
			if (n.br.endKind == BlockEnd::EBit)
			{
				observe[i] = 1;
				if (n.fn.end.valid)
				{
					Bits m = all;
					m &= ~RingBits();
					m |= EndRingBits(n.fn.end);
					obsMask[i] |= m;
				}
				else
					obsMask[i] |= all;
			}
			else if (n.br.endKind == BlockEnd::Jump && n.taken == 0x7fffffff)
			{
				observe[i] = 1; // the fallback to microVU's dispatch
				obsMask[i] |= all;
				for (const auto& j : n.jumps)
					edge(j.second);
			}
			else
			{
				edge(n.taken);
				if (n.br.endKind == BlockEnd::CondBranch)
					edge(n.fall);
			}
		}
		for (bool changed = true; changed;)
		{
			changed = false;
			for (size_t ii = NN; ii-- > 0;)
			{
				if (nodes_[ii]->alias)
					continue;
				Bits o;
				if (observe[ii])
					o = obsMask[ii];
				const Node& n = *nodes_[ii];
				for (int t : succ[ii])
					o |= OverLink(n, t, in[t], acc_);
				o.set(var::MEM);
				Bits ni = (acc_ ? n.useOpsNoChain : n.useOps) | (o & ~n.def);
				for (const auto& c : n.copies)
					if (o.test(c.first))
						ni.set(c.second);
				if (o != out[ii] || ni != in[ii])
				{
					out[ii] = o;
					in[ii] = ni;
					changed = true;
				}
			}
		}
		for (size_t i = 0; i < NN; i++)
		{
			Node& n = *nodes_[i];
			n.liveOut = out[i];
			n.liveIn = in[i];
			n.lazyHead = !n.alias && LazyHead(n) && observe[i] && !out[i].test(var::S(static_cast<u32>(n.fn.statusHeadOut)));
		}
	}

	// A loop of one block leaves everything in place at the end of every round: its flag words, the vectors in memory. But nobody
	// sees them before the round after the last one, or where the cycles run out, and most of them the next round writes again.
	//
	// Most of these loops know from the start of a round whether another one follows: the branch reads a counter or a pointer
	// that only steps. So such a block gets a twin that runs the rounds with another one behind them, with cycles enough for that
	// one's test (PlanChecks) to pass as well. All that is seen behind the twin is the block's head, and what the head and the
	// ways behind it do not read is not made. The last round, and one with too few cycles, runs the block as it is.
	void RegionBuilder::AddTwins()
	{
		using namespace ir;
		if (!t_.twins || RegionTier::twinMutation < 0)
			return;
		const size_t NN = nodes_.size();
		for (size_t i = 0; i < NN; i++)
		{
			Node& n = *nodes_[i];
			const int self = static_cast<int>(i);
			if (n.alias || !n.checkpoint || n.br.endKind != BlockEnd::CondBranch || (n.taken == self) == (n.fall == self))
				continue;
			const Inst* leave = nullptr;
			for (const Inst& x : n.fn.insts)
				if (x.op == Op::Leave)
					leave = &x;
			const ValueId cond = leave ? leave->args[var::Count] : 0;
			int left = 5;
			if (!cond || !KnownAtHead(n.fn, cond, left))
				continue;
			auto h = std::make_unique<Node>();
			h->pc = n.pc;
			h->key = n.key;
			h->br = n.br;
			h->blk = n.blk;
			h->fn = ir::BuildNodeLocal(h->br, BuildOpts());
			for (Inst& x : h->fn.insts)
				if (x.op == Op::Leave)
					x.args[var::Count] = 0; // (the branch is decided)
			std::erase(h->fn.leaveArgs, static_cast<u32>(var::Count));
			h->br.endKind = BlockEnd::Branch;
			h->taken = self;
			h->need = n.need;
			h->rep = static_cast<int>(nodes_.size());
			h->twinOf = self;
			n.twin = h->rep;
			nodes_.push_back(std::move(h));
		}
	}

	// Twins that would do all the same as their blocks are not worth their code. (Behind ComputeLiveness.)
	void RegionBuilder::DropTwins()
	{
		// (they stand behind all the other nodes)
		size_t kept = 0;
		while (kept < nodes_.size() && nodes_[kept]->twinOf < 0)
			kept++;
		for (size_t i = kept; i < nodes_.size(); i++)
		{
			Node& h = *nodes_[i];
			Node& n = *nodes_[h.twinOf];
			const LiveSet spared = n.liveOut & ~h.liveOut & n.def;
			// (a flag word is several instructions, a lane of a vector less than one)
			if (spared.count() + 3 * (spared & RingBits()).count() < 4)
			{
				n.twin = -1;
				continue;
			}
			n.twin = h.rep = static_cast<int>(kept);
			if (kept != i)
				nodes_[kept] = std::move(nodes_[i]);
			kept++;
		}
		nodes_.resize(kept);
	}

	// To the twin when another round follows for certain, else to the block itself at `own`. `head`: before the twin, else behind it.
	void RegionBuilder::EmitTwinTest(const Node& n, a64::Label& own, bool head)
	{
		Node& h = *nodes_[n.twin];
		const u32 cycles = RegionTier::twinMutation == 1 ? 1 : n.br.cycles + n.need;
		armAsm->Cmp(W(kCyclesReg), cycles);
		armAsm->B(&own, a64::lt);
		int next = 0;
		ir::ValueId cond = 0;
		for (const ir::Inst& x : n.fn.insts)
			if (x.op == ir::Op::Leave)
				cond = x.args[ir::var::Count];
		int v = EmitAtHead(n.fn, cond, maps_[n.map], le_, next);
		if (RegionTier::twinMutation == 2)
		{
			armAsm->Add(W(8), W(v), 1);
			v = 8;
		}
		armAsm->Cmn(a64::wzr, a64::Operand(W(v), a64::LSL, 16));
		a64::Condition on = BranchCond(n.br.branchKind);
		if (n.taken != h.twinOf)
			on = Not(on);
		if (head)
			armAsm->B(&own, Not(on)); // (the twin is what comes next)
		else
			armAsm->B(&h.head, on);
	}

	// Whether a node has a status update the accumulators can take (a sticky-only
	// update in the status layout with more than one lane).
	bool RegionBuilder::WantsAcc() const
	{
		using namespace ir;
		if (RegionTier::packAll)
			return false;
		bool any = false;
		for (const auto& n : nodes_)
			for (const Inst& x : n->fn.insts)
				if (x.op == Op::StatusUpd && !(x.imm & 1) && x.mask != 0)
					any = true;
		if (!any)
			return false;
		// every status chain must be what the lowering carries in registers
		for (const auto& n : nodes_)
			if (!StatusChainLinear(n->fn))
			{
				t_.accNonLinear_++;
				return false;
			}
		return true;
	}

	// Where the accumulators may owe the chain word something (LowerEnv::stickyAcc):
	// forward over the links, clean at every entry from microVU, dirty after a node
	// that accumulates, clean after one that builds an instance.
	void RegionBuilder::DirtyIn(const std::vector<NodeLowering::ChainEffect>& eff, std::vector<u8>& in) const
	{
		const size_t NN = nodes_.size();
		in.assign(NN, 0);
		for (bool changed = true; changed;)
		{
			changed = false;
			for (size_t i = 0; i < NN; i++)
			{
				const Node& n = *nodes_[i];
				if (n.twin >= 0 && in[i] && !in[n.twin] && RegionTier::twinMutation != 3)
				{
					in[n.twin] = 1; // (it takes the block's place at its head)
					changed = true;
				}
				if (n.alias || !eff[i].dirtyOut[in[i]])
					continue;
				const auto mark = [&](int t) {
					if (t >= 0 && t != 0x7fffffff && !in[t])
					{
						in[t] = 1;
						changed = true;
					}
				};
				mark(n.taken);
				if (n.br.endKind == BlockEnd::CondBranch)
					mark(n.fall);
				for (const auto& j : n.jumps)
					mark(j.second);
			}
		}
	}

	void RegionBuilder::ComputeDirty()
	{
		const size_t NN = nodes_.size();
		std::vector<NodeLowering::ChainEffect> eff(NN);
		for (size_t i = 0; i < NN; i++)
		{
			if (nodes_[i]->alias)
				continue;
			eff[i] = nodes_[i]->low->Chain();
			t_.accAccumulated_ += eff[i].accumulated;
		}
		t_.accRegions_++;
		std::vector<u8> in;
		DirtyIn(eff, in);
		for (size_t i = 0; i < NN; i++)
			if (!nodes_[i]->alias)
				nodes_[i]->low->SetDirtyIn(in[i] != 0);
	}

	// Whether the accumulators save instructions in this region. An accumulated
	// update replaces a pack and an OR (about eight instructions) by two or four;
	// an instance built while the accumulators owe the chain something costs a
	// reduce (about ten). A divide-heavy region builds many instances right after
	// a few accumulations and can lose; blocks in a loop count eight times.
	bool RegionBuilder::AccPays()
	{
		const size_t NN = nodes_.size();
		std::vector<NodeLowering::ChainEffect> eff(NN);
		for (size_t i = 0; i < NN; i++)
			if (!nodes_[i]->alias)
				eff[i] = nodes_[i]->low->Chain();
		std::vector<u8> in;
		DirtyIn(eff, in);
		std::vector<int> comp;
		std::vector<u8> cyclic;
		int ncomp = 0;
		FindLoops(comp, cyclic, ncomp);
		s64 net = 0;
		// (an alias counts as its representative once more, as without merging)
		for (size_t i = 0; i < NN; i++)
		{
			const size_t r = static_cast<size_t>(nodes_[i]->rep);
			const Node& n = *nodes_[r];
			s64 moves = MovesLive(n, n.taken) + (n.br.endKind == BlockEnd::CondBranch && MovesLive(n, n.fall));
			for (const auto& j : n.jumps)
				moves += MovesLive(n, j.second);
			net += static_cast<s64>(cyclic[i] && nodes_[i]->twin < 0 ? 8 : 1) * (6 * static_cast<s64>(eff[r].accumulated) - 10 * static_cast<s64>(eff[r].reduces[in[r]]) - 9 * moves);
		}
		if (t_.dump)
			std::printf("[vuaot acc] root %04x: %zu nodes, net %lld\n", nodes_[0]->pc, NN, static_cast<long long>(net));
		return net > 0;
	}

	// The region's loops: each node's strongly connected component and whether it
	// is in a loop (its component has more than one node, or it links to itself).
	void RegionBuilder::FindLoops(std::vector<int>& comp, std::vector<u8>& cyclic, int& ncomp) const
	{
		const size_t NN = nodes_.size();
		std::vector<std::vector<int>> succ(NN);
		for (size_t i = 0; i < NN; i++)
		{
			const Node& n = *nodes_[i];
			if (n.alias)
				continue;
			if (n.taken >= 0 && n.taken != 0x7fffffff)
				succ[i].push_back(n.taken);
			if (n.fall >= 0 && n.fall != 0x7fffffff)
				succ[i].push_back(n.fall);
			for (const auto& j : n.jumps)
				if (j.second >= 0)
					succ[i].push_back(j.second);
			if (n.twin >= 0)
				succ[i].push_back(n.twin);
		}
		// Tarjan, iterative.
		std::vector<int> index(NN, -1), low(NN, 0), stk;
		comp.assign(NN, -1);
		std::vector<u8> onStack(NN, 0);
		std::vector<std::pair<int, size_t>> call;
		int counter = 0;
		ncomp = 0;
		for (size_t root = 0; root < NN; root++)
		{
			if (index[root] >= 0 || nodes_[root]->alias)
				continue;
			call.push_back({static_cast<int>(root), 0});
			while (!call.empty())
			{
				const int v = call.back().first;
				size_t& k = call.back().second;
				if (k == 0)
				{
					index[v] = low[v] = counter++;
					stk.push_back(v);
					onStack[v] = 1;
				}
				if (k < succ[v].size())
				{
					const int w = succ[v][k++];
					if (index[w] < 0)
						call.push_back({w, 0});
					else if (onStack[w])
						low[v] = std::min(low[v], index[w]);
					continue;
				}
				if (low[v] == index[v])
				{
					int w;
					do
					{
						w = stk.back();
						stk.pop_back();
						onStack[w] = 0;
						comp[w] = ncomp;
					} while (w != v);
					ncomp++;
				}
				call.pop_back();
				if (!call.empty())
				{
					const int u = call.back().first;
					low[u] = std::min(low[u], low[v]);
				}
			}
		}
		std::vector<u32> compSize(ncomp, 0);
		for (size_t i = 0; i < NN; i++)
			if (!nodes_[i]->alias)
				compSize[comp[i]]++;
		cyclic.assign(NN, 0);
		for (size_t i = 0; i < NN; i++)
		{
			if (nodes_[i]->alias)
				continue;
			bool cyc = compSize[comp[i]] > 1;
			for (int y : succ[i])
				cyc = cyc || y == static_cast<int>(i);
			cyclic[i] = cyc;
		}
		// (an alias is where its representative is)
		for (size_t i = 0; i < NN; i++)
			if (nodes_[i]->alias)
			{
				comp[i] = comp[nodes_[i]->rep];
				cyclic[i] = cyclic[nodes_[i]->rep];
			}
	}

	void RegionBuilder::AssignHomes()
	{
		using namespace ir;
		// What a home saves: one load per node that reads the variable's
		// incoming value and one store per node that writes it. What a clamped
		// home saves: the clamp (two instructions) in each node that clamps the
		// incoming value (a node clamps a value once).
		// Blocks inside a loop (a cycle of region links) count eight times.
		const size_t NN = nodes_.size();
		std::vector<u32> weight(NN, 1);
		{
			std::vector<int> comp;
			std::vector<u8> cyclic;
			int ncomp = 0;
			FindLoops(comp, cyclic, ncomp);
			// Each loop (a cyclic strongly connected component) gets its own
			// homes, chosen for its own nodes; the rest share one map. Links
			// between maps transfer the live variables.
			std::vector<int> compMap(ncomp, -1);
			int nmaps = 1;
			for (size_t i = 0; i < NN; i++)
			{
				const bool cyc = cyclic[i] != 0;
				if (cyc)
					weight[i] = nodes_[i]->twin < 0 ? 8 : 1;
				int m = 0;
				if (cyc && t_.splitHomes)
				{
					if (compMap[comp[i]] < 0)
						compMap[comp[i]] = nmaps++;
					m = compMap[comp[i]];
				}
				nodes_[i]->map = m;
			}
			for (size_t i = 0; i < NN; i++)
				if (nodes_[i]->alias)
					nodes_[i]->map = nodes_[nodes_[i]->rep]->map;
			maps_.assign(nmaps, HomeMap());
		}
		for (size_t m = 0; m < maps_.size(); m++)
			ChooseHomes(static_cast<int>(m), weight);
		if (t_.wMemHomes)
			ChooseWMem(weight);
	}

	// HomeMap::wMem: a vector home whose w lane no node of the map writes keeps
	// that lane in microVU's location when the map's nodes write x, y and z
	// (each such end saves the lane inserts, about two instructions) more than
	// they read w (each such node loads it, two instructions). A transfer into
	// the map from one holding the lane in a register stores it there first.
	void RegionBuilder::ChooseWMem(const std::vector<u32>& weight)
	{
		using namespace ir;
		const size_t NN = nodes_.size();
		const auto lane = [](u32 r, u32 l) { return (r == 32 ? var::ACC(0) : var::VF(r, 0)) + l; };
		std::vector<u64> writtenIn(maps_.size(), 0);
		for (size_t i = 0; i < NN; i++)
			for (u32 r = 1; r <= 32; r++)
				if (nodes_[i]->def.test(lane(r, 3)))
					writtenIn[nodes_[i]->map] |= u64(1) << r;
		for (size_t m = 0; m < maps_.size(); m++)
		{
			HomeMap& homes = maps_[m];
			const u64 written = writtenIn[m];
			for (u32 r = 1; r <= 32; r++)
			{
				if (homes.home[lane(r, 0)].kind != HomeKind::VReg)
					continue;
				if ((written >> r) & 1)
					continue;
				s64 gain = 0;
				for (size_t i = 0; i < NN; i++)
				{
					const Node& n = *nodes_[i];
					if (n.map != static_cast<int>(m))
						continue;
					const s64 w = weight[i];
					if (n.useAll.test(lane(r, 3)))
						gain -= 2 * w;
					if (!n.liveOut.test(lane(r, 3)))
						continue; // (w is free at this end anyway)
					u32 wr = 0, free = 0;
					for (u32 l = 0; l < 3; l++)
					{
						if (!n.liveOut.test(lane(r, l)))
							free++;
						else if (n.def.test(lane(r, l)))
							wr++;
					}
					if (wr && wr + free == 3)
						gain += (wr >= 2 ? 2 : 1) * w;
				}
				if (t_.dump)
					std::printf("  map %zu w lane in memory, vf%u: gain %lld\n", m, r, (long long)gain);
				if (gain > 0)
				{
					homes.wMem |= u64(1) << r;
					t_.wMemHomes_++;
				}
			}
		}
	}

	void RegionBuilder::ChooseHomes(int map, const std::vector<u32>& weight)
	{
		using namespace ir;
		const size_t NN = nodes_.size();
		HomeMap& homes = maps_[map];
		std::vector<u32> count(var::Count, 0);
		u32 vf0Uses = 0;
		u32 clamped[33] = {};
		bool written[33] = {};
		u8 seen[var::Count] = {};
		std::vector<u32> touched;
		for (size_t ni = 0; ni < NN; ni++)
		{
			const auto& n = nodes_[ni];
			// (an alias counts as its representative once more: the weights stay those of the
			// variants, as without merging)
			if (map != 0 && n->map != map)
				continue; // a loop's map counts its own nodes; the region's map counts all
			const u32 w = weight[ni];
			const Function& f = n->fn;
			touched.clear();
			const auto mark = [&](u32 key, u8 bit) {
				if (!seen[key])
					touched.push_back(key);
				seen[key] |= bit;
			};
			for (const Block& bl : f.blocks)
			{
				if (bl.node < 0)
					continue;
				for (ValueId id : bl.insts)
				{
					const Inst& in = f.insts[id];
					if (in.op == Op::LoadQ || in.op == Op::LoadI || in.op == Op::StoreQ || in.op == Op::StoreI)
						hasMem_ = true;
					if (in.op == Op::Leave)
					{
						const ValueId* la = in.args.data();
						for (u32 v : f.leaveArgs)
						{
							if (v >= var::Count)
								break;
							const ValueId a = la[v];
							if (!a || (f.insts[a].op == Op::LiveIn && f.insts[a].var == v))
								continue;
							if (v < 132)
								written[v < 128 ? v / 4 : 32] = true; // any write ends a clamped home's validity
							if (n->liveOut.test(v))
								mark(VecKey(v), 2);
						}
						continue;
					}
					for (ValueId a : in.args)
						if (a && f.insts[a].op == Op::LiveIn && f.insts[a].var < var::Count)
							mark(VecKey(f.insts[a].var), 1);
				}
			}
			for (u32 v : touched)
			{
				count[v] += w * ((seen[v] & 1) + ((seen[v] >> 1) & 1));
				seen[v] = 0;
			}
			for (u32 r = 1; r <= 32; r++)
				clamped[r] += n->clamped[r] ? 2 * w : 0;
			// VF0 read in the node: one load saved by a VF0 register
			for (const Inst& x : f.insts)
				if (x.op == Op::Const && x.type == Type::Vec)
				{
					vf0Uses += w;
					break;
				}
		}
		std::vector<std::pair<u32, u32>> vc, gc;
		if (vf0Uses >= 2)
			vc.push_back({vf0Uses, 0x2000}); // a VF0 register
		for (u32 r = 1; r <= 32; r++)
		{
			const u32 v = r == 32 ? var::ACC(0) : var::VF(r, 0);
			if (count[v] >= 2)
				vc.push_back({count[v], v});
			if (!written[r] && clamped[r] >= 2)
				vc.push_back({clamped[r], 0x1000 | r}); // a clamped home
		}
		for (u32 v = 0; v < var::Count; v++)
			if (GHomeable(v) && count[v] >= 2)
				gc.push_back({count[v], v});
		std::sort(vc.begin(), vc.end(), [](auto a, auto b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
		if (t_.dump)
			for (const auto& c : vc)
				std::printf("  map %d home candidate %s%u: %u\n", map, (c.second & 0x1000) ? "clamped vf" : "var ", c.second & 0xfff, c.first);
		std::sort(gc.begin(), gc.end(), [](auto a, auto b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
		if (t_.dump)
			for (const auto& c : gc)
				std::printf("  map %d home candidate %s: %u\n", map, ir::var::Name(c.second).c_str(), c.first);
		const size_t nvMax = std::min<size_t>(static_cast<size_t>(std::max(0, t_.maxVHomes)), std::size(kVHomeRegs));
		const size_t ngMax = std::min<size_t>(static_cast<size_t>(std::max(0, t_.maxGHomes)), std::size(kGHomeRegs));
		// Register -> key: a vector variable's lane 0, 0x1000|r for VF r's
		// clamped copy, 0x2000 for VF0; a general variable.
		std::vector<u32> vKey(nvMax, 0), gKey(ngMax, 0);
		if (map == 0)
		{
			for (size_t k = 0; k < nvMax && k < vc.size(); k++)
				vKey[k] = vc[k].second;
			for (size_t k = 0; k < ngMax && k < gc.size(); k++)
				gKey[k] = gc[k].second;
		}
		else
		{
			// A loop starts from the region's map and swaps a home only for a
			// candidate that saves clearly more inside the loop: every
			// difference costs a move at each entry to and exit from the loop.
			const HomeMap& base = maps_[0];
			for (size_t k = 0; k < nvMax; k++)
			{
				const int reg = kVHomeRegs[k];
				if (base.vf0Reg == reg)
					vKey[k] = 0x2000;
				for (u32 r = 1; r <= 32; r++)
				{
					if (base.clampHome[r] == reg && !written[r])
						vKey[k] = 0x1000 | r;
					const u32 v0 = r == 32 ? var::ACC(0) : var::VF(r, 0);
					if (base.home[v0].kind == HomeKind::VReg && base.home[v0].reg == reg)
						vKey[k] = v0;
				}
			}
			for (size_t k = 0; k < ngMax; k++)
				for (u32 v = 0; v < var::Count; v++)
					if (GHomeable(v) && base.home[v].kind == HomeKind::GReg && base.home[v].reg == kGHomeRegs[k])
						gKey[k] = v;
			const auto improve = [&](std::vector<u32>& keys, const std::vector<std::pair<u32, u32>>& cands) {
				const auto scoreOf = [&](u32 key) -> u32 {
					for (const auto& c : cands)
						if (c.second == key)
							return c.first;
					return 0;
				};
				for (const auto& c : cands)
				{
					if (std::find(keys.begin(), keys.end(), c.second) != keys.end())
						continue;
					size_t victim = keys.size();
					u32 vs = ~0u;
					for (size_t k = 0; k < keys.size(); k++)
					{
						const u32 sc = keys[k] ? scoreOf(keys[k]) : 0;
						if (sc < vs)
						{
							vs = sc;
							victim = k;
						}
					}
					if (victim < keys.size() && c.first > vs + (keys[victim] ? 8u : 0u))
						keys[victim] = c.second;
				}
			};
			improve(vKey, vc);
			improve(gKey, gc);
		}
		std::vector<u8> homed(0x2001 + 1, 0);
		for (size_t k = 0; k < nvMax; k++)
		{
			const u32 key = vKey[k];
			if (!key)
				continue;
			homed[std::min<u32>(key, 0x2000)] = 1;
			if (key == 0x2000)
			{
				homes.vf0Reg = static_cast<s8>(kVHomeRegs[k]);
				continue;
			}
			if (key & 0x1000)
			{
				homes.clampHome[key & 0xff] = static_cast<s8>(kVHomeRegs[k]);
				continue;
			}
			for (u32 l = 0; l < 4; l++)
			{
				homes.home[key + l].kind = HomeKind::VReg;
				homes.home[key + l].reg = static_cast<u8>(kVHomeRegs[k]);
			}
		}
		// clamped copies that got no register: up to twelve in memory
		{
			int slot = 0;
			for (size_t k = 0; k < vc.size() && slot < 12; k++)
				if ((vc[k].second & 0x1000) && !(vc[k].second & 0x2000) && !homed[vc[k].second])
					homes.clampSlot[vc[k].second & 0xff] = static_cast<s8>(slot++);
		}
		for (size_t k = 0; k < ngMax; k++)
		{
			if (!gKey[k])
				continue;
			homes.home[gKey[k]].kind = HomeKind::GReg;
			homes.home[gKey[k]].reg = static_cast<u8>(kGHomeRegs[k]);
		}
		homes.cycles = kCyclesReg;
		if (hasMem_)
			homes.memBase = le_.vuMemPinned ? -1 : kMemBaseReg;
		if (acc_)
		{
			homes.stkReg = kStkReg;
			homes.saZ = kSaZReg;
			homes.saS = kSaSReg;
		}
		homes.Seal();
	}

	// Where a link from node `from` goes: the target's head when both use
	// the same home map, else a transfer stub; an exit's stub for from's map.
	a64::Label* RegionBuilder::Target(int from, int target, bool arrived)
	{
		const int m = nodes_[from]->map;
		if (target < 0 && nodes_[from]->lazyHead)
		{
			for (HeadExit& e : headExits_)
				if (e.from == from && e.target == target)
					return e.label.get();
			headExits_.push_back({from, target, std::make_unique<a64::Label>()});
			return headExits_.back().label.get();
		}
		if (target < 0)
		{
			Exit& e = *exits_[-target - 1];
			if (e.stubs.size() < maps_.size())
				e.stubs.resize(maps_.size());
			if (!e.stubs[m])
				e.stubs[m] = std::make_unique<a64::Label>();
			return e.stubs[m].get();
		}
		const int moved = !arrived && MovesLive(*nodes_[from], target) ? nodes_[from]->fn.statusHeadOut : -1;
		if (nodes_[target]->map == m && moved < 0)
			return &nodes_[target]->head;
		for (Edge& e : edges_)
			if (e.map == m && e.to == target && e.moved == moved)
				return e.label.get();
		edges_.push_back({m, target, moved, std::make_unique<a64::Label>()});
		return edges_.back().label.get();
	}

	void RegionBuilder::Jump(int from, int target, int next)
	{
		if (target >= 0 && MovesLive(*nodes_[from], target))
			EmitMove(nodes_[from]->fn.statusHeadOut, nodes_[target]->fn.statusHead);
		if (target >= 0 && target == next && nodes_[target]->map == nodes_[from]->map)
			return;
		armAsm->B(Target(from, target, true));
	}

	// The newest STATUS instance to where the block at the other end of a link has it (Moves).
	void RegionBuilder::EmitMove(int from, int to)
	{
		RegionTier::headMoves.fetch_add(1, std::memory_order_relaxed);
		if (!acc_)
		{
			armAsm->Mov(W(20 + to), W(20 + from));
			return;
		}
		EmitHead(to);
		// the chain goes on from there, with nothing owed
		armAsm->Mov(W(kStkReg), W(20 + to));
		EmitClearAcc(kSaZReg, kSaSReg);
	}

	// The newest STATUS instance: the chain word and what the accumulators hold (see Lowerer::ReduceAcc). Only
	// where the region is left: the accumulators do not survive it.
	void RegionBuilder::EmitHead(int instance)
	{
		pxAssertRel(instance >= 0 && instance < 4, "vu-aot region: status instance out of range");
		if (RegionTier::headMutation == 3)
		{
			armAsm->Mov(W(20 + instance), W(kStkReg));
			return;
		}
		EmitReduceAcc(16, kSaZReg, kSaSReg, 0, kSaZReg);
		armAsm->Orr(W(20 + instance), W(kStkReg), a64::w16);
	}

	void RegionBuilder::Emit(const u8*& regionEnd)
	{
		const s32 cyclesOff = env_.offCycles;
		a64::Label bailEntry, bailCompile, entryBail, bailGo;
		std::vector<a64::Label> loadAll(maps_.size()), exitAll(maps_.size());
		// Entries from microVU (the root's is where microVU is compiling): the
		// budget test, then the node's head address in x8 and the shared home
		// loader.
		// An alias's entry is its own (its bail record names its own block) and runs its
		// representative's body.
		for (size_t i = 0; i < nodes_.size(); i++)
		{
			Node& n = *nodes_[i];
			if (n.twinOf >= 0)
				continue;
			Node& r = *nodes_[n.rep];
			n.entry = armGetCurrentCodePointer();
			armAsm->Adr(a64::x1, &n.rec);
			armAsm->Ldr(W(8), a64::MemOperand(a64::x24, cyclesOff));
			armAsm->Cmp(W(8), r.need);
			armAsm->B(&entryBail, a64::lt);
			if (acc_)
			{
				// microVU hands over every STATUS instance whole: the chain starts
				// from the newest, with nothing owed by the accumulators.
				pxAssert(StatusHead(n.key) == StatusHead(r.key));
				armAsm->Mov(W(kStkReg), W(20 + StatusHead(n.key)));
				EmitClearAcc(kSaZReg, kSaSReg);
			}
			armAsm->Adr(a64::x8, &r.head);
			armAsm->B(&loadAll[r.map]);
		}
		for (size_t i = 0; i < nodes_.size(); i++)
		{
			Node& n = *nodes_[i];
			if (n.alias || n.twinOf >= 0)
				continue;
			armAsm->Bind(&n.head);
			size_t pi = 0;
			std::vector<std::pair<const u8*, ir::ValueId>> marks;
			if (t_.profile)
			{
				// analysis only: an execution counter (not part of the profile)
				pi = t_.prof_.size();
				t_.prof_.emplace_back();
				t_.prof_[pi].pc = n.pc;
				t_.prof_[pi].count = std::make_unique<u64>(0);
				armMoveAddressToReg(a64::x16, t_.prof_[pi].count.get());
				armAsm->Ldr(a64::x17, a64::MemOperand(a64::x16));
				armAsm->Add(a64::x17, a64::x17, 1);
				armAsm->Str(a64::x17, a64::MemOperand(a64::x16));
			}
			const u8* headStart = armGetCurrentCodePointer();
			// The budget test at a checkpoint (PlanChecks), then the block's
			// cycles off the counter register.
			const auto wc = W(kCyclesReg);
			if (n.checkpoint)
			{
				armAsm->Cmp(wc, n.need);
				armAsm->B(&n.bail, a64::lt);
			}
			if (n.twin >= 0)
			{
				EmitTwin(n);
			}
			if (n.br.cycles)
				armAsm->Sub(wc, wc, n.br.cycles);
			const u8* bodyStart = armGetCurrentCodePointer();
			if (t_.profile)
			{
				t_.prof_[pi].segs.push_back({headStart, bodyStart, "head"});
				g_lowerMarks = &marks;
			}
			const LowerResult r = n.low->Emit(maps_[n.map]);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            observe::NoteBody(n.pc,n.key.bytes,bodyStart,r.bytes);
#endif
			g_lowerMarks = nullptr;
			pxAssertRel(r.ok, "vu-aot region: node no longer lowers with region homes");
			const u8* tailStart = armGetCurrentCodePointer();
			if (t_.profile)
			{
				const u8* at = bodyStart;
				std::string tag = "entry";
				for (const auto& m : marks)
				{
					if (m.first > at)
						t_.prof_[pi].segs.push_back({at, m.first, tag});
					at = m.first;
					tag = ir::OpName(n.fn.insts[m.second].op);
				}
				if (tailStart > at)
					t_.prof_[pi].segs.push_back({at, tailStart, tag});
			}
			size_t nexti = i + 1;
			while (nexti < nodes_.size() && (nodes_[nexti]->alias || nodes_[nexti]->twinOf >= 0))
				nexti++;
			const int next = static_cast<int>(nexti);
			if (n.br.endKind == BlockEnd::CondBranch)
			{
				// (the node end left the flags of its condition)
				armAsm->B(Target(static_cast<int>(i), n.taken), BranchCond(n.br.branchKind));
				Jump(static_cast<int>(i), n.fall, next);
			}
			else if (n.br.endKind == BlockEnd::EBit)
				EmitEnd(n);
			else if (n.br.endKind == BlockEnd::Jump && n.taken == 0x7fffffff)
				EmitJump(static_cast<int>(i));
			else
				Jump(static_cast<int>(i), n.taken, next);
			if (t_.profile && armGetCurrentCodePointer() > tailStart)
				t_.prof_[pi].segs.push_back({tailStart, armGetCurrentCodePointer(), "tail"});
		}
		// Bails: homes back to microVU's locations (from a checkpoint), then
		// microVU's own code for the block, compiled the first time it is
		// needed; its record holds the PC, the pipeline state and that code's
		// address once there is one.
		for (size_t i = 0; i < nodes_.size(); i++)
		{
			Node& n = *nodes_[i];
			if (!n.checkpoint || n.alias)
				continue;
			armAsm->Bind(&n.bail);
			if (acc_ && t_.lazyHead && RegionTier::headMutation >= 0 && n.bailMask.test(ir::var::S(static_cast<u32>(n.fn.statusHead))) && RegionTier::headMutation != 1)
				EmitHead(n.fn.statusHead);
			for (u32 s = 0; s < 4; s++)
				if ((n.bailCopies >> s) & 1)
					armAsm->Mov(W(20 + s), W(20 + n.fn.statusHead));
			armAsm->Adr(a64::x1, &n.rec);
			armAsm->Adr(a64::x8, &bailEntry);
			armAsm->B(&exitAll[n.map]);
		}
		// Shared: the record in x1, state in microVU's locations. A bail is counted in the
		// program (data on the heap: the code cache is not written from generated code):
		// [0] a budget test at an entry from microVU, [1] one at a loop head.
		const auto countBail = [&](int which) {
			armAsm->Ldrsw(a64::x9, a64::MemOperand(a64::x1, 4)); // distance to the program word
			armAsm->Add(a64::x9, a64::x1, a64::x9);
			armAsm->Ldr(a64::x9, a64::MemOperand(a64::x9));
			armAsm->Ldr(a64::x10, a64::MemOperand(a64::x9, env_.offProgBails + 8 * which));
			armAsm->Add(a64::x10, a64::x10, 1);
			armAsm->Str(a64::x10, a64::MemOperand(a64::x9, env_.offProgBails + 8 * which));
		};
		armAsm->Bind(&entryBail);
		countBail(0);
		armAsm->B(&bailGo);
		armAsm->Bind(&bailEntry);
		countBail(1);
		armAsm->Bind(&bailGo);
		armAsm->Ldr(a64::x0, a64::MemOperand(a64::x1, kBailSlot));
		armAsm->Cbz(a64::x0, &bailCompile);
		armAsm->Br(a64::x0);
		RegionTier::headLinks += headExits_.size();
		for (HeadExit& e : headExits_)
		{
			armAsm->Bind(e.label.get());
			nodes_[e.from]->lazyHead = false; // Target: the exit itself
			if (RegionTier::headMutation != 2)
				EmitHead(nodes_[e.from]->fn.statusHeadOut);
			armAsm->B(Target(e.from, e.target));
			nodes_[e.from]->lazyHead = true;
		}
		// Links out of the region: the target (or its trampoline) in x8.
		for (auto& e : exits_)
			for (size_t m = 0; m < e->stubs.size(); m++)
			{
				if (!e->stubs[m])
					continue;
				armAsm->Bind(e->stubs[m].get());
				if (e->known)
					armMoveAddressToReg(a64::x8, e->known);
				else
					armAsm->Adr(a64::x8, &e->jump);
				armAsm->B(&exitAll[m]);
			}
		// Links between home maps: the live variables to the target's map.
		for (Edge& e : edges_)
		{
			armAsm->Bind(e.label.get());
			const Node& t = *nodes_[e.to];
			if (e.moved >= 0)
				EmitMove(e.moved, t.fn.statusHead);
			if (e.map != t.map)
				EmitHomeTransfer(maps_[e.map], maps_[t.map], t.checkpoint ? nullptr : &t.liveIn, le_);
			armAsm->B(&nodes_[e.to]->head);
		}
		// Per map: load every register home from microVU's locations.
		for (size_t m = 0; m < maps_.size(); m++)
		{
			armAsm->Bind(&loadAll[m]);
			EmitLoadHomes(maps_[m], le_, cyclesOff);
			armAsm->Ldp(Q(kCMin), Q(kCMax), a64::MemOperand(a64::x25, G(&mVUglob.minvals[0])));
			EmitClampHomes(maps_[m], le_);
			armAsm->Br(a64::x8);
		}
		// Shared: compile microVU's code for a bailed block (record in x1)
		// and enter it, qmmPQ and the clamp bounds kept across the call.
		armAsm->Bind(&bailCompile);
		armAsm->Str(a64::q28, a64::MemOperand(a64::x24, env_.offNeonBackup + 28 * 16));
		armAsm->Mov(a64::w0, env_.vuIndex);
		armEmitCall(reinterpret_cast<const void*>(env_.bailTarget));
		armAsm->Ldr(a64::q28, a64::MemOperand(a64::x24, env_.offNeonBackup + 28 * 16));
		armAsm->Ldp(Q(kCMin), Q(kCMax), a64::MemOperand(a64::x25, G(&mVUglob.minvals[0])));
		armAsm->Br(a64::x0);
		// Per map: store every register home, then leave through x8.
		for (size_t m = 0; m < maps_.size(); m++)
		{
			armAsm->Bind(&exitAll[m]);
			EmitStoreHomes(maps_[m], le_, cyclesOff);
			armAsm->Br(a64::x8);
		}
		// Near trampolines for exits microVU has yet to compile; the final
		// jump is bound after microVU compiles them, wherever that lands.
		for (auto& e : exits_)
		{
			if (e->known)
				continue;
			armAsm->Bind(&e->jump);
			armAsm->B(&e->far);
		}
		// Bail records (data): the region's program word, then one record per node.
		const u8* programWord = nullptr;
		{

			programWord = armGetCurrentCodePointer();
			armAsm->dc64(reinterpret_cast<u64>(env_.program));
		}
		if (env_.noteDataWord)
			env_.noteDataWord(programWord, reinterpret_cast<u64>(env_.program));
		for (auto& np : nodes_)
		{
			Node& n = *np;
			if (n.twinOf >= 0)
				continue;
			armAsm->Bind(&n.rec);
			const u8* record;
			{

				record = armGetCurrentCodePointer();
				armAsm->dc32(n.pc);
				armAsm->dc32(static_cast<u32>(static_cast<s32>(programWord - record)));
				armAsm->dc64(reinterpret_cast<u64>(n.blk));
				armAsm->dc64(0); // (the bail slot: microVU's code for the block, written at run time)
			}
			if (env_.noteDataWord)
				env_.noteDataWord(record + 8, reinterpret_cast<u64>(n.blk));
		}
		regionEnd = armGetCurrentCodePointer();
	}

	// The rounds of a loop with another one behind them (AddTwins), then on to the block itself.
	void RegionBuilder::EmitTwin(const Node& n)
	{
		Node& h = *nodes_[n.twin];
		RegionTier::twinsMade.fetch_add(1, std::memory_order_relaxed);
		pxAssertRel(h.map == n.map, "vu-aot region: a loop's rounds have other homes");
		a64::Label own;
		EmitTwinTest(n, own, true);
		armAsm->Bind(&h.head);
		if (h.br.cycles)
			armAsm->Sub(W(kCyclesReg), W(kCyclesReg), h.br.cycles);
		const LowerResult r = h.low->Emit(maps_[h.map]);
		pxAssertRel(r.ok, "vu-aot region: node no longer lowers with region homes");
		if (MovesLive(h, h.taken))
			EmitMove(h.fn.statusHeadOut, nodes_[h.taken]->fn.statusHead);
		EmitTwinTest(n, own, false);
		armAsm->Bind(&own);
	}

	// mVUendProgram(isEbit 1) after the node's Leave: every home to microVU's
	// locations, then microVU's own end sequence.
	void RegionBuilder::EmitEnd(const Node& n)
	{
		const ir::EndInfo& e = n.fn.end;
		pxAssertRel(e.valid, "vu-aot region: program end without its end info");
		EmitStoreHomes(maps_[n.map], le_, env_.offCycles);
		if (t_.emitEndTail)
		{
			t_.emitEndTail(env_.vuIndex, n.blk, e);
			return;
		}
		armEmitCall(env_.clearLpState);
		// P/Q to VI[REG_Q] / pending_q and VI[REG_P] / pending_p, choosing lanes
		// by qInst / pInst exactly as mVUendProgram rotates qmmPQ.
		const s32 offQ = static_cast<s32>(offsetof(VURegs, VI) + REG_Q * sizeof(REG_VI));
		const s32 offP = static_cast<s32>(offsetof(VURegs, VI) + REG_P * sizeof(REG_VI));
		const a64::VRegister pq = Q(28);
		if (e.qInst)
			armAsm->Ext(pq.V16B(), pq.V16B(), pq.V16B(), 4);
		armAsm->Str(a64::SRegister(28), a64::MemOperand(a64::x19, offQ));
		if (e.qInst)
			armAsm->Ext(pq.V16B(), pq.V16B(), pq.V16B(), 12);
		else
			armAsm->Ext(pq.V16B(), pq.V16B(), pq.V16B(), 4);
		armAsm->Str(a64::SRegister(28), a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, pending_q))));
		if (!e.qInst)
			armAsm->Ext(pq.V16B(), pq.V16B(), pq.V16B(), 12);
		armAsm->Add(a64::x8, a64::x19, offP);
		armAsm->St1(pq.V4S(), e.pInst ? 3 : 2, a64::MemOperand(a64::x8));
		armAsm->Add(a64::x8, a64::x19, static_cast<s32>(offsetof(VURegs, pending_p)));
		armAsm->St1(pq.V4S(), e.pInst ? 2 : 3, a64::MemOperand(a64::x8));
		// MAC / clip to VI (mVUallocMFLAGa / mVUallocCFLAGa)
		armAsm->Ldrh(a64::w9, a64::MemOperand(a64::x24, e.fM * 4));
		if (e.fC < 4)
			armAsm->Ldr(a64::w10, a64::MemOperand(a64::x24, 16 + e.fC * 4));
		else
			armAsm->Ldr(a64::w10, a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, VI) + REG_CLIP_FLAG * sizeof(REG_VI))));
		armAsm->Str(a64::w9, a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, VI) + REG_MAC_FLAG * sizeof(REG_VI))));
		armAsm->Str(a64::w10, a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, VI) + REG_CLIP_FLAG * sizeof(REG_VI))));
		pxAssertRel(e.fS >= 0 && e.fS < 4, "vu-aot region: status instance out of range");
		armAsm->Mov(a64::w11, W(20 + e.fS));
		armEmitCall(env_.endFlagsB);
		armAsm->Add(a64::x8, a64::x19, static_cast<s32>(offsetof(VURegs, VI) + REG_TPC * sizeof(REG_VI)));
		armAsm->Mov(a64::w9, e.tpc);
		armAsm->Str(a64::w9, a64::MemOperand(a64::x8));
		if (!env_.threadVU1)
		{
			armMoveAddressToReg(a64::x8, env_.vpuStat);
			armAsm->Ldr(a64::w9, a64::MemOperand(a64::x8));
			armAsm->And(a64::w9, a64::w9, env_.vuIndex ? ~0x100u : ~0x001u);
			armAsm->Str(a64::w9, a64::MemOperand(a64::x8));
		}
		armEmitJmp(env_.exitEBit);
	}

	// A JR/JALR with run-time targets: the recorded ones compared directly,
	// the rest through microVU's jump cache, entered with microVU's state.
	void RegionBuilder::EmitJump(int idx)
	{
		Node& n = *nodes_[idx];
		// normJumpCompile's probe records every jump's target in start_pc.
		if (!n.jumps.empty())
			armAsm->Str(W(8), a64::MemOperand(a64::x19, static_cast<s32>(offsetof(VURegs, start_pc))));
		for (const auto& j : n.jumps)
		{
			armAsm->Cmp(W(8), j.first);
			armAsm->B(Target(idx, j.second), a64::eq);
		}
		armAsm->Str(W(8), a64::MemOperand(a64::x24, env_.offBranch));
		EmitStoreHomes(maps_[n.map], le_, env_.offCycles);
		env_.emitJumpTail(env_.vuIndex, n.blk, n.br.end.bytes);
	}

	bool RegionBuilder::Run(const BlockResult& root, std::string* why)
	{
		// The root: microVU registered it before calling the hook.
		{
			auto n = std::make_unique<Node>();
			n->br = root;
			if (!Lowerable(n->br, *n))
				return t_.Decline("root not internal or not lowerable", why);
			n->pc = root.startPC;
			n->key = root.entry;
			n->blk = env_.rootBlock;
			nodes_.push_back(std::move(n));
		}
		// Single-node regions without a self link gain nothing over the
		// framed body; decide before registering anything else.
		Expand(0);
		// Recorded JR targets, in the order the walk found the jumps.
		for (size_t k = 0; k < pendingJumps_.size(); k++)
		{
			const int id = pendingJumps_[k];
			const auto it = t_.jumpTargets.find(nodes_[id]->pc);
			if (it == t_.jumpTargets.end())
				continue;
			const PipeState end = nodes_[id]->br.end;
			for (u32 pc : it->second)
			{
				const int t = Visit(pc, end);
				DrainExpand();
				nodes_[id]->jumps.push_back({pc & (0x4000 - 8), t});
			}
		}
		bool selfLink = nodes_[0]->taken == 0 || nodes_[0]->fall == 0;
		for (const auto& j : nodes_[0]->jumps)
			selfLink = selfLink || j.second == 0;
		if (nodes_.size() == 1 && !selfLink)
			return t_.Decline("single block, no loop", why);

		PlanChecks();
		// (after PlanChecks: loop heads stay alone in their classes)
		if (t_.merge)
			MergeVariants();
		AddTwins();
		for (auto& np : nodes_)
			if (!np->alias)
				ScanUseDef(*np);
		ComputeHandoffMasks();
		t_.NoteProgram(env_.program, env_.offProgBails);
		for (const auto& np : nodes_)
			for (const InstPair& ip : np->br.insts)
			{
				const LOp op = ip.lower.op;
				if (!ip.upper.iBit && (op == LOp::FSAND || op == LOp::FSEQ || op == LOp::FSOR))
				{
					t_.statusReaders_++;
					if (ip.lower.imm12 & 0xFC0)
						t_.stickyReaders_++;
					if (ip.lower.imm12 & 0xC00) // (the sticky I / D bits, the divides')
						t_.stickyDivReaders_++;
				}
			}
		RelaxStatus();
		// The two-vector accumulator tracks Z/S; unclamped arithmetic also owes O.
		acc_ = t_.stickyAcc && le_.clampOverflow && !le_.dropSticky && WantsAcc();
		for (int pass = 0; pass < 2; pass++)
		{
			le_.stickyAcc = acc_;
			ComputeLiveness();
			DropTwins();
			for (auto& n : nodes_)
			{
				if (n->alias)
					continue;
				n->low = NodeLowering::Check(n->fn, le_, n->clamped, &n->liveOut);
				pxAssertRel(n->low != nullptr, "vu-aot region: a lowerable node failed its analysis");
			}
			// (the analysis ran with the accumulators on; a region they do not pay in
			// is analysed again without)
			if (pass == 0 && acc_ && !t_.accAlways && !AccPays())
			{
				t_.accUnprofitable_++;
				acc_ = false;
				continue;
			}
			break;
		}
		if (acc_)
			ComputeDirty();
		for (const auto& n : nodes_)
			RegionTier::headsLeft += n->lazyHead;
		{
			const LiveSet ring = RingBits();
			for (const auto& np : nodes_)
			{
				const Node& u = *np;
				const auto count = [&](int t) {
					if (t < 0 || t == 0x7fffffff || !nodes_[t]->checkpoint)
						return;
					t_.handoffEdges_++;
					t_.handoffRingsDead_ += static_cast<u32>(ring.count() - (nodes_[t]->bailMask & ring).count());
				};
				if (u.alias || u.br.endKind == BlockEnd::EBit)
					continue;
				count(u.taken);
				if (u.br.endKind == BlockEnd::CondBranch)
					count(u.fall);
				for (const auto& j : u.jumps)
					count(j.second);
			}
		}
		AssignHomes();
		const u8* start = armGetCurrentCodePointer();
		const u8* end = nullptr;
		Emit(end);
		pxAssertRel(start == env_.blockEntry(env_.rootBlock), "vu-aot region: the root entry is not where microVU expects it");
		for (size_t i = 1; i < nodes_.size(); i++)
			if (nodes_[i]->twinOf < 0)
				env_.setBlockEntry(nodes_[i]->blk, nodes_[i]->entry);
		for (const auto& n : nodes_)
			env_.addRange(env_.vuIndex, n->pc, n->br.pcs.back());
		if (t_.dump)
		{
			std::printf("[vuaot region] root %04x: %zu nodes, %zu exits, %zu bytes\n", nodes_[0]->pc, nodes_.size(), exits_.size(),
				static_cast<size_t>(end - start));
			for (size_t i = 0; i < nodes_.size(); i++)
			{
				if (nodes_[i]->alias)
				{
					std::printf("  n%zu pc=%04x entry=%p runs n%d\n", i, nodes_[i]->pc, nodes_[i]->entry, nodes_[i]->rep);
					continue;
				}
				std::printf("  n%zu pc=%04x cycles=%u taken=%d fall=%d entry=%p need=%u", i, nodes_[i]->pc, nodes_[i]->br.cycles,
					nodes_[i]->taken, nodes_[i]->br.endKind == BlockEnd::CondBranch ? nodes_[i]->fall : 0, nodes_[i]->entry, nodes_[i]->need);
				if (nodes_[i]->checkpoint)
				{
					// the ring instances a bail here hands over exactly
					std::printf(" checkpoint, bail needs");
					for (u32 k = 0; k < 4; k++)
						if (nodes_[i]->bailMask.test(ir::var::S(k)))
							std::printf(" S%u", k);
					for (u32 k = 0; k < 4; k++)
						if (nodes_[i]->bailMask.test(ir::var::M(k)))
							std::printf(" M%u", k);
					for (u32 k = 0; k < 4; k++)
						if (nodes_[i]->bailMask.test(ir::var::C(k)))
							std::printf(" C%u", k);
				}
				std::printf("\n");
			}
			for (size_t m = 0; m < maps_.size(); m++)
			{
				const HomeMap& hm = maps_[m];
				for (u32 v = 0; v < ir::var::Count; v++)
					if (hm.home[v].kind != HomeKind::Mem && (v >= 132 || (v & 3) == 0))
						std::printf("  map %zu home %s -> %c%u\n", m, ir::var::Name(v).c_str(), hm.home[v].kind == HomeKind::VReg ? 'v' : 'w',
							hm.home[v].reg);
				for (u32 r = 1; r <= 32; r++)
					if (hm.clampHome[r] >= 0)
						std::printf("  map %zu clamped home %s -> v%d\n", m, r == 32 ? "acc" : ("vf" + std::to_string(r)).c_str(), hm.clampHome[r]);
			}
			std::fflush(stdout);

		}
		t_.regions_++;
		t_.nodes_ += static_cast<u32>(nodes_.size());
		t_.exits_ += static_cast<u32>(exits_.size());
		t_.bytes_ += static_cast<u64>(end - start);
		// microVU compiles the exits now, in the order the walk met them.
		for (auto& e : exits_)
		{
			if (e->known)
				continue;
			void* target = env_.fetchBlock(env_.vuIndex, e->pc, e->key.bytes);
			armAsm->Bind(&e->far);
			armEmitJmp(target);
		}
		return true;
	}

	void RegionTier::PrintProfile(FILE* out) const
	{

		for (const ProfNode& p : prof_)
		{
			std::fprintf(out, "N %04x %llu\n", p.pc, static_cast<unsigned long long>(*p.count));
			for (const ProfSeg& s : p.segs)
				for (const u8* a = s.start; a < s.end; a += 4)
				{
					u32 word;
					std::memcpy(&word, a, sizeof(word));
					std::fprintf(out, "I %s %08x\n", s.tag.c_str(), word);
				}
		}
	}

	// Whether any pair of the micro memory has a lower instruction that reads a sticky STATUS bit
	// (FSAND, FSEQ or FSOR whose immediate selects one of bits 6-11). Data in the code area can
	// look like one, which only errs towards keeping the bits.
	bool RegionTier::MicroReadsSticky(const u8* micro_, u32 vu_)
	{
		const u32 size = (vu_ ? 0x4000u : 0x1000u);
		for (u32 pc = 0; pc < size; pc += 8)
		{
			u32 lower, upper;
			std::memcpy(&lower, micro_ + pc, 4);
			std::memcpy(&upper, micro_ + pc + 4, 4);
			if (upper & 0x80000000u) // I bit: the lower word is an immediate
				continue;
			const LowerInst& l = DecodeLowerRef(lower);
			if ((l.op == LOp::FSAND || l.op == LOp::FSEQ || l.op == LOp::FSOR) && (l.imm12 & 0xFC0))
				return true;
		}
		return false;
	}

	void RegionTier::NoteProgram(const void* program, s32 off)
	{
		if (!program)
			return;
		for (const auto& p : progs_)
			if (p.first == program)
				return;
		progs_.push_back({program, off});
	}

	void RegionTier::BailCounts(u64& entry, u64& loopHead) const
	{
		entry = loopHead = 0;
		for (const auto& p : progs_)
		{
			const u64* c = reinterpret_cast<const u64*>(static_cast<const u8*>(p.first) + p.second);
			entry += c[0];
			loopHead += c[1];
		}
	}

	bool RegionTier::Decline(const std::string& why, std::string* out)
	{
		declined_[why]++;
		if (out)
			*out = why;
		return false;
	}

	bool RegionTier::OnCompile(const MvuBlockTrace& b, const MvuEmitEnv& env, std::string* why)
	{
		if (b.vuIndex != vu_)
			return false;
		compiles_++;
		if (!an_)
		{
			PipeConfig cfg;
			cfg.vuIndex = vu_;
			cfg.flagHack = env.flagHack;
			cfg.xgkickHack = env.xgkickHack;
			cfg.ibitHack = env.ibitHack;
			an_ = std::make_unique<PipeAnalyzer>(micro_, cfg);
		}
		PipeState st;
		std::memcpy(st.bytes, b.entryState, 96);
		BlockResult br = an_->Analyze(b.startPC, st);
		MvuBlockTrace ours;
		br.ToTrace(ours, vu_);
        const auto differences = CompareBlockTraces(b, ours);
        if (!differences.empty())
            return Decline("timing port disagrees: " + differences.front(), why);
		if (env.vuIndex != 1)
			return Decline("VU0", why);
		if (env.clampExact)
			return Decline("clamp mode 4", why);
		if (env.xgkickHack || env.ibitHack || env.overflowHack || env.addSubHack || env.vuSyncHack)
			return Decline("gamefix", why);
		if (!env.searchBlock || !env.bailTarget || !env.emitJumpTail)
			return Decline("no region support in microVU", why);
		if (maxRegions >= 0 && static_cast<s32>(regions_) >= maxRegions)
			return Decline("bisect", why);

		LowerEnv le;
		le.vuIndex = env.vuIndex;
		le.offDivFlag = env.offDivFlag;
		le.offVIbackup = env.offVIbackup;
		le.offVIxgkick = env.offVIxgkick;
		le.offBranch = env.offBranch;
		le.offNeonBackup = env.offNeonBackup;
		le.xgkickFn = env.xgkickFn;
		le.vifTop = env.vifTop;
		le.vifItop = env.vifItop;
		le.clampOverflow = env.clampOverflow;
		le.clampExtra = env.clampExtra;
		le.clampSign = env.clampSign;
		le.softwareFlush = env.softwareFlush;
		le.schedule = schedule;
		le.vuMemPinned = env.vuMemPinned;
		le.vuMemTwice = env.vuMemTwice;
		if (dropSticky)
		{
			// (counted whatever the flag hack is)
			const bool readsSticky = ImageReadsSticky();
			if (readsSticky)
				stickyReaderImages_++;
			else
			{
				// Applies with the flag hack on or off. With it off microVU's sticky bits are
				// exact, so the final STATUS of a program loses them here. The live tier's
				// tripwire (microVU_VuAot-arm64.inl) turns `dropSticky` off for the rest of the
				// session when a reader of those bits turns up.
				le.dropSticky = true;
				le.dropStickyMutation = dropStickyMutation;
				stickyDropped_++;
			}
		}
		RegionBuilder rb(*this, env, le);
		return rb.Run(br, why);
	}
} // namespace vuaot
