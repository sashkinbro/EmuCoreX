// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include "common/HostSys.h"
#include "common/Threading.h"

#include <algorithm>
#include <atomic>

#if defined(__linux__)
#include <linux/membarrier.h>
#include <sched.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

/// A semaphore between two threads: one only posts, the other only takes. A post is a store: no atomic addition on a line both
/// write, which made the poster wait for the line, and for all its stores before it, every time.
///
/// The taker says that it may sleep before it does (m_watched). The poster stores first and looks at that second, the taker the
/// other way round, so one of them has to see the other. That needs a full barrier on both sides:
/// - The taker sets m_watched through membarrier(PRIVATE_EXPEDITED), which puts a full barrier into every running thread of the
///   process. A post made before it is seen by the taker's check behind it, and one made later sees m_watched. The poster needs
///   nothing but the order of the two in the program.
/// - While m_watched is set, the poster has its own barrier. So a taker that waits for almost every post (the GS is ahead of
///   VU1) pays for membarrier once, and takes m_watched away again after m_need takes without a sleep.
/// - Where the kernel has no such membarrier, m_watched stays set for good.
class KickSemaphore
{
public:
	KickSemaphore()
		: m_barrier(Register())
	{
		m_watched.store(!m_barrier, std::memory_order_relaxed);
	}

	/// The poster
	void Post()
	{
		m_posted.store(static_cast<s32>(static_cast<u32>(m_posted.load(std::memory_order_relaxed)) + 1), std::memory_order_release);
		std::atomic_signal_fence(std::memory_order_seq_cst);
		if (m_watched.load(std::memory_order_relaxed) && s_mutation != 1) [[unlikely]]
		{
			std::atomic_thread_fence(std::memory_order_seq_cst);
			if (m_sleeping.load(std::memory_order_relaxed) && m_sleeping.exchange(false, std::memory_order_acq_rel))
				m_sema.Post();
		}
	}

	/// The taker: all that has been posted and not taken, and how many that was
	u32 TryTakeAll()
	{
		const u32 posted = Posted();
		const u32 count = posted - m_taken;
		m_taken = posted;
		if (count)
			Quieter();
		return count;
	}

	/// The taker: takes one, waits until there is one. First in WFE, where the poster's store itself is what wakes this core: a sleep in
	/// the kernel costs both threads a call, and programs that follow each other by some 70 us made 14000 of those a second.
	void Wait()
	{
		for (u32 waited = 0; Posted() == m_taken && waited < SPIN_TIME_NS && s_spin;)
			waited += ShortSpinOn(m_posted, static_cast<s32>(m_taken));
		if (Posted() != m_taken)
			Quieter();
		while (Posted() == m_taken)
		{
			++m_sleeps;
			if (!m_watched.load(std::memory_order_relaxed))
			{
				m_watched.store(true, std::memory_order_relaxed);
				++m_barriers;
				// It costs as much as some hundred of the poster's barriers. If it did not last that long, next time it takes longer.
				m_need = m_taken - m_unwatched < kWorth ? std::min(m_need * 2, kMostQuiet) : kQuiet;
				if (s_mutation != 2 && !Barrier())
				{
					// Not after a successful registration; if it does happen, m_watched stays for good and this once nobody sleeps.
					m_barrier = false;
					sched_yield();
					continue;
				}
			}
			m_quiet = m_need;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			if (s_between)
				s_between(*this);
#endif
			m_sleeping.store(true, std::memory_order_relaxed);
			std::atomic_thread_fence(std::memory_order_seq_cst);
			// Nobody posts to m_sema unless he took m_sleeping away, and then he does. That may be for a post that was taken before
			// this call: the poster stores first and looks for a sleeper later. So what counts is m_posted, not the wake.
			if (Posted() == m_taken || s_mutation == 3 || !m_sleeping.exchange(false, std::memory_order_acq_rel))
				m_sema.Wait();
			if (s_mutation == 4)
				break;
		}
		++m_taken;
	}

private:
	u32 Posted() const { return static_cast<u32>(m_posted.load(std::memory_order_acquire)); }
	void Quieter()
	{
		if (m_barrier && m_quiet && --m_quiet == 0)
		{
			m_watched.store(false, std::memory_order_relaxed);
			m_unwatched = m_taken;
		}
	}
	friend struct KickSemaphoreOracle;
	static constexpr u32 kQuiet = 16, kMostQuiet = 4096, kWorth = 256;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	// 1: the poster does not look for a sleeper, 2: no barrier of the taker's, 3: it sleeps though something has come meanwhile,
	// 4: it takes a wake for a post
	static inline std::atomic<int> s_mutation{0};
	// whether it waits in WFE first: without, it sleeps wherever it has to wait
	static inline std::atomic<bool> s_spin{true};
	// something that happens between the taker's look at the count and its word that it sleeps
	static inline void (*s_between)(KickSemaphore&) = nullptr;
#else
	static constexpr int s_mutation = 0;
	static constexpr bool s_spin = true;
#endif

	static long Call(int cmd)
	{
#if defined(__linux__)
		return syscall(__NR_membarrier, cmd, 0, 0);
#else
		return -1;
#endif
	}
	static bool Register()
	{
#if defined(__linux__)
		static const bool s_ok = [] {
			const long cmds = Call(MEMBARRIER_CMD_QUERY);
			return cmds >= 0 && (cmds & MEMBARRIER_CMD_PRIVATE_EXPEDITED) && Call(MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED) == 0;
		}();
		return s_ok;
#else
		return false;
#endif
	}
	static bool Barrier()
	{
#if defined(__linux__)
		return Call(MEMBARRIER_CMD_PRIVATE_EXPEDITED) == 0;
#else
		return false;
#endif
	}

	// the poster's
	alignas(__cachelinesize) std::atomic<s32> m_posted{0};
	// the taker's; the poster reads it, and writes m_sleeping when he wakes the taker
	alignas(__cachelinesize) std::atomic<bool> m_watched{false};
	std::atomic<bool> m_sleeping{false};
	u32 m_taken = 0;
	u32 m_quiet = 0;     // takes until m_watched goes
	u32 m_need = kQuiet; // what m_quiet starts from
	u32 m_unwatched = 0; // m_taken when m_watched went
	u64 m_barriers = 0, m_sleeps = 0;
	bool m_barrier;
	Threading::KernelSemaphore m_sema;
};
