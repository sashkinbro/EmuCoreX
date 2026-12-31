// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// GSCommandPoolRecycler: first with sets that watch who touches them, then with real pools whose commands have to
// reach the GPU unchanged frame after frame.
#include <atomic>
#include <random>
#include <set>
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
void GSDeviceVK::TestCommandPoolRecycling(void (*check)(bool, const char*))
{
	{
		struct Watched { std::atomic<u32> users{0}; bool clean = true; };
		std::array<Watched, 4> sets;
		std::atomic<u32> clashes{0}, resets{0};
		GSCommandPoolRecycler<Watched*> recycler;
		recycler.Start(&sets[3], [&](Watched*& set) {
			clashes += set->users.fetch_add(1) != 0;
			if (resets.fetch_add(1) % 7 == 0)
				std::this_thread::sleep_for(std::chrono::microseconds(200)); // a slow driver
			set->clean = true;
			set->users.fetch_sub(1);
		});
		std::array<Watched*, 3> frames{&sets[0], &sets[1], &sets[2]};
		std::mt19937 rng(20261229);
		u32 given = 0, refused = 0, dirty = 0;
		for (u32 i = 0; i < 10000; i++)
		{
			Watched*& frame = frames[i % 3];
			if (recycler.Exchange(frame))
				given++;
			else
			{
				refused++;
				frame->clean = true;
			}
			clashes += frame->users.fetch_add(1) != 0;
			dirty += !frame->clean;
			frame->clean = false; // recorded into
			if (rng() % 4 == 0)
				std::this_thread::sleep_for(std::chrono::microseconds(1));
			frame->users.fetch_sub(1);
		}
		Watched* const last = recycler.Stop();
		std::set<Watched*> distinct{frames[0], frames[1], frames[2], last};
		std::printf("GS_POOL_RECYCLER given=%u refused=%u resets=%u dirty=%u clashes=%u\n", given, refused, resets.load(), dirty, clashes.load());
		check(clashes == 0, "GS command pool recycler never touches a set the GS thread records into");
		check(dirty == 0, "GS command pool recycler gives out only sets that were reset");
		check(resets == given && last && last->clean && distinct.size() == 4 && !recycler.IsRunning(), "GS command pool recycler stops with every set accounted for and the last one reset");
		check(given > 200 && refused > 10, "GS command pool recycler test meets both a ready and a busy spare set");
		check(!recycler.Exchange(frames[0]) && recycler.Stop() == nullptr, "GS command pool recycler without a thread leaves the reset to the caller");
	}

	check(m_allocator && !m_pool_recycler.IsRunning(), "GS command pool recycling starts from the initialized restart fixture");
	if (!m_allocator || m_pool_recycler.IsRunning()) return;
	EndRenderPass();
	constexpr u32 frames = 600, words = 64;
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation allocation = VK_NULL_HANDLE;
	VmaAllocationInfo info{};
	const VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, frames * words * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE};
	VmaAllocationCreateInfo aci = {};
	aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
	aci.usage = VMA_MEMORY_USAGE_GPU_TO_CPU;
	if (vmaCreateBuffer(m_allocator, &bci, &aci, &buffer, &allocation, &info) != VK_SUCCESS)
	{
		check(false, "GS command pool recycling creates its readback buffer");
		return;
	}
	const u32 old_draws = m_draws_in_command_buffer;
	// The same frames without the thread are the control: a fault there would be the test's or the driver's.
	for (const bool recycle : {false, true, true})
	{
		std::memset(info.pMappedData, 0, bci.size);
		vmaFlushAllocation(m_allocator, allocation, 0, bci.size);
		if (recycle)
			check(StartPoolRecycler() && m_pool_recycler.IsRunning(), "GS command pool recycling creates its spare pool and thread");
		u32 swapped = 0, kept = 0;
		std::set<VkCommandPool> pools;
		for (u32 frame = 0; frame < frames; frame++)
		{
			// Frames too short to be worth a hand-over come between the long ones.
			const bool heavy = frame % 5 != 4;
			for (u32 word = 0; word < words; word++)
			{
				// Not vkCmdFillBuffer: Adreno 750 loses a fill of four bytes at every 64 KiB.
				const u32 value = frame * 0x10001u + word * 0x9e3779b9u + 1;
				vkCmdUpdateBuffer(GetCurrentCommandBuffer(), buffer, (frame * words + word) * 4, 4, &value);
			}
			{
				const VkMemoryBarrier host = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
				vkCmdPipelineBarrier(GetCurrentCommandBuffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
			}
			m_draws_in_command_buffer = heavy ? MIN_DRAWS_TO_RECYCLE : MIN_DRAWS_TO_RECYCLE - 1;
			const FrameResources& next = m_frame_resources[(m_current_frame + 1) % NUM_COMMAND_BUFFERS];
			const VkCommandPool before = next.command_pool;
			const bool was_heavy = next.recorded_draws >= MIN_DRAWS_TO_RECYCLE;
			ExecuteCommandBuffer(frame % 50 == 49);
			pools.insert(m_frame_resources[m_current_frame].command_pool);
			const bool swap = m_frame_resources[m_current_frame].command_pool != before;
			swapped += swap;
			kept += !swap;
			if (swap && !was_heavy)
				check(false, "GS short frames reset their own pool");
		}
		m_draws_in_command_buffer = old_draws;
		ExecuteCommandBuffer(true);
		vmaInvalidateAllocation(m_allocator, allocation, 0, bci.size);
		u32 wrong = 0;
		for (u32 frame = 0; frame < frames; frame++)
			for (u32 word = 0; word < words; word++)
			{
				const u32 got = static_cast<const u32*>(info.pMappedData)[frame * words + word], want = frame * 0x10001u + word * 0x9e3779b9u + 1;
				if (got != want && wrong++ < 4)
					std::printf("GS_POOL_WRONG recycle=%u frame=%u word=%u got=%08x want=%08x\n", recycle, frame, word, got, want);
			}
		std::printf("GS_POOL_RECYCLING recycle=%u frames=%u swapped=%u kept=%u pools=%zu wrong=%u\n", recycle, frames, swapped, kept, pools.size(), wrong);
		check(wrong == 0 && !m_last_submit_failed, "GS commands of every frame reach the GPU with and without recycled pools");
		if (recycle)
			check(swapped > 100 && kept >= frames / 5 && pools.size() == NUM_COMMAND_BUFFERS + 1, "GS command pools go round through the spare one");
		else
			check(swapped == 0 && pools.size() == NUM_COMMAND_BUFFERS, "GS frames reset their own pools without the thread");
		vkDeviceWaitIdle(m_device);
		StopPoolRecycler();
		check(!m_pool_recycler.IsRunning(), "GS command pool recycling stops with the device");
	}
	vmaDestroyBuffer(m_allocator, buffer, allocation);
}
#endif
