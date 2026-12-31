// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Vulkan::CommandThread: the same random commands go to a driver that writes everything down, first directly and then
// through the thread. What the driver was told, down to the last array, has to be the same bytes in the same order.
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
namespace VKCommandThreadOracle
{
	inline std::vector<u8> told;
	inline u32 calls, other_thread_calls;
	inline std::atomic<std::thread::id> gs_thread;
	inline std::atomic<u32> slow;

	template <typename T>
	void Put(const T& value)
	{
		const u8* const bytes = reinterpret_cast<const u8*>(&value);
		told.insert(told.end(), bytes, bytes + sizeof(T));
	}
	template <typename T>
	void PutArray(const T* values, u32 count)
	{
		Put(count);
		for (u32 i = 0; i < count; i++)
			Put(values[i]);
	}
	inline void Call(u32 id, VkCommandBuffer cb)
	{
		calls++;
		other_thread_calls += std::this_thread::get_id() != gs_thread;
		if (slow.load(std::memory_order_relaxed) && calls % 512 == 0 && std::this_thread::get_id() != gs_thread)
			std::this_thread::sleep_for(std::chrono::microseconds(400)); // the ring fills up
		Put(id);
		Put(cb);
	}

	inline VKAPI_ATTR void VKAPI_CALL Bind(VkCommandBuffer cb, VkPipelineBindPoint p, VkPipeline v) { Call(1, cb); Put(p); Put(v); }
	inline VKAPI_ATTR void VKAPI_CALL Line(VkCommandBuffer cb, float v) { Call(2, cb); Put(v); }
	inline VKAPI_ATTR void VKAPI_CALL Index(VkCommandBuffer cb, VkBuffer b, VkDeviceSize o, VkIndexType t) { Call(3, cb); Put(b); Put(o); Put(t); }
	inline VKAPI_ATTR void VKAPI_CALL DrawCall(VkCommandBuffer cb, u32 a, u32 b, u32 c, u32 d) { Call(4, cb); Put(a); Put(b); Put(c); Put(d); }
	inline VKAPI_ATTR void VKAPI_CALL Indexed(VkCommandBuffer cb, u32 a, u32 b, u32 c, s32 d, u32 e) { Call(5, cb); Put(a); Put(b); Put(c); Put(d); Put(e); }
	inline VKAPI_ATTR void VKAPI_CALL EndPass(VkCommandBuffer cb) { Call(6, cb); }
	inline VKAPI_ATTR void VKAPI_CALL Viewport(VkCommandBuffer cb, u32 f, u32 n, const VkViewport* v) { Call(7, cb); Put(f); PutArray(v, n); }
	inline VKAPI_ATTR void VKAPI_CALL Scissor(VkCommandBuffer cb, u32 f, u32 n, const VkRect2D* v) { Call(8, cb); Put(f); PutArray(v, n); }
	inline VKAPI_ATTR void VKAPI_CALL Blend(VkCommandBuffer cb, const float v[4]) { Call(9, cb); PutArray(v, 4); }
	inline VKAPI_ATTR void VKAPI_CALL Sets(VkCommandBuffer cb, VkPipelineBindPoint p, VkPipelineLayout l, u32 f, u32 n, const VkDescriptorSet* s, u32 m, const u32* o)
	{ Call(10, cb); Put(p); Put(l); Put(f); PutArray(s, n); PutArray(o, m); }
	inline VKAPI_ATTR void VKAPI_CALL Vertex(VkCommandBuffer cb, u32 f, u32 n, const VkBuffer* b, const VkDeviceSize* o) { Call(11, cb); Put(f); PutArray(b, n); PutArray(o, n); }
	inline VKAPI_ATTR void VKAPI_CALL CopyB(VkCommandBuffer cb, VkBuffer a, VkBuffer b, u32 n, const VkBufferCopy* r) { Call(12, cb); Put(a); Put(b); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL CopyI(VkCommandBuffer cb, VkImage a, VkImageLayout la, VkImage b, VkImageLayout lb, u32 n, const VkImageCopy* r)
	{ Call(13, cb); Put(a); Put(la); Put(b); Put(lb); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL Blit(VkCommandBuffer cb, VkImage a, VkImageLayout la, VkImage b, VkImageLayout lb, u32 n, const VkImageBlit* r, VkFilter f)
	{ Call(14, cb); Put(a); Put(la); Put(b); Put(lb); PutArray(r, n); Put(f); }
	inline VKAPI_ATTR void VKAPI_CALL BufferToImage(VkCommandBuffer cb, VkBuffer a, VkImage b, VkImageLayout l, u32 n, const VkBufferImageCopy* r)
	{ Call(15, cb); Put(a); Put(b); Put(l); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL ImageToBuffer(VkCommandBuffer cb, VkImage a, VkImageLayout l, VkBuffer b, u32 n, const VkBufferImageCopy* r)
	{ Call(16, cb); Put(a); Put(l); Put(b); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL UpdateB(VkCommandBuffer cb, VkBuffer b, VkDeviceSize o, VkDeviceSize n, const void* d)
	{ Call(17, cb); Put(b); Put(o); PutArray(static_cast<const u8*>(d), static_cast<u32>(n)); }
	inline VKAPI_ATTR void VKAPI_CALL ClearC(VkCommandBuffer cb, VkImage i, VkImageLayout l, const VkClearColorValue* c, u32 n, const VkImageSubresourceRange* r)
	{ Call(18, cb); Put(i); Put(l); Put(*c); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL ClearD(VkCommandBuffer cb, VkImage i, VkImageLayout l, const VkClearDepthStencilValue* c, u32 n, const VkImageSubresourceRange* r)
	{ Call(19, cb); Put(i); Put(l); Put(*c); PutArray(r, n); }
	inline VKAPI_ATTR void VKAPI_CALL ClearA(VkCommandBuffer cb, u32 n, const VkClearAttachment* a, u32 m, const VkClearRect* r) { Call(20, cb); PutArray(a, n); PutArray(r, m); }
	inline VKAPI_ATTR void VKAPI_CALL Barrier(VkCommandBuffer cb, VkPipelineStageFlags s, VkPipelineStageFlags t, VkDependencyFlags f, u32 a, const VkMemoryBarrier* m,
		u32 b, const VkBufferMemoryBarrier* bs, u32 c, const VkImageMemoryBarrier* is)
	{
		Call(21, cb); Put(s); Put(t); Put(f);
		Put(a);
		for (u32 i = 0; i < a; i++) { Put(m[i].pNext != nullptr); Put(m[i].srcAccessMask); Put(m[i].dstAccessMask); }
		PutArray(bs, b);
		PutArray(is, c);
	}
	inline VKAPI_ATTR void VKAPI_CALL Constants(VkCommandBuffer cb, VkPipelineLayout l, VkShaderStageFlags s, u32 o, u32 n, const void* d)
	{ Call(22, cb); Put(l); Put(s); Put(o); PutArray(static_cast<const u8*>(d), n); }
	inline VKAPI_ATTR void VKAPI_CALL BeginPass(VkCommandBuffer cb, const VkRenderPassBeginInfo* i, VkSubpassContents c)
	{ Call(23, cb); Put(i->sType); Put(i->pNext != nullptr); Put(i->renderPass); Put(i->framebuffer); Put(i->renderArea); PutArray(i->pClearValues, i->clearValueCount); Put(c); }
	inline VKAPI_ATTR void VKAPI_CALL Feedback(VkCommandBuffer cb, VkImageAspectFlags a) { Call(24, cb); Put(a); }
	inline VKAPI_ATTR void VKAPI_CALL Push(VkCommandBuffer cb, VkPipelineBindPoint p, VkPipelineLayout l, u32 s, u32 n, const VkWriteDescriptorSet* w)
	{
		Call(25, cb); Put(p); Put(l); Put(s); Put(n);
		for (u32 i = 0; i < n; i++)
		{
			Put(w[i].dstBinding); Put(w[i].descriptorType);
			if (w[i].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || w[i].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER)
				PutArray(w[i].pBufferInfo, w[i].descriptorCount);
			else if (w[i].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER)
				PutArray(w[i].pTexelBufferView, w[i].descriptorCount);
			else
				PutArray(w[i].pImageInfo, w[i].descriptorCount);
		}
	}
	inline VKAPI_ATTR void VKAPI_CALL Label(VkCommandBuffer cb, const VkDebugUtilsLabelEXT* l) { Call(26, cb); PutArray(l->pLabelName, static_cast<u32>(std::strlen(l->pLabelName))); }
	inline VKAPI_ATTR void VKAPI_CALL Stamp(VkCommandBuffer cb, VkPipelineStageFlagBits s, VkQueryPool p, u32 q) { Call(27, cb); Put(s); Put(p); Put(q); }
	inline VKAPI_ATTR VkResult VKAPI_CALL Begin(VkCommandBuffer cb, const VkCommandBufferBeginInfo* i) { Call(28, cb); Put(i->sType); Put(i->flags); return VK_SUCCESS; }
	inline VKAPI_ATTR VkResult VKAPI_CALL End(VkCommandBuffer cb) { Call(29, cb); return VK_ERROR_TOO_MANY_OBJECTS; }

	// Arrays of one call, filled at random and spoilt as soon as the call returns.
	struct Arrays
	{
		std::mt19937_64& rng;
		alignas(16) u8 memory[4][24 * 1024];
		u32 used[4]{};
		template <typename T>
		T* Make(u32 slot, u32 count)
		{
			static_assert(sizeof(T) <= 128);
			used[slot] = sizeof(T) * count;
			pxAssertRel(used[slot] <= sizeof(memory[slot]), "test array");
			for (u32 i = 0; i < used[slot]; i += 8)
			{
				const u64 value = rng();
				std::memcpy(memory[slot] + i, &value, 8);
			}
			return reinterpret_cast<T*>(memory[slot]);
		}
		void Spoil()
		{
			for (u32 slot = 0; slot < 4; slot++)
				std::memset(memory[slot], 0xdd, std::exchange(used[slot], 0));
		}
	};

	template <typename T>
	T Handle(std::mt19937_64& rng) { return (T)(rng() | 1); }

	// Returns how many drains left something behind. With `hops` the renderer changes its thread all the time.
	inline u32 Play(u32 seed, u32 count, bool hops = false)
	{
		std::mt19937_64 rng(seed);
		u32 issued = calls, wrong = 0;
		const auto arrays = std::make_unique<Arrays>(Arrays{rng, {}, {}});
		Arrays& a = *arrays;
		const VkBaseInStructure chained{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr};
		const auto play = [&](u32 from, u32 to) { gs_thread = std::this_thread::get_id();
		for (u32 i = from; i < to; i++)
		{
			const VkCommandBuffer cb = Handle<VkCommandBuffer>(rng);
			// Mostly a few, sometimes none, sometimes more than a packet may hold.
			const u32 n = (rng() % 9000 == 0) ? 150 : static_cast<u32>(rng() % 5);
			const u32 m = static_cast<u32>(rng() % 4);
			switch (rng() % 30)
			{
				case 0: vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Handle<VkPipeline>(rng)); break;
				case 1: vkCmdSetLineWidth(cb, static_cast<float>(rng() % 100)); break;
				case 2: vkCmdBindIndexBuffer(cb, Handle<VkBuffer>(rng), rng(), VK_INDEX_TYPE_UINT16); break;
				case 3: vkCmdDraw(cb, static_cast<u32>(rng()), 1, static_cast<u32>(rng()), 2); break;
				case 4: case 5: case 6: vkCmdDrawIndexed(cb, static_cast<u32>(rng()), 1, static_cast<u32>(rng()), static_cast<s32>(rng()), 3); break;
				case 7: vkCmdEndRenderPass(cb); break;
				case 8: vkCmdSetViewport(cb, m, n, a.Make<VkViewport>(0, n)); break;
				case 9: vkCmdSetScissor(cb, m, n, a.Make<VkRect2D>(0, n)); break;
				case 10: vkCmdSetBlendConstants(cb, a.Make<float>(0, 4)); break;
				case 11: vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Handle<VkPipelineLayout>(rng), m, n, a.Make<VkDescriptorSet>(0, n), m, a.Make<u32>(1, m)); break;
				case 12: vkCmdBindVertexBuffers(cb, m, n, a.Make<VkBuffer>(0, n), a.Make<VkDeviceSize>(1, n)); break;
				case 13: vkCmdCopyBuffer(cb, Handle<VkBuffer>(rng), Handle<VkBuffer>(rng), n, a.Make<VkBufferCopy>(0, n)); break;
				case 14: vkCmdCopyImage(cb, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, a.Make<VkImageCopy>(0, n)); break;
				case 15: vkCmdBlitImage(cb, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, a.Make<VkImageBlit>(0, n), VK_FILTER_LINEAR); break;
				case 16: vkCmdCopyBufferToImage(cb, Handle<VkBuffer>(rng), Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, n, a.Make<VkBufferImageCopy>(0, n)); break;
				case 17: vkCmdCopyImageToBuffer(cb, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, Handle<VkBuffer>(rng), n, a.Make<VkBufferImageCopy>(0, n)); break;
				case 18: vkCmdUpdateBuffer(cb, Handle<VkBuffer>(rng), rng(), n * 100, a.Make<u8>(0, n * 100)); break;
				case 19: vkCmdClearColorImage(cb, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, a.Make<VkClearColorValue>(0, 1), n, a.Make<VkImageSubresourceRange>(1, n)); break;
				case 20: vkCmdClearDepthStencilImage(cb, Handle<VkImage>(rng), VK_IMAGE_LAYOUT_GENERAL, a.Make<VkClearDepthStencilValue>(0, 1), n, a.Make<VkImageSubresourceRange>(1, n)); break;
				case 21: vkCmdClearAttachments(cb, n, a.Make<VkClearAttachment>(0, n), m, a.Make<VkClearRect>(1, m)); break;
				case 22:
				{
					VkMemoryBarrier* const memory = a.Make<VkMemoryBarrier>(0, m);
					for (u32 k = 0; k < m; k++)
						memory[k].pNext = (rng() % 1000 == 0) ? &chained : nullptr; // not copied: has to go in place
					VkBufferMemoryBarrier* const buffers = a.Make<VkBufferMemoryBarrier>(1, n);
					for (u32 k = 0; k < n; k++)
						buffers[k].pNext = nullptr;
					VkImageMemoryBarrier* const images = a.Make<VkImageMemoryBarrier>(2, n);
					for (u32 k = 0; k < n; k++)
						images[k].pNext = nullptr;
					vkCmdPipelineBarrier(cb, 1, 2, 3, m, memory, n, buffers, n, images);
					break;
				}
				case 23: vkCmdPushConstants(cb, Handle<VkPipelineLayout>(rng), 1, m * 4, n * 12, a.Make<u8>(0, n * 12)); break;
				case 24:
				{
					VkRenderPassBeginInfo* const info = a.Make<VkRenderPassBeginInfo>(0, 1);
					info->pNext = (rng() % 300 == 0) ? &chained : nullptr;
					info->clearValueCount = n;
					info->pClearValues = a.Make<VkClearValue>(1, n);
					vkCmdBeginRenderPass(cb, info, VK_SUBPASS_CONTENTS_INLINE);
					break;
				}
				case 25: vkCmdSetAttachmentFeedbackLoopEnableEXT(cb, static_cast<u32>(rng())); break;
				case 26:
				{
					VkWriteDescriptorSet* const writes = a.Make<VkWriteDescriptorSet>(0, m);
					for (u32 k = 0; k < m; k++)
					{
						static constexpr VkDescriptorType types[] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER};
						writes[k].pNext = nullptr;
						writes[k].descriptorType = types[k % 3];
						writes[k].descriptorCount = n;
						// Only the one that belongs to the type may be looked at.
						writes[k].pImageInfo = (k % 3 == 0) ? a.Make<VkDescriptorImageInfo>(1, n) : reinterpret_cast<const VkDescriptorImageInfo*>(8);
						writes[k].pBufferInfo = (k % 3 == 1) ? a.Make<VkDescriptorBufferInfo>(2, n) : reinterpret_cast<const VkDescriptorBufferInfo*>(8);
						writes[k].pTexelBufferView = (k % 3 == 2) ? a.Make<VkBufferView>(3, n) : reinterpret_cast<const VkBufferView*>(8);
					}
					vkCmdPushDescriptorSetKHR(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Handle<VkPipelineLayout>(rng), 0, m, writes);
					break;
				}
				case 27:
				{
					if (rng() % 300 != 0) // goes in place, which drains
					{
						vkCmdEndRenderPass(cb);
						break;
					}
					const VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT, nullptr, "label", {}};
					vkCmdBeginDebugUtilsLabelEXT(cb, &label);
					break;
				}
				case 28: vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, Handle<VkQueryPool>(rng), static_cast<u32>(rng())); break;
				case 29:
				{
					const VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, static_cast<u32>(rng()), nullptr};
					vkBeginCommandBuffer(cb, &info);
					break;
				}
			}
			issued++;
			a.Spoil();
			// Ending has to find everything in the driver, and its own result has to come back.
			const u32 pause = static_cast<u32>(rng() % 9000);
			if (pause == 0)
				Vulkan::CommandThread::Drain();
			else if (pause == 1)
			{
				wrong += vkEndCommandBuffer(cb) != VK_ERROR_TOO_MANY_OBJECTS;
				issued++;
			}
			if (pause < 2)
				wrong += calls != issued;
		} };
		constexpr u32 stay = 97;
		for (u32 i = 0; i < count; i += hops ? stay : count)
		{
			const u32 to = hops ? std::min(i + stay, count) : count;
			if (hops && (i / stay) & 1)
				std::thread(play, i, to).join();
			else
				play(i, to);
		}
		return wrong;
	}
}

void GSDeviceVK::TestCommandThread(void (*check)(bool, const char*))
{
	using namespace VKCommandThreadOracle;
	check(!Vulkan::CommandThread::IsRunning(), "VK command thread test starts without the thread");
	if (Vulkan::CommandThread::IsRunning()) return;
	Vulkan::CommandThread::Drain(); // free without it
	const auto pointers = [] {
		return std::tie(vkCmdBindPipeline, vkCmdSetLineWidth, vkCmdBindIndexBuffer, vkCmdDraw, vkCmdDrawIndexed, vkCmdEndRenderPass, vkCmdSetViewport,
			vkCmdSetScissor, vkCmdSetBlendConstants, vkCmdBindDescriptorSets, vkCmdBindVertexBuffers, vkCmdCopyBuffer, vkCmdCopyImage, vkCmdBlitImage,
			vkCmdCopyBufferToImage, vkCmdCopyImageToBuffer, vkCmdUpdateBuffer, vkCmdClearColorImage, vkCmdClearDepthStencilImage, vkCmdClearAttachments,
			vkCmdPipelineBarrier, vkCmdPushConstants, vkCmdBeginRenderPass, vkCmdSetAttachmentFeedbackLoopEnableEXT, vkCmdPushDescriptorSetKHR,
			vkCmdBeginDebugUtilsLabelEXT, vkCmdWriteTimestamp, vkBeginCommandBuffer, vkEndCommandBuffer);
	};
	using Table = std::tuple<PFN_vkCmdBindPipeline, PFN_vkCmdSetLineWidth, PFN_vkCmdBindIndexBuffer, PFN_vkCmdDraw, PFN_vkCmdDrawIndexed, PFN_vkCmdEndRenderPass,
		PFN_vkCmdSetViewport, PFN_vkCmdSetScissor, PFN_vkCmdSetBlendConstants, PFN_vkCmdBindDescriptorSets, PFN_vkCmdBindVertexBuffers, PFN_vkCmdCopyBuffer,
		PFN_vkCmdCopyImage, PFN_vkCmdBlitImage, PFN_vkCmdCopyBufferToImage, PFN_vkCmdCopyImageToBuffer, PFN_vkCmdUpdateBuffer, PFN_vkCmdClearColorImage,
		PFN_vkCmdClearDepthStencilImage, PFN_vkCmdClearAttachments, PFN_vkCmdPipelineBarrier, PFN_vkCmdPushConstants, PFN_vkCmdBeginRenderPass,
		PFN_vkCmdSetAttachmentFeedbackLoopEnableEXT, PFN_vkCmdPushDescriptorSetKHR, PFN_vkCmdBeginDebugUtilsLabelEXT, PFN_vkCmdWriteTimestamp,
		PFN_vkBeginCommandBuffer, PFN_vkEndCommandBuffer>;
	const Table old = pointers();
	const Table mock{Bind, Line, Index, DrawCall, Indexed, EndPass, Viewport, Scissor, Blend, Sets, Vertex, CopyB, CopyI, Blit, BufferToImage, ImageToBuffer, UpdateB,
		ClearC, ClearD, ClearA, Barrier, Constants, BeginPass, Feedback, Push, Label, Stamp, Begin, End};
	pointers() = mock;
	gs_thread = std::this_thread::get_id();

	constexpr u32 count = 60000;
	u32 different = 0, wrong_drains = 0, by_other = 0, by_other_hopping = 0;
	u64 full = 0, bytes = 0;
	for (u32 round = 0; round < 6; round++)
	{
		told.clear();
		calls = other_thread_calls = 0;
		slow = 0;
		wrong_drains += Play(100 + round, count);
		const std::vector<u8> expected = std::move(told);
		const u32 expected_calls = calls;

		told.clear();
		calls = other_thread_calls = 0;
		slow = round & 1;
		const bool hops = round >= 4;
		if (!Vulkan::CommandThread::Start())
			break;
		wrong_drains += Play(100 + round, count, hops);
		const Vulkan::CommandThread::Stats stats = Vulkan::CommandThread::GetStats();
		Vulkan::CommandThread::Stop();
		different += told != expected || calls != expected_calls;
		(hops ? by_other_hopping : by_other) += other_thread_calls;
		full += (round & 1) ? stats.full : 0;
		bytes += stats.bytes;
	}
	std::printf("VK_COMMAND_THREAD different=%u wrong_drains=%u by_other=%u hopping=%u full=%llu bytes=%llu\n", different, wrong_drains, by_other, by_other_hopping,
		static_cast<unsigned long long>(full), static_cast<unsigned long long>(bytes));
	check(different == 0, "VK command thread tells the driver the same bytes in the same order");
	check(wrong_drains == 0, "VK command thread has everything in the driver after a drain and an end");
	check(by_other > count, "VK command thread does calls in place of the GS thread");
	check(by_other_hopping > count / 2, "VK command thread goes on working when the renderer moves to another thread");
	check(full > 0 && bytes > 20 * 1024 * 1024, "VK command thread test wraps its ring and fills it up");
	check(Table(pointers()) == mock, "VK command thread gives the entry points back");

	// A helper thread's commands go straight to the driver, and it may wait for ours.
	told.clear();
	calls = other_thread_calls = 0;
	slow = 0;
	// The GS thread may be pinned to one core; the thread it starts must not end up on that core with it.
	cpu_set_t before, one;
	CPU_ZERO(&one);
	CPU_SET(sched_getcpu(), &one);
	const bool pinned = sched_getaffinity(0, sizeof(before), &before) == 0 && sched_setaffinity(0, sizeof(one), &one) == 0;
	check(Vulkan::CommandThread::Start() && !Vulkan::CommandThread::Start(), "VK command thread starts once");
	int cores = 0;
	for (u32 attempt = 0; attempt < 200 && cores <= 1; attempt++, usleep(1000)) // it names itself first
	{
		std::error_code error;
		for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error))
		{
			std::string name;
			std::getline(std::ifstream(task.path() / "comm"), name);
			cpu_set_t set;
			if (name == "GSCommands" && sched_getaffinity(std::stoi(task.path().filename().string()), sizeof(set), &set) == 0)
				cores = CPU_COUNT(&set);
		}
	}
	check(pinned && cores > 1, "VK command thread is not held on the core of the GS thread");
	sched_setaffinity(0, sizeof(before), &before);
	bool seen = true, direct = false;
	for (u32 i = 0; i < 300; i++)
	{
		for (u32 k = 0; k < i % 7 + 1; k++)
			vkCmdDraw(VK_NULL_HANDLE, i, k, 0, 0);
		const u64 position = Vulkan::CommandThread::Publish();
		if (i % 10)
			continue;
		std::thread([&] {
			Vulkan::EnterHelperThread("helper");
			Vulkan::CommandThread::WaitFor(position);
			u32 last[4];
			std::memcpy(last, told.data() + told.size() - sizeof(last), sizeof(last));
			seen &= last[0] == i && last[1] == i % 7;
			const size_t before = told.size();
			vkCmdDraw(VK_NULL_HANDLE, 1, 2, 3, 4);
			direct = told.size() > before;
		}).join();
	}
	Vulkan::CommandThread::Stop();
	check(seen && direct, "VK command thread lets a helper thread wait for a position and call the driver itself");

	// An entry point the driver does not have stays absent.
	vkCmdPushDescriptorSetKHR = nullptr;
	Vulkan::CommandThread::Start();
	const bool absent = vkCmdPushDescriptorSetKHR == nullptr;
	Vulkan::CommandThread::Stop();
	check(absent && !vkCmdPushDescriptorSetKHR, "VK command thread does not make up entry points");
	pointers() = old;
	told = {};
}
#endif
