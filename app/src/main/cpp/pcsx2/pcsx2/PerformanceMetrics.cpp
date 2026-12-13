// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

#include "common/Timer.h"
#include "common/Threading.h"

#include "PerformanceMetrics.h"

#include "GS.h"
#include "GS/GSCapture.h"
#include "MTGS.h"
#include "MTVU.h"
#include "VMManager.h"

#if defined(__ANDROID__)
#include "emucorex/android_adpf.h"
#endif

// A half-second window keeps the overlay responsive after a hitch without becoming noisy.
static const float UPDATE_INTERVAL = 0.5f;

static float s_fps = 0.0f;
static float s_internal_fps = 0.0f;
static float s_minimum_frame_time = 0.0f;
static float s_minimum_frame_time_accumulator = 0.0f;
static float s_average_frame_time = 0.0f;
static float s_average_frame_time_accumulator = 0.0f;
static float s_maximum_frame_time = 0.0f;
static float s_maximum_frame_time_accumulator = 0.0f;
static u32 s_frames_since_last_update = 0;
static u32 s_unskipped_frames_since_last_update = 0;
static u32 s_frame_time_samples_since_last_update = 0;
static Common::Timer s_last_update_time;
static Common::Timer s_last_frame_time;

#if defined(__ANDROID__)
static constexpr bool DEFAULT_OPTIONAL_METRICS_ENABLED = false;
#else
static constexpr bool DEFAULT_OPTIONAL_METRICS_ENABLED = true;
#endif

// frame number, updated by the GS thread
static u64 s_frame_number = 0;

// internal fps heuristics
static PerformanceMetrics::InternalFPSMethod s_internal_fps_method = PerformanceMetrics::InternalFPSMethod::None;
static u32 s_gs_framebuffer_blits_since_last_update = 0;
static u32 s_gs_privileged_register_writes_since_last_update = 0;

static Threading::ThreadHandle s_cpu_thread_handle;
static std::mutex s_iop_thread_mutex;
static Threading::ThreadHandle s_iop_thread_handle;
static u64 s_last_iop_time = 0;
static bool s_iop_thread_usage_active = false;
static u64 s_last_cpu_time = 0;
static u64 s_last_gs_time = 0;
static u64 s_last_vu_time = 0;
static u64 s_last_capture_time = 0;
static u64 s_last_ticks = 0;
static std::atomic_bool s_cpu_thread_usage_requested{DEFAULT_OPTIONAL_METRICS_ENABLED};
static bool s_cpu_thread_usage_active = DEFAULT_OPTIONAL_METRICS_ENABLED;

static double s_cpu_thread_usage = 0.0f;
static double s_cpu_thread_time = 0.0f;
static std::mutex s_gs_back_thread_mutex;
static Threading::ThreadHandle s_gs_back_thread_handle;
static std::atomic<bool> s_has_gs_back_thread{false};
static u64 s_last_gs_back_time=0;
static float s_gs_back_thread_usage=0.0f,s_gs_back_thread_time=0.0f;
static u64 SampleGSBackThreadCPUTime()
{
	if(!s_has_gs_back_thread.load(std::memory_order_relaxed))return 0;
	std::lock_guard lock(s_gs_back_thread_mutex);
	const u64 now=s_gs_back_thread_handle?s_gs_back_thread_handle.GetCPUTime():s_last_gs_back_time;
	const u64 delta=now>s_last_gs_back_time?now-s_last_gs_back_time:0;
	s_last_gs_back_time=now;return delta;
}
static float s_gs_thread_usage = 0.0f;
static float s_gs_thread_time = 0.0f;
static float s_vu_thread_usage = 0.0f;
static float s_vu_thread_time = 0.0f;
static float s_iop_thread_usage = 0.0f;
static float s_iop_thread_time = 0.0f;
static float s_capture_thread_usage = 0.0f;
static float s_capture_thread_time = 0.0f;

static PerformanceMetrics::FrameTimeHistory s_frame_time_history;
static u32 s_frame_time_history_pos = 0;
static std::atomic_bool s_frame_time_stats_requested{DEFAULT_OPTIONAL_METRICS_ENABLED};
static bool s_frame_time_stats_active = DEFAULT_OPTIONAL_METRICS_ENABLED;
static std::atomic_bool s_frame_time_history_requested{DEFAULT_OPTIONAL_METRICS_ENABLED};
static bool s_frame_time_history_active = DEFAULT_OPTIONAL_METRICS_ENABLED;

struct GSSWThreadStats
{
	Threading::ThreadHandle handle;
	u64 last_cpu_time = 0;
	double usage = 0.0;
	double time = 0.0;
};
std::vector<GSSWThreadStats> s_gs_sw_threads;

static float s_average_gpu_time = 0.0f;
static float s_accumulated_gpu_time = 0.0f;
static float s_gpu_usage = 0.0f;
static u32 s_presents_since_last_update = 0;
static double s_average_gpu_vs_invocations = 0.0;
static double s_average_gpu_ps_invocations = 0.0;
static u64 s_accumulated_gpu_vs_invocations = 0;
static u64 s_accumulated_gpu_ps_invocations = 0;

void PerformanceMetrics::Clear()
{
	Reset();

	s_fps = 0.0f;
	s_internal_fps = 0.0f;
	s_minimum_frame_time = 0.0f;
	s_average_frame_time = 0.0f;
	s_maximum_frame_time = 0.0f;
	s_internal_fps_method = PerformanceMetrics::InternalFPSMethod::None;

	s_cpu_thread_usage = 0.0f;
	s_cpu_thread_time = 0.0f;
	s_gs_thread_usage = 0.0f;
	s_gs_thread_time = 0.0f;
	s_vu_thread_usage = 0.0f;
	s_vu_thread_time = 0.0f;
	{
		std::lock_guard lock(s_iop_thread_mutex);
		s_iop_thread_usage = 0.0f;
		s_iop_thread_time = 0.0f;
	}
	s_capture_thread_usage = 0.0f;
	s_capture_thread_time = 0.0f;

	s_average_gpu_time = 0.0f;
	s_gpu_usage = 0.0f;

	s_frame_number = 0;

	s_frame_time_history.fill(0.0f);
	s_frame_time_history_pos = 0;
}

void PerformanceMetrics::Reset()
{
	s_gs_back_thread_usage=0.0f;s_gs_back_thread_time=0.0f;
	s_frames_since_last_update = 0;
	s_unskipped_frames_since_last_update = 0;
	s_frame_time_samples_since_last_update = 0;
	s_gs_framebuffer_blits_since_last_update = 0;
	s_gs_privileged_register_writes_since_last_update = 0;
	s_minimum_frame_time_accumulator = 0.0f;
	s_average_frame_time_accumulator = 0.0f;
	s_maximum_frame_time_accumulator = 0.0f;

	s_accumulated_gpu_time = 0.0f;
	s_presents_since_last_update = 0;

	SampleGSBackThreadCPUTime();
	s_last_update_time.Reset();
	s_last_frame_time.Reset();

	s_cpu_thread_usage_active = s_cpu_thread_usage_requested.load(std::memory_order_relaxed) || GSConfig.OsdShowCPU;
	if (s_cpu_thread_usage_active)
	{
		s_last_cpu_time = s_cpu_thread_handle.GetCPUTime();
		s_last_gs_time = MTGS::GetThreadHandle().GetCPUTime();
		s_last_vu_time = THREAD_VU1 ? vu1Thread.GetThreadHandle().GetCPUTime() : 0;
		s_last_ticks = GetCPUTicks();
		s_last_capture_time = GSCapture::IsCapturing() ? GSCapture::GetEncoderThreadHandle().GetCPUTime() : 0;

		for (GSSWThreadStats& stat : s_gs_sw_threads)
			stat.last_cpu_time = stat.handle.GetCPUTime();
	}
	{
		std::lock_guard lock(s_iop_thread_mutex);
		s_last_iop_time = s_iop_thread_handle ? s_iop_thread_handle.GetCPUTime() : 0;
		s_iop_thread_usage_active = false;
		s_iop_thread_usage = 0.0f;
		s_iop_thread_time = 0.0f;
	}
	s_frame_time_stats_active = s_frame_time_stats_requested.load(std::memory_order_relaxed) ||
		GSConfig.OsdShowGSStats || GSConfig.OsdShowFrameTimes;
	s_frame_time_history_active = s_frame_time_history_requested.load(std::memory_order_relaxed) ||
		GSConfig.OsdShowFrameTimes;
}

void PerformanceMetrics::Update(bool gs_register_write, bool fb_blit, bool is_skipping_present)
{
	if (!is_skipping_present)
	{
		const bool collect_frame_history = s_frame_time_history_requested.load(std::memory_order_relaxed) ||
			GSConfig.OsdShowFrameTimes;
		const bool collect_frame_time_stats = collect_frame_history ||
			s_frame_time_stats_requested.load(std::memory_order_relaxed) || GSConfig.OsdShowGSStats;
		if (collect_frame_time_stats)
		{
			if (!s_frame_time_stats_active)
			{
				s_last_frame_time.Reset();
				s_frame_time_stats_active = true;
			}
			else
			{
				const float frame_time = s_last_frame_time.GetTimeMillisecondsAndReset();
				s_minimum_frame_time_accumulator = (s_minimum_frame_time_accumulator == 0.0f) ?
					frame_time : std::min(s_minimum_frame_time_accumulator, frame_time);
				s_average_frame_time_accumulator += frame_time;
				s_maximum_frame_time_accumulator = std::max(s_maximum_frame_time_accumulator, frame_time);
				s_frame_time_samples_since_last_update++;
				if (collect_frame_history)
				{
					if (!s_frame_time_history_active)
					{
						s_frame_time_history.fill(0.0f);
						s_frame_time_history_pos = 0;
						s_frame_time_history_active = true;
					}
					s_frame_time_history[s_frame_time_history_pos] = frame_time;
					s_frame_time_history_pos = (s_frame_time_history_pos + 1) % NUM_FRAME_TIME_SAMPLES;
				}
			}
		}
		else
		{
			s_frame_time_stats_active = false;
		}
		if (!collect_frame_history)
			s_frame_time_history_active = false;
		s_unskipped_frames_since_last_update++;
	}

#if defined(__ANDROID__)
	if (!is_skipping_present)
	{
		static Common::Timer::Value s_adpf_last_frame_ticks = 0;
		const Common::Timer::Value adpf_now = Common::Timer::GetCurrentValue();
		if (s_adpf_last_frame_ticks != 0)
		{
			const double elapsed_sec = Common::Timer::ConvertValueToSeconds(adpf_now - s_adpf_last_frame_ticks);
			if (elapsed_sec > 0.0)
				AndroidAdpf::ReportActualDuration(static_cast<int64_t>(elapsed_sec * 1'000'000'000.0));
		}
		s_adpf_last_frame_ticks = adpf_now;
	}
#endif

	s_frames_since_last_update++;
	s_gs_privileged_register_writes_since_last_update += static_cast<u32>(gs_register_write);
	s_gs_framebuffer_blits_since_last_update += static_cast<u32>(fb_blit);
	s_frame_number++;

	const Common::Timer::Value now_ticks = Common::Timer::GetCurrentValue();
	const Common::Timer::Value ticks_diff = now_ticks - s_last_update_time.GetStartValue();
	const float time = Common::Timer::ConvertValueToSeconds(ticks_diff);
	if (time < UPDATE_INTERVAL)
		return;

	s_last_update_time.ResetTo(now_ticks);
	s_minimum_frame_time = std::exchange(s_minimum_frame_time_accumulator, 0.0f);
	s_average_frame_time = s_frame_time_samples_since_last_update > 0 ?
		std::exchange(s_average_frame_time_accumulator, 0.0f) /
			static_cast<float>(s_frame_time_samples_since_last_update) :
		std::exchange(s_average_frame_time_accumulator, 0.0f);
	s_maximum_frame_time = std::exchange(s_maximum_frame_time_accumulator, 0.0f);
	s_frame_time_samples_since_last_update = 0;
	// A short window can contain no presented frame at all (frame skipping, present throttle);
	// guard the averages so the overlay never shows a division by zero.
	const float unskipped_frames = static_cast<float>(std::max(s_unskipped_frames_since_last_update, 1u));
	s_fps = static_cast<float>(s_frames_since_last_update) / time;
	s_average_gpu_time = s_accumulated_gpu_time / unskipped_frames;
	s_average_gpu_vs_invocations = static_cast<double>(s_accumulated_gpu_vs_invocations) / static_cast<double>(unskipped_frames);
	s_average_gpu_ps_invocations = static_cast<double>(s_accumulated_gpu_ps_invocations) / static_cast<double>(unskipped_frames);
	s_gpu_usage = s_accumulated_gpu_time / (time * 10.0f);
	s_accumulated_gpu_time = 0.0f;
	s_accumulated_gpu_vs_invocations = 0;
	s_accumulated_gpu_ps_invocations = 0;

	// prefer privileged register write based framerate detection, it's less likely to have false positives
	if (s_gs_privileged_register_writes_since_last_update > 0 && !EmuConfig.Gamefixes.BlitInternalFPSHack)
	{
		s_internal_fps = static_cast<float>(s_gs_privileged_register_writes_since_last_update) / time;
		s_internal_fps_method = InternalFPSMethod::GSPrivilegedRegister;
	}
	else if (s_gs_framebuffer_blits_since_last_update > 0)
	{
		s_internal_fps = static_cast<float>(s_gs_framebuffer_blits_since_last_update) / time;
		s_internal_fps_method = InternalFPSMethod::DISPFBBlit;
	}
	else
	{
		s_internal_fps = 0;
		s_internal_fps_method = InternalFPSMethod::None;
	}

	s_gs_privileged_register_writes_since_last_update = 0;
	s_gs_framebuffer_blits_since_last_update = 0;

	const bool collect_cpu_thread_usage =
		s_cpu_thread_usage_requested.load(std::memory_order_relaxed) || GSConfig.OsdShowCPU;
	if (collect_cpu_thread_usage)
	{
		const u64 ticks = GetCPUTicks();
		const u64 cpu_time = s_cpu_thread_handle.GetCPUTime();
		const u64 gs_back_delta=SampleGSBackThreadCPUTime();
		const u64 gs_time = MTGS::GetThreadHandle().GetCPUTime();
		const u64 vu_time = THREAD_VU1 ? vu1Thread.GetThreadHandle().GetCPUTime() : 0;
		u64 iop_time = 0;
		const u64 capture_time = GSCapture::IsCapturing() ? GSCapture::GetEncoderThreadHandle().GetCPUTime() : 0;

		if (s_cpu_thread_usage_active)
		{
			const u64 ticks_delta = ticks - s_last_ticks;
			const double pct_divider =
				100.0 * (1.0 / ((static_cast<double>(ticks_delta) * static_cast<double>(Threading::GetThreadTicksPerSecond())) /
								   static_cast<double>(GetTickFrequency())));
			const double time_divider = 1000.0 * (1.0 / static_cast<double>(Threading::GetThreadTicksPerSecond())) *
				(1.0 / static_cast<double>(s_frames_since_last_update));

			s_cpu_thread_usage = static_cast<double>(cpu_time - s_last_cpu_time) * pct_divider;
			s_gs_back_thread_usage=static_cast<double>(gs_back_delta)*pct_divider;
			s_gs_back_thread_time=static_cast<double>(gs_back_delta)*time_divider;
			s_gs_thread_usage = static_cast<double>(gs_time - s_last_gs_time) * pct_divider;
			s_vu_thread_usage = static_cast<double>(vu_time - s_last_vu_time) * pct_divider;
			s_capture_thread_usage = static_cast<double>(capture_time - s_last_capture_time) * pct_divider;
			s_cpu_thread_time = static_cast<double>(cpu_time - s_last_cpu_time) * time_divider;
			s_gs_thread_time = static_cast<double>(gs_time - s_last_gs_time) * time_divider;
			s_vu_thread_time = static_cast<double>(vu_time - s_last_vu_time) * time_divider;
			s_capture_thread_time = static_cast<double>(capture_time - s_last_capture_time) * time_divider;

			for (GSSWThreadStats& thread : s_gs_sw_threads)
			{
				const u64 thread_time = thread.handle.GetCPUTime();
				const u64 delta = thread_time - thread.last_cpu_time;
				thread.last_cpu_time = thread_time;
				thread.usage = static_cast<double>(delta) * pct_divider;
				thread.time = static_cast<double>(delta) * time_divider;
			}
			{
				// The IOP lifecycle clears this handle under the same lock before Stop()/join.
				// Hold the lock through GetCPUTime so a concurrent stop cannot close it between
				// the active check and the sample.
				std::lock_guard lock(s_iop_thread_mutex);
				if (s_iop_thread_handle)
				{
					iop_time = s_iop_thread_handle.GetCPUTime();
					if (iop_time == 0 || iop_time < s_last_iop_time)
					{
						// Handle loss/reset must rebase the sample instead of underflowing u64.
						s_iop_thread_usage = 0.0f;
						s_iop_thread_time = 0.0f;
						s_iop_thread_usage_active = false;
					}
					else if (s_iop_thread_usage_active)
					{
						const u64 delta = iop_time - s_last_iop_time;
						s_iop_thread_usage = static_cast<float>(static_cast<double>(delta) * pct_divider);
						s_iop_thread_time = static_cast<float>(static_cast<double>(delta) * time_divider);
					}
					else
					{
						s_iop_thread_usage = 0.0f;
						s_iop_thread_time = 0.0f;
						s_iop_thread_usage_active = true;
					}
					s_last_iop_time = iop_time;
				}
				else
				{
					s_iop_thread_usage = 0.0f;
					s_iop_thread_time = 0.0f;
					s_iop_thread_usage_active = false;
				}
			}
		}
		else
		{
			s_cpu_thread_usage = 0.0;
			s_gs_thread_usage = 0.0f;
			s_vu_thread_usage = 0.0f;
			s_capture_thread_usage = 0.0f;
			s_cpu_thread_time = 0.0;
			s_gs_thread_time = 0.0f;
			s_vu_thread_time = 0.0f;
			{
				std::lock_guard lock(s_iop_thread_mutex);
				s_last_iop_time = s_iop_thread_handle ? s_iop_thread_handle.GetCPUTime() : 0;
				s_iop_thread_usage = 0.0f;
				s_iop_thread_time = 0.0f;
				s_iop_thread_usage_active = false;
			}
			s_capture_thread_time = 0.0f;
			for (GSSWThreadStats& thread : s_gs_sw_threads)
			{
				thread.last_cpu_time = thread.handle.GetCPUTime();
				thread.usage = 0.0;
				thread.time = 0.0;
			}
		}

		s_last_ticks = ticks;
		s_last_cpu_time = cpu_time;
		s_last_gs_time = gs_time;
		s_last_vu_time = vu_time;
		s_last_capture_time = capture_time;
		s_cpu_thread_usage_active = true;
	}
	else
	{
		s_cpu_thread_usage_active = false;
		std::lock_guard lock(s_iop_thread_mutex);
			s_last_iop_time = s_iop_thread_handle ? s_iop_thread_handle.GetCPUTime() : 0;
		s_iop_thread_usage = 0.0f;
		s_iop_thread_time = 0.0f;
		s_iop_thread_usage_active = false;
	}

	s_frames_since_last_update = 0;
	s_unskipped_frames_since_last_update = 0;
	s_presents_since_last_update = 0;

	Host::OnPerformanceMetricsUpdated();
}

void PerformanceMetrics::OnGPUPresent(float gpu_time, u64 vs_invocations, u64 ps_invocations)
{
	s_accumulated_gpu_time += gpu_time;
	s_accumulated_gpu_vs_invocations += vs_invocations;
	s_accumulated_gpu_ps_invocations += ps_invocations;
	s_presents_since_last_update++;
}

void PerformanceMetrics::SetCPUThreadUsageEnabled(bool enabled)
{
	s_cpu_thread_usage_requested.store(enabled, std::memory_order_relaxed);
}

void PerformanceMetrics::SetFrameTimeStatsEnabled(bool enabled)
{
	s_frame_time_stats_requested.store(enabled, std::memory_order_relaxed);
}

void PerformanceMetrics::SetFrameTimeHistoryEnabled(bool enabled)
{
	s_frame_time_history_requested.store(enabled, std::memory_order_relaxed);
}

void PerformanceMetrics::SetCPUThread(Threading::ThreadHandle thread)
{
	s_last_cpu_time = thread ? thread.GetCPUTime() : 0;
	s_cpu_thread_handle = std::move(thread);
}

void PerformanceMetrics::SetIOPThread(Threading::ThreadHandle thread)
{
	std::lock_guard lock(s_iop_thread_mutex);
	s_iop_thread_handle = std::move(thread);
	const bool active = static_cast<bool>(s_iop_thread_handle);
	s_last_iop_time = active ? s_iop_thread_handle.GetCPUTime() : 0;
	s_iop_thread_usage_active = active && s_last_iop_time != 0;
	s_iop_thread_usage = 0.0f;
	s_iop_thread_time = 0.0f;
}

void PerformanceMetrics::SetGSSWThreadCount(u32 count)
{
	s_gs_sw_threads.clear();
	s_gs_sw_threads.resize(count);
}

void PerformanceMetrics::SetGSSWThread(u32 index, Threading::ThreadHandle thread)
{
	s_gs_sw_threads[index].last_cpu_time = thread ? thread.GetCPUTime() : 0;
	s_gs_sw_threads[index].handle = std::move(thread);
}

u64 PerformanceMetrics::GetFrameNumber()
{
	return s_frame_number;
}

PerformanceMetrics::InternalFPSMethod PerformanceMetrics::GetInternalFPSMethod()
{
	return s_internal_fps_method;
}

bool PerformanceMetrics::IsInternalFPSValid()
{
	return s_internal_fps_method != InternalFPSMethod::None;
}

float PerformanceMetrics::GetFPS()
{
	return s_fps;
}

float PerformanceMetrics::GetInternalFPS()
{
	return s_internal_fps;
}

float PerformanceMetrics::GetSpeed()
{
	return (s_fps / VMManager::GetFrameRate()) * 100.0;
}

float PerformanceMetrics::GetAverageFrameTime()
{
	return s_average_frame_time;
}

float PerformanceMetrics::GetMinimumFrameTime()
{
	return s_minimum_frame_time;
}

float PerformanceMetrics::GetMaximumFrameTime()
{
	return s_maximum_frame_time;
}

double PerformanceMetrics::GetCPUThreadUsage()
{
	return s_cpu_thread_usage;
}

double PerformanceMetrics::GetCPUThreadAverageTime()
{
	return s_cpu_thread_time;
}

bool PerformanceMetrics::GetIOPThreadMetrics(float& usage, float& average_time)
{
	std::lock_guard lock(s_iop_thread_mutex);
	if (!s_iop_thread_handle)
	{
		usage = 0.0f;
		average_time = 0.0f;
		return false;
	}
	usage = s_iop_thread_usage;
	average_time = s_iop_thread_time;
	return true;
}

float PerformanceMetrics::GetGSThreadUsage()
{
	return s_gs_thread_usage+s_gs_back_thread_usage;
}

float PerformanceMetrics::GetGSThreadAverageTime()
{
	return s_gs_thread_time+s_gs_back_thread_time;
}

float PerformanceMetrics::GetVUThreadUsage()
{
	return s_vu_thread_usage;
}

float PerformanceMetrics::GetVUThreadAverageTime()
{
	return s_vu_thread_time;
}

float PerformanceMetrics::GetCaptureThreadUsage()
{
	return s_capture_thread_usage;
}

float PerformanceMetrics::GetCaptureThreadAverageTime()
{
	return s_capture_thread_time;
}

u32 PerformanceMetrics::GetGSSWThreadCount()
{
	return static_cast<u32>(s_gs_sw_threads.size());
}

double PerformanceMetrics::GetGSSWThreadUsage(u32 index)
{
	return s_gs_sw_threads[index].usage;
}

double PerformanceMetrics::GetGSSWThreadAverageTime(u32 index)
{
	return s_gs_sw_threads[index].time;
}

float PerformanceMetrics::GetGPUUsage()
{
	return s_gpu_usage;
}

float PerformanceMetrics::GetGPUAverageTime()
{
	return s_average_gpu_time;
}

double PerformanceMetrics::GetGPUAverageVSInvocations()
{
	return s_average_gpu_vs_invocations;
}

double PerformanceMetrics::GetGPUAveragePSInvocations()
{
	return s_average_gpu_ps_invocations;
}

const PerformanceMetrics::FrameTimeHistory& PerformanceMetrics::GetFrameTimeHistory()
{
	return s_frame_time_history;
}

u32 PerformanceMetrics::GetFrameTimeHistoryPos()
{
	return s_frame_time_history_pos;
}

void PerformanceMetrics::SetGSBackThread(Threading::ThreadHandle thread)
{
	std::lock_guard lock(s_gs_back_thread_mutex);
	s_last_gs_back_time=thread?thread.GetCPUTime():0;
	s_gs_back_thread_handle=std::move(thread);
	s_has_gs_back_thread.store(bool(s_gs_back_thread_handle),std::memory_order_relaxed);
	if(!s_gs_back_thread_handle){s_gs_back_thread_usage=0.0f;s_gs_back_thread_time=0.0f;}
}
bool PerformanceMetrics::HasGSBackThread(){return s_has_gs_back_thread.load(std::memory_order_relaxed);}
float PerformanceMetrics::GetGSBackThreadUsage(){return s_gs_back_thread_usage;}
float PerformanceMetrics::GetGSBackThreadAverageTime(){return s_gs_back_thread_time;}
