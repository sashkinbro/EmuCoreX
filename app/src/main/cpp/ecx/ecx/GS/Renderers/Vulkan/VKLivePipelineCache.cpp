// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/Vulkan/VKLivePipelineCache.h"

#include <algorithm>
#include <utility>

VKLivePipelineCache::~VKLivePipelineCache()
{
	Close();
}

VkPipelineCache VKLivePipelineCache::CreateEmpty()
{
	const VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, nullptr, 0, 0, nullptr};
	VkPipelineCache cache = VK_NULL_HANDLE;
	const VkResult res = m_driver.create(m_device, &ci, nullptr, &cache);
	if (res != VK_SUCCESS)
	{
		m_last_error = res;
		return VK_NULL_HANDLE;
	}
	return cache;
}

bool VKLivePipelineCache::Open(VkDevice device, const Driver& driver, const void* data, size_t size)
{
	Close();
	std::unique_lock background(m_background_mutex);
	m_device = device;
	m_driver = driver;
	const VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, nullptr, 0, size,
		(size > 0) ? data : nullptr};
	VkPipelineCache cache = VK_NULL_HANDLE;
	const VkResult res = m_driver.create(m_device, &ci, nullptr, &cache);
	if (res != VK_SUCCESS)
	{
		m_last_error = res;
		return false;
	}
	DropContents(cache);
	return true;
}

void VKLivePipelineCache::Close()
{
	std::unique_lock background(m_background_mutex);
	DropContents(VK_NULL_HANDLE);
}

VkPipelineCache VKLivePipelineCache::Exchange(VkPipelineCache cache)
{
	std::unique_lock use(m_use_mutex);
	return std::exchange(m_cache, cache);
}

void VKLivePipelineCache::DropContents(VkPipelineCache replacement)
{
	if (const VkPipelineCache old = Exchange(replacement); old != VK_NULL_HANDLE)
		m_driver.destroy(m_device, old, nullptr);
	if (m_leftover != VK_NULL_HANDLE)
		m_driver.destroy(m_device, std::exchange(m_leftover, VkPipelineCache(VK_NULL_HANDLE)), nullptr);
	// The caches the workers hold were seeded from the old contents.
	m_worker_caches.clear();
}

bool VKLivePipelineCache::Reset()
{
	std::unique_lock background(m_background_mutex);
	m_generation.fetch_add(1, std::memory_order_acq_rel);
	// Should the driver refuse, go on without a cache: what was cleared must not be written back.
	const VkPipelineCache fresh = CreateEmpty();
	DropContents(fresh);
	return (fresh != VK_NULL_HANDLE);
}

VkPipelineCache VKLivePipelineCache::CreateWorkerCache()
{
	std::unique_lock background(m_background_mutex);
	if (m_cache == VK_NULL_HANDLE)
		return VK_NULL_HANDLE;
	const VkPipelineCache cache = CreateEmpty();
	if (cache == VK_NULL_HANDLE)
		return VK_NULL_HANDLE;
	// Without the seed the worker only compiles more, so a failure here is not one of the call.
	if (const VkResult res = m_driver.merge(m_device, cache, 1, &m_cache); res != VK_SUCCESS)
		m_last_error = res;
	m_worker_caches.push_back(cache);
	return cache;
}

bool VKLivePipelineCache::AbsorbWorkerCache(VkPipelineCache cache)
{
	if (cache == VK_NULL_HANDLE)
		return false;

	std::unique_lock background(m_background_mutex);
	const auto it = std::find(m_worker_caches.begin(), m_worker_caches.end(), cache);
	if (m_cache == VK_NULL_HANDLE || it == m_worker_caches.end())
	{
		m_driver.destroy(m_device, cache, nullptr);
		return false;
	}
	m_worker_caches.erase(it);
	if (!Fold(cache))
		return false;
	m_changes.fetch_add(1, std::memory_order_release);
	return true;
}

bool VKLivePipelineCache::Fold(VkPipelineCache extra)
{
	if (m_leftover != VK_NULL_HANDLE)
	{
		if (const VkResult res = m_driver.merge(m_device, extra, 1, &m_leftover); res != VK_SUCCESS)
		{
			// Keep the leftover for the next time; `extra` is still good on its own.
			m_last_error = res;
		}
		else
		{
			m_driver.destroy(m_device, std::exchange(m_leftover, VkPipelineCache(VK_NULL_HANDLE)), nullptr);
		}
	}

	// A pipeline created while the merge runs may be missed by it. The count says so, and then the cache that
	// was live has it: go round again with the two changed over, for only as long as it is likely to help.
	static constexpr u32 MAX_ROUNDS = 3;
	for (u32 round = 0; round < MAX_ROUNDS; round++)
	{
		const u64 changes = m_changes.load(std::memory_order_acquire);
		if (const VkResult res = m_driver.merge(m_device, extra, 1, &m_cache); res != VK_SUCCESS)
		{
			// The live cache is untouched. In the first round only the worker's own pipelines are lost; later,
			// `extra` is what was live a moment ago and has pipelines the live one does not, so it is kept.
			m_last_error = res;
			if (round > 0 && m_leftover == VK_NULL_HANDLE)
				m_leftover = extra;
			else
				m_driver.destroy(m_device, extra, nullptr);
			return round > 0;
		}

		bool complete;
		{
			std::unique_lock use(m_use_mutex);
			extra = std::exchange(m_cache, extra);
			complete = (m_changes.load(std::memory_order_acquire) == changes);
		}
		if (complete)
		{
			m_driver.destroy(m_device, extra, nullptr);
			return true;
		}
	}

	if (m_leftover == VK_NULL_HANDLE)
	{
		m_leftover = extra;
	}
	else
	{
		if (const VkResult res = m_driver.merge(m_device, m_leftover, 1, &extra); res != VK_SUCCESS)
			m_last_error = res;
		m_driver.destroy(m_device, extra, nullptr);
	}
	return true;
}

VKLivePipelineCache::SerializeResult VKLivePipelineCache::Serialize(size_t max_size, std::vector<u8>* data)
{
	data->clear();
	std::unique_lock background(m_background_mutex);
	if (m_cache == VK_NULL_HANDLE)
	{
		m_last_error = VK_ERROR_INITIALIZATION_FAILED;
		return SerializeResult::Failed;
	}
	if (m_leftover != VK_NULL_HANDLE)
		Fold(std::exchange(m_leftover, VkPipelineCache(VK_NULL_HANDLE)));

	// Pipelines are created meanwhile, so the blob can outgrow the size just asked for (VK_INCOMPLETE).
	static constexpr u32 MAX_ATTEMPTS = 3;
	for (u32 attempt = 0; attempt < MAX_ATTEMPTS; attempt++)
	{
		size_t size = 0;
		VkResult res = m_driver.get_data(m_device, m_cache, &size, nullptr);
		if (res == VK_SUCCESS && size <= max_size)
		{
			// Room to grow, or a driver that measures the blob by building it could chase its own tail.
			data->resize(size + size / 16 + 4096);
			size = data->size();
			res = m_driver.get_data(m_device, m_cache, &size, data->data());
		}
		if (res == VK_SUCCESS && size > max_size)
		{
			data->clear();
			const VkPipelineCache fresh = CreateEmpty();
			if (fresh == VK_NULL_HANDLE)
				return SerializeResult::Failed;
			m_outgrown_size = size;
			DropContents(fresh);
			return SerializeResult::Restarted;
		}
		if (res == VK_SUCCESS)
		{
			data->resize(size);
			return SerializeResult::Ok;
		}
		m_last_error = res;
		if (res != VK_INCOMPLETE)
			break;
	}
	data->clear();
	return SerializeResult::Failed;
}
