// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/EcxDefs.h"

// Loops of several blocks in which the guest only waits: they read memory and compare until an interrupt changes
// something. (A loop of one block is found by its recompiler itself, see s_nBlockFF.) The first block of such a loop
// takes a turn of it here before running it. If the turn comes back to the same place with the same registers, so will
// all the others up to the next event, and the time goes on to that event at once.
struct EeWaitLoop
{
	s32 pause; // how many more times to run the block without asking; it counts down
	u32 start;
	u32 misses; // turns in a row that did not come back unchanged
};

// Can code from `start` on come back to it without doing anything but reads and arithmetic, and without a register that
// one turn changes for the next one? Only for the lowest block of a loop, so that not every block of it asks.
bool recIsWaitLoop(u32 start);

// Null when there is no room for more.
EeWaitLoop* recNewWaitLoop(u32 start);
void recForgetWaitLoops();

// Takes a turn with the registers of the guest, leaving them alone. Nonzero if it changes nothing.
extern "C" u32 recTurnOfWaitLoop(EeWaitLoop* loop);
