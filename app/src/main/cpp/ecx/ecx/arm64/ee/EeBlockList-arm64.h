// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/EcxDefs.h"

#include <string>
#include <vector>

// The EE blocks a game has run, kept between sessions in <cache>/ee_blocks/<serial>_<crc>.bin.
//
// No host code is stored: the list says where the game's code starts and what it looked like. The recompiler goes over
// it before the game needs the blocks, so that compiling does not take time from a frame. A block is compiled ahead only
// when guest memory holds the very code that was seen there, so a stale or damaged list costs time and nothing else.
//
// EE thread only.
namespace EeBlockList
{
	struct Entry
	{
		u32 pc;
		u32 words;
		u64 hash; // XXH3 of the guest code
	};

	// Only game code in the directly mapped RAM; the kernel's pages are written to all the time.
	static constexpr u32 FIRST_PC = 0x00100000;
	static constexpr u32 END_PC = 0x02000000;

	// Follows the running game. False when there is no game to keep a list for.
	bool SelectGame();

	// Changes to the list in this file, empty for none. The one before is saved.
	bool Open(std::string path);

	// Adds a compiled block. Returns false if the list has it already.
	bool Record(u32 pc, u32 words, const void* code);

	// In the order the blocks were first compiled. That order matters: a block ends where another one starts.
	const std::vector<Entry>& Entries();

	u64 HashCode(const void* code, u32 words);

	// Writes the list if it has grown.
	void Save();
} // namespace EeBlockList
