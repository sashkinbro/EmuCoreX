// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once
#include "GS/GSCacheFile.h"
#include "GS/GSCompileQueue.h"
#include "GS/Renderers/Common/GSVulkanDevicePolicy.h"

#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSVulkanRoadDevicePolicy.h"
#include "GS/Renderers/Common/GSStreamRingMemoryPolicy.h"
#include "GS/GSVector.h"
#include "GS/Renderers/Vulkan/GSCommandPoolRecycler.h"
#include "GS/Renderers/Vulkan/GSFrameDescriptorSets.h"
#include "GS/Renderers/Vulkan/GSFrameHashCache.h"
#include "GS/Renderers/Vulkan/GSRecentConstants.h"
#include "GS/Renderers/Vulkan/GSTextureVK.h"
#include "GS/Renderers/Vulkan/VKLoader.h"
#include "GS/Renderers/Vulkan/VKStreamBuffer.h"
#include "GS/Renderers/Vulkan/VulkanFeedbackPolicy.h"
#include "GS/Renderers/Vulkan/GSVKReadbackKickPolicy.h"

#include "common/HashCombine.h"
#include "common/ReadbackSpinManager.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class VKSwapChain;

namespace Vulkan { class GraphicsPipelineBuilder; }

class GSDeviceVK final : public GSDevice
{
public:
	enum : u32
	{
		NUM_COMMAND_BUFFERS = 3,
	};

	struct OptionalExtensions
	{
		bool vk_ext_provoking_vertex : 1;
		bool vk_ext_memory_budget : 1;
		bool vk_ext_calibrated_timestamps : 1;
		bool vk_ext_rasterization_order_attachment_access : 1;
		bool vk_ext_full_screen_exclusive : 1;
		bool vk_ext_line_rasterization : 1;
		bool vk_khr_push_descriptor : 1;
		bool vk_swapchain_maintenance1 : 1;
		bool vk_swapchain_maintenance1_is_khr : 1;
		bool vk_khr_driver_properties : 1;
		bool vk_khr_shader_non_semantic_info : 1;
		bool vk_ext_attachment_feedback_loop_layout : 1;
		bool vk_ext_attachment_feedback_loop_dynamic_state : 1;
		bool vk_ext_fragment_shader_interlock : 1;
		bool vk_khr_vulkan_memory_model : 1;
		bool vk_ext_robustness2_null_descriptor : 1;
		bool vk_khr_shader_float16_int8 : 1;
	};

    void SetGameIdentity(const std::string& serial,u32 crc) override;
    void PrepareShaderCacheClear() override;
    void RequestShaderCacheFlush() override;
	bool PreferCoherentReadbackMemory() const { return m_platform_rules.prefer_coherent_readback; }

	struct TFXShaderSourceCapabilities
	{
		bool rov = false;
		bool texture_barrier = false;
		bool feedback_loop_layout = false;
		bool scalarize_vector_bitwise_and = false;
		bool provoking_vertex_last = false;
		bool mali_depth_nudge = false;
	};

	enum class TFXPreparationResult : u8
	{
		Published,
		AlreadyAvailable,
		Failed,
	};

	struct TFXPreparationProgressSnapshot
	{
		u32 total = 0;
		u32 completed = 0;
		u32 already_available = 0;
		u32 failed = 0;
		u32 cancelled = 0;
		u32 in_flight = 0;
		bool cancel_requested = false;
		bool finished = false;
		bool checkpoint_saved = false;
	};

	TFXPreparationProgressSnapshot GetTFXPreparationProgress() const;
	void RequestTFXPreparationCancel();

	// Deterministic progress transitions. GSDeviceVK protects its live instance with
	// m_tfx_progress_mutex; this state object itself does not synchronize callers.
	class TFXPreparationProgress
	{
	public:
		void Reset(u32 total);
		std::optional<u32> TryClaimNext();
		bool FinishClaim(u32 index, TFXPreparationResult result);
		void RequestCancel();
		void FinishAfterJoin(bool checkpoint_saved);
		TFXPreparationProgressSnapshot Snapshot() const;

	private:
		TFXPreparationProgressSnapshot m_snapshot;
		u32 m_next_index = 0;
		std::vector<u8> m_job_states;
	};

	class TFXPreparationMergeCoordinator
	{
	public:
		void Reset(u32 expected_workers);
		bool ReportMerged(bool succeeded);
		bool AllMerged() const { return (m_expected_workers > 0 && m_merged_workers == m_expected_workers); }
		bool AllMergesSucceeded() const { return (AllMerged() && m_all_succeeded); }

	private:
		u32 m_expected_workers = 0;
		u32 m_merged_workers = 0;
		bool m_all_succeeded = true;
	};

	// Global state accessors
	__fi VkInstance GetVulkanInstance() const { return m_instance; }
	__fi VkPhysicalDevice GetPhysicalDevice() const { return m_physical_device; }
	__fi VkDevice GetDevice() const { return m_device; }
	__fi VkQueue GetGraphicsQueue() const { return m_graphics_queue; }
	__fi VmaAllocator GetAllocator() const { return m_allocator; }
	__fi bool UsesPushDescriptors() const { return m_use_push_descriptors; }
	__fi VkPipeline GetImGuiPipeline() const { return m_imgui_pipeline; }
	__fi VkPipelineLayout GetUtilityPipelineLayout() const { return m_utility_pipeline_layout; }
	__fi VkDescriptorSetLayout GetUtilityDescriptorSetLayout() const { return m_utility_ds_layout; }
	__fi u32 GetGraphicsQueueFamilyIndex() const { return m_graphics_queue_family_index; }
	__fi u32 GetPresentQueueFamilyIndex() const { return m_present_queue_family_index; }
	__fi const VkPhysicalDeviceProperties& GetDeviceProperties() const { return m_device_properties; }
	__fi const VkPhysicalDeviceDriverPropertiesKHR& GetDeviceDriverProperties() const { return m_device_driver_properties; }
	__fi const OptionalExtensions& GetOptionalExtensions() const { return m_optional_extensions; }

	__fi bool UsesRasterizationOrderAttachmentAccessForFeedback() const
	{
		return (m_features.framebuffer_fetch &&
				m_optional_extensions.vk_ext_rasterization_order_attachment_access);
	}

	__fi VulkanFeedbackPath GetFeedbackPath() const
	{
		if (!m_features.texture_barrier)
			return VulkanFeedbackPath::SampledImage;
		return UseFeedbackLoopLayout() ? VulkanFeedbackPath::AttachmentFeedbackLoopLayout : VulkanFeedbackPath::InputAttachment;
	}

	__fi bool UseFeedbackLoopLayout() const
	{
		return m_features.texture_barrier && m_optional_extensions.vk_ext_attachment_feedback_loop_layout &&
			(m_force_feedback_loop_layout || !m_optional_extensions.vk_ext_rasterization_order_attachment_access);
	}

	/// True when attachments may be read back inside the pass (an in-tile read, a texture barrier or the
	/// feedback-loop layout). Those attachments stay in GENERAL for the whole frame, so alternating
	/// feedback and non-feedback passes needs no layout transition (and, on a tiler, no tile flush).
	/// A device on the copy road never reads an attachment in the pass and keeps the optimal layouts.
	__fi bool UseGeneralAttachmentLayout() const
	{
		return m_features.framebuffer_fetch || m_features.texture_barrier || UseFeedbackLoopLayout();
	}

	/// The shader-source workarounds for the ARM and Imagination proprietary compilers
	/// (GSVulkanDevicePolicy::Rules::scalarize_vector_bitwise_and).
	__fi bool ScalarizeVectorBitwiseAnd() const { return m_platform_rules.scalarize_vector_bitwise_and; }
	/// Depth nudge in the TFX shaders, taken on the Arm proprietary driver and PanVK (driver facts).
	__fi bool MaliDepthNudge() const { return m_road_facts.arm_driver; }

	__fi bool UsesInputAttachmentFeedbackPath() const
	{
		return (GetFeedbackPath() == VulkanFeedbackPath::InputAttachment);
	}

	// Helpers for getting constants
	__fi u32 GetBufferCopyOffsetAlignment() const
	{
		return static_cast<u32>(m_device_properties.limits.optimalBufferCopyOffsetAlignment);
	}
	__fi u32 GetBufferCopyRowPitchAlignment() const
	{
		return static_cast<u32>(m_device_properties.limits.optimalBufferCopyRowPitchAlignment);
	}

	/// Returns true if running on an NVIDIA GPU.
	__fi bool IsDeviceNVIDIA() const { return (m_device_properties.vendorID == 0x10DE); }

	/// Returns true if running on an AMD GPU.
	__fi bool IsDeviceAMD() const { return (m_device_properties.vendorID == 0x1002); }

	/// Returns true if running on an Imagination PowerVR GPU.
	__fi bool IsDevicePowerVR() const { return (m_device_properties.vendorID == 0x1010); }

	bool IsMaliSX2() const;

	// Creates a simple render pass.
	VkRenderPass GetRenderPass(VkFormat color_format, VkFormat depth_format,
		VkAttachmentLoadOp color_load_op = VK_ATTACHMENT_LOAD_OP_LOAD,
		VkAttachmentStoreOp color_store_op = VK_ATTACHMENT_STORE_OP_STORE,
		VkAttachmentLoadOp depth_load_op = VK_ATTACHMENT_LOAD_OP_LOAD,
		VkAttachmentStoreOp depth_store_op = VK_ATTACHMENT_STORE_OP_STORE,
		VkAttachmentLoadOp stencil_load_op = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
		VkAttachmentStoreOp stencil_store_op = VK_ATTACHMENT_STORE_OP_DONT_CARE, bool color_feedback_loop = false,
		bool depth_sampling = false);

	// Gets a non-clearing version of the specified render pass. Slow, don't call in hot path.
	VkRenderPass GetRenderPassForRestarting(VkRenderPass pass);

	// These command buffers are allocated per-frame. They are valid until the command buffer
	// is submitted, after that you should call these functions again.
	__fi VkCommandBuffer GetCurrentCommandBuffer() const { return m_current_command_buffer; }
	__fi VKStreamBuffer& GetTextureUploadBuffer() { return m_texture_stream_buffer; }
	VkCommandBuffer GetCurrentInitCommandBuffer();

	/// Allocates a descriptor set from the pool reserved for the current frame.
	VkDescriptorSet AllocatePersistentDescriptorSet(VkDescriptorSetLayout set_layout);

	/// Frees a descriptor set allocated from the global pool.
	void FreePersistentDescriptorSet(VkDescriptorSet set);

	/// Allocates from the per-frame descriptor pool (non-push-descriptor path only).
	VkDescriptorSet AllocateFrameDescriptorSet(VkDescriptorSetLayout set_layout);

	// Gets the fence that will be signaled when the currently executing command buffer is
	// queued and executed. Do not wait for this fence before the buffer is executed.
	__fi VkFence GetCurrentCommandBufferFence() const { return m_frame_resources[m_current_frame].fence; }

	// Fence "counters" are used to track which commands have been completed by the GPU.
	// If the last completed fence counter is greater or equal to N, it means that the work
	// associated counter N has been completed by the GPU. The value of N to associate with
	// commands can be retreived by calling GetCurrentFenceCounter().
	u64 GetCompletedFenceCounter() const { return m_completed_fence_counter; }

	// Polls the submitted command buffers' fences without blocking and retires every one that has
	// signalled, advancing GetCompletedFenceCounter().
	void ScanForCommandBufferCompletion();

	// Which memory the six stream rings are allocated from (GSStreamRingMemoryPolicy.h).
	__fi const GSStreamRingMemoryDecision& GetStreamRingMemory() const { return m_stream_ring_memory; }

	// Gets the fence that will be signaled when the currently executing command buffer is
	// queued and executed. Do not wait for this fence before the buffer is executed.
	u64 GetCurrentFenceCounter() const { return m_frame_resources[m_current_frame].fence_counter; }

	// Schedule a vulkan resource for destruction later on. This will occur when the command buffer
	// is next re-used, and the GPU has finished working with the specified resource.
	void DeferBufferDestruction(VkBuffer object, VmaAllocation allocation);
	void DeferFramebufferDestruction(VkFramebuffer object);
	void DeferImageDestruction(VkImage object, VmaAllocation allocation);
	void DeferImageViewDestruction(VkImageView object);

	// Wait for a fence to be completed.
	// Also invokes callbacks for completion.
	void WaitForFenceCounter(u64 fence_counter);

	void WaitForGPUIdle();

	// Async present (VKSwapChain::AsyncPresentEnabled): block until the present thread has finished
	// the queued present and the following image acquire. Every GS-thread access to the swap chain
	// and every vkDeviceWaitIdle must come after this. No-op when nothing is queued.
	void DrainPresent();
	/// "off", "sep_queue" (dedicated VkQueue) or "shared_mutex" (graphics queue, mutex-guarded).
	const char* GetAsyncPresentModeString() const;

	// A stream ring replaced its buffer (VKStreamBuffer::Grow). Rebinds whatever refers to it by
	// handle, from the command buffer being recorded on.
	void OnStreamRingReplaced(const VKStreamBuffer& ring);

private:
	// Helper method to create a Vulkan instance.
	static VkInstance CreateVulkanInstance(const WindowInfo& wi, OptionalExtensions* oe, bool enable_debug_utils,
		bool enable_validation_layer);

	// Enable/disable debug message runtime.
#ifdef EMUCOREX_DISABLE_GS_DIAGNOSTICS
	bool EnableDebugUtils() { return false; }
	void DisableDebugUtils() {}
#else
	bool EnableDebugUtils();
	void DisableDebugUtils();
#endif

	void SubmitCommandBuffer(VKSwapChain* present_swap_chain);
	// vkQueuePresentKHR + the follow-up acquire. Runs on the GS thread (sync) or the present thread.
	void PresentSwapChain(VKSwapChain* swap_chain, VkQueue queue);
	// What the present thread does for one frame: ends the frame's buffers and submits them, then presents. Ending
	// is where Adreno walks everything the frame recorded (6 % of the GS thread in Shadow of the Colossus).
	struct PresentJob
	{
		VKSwapChain* swap_chain = nullptr; // null: only submit
		std::array<VkCommandBuffer, 2> buffers{VK_NULL_HANDLE, VK_NULL_HANDLE};
		u32 first_buffer = 0; // 1 when the init buffer is empty
		VkFence fence = VK_NULL_HANDLE;
		u64 fence_counter = 0; // 0: already submitted by the GS thread
		u64 commands_end = 0; // where the frame ends in Vulkan::CommandThread
	};
	void EnqueueAsyncPresent(const PresentJob& job);
	bool SubmitPresentJob(const PresentJob& job);
	// Blocks until the present thread has handed the queued frame to the GPU. The frame's fence, its pool and the
	// graphics queue belong to that thread until then, so every submit and fence wait here comes after this.
	void DrainSubmit();
	void PresentThreadMain();
	VkQueue GetPresentThreadQueue() const { return m_async_present_queue != VK_NULL_HANDLE ? m_async_present_queue : m_present_queue; }
	void StopPresentThread();
	void MoveToNextCommandBuffer();

	enum class WaitType
	{
		None,
		Sleep,
		Spin,
	};

	static WaitType GetWaitType(bool wait, bool spin);
	void ExecuteCommandBuffer(WaitType wait_for_completion);

	// Allocates a temporary CPU staging buffer, fires the callback with it to populate, then copies to a GPU buffer.
	bool AllocatePreinitializedGPUBuffer(u32 size, VkBuffer* gpu_buffer, VmaAllocation* gpu_allocation,
		VkBufferUsageFlags gpu_usage, const std::function<void(void*)>& fill_callback);

	union RenderPassCacheKey
	{
		struct
		{
			u32 color_format : 8;
			u32 depth_format : 8;
			u32 color_load_op : 2;
			u32 color_store_op : 1;
			u32 depth_load_op : 2;
			u32 depth_store_op : 1;
			u32 stencil_load_op : 2;
			u32 stencil_store_op : 1;
			u32 color_feedback_loop : 1;
			u32 depth_sampling : 1;
		};

		u32 key;
	};

	using ExtensionList = std::vector<const char*>;
	static bool SelectInstanceExtensions(ExtensionList* extension_list, const WindowInfo& wi, OptionalExtensions* oe,
		bool enable_debug_utils);
	bool SelectDeviceExtensions(ExtensionList* extension_list, bool enable_surface);
	bool SelectDeviceFeatures();
	bool CreateDevice(VkSurfaceKHR surface, bool enable_validation_layer);
	bool ProcessDeviceExtensions();
	void FinalizeDriverCapabilities(bool depth_ready);

	bool CreateAllocator();
	bool CreateCommandBuffers();
	bool CreateCommandPoolSet(VkCommandPool* pool, std::array<VkCommandBuffer, 2>* buffers, const char* name);
	bool StartPoolRecycler();
	void StopPoolRecycler();
	bool CreateGlobalDescriptorPool();

	VkRenderPass CreateCachedRenderPass(RenderPassCacheKey key);

	void CommandBufferCompleted(u32 index);
	void ActivateCommandBuffer(u32 index);
	void WaitForCommandBufferCompletion(u32 index);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
	// Debug-only per-render-pass GPU timing, enabled with EMUCOREX_GS_PASS_TIMING=1.
	void PassTimingActivate(u32 index);
	void PassTimingBegin(VkCommandBuffer cmdbuf, VkRenderPass rp, const GSVector4i& rect, u32 present_w = 0, u32 present_h = 0);
	void PassTimingEnd(VkCommandBuffer cmdbuf, uintptr_t caller, bool present = false);
	void PassTimingCollect(u32 index);
	void PassTimingDump();
#endif

	bool InitSpinResources();
	void DestroySpinResources();
	void WaitForSpinCompletion(u32 index);
	void SpinCommandCompleted(u32 index);
	void SubmitSpinCommand(u32 index, u32 cycles);
	void CalibrateSpinTimestamp();
	u64 GetCPUTimestamp();

	// For pipeline statistics
	enum class QueryState
	{
		None,
		Querying,
		Ready,
	};

	enum TFX_TEXTURES : u32
	{
		TFX_TEXTURE_TEXTURE = 0,
		TFX_TEXTURE_PALETTE,
		TFX_TEXTURE_RT,
		TFX_TEXTURE_PRIMID,
		TFX_TEXTURE_DEPTH,
		TFX_TEXTURE_RT_ROV,
		TFX_TEXTURE_DEPTH_ROV,

		NUM_TFX_TEXTURES
	};

	struct TextureDescriptorKey
	{
		VkDescriptorSetLayout layout = VK_NULL_HANDLE;
		VkSampler sampler = VK_NULL_HANDLE;
		std::array<VkImageView, NUM_TFX_TEXTURES> views{};
		std::array<VkImageLayout, NUM_TFX_TEXTURES> layouts{};

		bool operator==(const TextureDescriptorKey& other) const
		{
			return layout == other.layout && sampler == other.sampler &&
				views == other.views && layouts == other.layouts;
		}
	};
	struct TextureDescriptorKeyHash
	{
		std::size_t operator()(const TextureDescriptorKey& key) const noexcept
		{
			// Looked up for almost every draw: one multiplication per word, and the high bits folded in at the end.
			constexpr u64 MUL = 0x9E3779B97F4A7C15ull;
			u64 hash = ((u64)key.layout * MUL) ^ (u64)key.sampler;
			for (u32 i = 0; i < NUM_TFX_TEXTURES; i++)
				hash = ((hash ^ (hash >> 29)) * MUL) ^ (u64)key.views[i] ^ (static_cast<u64>(static_cast<u32>(key.layouts[i])) << 48);
			hash = (hash ^ (hash >> 32)) * MUL;
			return static_cast<std::size_t>(hash ^ (hash >> 32));
		}
	};

	VkDescriptorPool CreateFrameDescriptorPool();

	struct FrameResources
	{
		// [0] - Init (upload) command buffer, [1] - draw command buffer
		VkCommandPool command_pool = VK_NULL_HANDLE;
		std::array<VkCommandBuffer, 2> command_buffers{VK_NULL_HANDLE, VK_NULL_HANDLE};
		u32 recorded_draws = 0; // by the submission that is in the pool
		VkFence fence = VK_NULL_HANDLE;
		u64 fence_counter = 0;
		s32 spin_id = -1;
		u32 submit_timestamp = 0;
		bool init_buffer_used = false;
		bool needs_fence_wait = false;
		bool timestamp_written = false;
		QueryState pipeline_statistics_query = QueryState::None;
		VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
		std::vector<VkDescriptorPool> extra_descriptor_pools;
		u32 active_descriptor_pool = 0; // the one that still has room
		GSFrameDescriptorSets<VkDescriptorSetLayout, VkDescriptorSet> descriptor_sets;
		GSFrameHashCache<TextureDescriptorKey, VkDescriptorSet, TextureDescriptorKeyHash> texture_descriptor_cache;

		void RestartDescriptors()
		{
			texture_descriptor_cache.Clear();
			descriptor_sets.Restart();
		}

		std::vector<std::function<void()>> cleanup_resources;
	};

	struct CommandPoolSet
	{
		VkCommandPool pool = VK_NULL_HANDLE;
		std::array<VkCommandBuffer, 2> buffers{VK_NULL_HANDLE, VK_NULL_HANDLE};
	};
	// Below this a reset is cheaper than waking a thread for it.
	static constexpr u32 MIN_DRAWS_TO_RECYCLE = 32;
	GSCommandPoolRecycler<CommandPoolSet> m_pool_recycler;

	struct SpinResources
	{
		VkCommandPool command_pool = VK_NULL_HANDLE;
		VkCommandBuffer command_buffer = VK_NULL_HANDLE;
		VkSemaphore semaphore = VK_NULL_HANDLE;
		VkFence fence = VK_NULL_HANDLE;
		u32 cycles = 0;
		bool in_progress = false;
	};

	VkInstance m_instance = VK_NULL_HANDLE;
	VkPhysicalDevice m_physical_device = VK_NULL_HANDLE;
	VkDevice m_device = VK_NULL_HANDLE;
	VmaAllocator m_allocator = VK_NULL_HANDLE;

	VkCommandBuffer m_current_command_buffer = VK_NULL_HANDLE;

	VkDescriptorPool m_global_descriptor_pool = VK_NULL_HANDLE;
	bool m_use_push_descriptors = true;

	VkQueue m_graphics_queue = VK_NULL_HANDLE;
	VkQueue m_present_queue = VK_NULL_HANDLE;
	// Dedicated queue for the present thread (same family as graphics); null = share m_graphics_queue.
	VkQueue m_async_present_queue = VK_NULL_HANDLE;
	bool m_async_present_enabled = false;
	// Serialises vkQueueSubmit/vkQueuePresentKHR on queues that more than one thread may touch.
	std::mutex m_queue_mutex;
	std::thread m_present_thread;
	std::mutex m_present_mutex;
	std::condition_variable m_present_cv;
	std::condition_variable m_present_done_cv;
	PresentJob m_present_job;
	bool m_present_queued = false;
	// Fence counter of the frame the present thread has yet to submit, 0 when there is none.
	std::atomic<u64> m_unsubmitted_counter{0};
	bool m_test_async_submit = false; // submissions without a present take the present thread's road too
	u64 m_rejected_counter = 0; // never submitted, so its fence would never signal
	std::atomic<bool> m_present_submit_failed{false};
	bool m_present_pending = false;
	bool m_present_thread_exit = false;
	u32 m_graphics_queue_family_index = 0;
	u32 m_present_queue_family_index = 0;

	ReadbackSpinManager m_spin_manager;
	VkQueue m_spin_queue = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_spin_descriptor_set_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_spin_pipeline_layout = VK_NULL_HANDLE;
	VkPipeline m_spin_pipeline = VK_NULL_HANDLE;
	VkBuffer m_spin_buffer = VK_NULL_HANDLE;
	VmaAllocation m_spin_buffer_allocation = VK_NULL_HANDLE;
	VkDescriptorSet m_spin_descriptor_set = VK_NULL_HANDLE;
	std::array<SpinResources, NUM_COMMAND_BUFFERS> m_spin_resources;
	double m_spin_timestamp_scale = 0;
	double m_spin_timestamp_offset = 0;
	u32 m_spin_queue_family_index = 0;
	u32 m_command_buffer_render_passes = 0;
	u32 m_draws_in_command_buffer = 0;
	GSVKReadbackKickPolicy m_readback_kick;
#if !defined(NDEBUG)
	GSVKReadbackKickPolicy::Mode m_readback_kick_mode = GSVKReadbackKickPolicy::Mode::Readback;
	u32 m_readback_kick_passes = GSVKReadbackKickPolicy::DEFAULT_PASS_INTERVAL;
	struct SubmissionOverlapTrace
	{
		u32 draws = 0, boundaries = 0, eligible = 0, offers = 0, kicks = 0, busy = 0;
		u32 readbacks = 0, submits = 0, safety = 0, max_draws = 0, max_passes = 0;
	} m_submission_overlap_trace;
	bool m_trace_submission_overlap = false;
	void TraceSubmissionOverlap();
#else
	static constexpr GSVKReadbackKickPolicy::Mode m_readback_kick_mode = GSVKReadbackKickPolicy::Mode::Readback;
	static constexpr u32 m_readback_kick_passes = GSVKReadbackKickPolicy::DEFAULT_PASS_INTERVAL;
#endif
	u32 m_spin_timer = 0;
	bool m_spinning_supported = false;
	bool m_spin_queue_is_graphics_queue = false;
	bool m_spin_buffer_initialized = false;

	VkQueryPool m_timestamp_query_pool = VK_NULL_HANDLE;
	float m_accumulated_gpu_time = 0.0f;
	bool m_gpu_timing_enabled = false;
	bool m_gpu_timing_supported = false;
	bool m_wants_new_timestamp_calibration = false;
	VkTimeDomainEXT m_calibrated_timestamp_type = VK_TIME_DOMAIN_DEVICE_EXT;

	VkQueryPool m_pipeline_statistics_query_pool = VK_NULL_HANDLE;
	GPUPipelineStatistics m_accumulated_gpu_pipeline_statistics{};
	bool m_gpu_pipeline_statistics_enabled = false;
	bool m_gpu_pipeline_statistics_supported = false;

	std::array<FrameResources, NUM_COMMAND_BUFFERS> m_frame_resources;
	u64 m_next_fence_counter = 1;
	u64 m_completed_fence_counter = 0;
	u32 m_current_frame = 0;

	bool m_last_submit_failed = false;

#if defined(__ANDROID__) && !defined(EMUCOREX_DISABLE_GS_DIAGNOSTICS) && !defined(NDEBUG)
	// Rate limit for the "skipping present, no swap chain" diagnostic on Android.
	u64 m_last_no_swapchain_log_time = 0;

	// Rate limit for the "swap chain image acquire timed out" diagnostic on Android.
	u64 m_last_acquire_timeout_log_time = 0;
#endif

	std::map<u32, VkRenderPass> m_render_pass_cache;

	VkDebugUtilsMessengerEXT m_debug_messenger_callback = VK_NULL_HANDLE;

	VkPhysicalDeviceFeatures m_device_features = {};
	VkPhysicalDeviceProperties m_device_properties = {};
	VkPhysicalDeviceDriverPropertiesKHR m_device_driver_properties = {};
	OptionalExtensions m_optional_extensions = {};

	GSStreamRingMemoryDecision m_stream_ring_memory;

	u32 m_max_framebuffer_width = 0;
	u32 m_max_framebuffer_height = 0;
public:
	enum FeedbackLoopFlag : u8
	{
		FeedbackLoopFlag_None = 0,
		FeedbackLoopFlag_ReadAndWriteRT = 1,
		FeedbackLoopFlag_ReadDepth = 2,
		FeedbackLoopFlag_ReadAndWriteDepth = 4,
	};

	enum class ResourceType
	{
		SRV, // Shader resource view (read only)
		UAV, // Unordered access (read/write)
	};

	static constexpr GSTextureVK::Layout GetResourceLayout(ResourceType type)
	{
		switch (type)
		{
			default:
				pxFailRel("Impossible.");
			case ResourceType::SRV:
				return GSTextureVK::Layout::ShaderReadOnly;
			case ResourceType::UAV:
				return GSTextureVK::Layout::ReadWriteImage;
		}
	}

	struct alignas(8) PipelineSelector
	{
		GSHWDrawConfig::PSSelector ps;

		union
		{
			struct
			{
				u32 topology : 2;
				u32 rt : 1;
				u32 ds : 1;
				u32 line_width : 1;
				u32 feedback_loop_flags : 3;
				u32 raster_order : 1;
				u32 stencil_counter : 2;
			};

			u32 key;
		};

		GSHWDrawConfig::BlendState bs;
		GSHWDrawConfig::VSSelector vs;
		GSHWDrawConfig::DepthStencilSelector dss;
		GSHWDrawConfig::ColorMaskSelector cms;
		u8 pad;

		__fi bool operator==(const PipelineSelector& p) const { return BitEqual(*this, p); }
		__fi bool operator!=(const PipelineSelector& p) const { return !BitEqual(*this, p); }

		__fi PipelineSelector() { std::memset(this, 0, sizeof(*this)); }

		__fi bool IsRTFeedbackLoop() const { return ((feedback_loop_flags & FeedbackLoopFlag_ReadAndWriteRT) != 0); }
		__fi bool IsDepthFeedbackLoop() const { return ((feedback_loop_flags & FeedbackLoopFlag_ReadAndWriteDepth) != 0); }
		__fi bool IsTestingAndSamplingDepth() const { return ((feedback_loop_flags & (FeedbackLoopFlag_ReadDepth | FeedbackLoopFlag_ReadAndWriteDepth)) != 0); }
	};
	static_assert(sizeof(PipelineSelector) == 32, "Pipeline selector is 32 bytes");
	static bool ValidateLoadableTFXKey(const PipelineSelector& p);

	struct PipelineSelectorHash
	{
		std::size_t operator()(const PipelineSelector& e) const noexcept
		{
			std::size_t hash = 0;
			HashCombine(hash, e.vs.key, e.ps.key_hi, e.ps.key_lo, e.dss.key, e.cms.key, e.bs.key, e.key);
			return hash;
		}
	};

	struct TFXShaderSourceCatalog
	{
		struct Pipeline
		{
			PipelineSelector selector;
			u32 vertex_source = 0;
			u32 fragment_source = 0;
		};

		TFXShaderSourceCapabilities capabilities{};
		std::vector<std::string> vertex_sources;
		std::vector<std::string> fragment_sources;
		std::vector<Pipeline> pipelines;
	};

	struct TFXPreparationRenderPassPlanEntry
	{
		bool rt = false;
		bool ds = false;
		bool colclip = false;
		bool date = false;
		bool feedback_loop = false;
		bool depth_sampling = false;
		VkAttachmentLoadOp rt_op = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		VkAttachmentLoadOp ds_op = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	};

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	enum class TFXPreparationFailureStage : u8
	{
		None,
		AfterLibraryLoad,
		InstanceCreation,
		AfterInstanceCreate,
		AfterDeviceCreate,
		AfterTFXLayouts,
		AfterTFXRenderPasses,
	};
#endif

	enum : u32
	{
		NUM_TFX_DYNAMIC_OFFSETS = 2,
		NUM_UTILITY_SAMPLERS = 1,
		CONVERT_PUSH_CONSTANTS_SIZE = 112,

		NUM_CAS_PIPELINES = 2,
		NUM_FSR1_PIPELINES=2,
	};
	enum TFX_DESCRIPTOR_SET : u32
	{
		TFX_DESCRIPTOR_SET_UBO,
		TFX_DESCRIPTOR_SET_TEXTURES,

		NUM_TFX_DESCRIPTOR_SETS,
	};


private:
	std::unique_ptr<VKSwapChain> m_swap_chain;
	std::atomic<bool> m_resize_requested{false};
	bool m_is_presenting = false;

	VkDescriptorSetLayout m_utility_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_utility_pipeline_layout = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_stencil_counter_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_stencil_counter_pipeline_layout = VK_NULL_HANDLE;
	std::array<VkPipeline, 8> m_stencil_counter_resolve_pipelines = {};
	std::array<u8, CONVERT_PUSH_CONSTANTS_SIZE> m_utility_push_constants{};
	u32 m_utility_push_constants_size = 0;

	VkDescriptorSetLayout m_tfx_ubo_ds_layout = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_tfx_texture_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_tfx_pipeline_layout = VK_NULL_HANDLE;

	VKStreamBuffer m_vertex_stream_buffer;
	VKStreamBuffer m_index_stream_buffer;
	VKStreamBuffer m_expand_index_stream_buffer;
	VKStreamBuffer m_vertex_uniform_stream_buffer;
	VKStreamBuffer m_fragment_uniform_stream_buffer;
	VKStreamBuffer m_texture_stream_buffer;
	VkBuffer m_expand_index_buffer = VK_NULL_HANDLE;
	VmaAllocation m_expand_index_buffer_allocation = VK_NULL_HANDLE;

	VkSampler m_point_sampler = VK_NULL_HANDLE;
	VkSampler m_linear_sampler = VK_NULL_HANDLE;

	std::unordered_map<u32, VkSampler> m_samplers;

	std::vector<VkPipeline> m_convert;
	std::array<std::array<VkPipeline, static_cast<int>(PresentShader::Count)>, 2> m_present{}; // [with the colour settings]
	std::array<VkPipeline, 2> m_merge{};
	std::array<VkPipeline, NUM_INTERLACE_SHADERS> m_interlace{};
	VkPipeline m_colclip_setup_pipelines[2][2] = {}; // [depth][feedback_loop]
	VkPipeline m_colclip_finish_pipelines[2][2] = {}; // [depth][feedback_loop]
	VkRenderPass m_primid_image_setup_render_passes[2][2] = {}; // [depth][clear]
	VkPipeline m_primid_image_setup_pipelines[2][4] = {}; // [depth][datm]
	VkPipeline m_fxaa_pipeline = {};
	VkPipeline m_shadeboost_pipeline = {};

	VkPipeline GetConvertPipeline(ShaderConvertSelector shader) const
	{
		return m_convert[shader.Index()];
	}

	VkPipeline GetConvertPipeline(ShaderConvert shader) const
	{
		return m_convert[ShaderConvertSelector(shader).Index()];
	}

	std::unordered_map<u32, VkShaderModule> m_tfx_vertex_shaders;
	std::unordered_map<GSHWDrawConfig::PSSelector, VkShaderModule, GSHWDrawConfig::PSSelectorHash>
		m_tfx_fragment_shaders;
	std::unordered_map<PipelineSelector, VkPipeline, PipelineSelectorHash> m_tfx_pipelines;
	std::unordered_set<PipelineSelector, PipelineSelectorHash> m_failed_tfx_pipelines;
	// GS-thread cache only; the shared pipeline map remains protected for compile workers.
	// G-9: 256 sets x 2 ways with multiplicative hash avoids thrashing scenes with >40 live pipelines.
	struct TFXPipelineCache
	{
		static constexpr size_t NUM_SETS = 256;
		static constexpr size_t WAYS = 2;

		struct Entry
		{
			PipelineSelector selector;
			VkPipeline pipeline = VK_NULL_HANDLE;
		};

		Entry last;
		std::array<std::array<Entry, WAYS>, NUM_SETS> sets{};
		u64 misses = 0;
		static size_t Index(const PipelineSelector& p);
		VkPipeline Lookup(const PipelineSelector& p);
		void Insert(const PipelineSelector& p, VkPipeline pipeline);
		void Clear();
	};
	TFXPipelineCache m_hot_tfx_pipelines;
	u32 m_tfx_pipeline_compile_counter = 0;

	VkPipeline PublishTFXPipeline(const PipelineSelector& p, VkPipeline pipeline);

	std::mutex m_tfx_shaders_mutex;
	std::mutex m_tfx_pipelines_mutex;

	/// Warmup is skipped on blocklisted GPUs (PowerVR) and on a GPU/driver identity whose previous
	/// warmup died mid-run (crash-loop guard); the identity is keyed on GPU/driver properties.
	bool IsWarmupBlocklisted() const;
	/// 1 worker on Mali/Immortalis, Tensor and unknown vendors, 2 on Adreno.
	u32 WarmupWorkerLimit() const;
	std::string GetWarmupIdentity() const;

	// Release background TFX pipeline precompilation (GS-4).
	void StartPipelinePrecompile(std::vector<PipelineSelector> selectors);
	/// Compiles the running game's pipelines again, for a pipeline cache that started over. Nothing is
	/// drawn with the results, so no draw waits for them.
	void RefillPipelineCache();
	/// `keep_pipelines`: the results are for a draw to take. Otherwise only the cache wants them.
	bool StartPipelineBatch(GSCompileQueue& queue, const std::vector<PipelineSelector>& selectors, u32 worker_count,
		bool keep_pipelines);
	void StopPipelinePrecompile(bool wait = true);
	void RecordTFXPipelineKey(const PipelineSelector& p);
	void LoadTFXPipelineKeys(std::vector<PipelineSelector>& out, size_t max_jobs);
	VkPipeline TakePrecompiledTFXPipeline(const PipelineSelector& p);
	GSCompileQueue m_pipeline_compile_queue;
	GSCompileQueue m_pipeline_refill_queue;
	bool m_pipeline_cache_refilled = false;
	std::shared_ptr<GSCacheFile::Pack> m_tfx_key_pack;
	u32 m_tfx_key_session = 0;
	std::unordered_set<PipelineSelector, PipelineSelectorHash> m_tfx_session_seen;

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
	// Background TFX pipeline compilation. Workers drain a fixed list of selectors
	// (the Android warmup set plus everything learned from previous sessions) so the
	// GS thread never pays for it, then merge their transient pipeline caches back
	// into the shared one.
	static constexpr u32 MAX_TFX_COMPILE_THREADS = 3;
	static constexpr u32 MAX_LEARNED_TFX_SELECTORS = 4096;
	static constexpr std::chrono::seconds WARMUP_TIME_BUDGET{60};

	void StartAsyncTFXCompilation();
	void StartAsyncTFXCompilation(std::vector<PipelineSelector> selectors, size_t learned_count);
	void StopAsyncTFXCompilation(bool wait = true);
	void TFXCompileThreadEntryPoint(u32 generation, s64 deadline_ns);
	static void BuildWarmupTFXSelectors(std::vector<PipelineSelector>& out);
	static void BuildTFXPreparationSelectors(std::vector<PipelineSelector>& out, bool vs_expand_available);
	static std::array<TFXPreparationRenderPassPlanEntry, 2> BuildTFXPreparationRenderPassPlan();

	void LoadLearnedTFXSelectors();
	void SaveLearnedTFXSelectors();
	void RecordLearnedTFXSelector(const PipelineSelector& p);

	std::vector<std::thread> m_tfx_compile_threads;
	// Threads of superseded generations: told to quit and not waited for by the GS thread; joined by
	// StopAsyncTFXCompilation(true), which Destroy() runs before vkDestroyDevice.
	std::vector<std::thread> m_tfx_retired_threads;
	// Bumped under m_tfx_progress_mutex whenever the queue is replaced; a worker of an older
	// generation claims nothing and reports nothing.
	u32 m_tfx_generation = 0;
	std::atomic<u32> m_tfx_live_workers{0};
	std::vector<PipelineSelector> m_tfx_compile_queue;
	std::atomic<bool> m_tfx_compile_quit{false};
	mutable std::mutex m_tfx_progress_mutex;
	TFXPreparationProgress m_tfx_progress;
	TFXPreparationMergeCoordinator m_tfx_merge_coordinator;
	std::mutex m_tfx_compile_start_mutex;
	std::condition_variable m_tfx_compile_start_cv;
	bool m_tfx_compile_start_released = false;

	std::unordered_set<PipelineSelector, PipelineSelectorHash> m_tfx_learned_set;
	std::deque<PipelineSelector> m_tfx_learned_order;
	bool m_tfx_learned_dirty = false;
	bool m_tfx_preparation_device = false;
	bool m_tfx_preparation_library_loaded = false;
	bool m_tfx_preparation_cache_created = false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	TFXPreparationFailureStage m_tfx_preparation_failure_stage = TFXPreparationFailureStage::None;
#endif

#endif

	VkRenderPass m_utility_color_render_pass_load = VK_NULL_HANDLE;
	VkRenderPass m_utility_color_render_pass_clear = VK_NULL_HANDLE;
	VkRenderPass m_utility_color_render_pass_discard = VK_NULL_HANDLE;
	VkRenderPass m_utility_depth_render_pass_load = VK_NULL_HANDLE;
	VkRenderPass m_utility_depth_render_pass_clear = VK_NULL_HANDLE;
	VkRenderPass m_utility_depth_render_pass_discard = VK_NULL_HANDLE;
	VkRenderPass m_date_setup_render_pass = VK_NULL_HANDLE;
	VkRenderPass m_swap_chain_render_pass = VK_NULL_HANDLE;

	VkRenderPass m_tfx_render_pass[2][2][2][3][2][2][3][3] = {}; // [rt][ds][colclip][date][fbl][dsp][rt_op][ds_op]

	VkDescriptorSetLayout m_cas_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_cas_pipeline_layout = VK_NULL_HANDLE;
	std::array<VkPipeline, NUM_CAS_PIPELINES> m_cas_pipelines = {};
	VkDescriptorSetLayout m_fsr1_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_fsr1_pipeline_layout = VK_NULL_HANDLE;
	std::array<VkPipeline, NUM_FSR1_PIPELINES> m_fsr1_pipelines = {};
	VkDescriptorSetLayout m_sgsr_ds_layout = VK_NULL_HANDLE;
	VkPipelineLayout m_sgsr_pipeline_layout = VK_NULL_HANDLE;
	/// One per variant: plain and edge-direction. Still one pass each.
	std::array<VkPipeline, NUM_SGSR_PIPELINES> m_sgsr_pipelines = {};
	VkPipeline m_imgui_pipeline = VK_NULL_HANDLE;

	GSHWDrawConfig::VSConstantBuffer m_vs_cb_cache;
	GSHWDrawConfig::VSPushConstants m_vs_pc_cache;
	GSHWDrawConfig::PSConstantBuffer m_ps_cb_cache;
	GSRecentConstants<GSHWDrawConfig::VSConstantBuffer> m_vs_cb_recent;
	GSRecentConstants<GSHWDrawConfig::PSConstantBuffer> m_ps_cb_recent;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
public:
	static inline u64 s_constants_written = 0, s_constants_reused = 0;
private:
#endif

	std::string m_tfx_source;
	std::string GetTFXPipelineKeyFingerprint() const;

	GSTexture* CreateSurface(GSTexture::Usage usage, int width, int height, int levels, GSTexture::Format format) override;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	void FillUnset(GSTexture* t) override;
#endif

	void DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const GSRegPMODE& PMODE,
		const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter) final;
	void DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const MergeTopBand* top_band, const GSRegPMODE& PMODE,
		const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter) final;
	void DoInterlace(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
		ShaderInterlace shader, Filter filter, const InterlaceConstantBuffer& cb) final;
	void DoShadeBoost(GSTexture* sTex, GSTexture* dTex, const float params[4]) final;
	void DoFXAA(GSTexture* sTex, GSTexture* dTex) final;
	bool DoApplyShaderChain(GSTexture* sTex, GSTexture* dTex) override;

	void* m_shader_chain = nullptr;
	std::string m_shader_chain_preset;
	bool m_shader_chain_failed = false;
	size_t m_shader_frame_count = 0;
	u64 m_shader_param_generation = 0;
	void DestroyShaderChain();
	void ApplyShaderChainParams();

	bool DoCAS(
		GSTexture* sTex, GSTexture* dTex, bool sharpen_only, const std::array<u32, NUM_CAS_CONSTANTS>& constants) final;

	VkSampler GetSampler(GSHWDrawConfig::SamplerSelector ss);
	void ClearSamplerCache() final;

	VkShaderModule GetTFXVertexShader(GSHWDrawConfig::VSSelector sel);
	VkShaderModule GetTFXFragmentShader(const GSHWDrawConfig::PSSelector& sel);
	/// Through the live cache, or a worker's own `pipeline_cache`.
	VkPipeline CreateTFXPipelineWithCache(const PipelineSelector& p, VkPipelineCache pipeline_cache,
		bool use_live_cache);
	VkPipeline GetTFXPipeline(const PipelineSelector& p);

	VkShaderModule GetUtilityVertexShader(const std::string& source, const char* replace_main);
	VkShaderModule GetUtilityFragmentShader(const std::string& source, const char* replace_main);

	bool CreateDeviceAndSwapChain();
	bool CreateVulkanInstanceAndDevice(bool force_surfaceless, VkSurfaceKHR* surface,
		bool enable_debug_utils, bool enable_validation_layer);
	bool CheckFeatures();
	GSFetchOverlapProbe RunFetchOverlapProbe();
	bool PreferCachedStreamRings() const;
	void SelectStreamRingMemory(const VkPhysicalDeviceMemoryProperties& properties);
	void ResolveDepthSamplingFeatures();
	bool CreateNullTexture();
	bool CreateBuffers();
	void FlushStreamRingWrites();
	bool CreatePipelineLayouts();
	bool CreateStencilCounterLayouts();
	bool CreateTFXPipelineLayouts();
	bool CreateRenderPasses();
	bool CreateTFXPreparationRenderPasses();

	bool CompileConvertPipelines();
	bool CompilePresentPipelines();
	bool CompileInterlacePipelines();
	bool CompileMergePipelines();
	bool CompilePostProcessingPipelines();
	bool CompileCASPipelines();
	bool CompileFSR1Pipelines();
	bool CompileSGSRPipeline();
	bool DoFSR1EASU(GSTexture* sTex, GSTexture* dTex, const std::array<u32, NUM_FSR1_CONSTANTS>& constants) final;
	bool DoFSR1RCAS(GSTexture* sTex, GSTexture* dTex, const std::array<u32, NUM_FSR1_CONSTANTS>& constants) final;
	bool DoSGSR(GSTexture* sTex, GSTexture* dTex, const std::array<u32, NUM_SGSR_CONSTANTS>& constants,
		bool edge_direction) final;
	/// Shared body of the two above: same layout, same push range, different pipeline and
	/// different input-side synchronisation.
	bool DoFSR1Pass(
		GSTexture* sTex, GSTexture* dTex, bool easu_pass, const std::array<u32, NUM_FSR1_CONSTANTS>& constants);


	bool CompileImGuiPipeline();
	void WarmupCommonTFXPipelines();
	void RenderImGui();
	void RenderBlankFrame();

	void DestroyResources();

protected:
	using GSDevice::DoStretchRect; // Suppress overloaded virtual function warning
	virtual void DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
		ShaderConvertSelector shader, Filter filter) override;
	virtual void DoStretchRect(GSTexture* sTex, const GSVector4& sRect, const GSVector4& dRect,
		PresentShader shader, Filter filter) override;
public:
	GSDeviceVK();
	~GSDeviceVK() override;

	__fi static GSDeviceVK* GetInstance() { return static_cast<GSDeviceVK*>(g_gs_device.get()); }

	// Returns a list of Vulkan-compatible GPUs.
	using GPUList = std::vector<std::pair<VkPhysicalDevice, GSAdapterInfo>>;
	static GPUList EnumerateGPUs();
	static GPUList EnumerateGPUs(VkInstance instance);
	static std::vector<GSAdapterInfo> GetAdapterInfo();

	/// Returns true if Vulkan is suitable as a default for the devices in the system.
	static bool IsSuitableDefaultRenderer();

	__fi VkRenderPass GetTFXRenderPass(bool rt, bool ds, bool colclip, bool stencil, bool fbl, bool dsp,
		VkAttachmentLoadOp rt_op, VkAttachmentLoadOp ds_op) const
	{
		return m_tfx_render_pass[rt][ds][colclip][stencil][fbl][dsp][rt_op][ds_op];
	}
	__fi VkSampler GetPointSampler() const { return m_point_sampler; }
	__fi VkSampler GetLinearSampler() const { return m_linear_sampler; }

	RenderAPI GetRenderAPI() const override;
	DisplayRotation GetSurfacePreRotation() const override;
	bool HasSurface() const override;

	static std::string BuildTFXVertexShaderSource(std::string_view tfx_source,
		GSHWDrawConfig::VSSelector selector, const TFXShaderSourceCapabilities& capabilities);
	static std::string BuildTFXFragmentShaderSource(std::string_view tfx_source,
		const GSHWDrawConfig::PSSelector& selector, const TFXShaderSourceCapabilities& capabilities);
	static TFXShaderSourceCatalog BuildTFXShaderSourceCatalog(std::string_view tfx_source,
		const TFXShaderSourceCapabilities& capabilities);
	static std::string BuildTFXPreparationIdentity(std::string_view source,
		const TFXShaderSourceCapabilities& capabilities, const VkPhysicalDeviceProperties& properties,
		bool vertex_expansion, u32 cache_version, std::string_view driver_identity);
	std::string GetTFXPreparationIdentity(std::string_view driver_identity = {}) const;
	static bool TryGetTFXAlphaFallbackKey(const PipelineSelector& selector, PipelineSelector& key);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static bool TestTFXWarmupOrdering();
	static bool TestTFXPipelineCache();
	static bool TestTFXShaderSourceBuilders();
	static bool TestTFXShaderSourceCatalog();
	static bool TestTFXAlphaFallbackClassifier();
	static bool TestMaliSX2Policy();
	static bool TestOptionalQueryPoolFallback();
	static bool TestTFXPreparationIdentity();
	static bool TestTFXPreparationProgress();
	static bool TestTFXPreparationPlan();
	bool TestTFXPreparationResources() const;
	void TestTextureUploadRing(void (*check)(bool, const char*));
	void TestRenderPassRestarts(void (*check)(bool, const char*));
	void TestBlendCarryCapability(void (*check)(bool, const char*));
	void TestDriverSafety(void (*check)(bool, const char*));
	void TestPlatformParity(void (*check)(bool, const char*));
	static void TestAlphaBitPipelines(void (*check)(bool,const char*));
	void TestAlphaBitPixels(void (*check)(bool,const char*));
	void TestStencilCounterPixels(void (*check)(bool,const char*));
	void TestDateStencilPixels(void(*check)(bool,const char*));
	void TestStreamRingActivation(void (*check)(bool, const char*));
	void TestBlendCarryPixels(void (*check)(bool, const char*));
	void TestDrawRoad(void (*check)(bool, const char*));
	void TestDescriptorBinding(void (*check)(bool, const char*));
	void TestWeaveCapture(void (*check)(bool, const char*));
	void TestHeldGeometry(void (*check)(bool, const char*));
	void TestCommandPoolRecycling(void (*check)(bool, const char*));
	void TestAsyncSubmit(void (*check)(bool, const char*));
	void TestCommandThread(void (*check)(bool, const char*));
	void TestRoadFamilies(void (*check)(bool, const char*));
	void TestBlendConstant(void (*check)(bool, const char*));
	void TestBlendConstantPixels(void (*check)(bool, const char*));
	void TestRoadModelParity(void (*check)(bool, const char*));
	void TestDepthSamplingPolicy(void (*check)(bool, const char*));
	void TestRenderPassOrdering(void (*check)(bool, const char*), VkPipeline sampled_pipeline,
		VkSampler sampler, VkRenderPass sampled_pass);
#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
	void SetTFXPreparationFailureStageForTesting(TFXPreparationFailureStage stage)
	{
		m_tfx_preparation_failure_stage = stage;
	}
#endif

#endif

	bool Create(GSVSyncMode vsync_mode, bool allow_present_throttle) override;
	void Destroy() override;

	// The caller owns g_gs_device, GSConfig, and lifecycle serialization. This
	// temporary device compiles only the generic baseline and owns no guest state.
	bool CreateTFXPreparationDevice(std::string tfx_source);
	bool StartTFXPreparationBatch();
	void DestroyTFXPreparationDevice();

	bool UpdateWindow() override;
	void ResizeWindow(u32 new_window_width, u32 new_window_height, float new_window_scale) override;
	bool SupportsExclusiveFullscreen() const override;
	void DestroySurface() override;
	std::string GetDriverInfo() const override;

	void SetVSyncMode(GSVSyncMode mode, bool allow_present_throttle) override;

	PresentResult BeginPresent(bool frame_skip) override;
	void EndPresent() override;
	bool IsPresenting() const;

	bool SetGPUTimingEnabled(bool enabled) override;
	float GetAndResetAccumulatedGPUTime() override;

	bool SetGPUPipelineStatisticsEnabled(bool enabled) override;
	GPUPipelineStatistics GetAndResetAccumulatedGPUPipelineStatistics() override;

	void PushDebugGroup(const char* fmt, ...) override;
	void PopDebugGroup() override;
	void InsertDebugMessage(DebugMessageCategory category, const char* fmt, ...) override;

	void DrawPrimitive();
	void DrawIndexedPrimitive();
	void DrawIndexedPrimitive(int offset, int count);
	void DrawIndexedPrimitiveVSExpand(int offset, int count, bool vs_indexing, int vs_indexing_expansion);
	void Draw(const GSHWDrawConfig& config);
	void Draw(const GSHWDrawConfig& config, int offset, int count);

	std::unique_ptr<GSDownloadTexture> CreateDownloadTexture(u32 width, u32 height, GSTexture::Format format) override;

	void CopyRect(GSTexture* sTex, GSTexture* dTex, const GSVector4i& r, u32 destX, u32 destY) override;

	void PresentRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
		PresentShader shader, float shaderTime, Filter filter) override;
	void DrawMultiStretchRects(
		const MultiStretchRect* rects, u32 num_rects, GSTexture* dTex, ShaderConvertSelector shader) override;
	void DoMultiStretchRects(const MultiStretchRect* rects, u32 num_rects, GSTextureVK* dTex, ShaderConvertSelector shader);

	void BeginRenderPassForStretchRect(
		GSTextureVK* dTex, const GSVector4i& dtex_rc, const GSVector4i& dst_rc, bool allow_discard = true);
	void DoStretchRect(GSTextureVK* sTex, const GSVector4& sRect, GSTextureVK* dTex, const GSVector4& dRect,
		VkPipeline pipeline, Filter filter, bool allow_discard);
	void DrawStretchRect(const GSVector4& sRect, const GSVector4& dRect, const GSVector2i& ds);

	void BlitRect(GSTexture* sTex, const GSVector4i& sRect, u32 sLevel, GSTexture* dTex, const GSVector4i& dRect,
		u32 dLevel, Filter filter);

	void UpdateCLUTTexture(
		GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, GSTexture* dTex, u32 dOffset, u32 dSize) override;
	void ConvertToIndexedTexture(GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, u32 SBW, u32 SPSM,
		GSTexture* dTex, u32 DBW, u32 DPSM) override;
	void FilteredDownsampleTexture(GSTexture* sTex, GSTexture* dTex, u32 downsample_factor, const GSVector2i& clamp_min, const GSVector4& dRect) override;

	void SetupDATE(GSTexture* rt, GSTexture* ds, SetDATM datm, const GSVector4i& bbox);
	GSTextureVK* SetupPrimitiveTrackingDATE(GSHWDrawConfig& config);

	void IASetVertexBuffer(const void* vertex, size_t stride, size_t count, size_t align_multiplier = 1);
	void IASetIndexBuffer(const void* index, size_t count);
	void UploadIndices(VKStreamBuffer& buffer, const void* index, size_t count);
	void VSSetIndexBuffer(const void* index, size_t count);
	void SetVSPushConstants(u32 base_vertex, u32 base_index = 0, bool force_update = false);

	void PSSetROVs(GSTexture* rt, GSTexture* ds, bool write_rt, bool write_ds);
	void PSSetShaderResource(int i, GSTexture* sr, bool check_state, ResourceType type = ResourceType::SRV);
	void PSSetSampler(GSHWDrawConfig::SamplerSelector sel);

	void OMSetRenderTargets(GSTexture* rt, GSTexture* ds, const GSVector4i& scissor,
		FeedbackLoopFlag feedback_loop = FeedbackLoopFlag_None, const GSVector2i& viewport_size = {});

	void SetVSConstantBuffer(const GSHWDrawConfig::VSConstantBuffer& cb);
	void SetPSConstantBuffer(const GSHWDrawConfig::PSConstantBuffer& cb);
	bool BindDrawPipeline(const PipelineSelector& p);

	void DoRenderHW(GSHWDrawConfig& config) override;
	bool HoldDrawGeometry(GSHWDrawConfig& config) override;
	void ReleaseDrawGeometry() override;
	GSVulkanRoad::Identity GetRoadIdentity() const;
	GSVulkanRoad::Capabilities GetRoadCapabilities(u32 push_count = 0) const;
	void ConfigureTFXBlendPipeline(Vulkan::GraphicsPipelineBuilder& builder, const PipelineSelector& pipe,
		const GSHWDrawConfig::BlendState& blend);
	void ConfigureTFXFeedbackPipeline(Vulkan::GraphicsPipelineBuilder& builder, const PipelineSelector& pipe) const;
	void DeclareDrawFeedbackLoop(const GSHWDrawConfig& config, const PipelineSelector& pipe);
	GSVulkanDevicePolicy::Rules m_platform_rules;
	u64 m_render_pass_serial = 0;

	/// GSAlphaBitLogicOp: the destination-alpha stencil copy that DATE draws with
	/// GSHWDrawConfig::date_copy share, while it stays true. Valid only inside the pass it was
	/// built in, for these targets and this DATM.
	struct DateCopy
	{
		bool valid = false;
		const GSTexture* rt = nullptr;
		const GSTexture* ds = nullptr;
		SetDATM datm = SetDATM::DATM0;
		u64 pass_serial = 0;
	};
	DateCopy m_date_copy;
	/// The next DeclareDrawFeedbackLoop declares the colour loop although the draw does not read (see
	/// the shared DATE copy's setup in DoRenderHW).
	bool m_declare_rt_loop_without_read = false;
	bool DateCopyLive(const GSHWDrawConfig& config);
	bool m_broken_colormask_with_depth = false;
	GSVulkanRoad::Facts m_road_facts;
	/// Startup fetch overlap self-test (RunFetchOverlapProbe), taken once in CheckFeatures. NotRun when the
	/// device has no ROAA, the user disabled fetch, or the vendor is a hard gate.
	GSFetchOverlapProbe m_fetch_overlap_probe = GSFetchOverlapProbe::NotRun;
	bool m_fetch_overlap_probe_taken = false;
	u32 m_max_push_descriptors = 0;
	std::string m_road_platform_hints;
	bool m_force_feedback_loop_layout = false;
	bool m_declare_loop_per_draw = false;
	bool m_loop_declared_in_pass = false;
	bool HWDrawNeedsAttachmentRestart(const GSHWDrawConfig& config, const PipelineSelector& pipe) const;
	void ApplyHWDrawFeedbackCarry(const GSHWDrawConfig& config, PipelineSelector& pipe, GSTextureVK* rt, GSTextureVK* ds);
	bool DrawStencilCounter(GSHWDrawConfig& config);
	VkPipeline GetStencilCounterResolvePipeline(u32 rgb_mask);
	void UpdateHWPipelineSelector(GSHWDrawConfig& config, PipelineSelector& pipe);
	void UploadHWDrawVerticesAndIndices(GSHWDrawConfig& config);
	VkImageMemoryBarrier GetColorBufferFeedbackBarrier(GSTextureVK* rt) const;
	VkImageMemoryBarrier GetDepthStencilBufferFeedbackBarrier(GSTextureVK* ds) const;
	VkDependencyFlags GetFeedbackBarrierDependencyFlags() const;
	void SendHWDraw(const GSHWDrawConfig& config, GSTextureVK* draw_rt, GSTextureVK* draw_ds,
		bool one_barrier, bool full_barrier);

	//////////////////////////////////////////////////////////////////////////
	// Vulkan State
	//////////////////////////////////////////////////////////////////////////

public:
	VkFormat LookupNativeFormat(GSTexture::Format format) const;

	__fi VkFramebuffer GetCurrentFramebuffer() const { return m_current_framebuffer; }

	/// Ends any render pass, executes the command buffer, and invalidates cached state.
	void ExecuteCommandBuffer(bool wait_for_completion);
	void ExecuteCommandBuffer(bool wait_for_completion, const char* reason, ...);
	void ExecuteCommandBufferAndRestartRenderPass(bool wait_for_completion, const char* reason);
	void ExecuteCommandBufferAndRestartPresent(bool wait_for_completion, const char* reason, ...);
	void ExecuteCommandBufferForReadback();

	/// Set dirty flags on everything to force re-bind at next draw time.
	void InvalidateCachedState();

	/// Binds all dirty state to the command buffer.
	bool ApplyUtilityState(bool already_execed = false);
	bool ApplyTFXState(bool already_execed = false);

	void SetIndexBuffer(VkBuffer buffer);
	void SetBlendConstants(u8 color);
	void SetLineWidth(float width);

	void SetUtilityTexture(GSTexture* tex, VkSampler sampler);
	void SetUtilityPushConstants(const void* data, u32 size);
	void UnbindTexture(GSTextureVK* tex);

	// Ends a render pass if we're currently in one.
	// When Bind() is next called, the pass will be restarted.
	// Calling this function is allowed even if a pass has not begun.
	bool InRenderPass();
	void BeginRenderPass(VkRenderPass rp, const GSVector4i& rect);
	void BeginClearRenderPass(VkRenderPass rp, const GSVector4i& rect, const VkClearValue* cv, u32 cv_count);
	void BeginClearRenderPass(VkRenderPass rp, const GSVector4i& rect, u32 clear_color);
	void BeginClearRenderPass(VkRenderPass rp, const GSVector4i& rect, float depth, u8 stencil);
	void EndRenderPass();

	void SetViewport(const VkViewport& viewport);
	void SetScissor(const GSVector4i& scissor);
	void SetPipeline(VkPipeline pipeline);

private:
	enum DIRTY_FLAG : u32
	{
		DIRTY_FLAG_TFX_TEXTURE_0 = (1 << 0), // 0 through 6, including both ROV images.
		DIRTY_FLAG_TFX_UBO = (1 << 7),
		DIRTY_FLAG_UTILITY_TEXTURE = (1 << 8),
		DIRTY_FLAG_BLEND_CONSTANTS = (1 << 9),
		DIRTY_FLAG_LINE_WIDTH = (1 << 10),
		DIRTY_FLAG_INDEX_BUFFER = (1 << 11),
		DIRTY_FLAG_VIEWPORT = (1 << 12),
		DIRTY_FLAG_SCISSOR = (1 << 13),
		DIRTY_FLAG_PIPELINE = (1 << 14),
		DIRTY_FLAG_VS_CONSTANT_BUFFER = (1 << 15),
		DIRTY_FLAG_PS_CONSTANT_BUFFER = (1 << 16),
		DIRTY_FLAG_VS_PUSH_CONSTANTS = (1 << 17),

		DIRTY_FLAG_TFX_TEXTURE_TEX = (DIRTY_FLAG_TFX_TEXTURE_0 << 0),
		DIRTY_FLAG_TFX_TEXTURE_PALETTE = (DIRTY_FLAG_TFX_TEXTURE_0 << 1),
		DIRTY_FLAG_TFX_TEXTURE_RT = (DIRTY_FLAG_TFX_TEXTURE_0 << 2),
		DIRTY_FLAG_TFX_TEXTURE_PRIMID = (DIRTY_FLAG_TFX_TEXTURE_0 << 3),
		DIRTY_FLAG_TFX_TEXTURE_DEPTH = (DIRTY_FLAG_TFX_TEXTURE_0 << 4),
		DIRTY_FLAG_TFX_TEXTURE_RT_ROV = (DIRTY_FLAG_TFX_TEXTURE_0 << 5),
		DIRTY_FLAG_TFX_TEXTURE_DEPTH_ROV = (DIRTY_FLAG_TFX_TEXTURE_0 << 6),

		DIRTY_FLAG_TFX_TEXTURES = DIRTY_FLAG_TFX_TEXTURE_TEX | DIRTY_FLAG_TFX_TEXTURE_PALETTE |
		                          DIRTY_FLAG_TFX_TEXTURE_RT | DIRTY_FLAG_TFX_TEXTURE_PRIMID |
		                          DIRTY_FLAG_TFX_TEXTURE_DEPTH | DIRTY_FLAG_TFX_TEXTURE_RT_ROV |
		                          DIRTY_FLAG_TFX_TEXTURE_DEPTH_ROV,

		DIRTY_BASE_STATE = DIRTY_FLAG_INDEX_BUFFER | DIRTY_FLAG_PIPELINE | DIRTY_FLAG_VIEWPORT | DIRTY_FLAG_SCISSOR |
		                   DIRTY_FLAG_BLEND_CONSTANTS | DIRTY_FLAG_LINE_WIDTH,
		DIRTY_TFX_STATE = DIRTY_BASE_STATE | DIRTY_FLAG_TFX_TEXTURES,
		DIRTY_UTILITY_STATE = DIRTY_BASE_STATE | DIRTY_FLAG_UTILITY_TEXTURE,
		DIRTY_CONSTANT_BUFFER_STATE = DIRTY_FLAG_VS_CONSTANT_BUFFER | DIRTY_FLAG_PS_CONSTANT_BUFFER | DIRTY_FLAG_VS_PUSH_CONSTANTS,
		ALL_DIRTY_STATE = DIRTY_BASE_STATE | DIRTY_TFX_STATE | DIRTY_UTILITY_STATE | DIRTY_CONSTANT_BUFFER_STATE,
	};

	static_assert((DIRTY_FLAG_TFX_TEXTURES & (DIRTY_BASE_STATE | DIRTY_CONSTANT_BUFFER_STATE |
		DIRTY_FLAG_TFX_UBO | DIRTY_FLAG_UTILITY_TEXTURE)) == 0, "TFX texture dirty flags must not alias other state");

	enum class PipelineLayout
	{
		Undefined,
		TFX,
		Utility
	};

	void InitializeState();
	bool CreatePersistentDescriptorSets();
	VkDescriptorSet CreateTFXUBODescriptorSet();

	void SetInitialState(VkCommandBuffer cmdbuf);
	void ApplyBaseState(u32 flags, VkCommandBuffer cmdbuf);

	// Which bindings/state has to be updated before the next draw.
	u32 m_dirty_flags = 0;
	FeedbackLoopFlag m_current_framebuffer_feedback_loop = FeedbackLoopFlag_None;
	bool m_warned_slow_spin = false;

	VkBuffer m_index_buffer = VK_NULL_HANDLE;

	GSTextureVK* m_current_render_target = nullptr;
	GSTextureVK* m_current_depth_target = nullptr;
	VkFormat m_depth_format = VK_FORMAT_D32_SFLOAT;
	VkFramebuffer m_current_framebuffer = VK_NULL_HANDLE;
	VkRenderPass m_current_render_pass = VK_NULL_HANDLE;
	GSVector4i m_current_render_pass_area = GSVector4i::zero();

	GSVector4i m_scissor = GSVector4i::zero();
	VkViewport m_viewport = {0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
	float m_current_line_width = 1.0f;
	u8 m_blend_constant_color = 0;

	std::array<GSTextureVK*, NUM_TFX_TEXTURES> m_tfx_textures{};
	TextureDescriptorKey m_tfx_descriptor_key; // of the set for m_tfx_textures, but for what is dirty
	VkSampler m_tfx_sampler = VK_NULL_HANDLE;
	u32 m_tfx_sampler_sel = 0;
	VkDescriptorSet m_tfx_ubo_descriptor_set = VK_NULL_HANDLE;
	VkDescriptorSet m_tfx_texture_descriptor_set = VK_NULL_HANDLE;
	VkDescriptorSet m_tfx_rt_descriptor_set = VK_NULL_HANDLE;
	std::array<u32, NUM_TFX_DYNAMIC_OFFSETS> m_tfx_dynamic_offsets{};

	const GSTextureVK* m_utility_texture = nullptr;
	VkSampler m_utility_sampler = VK_NULL_HANDLE;
	VkDescriptorSet m_utility_descriptor_set = VK_NULL_HANDLE;

	PipelineLayout m_current_pipeline_layout = PipelineLayout::Undefined;
	VkPipeline m_current_pipeline = VK_NULL_HANDLE;

	std::unique_ptr<GSTextureVK> m_null_texture;
	VkFramebuffer m_null_framebuffer = VK_NULL_HANDLE;

	// current pipeline selector - we save this in the struct to avoid re-zeroing it every draw
	PipelineSelector m_pipeline_selector = {};
};
