// SPDX-FileCopyrightText: 2026 yaps2 Dev Team
// SPDX-License-Identifier: GPL-3.0+
// Adapted for the EmuCoreX oaknut ABI from upstream aa52a1fdc7cd03fb02bd404ebaa9940944e7fc60.

#pragma once

#include "common/EcxDefs.h"

#include <cstddef>
#include <string>
#include <vector>


#ifndef XXH_versionNumber
#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#include "xxhash.h"
#endif

// Emission hooks supplied by the oaknut address helpers. The pointer is per compiler thread.
class OakAddressRecorder
{
public:
 struct AddressClass { bool relocatable=false; bool allowAdrp=false; u32 minMovWidth=1; };
 enum class BranchForm { Rel26, Rel19 };
 virtual ~OakAddressRecorder()=default;
 virtual AddressClass ClassifyAddress(const void*)=0;
 virtual void OnMovRun(u8*,u32,const void*)=0;
 virtual void OnAdrp(u8*,const void*)=0;
 virtual void OnBranch(u8*,const void*,BranchForm)=0;
};
extern thread_local OakAddressRecorder* oakAddressRecorder;
inline constexpr u32 kMvuCompilerAbiVersion = 16; // 16: the clamp constants are at X29; 14: twins of loops of one block; 13: whole vectors and pairs at block ends; 12: one pointer for the VU1 memory a block goes through; 11: links move the newest STATUS instance to where the next block has it; 10: CLIPs of a node share their limit; 9: MAC words of one lane in general registers; the newest STATUS instance is made on the ways out, and the flag lookahead reads branches from the code; 6: STATUS updates that only collect; 5: clamps of two instructions; 4: VU x86-parity changes in 0.5.9 (SUB/MSUBA/RSQRT/RXOR/MADD); 3: AOT VU1 conditional fall tails carry private-target B26 slots.

struct MvuContentKey;
struct microVU;
struct microProgram;
struct microBlock;
struct MvuPersistLog;

// Persisted-JIT VU program cache — relocation recorder + block-graph
// serializer.
//
// While recording is enabled, every mVU code-cache emission episode (the
// contiguous region emitted between mVUopenCodeCache and mVUcloseCodeCache)
// is captured as a "chunk" on the owning microProgram's persist log: the raw
// code bytes, the blocks whose entry points live inside it, and a fixup for
// every instruction that carries a host address pointing outside the chunk.
// A fixup names an encoding form and a target:
//
//   forms    MOVZ+MOVK run (1 to 4 instructions), ADRP, B/BL imm26,
//            B.cond/CBZ/CBNZ imm19.
//   targets  one of the program's own microBlock objects (heap), another
//            block's code entry, a per-VU dispatcher stub, an offset into the
//            emulator's module image, an offset into the data arena.
//
// Hydration resolves every target against the running process, so a payload
// works wherever ASLR put the image, heap, code slab and data arena. It
// rejects the payload before installing anything if a target cannot be
// encoded from the new placement (an ADRP more than 4GB from a moved data
// arena, a MOVZ/MOVK run too narrow for a new address). Intra-chunk
// PC-relative branches and literal pools move with the chunk and need no fixup.
//
// Fail-safe invariant: an address the recorder cannot classify marks the
// episode non-persistable and drops it from the log. Hydration of the
// surviving chunk prefix stays sound because chunks only ever reference
// blocks already present in the log (a chunk referencing a dropped block is
// itself dropped).
namespace mVUPersist
{
	// Read-only native sidecar address relocation. Offsets use the same
	// current module/data bases as baseline images. Unknown pointers, region
	// kinds and offsets outside the current region are rejected.
	enum class AddressRegion : u8 { Image, Data };
	bool ClassifyAddressRegion(const void* address, AddressRegion& region, s64& offset);
	// Clears address on failure; does not open or modify a code cache.
	bool ResolveAddressRegion(AddressRegion region, s64 offset, const void*& address);
	XXH128_hash_t OptionsSentinel(const microVU& mVU);
	void MarkUnpersistable(microVU& mVU, const char* reason);
	// Master gate for emit-time recording. Default off. In production,
	// VMManager syncs it from the EmuCore/CPU/Recompiler EnableVUProgramCache
	// or EnableVUAot config bool (see SyncRecordingFromConfig); tests and
	// ecx-vurunner set it directly. Must be
	// set before the programs to persist are compiled — already-compiled
	// episodes are not retroactively recorded.
	//
	// Changing it changes emitted code forms (fixed-shape MOVZ/MOVK runs for
	// recorded addresses), so it is mixed into the mVU options sentinel: a state
	// flip invalidates both VUs' sentinels, re-keying program identity and
	// the ProgCache VERSION handshake. SetProcessDisable(true) (the
	// offline-tooling determinism gate) overrides any enable request.
	void SetRecordingEnabled(bool enabled);
	bool IsRecordingEnabled();

	// Process-wide determinism kill switch for the offline tools. When set,
	// both the on-disk program cache and emit-time recording are forced off
	// for the whole process, making a JIT-vs-interp diff run byte-reproducible.
	// Driven by ecx-vurunner --no-progcache. Replaces the former
	// ECX_VU_PROGCACHE_DISABLE env var — no env gate in production code.
	void SetProcessDisable(bool disable);
	bool IsProcessDisabled();

	// Production recording sync: match recording to the program cache setting
	// (EnableVUProgramCache or EnableVUAot) unless SetTestManualRecording is
	// on. Called from mVUinit/mVUreset before the options sentinel is
	// rebuilt, so the recording byte the sentinel bakes — and every program
	// compiled after the reset — reflects the live config. This is the
	// authoritative sync point (InitializeCPUProviders runs before settings
	// load the bool, so a one-shot enable there would latch the default).
	void SyncRecordingFromConfig(bool config_enabled);

	// Test-only: disable SyncRecordingFromConfig so the recompiler-test
	// harness can drive recording manually. Called once by
	// RecompilerTestEnvironment. No effect in production.
	void SetTestManualRecording(bool manual);

	// --- microVU integration points (called from the mVU core) ---

	// mVUopenCodeCache bound armAsm: begin a chunk. No-op when disabled.
	void BeginEpisode(microVU& mVU, u8* chunkBase);
	// mVUcloseCodeCache is about to unbind: finalize the chunk onto the
	// owning program's persist log (or drop it if the episode failed).
	// [chunkStart, chunkEnd) is the episode's code, literal pool included.
	void EndEpisode(microVU& mVU, u8* chunkStart, u8* chunkEnd);
	// mVUinitFirstPass registered a block with the block manager. Also
	// counts block compiles for the round-trip "no recompile" gate.
	void OnBlockCompiled(microVU& mVU, microBlock* block, u8* entry, u32 startPC_bytes);
	// mVUdeleteProg: free the program's persist log, if any.
	void OnProgramDeleted(microProgram& prog);

	// --- Serialization / hydration ---

	// Serialize a program's recorded block graph into `out`. Returns false
	// if the program has no log, the log is non-persistable, or recording
	// missed part of the program.
	bool SerializeProgram(microVU& mVU, const microProgram& prog, std::vector<u8>& out);

	// Rebuild a program from a serialized image: verifies the checksum and
	// the content hash against live microMem, copies the chunks to the
	// current code-cache cursor, patches fixups, and registers every block
	// with a fresh microProgram (created via mVUcreateProg, so the normal
	// dispatch path resolves it through the content map). Returns the new
	// program, or nullptr on any mismatch (caller falls back to recompile).
	// Must be called with the code cache CLOSED (it opens its own episode).
	microProgram* HydrateProgram(microVU& mVU, const u8* data, size_t size);

	// What a program's serialized image would be made of (its range, block and chunk counts), cheaply
	// and without serializing: equal shapes mean an image saved earlier still holds everything, since a
	// log only grows. ImageShape reads the same out of an image's header. 0 for a program with nothing
	// to serialize, or for bytes that are not an image.
	u64 LogShape(const microProgram& prog);
	u64 ImageShape(const u8* data, size_t size);

	// The running build's identity, as a 128-bit hash: the GNU build-id note of the module that holds
	// the JIT (Linux, Android), its LC_UUID (Apple), else the compile date and time of this file. The
	// vu-aot sidecars are keyed on it, so a new build ignores the sidecars of the previous one.
	void GetBuildId(u64& lo, u64& hi);
#ifdef ECX_RECOMPILER_TESTS
	// Test only: report this id instead (a file "from another build").
	void TestOverrideBuildId(bool on, u64 lo, u64 hi);
#endif

	// --- Test hooks (vu_index-keyed so test TUs don't need microVU types) ---

	// Serialize the most-recently-created program of the given VU.
	bool TestSerializeNewestProgram(u32 vu_index, std::vector<u8>& out);
	// Hydrate into the given VU from a serialized image. Returns true on
	// success. The guest program bytes must already be in VU Micro memory
	// (the content hash is verified against them).
	bool TestHydrate(u32 vu_index, const u8* data, size_t size);
	// Compare the live code bytes of the most recent TestHydrate against the
	// chunk bytes in `image`, skipping the spans covered by fixup records.
	// Proves hydrated code is bit-identical modulo relocation operands.
	// Test-only (reads s_lastHydratedChunkBase, gated out of Release).
#ifdef ECX_RECOMPILER_TESTS
	bool TestVerifyHydratedCode(u32 vu_index, const u8* image, size_t size);

	// Oaknut uses an always-on independent address audit at episode end;
	// the upstream vixl disassembler census/test mutation API is not exposed.
#endif
	// Total mVU block compiles since process start (bumped in
	// mVUinitFirstPass regardless of recording state).
	u64 GetBlockCompileCount(u32 vu_index);
	// Structural digest of the newest program's serialized image with every
	// address-bearing operand masked (sf=1 movz/movn/movk imm16, B/BL
	// imm26, ADRP imm, recorded B.cond imm19, image/data fixup offsets). What survives is the emitter's
	// SHAPE — opcode selection, register allocation, instruction order,
	// block/chunk/fixup structure — which is deterministic across runs,
	// machines, and PIE/ASLR. The ABI-digest guard test pins this per
	// kMvuCompilerAbiVersion: emitted-form drift without an ABI bump (=
	// stale on-disk programs would run wrong-shaped code) goes red there.
	bool TestComputeEmitDigest(u32 vu_index, u64& out_digest);

	struct Stats
	{
		u64 chunksRecorded = 0;
		u64 chunksDropped = 0;
		u64 blocksRecorded = 0;
		u64 fixupsRecorded = 0;
		u64 programsHydrated = 0;
		u64 blocksHydrated = 0;
		u64 hydrationRejects = 0;
		// Every closed emission episode, recording or not, and hydration copies.
		u64 emittedCodeBytes = 0;
	};
	Stats GetStats(u32 vu_index);
}
