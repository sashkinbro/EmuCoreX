// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

// Types only. VKLoader.h, which may come later, declares the functions as pointers and picks the platform.
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include "vulkan/vulkan_core.h"

#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <vector>

/// The VkPipelineCache every on-demand pipeline is created through, shared by the GS thread, the
/// precompile workers and the cache writer.
///
/// The GS thread must never wait for the others, and Vulkan wants the destination of
/// vkMergePipelineCaches externally synchronised. So the live cache is never a merge destination: a
/// worker's cache absorbs the live one, away from the GS thread, and then takes its place. The only
/// thing done with the GS thread shut out is exchanging the two handles. (A driver may still take a lock
/// of its own while a cache is read, which no caller can avoid.)
class VKLivePipelineCache
{
public:
	/// The driver's functions, handed in so the class runs against a fake driver in the tests.
	struct Driver
	{
		PFN_vkCreatePipelineCache create = nullptr;
		PFN_vkDestroyPipelineCache destroy = nullptr;
		PFN_vkMergePipelineCaches merge = nullptr;
		PFN_vkGetPipelineCacheData get_data = nullptr;
	};

	/// Holds the live cache for the length of one vkCreate*Pipelines call, and counts it as a change.
	class Use
	{
	public:
		explicit Use(VKLivePipelineCache& owner)
			: m_owner(owner)
			, m_lock(owner.m_use_mutex)
		{
		}
		~Use()
		{
			if (m_owner.m_cache != VK_NULL_HANDLE)
				m_owner.m_changes.fetch_add(1, std::memory_order_release);
		}

		Use(const Use&) = delete;
		Use& operator=(const Use&) = delete;

		/// Null when the driver could not make a cache; pipelines are created all the same then.
		VkPipelineCache Get() const { return m_owner.m_cache; }

	private:
		VKLivePipelineCache& m_owner;
		std::shared_lock<std::shared_mutex> m_lock;
	};

	enum class SerializeResult
	{
		Ok,
		/// The driver reported an error (GetLastError), or the cache kept growing while it was read.
		Failed,
		/// The cache had outgrown the limit, and an empty one has taken its place. There is no data.
		Restarted,
	};

	VKLivePipelineCache() = default;
	~VKLivePipelineCache();

	VKLivePipelineCache(const VKLivePipelineCache&) = delete;
	VKLivePipelineCache& operator=(const VKLivePipelineCache&) = delete;

	/// Creates the cache from `data`, or empty when `size` is 0. Before any other thread uses it.
	bool Open(VkDevice device, const Driver& driver, const void* data, size_t size);
	/// Destroys everything. No other thread may be using the cache.
	void Close();

	/// Drops the contents. Caches handed out before are not absorbed any more, and the generation changes.
	bool Reset();

	/// Moves on whenever the contents may have grown. Read before Serialize, it says which contents were saved.
	u64 GetChanges() const { return m_changes.load(std::memory_order_acquire); }
	/// Bumped by Reset, so a write that straddles one can tell that its data is stale.
	u64 GetGeneration() const { return m_generation.load(std::memory_order_acquire); }

	/// A cache for one worker, holding what the live one holds. Null when the driver refuses.
	VkPipelineCache CreateWorkerCache();
	/// Takes over a worker's cache and everything in it. False when its contents were dropped.
	bool AbsorbWorkerCache(VkPipelineCache cache);

	/// Reads the driver's blob. Above `max_size` the cache starts over instead; pipelines already created
	/// do not refer to it and stay valid.
	SerializeResult Serialize(size_t max_size, std::vector<u8>* data);

	/// The last error of the driver, for the log.
	VkResult GetLastError() const { return m_last_error.load(std::memory_order_relaxed); }
	/// Size of the cache the last Restarted was about.
	size_t GetOutgrownSize() const { return m_outgrown_size; }

private:
	VkPipelineCache CreateEmpty();
	/// Puts `cache` in place of the live one and returns the old one, which nobody else refers to then.
	VkPipelineCache Exchange(VkPipelineCache cache);
	/// Makes the live cache hold what it and `extra` hold, and disposes of `extra`.
	bool Fold(VkPipelineCache extra);
	/// Puts `replacement` in place of everything held here, and of what the workers' caches would bring back.
	void DropContents(VkPipelineCache replacement);

	VkDevice m_device = VK_NULL_HANDLE;
	Driver m_driver;

	/// One long operation at a time. Taken before m_use_mutex, never by a thread creating pipelines.
	/// m_cache only changes with both held, so its holder may read the live cache for as long as it likes.
	std::mutex m_background_mutex;
	std::shared_mutex m_use_mutex;
	VkPipelineCache m_cache = VK_NULL_HANDLE;
	/// Create calls finished on the live cache, whichever that was, and worker caches absorbed.
	std::atomic<u64> m_changes{0};
	std::atomic<u64> m_generation{0};

	/// Worker caches handed out since the last restart. Another one holds what was dropped then.
	std::vector<VkPipelineCache> m_worker_caches;
	/// Holds pipelines created while a Fold ran; joins the live cache at the next one.
	VkPipelineCache m_leftover = VK_NULL_HANDLE;
	std::atomic<VkResult> m_last_error{VK_SUCCESS};
	size_t m_outgrown_size = 0;
};
