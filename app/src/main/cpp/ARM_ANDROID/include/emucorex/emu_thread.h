// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <pthread.h>

#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <utility>

namespace emucorex::android
{
// A joinable thread with a chosen stack size, with the same ownership rules as std::thread.
// std::thread always takes bionic's default stack (1 MiB), which is too small for a thread that
// recompiles VU code: microVU compiles branch targets recursively.
class EmuThread
{
public:
	EmuThread() = default;
	EmuThread(const EmuThread&) = delete;
	EmuThread& operator=(const EmuThread&) = delete;
	EmuThread(EmuThread&& other) noexcept
		: m_handle(other.m_handle)
		, m_joinable(std::exchange(other.m_joinable, false))
	{
	}
	EmuThread& operator=(EmuThread&& other) noexcept
	{
		if (m_joinable)
			std::terminate();
		m_handle = other.m_handle;
		m_joinable = std::exchange(other.m_joinable, false);
		return *this;
	}
	~EmuThread()
	{
		if (m_joinable)
			std::terminate();
	}

	/// Returns false when the system cannot create the thread. The stack is committed lazily, so
	/// a large size costs address space only until it is used.
	[[nodiscard]] bool Start(size_t stack_size, std::function<void()> entry)
	{
		if (m_joinable)
			std::terminate();
		auto param = std::make_unique<std::function<void()>>(std::move(entry));
		pthread_attr_t attributes;
		if (pthread_attr_init(&attributes) != 0)
			return false;
		const bool started = pthread_attr_setstacksize(&attributes, stack_size) == 0 &&
			pthread_create(&m_handle, &attributes, &EmuThread::Main, param.get()) == 0;
		pthread_attr_destroy(&attributes);
		if (!started)
			return false;
		param.release(); // owned by Main now
		m_joinable = true;
		return true;
	}

	bool joinable() const { return m_joinable; }
	bool IsCurrent() const { return m_joinable && pthread_equal(m_handle, pthread_self()) != 0; }
	void join()
	{
		if (!m_joinable)
			std::terminate();
		pthread_join(m_handle, nullptr);
		m_joinable = false;
	}

private:
	static void* Main(void* param)
	{
		const std::unique_ptr<std::function<void()>> entry(static_cast<std::function<void()>*>(param));
		(*entry)();
		return nullptr;
	}

	pthread_t m_handle{};
	bool m_joinable = false;
};
} // namespace emucorex::android
