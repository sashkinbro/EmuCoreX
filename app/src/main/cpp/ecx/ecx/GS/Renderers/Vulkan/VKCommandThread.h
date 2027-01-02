// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include "common/EcxTypes.h"

// The driver's share of the GS thread is mostly hundreds of vkCmd calls a frame, each of them slow on mobile drivers.
// While this runs, the vkCmd entry points only copy their arguments into a ring, and another thread hands them to the
// driver in the same order. The renderer does not know: it calls the same pointers.
//
// - Nobody waits idly: a thread that needs the commands to be in the driver, or room in the ring, replays them itself.
//   On a device where the other thread is on a slow core this ends as the GS thread doing the calls, as before.
// - vkEndCommandBuffer and vkDeviceWaitIdle drain by themselves. Whatever else touches a command buffer behind these
//   pointers (librashader), or destroys at once what recorded commands refer to, has to call Drain() first.
// - The recording thread is the one the renderer is on. It may change from call to call (the GS split in two), as long as
//   the old one is done before the new one begins, which the device asks for anyway. Helper threads call the driver.
namespace Vulkan
{
	/// For the threads the GS thread starts: names the calling one and lets it run on any core. A new thread inherits
	/// the mask of its creator, and with pinning on that is the one core the GS thread is on. A helper never records.
	void EnterHelperThread(const char* name);
} // namespace Vulkan

namespace Vulkan::CommandThread
{
	/// Takes the entry points over. They must be loaded, and not be loaded again until Stop().
	bool Start();
	/// Drains and gives the entry points back.
	void Stop();
	bool IsRunning();
	u32 GetThreadId();

	/// Every command recorded so far is in the driver on return. Recording thread only; free when not running.
	void Drain();

	/// Lets the other thread see everything recorded so far and returns the position behind it. Recording thread only.
	u64 Publish();
	/// Returns when everything before the position is in the driver. Any thread.
	void WaitFor(u64 position);

	struct Stats
	{
		u64 bytes;
		u64 full; // times the recording thread found the ring full and replayed a part of it
		u64 wakes;
	};
	Stats GetStats();
} // namespace Vulkan::CommandThread
