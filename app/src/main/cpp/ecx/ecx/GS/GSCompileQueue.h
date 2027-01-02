// SPDX-License-Identifier: GPL-3.0+
// Background pipeline precompilation queue (Vulkan-header-free).
// Supports non-blocking cancellation on game switch, zero-hitch Take() on the GS
// thread, symmetric worker init/exit hooks, and leak-free handle destruction.

#pragma once

#include "common/EcxTypes.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

class GSCompileQueue
{
public:
	struct Key
	{
		std::array<u8, 32> bytes{};

		bool operator==(const Key& other) const noexcept
		{
			return bytes == other.bytes;
		}
	};

	struct KeyHash
	{
		std::size_t operator()(const Key& key) const noexcept
		{
			std::size_t h = 14695981039346656037ull;
			for (size_t i = 0; i < key.bytes.size(); i += 8)
			{
				u64 chunk = 0;
				std::memcpy(&chunk, key.bytes.data() + i, 8);
				h ^= static_cast<std::size_t>(chunk);
				h *= 1099511628211ull;
			}
			return h;
		}
	};

	enum class State : u8
	{
		Pending = 0,
		Running = 1,
		Done = 2,
		Taken = 3,
		Cancelled = 4,
	};

	struct Stats
	{
		u64 queued = 0;
		u64 completed = 0;
		u64 taken = 0;
		u64 taken_while_running = 0;
		u64 wait_running_ns = 0;
		u64 cancelled = 0;
		u32 active_workers = 0;
	};

	using CompileFn = std::function<u64(const Key& key, void* thread_ctx)>;
	using DestroyFn = std::function<void(u64 handle)>;
	using ThreadInitFn = std::function<void*()>;
	using ThreadExitFn = std::function<void(void* thread_ctx, bool is_last_worker)>;

	GSCompileQueue() = default;
	~GSCompileQueue();

	GSCompileQueue(const GSCompileQueue&) = delete;
	GSCompileQueue& operator=(const GSCompileQueue&) = delete;

	bool StartBatch(u32 worker_count, std::vector<Key> keys, CompileFn compile_fn, DestroyFn destroy_fn,
		ThreadInitFn on_start, ThreadExitFn on_exit, s64 deadline_ns = 0);

	/// Takes ownership of a completed handle (returns 0 if unavailable).
	/// If the job is still Pending, marks it Cancelled so workers skip compiling it.
	u64 Take(const Key& key);

	/// Non-blocking cancel of the current batch (used on game switch).
	void CancelBatch(const DestroyFn& destroy_fn = {});

	/// Cancels the current batch, joins all active and retired workers, and destroys untaken handles.
	void Stop(const DestroyFn& destroy_fn = {});

	Stats GetStats() const;

private:
	struct Job
	{
		Key key{};
		u64 handle = 0;
		State state = State::Pending;
	};

	struct Batch
	{
		std::mutex mutex;
		std::condition_variable start_cv;
		std::condition_variable job_cv;
		bool start_released = false;
		bool cancelled = false;
		u32 remaining_workers = 0;
		size_t next_index = 0;
		s64 deadline_ns = 0;

		std::vector<Job> jobs;
		std::unordered_map<Key, size_t, KeyHash> index_by_key;

		CompileFn compile_fn;
		DestroyFn destroy_fn;
		ThreadInitFn on_start;
		ThreadExitFn on_exit;

		std::atomic<u64> completed_count{0};
		std::atomic<u64> taken_count{0};
		std::atomic<u64> taken_while_running_count{0};
		std::atomic<u64> wait_running_ns{0};
		std::atomic<u64> cancelled_count{0};
	};

	void WorkerMain(std::shared_ptr<Batch> batch);
	void ReapRetiredIfIdle();
	static void DrainUntakenLocked(Batch& batch, std::vector<u64>& to_destroy);

	mutable std::mutex m_state_mutex;
	std::shared_ptr<Batch> m_current_batch;
	std::vector<std::thread> m_active_threads;
	std::vector<std::thread> m_retired_threads;
	std::atomic<u32> m_live_workers{0};
};
