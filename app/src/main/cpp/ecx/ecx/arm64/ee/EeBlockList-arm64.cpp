// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/ee/EeBlockList-arm64.h"

#include "Config.h"
#include "VMManager.h"

#include "common/Console.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include "fmt/format.h"

#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#include "xxhash.h"

#include <cstring>
#include <optional>
#include <string>
#include <unordered_set>

namespace EeBlockList
{
	namespace
	{
		struct FileHeader
		{
			u32 magic;
			u32 version;
			u32 count;
			u32 reserved;
			u64 hash; // of the entries
		};

		constexpr u32 FILE_MAGIC = 0x4C424545; // "EEBL"
		constexpr u32 FILE_VERSION = 1;
		constexpr size_t MAX_ENTRIES = 256 * 1024;
		constexpr u32 MAX_WORDS = 1024; // a block does not leave its 4 KiB page

		std::vector<Entry> s_entries;
		std::unordered_set<u64> s_known;
		std::string s_path;
		size_t s_saved_count = 0;

		u64 Key(const Entry& e)
		{
			return e.hash ^ (static_cast<u64>(e.pc) * 0x9E3779B97F4A7C15ull) ^ (static_cast<u64>(e.words) << 48);
		}

		bool IsValid(const Entry& e)
		{
			return e.pc >= FIRST_PC && e.pc < END_PC && (e.pc & 3) == 0 && e.words != 0 && e.words <= MAX_WORDS &&
				   (e.pc & 0xfff) + e.words * 4 <= 0x1000;
		}

		void Load()
		{
			const std::optional<std::vector<u8>> data = FileSystem::ReadBinaryFile(s_path.c_str());
			FileHeader header;
			if (!data.has_value() || data->size() < sizeof(header))
				return;
			std::memcpy(&header, data->data(), sizeof(header));
			const size_t bytes = data->size() - sizeof(header);
			if (header.magic != FILE_MAGIC || header.version != FILE_VERSION || header.count > MAX_ENTRIES ||
				bytes != header.count * sizeof(Entry) || XXH3_64bits(data->data() + sizeof(header), bytes) != header.hash)
			{
				Console.Warning("EE: the block list '%s' is damaged, starting a new one", s_path.c_str());
				return;
			}
			s_entries.resize(header.count);
			std::memcpy(s_entries.data(), data->data() + sizeof(header), bytes);
			std::erase_if(s_entries, [](const Entry& e) { return !IsValid(e); });
			for (const Entry& e : s_entries)
				s_known.insert(Key(e));
			s_saved_count = s_entries.size();
		}
	} // namespace

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static std::string s_oracle_path;
	extern "C" void EmuCoreXOracleSetEeBlockListPath(const char* path)
	{
		s_oracle_path = path ? path : "";
	}
#endif

	bool SelectGame()
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (!s_oracle_path.empty())
			return Open(s_oracle_path);
#endif
		const std::string serial = VMManager::GetDiscSerial();
		const u32 crc = VMManager::GetCurrentCRC();
		std::string path;
		if (crc != 0 && !EmuFolders::Cache.empty())
		{
			path = Path::Combine(Path::Combine(EmuFolders::Cache, "ee_blocks"),
				fmt::format("{}_{:08X}.bin", Path::SanitizeFileName(serial.empty() ? std::string("elf") : serial), crc));
		}
		return Open(std::move(path));
	}

	bool Open(std::string path)
	{
		if (path != s_path)
		{
			Save();
			s_entries.clear();
			s_known.clear();
			s_saved_count = 0;
			s_path = std::move(path);
			if (!s_path.empty())
				Load();
		}
		return !s_path.empty();
	}

	bool Record(u32 pc, u32 words, const void* code)
	{
		Entry e{pc, words, 0};
		if (s_path.empty() || s_entries.size() >= MAX_ENTRIES || !IsValid(e))
			return true;
		e.hash = HashCode(code, words);
		if (!s_known.insert(Key(e)).second)
			return false;
		s_entries.push_back(e);
		return true;
	}

	const std::vector<Entry>& Entries()
	{
		return s_entries;
	}

	u64 HashCode(const void* code, u32 words)
	{
		return XXH3_64bits(code, words * sizeof(u32));
	}

	void Save()
	{
		if (s_path.empty() || s_entries.size() == s_saved_count)
			return;

		const size_t bytes = s_entries.size() * sizeof(Entry);
		const FileHeader header = {
			FILE_MAGIC, FILE_VERSION, static_cast<u32>(s_entries.size()), 0, XXH3_64bits(s_entries.data(), bytes)};
		std::vector<u8> data(sizeof(header) + bytes);
		std::memcpy(data.data(), &header, sizeof(header));
		std::memcpy(data.data() + sizeof(header), s_entries.data(), bytes);

		// Written beside and renamed, so a killed app leaves the old list.
		const std::string directory(Path::GetDirectory(s_path));
		const std::string temporary = s_path + ".tmp";
		if ((FileSystem::DirectoryExists(directory.c_str()) || FileSystem::CreateDirectoryPath(directory.c_str(), true)) &&
			FileSystem::WriteBinaryFile(temporary.c_str(), data.data(), data.size()) &&
			FileSystem::RenamePath(temporary.c_str(), s_path.c_str()))
		{
			s_saved_count = s_entries.size();
		}
	}
} // namespace EeBlockList
