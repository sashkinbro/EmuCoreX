// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

enum class GSBlockHashBackend : u8
{
	XXH3 = 0,
	CRC32 = 1,
	AES = 2,
};

GSBlockHashBackend GSBlockHashGetActiveBackend();
const char* GSBlockHashBackendName(GSBlockHashBackend backend);
bool GSBlockHashHasHardwareAES();
bool GSBlockHashHasHardwareCRC32();

// Ephemeral per-session 64-bit hash of a 256-byte GS local memory block.
// Never persist hashes across processes/devices (backend depends on runtime CPU HWCAP).
u64 GSBlockHash256(const u8* block);
u64 GSBlockHash256Masked(const u8* block, u32 fmsk);

// Explicit backend entry points (for verification / oracle testing).
u64 GSBlockHash256_XXH3(const u8* block);
u64 GSBlockHash256Masked_XXH3(const u8* block, u32 fmsk);
u64 GSBlockHash256_CRC32(const u8* block);
u64 GSBlockHash256Masked_CRC32(const u8* block, u32 fmsk);
u64 GSBlockHash256_AES(const u8* block);
u64 GSBlockHash256Masked_AES(const u8* block, u32 fmsk);
