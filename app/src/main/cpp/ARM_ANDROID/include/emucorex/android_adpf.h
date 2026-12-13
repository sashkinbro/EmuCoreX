// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <cstddef>
#include <cstdint>

namespace AndroidAdpf
{
	void UpdateSessionThreads(const int32_t* tids, size_t count, int64_t target_ns);
	void UpdateTargetDuration(int64_t target_ns);
	void ReportActualDuration(int64_t actual_ns);
	void Shutdown();
} // namespace AndroidAdpf
