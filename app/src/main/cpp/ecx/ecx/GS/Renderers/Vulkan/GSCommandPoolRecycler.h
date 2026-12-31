// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

// Resetting a command pool frees everything the driver built for the frame recorded into it, which is a noticeable
// part of the GS thread's time (8 % in Shadow of the Colossus on Adreno). A pool is externally synchronised on its
// own, so a frame that has retired is cleaned here while the GS thread records the next one into a clean pool.
//
// One spare set goes round: Exchange() gives the used set in and takes the clean one out. The GS thread never waits;
// when the previous set is not ready yet it is told so and resets its own.
template <class Set>
class GSCommandPoolRecycler
{
public:
	GSCommandPoolRecycler() = default;
	~GSCommandPoolRecycler() { Stop(); }
	GSCommandPoolRecycler(const GSCommandPoolRecycler&) = delete;
	GSCommandPoolRecycler& operator=(const GSCommandPoolRecycler&) = delete;

	bool IsRunning() const { return m_thread.joinable(); }

	void Start(const Set& clean, std::function<void(Set&)> reset, std::function<void()> on_thread_start = {})
	{
		Stop();
		m_set = clean;
		m_used = m_exit = false;
		m_reset = std::move(reset);
		m_thread = std::thread([this, on_thread_start = std::move(on_thread_start)] {
			if (on_thread_start)
				on_thread_start();
			Main();
		});
	}

	// `set` must have retired: nothing records into it and the GPU is done with it.
	bool Exchange(Set& set)
	{
		if (!m_thread.joinable())
			return false;
		{
			std::lock_guard lock(m_mutex);
			if (m_used)
				return false;
			std::swap(m_set, set);
			m_used = true;
		}
		m_cv.notify_one();
		return true;
	}

	// Finishes the reset under way and returns the spare set, which is the caller's to destroy.
	Set Stop()
	{
		if (!m_thread.joinable())
			return {};
		{
			std::lock_guard lock(m_mutex);
			m_exit = true;
		}
		m_cv.notify_one();
		m_thread.join();
		return std::exchange(m_set, Set{});
	}

private:
	void Main()
	{
		std::unique_lock lock(m_mutex);
		for (;;)
		{
			m_cv.wait(lock, [this] { return m_used || m_exit; });
			if (!m_used)
				return;
			lock.unlock();
			m_reset(m_set); // nobody else touches the set while m_used is up
			lock.lock();
			m_used = false;
		}
	}

	std::thread m_thread;
	std::mutex m_mutex;
	std::condition_variable m_cv;
	std::function<void(Set&)> m_reset;
	Set m_set{};
	bool m_used = false;
	bool m_exit = false;
};
