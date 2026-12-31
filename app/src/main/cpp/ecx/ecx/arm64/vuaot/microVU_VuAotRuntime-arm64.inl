// SPDX-FileCopyrightText: 2026 EmuCoreX contributors
// SPDX-License-Identifier: GPL-3.0+
// Kept in microVU's translation unit so baseline compilation remains on its owner.
#include "arm64/vuaot/VuAotRegion.h"
#include "arm64/vuaot/VuAotTier.h"
#include "arm64/vuaot/VuAotBackground.h"
#include "arm64/vuaot/VuAotOaknut.h"
#include "arm64/vuaot/VuAotLive.h"
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
#include "arm64/vuaot/VuAotSpanDump.h"
#endif
#include "common/ScopedGuard.h"
#include <atomic>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "microVU_VuAotTripwire-arm64.inl"

namespace mvu_aot
{
	namespace
	{
		using namespace vuaot;
		struct BuildJob;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		struct CompileObservation;
#endif
		struct Node
		{
			PipeState key{}; // Bail records expose this exact 96-byte pipeline prefix.
			u32 pc = 0;
			u32 codeOffset = 0;
			void* privateEntry = nullptr;
			void* baseline = nullptr;
			microBlock* baselineBlock = nullptr;
			void* entry = nullptr;
			void* inner = nullptr; // behind the entry, for code that has the region's registers already
			void* bailBridge = nullptr;
			PipeState jumpEnd{};
			BuildJob* job = nullptr;
		};
		struct Site
		{
			u32 pc = 0;
			PipeState key{};
			Node* jump = nullptr;
			vuaot::ir::EndInfo end;
			void* target = nullptr;
		};
		struct ProgramCounters
		{
			u64 bail[2]{};
		};
		struct BuildJob final : bg::Job
		{
			std::array<u8, 0x4000> micro{};
			std::array<u8, 0x1000> read{};
			MvuBlockTrace trace;
			MvuEmitEnv env;
			EcxConfig::CpuOptions cpu;
			EcxConfig::GamefixOptions fixes;
			EcxConfig::SpeedhackOptions speed;
			microProgram* program = nullptr;
			u64 generation = 0;
			u64 readyOrder = 0;
			ProgramCounters counters;
			std::vector<std::unique_ptr<Node>> nodes;
			std::vector<Site> sites;
			std::vector<std::pair<u32, u32>> ranges;
			std::vector<u8> code;
			std::vector<bg::Fixup> fixups;
			std::string error;
			bool accepted = false, body = false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			u32 publishedCodegenModes = 0;
			std::shared_ptr<CompileObservation> observation;
#endif
			bool dropAllowed = false, dropped = false;
			bool viaJump = false, retier = false;
			std::shared_ptr<const vuaot::persist::Record> loadedPlan;
			u32 loadedPlanEpoch = 0;
			std::map<u32, std::vector<u32>> jumpTargets;
			bg::CodeSink* sink = nullptr;
			void Run() override;
		};
		thread_local BuildJob* building = nullptr;
		struct Remembered
		{
			MvuBlockTrace trace;
			microBlock* block = nullptr;
		};
		struct AutomaticRoot
		{
			microBlock* block = nullptr;
			u32 pc = 0;
			PipeState key{};
		};
		using RootIdentity = std::pair<u32, std::array<u8, 96>>;
		static u32 SlotHash(const void* pointer)
		{
			return static_cast<u32>((reinterpret_cast<uintptr_t>(pointer) >> 2) * 0x9E3779B97F4A7C15ull >> 32);
		}
		struct Program
		{
			u32 runs = 0;
			u32 jumpRuns = 0, tiers = 0, targetCount = 0, emptyChecks = 0;
			u32 runsAtTier = 0, checkBucket = 0;
			u64 missesSeen = 0;
			bool settled = false;
			bool sidecarTried = false;
			std::deque<vuaot::persist::Record> savedPlans;
			std::map<u32, std::vector<u32>> jumpTargets;
			std::vector<Remembered> traces;
			std::unordered_map<microBlock*, size_t> traceIndex;
			std::deque<AutomaticRoot> automaticRoots;
			std::unordered_set<microBlock*> queuedRoots, coveredRoots;
			std::set<RootIdentity> queuedRootKeys, coveredRootKeys;
			bool rootsSeeded = false;
			u64 rootEpoch = 0;
			enum class FastEntryKind : u8 { None = 0, Native = 1, QuietCold = 2, QuietDeclined = 3 };
			struct FastEntry
			{
				void* entry = nullptr;
				BuildJob* job = nullptr; // retained by Program.jobs until Reset (Native only)
				u64 generation = 0;
				u64 fastEpoch = 0;
				u64 rootEpoch = 0;
				u32 planEpoch = 0;
				u32 codegenModes = 0;
				FastEntryKind kind = FastEntryKind::None;
				bool viaJump = false;
			};
			// Sets of two, picked by the entry: programs with many entries kept evicting each other from four slots
			static constexpr size_t kFastEntrySets = 8;
			std::array<std::array<FastEntry, 2>, kFastEntrySets> fastEntries{};
			std::array<FastEntry, 2>& FastEntrySet(const void* entry)
			{
				return fastEntries[SlotHash(entry) % kFastEntrySets];
			}
			EcxConfig::CpuOptions quietCpu{};
			EcxConfig::GamefixOptions quietFixes{};
			EcxConfig::SpeedhackOptions quietSpeed{};
			bool saveDirty = false;
			u32 publishRuns = 0, saveAttemptRuns = 0, planEpoch = 0;
			std::vector<std::shared_ptr<BuildJob>> jobs;
			std::unordered_set<void*> entries;
			std::shared_ptr<BuildJob> pending;
			std::vector<std::shared_ptr<BuildJob>> ready;
			std::vector<vuaot::persist::DeclinedRoot> declined;
            bool IsDeclined(u32 pc, const void* key) const
            {
                return std::any_of(declined.begin(), declined.end(), [&](const auto& root) {
                    return root.pc == pc && std::memcmp(root.key.data(), key, 96) == 0;
                });
            }
            void NoteDeclined(const MvuBlockTrace& trace)
            {
                if (IsDeclined(trace.startPC, trace.entryState) || declined.size() >= vuaot::persist::kMaxDeclinedRoots)
                    return;
                vuaot::persist::DeclinedRoot root;
                root.pc = trace.startPC;
                std::memcpy(root.key.data(), trace.entryState, 96);
                declined.push_back(root);
				MarkSavedDirty();
            }
			void MarkSavedDirty()
			{
				saveDirty = true;
				publishRuns = runs + jumpRuns;
			}
		};
		struct StaticBranch
		{
			microProgram* owner = nullptr;
			u32* site = nullptr;
			void* privateTarget = nullptr;
			void* liveTarget = nullptr;
			u32 originalWord = 0;
			u64 generation = 0;
		};
		struct NativeBinding
		{
			void* native = nullptr;
			void* baseline = nullptr;
			BuildJob* job = nullptr; // retained by Program.jobs through Reset
		};
		struct Runtime
		{
			bg::Worker worker;
			std::unordered_map<microProgram*, Program> programs;
			std::unordered_map<microBlock*, void*> original;
			std::vector<StaticBranch> staticBranches, pendingStaticBranches;
			std::unordered_map<void*, size_t> staticSiteIndex;
			std::unordered_map<void*, std::vector<size_t>> inboundBranches;
			std::unordered_map<const void*, NativeBinding> privateForNative;
			std::unordered_map<void*, NativeBinding> nativeForPrivate;
			std::unordered_map<void*, void*> innerForEntry;
			u64 generation = 1;
			static constexpr size_t kProgramCacheSlots = 1024; // games run a few hundred programs in a frame
			struct ProgramCacheSlot
			{
				microProgram* owner = nullptr;
				Program* program = nullptr; // map values survive rehash; cleared before Reset frees
				u64 generation = 0;
			};
			std::array<ProgramCacheSlot, kProgramCacheSlots> programCache{};
			u64 fastDispatchEpoch = 1;
			u64 lastSummaryDispatch = 0;
			u64 jumpMisses = 0;
			u64 readyBytes = 0, readySerial = 0;
			u32 readyJobs = 0;
			Stats stats;
		#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
			BuildJob* lastPublishedForTest = nullptr; // Program.jobs owns it until Reset.
			u8* lastPublishedBaseForTest = nullptr;
			size_t lastPublishedBytesForTest = 0;
			size_t lastPublishedCodeBytesForTest = 0;
			u32 lastPublishedOrdinalForTest = 0;
		#endif
		};
		Runtime& runtime = *new Runtime(); // Generated entries outlive static destructor ordering.
		std::atomic<u64> regionCount{0};

		// Where a JR of a region goes: from region to region without microVU's registers in between. A cell holds for the program that
		// is live at the target now, as those of microJumpCache do; a target microVU has no region for leads to the way through those.
		struct JumpCells
		{
			struct Cell
			{
				u64 key;
				void* to;
			};
			static constexpr u32 kCells = 16, kMaxFills = 4096;
			Cell cell[kCells];
			Node* node;
			void* outside;
			u32 fills;
			static u64 Key(const void* program, u32 pc) { return reinterpret_cast<u64>(program) ^ (static_cast<u64>(pc) << 49); }
			void Clear()
			{
				for (Cell& c : cell)
					c = {~0ull, nullptr};
				fills = 0;
			}
		};
		// Where a program starts, when all that TryFastDispatch asks has been answered: the same program at the same address, with
		// nothing in the pipeline. What may have changed since is looked at again, but without a search for anything.
		struct StartCell
		{
			const microProgram* owner;
			void* entry;
			const microBlock* block; // has the entry now, unless a region was made for it
			Program* program;
			u64 epoch, rootEpoch; // the epoch before the pointers: they are gone after a reset
			u32 planEpoch, pc;
		};
		alignas(64) StartCell s_starts[512];
		// The configuration the cells were filled under, byte by byte: a difference in the padding costs a search, no more.
		struct StartConfig
		{
			static constexpr size_t kCpu = sizeof(EcxConfig::CpuOptions), kSpeed = sizeof(EcxConfig::SpeedhackOptions), kFixes = sizeof(EcxConfig::GamefixOptions);
			u8 bytes[kCpu + kSpeed + kFixes];
			template <size_t N>
			static __fi u64 Differs(const void* a, const void* b)
			{
				const u8* const x = static_cast<const u8*>(a);
				const u8* const y = static_cast<const u8*>(b);
				u64 all = 0;
				size_t at = 0;
				for (; at + 8 <= N; at += 8)
				{
					u64 l, r;
					std::memcpy(&l, x + at, 8);
					std::memcpy(&r, y + at, 8);
					all |= l ^ r;
				}
				for (; at < N; at += 4)
				{
					static_assert(N % 4 == 0);
					u32 l, r;
					std::memcpy(&l, x + at, 4);
					std::memcpy(&r, y + at, 4);
					all |= l ^ r;
				}
				return all;
			}
			__fi bool Holds() const
			{
				return !(Differs<kCpu>(bytes, &EmuConfig.Cpu) | Differs<kSpeed>(bytes + kCpu, &EmuConfig.Speedhacks) |
					Differs<kFixes>(bytes + kCpu + kSpeed, &EmuConfig.Gamefixes));
			}
			void Take()
			{
				std::memcpy(bytes, &EmuConfig.Cpu, kCpu);
				std::memcpy(bytes + kCpu, &EmuConfig.Speedhacks, kSpeed);
				std::memcpy(bytes + kCpu + kSpeed, &EmuConfig.Gamefixes, kFixes);
			}
		};
		StartConfig s_startConfig;
		const Program::FastEntry* s_lastFast = nullptr; // what the last dispatch found without a search, if it did
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		// Test only: 1: the program is not looked at, 2: the address, 3: the pipeline, 4: whether the block has another entry now,
		// 5: the configuration, 6: whether something waits to be done for the program, 7: the counts of its runs, -1: no cells
		int s_startMutation = 0;
		bool s_startCheck = false; // every hit is compared with what the long way finds, which then runs
		u64 s_startHits = 0, s_startWrong = 0, s_startEvicted = 0;
#else
		constexpr int s_startMutation = 0;
#endif
		static StartCell& StartCellFor(const microProgram* owner, u32 pc)
		{
			return s_starts[(SlotHash(s_startMutation == 1 ? nullptr : owner) ^ (pc >> 3)) % std::size(s_starts)];
		}
		alignas(64) JumpCells s_jumpCells[2048];
		u32 s_jumpCellsUsed = 0;
		u64 s_jumpCellFills = 0;
		int s_endMutation = 0; // test only: the state is cleared always, the other Q, P, status, MAC, CLIP, the end is not told
		int s_jumpMutation = 0; // test only: 1: the program at the target is not looked at, 2: nor which of the targets it is, -1: no cells
		void ClearJumpCells()
		{
			for (u32 i = 0; i < s_jumpCellsUsed; ++i)
				s_jumpCells[i].Clear();
		}
		bool forceSync = false;
		u32 tierUpRuns = 200;
		u32 jumpTierUpRuns = 32;
		constexpr u64 kReadyCodeBytes = 64ull << 20;
		constexpr u32 kReadyJobs = 256, kReadyProgramJobs = 8;
		u64 readyByteLimit = kReadyCodeBytes;
		u32 readyJobLimit = kReadyJobs, readyProgramLimit = kReadyProgramJobs;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		bool holdReadyPublication = false;
		bool relinkJumpCachesForTest = true;
		u64 entryCount = 0;
		u64 nativeEndCount = 0;
		std::array<u64, 0x800> inlineBodyEntries{};
		std::array<u64, 0x800> nativeRegionEntries{};
		bool countEntries = false;
        bool manualEntryCount = false;
#if defined(__ANDROID__) && !defined(NDEBUG)
        bool logStats = false;
        u32 statsPoll = 0;
        std::chrono::steady_clock::time_point nextStats{};
#endif
#endif
		thread_local bool resolving = false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        RootIdentity CanonicalRootIdentity(u32 pc,const void* key);
        bool SameKey(const PipeState& a,const u8* raw,bool flagHack);
        bool ImageMatches(const BuildJob& job,const microVU& mvu);
        bool OwnerMatches(const BuildJob& job);
        bool OwnerImageMatches(const BuildJob& job,const microVU& mvu);
        #include "microVU_VuAotObserve-arm64.inl"
#endif
		__fi void ReadyStat(u64 Stats::*counter)
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			++(runtime.stats.*counter);
#else
			(void)counter;
#endif
		}
		RootIdentity CanonicalRootIdentity(u32 pc, const void* key)
		{
			microRegInfo state;
			std::memcpy(&state, key, sizeof(state));
			// Internal edges may carry an active branch-delay backup even
			// when VI's ordinary latency is zero. Only external entry lookup
			// may discard a stale backup label; root identity preserves it.
			state.flagInfo = mVUcanonicalFlagInfo(state);
			RootIdentity identity;
			identity.first = pc;
			std::memcpy(identity.second.data(), &state, sizeof(state));
			return identity;
		}
		void QueueAutomaticRoot(Program& program, microBlock* block, u32 pc, const void* key)
		{
			const auto identity = CanonicalRootIdentity(pc, key);
			if (!block || program.coveredRoots.count(block) || program.coveredRootKeys.count(identity) ||
				!program.queuedRoots.insert(block).second || !program.queuedRootKeys.insert(identity).second)
				return;
			AutomaticRoot root;
			root.block = block; root.pc = pc;
			std::memcpy(root.key.bytes, identity.second.data(), sizeof(root.key.bytes));
			program.automaticRoots.push_back(root);
			++program.rootEpoch;
		}
		void SeedAutomaticRoots(Program& program)
		{
			if (program.rootsSeeded) return;
			program.rootsSeeded = true;
			++program.rootEpoch;
			for (size_t i = 0; i < program.traces.size(); ++i)
			{
				const auto& remembered = program.traces[i];
				program.traceIndex[remembered.block] = i;
				QueueAutomaticRoot(program, remembered.block, remembered.trace.startPC, remembered.trace.entryState);
			}
		}
        static void InvalidateFastDispatch()
        {
            for (auto& slot : runtime.programCache)
                slot = {};
            ++runtime.fastDispatchEpoch;
        }
        static Program* LookupCachedProgram(microProgram* owner)
        {
            const auto& slot = runtime.programCache[SlotHash(owner) % Runtime::kProgramCacheSlots];
            return slot.owner == owner && slot.generation == runtime.generation ? slot.program : nullptr;
        }
        static void RecordCachedProgram(microProgram* owner, Program* program)
        {
            runtime.programCache[SlotHash(owner) % Runtime::kProgramCacheSlots] = {owner, program, runtime.generation};
        }
        static void RecordFastEntry(Program& program, const Program::FastEntry& fe)
        {
            // The first slot holds the entry recorded last
            auto& set = program.FastEntrySet(fe.entry);
            if (set[0].entry != fe.entry)
                set[1] = set[0];
            set[0] = fe;
        }
        static void LogReleaseSummary(const char* reason)
        {
            u64 bails = 0;
            for (const auto& [program, state] : runtime.programs)
                for (const auto& job : state.jobs)
                    bails += job->counters.bail[0] + job->counters.bail[1];
            const Stats st = runtime.stats;
            const u64 total_disp = st.dispatchFastEntries + st.dispatchSlowKeys;
            const double fast_pct = total_disp ? (100.0 * static_cast<double>(st.dispatchFastEntries) / static_cast<double>(total_disp)) : 0.0;
            __android_log_print(ANDROID_LOG_INFO, "EmuCoreX",
                "VU1_AOT_SUMMARY reason=%s gen=%llu programs=%zu regions=%llu dispatches=%llu fast=%llu slow=%llu fast_pct=%.1f bodies=%llu retiers=%llu saved=%llu plans=%llu declines=%llu/%llu/%llu/%llu bails=%llu",
                reason,
                static_cast<unsigned long long>(runtime.generation),
                runtime.programs.size(),
                static_cast<unsigned long long>(regionCount.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(st.dispatches),
                static_cast<unsigned long long>(st.dispatchFastEntries),
                static_cast<unsigned long long>(st.dispatchSlowKeys),
                fast_pct,
                static_cast<unsigned long long>(st.bodyBlocks),
                static_cast<unsigned long long>(st.retiers),
                static_cast<unsigned long long>(st.savedRecords),
                static_cast<unsigned long long>(st.savedPlanJobs),
                static_cast<unsigned long long>(st.singleDeclines),
                static_cast<unsigned long long>(st.timingDeclines),
                static_cast<unsigned long long>(st.unsupportedDeclines),
                static_cast<unsigned long long>(st.publishRejects),
                static_cast<unsigned long long>(bails));
        }
        void LogStats()
        {
            if (const u64 d = runtime.stats.dispatches; d > 0 && (d & 0x3FFFFu) == 0 && d != runtime.lastSummaryDispatch)
            {
                runtime.lastSummaryDispatch = d;
                LogReleaseSummary("periodic");
            }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && !defined(NDEBUG)
            if (!logStats || (++statsPoll & 255)) return;
            const auto now=std::chrono::steady_clock::now();
            if(now<nextStats) return;
            nextStats=now+std::chrono::seconds(1);
            u64 pending=0, bails=0, declines=0;
            for(const auto& [program,state]:runtime.programs)
            {
                pending+=state.pending!=nullptr; declines+=state.declined.size();
                for(const auto& job:state.jobs) bails+=job->counters.bail[0]+job->counters.bail[1];
            }
            const auto st=GetStats();
            __android_log_print(ANDROID_LOG_INFO,"EmuCoreX",
                "AOT_STATS regions=%llu entries=%llu ends=%llu dispatch=%llu jr=%llu jr_tiers=%llu targets=%llu cross=%llu retiers=%llu pending=%llu bails=%llu declines=%llu saved=%llu plans=%llu decline_single=%llu decline_timing=%llu decline_other=%llu publish_reject=%llu bodies=%llu jr_resolve=%llu sticky_drop=%llu sticky_trip=%llu sticky_rebuild=%llu",
                (unsigned long long)regionCount.load(),(unsigned long long)entryCount,(unsigned long long)nativeEndCount,
                (unsigned long long)st.dispatches,(unsigned long long)st.jumpEntries,(unsigned long long)st.jumpTierUps,
                (unsigned long long)st.targetsRecorded,(unsigned long long)st.crossProgramTargets,(unsigned long long)st.retiers,
                (unsigned long long)pending,(unsigned long long)bails,(unsigned long long)declines,
                (unsigned long long)st.savedRecords,(unsigned long long)st.savedPlanJobs,
                (unsigned long long)st.singleDeclines,(unsigned long long)st.timingDeclines,
                (unsigned long long)st.unsupportedDeclines,(unsigned long long)st.publishRejects,
                (unsigned long long)st.bodyBlocks,(unsigned long long)st.jumpResolverCalls,
                (unsigned long long)st.stickyDropped,(unsigned long long)st.stickyTrips,
                (unsigned long long)st.stickyResets);
#endif
        }

        void NoteDecline(const BuildJob& job)
        {
            if(job.accepted) ++runtime.stats.publishRejects;
            else if(job.error=="single block, no loop") ++runtime.stats.singleDeclines;
            else if(job.error.find("timing port disagrees")==0) ++runtime.stats.timingDeclines;
            else ++runtime.stats.unsupportedDeclines;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && !defined(NDEBUG)
            const u64 count=runtime.stats.timingDeclines+runtime.stats.unsupportedDeclines+runtime.stats.publishRejects;
            if(logStats && count && count<=16 && job.error!="single block, no loop")
                __android_log_print(ANDROID_LOG_INFO,"EmuCoreX","AOT_DECLINE pc=%04x accepted=%u reason=%s",
                    job.trace.startPC,job.accepted,job.error.c_str());
#endif
        }
		u32 HarvestTargets(microProgram& prog, Program& state)
		{
			u32 added = 0;
			for (u32 slot = 0; slot < mProgSizeHalf; ++slot)
			{
				const auto* manager = prog.block[slot];
				if (!manager)
					continue;
				for (auto* head : {manager->getQBlockList(), manager->getFBlockList()})
					for (auto* link = head; link; link = link->next)
					{
						const auto* cache = link->block.jumpCache;
						if (!cache)
							continue;
						auto& targets = state.jumpTargets[slot * 8];
						for (u32 target = 0; target < mProgSizeHalf; ++target)
						{
							if (cache[target].prog != &prog)
							{
								runtime.stats.crossProgramTargets += cache[target].prog != nullptr;
								continue;
							}
							const u32 pc = target * 8;
							const auto at = std::lower_bound(targets.begin(), targets.end(), pc);
							if ((at != targets.end() && *at == pc) || targets.size() >= live::kMaxTargetsPerJump ||
								state.targetCount >= live::kMaxTargetsPerProgram)
								continue;
							targets.insert(at, pc);
							++state.targetCount;
							++added;
						}
					}
			}
			for (auto it = state.jumpTargets.begin(); it != state.jumpTargets.end();)
				it = it->second.empty() ? state.jumpTargets.erase(it) : std::next(it);
			runtime.stats.targetsRecorded += added;
			if (added) state.MarkSavedDirty();
			return added;
		}

		bool SameKey(const PipeState& a, const u8* raw, bool flagHack)
		{
			PipeState b;
			std::memcpy(b.bytes, raw, 96);
			if (a.needExactMatch || b.needExactMatch)
				return std::memcmp(a.bytes, b.bytes, 96) == 0;
			const u64 mask = flagHack ? ~u64(0x0c04) : ~u64(0);
			return (a.quick64[0] & mask) == (b.quick64[0] & mask) && a.vi15 == b.vi15 && a.vi15v == b.vi15v;
		}
		void* FindNode(u32, u32 pc, const u8* key)
		{
			for (auto& n : building->nodes)
				if (n->pc == pc && SameKey(n->key, key, building->env.flagHack))
					return n.get();
			return nullptr;
		}
		void* AddNode(u32, u32 pc, const u8* key)
		{
			auto n = std::make_unique<Node>();
			n->pc = pc;
			std::memcpy(n->key.bytes, key, 96);
			n->job = building;
			Node* ptr = n.get();
			building->nodes.push_back(std::move(n));
			return ptr;
		}
		void SetEntry(void* p, void* entry)
		{
			auto* n = static_cast<Node*>(p);
			n->privateEntry = entry;
			n->codeOffset = static_cast<u32>(static_cast<u8*>(entry) - building->sink->Base());
		}
		void* GetEntry(void* p) { return static_cast<Node*>(p)->privateEntry; }
		void* FetchExit(u32, u32 pc, const u8* key)
		{
			Site site;
			site.pc = pc;
			std::memcpy(site.key.bytes, key, 96);
			building->sites.push_back(site);
			return const_cast<void*>(building->sink->Placeholder(static_cast<u32>(building->sites.size() - 1)));
		}
		void NoteRange(u32, u32 start, u32 end) { building->ranges.emplace_back(start, end); }
		void NoteData(const u8* at, u64 value) { building->sink->NoteData64(at, value); }
		void EmitJump(u32, void* p, const u8* end)
		{
			auto* n = static_cast<Node*>(p);
			std::memcpy(n->jumpEnd.bytes, end, 96);
			Site site;
			site.jump = n;
			building->sites.push_back(site);
			vuaot::armEmitJmp(building->sink->Placeholder(static_cast<u32>(building->sites.size() - 1)));
		}
		void* BailTarget(u32, u8* record)
		{
			Node* n;
			std::memcpy(&n, record + 8, sizeof(n));
			void* target = n->bailBridge;
			return target; // Published records are seeded while the code cache is writable.
		}
		void EmitEnd(u32, void*, const vuaot::ir::EndInfo& end)
		{
			Site site;
			site.end = end;
			building->sites.push_back(site);
			vuaot::armEmitJmp(building->sink->Placeholder(static_cast<u32>(building->sites.size() - 1)));
		}
        bool LowerBody(BuildJob& job)
        {
            auto& env = job.env;
            BodyTier tier(1, job.micro.data());
            tier.schedule = true;
            tier.remapAtLeave = true;
            tier.regionEnds = true;
            a64::Label bail;
            vuaot::armAsm->Ldr(a64::w8, a64::MemOperand(a64::x24, env.offCycles));
            vuaot::armAsm->Cmp(a64::w8, job.trace.cycles);
            vuaot::armAsm->B(&bail, a64::lt);
            vuaot::armAsm->Sub(a64::w8, a64::w8, job.trace.cycles);
            vuaot::armAsm->Str(a64::w8, a64::MemOperand(a64::x24, env.offCycles));
            vuaot::armAsm->Ldp(a64::q26, a64::q25,
                a64::MemOperand(a64::x25, offsetof(vuaot::mVU_Globals, minvals)));
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            const u8* const observedBody=armGetCurrentCodePointer();
#endif
            if (!tier.TryLower(job.trace, env, &job.error))
                return false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            observe::NoteBody(job.trace.startPC,job.trace.entryState,observedBody,
                static_cast<u32>(armGetCurrentCodePointer()-observedBody));
#endif
            const auto& br = tier.Block();
            const auto link = [&](u32 pc) { vuaot::armEmitJmp(FetchExit(1, pc, br.end.bytes)); };
            switch (br.endKind)
            {
                case BlockEnd::EBit:
                    if (!tier.End().valid) { job.error = "body end metadata absent"; return false; }
                    EmitEnd(1, env.rootBlock, tier.End());
                    break;
                case BlockEnd::Branch:
                    link(br.takenPC);
                    break;
                case BlockEnd::CondBranch:
                {
                    a64::Label taken;
                    vuaot::armAsm->Ldr(a64::w8, a64::MemOperand(a64::x24, env.offBranch));
                    vuaot::armAsm->Cmn(a64::wzr, a64::Operand(a64::w8, a64::LSL, 16));
                    const auto condition = br.branchKind == 3 ? a64::eq : br.branchKind == 4 ? a64::ge :
                        br.branchKind == 5 ? a64::gt : br.branchKind == 6 ? a64::le : br.branchKind == 7 ? a64::lt : a64::ne;
                    vuaot::armAsm->B(&taken, condition);
                    link(br.fallPC);
                    vuaot::armAsm->Bind(&taken);
                    link(br.takenPC);
                    break;
                }
                case BlockEnd::Jump:
                    EmitJump(1, env.rootBlock, br.end.bytes);
                    break;
                default:
                    job.error = "unsupported body boundary";
                    return false;
            }
            vuaot::armAsm->Bind(&bail);
            vuaot::armMoveAddressToReg(a64::x9, &job.counters);
            vuaot::armAsm->Ldr(a64::x10, a64::MemOperand(a64::x9));
            vuaot::armAsm->Add(a64::x10, a64::x10, 1);
            vuaot::armAsm->Str(a64::x10, a64::MemOperand(a64::x9));
            vuaot::armEmitJmp(FetchExit(1, job.trace.startPC, job.trace.entryState));
            job.body = true;
            return true;
        }
		void BuildJob::Run()
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            CompileObservationScope observedScope(observation.get());
#endif
			bg::CodeSink buffer;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(observation)observation->base=buffer.Base();
#endif
			sink = &buffer;
			building = this;
			try
			{
				buffer.Begin();
				env.searchBlock = FindNode;
				env.addBlock = AddNode;
				env.setBlockEntry = SetEntry;
				env.blockEntry = GetEntry;
				env.fetchBlock = FetchExit;
				env.addRange = NoteRange;
				env.emitJumpTail = EmitJump;
				env.bailTarget = BailTarget;
				env.noteDataWord = NoteData;
				env.program = &counters;
				env.offProgBails = 0;
				env.rootBlock = AddNode(1, trace.startPC, trace.entryState);
				SetEntry(env.rootBlock, buffer.Base());
				RegionTier tier(1, micro.data());
				sticky::Observe(micro.data(), live::TripCause::Job);
                tier.dropSticky = dropAllowed && !sticky::state.tripped.load(std::memory_order_acquire);
				tier.schedule = true;
				tier.emitEndTail = EmitEnd;
				tier.jumpTargets = jumpTargets;
				g_pipeReadMask = read.data();
				accepted = tier.OnCompile(trace, env, &error);
                dropped = accepted && tier.StickyDropped() != 0;
                if (!accepted && buffer.failed.empty())
                {
                    // Region analysis can register tentative nodes. Discard all
                    // of them before producing the independent framed body.
                    buffer.End();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                    ClearCompileBodies(observation.get());
#endif
                    nodes.clear(); sites.clear(); ranges.clear(); read.fill(0);
                    buffer.Begin();
                    env.rootBlock = AddNode(1, trace.startPC, trace.entryState);
                    SetEntry(env.rootBlock, buffer.Base());
                    accepted = LowerBody(*this);
                }
				g_pipeReadMask = nullptr;
				const u32 size = buffer.End();
				if (!buffer.failed.empty())
				{
					accepted = false;
					error = buffer.failed;
				}
				if (accepted)
				{
					code.assign(buffer.Base(), buffer.Base() + size);
					fixups = std::move(buffer.fixups);
				}
			}
			catch (const std::exception& ex)
			{
				error = ex.what();
				accepted = false;
				g_pipeReadMask = nullptr;
				if (vuaot::armAsm)
					buffer.End();
			}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(observation){observation->accepted=accepted;observation->codeBytes=static_cast<u32>(code.size());}
#endif
			building = nullptr;
			sink = nullptr; // The 16 MB temporary dies here, never in the program cache.
		}
		void EntryAbi(microVU& mvu)
		{
			using namespace oak::util;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			if (forceSync || countEntries)
			{
				oakMoveAddressToReg(X9, &entryCount);
				oakAsm->LDR(X10, X9, oak::POffset<15, 3>(0));
				oakAsm->ADD(X10, X10, 1);
				oakAsm->STR(X10, X9, oak::POffset<15, 3>(0));
			}
#endif
			oakAsm->MOV(W20, W3);
			oakAsm->MOV(W21, W12);
			oakAsm->MOV(W22, W13);
			oakAsm->MOV(W23, W14);
			oakAsm->MOV(oakQRegister(28).B16(), oakQRegister(15).B16());
			oakAsm->MOV(X29, X25);
			oakMoveAddressToReg(X19, &mvu.regs());
			oakMoveAddressToReg(X24, &mvu.macFlag[0]);
			oakMoveAddressToReg(X25, &vuaot::mVUglob);
		}
		void ExitAbi()
		{
			using namespace oak::util;
			oakAsm->MOV(W3, W20);
			oakAsm->MOV(W12, W21);
			oakAsm->MOV(W13, W22);
			oakAsm->MOV(W14, W23);
			oakAsm->MOV(oakQRegister(15).B16(), oakQRegister(28).B16());
			oakAsm->MOV(X25, X29);
			oakMoveAddressToReg(OAK_XVUCLAMP, &g_cpuRegistersPack.mVUglob);
			oakMoveAddressToReg(X27, &g_cpuRegistersPack);
			oakMoveAddressToReg(X28, &g_vuRegistersPack);
		}
		// The end of a program, all of whose registers the region has stored: what microVU's end does
		// (mVUBranchClearLpState, mVUSavePQRegs, mVUSaveFlagRegs, the TPC, the E bit), from the region's registers.
		// Nothing else is needed after it: the dispatcher restores what its caller had.
		void EndProgram(microVU& mvu, const vuaot::ir::EndInfo& end, const void* leave = nullptr)
		{
			using namespace oak::util;
			const auto reg = [](size_t offset) { return OakMemOperand{X19, static_cast<s64>(offset)}; };
			const auto vi = [&](u32 index) { return reg(offsetof(VURegs, VI) + index * sizeof(REG_VI)); };

			// The state of the pipeline, unless the dispatcher has to look at it.
			oak::Label kept;
			static_assert(sizeof(microRegInfo) == 96);
			oakMoveAddressToReg(X9, &mvu.prog.lpState);
			oakLoad32(W10, {X9, static_cast<s64>(offsetof(microProgManager, cleared)) - static_cast<s64>(offsetof(microProgManager, lpState))});
			if (s_endMutation != 1)
				oakAsm->CBNZ(W10, kept);
			oakAsm->MOVI(Q0.B16(), 0);
			for (int offset = 0; offset < 96; offset += 32)
				oakAsm->STP(Q0, Q0, X9, oak::SOffset<11, 4>(offset));
			oakAsm->l(kept);

			// Q and P, and what is still on its way to them.
			const auto lane = [&](size_t offset, int from) {
				if (from)
					oakAsm->MOV(S0, Q28.Selem()[from]);
				oakStoreScalar32(from ? S0 : S28, reg(offset));
			};
			const int q = end.qInst ^ (s_endMutation == 2), p = end.pInst ^ (s_endMutation == 3);
			lane(offsetof(VURegs, VI) + REG_Q * sizeof(REG_VI), q);
			lane(offsetof(VURegs, pending_q), q ^ 1);
			lane(offsetof(VURegs, VI) + REG_P * sizeof(REG_VI), 2 + p);
			lane(offsetof(VURegs, pending_p), 2 + (p ^ 1));

			// The flags: the instances of the end become all four.
			const oak::WReg status(20 + (end.fS ^ (s_endMutation == 4)));
			mVUNormalizeSFLAG_emit_oaknut(W9, status);
			oakLoad16(W10, {X24, (end.fM ^ (s_endMutation == 5)) * 4});
			oakLoad32(W11, {X24, static_cast<s64>(offsetof(microVU, clipFlag) - offsetof(microVU, macFlag)) + (end.fC ^ (s_endMutation == 6)) * 4});
			oakStore32(W9, vi(REG_STATUS_FLAG));
			oakStore32(W10, vi(REG_MAC_FLAG));
			oakStore32(W11, vi(REG_CLIP_FLAG));
			oakAsm->DUP(V0.S4(), W10);
			oakAsm->DUP(V1.S4(), W11);
			oakAsm->DUP(V2.S4(), status);
			oakStore128(Q0, reg(offsetof(VURegs, micro_macflags)));
			oakStore128(Q1, reg(offsetof(VURegs, micro_clipflags)));
			oakStore128(Q2, reg(offsetof(VURegs, micro_statusflags)));

			oakAsm->MOV(W9, end.tpc);
			oakStore32(W9, vi(REG_TPC));
			if (THREAD_VU1)
			{
				// VU_Thread::NoteVUEnd
				oakMoveAddressToReg(X9, &vu1Thread.m_ato_ends);
				oakAsm->LDR(X10, X9);
				if (s_endMutation != 7)
					oakAsm->ADD(X10, X10, 1);
				oakAsm->STLR(X10, X9);
			}
			else
			{
				oakMoveAddressToReg(X27, &g_cpuRegistersPack);
				oakMoveAddressToReg(X28, &g_vuRegistersPack);
				mVUBranchAndVu0VpuStat_emit_oaknut(~0x100u);
			}
			oakEmitJmp(leave ? leave : mvu.exitFunct);
		}
		void* ResolveJump(Node* node)
		{
			++runtime.stats.jumpResolverCalls;
			microVU& mvu = microVU1;
			const u32 target = mvu.branch & 0x3ff8;
			// Reuse the baseline cache's program-identity guard and its slow-path
			// counting. In particular, cross-program JR must update start_pc.
			if (node->baselineBlock && node->baselineBlock->jumpCache)
				return mVUcompileJIT<1>(target, reinterpret_cast<uptr>(node->baselineBlock));
			mvu.regs().start_pc = target;
			OnJumpMiss(mvu);
			void* result = mVUsearchProg<1>(target, reinterpret_cast<uptr>(node->jumpEnd.bytes));
			return AfterJump(mvu, target, node->jumpEnd.bytes, result);
		}
		void* ResolveJumpCell(JumpCells* cells)
		{
			void* const entry = ResolveJump(cells->node); // (may publish a region, which clears the cells)
			const u32 target = microVU1.branch & 0x3ff8;
			const auto inner = runtime.innerForEntry.find(entry);
			void* const to = inner != runtime.innerForEntry.end() ? inner->second : cells->outside;
			if (const microProgram* program = microVU1.prog.quick[target >> 3].prog)
			{
				JumpCells::Cell& cell = cells->cell[s_jumpMutation == 2 ? 0 : (target >> 3) % JumpCells::kCells];
				cell = {s_jumpMutation == 2 ? 0 : JumpCells::Key(s_jumpMutation == 1 ? nullptr : program, target), to};
				++cells->fills;
				++s_jumpCellFills;
			}
			return to;
		}
		void* Baseline(microVU& mvu, u32 pc, const PipeState& key, microBlock** outBlock = nullptr)
		{
			microRegInfo state;
			std::memcpy(&state, key.bytes, 96);
			state.flagInfo = mVUcanonicalFlagInfo(state);
			// These are internal region/static/budget edges. Do not use the
			// external-entry getter: its stale-VI normalization would discard
			// an active delay-slot backup required by an immediate IBcc.
			pxAssert((pc & 7) == 0 && pc < mvu.microMemSize);
			pc &= mvu.microMemSize - 8;
			auto*& manager = mvu.prog.cur->block[pc >> 3];
			if (!manager) manager = new microBlockManager();
			microBlock* block = manager->search(mvu, &state);
			if (!block)
			{
				mVUcompile(mvu, pc, reinterpret_cast<uptr>(&state));
				block = manager->search(mvu, &state);
			}
			pxAssert(block);
			if (outBlock)
				*outBlock = block;
			auto it = runtime.original.find(block);
			return it == runtime.original.end() ? block->x86ptrStart : it->second;
		}
		bool ValidRuntime(const BuildJob& job, microVU& mvu)
		{
			if (job.dropped)
            {
                sticky::Observe(mvu.regs().Micro, live::TripCause::Job);
                if (sticky::state.tripped.load(std::memory_order_acquire))
                {
                    sticky::state.rejected.fetch_add(1, std::memory_order_relaxed);
                    return false;
                }
            }
            if (job.generation != runtime.generation || !(job.cpu == EmuConfig.Cpu) || !(job.fixes == EmuConfig.Gamefixes) || !(job.speed == EmuConfig.Speedhacks))
				return false;
			return true;
		}
		bool ImageMatches(const BuildJob& job, const microVU& mvu)
		{
			for (u32 i = 0; i < 0x1000; ++i)
				if (job.read[i] && std::memcmp(job.micro.data() + i * 4, mvu.regs().Micro + i * 4, 4))
					return false;
			return true;
		}
		bool OwnerMatches(const BuildJob& job)
		{
			if (!job.program || !job.program->ranges) return false;
			// A partial owner can expand while an old job waits for its image.
			// Already observed required words also describe cached baseline bail
			// targets; they must still agree with this job's immutable snapshot.
			// Unobserved words have no such cached assumption and remain allowed.
			for (const auto& range : *job.program->ranges)
			{
				if (range.start < 0 || range.end <= range.start) continue;
				const u32 first = (static_cast<u32>(range.start) + 3) / 4;
				const u32 last = std::min(static_cast<u32>(range.end), 0x4000u) / 4;
				for (u32 word = first; word < last; ++word)
					if (job.read[word] && std::memcmp(job.micro.data() + word * 4,
						reinterpret_cast<const u8*>(job.program->data) + word * 4, 4))
						return false;
			}
			return true;
		}
		bool OwnerImageMatches(const microProgram* owner, const microVU& mvu)
		{
			if (!owner || !owner->ranges) return false;
			// A body may leave through a cached baseline child it never read.
			// Every already compiled owner range must therefore describe the
			// live image before Baseline can reuse its static or budget targets.
			// Unlike a required-read snapshot conflict, another live overlay is
			// temporary: keep the accepted job until these ranges agree again.
			for (const auto& range : *owner->ranges)
			{
				if (range.start < 0 || range.end <= range.start) continue;
				const u32 first = std::min(static_cast<u32>(range.start), 0x4000u);
				const u32 last = std::min(static_cast<u32>(range.end), 0x4000u);
				if (std::memcmp(reinterpret_cast<const u8*>(owner->data) + first,
					mvu.regs().Micro + first, last - first)) return false;
			}
			return true;
		}
		bool OwnerImageMatches(const BuildJob& job, const microVU& mvu) { return OwnerImageMatches(job.program, mvu); }
		bool Valid(const BuildJob& job, microVU& mvu)
		{
			return ValidRuntime(job, mvu) && OwnerMatches(job) && ImageMatches(job, mvu) && OwnerImageMatches(job, mvu);
		}
		bool StaticBranchWord(const StaticBranch& link, const void* target, u32& word)
		{
			const s64 delta = reinterpret_cast<intptr_t>(target) - reinterpret_cast<intptr_t>(link.site);
			if ((delta & 3) || delta < -(s64(1) << 27) || delta >= (s64(1) << 27)) return false;
			word = 0x14000000u | (static_cast<u32>(delta / 4) & 0x03ffffffu);
			return true;
		}
		bool PatchStaticBranch(StaticBranch& link, const void* target)
		{
			if (link.generation != runtime.generation) return false;
			u32 expected, replacement, current;
			if (!StaticBranchWord(link, link.liveTarget, expected) || !StaticBranchWord(link, target, replacement))
				return false;
			std::memcpy(&current, link.site, sizeof(current));
			if (current != expected || (current & 0xfc000000u) != 0x14000000u) return false;
			if (current != replacement)
			{
				std::memcpy(link.site, &replacement, sizeof(replacement));
				HostSys::FlushInstructionCache(link.site, sizeof(replacement));
			}
			link.liveTarget = const_cast<void*>(target);
			return true;
		}
		void FinishStaticBranches(microVU& mvu)
		{
			if (oakHasBlock() || mvu.index != 1) return;
			auto pending = std::move(runtime.pendingStaticBranches);
			runtime.pendingStaticBranches.clear();
			for (const auto& link : pending)
			{
				if (link.generation != runtime.generation || runtime.staticSiteIndex.count(link.site)) continue;
				const size_t index = runtime.staticBranches.size();
				runtime.staticSiteIndex.emplace(link.site, index);
				runtime.staticBranches.push_back(link);
				runtime.inboundBranches[link.privateTarget].push_back(index);
				const auto found = runtime.nativeForPrivate.find(link.privateTarget);
				if (found != runtime.nativeForPrivate.end() && found->second.job->program == link.owner &&
					Valid(*found->second.job, mvu))
					PatchStaticBranch(runtime.staticBranches[index], found->second.native);
			}
		}
		void BindStaticBranches(microVU& mvu, const std::shared_ptr<BuildJob>& job)
		{
			pxAssert(!oakHasBlock());
			FinishStaticBranches(mvu);
			for (const auto& node : job->nodes)
			{
				NativeBinding binding{node->entry, node->baseline, job.get()};
				runtime.privateForNative[node->entry] = binding;
				runtime.nativeForPrivate[node->baseline] = binding;
				const auto incoming = runtime.inboundBranches.find(node->baseline);
				if (incoming == runtime.inboundBranches.end()) continue;
				for (size_t index : incoming->second)
					if (runtime.staticBranches[index].owner == job->program)
						PatchStaticBranch(runtime.staticBranches[index], node->entry);
			}
		}
		void RestoreStaticBranches()
		{
			for (auto& link : runtime.staticBranches)
			{
				u32 expected, current;
				if (link.generation != runtime.generation || !StaticBranchWord(link, link.liveTarget, expected)) continue;
				std::memcpy(&current, link.site, sizeof(current));
				if (current == expected && current != link.originalWord)
				{
					std::memcpy(link.site, &link.originalWord, sizeof(link.originalWord));
					HostSys::FlushInstructionCache(link.site, sizeof(link.originalWord));
				}
			}
			runtime.staticBranches.clear(); runtime.pendingStaticBranches.clear();
			runtime.staticSiteIndex.clear(); runtime.inboundBranches.clear();
			runtime.privateForNative.clear(); runtime.nativeForPrivate.clear();
		}
        void RelinkCachedEntries(microVU& mvu, microProgram* target,
            const std::unordered_map<void*, void*>& replacements, std::vector<u32> slots)
        {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if (!relinkJumpCachesForTest) return;
#endif
            if (replacements.empty()) return;
            std::sort(slots.begin(), slots.end());
            slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
            const auto visit = [&](microProgram* owner) {
                for (u32 pc = 0; pc < mProgSizeHalf; ++pc)
                {
                    auto* manager = owner->block[pc];
                    if (!manager) continue;
                    for (auto* head : {manager->getQBlockList(), manager->getFBlockList()})
                        for (auto* link = head; link; link = link->next)
                        {
                            auto* cache = link->block.jumpCache;
                            if (!cache) continue;
                            // Only slots replaced by this publication can name
                            // an affected entry: do not scan all2048cells per JR.
                            for (u32 slot : slots)
                            {
                                ++runtime.stats.jumpCellsInspected;
                                auto& cell = cache[slot];
                                if (cell.prog != target) continue;
                                const auto found = replacements.find(cell.x86ptrStart);
                                if (found == replacements.end()) continue;
                                cell.x86ptrStart = static_cast<u8*>(found->second);
                                ++runtime.stats.jumpCellsRelinked;
                            }
                        }
                }
            };
            for (const auto& entry : mvu.contentPrograms) visit(entry.second);
            for (auto* owner : mvu.orphanedPrograms) visit(owner);
        }
		bool Publish(microVU& mvu, const std::shared_ptr<BuildJob>& job)
		{
			if (!job->accepted || !Valid(*job, mvu) || oakHasBlock())
				return false;
			for (const auto& f : job->fixups)
			{
				const size_t width = f.kind == bg::Fixup::Data64                                                                        ? 8 :
				                     (f.kind == bg::Fixup::IntraAbs || f.kind == bg::Fixup::SiteAbs || f.kind == bg::Fixup::OutsideAbs) ? 16 :
				                                                                                                                          4;
				if (f.offset > job->code.size() || width > job->code.size() - f.offset)
					return false;
				if (f.kind == bg::Fixup::IntraAbs && f.value >= job->code.size())
					return false;
				if ((f.kind == bg::Fixup::SiteAbs || f.kind == bg::Fixup::Site26) && f.id >= job->sites.size())
					return false;
			}
			microProgram* saved = mvu.prog.cur;
			const microRegInfo savedPipeline = mvu.prog.lpState;
			const bool savedResolving = resolving;
			ScopedGuard restoreOwner([&] {
				mvu.prog.cur = saved;
				mvu.prog.lpState = savedPipeline;
				resolving = savedResolving;
			});
			mvu.prog.cur = job->program;
			resolving = true;
			// Resolve originals before patching any block entry or allocating the region.
			for (auto& n : job->nodes)
				n->baseline = Baseline(mvu, n->pc, n->key, &n->baselineBlock);
			for (auto& site : job->sites)
				if (!site.jump && !site.end.valid)
					site.target = Baseline(mvu, site.pc, site.key);
			resolving = false;
			const size_t reserve = job->code.size() + job->nodes.size() * 384 + job->sites.size() * 1024 + job->fixups.size() * 32 + 1024;
			if (static_cast<size_t>(mvu.prog.x86end - mvu.prog.x86ptr) < reserve)
			{
				mvu.prog.cur = saved;
				return false;
			}
			oakSetAsmPtr(mvu.prog.x86ptr, mvu.prog.x86end - mvu.prog.x86ptr);
			u8* base = oakStartBlock();
			std::memcpy(base, job->code.data(), job->code.size());
			oakAsm->set_offset(job->code.size());
			const auto exitBridge = [&](void* target) {void* start=oakGetCurrentCodePointer();ExitAbi();oakEmitJmp(target);return start; };
			for (auto& n : job->nodes)
				n->bailBridge = exitBridge(n->baseline);
			for (auto& site : job->sites)
			{
				if (site.end.valid)
				{
					site.target = oakGetCurrentCodePointer();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
					if (forceSync || countEntries)
					{
						oakMoveAddressToReg(oak::util::X9, &nativeEndCount);
						oakAsm->LDR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
						oakAsm->ADD(oak::util::X10, oak::util::X10, 1);
						oakAsm->STR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
					}
#endif
					EndProgram(mvu, site.end);
					continue;
				}
				if (!site.jump)
				{
					site.target = exitBridge(site.target);
					continue;
				}
				site.target = oakGetCurrentCodePointer();
				if (site.jump->baselineBlock && doJumpCaching && s_jumpCellsUsed < std::size(s_jumpCells) && s_jumpMutation >= 0)
				{
					using namespace oak::util;
					static_assert(sizeof(microProgramQuick) == 8 && sizeof(JumpCells::Cell) == 16);
					JumpCells& cells = s_jumpCells[s_jumpCellsUsed++];
					cells.Clear();
					cells.node = site.jump;
					oak::Label miss, outside;
					oakLoad32(W0, {X24, static_cast<s64>(offsetof(microVU, branch) - offsetof(microVU, macFlag))}); // (a multiple of 8 below 0x4000)
					if (!doJumpAsSameProgram)
						oakStore32(W0, {X19, static_cast<s64>(offsetof(VURegs, start_pc))});
					oakMoveAddressToReg(X10, mvu.prog.quick);
					oakMoveAddressToReg(X9, cells.cell);
					if (s_jumpMutation == 1)
						oakAsm->MOV(X10, XZR);
					else
						oakAsm->LDR(X10, X10, X0);
					if (s_jumpMutation != 2)
					{
						oakAsm->UBFX(W11, W0, 3, 4);
						oakAsm->ADD(X9, X9, X11, LSL, 4);
					}
					oakAsm->LDP(X11, X12, X9);
					oakAsm->EOR(X10, X10, X0, LSL, 49);
					if (s_jumpMutation == 2)
						oakAsm->MOV(X10, XZR);
					oakAsm->CMP(X10, X11);
					oakAsm->B(oak::Cond::NE, miss);
					oakAsm->BR(X12);
					oakAsm->l(miss);
					// (a jump with more targets than cells takes the longer way)
					oakMoveAddressToReg(X0, &cells);
					oakLoad32(W9, {X0, static_cast<s64>(offsetof(JumpCells, fills))});
					oakAsm->CMP(W9, JumpCells::kMaxFills);
					oakAsm->B(oak::Cond::HS, outside);
					oakStore128(oakQRegister(28), {X24, static_cast<s64>(offsetof(microVU, aotBackup) - offsetof(microVU, macFlag) + 28 * 16)});
					oakEmitCall(reinterpret_cast<void*>(ResolveJumpCell));
					oakLoad128(oakQRegister(28), {X24, static_cast<s64>(offsetof(microVU, aotBackup) - offsetof(microVU, macFlag) + 28 * 16)});
					oakAsm->BR(X0);
					oakAsm->l(outside);
					cells.outside = oakGetCurrentCodePointer();
				}
                // Match mVUcompileJIT's cache guard before crossing the C++ ABI.
                // Entries may name an older baseline block or an AOT trampoline;
                // both use the local ABI and remain alive until cache reset.
                if (site.jump->baselineBlock && doJumpCaching)
                {
                    using namespace oak::util;
                    static_assert(sizeof(microJumpCache) == 16 && sizeof(microProgramQuick) == 8);
                    oak::Label miss;
                    oakLoad32(W0, {X24, static_cast<s64>(offsetof(microVU, branch) - offsetof(microVU, macFlag))});
                    oakAsm->AND(W0, W0, 0x3ff8u);
                    if (!doJumpAsSameProgram)
                        oakStore32(W0, {X19, static_cast<s64>(offsetof(VURegs, start_pc))});
                    oakMoveAddressToReg(X9, site.jump->baselineBlock);
                    oakLoad64(X9, {X9, static_cast<s64>(offsetof(microBlock, jumpCache))});
                    oakAsm->CBZ(X9, miss);
                    oakAsm->LSR(X10, X0, 3);
                    oakAsm->ADD(X9, X9, X10, LSL, 4);
                    oakLoad64(X11, {X9, static_cast<s64>(offsetof(microJumpCache, prog))});
                    oakAsm->CBZ(X11, miss);
                    oakMoveAddressToReg(X12, mvu.prog.quick);
                    oakAsm->ADD(X12, X12, X10, LSL, 3);
                    oakLoad64(X12, {X12, static_cast<s64>(offsetof(microProgramQuick, prog))});
                    oakAsm->CMP(X11, X12);
                    oakAsm->B(oak::Cond::NE, miss);
                    oakLoad64(X0, {X9, static_cast<s64>(offsetof(microJumpCache, x86ptrStart))});
                    ExitAbi();
                    oakAsm->BR(X0);
                    oakAsm->l(miss);
                }
				oakStore128(oakQRegister(28), {oak::util::X24, static_cast<s64>(offsetof(microVU, aotBackup) - offsetof(microVU, macFlag) + 28 * 16)});
				oakMoveAddressToReg(oak::util::X0, site.jump);
				oakEmitCall(reinterpret_cast<void*>(ResolveJump));
				oakLoad128(oakQRegister(28), {oak::util::X24, static_cast<s64>(offsetof(microVU, aotBackup) - offsetof(microVU, macFlag) + 28 * 16)});
				ExitAbi();
				oakAsm->BR(oak::util::X0);
			}
			bool patched = true;
			for (const auto& f : job->fixups)
			{
				u32* insn = reinterpret_cast<u32*>(base + f.offset);
				const void* target = nullptr;
				switch (f.kind)
				{
					case bg::Fixup::IntraAbs:
						patched &= bg::PatchAbsMov(insn, reinterpret_cast<u64>(base + f.value));
						break;
					case bg::Fixup::SiteAbs:
						if (f.id >= job->sites.size())
						{
							patched = false;
							break;
						}
						patched &= bg::PatchAbsMov(insn, reinterpret_cast<u64>(job->sites[f.id].target));
						break;
					case bg::Fixup::Site26:
						if (f.id >= job->sites.size())
						{
							patched = false;
							break;
						}
						target = job->sites[f.id].target;
						break;
					case bg::Fixup::External26:
						target = reinterpret_cast<const void*>(f.value);
						break;
					case bg::Fixup::OutsideAbs:
						break;
					case bg::Fixup::Data64:
						// Every node's record is followed by its cached baseline exit. Seed
						// it now, avoiding writes to executable memory from generated code.
						for (const auto& n : job->nodes)
							if (f.value == reinterpret_cast<u64>(n.get()))
								std::memcpy(base + f.offset + 8, &n->bailBridge, sizeof(n->bailBridge));
						break;
				}
				if (target && !bg::PatchRel26(insn, base + f.offset, target))
				{
					void* veneer = oakGetCurrentCodePointer();
					oakMoveAddressToReg(oak::util::X17, target);
					oakAsm->BR(oak::util::X17);
					patched &= bg::PatchRel26(insn, base + f.offset, veneer);
				}
			}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			job->publishedCodegenModes = CodegenModes();
#endif
			for (auto& n : job->nodes)
			{
				n->entry = oakGetCurrentCodePointer();
				EntryAbi(mvu);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				if (!job->body && (forceSync || countEntries))
				{
					// This wrapper is rebuilt by Publish for native imports too;
					// no counter address is persisted in the private region code.
					// Baseline status/PQ homes are already captured by EntryAbi.
					oakMoveAddressToReg(oak::util::X9, &nativeRegionEntries[(n->pc & 0x3ff8) >> 3]);
					oakAsm->LDR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
					oakAsm->ADD(oak::util::X10, oak::util::X10, 1);
					oakAsm->STR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
				}
#endif
				oakEmitJmp(base + n->codeOffset);
				n->inner = base + n->codeOffset;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				if (forceSync || countEntries)
				{
					// the same counters for a jump that comes from another region
					using namespace oak::util;
					n->inner = oakGetCurrentCodePointer();
					for (u64* counter : {&entryCount, job->body ? nullptr : &nativeRegionEntries[(n->pc & 0x3ff8) >> 3]})
						if (counter)
						{
							oakMoveAddressToReg(X9, counter);
							oakAsm->LDR(X10, X9, oak::POffset<15, 3>(0));
							oakAsm->ADD(X10, X10, 1);
							oakAsm->STR(X10, X9, oak::POffset<15, 3>(0));
						}
					oakEmitJmp(base + n->codeOffset);
				}
#endif
			}
			mvu.prog.x86ptr = oakEndBlock();
            if (patched && job->dropped)
            {
                sticky::state.dropLive.store(true, std::memory_order_release);
                if (sticky::state.tripped.load(std::memory_order_acquire))
                {
                    sticky::state.rebuildDue.store(true, std::memory_order_release);
                    sticky::state.rejected.fetch_add(1, std::memory_order_relaxed);
                    return false;
                }
                sticky::state.dropped.fetch_add(1, std::memory_order_relaxed);
            }
			if (patched)
			{
				// Include every word read by the graph/lookahead, not only emitted bodies.
				for (u32 i = 0; i < 0x1000;)
				{
					if (!job->read[i])
					{
						++i;
						continue;
					}
					u32 start = i;
					while (i < 0x1000 && job->read[i])
						++i;
					mVUsetupRange(mvu, start * 4, true);
					mVUsetupRange(mvu, i * 4, false);
				}
                std::unordered_map<void*, void*> replacements;
                std::vector<u32> replacedSlots;
				for (auto& n : job->nodes)
				{
					// Use the exact internal-state block selected while resolving
					// private baselines, including active delay-slot VI backups.
					auto* block = n->baselineBlock;
					pxAssert(block);
					runtime.original.emplace(block, n->baseline);
                    replacements[block->x86ptrStart] = n->entry;
                    replacedSlots.push_back(n->pc >> 3);
					block->x86ptrStart = static_cast<u8*>(n->entry);
					runtime.programs[job->program].entries.insert(n->entry);
					runtime.innerForEntry[n->entry] = n->inner;
				}
                // Canonically equivalent nodes may replace the same block in
                // this batch. Resolve those short chains to its final entry.
                for (auto& entry : replacements)
                    for (size_t hop=0; hop<replacements.size(); ++hop)
                    {
                        const auto next=replacements.find(entry.second);
                        if (next==replacements.end() || next->second==entry.second) break;
                        entry.second=next->second;
                    }
                RelinkCachedEntries(mvu, job->program, replacements, std::move(replacedSlots));
				ClearJumpCells(); // (they may name what this one replaces)
				auto& program = runtime.programs[job->program];
				++program.planEpoch;
				if (program.jobs.empty() || job->retier)
				{
					++program.tiers;
					program.runsAtTier = program.runs + program.jumpRuns;
					if (job->retier)
                    {
                        runtime.stats.retiers++;
                        program.declined.clear();
						++program.planEpoch;
						program.savedPlans.clear();
                    }
					else if (job->viaJump)
						runtime.stats.jumpTierUps++;
					if (program.tiers > live::kMaxRetiers)
						program.settled = true;
				}
                // Opt-in perf maps distinguish computation from ABI/dispatch
                // bridges without putting counters on the execution path.
                Perf::vu1.Register(base, job->code.size(), job->body ? "vu-aot-body" : "vu-aot-region");
                Perf::vu1.Register(base + job->code.size(),
                    static_cast<size_t>(mvu.prog.x86ptr - base) - job->code.size(), "vu-aot-bridge");
				#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
				if (vuaot::spandump::GetStats().enabled)
				{
				try
				{
					std::vector<vuaot::spandump::Node> dumpNodes;
					dumpNodes.reserve(job->nodes.size());
					for (const auto& node : job->nodes)
					{
						vuaot::spandump::Node dumpNode;
						dumpNode.pc = node->pc;
						dumpNode.codeOffset = node->codeOffset;
						dumpNode.entryOffset = static_cast<u32>(static_cast<u8*>(node->entry) - base);
						dumpNode.key = node->key.bytes;
						dumpNodes.push_back(dumpNode);
					}
					vuaot::spandump::PublishedSpan span;
					span.base = base;
					span.totalBytes = static_cast<size_t>(mvu.prog.x86ptr - base);
					span.registeredCodeBytes = job->code.size();
					span.rootPC = job->trace.startPC;
					span.ownerOrdinal = static_cast<u32>(program.jobs.size());
					span.generation = job->generation;
					span.rootKey = job->trace.entryState;
					span.microSnapshotHash = GSXXH3_64bits(job->micro.data(), job->micro.size());
					span.retier = job->retier;
					span.kindOrigin = job->loadedPlan ? vuaot::spandump::KindOrigin::ImportedUnknown :
						(job->body ? vuaot::spandump::KindOrigin::LiveBody : vuaot::spandump::KindOrigin::LiveRegion);
					span.nodes = dumpNodes.data();
					span.nodeCount = dumpNodes.size();
					vuaot::spandump::RecordPublishedSpan(span);
				}
				catch (...)
				{
					vuaot::spandump::DisableForCurrentEpoch("exception while capturing published span");
				}
				}
				#endif
				program.jobs.push_back(job);
				#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
				runtime.lastPublishedForTest = job.get();
				runtime.lastPublishedBaseForTest = base;
				runtime.lastPublishedBytesForTest = static_cast<size_t>(mvu.prog.x86ptr - base);
				runtime.lastPublishedCodeBytesForTest = job->code.size();
				runtime.lastPublishedOrdinalForTest = static_cast<u32>(program.jobs.size() - 1);
				#endif
				program.MarkSavedDirty();
				for (const auto& node : job->nodes)
				{
					program.coveredRoots.insert(node->baselineBlock);
					program.coveredRootKeys.insert(CanonicalRootIdentity(node->pc, node->key.bytes));
				}
				BindStaticBranches(mvu, job);
				SeedAutomaticRoots(program);
				if (job->body) ++runtime.stats.bodyBlocks;
				regionCount.fetch_add(1, std::memory_order_relaxed);
			}
			mvu.prog.cur = saved;
			return patched;
		}
		MvuEmitEnv Environment(microVU& mvu)
		{
			MvuEmitEnv e;
			e.vuIndex = 1;
			const auto off = [&](const void* p) { return static_cast<s32>(static_cast<const u8*>(p) - reinterpret_cast<const u8*>(mvu.macFlag)); };
			e.offDivFlag = off(&mvu.divFlag);
			e.offVIbackup = off(&mvu.VIbackup);
			e.offVIxgkick = off(&mvu.VIxgkick);
			e.offBranch = off(&mvu.branch);
			e.offCycles = off(&mvu.cycles);
			e.offNeonBackup = off(mvu.aotBackup);
			e.xgkickFn = reinterpret_cast<void*>(mVU_XGKICK_);
			e.vifTop = &mvu.getVifRegs().top;
			e.vifItop = &mvu.getVifRegs().itop;
			e.clampOverflow = CHECK_VU_OVERFLOW(1);
			e.clampExtra = CHECK_VU_EXTRA_OVERFLOW(1);
			e.clampSign = CHECK_VU_SIGN_OVERFLOW(1);
			e.softwareFlush = !mVUUpperUseHardwareInputFlush_oaknut(1);
			e.flagHack = EmuConfig.Speedhacks.vuFlagHack;
			e.vuMemPinned = true;
			e.vuMemTwice = vu1MemTwice != nullptr;
			e.threadVU1 = THREAD_VU1;
			// This config snapshot is also validated at publication; affected gamefixes decline.
			e.xgkickHack = CHECK_XGKICKHACK;
			e.ibitHack = EmuConfig.Gamefixes.IbitHack;
			e.overflowHack = CHECK_VUOVERFLOWHACK;
			e.addSubHack = CHECK_VUADDSUBHACK;
			e.vuSyncHack = EmuConfig.Gamefixes.VUSyncHack || EmuConfig.Gamefixes.FullVU0SyncHack;
			return e;
		}
		#include "microVU_VuAotSaved-arm64.inl"
	} // namespace
	bool Enabled() { return EmuConfig.Cpu.Recompiler.EnableVUAot && !resolving; }
	void Reset(microVU& mvu)
	{
		if (mvu.index != 1)
			return;
		InvalidateFastDispatch();
		runtime.lastSummaryDispatch = 0;
		runtime.worker.Stop();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        for(auto& [owner,program]:runtime.programs)
            if(program.pending&&program.pending->observation)
            {MergeCompileObservation(*program.pending->observation);program.pending->observation.reset();}
#endif
		RestoreStaticBranches(); // before sidecars/save or any baseline owner can be freed
        sticky::state.active.store(EmuConfig.Cpu.Recompiler.EnableVUAot, std::memory_order_release);
        sticky::state.rebuildDue.store(false, std::memory_order_release);
        sticky::state.dropLive.store(false, std::memory_order_release);
        // Baseline persistence must never retain an inbound cell pointing into
        // an AOT slab. Restore every generation's entries before SaveAllPrograms.
        for (const auto& [program, state] : runtime.programs)
        {
            std::unordered_map<void*, void*> replacements;
            std::vector<u32> slots;
            for (const auto& job : state.jobs)
                for (const auto& node : job->nodes)
                {
                    replacements[node->entry] = node->baseline;
                    slots.push_back(node->pc >> 3);
                }
            RelinkCachedEntries(mvu, program, replacements, std::move(slots));
        }
		saved::Save(mvu);
		for (const auto& [block, entry] : runtime.original)
			block->x86ptrStart = static_cast<u8*>(entry);
		#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
		bool generationHasJobs = false;
		for (const auto& entry : runtime.programs)
			generationHasJobs |= !entry.second.jobs.empty();
		if (generationHasJobs)
			vuaot::spandump::EndGeneration(runtime.generation);
		runtime.lastPublishedForTest = nullptr;
		runtime.lastPublishedBaseForTest = nullptr;
		runtime.lastPublishedBytesForTest = 0;
		runtime.lastPublishedCodeBytesForTest = 0;
		#endif
		if (runtime.stats.dispatches > 0 || runtime.stats.dispatchFastEntries > 0 || runtime.stats.dispatchSlowKeys > 0)
			LogReleaseSummary("reset");
		++runtime.generation;
		runtime.programs.clear();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        ResetCompileObservation();
#endif
		runtime.readyBytes = runtime.readyJobs = 0;
		runtime.readySerial = 0;
		runtime.original.clear();
		runtime.innerForEntry.clear();
		ClearJumpCells();
		s_jumpCellsUsed = 0;
		#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
		vuaot::spandump::BeginEpochFromProperties();
		#endif
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && !defined(NDEBUG)
        char property[PROP_VALUE_MAX]{};
        logStats=__system_property_get("debug.emucorex.vu_aot_stats",property)>0 && property[0]=='1';
        if(!manualEntryCount)
            countEntries=__system_property_get("debug.emucorex.vu_aot_count",property)>0 && property[0]=='1';
        if (!sticky::state.manualKeepExact)
            sticky::state.keepExact = !(__system_property_get("debug.emucorex.vu_drop_sticky", property)>0 && property[0]=='1');
        if (logStats)
            __android_log_print(ANDROID_LOG_INFO, "EmuCoreX",
                "AOT_CFG enabled=%d clamp=%d extra=%d sign=%d flaghack=%d xgkick=%d ibit=%d overflowhack=%d addsub=%d vusync=%d mtvu=%d sticky_exact=%d sticky_cause=%u",
                EmuConfig.Cpu.Recompiler.EnableVUAot, CHECK_VU_OVERFLOW(1), CHECK_VU_EXTRA_OVERFLOW(1), CHECK_VU_SIGN_OVERFLOW(1),
                EmuConfig.Speedhacks.vuFlagHack, CHECK_XGKICKHACK, EmuConfig.Gamefixes.IbitHack,
                CHECK_VUOVERFLOWHACK, CHECK_VUADDSUBHACK, EmuConfig.Gamefixes.VUSyncHack || EmuConfig.Gamefixes.FullVU0SyncHack,
                THREAD_VU1, !sticky::Allowed(), sticky::state.cause.load(std::memory_order_relaxed));
#endif
	}
    void ObserveImage(microVU& mvu)
    {
        if (mvu.index == 1) sticky::Observe(mvu.regs().Micro, live::TripCause::ProgramImage);
    }
    void BeforeProgram(microVU& mvu)
    {
        // SetStartPC also occurs on MSCNT. Keep a carried pipeline intact;
        // rebuilding is deferred until an end cleared its entry-search state.
        if (!sticky::state.rebuildDue.load(std::memory_order_acquire)) return;
        static constexpr microRegInfo empty{};
        if (std::memcmp(&mvu.prog.lpState, &empty, sizeof(empty)) != 0) return;
        sticky::state.resets.fetch_add(1, std::memory_order_relaxed);
        mVUreset(mvu, false, true);
    }
	void Remember(microVU& mvu, const vuaot::MvuBlockTrace& trace)
	{
		if (mvu.index != 1)
			return;
        if (!sticky::state.tripped.load(std::memory_order_relaxed))
            for (const auto& op : trace.ops)
                if (!op.iBit)
                {
                    const auto pair = DecodePair(mvu.regs().Micro, 0x4000, op.pc);
                    const auto lower = pair.lower.op;
                    if ((lower == LOp::FSAND || lower == LOp::FSEQ || lower == LOp::FSOR) && (pair.lower.imm12 & 0xfc0))
                        sticky::Trip(live::TripCause::Compile);
                }
		auto& p = runtime.programs[mvu.prog.cur];
		microBlock* const block = mvu.prog.IRinfo.pBlock;
		const auto previous = p.traceIndex.find(block);
		if (previous != p.traceIndex.end()) p.traces[previous->second].trace = trace;
		else
		{
			p.traceIndex[block] = p.traces.size();
			p.traces.push_back({trace, block});
		}
		if (p.rootsSeeded) QueueAutomaticRoot(p, block, trace.startPC, trace.entryState);
	}
	void* CanonicalStaticTarget(const void* target)
	{
		const auto found = runtime.privateForNative.find(target);
		return found == runtime.privateForNative.end() ? const_cast<void*>(target) : found->second.baseline;
	}
	void* PrivateStaticTarget(microVU& mvu, u32 pc, const void* state)
	{
		PipeState key;
		std::memcpy(key.bytes, state, sizeof(key.bytes));
		return Baseline(mvu, pc, key);
	}
	void RememberStaticBranch(microVU& mvu, microProgram* owner, void* site, const void* privateTarget)
	{
		if (mvu.index != 1 || !EmuConfig.Cpu.Recompiler.EnableVUAot || !owner || !site || !privateTarget) return;
		StaticBranch link;
		link.owner = owner; link.site = static_cast<u32*>(site);
		link.privateTarget = link.liveTarget = CanonicalStaticTarget(privateTarget);
		link.generation = runtime.generation;
		std::memcpy(&link.originalWord, site, sizeof(link.originalWord));
		u32 expected;
		if (!StaticBranchWord(link, link.privateTarget, expected) || link.originalWord != expected) return;
		runtime.pendingStaticBranches.push_back(link);
	}
	void FinishBaselineCompile(microVU& mvu) { FinishStaticBranches(mvu); }
	void RememberHydratedBlock(microVU& mvu, microProgram* owner, microBlock* block, u32 pc, const void* state)
	{
		if (mvu.index == 1 && EmuConfig.Cpu.Recompiler.EnableVUAot)
			QueueAutomaticRoot(runtime.programs[owner], block, pc, state);
	}
	static void RemoveReady(Program& program, size_t index)
	{
		const auto& job = program.ready[index];
		pxAssert(runtime.readyJobs && runtime.readyBytes >= job->code.size());
		--runtime.readyJobs;
		runtime.readyBytes -= job->code.size();
		program.ready.erase(program.ready.begin() + index);
	}
	static bool EquivalentReady(const BuildJob& a, const BuildJob& b)
	{
		if (a.generation != b.generation || a.trace.startPC != b.trace.startPC ||
			std::memcmp(a.trace.entryState, b.trace.entryState, 96) ||
			!(a.cpu == b.cpu) || !(a.fixes == b.fixes) || !(a.speed == b.speed) ||
			a.viaJump != b.viaJump || a.retier != b.retier || a.dropAllowed != b.dropAllowed ||
			a.jumpTargets != b.jumpTargets)
			return false;
		// The pending snapshot need not have been analyzed yet. Every word
		// the already accepted job read must have the same meaning in it.
		for (u32 i = 0; i < 0x1000; ++i)
			if (a.read[i] && std::memcmp(a.micro.data() + i * 4, b.micro.data() + i * 4, 4))
				return false;
		return true;
	}
	static bool HasReady(const Program& program, const BuildJob& job)
	{
		return std::any_of(program.ready.begin(), program.ready.end(), [&](const auto& ready) {
			return EquivalentReady(*ready, job);
		});
	}
	static void EnforceReadyLimits(Program& program)
	{
		while (program.ready.size() > readyProgramLimit)
		{
			RemoveReady(program, 0);
			ReadyStat(&Stats::readyEvicted);
		}
		while (runtime.readyJobs > readyJobLimit || runtime.readyBytes > readyByteLimit)
		{
			Program* oldest = nullptr;
			for (auto& item : runtime.programs)
				if (!item.second.ready.empty() && (!oldest ||
					item.second.ready.front()->readyOrder < oldest->ready.front()->readyOrder))
					oldest = &item.second;
			pxAssert(oldest);
			RemoveReady(*oldest, 0);
			ReadyStat(&Stats::readyEvicted);
		}
	}
	static void AddReady(Program& program, const std::shared_ptr<BuildJob>& job)
	{
		if (HasReady(program, *job))
		{
			ReadyStat(&Stats::readyDuplicates);
			return;
		}
		if (job->code.size() > readyByteLimit || !readyJobLimit || !readyProgramLimit)
		{
			ReadyStat(&Stats::readyEvicted);
			return;
		}
		job->readyOrder = ++runtime.readySerial;
		program.ready.push_back(job);
		++runtime.readyJobs;
		runtime.readyBytes += job->code.size();
		EnforceReadyLimits(program);
	}
	static bool PublishReady(microVU& mvu, Program& program)
	{
		if (oakHasBlock()) return false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (holdReadyPublication) return false;
#endif
		bool changed = false;
		for (size_t i = 0; i < program.ready.size();)
		{
			const auto job = program.ready[i];
			if (!ValidRuntime(*job, mvu) || !OwnerMatches(*job))
			{
				RemoveReady(program, i);
				ReadyStat(&Stats::readyStale);
				continue;
			}
			if (!ImageMatches(*job, mvu) || !OwnerImageMatches(*job, mvu))
			{
				++i;
				continue;
			}
			RemoveReady(program, i);
			// Publish retains the full validation immediately before touching
			// code, and owns its normal code-cache episode on this VU thread.
			if (Publish(mvu, job))
			{
				changed = true;
				ReadyStat(&Stats::readyPublished);
			}
			else NoteDecline(*job);
		}
		return changed;
	}
	bool HasPublishedJobs(microVU& mvu)
	{
		if (mvu.index != 1 || !Enabled() || !oakHasBlock() || vuaot::g_vuAotShadowCompile)
			return false;
		const auto owner = runtime.programs.find(mvu.prog.cur);
		return owner != runtime.programs.end() && !owner->second.jobs.empty();
	}
	bool CompileBody(microVU& mvu, const vuaot::MvuBlockTrace& trace)
	{
		if (mvu.index != 1 || !Enabled() || !oakHasBlock() ||
			vuaot::g_vuAotShadowCompile || trace.ops.empty())
			return false;
		const auto owner = runtime.programs.find(mvu.prog.cur);
		if (owner == runtime.programs.end() || owner->second.jobs.empty())
			return false; // only blocks encountered after this program tiered up
		if (trace.ops.back().pc < trace.startPC || trace.ops.back().pc + 8 >= mvu.microMemSize)
			return false; // preserve the baseline second pass's wrapped-range bookkeeping

		// Native arithmetic precedes the ordinary branch/conditional/JR tail.
		// Keep runtime boundaries on the baseline path; its second-pass
		// framing still owns conditions, flag/PQ remapping and jump caches.
		for (const auto& op : trace.ops)
			if (op.tBit || op.dBit || op.mBit || op.badBranch || op.evilBranch || op.branch > 10)
				return false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        auto inlineObservation=MakeCompileObservation(mvu,trace.startPC,false,true);
        CompileObservationScope observedScope(inlineObservation.get());
#endif
		std::array<u8, 0x4000> image;
		std::memcpy(image.data(), mvu.regs().Micro, image.size());
		const MvuBlockTrace captured = trace;
		const auto env = Environment(mvu);
		BodyTier tier(1, image.data());
		tier.schedule = true;
		bg::CodeSink sink;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(inlineObservation)inlineObservation->base=sink.Base();
#endif
		sink.Begin();
		bool lowered = false;
		try
		{
			lowered = tier.TryLower(captured, env, nullptr);
		}
		catch (const std::exception&)
		{
			// The ordinary second pass remains untouched on any decline.
		}
		const u32 bytes = sink.End();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(inlineObservation){inlineObservation->codeBytes=bytes;if(lowered)observe::NoteBody(captured.startPC,captured.entryState,sink.Base(),bytes);}
#endif
		if (!lowered || !sink.failed.empty() ||
			(tier.Block().endKind != BlockEnd::EBit && tier.Block().endKind != BlockEnd::Branch &&
			 tier.Block().endKind != BlockEnd::CondBranch && tier.Block().endKind != BlockEnd::Jump) ||
			tier.Block().eBitOnBranch)
			return false;
		// Inline bodies are part of the baseline persistence episode. Accept
		// only process-independent module/data relocations, then forward every
		// address-bearing site to its existing ASLR-safe recorder.
		for (const auto& fixup : sink.fixups)
		{
			if (fixup.kind != bg::Fixup::OutsideAbs && fixup.kind != bg::Fixup::External26)
				return false;
			const size_t width = fixup.kind == bg::Fixup::OutsideAbs ? 16 : 4;
			if (fixup.offset > bytes || width > bytes - fixup.offset)
				return false;
			mVUPersist::AddressRegion region;
			s64 offset;
			if (!mVUPersist::ClassifyAddressRegion(reinterpret_cast<const void*>(fixup.value), region, offset))
				return false;
		}

		EntryAbi(mvu);
		oakLoad128(oak::QReg(26), {oak::util::X25, offsetof(vuaot::mVU_Globals, minvals)});
		oakLoad128(oak::QReg(25), {oak::util::X25, offsetof(vuaot::mVU_Globals, maxvals)});
		u8* const body = oakGetCurrentCodePointer();
		for (u32 at = 0; at < bytes; at += 4)
		{
			u32 instruction;
			std::memcpy(&instruction, sink.Base() + at, 4);
			oakAsm->dw(instruction);
		}
		const bool hasCalls = std::any_of(sink.fixups.begin(), sink.fixups.end(), [](const auto& fixup) {
			return fixup.kind == bg::Fixup::External26;
		});
		oak::Label afterCalls;
		if (hasCalls) oakAsm->B(afterCalls);
		for (const auto& fixup : sink.fixups)
		{
			const auto* target = reinterpret_cast<const void*>(fixup.value);
			u8* const at = body + fixup.offset;
			if (fixup.kind == bg::Fixup::OutsideAbs)
			{
				if (oakAddressRecorder) oakAddressRecorder->OnMovRun(at, 4, target);
			}
			else
			{
				// A nearby veneer keeps BL in range from any code-cache placement.
				// Its absolute helper address is recorded by the ordinary emitter.
				const void* veneer = oakGetCurrentCodePointer();
				oakMoveAddressToReg(oak::util::X17, target);
				oakAsm->BR(oak::util::X17);
				const bool patched = bg::PatchRel26(reinterpret_cast<u32*>(at), at, veneer);
				pxAssertRel(patched, "inline VU body helper veneer out of range");
				if (oakAddressRecorder)
					oakAddressRecorder->OnBranch(at, veneer, OakAddressRecorder::BranchForm::Rel26);
			}
		}
		if (hasCalls) oakAsm->l(afterCalls);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (forceSync || countEntries)
		{
			// Lowering owns X9/X10 here. Count before restoring the baseline
			// ABI so none of its VI/status/PQ homes can be overwritten. The
			// ordinary recorder persists this module-data address for ASLR.
			oakMoveAddressToReg(oak::util::X9, &inlineBodyEntries[(captured.startPC & 0x3ff8) >> 3]);
			oakAsm->LDR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
			oakAsm->ADD(oak::util::X10, oak::util::X10, 1);
			oakAsm->STR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
		}
#endif
		ExitAbi();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if ((forceSync || countEntries) && tier.Block().endKind == BlockEnd::EBit)
		{
			oakMoveAddressToReg(oak::util::X9, &nativeEndCount);
			oakAsm->LDR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
			oakAsm->ADD(oak::util::X10, oak::util::X10, 1);
			oakAsm->STR(oak::util::X10, oak::util::X9, oak::POffset<15, 3>(0));
		}
#endif
		++runtime.stats.bodyBlocks;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(inlineObservation)inlineObservation->accepted=true;
#endif
		return true;
	}
	static bool TryAutomaticRoot(microVU& mvu, Program& program)
	{
		if (!program.rootsSeeded || program.jobs.empty() || program.pending || program.automaticRoots.empty())
			return false;
		const AutomaticRoot root = program.automaticRoots.front();
		program.automaticRoots.pop_front();
		if (program.coveredRoots.count(root.block) ||
			program.coveredRootKeys.count(CanonicalRootIdentity(root.pc, root.key.bytes)) ||
			program.IsDeclined(root.pc, root.key.bytes)) return true;
		if (!OwnerImageMatches(mvu.prog.cur, mvu))
		{
			program.automaticRoots.push_front(root); // an overlay may return later
			return true;
		}
		MvuBlockTrace trace;
		const auto known = program.traceIndex.find(root.block);
		if (known != program.traceIndex.end() && known->second < program.traces.size())
			trace = program.traces[known->second].trace;
		else
		{
			// Hydrated blocks have no compiler callback. Reconstruct only the
			// one offered root, as saved-plan replay already does, never scan all
			// micro memory or compile a replacement baseline block here.
			const auto env = Environment(mvu);
			PipeConfig cfg;
			cfg.vuIndex = 1; cfg.flagHack = env.flagHack;
			cfg.ibitHack = env.ibitHack; cfg.xgkickHack = env.xgkickHack;
			PipeAnalyzer(mvu.regs().Micro, cfg).Analyze(root.pc, root.key).ToTrace(trace, 1);
		}
		for (const auto& op : trace.ops)
			if (op.tBit || op.dBit || op.mBit || op.badBranch || op.evilBranch) return true;
		std::memcpy(trace.entryState, root.key.bytes, sizeof(root.key.bytes));
		auto job = std::make_shared<BuildJob>();
		job->trace = std::move(trace); // independent of Remember vector growth during Publish
		job->program = mvu.prog.cur;
		job->generation = runtime.generation;
		job->dropAllowed = sticky::Allowed();
		job->jumpTargets = program.jumpTargets;
		std::memcpy(job->micro.data(), mvu.regs().Micro, job->micro.size());
		job->env = Environment(mvu);
		job->cpu = EmuConfig.Cpu; job->fixes = EmuConfig.Gamefixes; job->speed = EmuConfig.Speedhacks;
		if (HasReady(program, *job)) return true;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        PrepareCompileObservation(mvu,program,job,!forceSync);
#endif
		if (forceSync)
		{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			++runtime.stats.automaticJobs;
#endif
			job->Run();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            // The Run-local scope destructor already merged synchronous data.
            if(job->observation&&job->observation->merged)job->observation.reset();
#endif
			if (!Publish(mvu, job))
			{
				if (!job->accepted) program.NoteDeclined(job->trace);
				NoteDecline(*job);
			}
		}
		else
		{
			runtime.worker.Start();
			if (runtime.worker.Submit(job))
			{
				program.pending = job;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				++runtime.stats.automaticJobs;
#endif
			}
			else program.automaticRoots.push_front(root);
		}
		return true;
	}
	static void* RefetchPublishedEntry(Program& program, u32 pc, const microRegInfo& key, void* fallback)
	{
		for (auto job = program.jobs.rbegin(); job != program.jobs.rend(); ++job)
			for (const auto& node : (*job)->nodes)
				if (node->pc == pc && SameKey(node->key, reinterpret_cast<const u8*>(&key), (*job)->env.flagHack))
					return node->entry;
		return fallback;
	}
	static void CountDispatch(Program& program, bool viaJump)
	{
		if (viaJump)
		{
			++program.jumpRuns;
			++runtime.stats.jumpEntries;
		}
		else
		{
			++program.runs;
			++runtime.stats.dispatches;
		}
		LogStats();
	}
	static void ClassifyNativeEntry(Program& program, void* entry)
	{
		BuildJob* foundJob = nullptr;
		for (const auto& slot : program.FastEntrySet(entry))
		{
			if (slot.entry == entry && slot.kind == Program::FastEntryKind::Native && slot.job)
			{
				foundJob = slot.job;
				break;
			}
		}
		if (!foundJob)
		{
			for (auto job = program.jobs.rbegin(); job != program.jobs.rend(); ++job)
				for (const auto& node : (*job)->nodes)
					if (node->entry == entry)
					{
						foundJob = job->get();
						goto classified;
					}
		}
	classified:
		if (!foundJob)
			return;
		Program::FastEntry fe{};
		fe.entry = entry;
		fe.job = foundJob;
		fe.generation = runtime.generation;
		fe.fastEpoch = runtime.fastDispatchEpoch;
		fe.rootEpoch = program.rootEpoch;
		fe.planEpoch = program.planEpoch;
		fe.kind = Program::FastEntryKind::Native;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		fe.codegenModes = foundJob->publishedCodegenModes;
#else
		fe.codegenModes = 0;
#endif
		RecordFastEntry(program, fe);
	}
	static void ClassifyQuietEntry(Program& program, void* entry, Program::FastEntryKind kind, bool viaJump)
	{
		if (forceSync || !program.sidecarTried || program.pending || !program.ready.empty() ||
			!program.savedPlans.empty() || !program.automaticRoots.empty())
			return;
		program.quietCpu = EmuConfig.Cpu;
		program.quietFixes = EmuConfig.Gamefixes;
		program.quietSpeed = EmuConfig.Speedhacks;
		Program::FastEntry fe{};
		fe.entry = entry;
		fe.job = nullptr;
		fe.generation = runtime.generation;
		fe.fastEpoch = runtime.fastDispatchEpoch;
		fe.rootEpoch = program.rootEpoch;
		fe.planEpoch = program.planEpoch;
		fe.codegenModes = CodegenModes();
		fe.kind = kind;
		fe.viaJump = viaJump;
		RecordFastEntry(program, fe);
	}
	static Program* TryFastDispatch(microVU& mvu, void* entry, bool viaJump)
	{
		// Resolve the owner before dereferencing a cached map value. Only Reset
		// frees Programs/jobs, and it invalidates programCache before stopping/freeing.
		if (forceSync || oakHasBlock() || runtime.worker.CompletedCount())
			return nullptr;
		Program* program = LookupCachedProgram(mvu.prog.cur);
		if (!program)
			return nullptr;
		if (!program->sidecarTried || program->pending || !program->ready.empty() ||
			!program->savedPlans.empty() || !program->automaticRoots.empty())
			return nullptr;
		constexpr u32 quiet = live::kRetierCheckMask + 1;
		for (const auto& fe : program->FastEntrySet(entry))
		{
			if (fe.entry != entry || fe.kind == Program::FastEntryKind::None ||
				fe.generation != runtime.generation || fe.fastEpoch != runtime.fastDispatchEpoch)
				continue;
			if (fe.kind == Program::FastEntryKind::Native)
			{
				const BuildJob* const job = fe.job;
				if (!program->rootsSeeded || !job || job->dropped || job->generation != runtime.generation ||
					fe.rootEpoch != program->rootEpoch || fe.planEpoch != program->planEpoch ||
					fe.codegenModes != CodegenModes() || !(job->cpu == EmuConfig.Cpu) ||
					!(job->fixes == EmuConfig.Gamefixes) || !(job->speed == EmuConfig.Speedhacks))
					return nullptr;
				const u32 total = program->runs + program->jumpRuns + 1;
				if (!program->settled && (total >> 10) != program->checkBucket)
					return nullptr;
				if (program->saveDirty && total - program->publishRuns >= quiet && total - program->saveAttemptRuns >= quiet)
					return nullptr;
			}
			else if (fe.kind == Program::FastEntryKind::QuietCold)
			{
				if (!program->jobs.empty() || fe.viaJump != viaJump ||
					fe.rootEpoch != program->rootEpoch || fe.planEpoch != program->planEpoch ||
					fe.codegenModes != CodegenModes() || !(program->quietCpu == EmuConfig.Cpu) ||
					!(program->quietFixes == EmuConfig.Gamefixes) || !(program->quietSpeed == EmuConfig.Speedhacks))
					return nullptr;
				if (!viaJump)
				{
					if (program->runs + 1 >= tierUpRuns)
						return nullptr;
				}
				else
				{
					const u32 nj = program->jumpRuns + 1;
					if (nj >= jumpTierUpRuns && static_cast<u64>(program->runs) * 16 <= nj)
						return nullptr;
				}
				const u32 total = program->runs + program->jumpRuns + 1;
				if (program->saveDirty && total - program->publishRuns >= quiet && total - program->saveAttemptRuns >= quiet)
					return nullptr;
			}
			else // QuietDeclined
			{
				if (fe.rootEpoch != program->rootEpoch || fe.planEpoch != program->planEpoch ||
					fe.codegenModes != CodegenModes() || !(program->quietCpu == EmuConfig.Cpu) ||
					!(program->quietFixes == EmuConfig.Gamefixes) || !(program->quietSpeed == EmuConfig.Speedhacks))
					return nullptr;
				const u32 total = program->runs + program->jumpRuns + 1;
				if (!program->jobs.empty() && !program->settled && (total >> 10) != program->checkBucket)
					return nullptr;
				if (program->saveDirty && total - program->publishRuns >= quiet && total - program->saveAttemptRuns >= quiet)
					return nullptr;
			}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			pxAssert(!program->pending && program->ready.empty() && program->savedPlans.empty() && program->automaticRoots.empty());
#endif
			s_lastFast = &fe;
			return program;
		}
		return nullptr;
	}
	// Nothing in the pipeline: what the end of a program leaves.
	static __fi bool EmptyState(const microRegInfo& state)
	{
		static_assert(sizeof(microRegInfo) == 96);
		const u32* const words = reinterpret_cast<const u32*>(&state);
		const uint32x4_t a = vorrq_u32(vorrq_u32(vld1q_u32(words), vld1q_u32(words + 4)), vorrq_u32(vld1q_u32(words + 8), vld1q_u32(words + 12)));
		return vmaxvq_u32(vorrq_u32(a, vorrq_u32(vld1q_u32(words + 16), vld1q_u32(words + 20)))) == 0;
	}
	void* Start(microVU& mvu, u32 pc)
	{
		microProgram* const owner = mvu.prog.quick[mvu.regs().start_pc >> 3].prog;
		const StartCell& c = StartCellFor(owner, s_startMutation == 2 ? 0 : pc);
		if ((c.owner != owner && s_startMutation != 1) || c.epoch != runtime.fastDispatchEpoch || (c.pc != pc && s_startMutation != 2) ||
			!owner || forceSync || !Enabled() || runtime.worker.CompletedCount())
			return nullptr;
		if ((c.block->x86ptrStart != c.entry && s_startMutation != 4) || (!EmptyState(mvu.prog.lpState) && s_startMutation != 3) ||
			(!s_startConfig.Holds() && s_startMutation != 5))
			return nullptr;
		Program& program = *c.program;
		if (s_startMutation != 6 && (program.pending || !program.ready.empty() || !program.savedPlans.empty() || !program.automaticRoots.empty() ||
			c.rootEpoch != program.rootEpoch || c.planEpoch != program.planEpoch))
			return nullptr;
		const u32 total = program.runs + program.jumpRuns + 1;
		constexpr u32 quiet = live::kRetierCheckMask + 1;
		if (s_startMutation != 7 && ((!program.settled && (total >> 10) != program.checkBucket) ||
			(program.saveDirty && total - program.publishRuns >= quiet && total - program.saveAttemptRuns >= quiet)))
			return nullptr;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		++s_startHits;
		if (s_startCheck)
		{
			// What the long way would do, without doing it.
			microRegInfo canonical;
			microBlockManager* const manager = owner->block[pc >> 3];
			microBlock* const block = manager ? manager->search(mvu, mVUcanonicalizeSearchState(&mvu.prog.lpState, canonical)) : nullptr;
			mvu.prog.cur = owner;
			const bool found = block && block->x86ptrStart == c.entry && TryFastDispatch(mvu, c.entry, false) == &program;
			if (!found)
			{
				// (a job may have ended just now, and the few entries a program keeps may have pushed this one out)
				const auto& set = program.FastEntrySet(c.entry);
				const bool pushed = block && block->x86ptrStart == c.entry && set[0].entry != c.entry && set[1].entry != c.entry;
				// (or another program has its place among those that are looked up by their address; the cell does not need it)
				const bool evicted = !LookupCachedProgram(owner);
				s_startEvicted += evicted;
				s_startWrong += !runtime.worker.CompletedCount() && !pushed && !evicted;
				return nullptr;
			}
		}
#endif
		mvu.prog.isSame = -1;
		mvu.prog.cur = owner;
		CountDispatch(program, false);
		++runtime.stats.dispatchFastEntries;
		return c.entry;
	}
	void NoteStart(microVU& mvu, u32 pc, void* entry)
	{
		const Program::FastEntry* const fe = std::exchange(s_lastFast, nullptr);
		if (!fe || fe->kind == Program::FastEntryKind::QuietCold || fe->entry != entry || !EmptyState(mvu.prog.lpState) || s_startMutation < 0)
			return;
		microProgram* const owner = mvu.prog.cur;
		if (owner != mvu.prog.quick[mvu.regs().start_pc >> 3].prog)
			return;
		microRegInfo canonical;
		microBlockManager* const manager = owner->block[pc >> 3];
		const microBlock* const block = manager ? manager->search(mvu, mVUcanonicalizeSearchState(&mvu.prog.lpState, canonical)) : nullptr;
		Program* const program = LookupCachedProgram(owner);
		if (!block || block->x86ptrStart != entry || !program)
			return;
		if (!s_startConfig.Holds())
		{
			std::memset(s_starts, 0, sizeof(s_starts));
			s_startConfig.Take();
		}
		StartCellFor(owner, s_startMutation == 2 ? 0 : pc) = {owner, entry, block, program, runtime.fastDispatchEpoch, program->rootEpoch, program->planEpoch, pc};
	}
	static void* DispatchState(microVU& mvu, u32 pc, const void* state, void* baselineEntry, bool viaJump)
	{
		s_lastFast = nullptr;
		if (Program* fastProgram = TryFastDispatch(mvu, baselineEntry, viaJump))
		{
			CountDispatch(*fastProgram, viaJump);
			++runtime.stats.dispatchFastEntries;
			return baselineEntry;
		}
		// Baseline resolution during publication can compile another node and
		// overwrite lpState. Selection must use this dispatch's original key.
		++runtime.stats.dispatchSlowKeys;
		microRegInfo entryKey;
		std::memcpy(&entryKey, state, sizeof(entryKey));
        // Match the baseline entry lookup, including hydrated programs whose
        // raw carried state still contains expired backup/flag labels.
        entryKey.viBackUp = mVUcanonicalViBackup(entryKey);
        entryKey.flagInfo = mVUcanonicalFlagInfo(entryKey);
		auto& program = runtime.programs[mvu.prog.cur];
		RecordCachedProgram(mvu.prog.cur, &program);
		bool changed = saved::Load(mvu, program);
		std::vector<std::shared_ptr<bg::Job>> completed;
		std::vector<microProgram*> touched;
		if (runtime.worker.CompletedCount())
			runtime.worker.TakeCompleted(completed);
		for (auto& item : completed)
		{
			auto job = std::static_pointer_cast<BuildJob>(item);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(job->observation){MergeCompileObservation(*job->observation);job->observation.reset();}
#endif
			auto it = runtime.programs.find(job->program);
			if (it != runtime.programs.end())
			{
				if (it->second.pending == job) it->second.pending.reset();
				if (!ValidRuntime(*job, mvu) || !OwnerMatches(*job))
				{
					ReadyStat(&Stats::readyStale);
					continue;
				}
				if (!job->accepted)
				{
					it->second.NoteDeclined(job->trace);
					NoteDecline(*job);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
					if (countEntries)
						std::fprintf(stderr, "VU1 AOT worker rejected: accepted=%d reason=%s\n",
							job->accepted, job->error.c_str());
#endif
					continue;
				}
				if (!ImageMatches(*job, mvu) || !OwnerImageMatches(*job, mvu)) ReadyStat(&Stats::readyDeferred);
				AddReady(it->second, job);
				if (std::find(touched.begin(), touched.end(), job->program) == touched.end())
					touched.push_back(job->program);
			}
		}
		// Retry the current program even without a new worker completion:
		// its overlay may just have returned. Publishing may compile baseline
		// fallbacks, so never iterate the program hash table across that call.
		changed |= PublishReady(mvu, program);
		for (microProgram* owner : touched)
			if (owner != mvu.prog.cur)
			{
				const auto it = runtime.programs.find(owner);
				if (it != runtime.programs.end()) PublishReady(mvu, it->second);
			}
		CountDispatch(program, viaJump);
		saved::MaybeSave(mvu, *mvu.prog.cur, program);
		// A normal lookup already returns the latest patched entry. Only a job
		// published during this call needs a search through its new node keys.
		if (changed)
			for (auto job = program.jobs.rbegin(); job != program.jobs.rend(); ++job)
			{
				bool found = false;
				for (auto& n : (*job)->nodes)
					if (n->pc == pc && SameKey(n->key, reinterpret_cast<const u8*>(&entryKey), (*job)->env.flagHack))
					{
						baselineEntry = n->entry;
						found = true;
						break;
					}
				if (found)
					break;
			}
		saved::StartPlan(mvu, program);
		if (program.pending)
			return baselineEntry;
		const u32 total = program.runs + program.jumpRuns;
		bool retier = false;
		if (!program.jobs.empty() && !program.settled &&
			(total >> 10) != program.checkBucket)
		{
			program.checkBucket = total >> 10;
			if (total - program.runsAtTier >= live::kRetierMinRuns && program.missesSeen != runtime.jumpMisses)
			{
				program.missesSeen = runtime.jumpMisses;
				++runtime.stats.retierChecks;
				retier = HarvestTargets(*mvu.prog.cur, program) != 0;
				if (retier)
					program.emptyChecks = 0;
				else if (++program.emptyChecks >= live::kSettleChecks)
				{
					program.settled = true;
					program.MarkSavedDirty();
				}
			}
		}
		if (!retier)
		{
			const size_t priorJobs = program.jobs.size();
			if (TryAutomaticRoot(mvu, program))
				return program.jobs.size() != priorJobs ? RefetchPublishedEntry(program, pc, entryKey, baselineEntry) : baselineEntry;
			if (program.entries.count(baselineEntry))
			{
				ClassifyNativeEntry(program, baselineEntry);
				return baselineEntry;
			}
			const bool hot = viaJump ? (program.jumpRuns >= jumpTierUpRuns &&
				static_cast<u64>(program.runs) * 16 <= program.jumpRuns) : program.runs >= tierUpRuns;
			if (!forceSync && program.jobs.empty() && !hot)
			{
				ClassifyQuietEntry(program, baselineEntry, Program::FastEntryKind::QuietCold, viaJump);
				return baselineEntry;
			}
			if (program.IsDeclined(pc, &entryKey))
			{
				if (!forceSync)
					ClassifyQuietEntry(program, baselineEntry, Program::FastEntryKind::QuietDeclined, viaJump);
				return baselineEntry;
			}
		}
		const Remembered* root = nullptr;
		for (auto& r : program.traces)
			if (r.trace.startPC == pc && r.block->x86ptrStart == baselineEntry)
			{
				root = &r;
				break;
			}
        if (!root)
        {
            // Hydrated baseline blocks have no compiler-time Remember callback.
            // Reconstruct their analysis only when this exact entry is offered
            // to AOT, using the same analyzer as saved-plan replay.
            auto* manager = mvu.prog.cur->block[pc >> 3];
            if (!manager) return baselineEntry;
            microRegInfo canonical;
            auto* block = manager->search(mvu, mVUcanonicalizeSearchState(&entryKey, canonical));
            if (!block || block->x86ptrStart != baselineEntry) return baselineEntry;
            PipeState key;
            std::memcpy(key.bytes, &entryKey, 96);
            const auto env = Environment(mvu);
            PipeConfig cfg;
            cfg.vuIndex = 1; cfg.flagHack = env.flagHack;
            cfg.ibitHack = env.ibitHack; cfg.xgkickHack = env.xgkickHack;
            MvuBlockTrace trace;
            PipeAnalyzer(mvu.regs().Micro, cfg).Analyze(pc, key).ToTrace(trace, 1);
            program.traces.push_back({std::move(trace), block});
            root = &program.traces.back();
        }
		if (program.jobs.empty())
			HarvestTargets(*mvu.prog.cur, program);
		auto job = std::make_shared<BuildJob>();
		job->trace = root->trace;
        job->dropAllowed = sticky::Allowed();
		job->program = mvu.prog.cur;
		job->generation = runtime.generation;
		job->viaJump = viaJump;
		job->retier = retier;
		job->jumpTargets = program.jumpTargets;
		program.missesSeen = runtime.jumpMisses;
		std::memcpy(job->micro.data(), mvu.regs().Micro, 0x4000);
		job->env = Environment(mvu);
		job->cpu = EmuConfig.Cpu;
		job->fixes = EmuConfig.Gamefixes;
		job->speed = EmuConfig.Speedhacks;
		if (HasReady(program, *job))
		{
			ReadyStat(&Stats::readyDuplicates);
			return baselineEntry;
		}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        PrepareCompileObservation(mvu,program,job,!forceSync);
#endif
		if (forceSync)
		{
			job->Run();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            // The Run-local scope destructor already merged synchronous data.
            if(job->observation&&job->observation->merged)job->observation.reset();
#endif
			if (Publish(mvu, job))
				return job->nodes[0]->entry;
			if (!job->accepted) program.NoteDeclined(job->trace);
			NoteDecline(*job);
			std::fprintf(stderr, "VU1 AOT decline: %s accepted=%d\n", job->error.c_str(), job->accepted);
		}
		else
		{
			runtime.worker.Start();
			if (runtime.worker.Submit(job))
				program.pending = job;
		}
		return baselineEntry;
	}
	void* Dispatch(microVU& mvu, u32 pc, void* baselineEntry)
	{
		return DispatchState(mvu, pc, &mvu.prog.lpState, baselineEntry, false);
	}
	void* AfterJump(microVU& mvu, u32 pc, const void* state, void* baselineEntry)
	{
		return mvu.index == 1 && Enabled() ? DispatchState(mvu, pc, state, baselineEntry, true) : baselineEntry;
	}
	void OnJumpMiss(microVU& mvu)
	{
		if (mvu.index == 1 && Enabled())
			++runtime.jumpMisses;
	}
	Stats GetStats()
    {
        auto stats = runtime.stats;
        stats.stickyTrips = sticky::state.trips.load(std::memory_order_relaxed);
        stats.stickyResets = sticky::state.resets.load(std::memory_order_relaxed);
        stats.stickyDropped = sticky::state.dropped.load(std::memory_order_relaxed);
        stats.stickyRejected = sticky::state.rejected.load(std::memory_order_relaxed);
        return stats;
    }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
	bool CopyLastPublishedSpanForTest(PublishedSpanForTest& out)
	{
		BuildJob* const job = runtime.lastPublishedForTest;
		const u8* const base = runtime.lastPublishedBaseForTest;
		const size_t byteCount = runtime.lastPublishedBytesForTest;
		if (!job || !base || !byteCount)
			return false;
		out = {};
		out.bytes.assign(base, base + byteCount);
		std::memcpy(out.rootKey.data(), job->trace.entryState, out.rootKey.size());
		out.generation = job->generation;
		out.microSnapshotHash = GSXXH3_64bits(job->micro.data(), job->micro.size());
		out.rootPC = job->trace.startPC;
		out.ownerOrdinal = runtime.lastPublishedOrdinalForTest;
		out.registeredCodeBytes = runtime.lastPublishedCodeBytesForTest;
		out.base = reinterpret_cast<uintptr_t>(base);
		out.retier = job->retier;
		out.body = job->body;
		out.importedUnknown = static_cast<bool>(job->loadedPlan);
		out.nodes.reserve(job->nodes.size());
		for (const auto& node : job->nodes)
		{
			PublishedNodeForTest snapshot;
			snapshot.pc = node->pc;
			snapshot.codeOffset = node->codeOffset;
			snapshot.entryOffset = static_cast<u32>(static_cast<u8*>(node->entry) - base);
			std::memcpy(snapshot.key.data(), node->key.bytes, snapshot.key.size());
			out.nodes.push_back(snapshot);
		}
		return true;
	}
#endif
    u32 CodegenModes()
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        return ((forceSync || countEntries) ? 1u : 0u) | (sticky::state.keepExact ? 2u : 0u);
#else
        return 0;
#endif
    }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    bool CachedTargetsMatchForTest(u32 sourceA, u32 sourceB, u32 target)
    {
        const auto find = [&](u32 source) -> const microJumpCache* {
            auto* prog=microVU1.prog.quick[source>>3].prog;
            if (!prog || !prog->block[source>>3]) return nullptr;
            auto* manager=prog->block[source>>3];
            for(auto* head : {manager->getQBlockList(),manager->getFBlockList()})
                for(auto* link=head;link;link=link->next)
                    if(link->block.jumpCache && link->block.jumpCache[target>>3].prog)
                        return &link->block.jumpCache[target>>3];
            return nullptr;
        };
        const auto* a=find(sourceA); const auto* b=find(sourceB);
        return a && b && a->prog==b->prog && a->x86ptrStart==b->x86ptrStart;
    }
    void TestRelinkJumpCaches(bool enabled) { relinkJumpCachesForTest = enabled; }
    void SetPipelineForTest(const void* key, u32 viBackup)
    {
        std::memcpy(&microVU1.prog.lpState, key, 96);
        microVU1.VIbackup = viBackup;
    }
    bool ReadSavedForTest(vuaot::persist::File& file)
    {
        auto& mvu = microVU1;
        if (!mvu.prog.cur || !mvu.prog.cur->contentKeyValid) return false;
        const auto id = saved::Identity(mvu, *mvu.prog.cur);
        file = {}; file.id = id;
        std::vector<u8> bytes;
        return mVUProgCache::ReadSidecar(1,mVUProgCache::ProgramKey(mvu.prog.cur->contentKey),bytes) &&
            vuaot::persist::Parse(bytes.data(),bytes.size(),id,file)==vuaot::persist::ParseResult::Ok;
    }
    bool QueueSavedForTest(const vuaot::persist::File& file)
    {
        auto bytes=std::make_shared<std::vector<u8>>(vuaot::persist::Serialize(file));
        if (bytes->empty()) return false;
        mVUProgCache::QueueSidecar(1,{file.id.contentHashLo,file.id.contentHashHi},[bytes] { return *bytes; });
        mVUProgCache::FlushSidecars(1);
        return true;
    }
	static void InvalidateWarmCursorForTest()
	{
		InvalidateFastDispatch();
	}
	void ForceSynchronous(bool enabled)
	{
		if (forceSync != enabled) InvalidateWarmCursorForTest();
		forceSync = enabled;
	}
    void AllowStickyElisionForTest(bool enabled) { sticky::state.keepExact = !enabled; sticky::state.manualKeepExact = true; }
	u64 RegionCount() { return regionCount.load(std::memory_order_relaxed); }
	u64 EntryCount() { return entryCount; }
	u64 JumpCellFillsForTest() { return s_jumpCellFills; }
	void BreakJumpCellsForTest(int mutation) { s_jumpMutation = mutation; }
	void BreakStartsForTest(int mutation) { s_startMutation = mutation; }
	void CheckStartsForTest(bool on) { s_startCheck = on; s_startHits = s_startWrong = s_startEvicted = 0; }
	u64 StartsEvictedForTest() { return s_startEvicted; }
	std::pair<u64, u64> StartHitsForTest() { return {s_startHits, s_startWrong}; }
	bool WithdrawEntryForTest(u32 pc)
	{
		microVU& mvu = microVU1;
		microProgram* const owner = mvu.prog.quick[pc >> 3].prog;
		microBlockManager* const manager = owner ? owner->block[pc >> 3] : nullptr;
		microRegInfo state{};
		microBlock* const block = manager ? manager->search(mvu, &state) : nullptr;
		const auto original = block ? runtime.original.find(block) : runtime.original.end();
		if (original == runtime.original.end() || block->x86ptrStart == original->second)
			return false;
		block->x86ptrStart = static_cast<u8*>(original->second);
		return true;
	}
	EndWords EndWordsForTest()
	{
		microVU& mvu = microVU1;
		return {mvu.macFlag, mvu.clipFlag, &mvu.prog.lpState, sizeof(mvu.prog.lpState), &mvu.prog.cleared};
	}
	// The end of a program by the region's way, or by microVU's from the same registers; jumps to leave. Returns its size.
	u32 EmitEndForTest(const vuaot::ir::EndInfo& end, bool region, int mutation, const void* leave)
	{
		microVU& mvu = microVU1;
		const u8* start = oakGetCurrentCodePointer();
		s_endMutation = mutation;
		if (region)
			EndProgram(mvu, end, leave);
		else
		{
			ExitAbi();
			mVUBranchClearLpState_emit_oaknut(mvu);
			mVUSavePQRegs_emit_oaknut(mvu, end.qInst, end.pInst);
			mVUSaveFlagRegs_emit_oaknut(mvu, end.fS, end.fM, end.fC, false);
			mVUBranchStoreTpcImm_emit_oaknut(mvu, end.tpc);
			if (!THREAD_VU1)
				mVUBranchAndVu0VpuStat_emit_oaknut(~0x100u);
			else
				mVUBranchCallEBit_emit_oaknut();
			oakEmitJmp(leave);
		}
		s_endMutation = 0;
		return static_cast<u32>(oakGetCurrentCodePointer() - start);
	}
	u64 NativeEndCount() { return nativeEndCount; }
	u64 InlineBodyEntryCount(u32 pc) { return inlineBodyEntries[(pc & 0x3ff8) >> 3]; }
	u64 NativeRegionEntryCount(u32 pc) { return nativeRegionEntries[(pc & 0x3ff8) >> 3]; }
	u64 CurrentOwnerForTest() { return reinterpret_cast<u64>(microVU1.prog.cur); }
	void SetCompileObservationForTest(bool enabled){compileProbe.manual=true;ClearCompileObservation(enabled);}
	vuaot::observe::Snapshot GetCompileObservationForTest(){return compileProbe.enabled?compileProbe.result:observe::Snapshot{};}
    u64 RetainedCompileObservationBytesForTest()
    {
        u64 bytes=0;
        const auto add=[&](const std::shared_ptr<BuildJob>& job){
            if(const auto& r=job->observation)
                bytes+=sizeof(CompileObservation)+r->known.capacity()*sizeof(CompileKnownNode)+
                    r->result.nodes.capacity()*sizeof(observe::NodeSample);
        };
        // Only owner-handed-off containers: never inspect a running pending job.
        for(const auto& [owner,program]:runtime.programs)
        {for(const auto& job:program.jobs)add(job);for(const auto& job:program.ready)add(job);}
        return bytes;
    }
	bool ReadDispatchCadenceForTest(u32& runs, u32& jumpRuns, u32& bucket)
	{
		const auto found = runtime.programs.find(microVU1.prog.cur);
		if (found == runtime.programs.end()) return false;
		runs = found->second.runs;
		jumpRuns = found->second.jumpRuns;
		bucket = found->second.checkBucket;
		return true;
	}
	bool TestCompileWarmRoot(u32 pc, const void* key)
	{
		auto& mvu = microVU1;
		if (!Enabled() || oakHasBlock() || !mvu.prog.cur || !key || (pc & 7) || pc >= mvu.microMemSize)
			return false;
		const auto found = runtime.programs.find(mvu.prog.cur);
		if (found == runtime.programs.end() || found->second.jobs.empty() || found->second.pending)
			return false;
		Program* const program = &found->second; // no iterator retained across recursive compile
		microProgram* const owner = mvu.prog.cur;
		const microRegInfo carried = mvu.prog.lpState;
		const ScopedGuard restore([&] { mvu.prog.lpState = carried; });
		PipeState pipeline;
		std::memcpy(pipeline.bytes, key, 96);
		microBlock* block = nullptr;
		Baseline(mvu, pc, pipeline, &block);
		return mvu.prog.cur == owner && block && program->queuedRoots.count(block) && !program->automaticRoots.empty();
	}
	void TestDirtyQuietSave()
	{
		const auto it=runtime.programs.find(microVU1.prog.cur);
		if(it!=runtime.programs.end()) it->second.MarkSavedDirty();
	}
	bool QuietSaveDirtyForTest()
	{
		const auto it=runtime.programs.find(microVU1.prog.cur);
		return it!=runtime.programs.end() && it->second.saveDirty;
	}
	namespace
	{
		struct QuietQueueFiller final : bg::Job { void Run() override {} };
		std::shared_ptr<QuietQueueFiller> quietQueueFiller;
	}
	u32 TestFillQuietWorkerQueue()
	{
		runtime.worker.Hold(true); runtime.worker.Start();
		quietQueueFiller=std::make_shared<QuietQueueFiller>();
		u32 count=0;
		while(count<=bg::Worker::kMaxQueued && runtime.worker.Submit(quietQueueFiller)) ++count;
		return count;
	}
	void TestClearQuietWorkerQueue()
	{
		runtime.worker.RemoveQueued([](const bg::Job& job) { return &job==quietQueueFiller.get(); });
		quietQueueFiller.reset();
	}
	u32 SavedPlanCountForTest()
	{
		const auto it=runtime.programs.find(microVU1.prog.cur);
		return it==runtime.programs.end()?0:static_cast<u32>(it->second.savedPlans.size());
	}
	u32 BoundStaticLinksForTest()
	{
		return static_cast<u32>(std::count_if(runtime.staticBranches.begin(), runtime.staticBranches.end(),
			[](const StaticBranch& link) { return link.liveTarget != link.privateTarget; }));
	}
	bool TestStaticLinkWords(bool restore)
	{
		if (oakHasBlock() || !BoundStaticLinksForTest()) return false;
		const auto links = runtime.staticBranches;
		for (const auto& link : links)
		{
			u32 original, expected, actual;
			if (link.generation != runtime.generation || !StaticBranchWord(link, link.privateTarget, original) ||
				original != link.originalWord || !StaticBranchWord(link, link.liveTarget, expected)) return false;
			std::memcpy(&actual, link.site, sizeof(actual));
			if (actual != expected) return false;
		}
		if (restore)
		{
			RestoreStaticBranches(); // same routine used before Reset releases its owners
			for (const auto& link : links)
			{
				u32 actual; std::memcpy(&actual, link.site, sizeof(actual));
				if (actual != link.originalWord) return false;
			}
			if (!runtime.staticBranches.empty() || !runtime.pendingStaticBranches.empty() ||
				!runtime.staticSiteIndex.empty() || !runtime.inboundBranches.empty() ||
				!runtime.privateForNative.empty() || !runtime.nativeForPrivate.empty()) return false;
		}
		return true;
	}
	u64 BailCount()
	{
		u64 count = 0;
		for (const auto& program : runtime.programs)
			for (const auto& job : program.second.jobs)
				count += job->counters.bail[0] + job->counters.bail[1];
		return count;
	}
    void CountEntries(bool on)
    {
        if (countEntries != on) InvalidateWarmCursorForTest();
        countEntries = on; manualEntryCount = true;
    }
    void SetTierUpRuns(u32 runs)
    {
        const u32 next = std::max(1u, runs);
        if (tierUpRuns != next) InvalidateWarmCursorForTest();
        tierUpRuns = next;
    }
	void SetJumpTierUpRuns(u32 runs)
	{
		const u32 next = std::max(1u, runs);
		if (jumpTierUpRuns != next) InvalidateWarmCursorForTest();
		jumpTierUpRuns = next;
	}
    void HoldWorker(bool hold) { runtime.worker.Hold(hold); }
    void WaitWorker() { runtime.worker.WaitIdle(); }
    u32 PendingCount()
    {
        u32 count = 0;
        for (const auto& entry : runtime.programs) count += entry.second.pending != nullptr;
        return count;
    }
	u32 ReadyCountForTest() { return runtime.readyJobs; }
	u64 ReadyBytesForTest() { return runtime.readyBytes; }
	void TestReadyLimits(u64 bytes, u32 jobs, u32 perProgram)
	{
		readyByteLimit = bytes; readyJobLimit = jobs; readyProgramLimit = perProgram;
		for (auto& item : runtime.programs) EnforceReadyLimits(item.second);
	}
	void TestHoldReadyPublication(bool hold) { holdReadyPublication = hold; }
	bool TestDuplicateReady()
	{
		for (auto& item : runtime.programs)
			if (!item.second.ready.empty())
			{
				const auto job = item.second.ready.front();
				AddReady(item.second, job);
				return true;
			}
		return false;
	}
	bool TestStaleReady(u32 kind)
	{
		for (auto& item : runtime.programs)
			if (!item.second.ready.empty())
			{
				auto& job = *item.second.ready.front();
				if (kind == 0) job.generation ^= 1;
				else job.cpu.VU1FPCR.bitmask ^= u64(1) << 22;
				return true;
			}
		return false;
	}
	bool TestExpandReadyOwner(bool observed)
	{
		microVU& mvu = microVU1;
		for (auto& item : runtime.programs)
			if (!item.second.ready.empty())
			{
				const auto job = item.second.ready.front();
				auto& owner = *job->program;
				for (u32 word = 0; word < 0x1000; ++word)
				{
					u32 snapshot, live;
					std::memcpy(&snapshot, job->micro.data() + word * 4, 4);
					std::memcpy(&live, mvu.regs().Micro + word * 4, 4);
					const s32 pc = word * 4;
					if (!job->read[word] || snapshot == live ||
						!std::any_of(owner.ranges->begin(), owner.ranges->end(), [&](const auto& range) {
							return range.start <= pc && pc < range.end;
						})) continue;
					// Model a partial owner before this word was observed, then
					// optionally expand it through the actual range/cache writer.
					std::deque<microRange> partial;
					for (const auto& range : *owner.ranges)
						if (range.start <= pc && pc < range.end)
						{
							if (range.start < pc) partial.push_back({range.start, pc});
							if (pc + 4 < range.end) partial.push_back({pc + 4, range.end});
						}
						else partial.push_back(range);
					owner.ranges->swap(partial);
					owner.data[word] = live;
					if (observed)
					{
						auto* previous = mvu.prog.cur;
						const auto isSame = mvu.prog.isSame;
						mvu.prog.cur = &owner; mvu.prog.isSame = -1;
						mVUsetupRange(mvu, pc, true); mVUsetupRange(mvu, pc + 4, false);
						mvu.prog.cur = previous; mvu.prog.isSame = isSame;
					}
					const bool known = std::any_of(owner.ranges->begin(), owner.ranges->end(), [&](const auto& range) {
						return range.start <= pc && pc < range.end;
					});
					return known == observed && owner.data[word] != snapshot;
				}
			}
		return false;
	}
	bool TestRetryReadySnapshot()
	{
		microVU& mvu = microVU1;
		for (auto& item : runtime.programs)
			if (!item.second.ready.empty())
			{
				const auto job = item.second.ready.front();
				std::array<u8, 0x4000> live;
				std::memcpy(live.data(), mvu.regs().Micro, live.size());
				std::memcpy(mvu.regs().Micro, job->micro.data(), live.size());
				ScopedGuard restore([&] { std::memcpy(mvu.regs().Micro, live.data(), live.size()); });
				return PublishReady(mvu, item.second);
			}
		return false;
	}
	bool TestReadyBodyExit(u32 mode, u32& targetPC)
	{
		targetPC = 0;
		microVU& mvu = microVU1;
		for (auto& item : runtime.programs)
			for (const auto& retained : item.second.ready)
			{
				const auto job = retained;
				if (!job->body) continue;
				for (const auto& site : job->sites)
				{
					if (site.jump || site.end.valid || site.pc == job->trace.startPC) continue;
					const auto known = [&](u32 word) {
						return std::any_of(job->program->ranges->begin(), job->program->ranges->end(), [&](const auto& range) {
							return range.start <= static_cast<s32>(word * 4) && static_cast<s32>(word * 4 + 4) <= range.end;
						});
					};
					// Flag lookahead reads the first T-bit pair and then stops.
					// Its later cached child instructions remain genuine baseline
					// dependencies even though BodyTier never decoded them.
					u32 childWord = site.pc / 4;
					const u32 childEnd = std::min(childWord + 16, 0x1000u);
					while (childWord < childEnd && (job->read[childWord] || !known(childWord))) ++childWord;
					if (childWord == childEnd) continue;
					u32 live, snapshot;
					std::memcpy(&live, mvu.regs().Micro + childWord * 4, 4);
					std::memcpy(&snapshot, job->micro.data() + childWord * 4, 4);
					if (live != snapshot || job->program->data[childWord] != live) continue;
					// The job and cached baseline child are real. Mutate only the
					// publication input named by this compatibility control; never
					// execute while the temporary live instruction is changed.
					u32 word = childWord;
					if (mode == 2)
					{
						for (word = 0xfff; word > 0 && (known(word) || job->read[word]); --word) {}
						if (word == 0) continue;
					}
					u8* const bytes = mode == 1 ? job->micro.data() : mvu.regs().Micro;
					u32 original;
					std::memcpy(&original, bytes + word * 4, 4);
					const u32 altered = original ^ 1u;
					std::memcpy(bytes + word * 4, &altered, 4);
					ScopedGuard restore([&] { std::memcpy(bytes + word * 4, &original, 4); });
					targetPC = site.pc;
					return PublishReady(mvu, item.second);
				}
			}
		return false;
	}
#endif
} // namespace mvu_aot
