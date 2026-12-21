// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

// VKLivePipelineCache against a fake driver that checks Vulkan's rules for it: a merge destination and a
// destroyed cache have no other user. Its calls are slow, and a merge or a read misses what is added to its
// source meanwhile, which is the worst a real driver may do.
// Included by the native oracle (GSCachePackTests.inl) and by the host runner, so only std and vulkan.h here.

#include <chrono>
#include <cstring>
#include <set>
#include <thread>

namespace VKLivePipelineCacheTests
{
	struct FakeCache
	{
		std::mutex mutex;
		std::set<u32> entries;
		std::atomic<int> users{0};
	};

	struct FakeDriver
	{
		std::atomic<int> violations{0};
		std::atomic<int> live{0};
		std::atomic<int> merges{0};
		std::atomic<int> merge_ms{0};
		std::atomic<int> read_ms{0};
		std::atomic<bool> fail_merge{false};
		/// Added to the cache between the size query and the read.
		std::atomic<u32> grow_on_read{0};
		/// Bytes one entry stands for in the size query.
		std::atomic<size_t> entry_size{sizeof(u32)};
	};
	static FakeDriver s_fake;

	static FakeCache* Get(VkPipelineCache cache) { return reinterpret_cast<FakeCache*>(cache); }

	static VKAPI_ATTR VkResult VKAPI_CALL Create(
		VkDevice, const VkPipelineCacheCreateInfo* ci, const VkAllocationCallbacks*, VkPipelineCache* out)
	{
		FakeCache* cache = new FakeCache;
		for (size_t i = 0; i + sizeof(u32) <= ci->initialDataSize; i += sizeof(u32))
		{
			u32 id;
			std::memcpy(&id, static_cast<const u8*>(ci->pInitialData) + i, sizeof(id));
			cache->entries.insert(id);
		}
		s_fake.live++;
		*out = reinterpret_cast<VkPipelineCache>(cache);
		return VK_SUCCESS;
	}

	static VKAPI_ATTR void VKAPI_CALL Destroy(VkDevice, VkPipelineCache cache, const VkAllocationCallbacks*)
	{
		if (Get(cache)->users.load() != 0)
			s_fake.violations++;
		s_fake.live--;
		delete Get(cache);
	}

	static VKAPI_ATTR VkResult VKAPI_CALL Merge(VkDevice, VkPipelineCache dst, u32 count, const VkPipelineCache* srcs)
	{
		s_fake.merges++;
		// Counted as a large number of users, so a user coming in later sees the merge as well.
		if (Get(dst)->users.fetch_add(1000) != 0)
			s_fake.violations++;
		std::set<u32> seen;
		for (u32 i = 0; i < count; i++)
		{
			if (Get(srcs[i])->users.fetch_add(1) >= 1000)
				s_fake.violations++;
			std::lock_guard lock(Get(srcs[i])->mutex);
			seen.insert(Get(srcs[i])->entries.begin(), Get(srcs[i])->entries.end());
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(s_fake.merge_ms.load()));
		const bool fail = s_fake.fail_merge.load();
		if (!fail)
			Get(dst)->entries.insert(seen.begin(), seen.end());
		for (u32 i = 0; i < count; i++)
			Get(srcs[i])->users.fetch_sub(1);
		if (Get(dst)->users.fetch_sub(1000) != 1000)
			s_fake.violations++;
		return fail ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
	}

	static VKAPI_ATTR VkResult VKAPI_CALL GetData(VkDevice, VkPipelineCache cache, size_t* size, void* data)
	{
		if (Get(cache)->users.fetch_add(1) >= 1000)
			s_fake.violations++;
		VkResult res = VK_SUCCESS;
		{
			std::unique_lock lock(Get(cache)->mutex);
			std::vector<u32> ids(Get(cache)->entries.begin(), Get(cache)->entries.end());
			if (!data)
			{
				*size = ids.size() * s_fake.entry_size.load();
				if (const u32 grow = s_fake.grow_on_read.exchange(0); grow != 0)
				{
					for (u32 i = 0; i < grow; i++)
						Get(cache)->entries.insert(0x80000000u + i);
				}
			}
			else
			{
				lock.unlock();
				std::this_thread::sleep_for(std::chrono::milliseconds(s_fake.read_ms.load()));
				const size_t bytes = ids.size() * sizeof(u32);
				if (bytes > *size)
					res = VK_INCOMPLETE;
				else
					*size = bytes;
				std::memcpy(data, ids.data(), std::min(*size, bytes));
			}
		}
		Get(cache)->users.fetch_sub(1);
		return res;
	}

	/// What vkCreateGraphicsPipelines does to a cache.
	static void Compile(VkPipelineCache cache, u32 id)
	{
		if (Get(cache)->users.fetch_add(1) >= 1000)
			s_fake.violations++;
		{
			std::lock_guard lock(Get(cache)->mutex);
			Get(cache)->entries.insert(id);
		}
		Get(cache)->users.fetch_sub(1);
	}

	static constexpr VKLivePipelineCache::Driver DRIVER = {Create, Destroy, Merge, GetData};

	static void CompileLive(VKLivePipelineCache& cache, u32 id)
	{
		const VKLivePipelineCache::Use use(cache);
		Compile(use.Get(), id);
	}

	static std::set<u32> Read(VKLivePipelineCache& cache, VKLivePipelineCache::SerializeResult* result = nullptr,
		size_t max_size = 1024 * 1024)
	{
		std::vector<u8> data;
		const VKLivePipelineCache::SerializeResult res = cache.Serialize(max_size, &data);
		if (result)
			*result = res;
		std::set<u32> ids;
		for (size_t i = 0; i + sizeof(u32) <= data.size(); i += sizeof(u32))
		{
			u32 id;
			std::memcpy(&id, data.data() + i, sizeof(id));
			ids.insert(id);
		}
		return ids;
	}

	static double Ms(std::chrono::steady_clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

	/// Creates pipelines the way the GS thread does until told to stop, and keeps the longest it took to get
	/// at the cache. Every merge copies what it made, so there is an end to it even where sleeping for less
	/// than a millisecond is not sleeping at all.
	struct GSThread
	{
		static constexpr u32 MAX_CREATED = 20000;
		std::atomic<bool> stop{false};
		std::atomic<u32> created{0};
		double longest_ms = 0.0;
		std::thread thread;

		GSThread(VKLivePipelineCache& cache, u32 first_id, std::chrono::microseconds pause)
		{
			thread = std::thread([this, &cache, first_id, pause]() {
				while (!stop.load() && created.load() < MAX_CREATED)
				{
					const auto start = std::chrono::steady_clock::now();
					{
						const VKLivePipelineCache::Use use(cache);
						longest_ms = std::max(longest_ms, Ms(std::chrono::steady_clock::now() - start));
						Compile(use.Get(), first_id + created.load());
					}
					created++;
					std::this_thread::sleep_for(pause);
				}
			});
		}
		void Join()
		{
			stop = true;
			thread.join();
		}
	};

	using Check = void (*)(bool, const char*);

	static bool ContainsRange(const std::set<u32>& ids, u32 first, u32 count)
	{
		for (u32 i = 0; i < count; i++)
		{
			if (ids.find(first + i) == ids.end())
				return false;
		}
		return true;
	}

	static void TestSaving(Check check)
	{
		using Result = VKLivePipelineCache::SerializeResult;
		Result res;
		VKLivePipelineCache cache;
		const u32 initial[] = {1, 2, 3};
		check(cache.Open(VK_NULL_HANDLE, DRIVER, initial, sizeof(initial)) && Read(cache) == std::set<u32>{1, 2, 3},
			"live pipeline cache opens with the saved contents");
		const u64 before = cache.GetChanges();
		CompileLive(cache, 4);
		check(cache.GetChanges() != before && Read(cache) == std::set<u32>{1, 2, 3, 4},
			"live pipeline cache counts a new pipeline as unsaved");

		s_fake.grow_on_read = 5000;
		const std::set<u32> grown = Read(cache, &res);
		check(res == Result::Ok && grown.size() == 5004, "live pipeline cache read survives growth between the two calls");

		// 64 KiB to an entry: over the limit without a blob of that size.
		s_fake.entry_size = 65536;
		const VkPipelineCache stale = cache.CreateWorkerCache();
		Read(cache, &res, 1024 * 1024);
		s_fake.entry_size = sizeof(u32);
		check(res == Result::Restarted && cache.GetOutgrownSize() > 1024 * 1024,
			"live pipeline cache over its limit starts over instead of never being saved again");
		CompileLive(cache, 7);
		check(!cache.AbsorbWorkerCache(stale), "live pipeline cache turns away a worker's cache from before the restart");
		check(Read(cache, &res) == std::set<u32>{7} && res == Result::Ok, "live pipeline cache is saved again after a restart");
		const u64 generation = cache.GetGeneration();
		cache.Reset();
		check(cache.GetGeneration() != generation && Read(cache).empty(), "live pipeline cache reset drops contents and moves the generation");
		cache.Close();
		check(s_fake.live == 0 && s_fake.violations == 0, "live pipeline cache saving leaks nothing and keeps to the rules");
	}

	static void TestAbsorbing(Check check)
	{
		VKLivePipelineCache cache;
		cache.Open(VK_NULL_HANDLE, DRIVER, nullptr, 0);
		CompileLive(cache, 1);

		// One slow merge after another while the GS thread creates pipelines now and then.
		s_fake.merge_ms = 150;
		{
			const VkPipelineCache worker = cache.CreateWorkerCache();
			Compile(worker, 100);
			GSThread gs(cache, 1000, std::chrono::microseconds(2000));
			const bool absorbed = cache.AbsorbWorkerCache(worker);
			gs.Join();
			check(absorbed && gs.created > 20, "live pipeline cache absorbs a worker's cache while the GS thread creates");
			check(gs.longest_ms < 50.0, "live pipeline cache merge does not hold the GS thread up");
			const std::set<u32> ids = Read(cache);
			check(ids.count(1) && ids.count(100) && ContainsRange(ids, 1000, gs.created),
				"live pipeline cache merge loses no pipeline created during it");
		}

		// A worker wants its cache in while the writer reads: its turn must not close the door to the GS thread.
		s_fake.merge_ms = 0;
		s_fake.read_ms = 150;
		{
			const VkPipelineCache worker = cache.CreateWorkerCache();
			Compile(worker, 101);
			GSThread gs(cache, 100000, std::chrono::microseconds(2000));
			std::thread writer([&cache]() { Read(cache); });
			std::this_thread::sleep_for(std::chrono::milliseconds(30));
			cache.AbsorbWorkerCache(worker);
			writer.join();
			gs.Join();
			check(gs.longest_ms < 50.0, "live pipeline cache read with a merge behind it does not hold the GS thread up");
		}
		s_fake.read_ms = 0;

		// The driver running out of memory costs the worker's pipelines at most.
		{
			const std::set<u32> before = Read(cache);
			const VkPipelineCache worker = cache.CreateWorkerCache();
			s_fake.fail_merge = true;
			const bool absorbed = cache.AbsorbWorkerCache(worker);
			s_fake.fail_merge = false;
			check(!absorbed && Read(cache) == before, "live pipeline cache keeps its contents when a merge fails");
		}
		cache.Close();

		// Workers, writer and GS thread all at once.
		cache.Open(VK_NULL_HANDLE, DRIVER, nullptr, 0);
		GSThread gs(cache, 1000000, std::chrono::microseconds(50));
		std::atomic<bool> stop{false};
		std::thread writer([&]() {
			while (!stop)
				Read(cache, nullptr, 64 * 1024 * 1024);
		});
		std::vector<std::thread> workers;
		for (u32 w = 0; w < 2; w++)
		{
			workers.emplace_back([&cache, w]() {
				for (u32 i = 0; i < 100; i++)
				{
					const VkPipelineCache worker = cache.CreateWorkerCache();
					Compile(worker, 1 + w * 1000 + i);
					cache.AbsorbWorkerCache(worker);
				}
			});
		}
		for (std::thread& t : workers)
			t.join();
		stop = true;
		writer.join();
		gs.Join();
		const std::set<u32> ids = Read(cache, nullptr, 64 * 1024 * 1024);
		check(ContainsRange(ids, 1, 100) && ContainsRange(ids, 1001, 100) && ContainsRange(ids, 1000000, gs.created),
			"live pipeline cache keeps every pipeline with workers, writer and GS thread at once");
		cache.Close();
		check(s_fake.live == 0 && s_fake.violations == 0, "live pipeline cache merging leaks nothing and keeps to the rules");
	}

	static void RunAll(Check check)
	{
		TestSaving(check);
		TestAbsorbing(check);
	}
} // namespace VKLivePipelineCacheTests
