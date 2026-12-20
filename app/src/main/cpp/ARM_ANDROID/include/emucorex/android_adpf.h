// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <cstddef>
#include <cstdint>

namespace AndroidAdpf
{
	inline constexpr double kTargetHeadroomScale = 0.85;
	int64_t ComputeTargetDurationNs(float fps, float target_speed);
	bool ShouldReportBusyDurationNs(int64_t busy_ns, int64_t frame_period_ns);

	void UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns);
	void UpdateTargetDuration(int64_t target_ns);
	void ReportActualDuration(int64_t actual_ns);
	void Shutdown();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	void TestPolicy(void (*check)(bool, const char*));
#endif
} // namespace AndroidAdpf
