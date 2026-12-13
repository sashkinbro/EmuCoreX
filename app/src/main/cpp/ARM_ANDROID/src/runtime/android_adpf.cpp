// SPDX-License-Identifier: GPL-3.0+
#include "emucorex/android_adpf.h"

#include <algorithm>
#include <mutex>
#include <vector>

#if defined(__ANDROID__)
#include <dlfcn.h>
#endif

namespace
{
#if defined(__ANDROID__)
	struct APerformanceHintManager;
	struct APerformanceHintSession;

	using FnGetManager = APerformanceHintManager* (*)();
	using FnCreateSession = APerformanceHintSession* (*)(APerformanceHintManager*, const int32_t*, size_t, int64_t);
	using FnUpdateTargetWorkDuration = int (*)(APerformanceHintSession*, int64_t);
	using FnReportActualWorkDuration = int (*)(APerformanceHintSession*, int64_t);
	using FnCloseSession = void (*)(APerformanceHintSession*);
	using FnSetThreads = int (*)(APerformanceHintSession*, const int32_t*, size_t);

	struct AdpfApi
	{
		bool attempted = false;
		bool available = false;
		FnGetManager get_manager = nullptr;
		FnCreateSession create_session = nullptr;
		FnUpdateTargetWorkDuration update_target = nullptr;
		FnReportActualWorkDuration report_actual = nullptr;
		FnCloseSession close_session = nullptr;
		FnSetThreads set_threads = nullptr;
		APerformanceHintManager* manager = nullptr;
	};

	std::mutex s_adpf_mutex;
	AdpfApi s_api;
	APerformanceHintSession* s_session = nullptr;
	std::vector<int32_t> s_session_tids;
	int64_t s_target_ns = 0;

	constexpr int64_t kMinTargetNs = 4'000'000;   // 250 Hz
	constexpr int64_t kMaxTargetNs = 50'000'000;  // 20 Hz
	constexpr int64_t kMinActualNs = 1'000'000;   // 1 ms
	constexpr int64_t kMaxActualNs = 100'000'000; // 100 ms

	bool EnsureAdpfLoadedLocked()
	{
		if (s_api.attempted)
			return s_api.available;
		s_api.attempted = true;

		void* libandroid = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
		if (!libandroid)
			return false;

		s_api.get_manager = reinterpret_cast<FnGetManager>(dlsym(libandroid, "APerformanceHint_getManager"));
		s_api.create_session = reinterpret_cast<FnCreateSession>(dlsym(libandroid, "APerformanceHint_createSession"));
		s_api.update_target = reinterpret_cast<FnUpdateTargetWorkDuration>(
			dlsym(libandroid, "APerformanceHint_updateTargetWorkDuration"));
		s_api.report_actual = reinterpret_cast<FnReportActualWorkDuration>(
			dlsym(libandroid, "APerformanceHint_reportActualWorkDuration"));
		s_api.close_session = reinterpret_cast<FnCloseSession>(dlsym(libandroid, "APerformanceHint_closeSession"));
		s_api.set_threads = reinterpret_cast<FnSetThreads>(dlsym(libandroid, "APerformanceHint_setThreads"));

		if (!s_api.get_manager || !s_api.create_session || !s_api.update_target ||
			!s_api.report_actual || !s_api.close_session)
		{
			return false;
		}

		s_api.manager = s_api.get_manager();
		s_api.available = (s_api.manager != nullptr);
		return s_api.available;
	}

	void CloseSessionLocked()
	{
		if (s_session && s_api.close_session)
			s_api.close_session(s_session);
		s_session = nullptr;
		s_session_tids.clear();
		s_target_ns = 0;
	}
#endif
} // namespace

void AndroidAdpf::UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns)
{
#if defined(__ANDROID__)
	std::vector<int32_t> filtered;
	if (tids && count > 0)
	{
		filtered.reserve(count);
		for (size_t i = 0; i < count; ++i)
		{
			if (tids[i] > 0)
				filtered.push_back(tids[i]);
		}
		std::sort(filtered.begin(), filtered.end());
		filtered.erase(std::unique(filtered.begin(), filtered.end()), filtered.end());
	}

	const int64_t clamped_target = std::clamp<int64_t>(target_ns > 0 ? target_ns : 16'666'667LL, kMinTargetNs, kMaxTargetNs);

	std::lock_guard lock(s_adpf_mutex);
	if (!EnsureAdpfLoadedLocked())
		return;

	if (filtered.empty())
	{
		CloseSessionLocked();
		return;
	}

	if (s_session && s_session_tids == filtered)
	{
		if (s_target_ns != clamped_target)
		{
			if (s_api.update_target(s_session, clamped_target) == 0)
				s_target_ns = clamped_target;
		}
		return;
	}

	if (s_session && s_api.set_threads &&
		s_api.set_threads(s_session, filtered.data(), filtered.size()) == 0)
	{
		s_session_tids = std::move(filtered);
		if (s_target_ns != clamped_target && s_api.update_target(s_session, clamped_target) == 0)
			s_target_ns = clamped_target;
		return;
	}

	CloseSessionLocked();
	s_session = s_api.create_session(s_api.manager, filtered.data(), filtered.size(), clamped_target);
	if (s_session)
	{
		s_session_tids = std::move(filtered);
		s_target_ns = clamped_target;
	}
#else
	(void)tids;
	(void)count;
	(void)target_ns;
#endif
}

void AndroidAdpf::UpdateTargetDuration(int64_t target_ns)
{
#if defined(__ANDROID__)
	const int64_t clamped_target = std::clamp<int64_t>(target_ns > 0 ? target_ns : 16'666'667LL, kMinTargetNs, kMaxTargetNs);
	std::lock_guard lock(s_adpf_mutex);
	if (!s_session || !s_api.available || s_target_ns == clamped_target)
		return;
	if (s_api.update_target(s_session, clamped_target) == 0)
		s_target_ns = clamped_target;
#else
	(void)target_ns;
#endif
}

void AndroidAdpf::ReportActualDuration(int64_t actual_ns)
{
#if defined(__ANDROID__)
	if (actual_ns <= 0)
		return;
	std::unique_lock lock(s_adpf_mutex, std::try_to_lock);
	if (!lock.owns_lock() || !s_session || !s_api.available)
		return;
	const int64_t clamped = std::clamp(actual_ns, kMinActualNs, kMaxActualNs);
	s_api.report_actual(s_session, clamped);
#else
	(void)actual_ns;
#endif
}

void AndroidAdpf::Shutdown()
{
#if defined(__ANDROID__)
	std::lock_guard lock(s_adpf_mutex);
	CloseSessionLocked();
#endif
}
