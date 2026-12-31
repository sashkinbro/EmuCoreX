// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Frames ended and submitted by the present thread, mixed with submits and waits of the GS thread. Every frame copies
// what the frame before it left, so a frame out of order, lost or sent twice shows in the buffer.
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
namespace GSAsyncSubmitOracle
{
	inline PFN_vkQueueSubmit real_submit;
	inline PFN_vkEndCommandBuffer real_end;
	inline PFN_vkGetFenceStatus real_status;
	inline std::atomic<u32> submits_here, submits_there, ends_there, inside, overlaps, early_status, slow, reject;
	inline std::atomic<VkFence> pending_fence;
	inline std::thread::id gs_thread;
	inline VKAPI_ATTR VkResult VKAPI_CALL End(VkCommandBuffer buffer)
	{
		if (std::this_thread::get_id() != gs_thread)
		{
			ends_there++;
			if (slow.load() && ends_there % 3 == 0)
				std::this_thread::sleep_for(std::chrono::microseconds(300)); // the GS thread gets ahead
		}
		return real_end(buffer);
	}
	inline VKAPI_ATTR VkResult VKAPI_CALL Submit(VkQueue queue, u32 count, const VkSubmitInfo* info, VkFence fence)
	{
		overlaps += inside.fetch_add(1) != 0; // the queue is externally synchronised
		((std::this_thread::get_id() == gs_thread) ? submits_here : submits_there)++;
		pending_fence = fence;
		const VkResult res = reject.load() ? VK_ERROR_OUT_OF_DEVICE_MEMORY : real_submit(queue, count, info, fence);
		pending_fence = VK_NULL_HANDLE;
		inside.fetch_sub(1);
		return res;
	}
	inline VKAPI_ATTR VkResult VKAPI_CALL Status(VkDevice device, VkFence fence)
	{
		early_status += pending_fence.load() == fence; // so is the fence while it is being submitted
		return real_status(device, fence);
	}
}

void GSDeviceVK::TestAsyncSubmit(void (*check)(bool, const char*))
{
	using namespace GSAsyncSubmitOracle;
	check(m_allocator && !m_present_thread.joinable() && !m_last_submit_failed, "GS async submit starts from the initialized restart fixture");
	if (!m_allocator || m_present_thread.joinable() || m_last_submit_failed) return;
	EndRenderPass();
	ExecuteCommandBuffer(true);
	constexpr u32 frames = 1200;
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation allocation = VK_NULL_HANDLE;
	VmaAllocationInfo info{};
	const VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, (frames + 1) * 4,
		VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE};
	VmaAllocationCreateInfo aci = {};
	aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
	aci.usage = VMA_MEMORY_USAGE_GPU_TO_CPU;
	if (vmaCreateBuffer(m_allocator, &bci, &aci, &buffer, &allocation, &info) != VK_SUCCESS)
	{
		check(false, "GS async submit creates its readback buffer");
		return;
	}
	std::memset(info.pMappedData, 0xff, bci.size);
	vmaFlushAllocation(m_allocator, allocation, 0, bci.size);
	const auto old = std::make_tuple(m_async_present_enabled, m_test_async_submit, m_draws_in_command_buffer);
	real_submit = std::exchange(vkQueueSubmit, Submit);
	real_end = std::exchange(vkEndCommandBuffer, End);
	real_status = std::exchange(vkGetFenceStatus, Status);
	gs_thread = std::this_thread::get_id();
	submits_here = submits_there = ends_there = inside = overlaps = early_status = reject = 0;
	pending_fence = VK_NULL_HANDLE;
	slow = 1;
	m_async_present_enabled = true;
	StartPoolRecycler();
	std::mt19937 rng(20261229);
	const auto barrier = [&](VkAccessFlags to, VkPipelineStageFlags stage) {
		const VkMemoryBarrier b = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, to};
		vkCmdPipelineBarrier(GetCurrentCommandBuffer(), VK_PIPELINE_STAGE_TRANSFER_BIT, stage, 0, 1, &b, 0, nullptr, 0, nullptr);
	};
	u32 asked = 0, waited = 0, stale = 0, cleanups = 0;
	for (u32 frame = 0; frame < frames; frame++)
	{
		barrier(VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		const VkBufferCopy copy = {0, (frame + 1) * 4, 4}; // what the frame before left
		vkCmdCopyBuffer(GetCurrentCommandBuffer(), buffer, buffer, 1, &copy);
		barrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		vkCmdUpdateBuffer(GetCurrentCommandBuffer(), buffer, 0, 4, &frame);
		barrier(VK_ACCESS_HOST_READ_BIT, VK_PIPELINE_STAGE_HOST_BIT);
		const u64 counter = GetCurrentFenceCounter();
		m_frame_resources[m_current_frame].cleanup_resources.push_back([&] { cleanups++; });
		m_draws_in_command_buffer = MIN_DRAWS_TO_RECYCLE;
		const u32 what = rng() % 8;
		m_test_async_submit = what < 5;
		asked += m_test_async_submit;
		const bool wait = what == 7;
		ExecuteCommandBuffer(wait);
		if (wait || what == 4)
		{
			// Right after the hand-over the frame may still be with the other thread.
			WaitForFenceCounter(counter);
			vmaInvalidateAllocation(m_allocator, allocation, 0, bci.size);
			stale += m_completed_fence_counter < counter || *static_cast<const u32*>(info.pMappedData) != frame;
			waited++;
		}
		else if (what == 3)
			ScanForCommandBufferCompletion();
	}
	m_test_async_submit = false;
	ExecuteCommandBuffer(true);
	vmaInvalidateAllocation(m_allocator, allocation, 0, bci.size);
	u32 wrong = 0;
	for (u32 frame = 0; frame < frames; frame++)
		wrong += static_cast<const u32*>(info.pMappedData)[frame + 1] != frame - 1;
	std::printf("GS_ASYNC_SUBMIT frames=%u asked=%u there=%u here=%u waited=%u stale=%u wrong=%u overlaps=%u early=%u cleanups=%u\n", frames,
		asked, submits_there.load(), submits_here.load(), waited, stale, wrong, overlaps.load(), early_status.load(), cleanups);
	check(wrong == 0, "GS frames reach the queue in order whoever submits them");
	check(stale == 0 && waited > 100, "GS waits for a frame the present thread has yet to submit");
	check(overlaps == 0 && early_status == 0, "GS queue and fences are never used by two threads at once");
	check(submits_there == asked && asked > 500 && submits_here == frames - asked + 1 && ends_there == asked, "GS async submit sends each frame once, from the thread that has to");
	check(cleanups == frames && !m_last_submit_failed, "GS async submit releases every frame's resources");

	// A rejected frame must not be waited for, and has to be told as a lost device.
	reject = 1;
	const u64 lost = GetCurrentFenceCounter();
	m_test_async_submit = true;
	ExecuteCommandBuffer(false);
	WaitForFenceCounter(lost);
	reject = 0;
	check(m_last_submit_failed && m_completed_fence_counter < lost, "GS async submit reports a rejected frame and does not wait for its fence");
	StopPresentThread();
	std::tie(m_async_present_enabled, m_test_async_submit, m_draws_in_command_buffer) = old;
	vkQueueSubmit = real_submit;
	vkEndCommandBuffer = real_end;
	vkGetFenceStatus = real_status;
	// The fixture goes on with a frame that did reach the GPU.
	vkDeviceWaitIdle(m_device);
	m_last_submit_failed = false;
	m_present_submit_failed = false;
	m_rejected_counter = 0;
	for (FrameResources& frame : m_frame_resources)
	{
		if (frame.fence_counter != lost) continue;
		const VkSubmitInfo empty = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
		check(vkQueueSubmit(m_graphics_queue, 1, &empty, frame.fence) == VK_SUCCESS, "GS async submit gives the rejected frame's fence back");
	}
	ExecuteCommandBuffer(true);
	StopPoolRecycler();
	check(!m_present_thread.joinable() && !m_last_submit_failed, "GS async submit leaves the fixture as it was");
	vmaDestroyBuffer(m_allocator, buffer, allocation);
}
#endif
