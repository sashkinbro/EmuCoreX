// SPDX-License-Identifier: GPL-3.0+
#include "emucorex/android_adpf.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <vector>

#if defined(__ANDROID__)
#include <dlfcn.h>
#include <unistd.h>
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

	std::vector<int32_t> FilterAndDedupeTids(const int32_t* tids, size_t count)
	{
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
		return filtered;
	}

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

int64_t AndroidAdpf::ComputeTargetDurationNs(float fps, float target_speed)
{
	const float speed = (target_speed > 0.0f) ? target_speed : 1.0f;
	const float clamped_fps = (fps > 1.0f) ? std::clamp(fps * speed, 25.0f, 120.0f) : 60.0f;
	const double frame_ns = 1'000'000'000.0 / static_cast<double>(clamped_fps);
	const int64_t headroom_ns = static_cast<int64_t>(frame_ns * kTargetHeadroomScale);
	return std::clamp<int64_t>(headroom_ns, 4'000'000LL, 50'000'000LL);
}

bool AndroidAdpf::ShouldReportBusyDurationNs(int64_t busy_ns, int64_t frame_period_ns)
{
	if (busy_ns <= 0)
		return false;
	if (frame_period_ns > 0 && busy_ns > frame_period_ns * 4)
		return false;
	return true;
}

void AndroidAdpf::UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns)
{
#if defined(__ANDROID__)
	std::vector<int32_t> filtered = FilterAndDedupeTids(tids, count);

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

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
void AndroidAdpf::TestPolicy(void (*check)(bool, const char*))
{
	// 59.94 fps * 1.0 -> 16.683ms * 0.85 ~= 14.181ms
	const int64_t t60 = ComputeTargetDurationNs(59.94f, 1.0f);
	check(t60 >= 14'100'000LL && t60 <= 14'250'000LL, "sys-wave2-opt ADPF 59.94fps 0.85 headroom target");
	// 50.0 fps * 1.0 -> 20.0ms * 0.85 = 17.0ms
	const int64_t t50 = ComputeTargetDurationNs(50.0f, 1.0f);
	check(t50 == 17'000'000LL, "sys-wave2-opt ADPF 50fps 0.85 headroom target");
	// Bounds clamping: extreme fps
	check(ComputeTargetDurationNs(240.0f, 1.0f) >= 4'000'000LL, "sys-wave2-opt ADPF high-fps lower bound clamp");
	check(ComputeTargetDurationNs(5.0f, 1.0f) <= 50'000'000LL, "sys-wave2-opt ADPF low-fps upper bound clamp");
	check(ComputeTargetDurationNs(0.0f, 0.0f) == static_cast<int64_t>((1'000'000'000.0 / 60.0) * 0.85),
		"sys-wave2-opt ADPF default 60fps target");

	// Outlier rejection (>4x frame period)
	check(!ShouldReportBusyDurationNs(0, 16'666'667LL), "sys-wave2-opt ADPF rejects zero busy duration");
	check(!ShouldReportBusyDurationNs(-5, 16'666'667LL), "sys-wave2-opt ADPF rejects negative busy duration");
	check(ShouldReportBusyDurationNs(12'000'000LL, 16'666'667LL), "sys-wave2-opt ADPF accepts normal busy duration");
	check(ShouldReportBusyDurationNs(66'000'000LL, 16'666'667LL), "sys-wave2-opt ADPF accepts <=4x busy duration");
	check(!ShouldReportBusyDurationNs(67'000'000LL, 16'666'667LL), "sys-wave2-opt ADPF rejects >4x outlier duration");

	// TID filtering and deduplication
	const std::array<int32_t, 6> raw_tids = {0, -1, 42, 17, 42, 9};
	const std::vector<int32_t> deduped = FilterAndDedupeTids(raw_tids.data(), raw_tids.size());
	check(deduped.size() == 3 && deduped[0] == 9 && deduped[1] == 17 && deduped[2] == 42,
		"sys-wave2-opt ADPF filters invalid TIDs and deduplicates");

#if defined(__ANDROID__)
	// Real-device non-crashing lifecycle smoke test (API 33+ or graceful no-op).
	const int32_t self_tid = static_cast<int32_t>(gettid());
	const int32_t tids[1] = {self_tid};
	UpdateSessionThreads(tids, 1, t60);
	UpdateTargetDuration(t50);
	ReportActualDuration(10'000'000LL);
	Shutdown();
	check(true, "sys-wave2-opt ADPF lifecycle smoke test completed");
#endif
}
#endif
