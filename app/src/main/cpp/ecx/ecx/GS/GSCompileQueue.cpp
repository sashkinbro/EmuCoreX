// SPDX-License-Identifier: GPL-3.0+

#include "GS/GSCompileQueue.h"

#include <chrono>
#include <unordered_set>

namespace
{
s64 SteadyNowNs()
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch())
		.count();
}
} // namespace

GSCompileQueue::~GSCompileQueue()
{
	Stop();
}

void GSCompileQueue::DrainUntakenLocked(Batch& batch, std::vector<u64>& to_destroy)
{
	for (Job& job : batch.jobs)
	{
		if (job.state == State::Done)
		{
			if (job.handle != 0)
			{
				to_destroy.push_back(job.handle);
				job.handle = 0;
			}
			job.state = State::Cancelled;
			batch.cancelled_count.fetch_add(1, std::memory_order_relaxed);
		}
		else if (job.state == State::Pending)
		{
			job.state = State::Cancelled;
			batch.cancelled_count.fetch_add(1, std::memory_order_relaxed);
		}
	}
}

void GSCompileQueue::ReapRetiredIfIdle()
{
	if (m_live_workers.load(std::memory_order_acquire) != 0)
		return;
	for (std::thread& t : m_retired_threads)
	{
		if (t.joinable())
			t.join();
	}
	m_retired_threads.clear();
}

bool GSCompileQueue::StartBatch(u32 worker_count, std::vector<Key> keys, CompileFn compile_fn, DestroyFn destroy_fn,
	ThreadInitFn on_start, ThreadExitFn on_exit, s64 deadline_ns)
{
	CancelBatch(destroy_fn);

	if (worker_count == 0 || keys.empty() || !compile_fn)
		return false;

	auto batch = std::make_shared<Batch>();
	batch->deadline_ns = deadline_ns;
	batch->compile_fn = std::move(compile_fn);
	batch->destroy_fn = std::move(destroy_fn);
	batch->on_start = std::move(on_start);
	batch->on_exit = std::move(on_exit);

	std::unordered_set<Key, KeyHash> seen;
	seen.reserve(keys.size());
	batch->jobs.reserve(keys.size());
	batch->index_by_key.reserve(keys.size());

	for (const Key& key : keys)
	{
		if (!seen.insert(key).second)
			continue;
		const size_t idx = batch->jobs.size();
		Job job{};
		job.key = key;
		job.state = State::Pending;
		batch->jobs.push_back(job);
		batch->index_by_key.emplace(key, idx);
	}

	if (batch->jobs.empty())
		return false;

	std::vector<std::thread> spawned;
	spawned.reserve(worker_count);
	for (u32 i = 0; i < worker_count; ++i)
	{
		m_live_workers.fetch_add(1, std::memory_order_relaxed);
		try
		{
			spawned.emplace_back(&GSCompileQueue::WorkerMain, this, batch);
		}
		catch (...)
		{
			m_live_workers.fetch_sub(1, std::memory_order_relaxed);
			break;
		}
	}

	if (spawned.empty())
		return false;

	{
		std::lock_guard state_lock(m_state_mutex);
		{
			std::lock_guard lock(batch->mutex);
			batch->remaining_workers = static_cast<u32>(spawned.size());
			batch->start_released = true;
		}
		m_current_batch = batch;
		m_active_threads = std::move(spawned);
	}
	batch->start_cv.notify_all();
	return true;
}

void GSCompileQueue::WorkerMain(std::shared_ptr<Batch> batch)
{
	{
		std::unique_lock lock(batch->mutex);
		batch->start_cv.wait(lock, [&batch]() { return batch->start_released; });
	}

	void* ctx = nullptr;
	if (batch->on_start)
		ctx = batch->on_start();

	try
	{
		for (;;)
		{
			size_t idx = 0;
			Key key{};
			{
				std::lock_guard lock(batch->mutex);
				if (batch->cancelled)
					break;
				if (batch->deadline_ns != 0 && SteadyNowNs() >= batch->deadline_ns)
				{
					batch->cancelled = true;
					batch->job_cv.notify_all();
					break;
				}
				while (batch->next_index < batch->jobs.size() &&
					batch->jobs[batch->next_index].state != State::Pending)
				{
					++batch->next_index;
				}
				if (batch->next_index >= batch->jobs.size())
					break;
				idx = batch->next_index++;
				batch->jobs[idx].state = State::Running;
				key = batch->jobs[idx].key;
			}

			u64 handle = 0;
			try
			{
				handle = batch->compile_fn(key, ctx);
			}
			catch (...)
			{
				handle = 0;
			}

			bool destroy_now = false;
			{
				std::lock_guard lock(batch->mutex);
				Job& job = batch->jobs[idx];
				if (batch->cancelled || job.state == State::Cancelled)
				{
					destroy_now = (handle != 0);
				}
				else
				{
					job.handle = handle;
					job.state = State::Done;
					if (handle != 0)
						batch->completed_count.fetch_add(1, std::memory_order_relaxed);
				}
				batch->job_cv.notify_all();
			}
			if (destroy_now && batch->destroy_fn)
				batch->destroy_fn(handle);
		}
	}
	catch (...)
	{
	}

	bool is_last = false;
	{
		std::lock_guard lock(batch->mutex);
		if (batch->remaining_workers > 0)
			is_last = (--batch->remaining_workers == 0);
	}
	if (batch->on_exit)
		batch->on_exit(ctx, is_last);
	m_live_workers.fetch_sub(1, std::memory_order_release);
}

u64 GSCompileQueue::Take(const Key& key)
{
	std::shared_ptr<Batch> batch;
	{
		std::lock_guard state_lock(m_state_mutex);
		batch = m_current_batch;
	}
	if (!batch)
		return 0;

	std::unique_lock lock(batch->mutex);
	const auto it = batch->index_by_key.find(key);
	if (it == batch->index_by_key.end())
		return 0;
	Job& job = batch->jobs[it->second];
	if (job.state == State::Running)
	{
		// G-1: wait briefly for an in-flight background compile instead of compiling twice on the GS thread.
		const s64 start_ns = SteadyNowNs();
		const size_t idx = it->second;
		batch->job_cv.wait_for(lock, std::chrono::milliseconds(100), [&]() {
			return batch->cancelled || batch->jobs[idx].state != State::Running;
		});
		const s64 elapsed = SteadyNowNs() - start_ns;
		if (elapsed > 0)
			batch->wait_running_ns.fetch_add(static_cast<u64>(elapsed), std::memory_order_relaxed);
		Job& updated = batch->jobs[idx];
		if (updated.state == State::Done)
		{
			const u64 handle = updated.handle;
			updated.handle = 0;
			updated.state = State::Taken;
			if (handle != 0)
			{
				batch->taken_count.fetch_add(1, std::memory_order_relaxed);
				batch->taken_while_running_count.fetch_add(1, std::memory_order_relaxed);
			}
			return handle;
		}
		return 0;
	}
	if (job.state == State::Done)
	{
		const u64 handle = job.handle;
		job.handle = 0;
		job.state = State::Taken;
		if (handle != 0)
			batch->taken_count.fetch_add(1, std::memory_order_relaxed);
		return handle;
	}
	if (job.state == State::Pending)
	{
		job.state = State::Cancelled;
		batch->cancelled_count.fetch_add(1, std::memory_order_relaxed);
	}
	return 0;
}

void GSCompileQueue::CancelBatch(const DestroyFn& destroy_fn)
{
	std::shared_ptr<Batch> old_batch;
	{
		std::lock_guard state_lock(m_state_mutex);
		old_batch = std::move(m_current_batch);
		for (std::thread& t : m_active_threads)
			m_retired_threads.push_back(std::move(t));
		m_active_threads.clear();
		ReapRetiredIfIdle();
	}
	if (!old_batch)
		return;

	std::vector<u64> to_destroy;
	{
		std::lock_guard lock(old_batch->mutex);
		old_batch->cancelled = true;
		old_batch->job_cv.notify_all();
		DrainUntakenLocked(*old_batch, to_destroy);
	}
	const DestroyFn& dtor = destroy_fn ? destroy_fn : old_batch->destroy_fn;
	if (dtor)
	{
		for (u64 handle : to_destroy)
			dtor(handle);
	}
}

void GSCompileQueue::Stop(const DestroyFn& destroy_fn)
{
	std::shared_ptr<Batch> old_batch;
	std::vector<std::thread> to_join;
	{
		std::lock_guard state_lock(m_state_mutex);
		old_batch = std::move(m_current_batch);
		to_join = std::move(m_retired_threads);
		for (std::thread& t : m_active_threads)
			to_join.push_back(std::move(t));
		m_active_threads.clear();
		m_retired_threads.clear();
	}
	if (old_batch)
	{
		std::lock_guard lock(old_batch->mutex);
		old_batch->cancelled = true;
		old_batch->job_cv.notify_all();
	}
	for (std::thread& t : to_join)
	{
		if (t.joinable())
			t.join();
	}
	if (!old_batch)
		return;
	std::vector<u64> to_destroy;
	{
		std::lock_guard lock(old_batch->mutex);
		DrainUntakenLocked(*old_batch, to_destroy);
	}
	const DestroyFn& dtor = destroy_fn ? destroy_fn : old_batch->destroy_fn;
	if (dtor)
	{
		for (u64 handle : to_destroy)
			dtor(handle);
	}
}

GSCompileQueue::Stats GSCompileQueue::GetStats() const
{
	Stats s{};
	s.active_workers = m_live_workers.load(std::memory_order_acquire);
	std::shared_ptr<Batch> batch;
	{
		std::lock_guard state_lock(m_state_mutex);
		batch = m_current_batch;
	}
	if (batch)
	{
		std::lock_guard lock(batch->mutex);
		s.queued = batch->jobs.size();
		s.completed = batch->completed_count.load(std::memory_order_relaxed);
		s.taken = batch->taken_count.load(std::memory_order_relaxed);
		s.taken_while_running = batch->taken_while_running_count.load(std::memory_order_relaxed);
		s.wait_running_ns = batch->wait_running_ns.load(std::memory_order_relaxed);
		s.cancelled = batch->cancelled_count.load(std::memory_order_relaxed);
	}
	return s;
}
