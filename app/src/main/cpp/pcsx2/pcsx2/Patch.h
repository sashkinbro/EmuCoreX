// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

// Note about terminology:
// "Patch" in PCSX2 terminology refers to a single pnach style patch line, e.g. `patch=1,EE,001110e0,word,00000000`
// Such patches can appear in several places:
//  - At the "patches" folder or on the "patches.zip file inside the 'resources' folder
//    - UI name: "Patch", Controlled via Per-Game Settings -> Patches
//  - At the "cheats" folder
//    - UI name: "Cheats", Controlled via Per-Game Settings -> Cheats -> Enable Cheat
//  - At GameIndex.yaml inside a [patches] section
//    - UI name: "Enable Compatibility Patches", controlled via Advanced section -> Enable compatability settings
// Note: The file name has to be exactly "<Serial>_<CRC>.pnach" (For example "SLPS-25399_CD62245A.pnach")
// Note #2: the old sytle of cheats are also supported but arent supported by the UI

#include "Config.h"

#include "common/MemoryInterface.h"
#include "common/SmallString.h"

#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class EEMemoryInterface;
class IOPMemoryInterface;

namespace Patch
{
	// "place" is the first number at a pnach line (patch=<place>,...), e.g.:
	// - patch=1,EE,001110e0,word,00000000 <-- place is 1
	// - patch=0,EE,0010BC88,word,48468800 <-- place is 0
	// In PCSX2 it indicates how/when/where the patch line should be applied. If
	// place is not one of the supported values then the patch line is never applied.
	// PCSX2 currently supports the following values:
	// 0 - apply the patch line once on game boot only
	// 1 - apply the patch line continuously (technically - on every vsync)
	// 2 - effect of 0 and 1 combined, see below
	// 3 - apply the patch line once on game boot or when enabled in the GUI
	// Note:
	// - while it may seem that a value of 1 does the same as 0, but also later
	//   continues to apply the patch on every vsync - it's not.
	//   The current (and past) behavior is that these patches are applied at different
	//   places at the code, and it's possible, depending on circumstances, that 0 patches
	//   will get applied before the first vsync and therefore earlier than 1 patches.
	enum patch_place_type : u8
	{
		PPT_ONCE_ON_LOAD = 0,
		PPT_CONTINUOUSLY = 1,
		PPT_COMBINED_0_1 = 2,
		PPT_ON_LOAD_OR_WHEN_ENABLED = 3,

		PPT_END_MARKER
	};

	enum patch_cpu_type : u8
	{
		CPU_EE,
		CPU_IOP
	};

	// Which CPU's lines an ApplyPatches pass writes. A pass for one CPU skips the other CPU's lines
	// and never touches the other CPU's memory interface. ApplyVsyncPatches uses this to apply the
	// IOP lines separately from the EE lines.
	enum class patch_cpu_filter : u8
	{
		Both,
		EEOnly,
		IOPOnly,
	};

	enum patch_data_type : u8
	{
		BYTE_T,
		SHORT_T,
		WORD_T,
		DOUBLE_T,
		EXTENDED_T,
		SHORT_BE_T,
		WORD_BE_T,
		DOUBLE_BE_T,
		BYTES_T
	};

	static constexpr std::array<const char*, 4> s_place_to_string = {{"0", "1", "2", "3"}};
	static constexpr std::array<const char*, 2> s_cpu_to_string = {{"EE", "IOP"}};
	static constexpr std::array<const char*, 9> s_type_to_string = {
		{"byte", "short", "word", "double", "extended", "beshort", "beword", "bedouble", "bytes"}};

	struct PatchCommand
	{
		patch_place_type placetopatch;
		patch_cpu_type cpu;
		patch_data_type type;
		u32 addr;
		u64 data;
		u8* data_ptr;

		// needed because of the pointer
		PatchCommand() { std::memset(static_cast<void*>(this), 0, sizeof(*this)); }
		PatchCommand(const PatchCommand& p) = delete;
		PatchCommand(PatchCommand&& p)
		{
			std::memcpy(static_cast<void*>(this), &p, sizeof(*this));
			p.data_ptr = nullptr;
		}
		~PatchCommand()
		{
			if (data_ptr)
				std::free(data_ptr);
		}

		PatchCommand& operator=(const PatchCommand& p) = delete;
		PatchCommand& operator=(PatchCommand&& p)
		{
			std::memcpy(static_cast<void*>(this), &p, sizeof(*this));
			p.data_ptr = nullptr;
			return *this;
		}

		bool operator==(const PatchCommand& p) const { return std::memcmp(this, &p, sizeof(*this)) == 0; }
		bool operator!=(const PatchCommand& p) const { return std::memcmp(this, &p, sizeof(*this)) != 0; }

		SmallString ToString() const
		{
			return SmallString::from_format("{},{},{},{:08x},{:x}", s_place_to_string[static_cast<u8>(placetopatch)],
				s_cpu_to_string[static_cast<u8>(cpu)], s_type_to_string[static_cast<u8>(type)], addr, data);
		}
	};
	static_assert(sizeof(PatchCommand) == 24, "PatchCommand has extra padding");

	struct DynamicPatchEntry
	{
		u32 offset;
		u32 value;
	};

	struct DynamicPatch
	{
		std::vector<DynamicPatchEntry> pattern;
		std::vector<DynamicPatchEntry> replacement;
	};

	struct PatchInfo
	{
		std::string name;
		std::string description;
		std::string author;

		// This is only populated if all the patch lines in a given group have
		// the same place value.
		std::optional<patch_place_type> place;

		std::string_view GetNamePart() const;
		std::string_view GetNameParentPart() const;
	};

	// Config sections/keys to use to enable patches.
	extern const char* PATCHES_CONFIG_SECTION;
	extern const char* CHEATS_CONFIG_SECTION;
	extern const char* PATCH_ENABLE_CONFIG_KEY;
	extern const char* PATCH_DISABLE_CONFIG_KEY;

	extern std::vector<PatchInfo> GetPatchInfo(const std::string_view serial, u32 crc, bool cheats, bool showAllCRCS, u32* num_unlabelled_patches);

	/// Returns the path to a new cheat/patch pnach for the specified serial and CRC.
	extern std::string GetPnachFilename(const std::string_view serial, u32 crc, bool cheats);

	/// Reloads cheats/patches. If verbose is set, the number of patches loaded will be shown in the OSD.
	extern void ReloadPatches(const std::string& serial, u32 crc, bool reload_files, bool reload_enabled_list, bool verbose, bool verbose_if_changed);

	extern void UpdateActivePatches(bool reload_enabled_list, bool verbose, bool verbose_if_changed, bool apply_new_patches);
	extern void ApplyPatchSettingOverrides();
	extern bool ReloadPatchAffectingOptions();
	extern void UnloadPatches();

	/// Functions for Dynamic EE patching.
	extern void LoadDynamicPatches(const std::vector<DynamicPatch>& patches);
	extern void ApplyDynamicPatches(u32 pc);

	/// Apply all loaded patches that should be applied when the entry point is
	/// being recompiled.
	extern void ApplyBootPatches();

	/// Apply all loaded patches that should be applied during vsync: the ones that write EE
	/// memory, then the ones that write IOP memory.
	extern void ApplyVsyncPatches();

	/// The two halves of ApplyVsyncPatches. The IOP half is a separate call because it has to run
	/// where IOP memory is owned (IopBridge::ApplyVsyncPatches).
	extern void ApplyVsyncPatchesEE();
	extern void ApplyVsyncPatchesIOP();

	/// What patches overwrote, so that turning a patch off can put the game's own bytes back.
	/// PCSX2 never undid patch writes: turning widescreen patches off needed a game restart.
	///
	/// Every real write a patch makes is remembered as (what memory held, what the patch wrote),
	/// refreshed on each later rewrite, so after the game reloads its code at an address the bytes
	/// put back are the reloaded ones. A write is undone only if memory still holds the patch's
	/// bytes: when the game has since written something else there, it is left alone.
	/// Cheats are not journalled: their writes are game state (items, health), not code.
	class UndoJournal
	{
	public:
		/// Writes are recorded by up to 16 bytes; a longer `bytes` patch is split by the caller.
		/// `origin` names the pointer code that made the write, 0 for writes at a fixed address.
		void Record(patch_cpu_type cpu, u32 address, std::span<const u8> before, std::span<const u8> after,
			u64 origin = 0);

		/// Returns true while some active patch still writes [address, address + size).
		using TargetedFn = std::function<bool(patch_cpu_type cpu, u32 address, u32 size, u64 origin)>;

		/// Puts back every remembered [cpu] write that no active patch targets any more and forgets
		/// it. Runs where that CPU's memory may be written (the vsync patch pass of that CPU).
		/// Returns how many were written back.
		u32 Revert(patch_cpu_type cpu, const TargetedFn& targeted, MemoryInterface& memory);

		void Clear();
		size_t Size() const;

	private:
		struct Key
		{
			patch_cpu_type cpu;
			u32 address;
			u32 size;
			bool operator<(const Key& k) const
			{
				return cpu != k.cpu ? cpu < k.cpu : (address != k.address ? address < k.address : size < k.size);
			}
		};
		struct Entry
		{
			std::vector<u8> before;
			std::vector<u8> after;
			u64 origin;
		};

		mutable std::mutex m_mutex; // EE and IOP halves of the vsync patches may run on two threads.
		std::map<Key, Entry> m_entries;
	};

	/// Forwards to [inner] and records every write it makes in [journal]. Patches write through
	/// IdempotentWrite*, which only calls Write* when memory differs, so the journal only sees
	/// writes that change something.
	class JournalingMemory final : public MemoryInterface
	{
	public:
		JournalingMemory(MemoryInterface& inner, UndoJournal& journal, patch_cpu_type cpu)
			: m_inner(inner), m_journal(journal), m_cpu(cpu) {}

		u8 Read8(u32 address, bool* valid = nullptr) override { return m_inner.Read8(address, valid); }
		u16 Read16(u32 address, bool* valid = nullptr) override { return m_inner.Read16(address, valid); }
		u32 Read32(u32 address, bool* valid = nullptr) override { return m_inner.Read32(address, valid); }
		u64 Read64(u32 address, bool* valid = nullptr) override { return m_inner.Read64(address, valid); }
		u128 Read128(u32 address, bool* valid = nullptr) override { return m_inner.Read128(address, valid); }
		bool ReadBytes(u32 address, void* dest, u32 size) override { return m_inner.ReadBytes(address, dest, size); }
		bool CompareBytes(u32 address, const void* src, u32 size) override { return m_inner.CompareBytes(address, src, size); }

		bool Write8(u32 address, u8 value) override { return Journalled(address, &value, sizeof(value), [&] { return m_inner.Write8(address, value); }); }
		bool Write16(u32 address, u16 value) override { return Journalled(address, &value, sizeof(value), [&] { return m_inner.Write16(address, value); }); }
		bool Write32(u32 address, u32 value) override { return Journalled(address, &value, sizeof(value), [&] { return m_inner.Write32(address, value); }); }
		bool Write64(u32 address, u64 value) override { return Journalled(address, &value, sizeof(value), [&] { return m_inner.Write64(address, value); }); }
		bool Write128(u32 address, u128 value) override { return Journalled(address, &value, sizeof(value), [&] { return m_inner.Write128(address, value); }); }
		bool WriteBytes(u32 address, const void* src, u32 size) override;

		/// Names the pointer code whose writes follow; 0 ends it.
		void SetOrigin(u64 origin) { m_origin = origin; }

	private:
		template <typename F>
		bool Journalled(u32 address, const void* value, u32 size, const F& write)
		{
			u8 before[16];
			if (!m_inner.ReadBytes(address, before, size))
				return write();
			if (std::memcmp(before, value, size) == 0)
				return true; // a piece of a `bytes` patch that already matches: nothing to write or undo
			const bool ok = write();
			if (ok)
				m_journal.Record(m_cpu, address, {before, size}, {static_cast<const u8*>(value), size}, m_origin);
			return ok;
		}

		MemoryInterface& m_inner;
		UndoJournal& m_journal;
		patch_cpu_type m_cpu;
		u64 m_origin = 0;
	};

	/// True while some of [patches] writes part of [address, address + size) of [cpu]'s memory, or
	/// contains the pointer code [origin].
	extern bool IsTargetedByPatches(const std::vector<const PatchCommand*>& patches, patch_cpu_type cpu,
		u32 address, u32 size, u64 origin);

	/// Apply the patches from the provided list which have place values that
	/// match the one specified.
	extern void ApplyPatches(
		const std::vector<const PatchCommand*>& patches,
		patch_place_type place,
		EEMemoryInterface& ee,
		IOPMemoryInterface& iop,
		patch_cpu_filter filter = patch_cpu_filter::Both);
	extern void ApplyPatches(
		const std::vector<const PatchCommand*>& patches,
		patch_place_type place,
		MemoryInterface& ee,
		MemoryInterface& iop,
		patch_cpu_filter filter = patch_cpu_filter::Both);
	extern void ApplyPatches(
		const std::vector<const PatchCommand*>& patches,
		patch_place_type place,
		JournalingMemory& ee,
		JournalingMemory& iop,
		patch_cpu_filter filter = patch_cpu_filter::Both);

	// Get the total counts of the active game patches.
	extern u32 GetActiveGameDBPatchesCount();
	extern u32 GetActivePatchesCount();
	extern u32 GetActiveCheatsCount();
	extern u32 GetAllActivePatchesCount();

	extern bool IsGloballyToggleablePatch(const PatchInfo& patch_info);

	extern const char* PlaceToString(std::optional<patch_place_type> place);
} // namespace Patch
