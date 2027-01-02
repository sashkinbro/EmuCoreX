// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/Vulkan/VKCommandThread.h"
#include "GS/Renderers/Vulkan/VKBuilders.h"
#include "GS/Renderers/Vulkan/VKLoader.h"

#include "common/Assertions.h"
#include "common/Threading.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <tuple>
#include <type_traits>

static thread_local bool t_is_helper = false;

void Vulkan::EnterHelperThread(const char* name)
{
	t_is_helper = true;
	Threading::SetNameOfCurrentThread(name);
	Threading::ThreadHandle::GetForCallingThread().SetAffinity(0);
}

namespace Vulkan::CommandThread
{
	static constexpr u32 RING_SIZE = 512 * 1024;
	static constexpr u32 PUBLISH_SIZE = 16 * 1024; // a wake is a system call, so the other thread is told in steps
	static constexpr u32 BATCH_SIZE = 4 * 1024; // replayed under one lock
	static constexpr u32 MAX_PACKET_SIZE = 8 * 1024;
	static constexpr u32 PACKET_ALIGNMENT = 16;

	struct alignas(PACKET_ALIGNMENT) Packet
	{
		void (*run)(const void* args); // null: the rest of the ring is not used
		u32 size;
	};

	// Positions only grow; the place in the ring is the position modulo its size.
	// Recording thread.
	static u8* s_ring;
	static u64 s_write;
	static u64 s_published_here;
	static u64 s_known_read;
	static u64 s_full;
	static u64 s_wakes;

	// Shared.
	static std::atomic<uptr> s_recorder{0}; // whom the state above belongs to, 0 when not running
	static std::atomic<u32> s_thread_id{0};
	alignas(64) static std::atomic<u64> s_published{0};
	alignas(64) static std::atomic<u64> s_read{0}; // written under s_replay_mutex
	static std::mutex s_replay_mutex;
	static std::atomic<bool> s_sleeping{false};
	static std::mutex s_sleep_mutex;
	static std::condition_variable s_wake;
	static bool s_exit;
	static std::thread s_thread;

	static uptr CurrentThread()
	{
#if defined(__aarch64__) && defined(__clang__)
		return reinterpret_cast<uptr>(__builtin_thread_pointer());
#else
		static thread_local u8 marker;
		return reinterpret_cast<uptr>(&marker);
#endif
	}

	// The renderer has moved to the calling thread: with the GS split in two, draws are recorded by its back thread, and
	// the front one records when that has nothing left to do. Only one of them uses the device at a time, and what makes
	// one wait for the other also hands over the state of the recorder. A helper thread never becomes the recorder.
	__noinline static bool TakeOver(uptr thread)
	{
		if (t_is_helper || s_recorder.load(std::memory_order_relaxed) == 0)
			return false;
		s_recorder.store(thread, std::memory_order_relaxed);
		return true;
	}

	__fi static bool IsRecorder()
	{
		const uptr thread = CurrentThread();
		if (s_recorder.load(std::memory_order_relaxed) == thread) [[likely]]
			return true;
		return TakeOver(thread);
	}

	// Replays about BATCH_SIZE of what is before `until`, a published position.
	static void ReplayBatch(u64 until)
	{
		std::lock_guard lock(s_replay_mutex);
		u64 read = s_read.load(std::memory_order_relaxed);
		if (read >= until)
			return;
		const u64 end = std::min<u64>(until, read + BATCH_SIZE);
		while (read < end)
		{
			const Packet* const packet = reinterpret_cast<const Packet*>(s_ring + read % RING_SIZE);
			if (packet->run)
				packet->run(packet + 1);
			read += packet->size;
		}
		s_read.store(read, std::memory_order_release);
	}

	static void ThreadMain()
	{
		EnterHelperThread("GSCommands");
		Threading::ThreadHandle::GetForCallingThread().SetNicePriority(-4); // as the GS thread
		s_thread_id.store(Threading::ThreadHandle::GetForCallingThread().GetNativeId(), std::memory_order_release);
		for (;;)
		{
			const u64 published = s_published.load(std::memory_order_acquire);
			if (s_read.load(std::memory_order_acquire) < published)
			{
				ReplayBatch(published);
				continue;
			}
			std::unique_lock lock(s_sleep_mutex);
			s_sleeping.store(true, std::memory_order_seq_cst);
			s_wake.wait(lock, [] {
				return s_exit || s_published.load(std::memory_order_seq_cst) > s_read.load(std::memory_order_acquire);
			});
			s_sleeping.store(false, std::memory_order_relaxed);
			if (s_exit)
			{
				s_thread_id.store(0, std::memory_order_release);
				return;
			}
		}
	}

	u64 Publish()
	{
		[[maybe_unused]] const bool recorder = IsRecorder();
		pxAssert(recorder);
		if (s_published_here != s_write)
		{
			s_published_here = s_write;
			s_published.store(s_write, std::memory_order_seq_cst);
			if (s_sleeping.load(std::memory_order_seq_cst))
			{
				s_wakes++;
				{
					std::lock_guard lock(s_sleep_mutex);
				}
				s_wake.notify_one();
			}
		}
		return s_write;
	}

	void WaitFor(u64 position)
	{
		while (s_read.load(std::memory_order_acquire) < position)
			ReplayBatch(position);
	}

	void Drain()
	{
		if (!IsRunning())
			return;
		[[maybe_unused]] const bool recorder = IsRecorder();
		pxAssert(recorder);
		// Not published: a wake would only bring a second thread to the same lock.
		if (s_read.load(std::memory_order_acquire) == s_write)
			return;
		s_published_here = s_write;
		s_published.store(s_write, std::memory_order_release);
		WaitFor(s_write);
	}

	__noinline static void MakeRoom(u32 size)
	{
		s_known_read = s_read.load(std::memory_order_acquire);
		if (s_write + size - s_known_read <= RING_SIZE)
			return;
		s_full++;
		Publish();
		do
		{
			ReplayBatch(s_write);
			s_known_read = s_read.load(std::memory_order_acquire);
		} while (s_write + size - s_known_read > RING_SIZE);
	}

	__fi static void* Reserve(void (*run)(const void*), u32 args_size)
	{
		const u32 size = (static_cast<u32>(sizeof(Packet)) + args_size + (PACKET_ALIGNMENT - 1)) & ~(PACKET_ALIGNMENT - 1);
		// The packet before this one is complete, the one being made is not.
		if (s_write - s_published_here >= PUBLISH_SIZE) [[unlikely]]
			Publish();
		u32 at = static_cast<u32>(s_write % RING_SIZE);
		const u32 left = RING_SIZE - at;
		const u32 skipped = (size > left) ? left : 0;
		if (s_write + skipped + size - s_known_read > RING_SIZE) [[unlikely]]
			MakeRoom(skipped + size);
		if (skipped) [[unlikely]]
		{
			new (s_ring + at) Packet{nullptr, skipped};
			s_write += skipped;
			at = 0;
		}
		Packet* const packet = new (s_ring + at) Packet{run, size};
		s_write += size;
		return packet + 1;
	}

	// The driver's own entry points, by the names the renderer uses.
#define EMUCOREX_VK_PLAIN_COMMANDS(X) \
	X(vkCmdBindPipeline) \
	X(vkCmdSetLineWidth) \
	X(vkCmdSetDepthBias) \
	X(vkCmdSetDepthBounds) \
	X(vkCmdSetStencilCompareMask) \
	X(vkCmdSetStencilWriteMask) \
	X(vkCmdSetStencilReference) \
	X(vkCmdBindIndexBuffer) \
	X(vkCmdDraw) \
	X(vkCmdDrawIndexed) \
	X(vkCmdDrawIndirect) \
	X(vkCmdDrawIndexedIndirect) \
	X(vkCmdDispatch) \
	X(vkCmdDispatchIndirect) \
	X(vkCmdFillBuffer) \
	X(vkCmdSetEvent) \
	X(vkCmdResetEvent) \
	X(vkCmdBeginQuery) \
	X(vkCmdEndQuery) \
	X(vkCmdResetQueryPool) \
	X(vkCmdWriteTimestamp) \
	X(vkCmdCopyQueryPoolResults) \
	X(vkCmdNextSubpass) \
	X(vkCmdEndRenderPass)
	// Take pointers; what they point to is copied along.
#define EMUCOREX_VK_ARRAY_COMMANDS(X) \
	X(vkCmdSetViewport) \
	X(vkCmdSetScissor) \
	X(vkCmdSetBlendConstants) \
	X(vkCmdBindDescriptorSets) \
	X(vkCmdBindVertexBuffers) \
	X(vkCmdCopyBuffer) \
	X(vkCmdCopyImage) \
	X(vkCmdBlitImage) \
	X(vkCmdCopyBufferToImage) \
	X(vkCmdCopyImageToBuffer) \
	X(vkCmdUpdateBuffer) \
	X(vkCmdClearColorImage) \
	X(vkCmdClearDepthStencilImage) \
	X(vkCmdClearAttachments) \
	X(vkCmdPipelineBarrier) \
	X(vkCmdPushConstants) \
	X(vkCmdBeginRenderPass) \
	X(vkCmdSetAttachmentFeedbackLoopEnableEXT) \
	X(vkCmdPushDescriptorSetKHR)
	// Rare or not used by the renderer: called in place after a drain.
#define EMUCOREX_VK_DIRECT_COMMANDS(X) \
	X(vkCmdResolveImage) \
	X(vkCmdWaitEvents) \
	X(vkCmdExecuteCommands) \
	X(vkCmdBeginDebugUtilsLabelEXT) \
	X(vkCmdEndDebugUtilsLabelEXT) \
	X(vkCmdInsertDebugUtilsLabelEXT)
#define EMUCOREX_VK_ALL_COMMANDS(X) EMUCOREX_VK_PLAIN_COMMANDS(X) EMUCOREX_VK_ARRAY_COMMANDS(X) EMUCOREX_VK_DIRECT_COMMANDS(X)

#define DECLARE(name) static PFN_##name real_##name;
	EMUCOREX_VK_ALL_COMMANDS(DECLARE)
	DECLARE(vkBeginCommandBuffer)
	DECLARE(vkEndCommandBuffer)
	DECLARE(vkDeviceWaitIdle)
#undef DECLARE

	template <auto* Real, typename F = std::remove_pointer_t<decltype(Real)>>
	struct Command;

	template <auto* Real, typename... A>
	struct Command<Real, void(VKAPI_PTR*)(A...)>
	{
		using Args = std::tuple<A...>;
		static_assert(std::is_trivially_destructible_v<Args> && alignof(Args) <= PACKET_ALIGNMENT);

		static void Run(const void* args) { std::apply(*Real, *static_cast<const Args*>(args)); }

		static VKAPI_ATTR void VKAPI_CALL Plain(A... args)
		{
			if (!IsRecorder()) [[unlikely]]
				return (*Real)(args...);
			new (Reserve(&Run, sizeof(Args))) Args(args...);
		}

		static VKAPI_ATTR void VKAPI_CALL Direct(A... args)
		{
			if (IsRecorder())
				Drain();
			(*Real)(args...);
		}
	};

	template <typename T>
	static constexpr u32 Room(const T*, u32 count)
	{
		static_assert(std::is_trivially_copyable_v<T> && alignof(T) <= 8);
		return static_cast<u32>((sizeof(T) * count + 7) & ~size_t(7));
	}

	// A packet with arrays behind its arguments: the arguments then point into the packet itself.
	template <auto* Real>
	class ArrayPacket
	{
	public:
		using C = Command<Real>;
		explicit ArrayPacket(u32 room)
			: m_args(static_cast<u8*>(Reserve(&C::Run, sizeof(typename C::Args) + room)))
			, m_next(m_args + ((sizeof(typename C::Args) + 7) & ~size_t(7)))
		{
		}

		template <typename T>
		T* Copy(const T* source, u32 count)
		{
			if (count == 0)
				return nullptr;
			T* const copy = reinterpret_cast<T*>(m_next);
			std::memcpy(copy, source, sizeof(T) * count);
			m_next += Room(source, count);
			return copy;
		}

		template <typename... A>
		void Finish(A... args)
		{
			new (m_args) typename C::Args(args...);
		}

	private:
		u8* m_args;
		u8* m_next;
	};

	__fi static bool Fits(u32 room)
	{
		return room <= MAX_PACKET_SIZE;
	}

	template <typename T>
	static bool HasNext(const T* infos, u32 count)
	{
		for (u32 i = 0; i < count; i++)
			if (infos[i].pNext) [[unlikely]]
				return true;
		return false;
	}

	// `name` is called in place when a helper thread calls it or its arguments do not fit a packet.
#define IN_PLACE(name, fits, ...) \
	do \
	{ \
		if (!IsRecorder()) [[unlikely]] \
			return real_##name(__VA_ARGS__); \
		if (!(fits)) [[unlikely]] \
			return Command<&real_##name>::Direct(__VA_ARGS__); \
	} while (0)

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdSetViewport(VkCommandBuffer cb, uint32_t first, uint32_t count, const VkViewport* viewports)
	{
		const u32 room = Room(viewports, count);
		IN_PLACE(vkCmdSetViewport, Fits(room), cb, first, count, viewports);
		ArrayPacket<&real_vkCmdSetViewport> packet(room);
		packet.Finish(cb, first, count, packet.Copy(viewports, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdSetScissor(VkCommandBuffer cb, uint32_t first, uint32_t count, const VkRect2D* scissors)
	{
		const u32 room = Room(scissors, count);
		IN_PLACE(vkCmdSetScissor, Fits(room), cb, first, count, scissors);
		ArrayPacket<&real_vkCmdSetScissor> packet(room);
		packet.Finish(cb, first, count, packet.Copy(scissors, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdSetBlendConstants(VkCommandBuffer cb, const float constants[4])
	{
		IN_PLACE(vkCmdSetBlendConstants, true, cb, constants);
		ArrayPacket<&real_vkCmdSetBlendConstants> packet(Room(constants, 4));
		packet.Finish(cb, packet.Copy(constants, 4));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdBindDescriptorSets(VkCommandBuffer cb, VkPipelineBindPoint point, VkPipelineLayout layout,
		uint32_t first, uint32_t count, const VkDescriptorSet* sets, uint32_t offset_count, const uint32_t* offsets)
	{
		const u32 room = Room(sets, count) + Room(offsets, offset_count);
		IN_PLACE(vkCmdBindDescriptorSets, Fits(room), cb, point, layout, first, count, sets, offset_count, offsets);
		ArrayPacket<&real_vkCmdBindDescriptorSets> packet(room);
		const VkDescriptorSet* const sets_copy = packet.Copy(sets, count);
		packet.Finish(cb, point, layout, first, count, sets_copy, offset_count, packet.Copy(offsets, offset_count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdBindVertexBuffers(VkCommandBuffer cb, uint32_t first, uint32_t count,
		const VkBuffer* buffers, const VkDeviceSize* offsets)
	{
		const u32 room = Room(buffers, count) + Room(offsets, count);
		IN_PLACE(vkCmdBindVertexBuffers, Fits(room), cb, first, count, buffers, offsets);
		ArrayPacket<&real_vkCmdBindVertexBuffers> packet(room);
		const VkBuffer* const buffers_copy = packet.Copy(buffers, count);
		packet.Finish(cb, first, count, buffers_copy, packet.Copy(offsets, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdCopyBuffer(VkCommandBuffer cb, VkBuffer source, VkBuffer target, uint32_t count, const VkBufferCopy* regions)
	{
		const u32 room = Room(regions, count);
		IN_PLACE(vkCmdCopyBuffer, Fits(room), cb, source, target, count, regions);
		ArrayPacket<&real_vkCmdCopyBuffer> packet(room);
		packet.Finish(cb, source, target, count, packet.Copy(regions, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdCopyImage(VkCommandBuffer cb, VkImage source, VkImageLayout source_layout, VkImage target,
		VkImageLayout target_layout, uint32_t count, const VkImageCopy* regions)
	{
		const u32 room = Room(regions, count);
		IN_PLACE(vkCmdCopyImage, Fits(room), cb, source, source_layout, target, target_layout, count, regions);
		ArrayPacket<&real_vkCmdCopyImage> packet(room);
		packet.Finish(cb, source, source_layout, target, target_layout, count, packet.Copy(regions, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdBlitImage(VkCommandBuffer cb, VkImage source, VkImageLayout source_layout, VkImage target,
		VkImageLayout target_layout, uint32_t count, const VkImageBlit* regions, VkFilter filter)
	{
		const u32 room = Room(regions, count);
		IN_PLACE(vkCmdBlitImage, Fits(room), cb, source, source_layout, target, target_layout, count, regions, filter);
		ArrayPacket<&real_vkCmdBlitImage> packet(room);
		packet.Finish(cb, source, source_layout, target, target_layout, count, packet.Copy(regions, count), filter);
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdCopyBufferToImage(VkCommandBuffer cb, VkBuffer source, VkImage target, VkImageLayout layout,
		uint32_t count, const VkBufferImageCopy* regions)
	{
		const u32 room = Room(regions, count);
		IN_PLACE(vkCmdCopyBufferToImage, Fits(room), cb, source, target, layout, count, regions);
		ArrayPacket<&real_vkCmdCopyBufferToImage> packet(room);
		packet.Finish(cb, source, target, layout, count, packet.Copy(regions, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdCopyImageToBuffer(VkCommandBuffer cb, VkImage source, VkImageLayout layout, VkBuffer target,
		uint32_t count, const VkBufferImageCopy* regions)
	{
		const u32 room = Room(regions, count);
		IN_PLACE(vkCmdCopyImageToBuffer, Fits(room), cb, source, layout, target, count, regions);
		ArrayPacket<&real_vkCmdCopyImageToBuffer> packet(room);
		packet.Finish(cb, source, layout, target, count, packet.Copy(regions, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdUpdateBuffer(VkCommandBuffer cb, VkBuffer target, VkDeviceSize offset, VkDeviceSize size, const void* data)
	{
		IN_PLACE(vkCmdUpdateBuffer, size <= MAX_PACKET_SIZE, cb, target, offset, size, data);
		const u8* const bytes = static_cast<const u8*>(data);
		ArrayPacket<&real_vkCmdUpdateBuffer> packet(Room(bytes, static_cast<u32>(size)));
		packet.Finish(cb, target, offset, size, packet.Copy(bytes, static_cast<u32>(size)));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdClearColorImage(VkCommandBuffer cb, VkImage image, VkImageLayout layout,
		const VkClearColorValue* color, uint32_t count, const VkImageSubresourceRange* ranges)
	{
		const u32 room = Room(color, 1) + Room(ranges, count);
		IN_PLACE(vkCmdClearColorImage, Fits(room), cb, image, layout, color, count, ranges);
		ArrayPacket<&real_vkCmdClearColorImage> packet(room);
		const VkClearColorValue* const color_copy = packet.Copy(color, 1);
		packet.Finish(cb, image, layout, color_copy, count, packet.Copy(ranges, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdClearDepthStencilImage(VkCommandBuffer cb, VkImage image, VkImageLayout layout,
		const VkClearDepthStencilValue* value, uint32_t count, const VkImageSubresourceRange* ranges)
	{
		const u32 room = Room(value, 1) + Room(ranges, count);
		IN_PLACE(vkCmdClearDepthStencilImage, Fits(room), cb, image, layout, value, count, ranges);
		ArrayPacket<&real_vkCmdClearDepthStencilImage> packet(room);
		const VkClearDepthStencilValue* const value_copy = packet.Copy(value, 1);
		packet.Finish(cb, image, layout, value_copy, count, packet.Copy(ranges, count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdClearAttachments(VkCommandBuffer cb, uint32_t count, const VkClearAttachment* attachments,
		uint32_t rect_count, const VkClearRect* rects)
	{
		const u32 room = Room(attachments, count) + Room(rects, rect_count);
		IN_PLACE(vkCmdClearAttachments, Fits(room), cb, count, attachments, rect_count, rects);
		ArrayPacket<&real_vkCmdClearAttachments> packet(room);
		const VkClearAttachment* const attachments_copy = packet.Copy(attachments, count);
		packet.Finish(cb, count, attachments_copy, rect_count, packet.Copy(rects, rect_count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdPipelineBarrier(VkCommandBuffer cb, VkPipelineStageFlags source, VkPipelineStageFlags target,
		VkDependencyFlags flags, uint32_t memory_count, const VkMemoryBarrier* memory, uint32_t buffer_count, const VkBufferMemoryBarrier* buffers,
		uint32_t image_count, const VkImageMemoryBarrier* images)
	{
		const u32 room = Room(memory, memory_count) + Room(buffers, buffer_count) + Room(images, image_count);
		IN_PLACE(vkCmdPipelineBarrier,
			Fits(room) && !HasNext(memory, memory_count) && !HasNext(buffers, buffer_count) && !HasNext(images, image_count),
			cb, source, target, flags, memory_count, memory, buffer_count, buffers, image_count, images);
		ArrayPacket<&real_vkCmdPipelineBarrier> packet(room);
		const VkMemoryBarrier* const memory_copy = packet.Copy(memory, memory_count);
		const VkBufferMemoryBarrier* const buffers_copy = packet.Copy(buffers, buffer_count);
		packet.Finish(cb, source, target, flags, memory_count, memory_copy, buffer_count, buffers_copy, image_count, packet.Copy(images, image_count));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdPushConstants(VkCommandBuffer cb, VkPipelineLayout layout, VkShaderStageFlags stages,
		uint32_t offset, uint32_t size, const void* values)
	{
		IN_PLACE(vkCmdPushConstants, Fits(size), cb, layout, stages, offset, size, values);
		const u8* const bytes = static_cast<const u8*>(values);
		ArrayPacket<&real_vkCmdPushConstants> packet(Room(bytes, size));
		packet.Finish(cb, layout, stages, offset, size, packet.Copy(bytes, size));
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdBeginRenderPass(VkCommandBuffer cb, const VkRenderPassBeginInfo* info, VkSubpassContents contents)
	{
		const u32 room = Room(info, 1) + Room(info->pClearValues, info->clearValueCount);
		IN_PLACE(vkCmdBeginRenderPass, Fits(room) && !info->pNext, cb, info, contents);
		ArrayPacket<&real_vkCmdBeginRenderPass> packet(room);
		VkRenderPassBeginInfo* const copy = packet.Copy(info, 1);
		copy->pClearValues = packet.Copy(info->pClearValues, info->clearValueCount);
		packet.Finish(cb, copy, contents);
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdSetAttachmentFeedbackLoopEnableEXT(VkCommandBuffer cb, VkImageAspectFlags aspects)
	{
		Command<&real_vkCmdSetAttachmentFeedbackLoopEnableEXT>::Plain(cb, aspects);
	}

	static VKAPI_ATTR void VKAPI_CALL Record_vkCmdPushDescriptorSetKHR(VkCommandBuffer cb, VkPipelineBindPoint point, VkPipelineLayout layout,
		uint32_t set, uint32_t count, const VkWriteDescriptorSet* writes)
	{
		u32 room = Room(writes, count);
		bool known = !HasNext(writes, count);
		const auto is_buffer = [](VkDescriptorType type) {
			return type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ||
				type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC || type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
		};
		const auto is_texel = [](VkDescriptorType type) {
			return type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
		};
		for (u32 i = 0; i < count; i++)
		{
			const VkWriteDescriptorSet& write = writes[i];
			known &= write.descriptorType <= VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
			room += is_buffer(write.descriptorType) ? Room(write.pBufferInfo, write.descriptorCount) :
				is_texel(write.descriptorType)      ? Room(write.pTexelBufferView, write.descriptorCount) :
													  Room(write.pImageInfo, write.descriptorCount);
		}
		IN_PLACE(vkCmdPushDescriptorSetKHR, Fits(room) && known, cb, point, layout, set, count, writes);
		ArrayPacket<&real_vkCmdPushDescriptorSetKHR> packet(room);
		VkWriteDescriptorSet* const copies = packet.Copy(writes, count);
		for (u32 i = 0; i < count; i++)
		{
			VkWriteDescriptorSet& write = copies[i];
			if (is_buffer(write.descriptorType))
				write.pBufferInfo = packet.Copy(write.pBufferInfo, write.descriptorCount);
			else if (is_texel(write.descriptorType))
				write.pTexelBufferView = packet.Copy(write.pTexelBufferView, write.descriptorCount);
			else
				write.pImageInfo = packet.Copy(write.pImageInfo, write.descriptorCount);
		}
		packet.Finish(cb, point, layout, set, count, copies);
	}

	// Two buffers of a frame share a pool, so a begin has to keep its place among the commands of the other one.
	static void RunBegin(const void* args)
	{
		const auto& [cb, flags] = *static_cast<const std::pair<VkCommandBuffer, VkCommandBufferUsageFlags>*>(args);
		const VkCommandBufferBeginInfo info = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, flags, nullptr};
		const VkResult res = real_vkBeginCommandBuffer(cb, &info);
		if (res != VK_SUCCESS)
			LOG_VULKAN_ERROR(res, "vkBeginCommandBuffer failed: ");
	}

	static VKAPI_ATTR VkResult VKAPI_CALL Record_vkBeginCommandBuffer(VkCommandBuffer cb, const VkCommandBufferBeginInfo* info)
	{
		if (!IsRecorder())
			return real_vkBeginCommandBuffer(cb, info);
		if (info->pNext || info->pInheritanceInfo) [[unlikely]]
		{
			Drain();
			return real_vkBeginCommandBuffer(cb, info);
		}
		using Args = std::pair<VkCommandBuffer, VkCommandBufferUsageFlags>;
		new (Reserve(&RunBegin, sizeof(Args))) Args(cb, info->flags);
		return VK_SUCCESS;
	}

	static VKAPI_ATTR VkResult VKAPI_CALL Record_vkEndCommandBuffer(VkCommandBuffer cb)
	{
		if (IsRecorder())
			Drain();
		return real_vkEndCommandBuffer(cb);
	}

	// Whoever waits for the device goes on to destroy things.
	static VKAPI_ATTR VkResult VKAPI_CALL Record_vkDeviceWaitIdle(VkDevice device)
	{
		if (IsRecorder())
			Drain();
		return real_vkDeviceWaitIdle(device);
	}

	bool Start()
	{
		if (s_thread.joinable() || !vkBeginCommandBuffer || !vkEndCommandBuffer)
			return false;

		s_ring = static_cast<u8*>(::operator new(RING_SIZE, std::align_val_t(64)));
		s_write = s_published_here = s_known_read = 0;
		s_full = s_wakes = 0;
		s_published.store(0, std::memory_order_relaxed);
		s_read.store(0, std::memory_order_relaxed);
		s_exit = false;

#define TAKE(name, recorder) \
	real_##name = name; \
	if (name) \
		name = recorder;
#define TAKE_PLAIN(name) TAKE(name, &Command<&real_##name>::Plain)
#define TAKE_ARRAY(name) TAKE(name, &Record_##name)
#define TAKE_DIRECT(name) TAKE(name, &Command<&real_##name>::Direct)
		EMUCOREX_VK_PLAIN_COMMANDS(TAKE_PLAIN)
		EMUCOREX_VK_ARRAY_COMMANDS(TAKE_ARRAY)
		EMUCOREX_VK_DIRECT_COMMANDS(TAKE_DIRECT)
		TAKE_ARRAY(vkBeginCommandBuffer)
		TAKE_ARRAY(vkEndCommandBuffer)
		TAKE_ARRAY(vkDeviceWaitIdle)
#undef TAKE_DIRECT
#undef TAKE_ARRAY
#undef TAKE_PLAIN
#undef TAKE

		s_recorder.store(CurrentThread(), std::memory_order_relaxed);
		s_thread = std::thread(ThreadMain);
		return true;
	}

	void Stop()
	{
		if (!s_thread.joinable())
			return;
		Drain();
		s_recorder.store(0, std::memory_order_relaxed);
#define GIVE_BACK(name) name = real_##name;
		EMUCOREX_VK_ALL_COMMANDS(GIVE_BACK)
		GIVE_BACK(vkBeginCommandBuffer)
		GIVE_BACK(vkEndCommandBuffer)
		GIVE_BACK(vkDeviceWaitIdle)
#undef GIVE_BACK
		{
			std::lock_guard lock(s_sleep_mutex);
			s_exit = true;
		}
		s_wake.notify_one();
		s_thread.join();
		::operator delete(s_ring, std::align_val_t(64));
		s_ring = nullptr;
	}

	bool IsRunning()
	{
		return s_recorder.load(std::memory_order_relaxed) != 0;
	}

	u32 GetThreadId()
	{
		return s_thread_id.load(std::memory_order_acquire);
	}

	Stats GetStats()
	{
		return {s_write, s_full, s_wakes};
	}
} // namespace Vulkan::CommandThread
