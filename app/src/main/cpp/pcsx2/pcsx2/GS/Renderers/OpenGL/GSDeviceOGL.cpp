// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/Renderers/OpenGL/GLContext.h"
#include "GS/Renderers/OpenGL/GSDeviceOGL.h"
#include "GS/Renderers/OpenGL/GLState.h"
#include "GS/Renderers/OpenGL/GLTextureStorage.h"
#include "GS/Renderers/Common/GSGPUProfile.h"
#include "GS/GSCacheFile.h"
#include "GS/GSState.h"
#include "GS/GSGL.h"
#include "GS/GSPerfMon.h"
#include "GS/GSUtil.h"
#include "platform/host/Host.h"
#include "ShaderCacheVersion.h"

#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/HostSys.h"
#include "common/Path.h"
#include "common/ScopedGuard.h"
#include "common/StringUtil.h"

#include "imgui.h"
#include "IconsFontAwesome.h"

#ifdef ARMSX2_HAS_LIBRASHADER
// librashader only declares its OpenGL entry points when the consumer opts in. Defined by
// CMake only when the Rust toolchain actually produced the library.
#define LIBRA_RUNTIME_OPENGL
#include "librashader.h"
#endif

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstring>
#include <fstream>
#include <sstream>
#include <type_traits>

#if defined(__ANDROID__)
#include "common/AndroidLogging.h"
#endif

static constexpr u32 g_vs_pc_index = 4;
static constexpr u32 g_vs_ib_index = 3;
static constexpr u32 VERTEX_PUSH_CONSTANT_BUFFER_SIZE = 1024 * 1024;
static constexpr u32 g_vs_cb_index        = 1;
static constexpr u32 g_ps_cb_index        = 0;

static constexpr u32 VERTEX_BUFFER_SIZE = 32 * 1024 * 1024;
static constexpr u32 INDEX_BUFFER_SIZE = 16 * 1024 * 1024;
static constexpr u32 VERTEX_UNIFORM_BUFFER_SIZE = 8 * 1024 * 1024;
static constexpr u32 FRAGMENT_UNIFORM_BUFFER_SIZE = 8 * 1024 * 1024;
static constexpr u32 TEXTURE_UPLOAD_BUFFER_SIZE = 128 * 1024 * 1024;

static constexpr bool ShouldUseOGLInsideTargetFallbackOnGLES(bool is_gles,
	const GSDevice::FeatureSupport& features, GSTextureInRtMode current_mode)
{
	return is_gles && !features.texture_barrier && (current_mode == GSTextureInRtMode::Disabled);
}

static constexpr GSDevice::DepthFeedbackSupport GetOGLDepthFeedbackSupport(GSDepthFeedbackMode mode, bool adreno_fetch)
{
	switch (mode)
	{
		case GSDepthFeedbackMode::DepthAsRT:
			return GSDevice::DepthFeedbackSupport::DepthAsRT;
		case GSDepthFeedbackMode::Depth:
			return GSDevice::DepthFeedbackSupport::Depth; // native barrier, coherent fetch, or explicit copy
		case GSDepthFeedbackMode::Auto:
			return adreno_fetch ? GSDevice::DepthFeedbackSupport::Depth : GSDevice::DepthFeedbackSupport::DepthAsRT;
		case GSDepthFeedbackMode::None:
		default:
			return GSDevice::DepthFeedbackSupport::None;
	}
}

// Match the upstream Qualcomm proprietary GL compiler rule from raw driver
// identity. ANGLE and Mesa drivers do not inherit their host GPU's compiler bugs.
static bool IsQualcommProprietaryGLDriver(const char* vendor, const char* renderer, const char* version)
{
	std::string hints = std::string(vendor) + " " + renderer + " " + version;
	std::transform(hints.begin(), hints.end(), hints.begin(), [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
	});
	if (hints.find("turnip") != std::string::npos || hints.find("freedreno") != std::string::npos ||
		hints.find("angle") != std::string::npos)
		return false;
	return GpuProfileDetector::Detect(vendor, renderer) == RuntimeGpuProfile::Adreno;
}

// The Qualcomm driver family on GL: the Qualcomm proprietary driver, Mesa freedreno, and ANGLE running
// on Qualcomm hardware (it compiles through Qualcomm's Vulkan driver). This is the driver-family fact
// behind the Auto depth-feedback choice (Adreno's coherent in-tile fetch); it covers exactly what the
// Adreno runtime profile covered, spelled as the driver families it consists of.
static bool IsQualcommFamilyGLDriver(const char* vendor, const char* renderer, const char* version)
{
	if (IsQualcommProprietaryGLDriver(vendor, renderer, version))
		return true;
	std::string hints = std::string(vendor) + " " + renderer + " " + version;
	std::transform(hints.begin(), hints.end(), hints.begin(), [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
	});
	const bool freedreno_or_angle = hints.find("turnip") != std::string::npos ||
		hints.find("freedreno") != std::string::npos || hints.find("angle") != std::string::npos;
	return freedreno_or_angle && GpuProfileDetector::Detect(vendor, renderer) == RuntimeGpuProfile::Adreno;
}

// The ARM (Mali, Immortalis) and Imagination (PowerVR) proprietary GL compilers need the scalarized
// vector bitwise AND and the stored bitwise negation (m_bugs.scalarize_vector_bitwise_and /
// store_bitwise_negation_in_temporary). The vendor/renderer name only says which silicon vendor
// is below; Mesa (panfrost, PVR Mesa) is a different compiler and keeps the plain expressions, as
// do Qualcomm and unknown drivers. ANGLE is kept: it compiles through the proprietary Vulkan driver.
static bool IsArmOrImaginationProprietaryGLDriver(const char* vendor, const char* renderer, const char* version)
{
	std::string hints = std::string(vendor) + " " + renderer + " " + version;
	std::transform(hints.begin(), hints.end(), hints.begin(), [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
	});
	if (hints.find("mesa") != std::string::npos || hints.find("panfrost") != std::string::npos)
		return false;
	return GpuProfileDetector::Detect(vendor, renderer) == RuntimeGpuProfile::Mobile;
}

// Device pixel controls on this exact native driver reproduce stale EXT MRT
// colour and zero RGBA16 fetches, including standalone highp shaders. Keep
// other models/builds on their existing path until separately measured.
// Measured rule: the Qualcomm proprietary GLES driver build V@0842.52 (the build shipped for Adreno 840,
// the only device it was measured on). The driver version string is the discriminator; no other
// Qualcomm build is covered.
static bool RequiresSingleRGBA8EXTFetch(const char* vendor, const char* renderer, const char* version)
{
	return IsQualcommProprietaryGLDriver(vendor, renderer, version) &&
		std::string_view(version).starts_with("OpenGL ES 3.2 V@0842.52 ");
}

static constexpr bool ShouldBindOGLColorFeedbackTexture(const GSDevice::FeatureSupport& features,
	const GSHWDrawConfig& config)
{
	return features.texture_barrier && (config.require_one_barrier || config.require_full_barrier ||
		config.ps.IsFeedbackLoopRT() ||
		(config.alpha_second_pass.enable && config.alpha_second_pass.ps.IsFeedbackLoopRT()));
}

static constexpr bool ShouldBindOGLDepthFeedbackTexture(const GSDevice::FeatureSupport& features,
	const GSHWDrawConfig& config)
{
	if (!config.ps.IsFeedbackLoopDepth() &&
		!(config.alpha_second_pass.enable && config.alpha_second_pass.ps.IsFeedbackLoopDepth()))
		return false;

	return features.texture_barrier ||
		(features.depth_feedback == GSDevice::DepthFeedbackSupport::DepthAsRT);
}

static constexpr GSTexture* GetOGLDepthFeedbackTexture(const GSDevice::FeatureSupport& features,
	const GSHWDrawConfig& config)
{
	return (features.depth_feedback == GSDevice::DepthFeedbackSupport::DepthAsRT) ? config.ds_as_rt :
		(features.depth_feedback == GSDevice::DepthFeedbackSupport::Depth ? config.ds : nullptr);
}

static constexpr bool HasOGLMultiDrawCopyFallback(const GSDevice::FeatureSupport& features,
	const GSHWDrawConfig& config)
{
	return features.multidraw_fb_copy && (config.require_one_barrier || config.require_full_barrier);
}

static constexpr bool ShouldIssueOGLHazardBarrier(const GSDevice::FeatureSupport& features,
	bool framebuffer_optimization_needs_barrier, bool broken_blend_coherency_barrier,
	bool rt_hazard_barrier)
{
	return features.texture_barrier &&
		((framebuffer_optimization_needs_barrier && broken_blend_coherency_barrier) || rt_hazard_barrier);
}

static constexpr bool ShouldCloneOGLRenderTargetForFeedback(const GSDevice::FeatureSupport& features,
	const GSHWDrawConfig& config, GSTexture* draw_rt)
{
	return draw_rt &&
		(config.require_one_barrier || (config.require_full_barrier && HasOGLMultiDrawCopyFallback(features, config)) ||
			(config.tex && config.tex == config.rt)) &&
		!features.texture_barrier;
}

static constexpr bool ShouldCloneOGLDepthFeedbackTarget(const GSDevice::FeatureSupport& features,
	GSTexture* draw_ds_as_rt)
{
	return draw_ds_as_rt && !features.texture_barrier;
}

namespace ReplaceGL
{
	static void GLAPIENTRY ScissorIndexed(GLuint index, GLint left, GLint bottom, GLsizei width, GLsizei height)
	{
		glScissor(left, bottom, width, height);
	}

	static void GLAPIENTRY ViewportIndexedf(GLuint index, GLfloat x, GLfloat y, GLfloat w, GLfloat h)
	{
		glViewport(GLint(x), GLint(y), GLsizei(w), GLsizei(h));
	}

	static void GLAPIENTRY TextureBarrier()
	{
	}

	// Indexed draw-buffer state only exists on desktop GL or via EXT_draw_buffers_indexed
	// on GLES. The renderer only ever addresses index 0, where the plain entry points are
	// exactly equivalent.
	static void GLAPIENTRY ColorMaski(GLuint, GLboolean r, GLboolean g, GLboolean b, GLboolean a)
	{
		glColorMask(r, g, b, a);
	}

	static void GLAPIENTRY Enablei(GLenum cap, GLuint)
	{
		glEnable(cap);
	}

	static void GLAPIENTRY Disablei(GLenum cap, GLuint)
	{
		glDisable(cap);
	}

	static void GLAPIENTRY BlendEquationSeparatei(GLuint, GLenum mode_rgb, GLenum mode_alpha)
	{
		glBlendEquationSeparate(mode_rgb, mode_alpha);
	}

	static void GLAPIENTRY BlendFuncSeparatei(GLuint, GLenum src_rgb, GLenum dst_rgb, GLenum src_alpha, GLenum dst_alpha)
	{
		glBlendFuncSeparate(src_rgb, dst_rgb, src_alpha, dst_alpha);
	}

} // namespace ReplaceGL

namespace Emulate_DSA
{
	template <typename T>
	static __forceinline auto WithBoundTexture(GLuint texture, T&& fn) -> std::invoke_result_t<T>
	{
		using R = std::invoke_result_t<T>;
		GLint previous_active_texture = 0;
		GLint previous_binding = 0;
		glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
		glActiveTexture(GL_TEXTURE0 + 7);
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_binding);
		glBindTexture(GL_TEXTURE_2D, texture);

		if constexpr (std::is_void_v<R>)
		{
			fn();
			glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous_binding));
			glActiveTexture(previous_active_texture);
			return;
		}
		else
		{
			R result = fn();
			glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous_binding));
			glActiveTexture(previous_active_texture);
			return result;
		}
	}

	// Texture entry point
	static void GLAPIENTRY BindTextureUnit(GLuint unit, GLuint texture)
	{
		GLint previous_active_texture = 0;
		glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
		glActiveTexture(GL_TEXTURE0 + unit);
		glBindTexture(GL_TEXTURE_2D, texture);
		glActiveTexture(previous_active_texture);
	}

	static void GLAPIENTRY CreateTexture(GLenum target, GLsizei n, GLuint* textures)
	{
		glGenTextures(1, textures);
	}

	static void GLAPIENTRY TextureStorage(
		GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height)
	{
		WithBoundTexture(texture, [&]() {
			glTexStorage2D(GL_TEXTURE_2D, levels, internalformat, width, height);
		});
	}

	static void GLAPIENTRY TextureSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
		GLsizei height, GLenum format, GLenum type, const void* pixels)
	{
		WithBoundTexture(texture, [&]() {
			glTexSubImage2D(GL_TEXTURE_2D, level, xoffset, yoffset, width, height, format, type, pixels);
		});
	}

	static void GLAPIENTRY CopyTextureSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height)
	{
		WithBoundTexture(texture, [&]() {
			glCopyTexSubImage2D(GL_TEXTURE_2D, level, xoffset, yoffset, x, y, width, height);
		});
	}

	static void GLAPIENTRY CompressedTextureSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset,
		GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void* data)
	{
		WithBoundTexture(texture, [&]() {
			glCompressedTexSubImage2D(GL_TEXTURE_2D, level, xoffset, yoffset, width, height, format, imageSize, data);
		});
	}

	static void GLAPIENTRY GetTexureImage(
		GLuint texture, GLint level, GLenum format, GLenum type, GLsizei bufSize, void* pixels)
	{
		WithBoundTexture(texture, [&]() {
			glGetTexImage(GL_TEXTURE_2D, level, format, type, pixels);
		});
	}

	static void GLAPIENTRY TextureParameteri(GLuint texture, GLenum pname, GLint param)
	{
		WithBoundTexture(texture, [&]() {
			glTexParameteri(GL_TEXTURE_2D, pname, param);
		});
	}

	static void GLAPIENTRY GenerateTextureMipmap(GLuint texture)
	{
		WithBoundTexture(texture, [&]() {
			glGenerateMipmap(GL_TEXTURE_2D);
		});
	}

	// Misc entry point
	static void GLAPIENTRY CreateSamplers(GLsizei n, GLuint* samplers)
	{
		glGenSamplers(n, samplers);
	}

	// Replace function pointer to emulate DSA behavior
	static void Init()
	{
		glBindTextureUnit = BindTextureUnit;
		glCreateTextures = CreateTexture;
		glTextureStorage2D = TextureStorage;
		glTextureSubImage2D = TextureSubImage;
		glCopyTextureSubImage2D = CopyTextureSubImage;
		glCompressedTextureSubImage2D = CompressedTextureSubImage;
		glGetTextureImage = GetTexureImage;
		glTextureParameteri = TextureParameteri;
		glGenerateTextureMipmap = GenerateTextureMipmap;
		glCreateSamplers = CreateSamplers;
	}
} // namespace Emulate_DSA

GSDeviceOGL::GSDeviceOGL() = default;

GSDeviceOGL::~GSDeviceOGL()
{
	pxAssert(!m_gl_context);
}

std::vector<GSAdapterInfo> GSDeviceOGL::GetAdapterInfo()
{
	std::vector<GSAdapterInfo> ret;

	// If OGL is currently active, query the live device directly.
	if (g_gs_device && g_gs_device->GetRenderAPI() == RenderAPI::OpenGL)
	{
		GSAdapterInfo ai;
		const std::string& live_name = static_cast<GSDeviceOGL*>(g_gs_device.get())->m_name;
		ai.name = live_name.empty() ? "OpenGL" : live_name;
		ai.max_texture_size = g_gs_device->GetMaxTextureSize();
		ai.max_upscale_multiplier = GSGetMaxUpscaleMultiplier(ai.max_texture_size);
		ret.emplace_back(std::move(ai));
		return ret;
	}

	static std::optional<GSAdapterInfo> s_cached_adapter;
	if (s_cached_adapter.has_value())
	{
		ret.emplace_back(*s_cached_adapter);
		return ret;
	}

	static bool s_logged_probe_failure = false;

	WindowInfo wi = {};
	wi.type = WindowInfo::Type::Surfaceless;

	Error error;
	std::unique_ptr<GLContext> context = GLContext::Create(wi, &error);
	if (!context)
	{
		if (!s_logged_probe_failure)
		{
			Console.WarningFmt("GL: Failed to query GL_MAX_TEXTURE_SIZE for adapter info: {}", error.GetDescription());
			s_logged_probe_failure = true;
		}
		return ret;
	}

	if (!context->MakeCurrent())
	{
		if (!s_logged_probe_failure)
		{
			Console.Warning("GL: Failed to make temporary context current while querying GL_MAX_TEXTURE_SIZE for adapter info.");
			s_logged_probe_failure = true;
		}
		return ret;
	}

	const ScopedGuard done_current([&context]() { context->DoneCurrent(); });

	GLint max_texture_size = 1024;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);

	GSAdapterInfo ai;
	const GLubyte* renderer_name = glGetString(GL_RENDERER);
	ai.name = renderer_name ? reinterpret_cast<const char*>(renderer_name) : "OpenGL";
	ai.max_texture_size = std::max(static_cast<u32>((max_texture_size > 0) ? max_texture_size : 1024), 1024u);
	ai.max_upscale_multiplier = GSGetMaxUpscaleMultiplier(ai.max_texture_size);
	s_cached_adapter = ai;
	ret.emplace_back(std::move(ai));
	return ret;
}

GSTexture* GSDeviceOGL::CreateSurface(GSTexture::Usage usage, int width, int height, int levels, GSTexture::Format format)
{
	GL_PUSH("Create surface");
	if (format == GSTexture::Format::ColorClip && GSTexture::IsRenderTarget(usage) &&
		m_is_gles && !m_features.rgba16_unorm && !GLAD_GL_EXT_color_buffer_float)
		return nullptr;
	pxAssert(GLAD_GL_ARB_shader_image_load_store || !GSTexture::IsShaderWrite(usage));
	return new GSTextureOGL(usage, width, height, levels, format);
}

RenderAPI GSDeviceOGL::GetRenderAPI() const
{
	return RenderAPI::OpenGL;
}

bool GSDeviceOGL::HasSurface() const
{
	// A zero-extent EGL surface cannot accept default-framebuffer work, so treat it the
	// same as having no surface at all. The Android GS path uses this to decide when to
	// retry the display-window attach after a missed surface callback.
	return HasDrawableSurface();
}

void GSDeviceOGL::SetVSyncMode(GSVSyncMode mode, bool allow_present_throttle)
{
	m_allow_present_throttle = allow_present_throttle;

	if (m_vsync_mode == mode)
		return;

	m_vsync_mode = mode;
	SetSwapInterval();
}

bool GSDeviceOGL::Create(GSVSyncMode vsync_mode, bool allow_present_throttle)
{
	if (!GSDevice::Create(vsync_mode, allow_present_throttle))
		return false;

	// GL is a pain and needs the window super early to create the context.
	if (!AcquireWindow(true))
		return false;

	Error error;
	m_gl_context = GLContext::Create(m_window_info, &error);
	if (!m_gl_context)
	{
		Console.ErrorFmt("GL: Failed to create any context: {}", error.GetDescription());
		return false;
	}

	if (!m_gl_context->MakeCurrent())
	{
		Console.Error("GL: Failed to make context current");
		return false;
	}

	m_is_gles = m_gl_context->IsGLES();

	// Pick up the real surface extent from EGL (it re-queries EGL_WIDTH/HEIGHT on creation).
	// The host-provided size can be stale, and a zero-extent window must never see
	// default-framebuffer work (see HasDrawableSurface).
	m_window_info = m_gl_context->GetWindowInfo();

	if (!CheckFeatures())
		return false;

	// Store adapter name currently in use
	m_name = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

	// Fingerprint the driver so the learned program set is discarded when it changes.
	{
		auto hash_string = [](u64 hash, const char* str) {
			for (; str && *str; str++)
			{
				hash ^= static_cast<u8>(*str);
				hash *= 1099511628211ull;
			}
			return hash;
		};

		m_driver_hash = 1469598103934665603ull;
		m_driver_hash = hash_string(m_driver_hash, reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
		m_driver_hash = hash_string(m_driver_hash, reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
		m_driver_hash = hash_string(m_driver_hash, reinterpret_cast<const char*>(glGetString(GL_VERSION)));
	}

	SetSwapInterval();

	// Render a frame as soon as possible to clear out whatever was previously being displayed.
	if (HasDrawableSurface())
		RenderBlankFrame();

	if (GLAD_GL_KHR_parallel_shader_compile)
		glMaxShaderCompilerThreadsKHR(4);

	if (!GSConfig.DisableShaderCache)
	{
		if (!m_shader_cache.Open())
			Console.Warning("GL: Shader cache failed to open.");
	}
	else
	{
		Console.WriteLn("GL: Not using shader cache.");
	}

#ifdef __ANDROID__
	LoadLearnedTFXPrograms();
#endif

	// because of fbo bindings below...
	GLState::Clear();

	// ****************************************************************
	// Debug helper
	// ****************************************************************
	if (GSConfig.UseDebugDevice)
	{
		if (!m_is_gles)
		{
			glDebugMessageCallback(DebugMessageCallback, nullptr);
			glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, true);
			static constexpr const GLuint ids[] = { 0x20004 };
			glDebugMessageControl(GL_DEBUG_SOURCE_API_ARB, GL_DEBUG_TYPE_OTHER_ARB, GL_DONT_CARE, std::size(ids), ids, false);
		}
		else if (GLAD_GL_KHR_debug)
		{
			glDebugMessageCallbackKHR(DebugMessageCallback, nullptr);
			glDebugMessageControlKHR(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, true);
		}

		// Uncomment synchronous if you want callstacks which match where the error occurred.
		glEnable(GL_DEBUG_OUTPUT);
		//glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS_ARB);
	}

	// WARNING it must be done after the control setup (at least on MESA)
	GL_PUSH("GSDeviceOGL::Create");

	// ****************************************************************
	// Various object
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Various");

		glGenFramebuffers(1, &m_fbo);
		glGenFramebuffers(1, &m_fbo_read);
		glGenFramebuffers(1, &m_fbo_write);

		OMSetFBO(m_fbo);

		// Always read from the first buffer
		glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo_read);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	}

	// ****************************************************************
	// Vertex buffer state
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Vertex Buffer");

		glGenVertexArrays(1, &m_vao);
		IASetVAO(m_vao);

		m_vertex_stream_buffer = GLStreamBuffer::Create(GL_ARRAY_BUFFER, VERTEX_BUFFER_SIZE);
		m_index_stream_buffer = GLStreamBuffer::Create(GL_ELEMENT_ARRAY_BUFFER, INDEX_BUFFER_SIZE);
		m_expand_index_stream_buffer = GLStreamBuffer::Create(GL_ARRAY_BUFFER, INDEX_BUFFER_SIZE);
		m_vertex_push_constants_stream_buffer = GLStreamBuffer::Create(GL_UNIFORM_BUFFER, VERTEX_PUSH_CONSTANT_BUFFER_SIZE);
		m_vertex_uniform_stream_buffer =
			GLStreamBuffer::Create(GL_UNIFORM_BUFFER, VERTEX_UNIFORM_BUFFER_SIZE);
		m_fragment_uniform_stream_buffer =
			GLStreamBuffer::Create(GL_UNIFORM_BUFFER, FRAGMENT_UNIFORM_BUFFER_SIZE);
		glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &m_uniform_buffer_alignment);
		if (!m_vertex_stream_buffer || !m_index_stream_buffer || !m_expand_index_stream_buffer ||
			!m_vertex_uniform_stream_buffer || !m_fragment_uniform_stream_buffer || !m_vertex_push_constants_stream_buffer)
		{
			Host::ReportErrorAsync("GS", "Failed to create vertex/index/uniform streaming buffers");
			return false;
		}

		m_vertex_stream_buffer->Bind();
		m_index_stream_buffer->Bind();

		// Force UBOs to be uploaded on first use.
		std::memset(static_cast<void*>(&m_vs_cb_cache), 0xFF, sizeof(m_vs_cb_cache));
		std::memset(static_cast<void*>(&m_ps_cb_cache), 0xFF, sizeof(m_ps_cb_cache));

		static_assert(sizeof(GSVertexPT1) == sizeof(GSVertex), "wrong GSVertex size");
		for (u32 i = 0; i < 8; i++)
			glEnableVertexAttribArray(i);

		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(GSVertexPT1), (const GLvoid*)(0));
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GSVertexPT1), (const GLvoid*)(16));
		glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(GSVertex), (const GLvoid*)(8));
		glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(GSVertex), (const GLvoid*)(12));
		glVertexAttribIPointer(4, 2, GL_UNSIGNED_SHORT, sizeof(GSVertex), (const GLvoid*)(16));
		glVertexAttribIPointer(5, 1, GL_UNSIGNED_INT, sizeof(GSVertex), (const GLvoid*)(20));
		glVertexAttribIPointer(6, 2, GL_UNSIGNED_SHORT, sizeof(GSVertex), (const GLvoid*)(24));
		glVertexAttribPointer(7, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GSVertex), (const GLvoid*)(28));

		if (m_features.vs_expand)
		{
			glGenVertexArrays(1, &m_expand_vao);
			glBindVertexArray(m_expand_vao);
			IASetVAO(m_expand_vao);

			// Still need the vertex buffer bound, because uploads happen to GL_ARRAY_BUFFER.
			m_vertex_stream_buffer->Bind();

			std::unique_ptr<u8[]> expand_data = std::make_unique<u8[]>(EXPAND_BUFFER_SIZE);
			GenerateExpansionIndexBuffer(expand_data.get());
			glGenBuffers(1, &m_expand_ibo);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_expand_ibo);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, EXPAND_BUFFER_SIZE, expand_data.get(), GL_STATIC_DRAW);
			glBindBufferRange(GL_SHADER_STORAGE_BUFFER, 2, m_vertex_stream_buffer->GetGLBufferId(), 0, VERTEX_BUFFER_SIZE);
		}

		if (m_features.aa1)
		{
			glGenVertexArrays(1, &m_dummy_vao);
			glBindBufferRange(GL_SHADER_STORAGE_BUFFER, g_vs_ib_index, m_expand_index_stream_buffer->GetGLBufferId(), 0, INDEX_BUFFER_SIZE);
		}

		VSSetPushConstants(0, 0, true);
	}

	// ****************************************************************
	// Pre Generate the different sampler object
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Sampler");

		for (u32 key = 0; key < std::size(m_ps_ss); key++)
		{
			m_ps_ss[key] = CreateSampler(PSSamplerSelector(key));
		}
	}

	// these all share the same vertex shader
	const std::optional<std::string> convert_glsl = ReadShaderSource("shaders/opengl/convert.glsl");
	if (!convert_glsl.has_value())
	{
		Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/convert.glsl.");
		return false;
	}

	// ****************************************************************
	// convert
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Convert");

		m_convert.vs = GetShaderSource("vs_main", GL_VERTEX_SHADER, *convert_glsl);

		m_convert.ps.resize(ShaderConvertSelector::NUM_TOTAL_SHADERS);
		for (u32 i = 0; i < ShaderConvertSelector::NUM_TOTAL_SHADERS; i++)
		{
			const ShaderConvertSelector shader = ShaderConvertSelector::Get(i);

			const char* name = shader.EntryPoint();

			std::string macro;
			macro += fmt::format("#define HAS_BILN {}\n", static_cast<int>(shader.Biln()));
			macro += fmt::format("#define HAS_STENCIL_OUTPUT {}\n", static_cast<int>(shader.StencilOutput()));
			macro += fmt::format("#define HAS_INTEGER_OUTPUT {}\n", static_cast<int>(shader.IntegerOutputBpp() != 0));
			macro += fmt::format("#define HAS_DEPTH_OUTPUT {}\n", static_cast<int>(shader.DepthOutput()));
			macro += fmt::format("#define HAS_FLOAT32_INPUT {}\n", static_cast<int>(shader.Float32Input()));
			macro += fmt::format("#define HAS_FLOAT32_OUTPUT {}\n", static_cast<int>(shader.Float32Output()));

			const std::string ps(GetShaderSource(name, GL_FRAGMENT_SHADER, *convert_glsl, macro));

			GLProgram& prog = m_convert.ps[i];

			if (!m_shader_cache.GetProgram(&prog, m_convert.vs, ps))
				return false;

			prog.SetFormattedName("Convert pipeline (%s, mask=%x, depth=%d, biln=%d)",
				shader.Name(), shader.Mask(), static_cast<int>(shader.DepthOutput()),
				static_cast<int>(shader.Biln()));

			if (shader.Shader() == ShaderConvert::RGBA_TO_8I || shader.Shader() == ShaderConvert::RGB5A1_TO_8I)
			{
				prog.RegisterUniform("SBW");
				prog.RegisterUniform("DBW");
				prog.RegisterUniform("PSM");
				prog.RegisterUniform("ScaleFactor");
			}
			else if (shader.Shader() == ShaderConvert::YUV)
			{
				prog.RegisterUniform("EMOD");
			}
			else if (shader.Shader() == ShaderConvert::CLUT_4 || shader.Shader() == ShaderConvert::CLUT_8)
			{
				prog.RegisterUniform("offset");
				prog.RegisterUniform("scale");
			}
			else if (shader.Shader() == ShaderConvert::DOWNSAMPLE_COPY)
			{
				prog.RegisterUniform("ClampMin");
				prog.RegisterUniform("DownsampleFactor");
				prog.RegisterUniform("Weight");
				prog.RegisterUniform("StepMultiplier");
			}
		}

		const PSSamplerSelector point;
		m_convert.pt = GetSamplerID(point);

		PSSamplerSelector bilinear;
		bilinear.biln = true;
		m_convert.ln = GetSamplerID(bilinear);

		m_convert.dss = new GSDepthStencilOGL();
		m_convert.dss_write = new GSDepthStencilOGL();
		m_convert.dss_write->EnableDepth();
		m_convert.dss_write->SetDepth(GL_ALWAYS, true);
	}

	// ****************************************************************
	// present
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Present");

		// these all share the same vertex shader
		const std::optional<std::string> shader = ReadShaderSource("shaders/opengl/present.glsl");
		if (!shader.has_value())
		{
			Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/present.glsl.");
			return false;
		}

		std::string present_vs(GetShaderSource("vs_main", GL_VERTEX_SHADER, *shader));

		for (size_t i = 0; i < std::size(m_present); i++)
		{
			const char* name = ShaderEntryPoint(static_cast<PresentShader>(i));
			const std::string ps(GetShaderSource(name, GL_FRAGMENT_SHADER, *shader));
			if (!m_shader_cache.GetProgram(&m_present[i], present_vs, ps))
				return false;
			m_present[i].SetFormattedName("Present pipe %s", name);

			// This is a bit disgusting, but it saves allocating a UBO when no shaders currently need it.
			m_present[i].RegisterUniform("u_source_rect");
			m_present[i].RegisterUniform("u_target_rect");
			m_present[i].RegisterUniform("u_source_size");
			m_present[i].RegisterUniform("u_target_size");
			m_present[i].RegisterUniform("u_target_resolution");
			m_present[i].RegisterUniform("u_rcp_target_resolution");
			m_present[i].RegisterUniform("u_source_resolution");
			m_present[i].RegisterUniform("u_rcp_source_resolution");
			m_present[i].RegisterUniform("u_time");
		}
	}

	// ****************************************************************
	// merge
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Merge");

		const std::optional<std::string> shader = ReadShaderSource("shaders/opengl/merge.glsl");
		if (!shader.has_value())
		{
			Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/merge.glsl.");
			return false;
		}

		for (size_t i = 0; i < std::size(m_merge_obj.ps); i++)
		{
			const std::string ps(GetShaderSource(fmt::format("ps_main{}", i), GL_FRAGMENT_SHADER, *shader));
			if (!m_shader_cache.GetProgram(&m_merge_obj.ps[i], m_convert.vs, ps))
				return false;
			m_merge_obj.ps[i].SetFormattedName("Merge pipe %zu", i);
			m_merge_obj.ps[i].RegisterUniform("BGColor");
		}
	}

	// ****************************************************************
	// interlace
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Interlace");

		const std::optional<std::string> shader = ReadShaderSource("shaders/opengl/interlace.glsl");
		if (!shader.has_value())
		{
			Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/interlace.glsl.");
			return false;
		}

		for (size_t i = 0; i < std::size(m_interlace.ps); i++)
		{
			const std::string ps(GetShaderSource(fmt::format("ps_main{}", i), GL_FRAGMENT_SHADER, *shader));
			if (!m_shader_cache.GetProgram(&m_interlace.ps[i], m_convert.vs, ps))
				return false;
			m_interlace.ps[i].SetFormattedName("Merge pipe %zu", i);
			m_interlace.ps[i].RegisterUniform("ZrH");
			m_interlace.ps[i].RegisterUniform("FieldPad");
		}
	}

	// ****************************************************************
	// Post processing
	// ****************************************************************
	if (!CompileShadeBoostProgram() || !CompileFXAAProgram())
		return false;

	// Image load store and GLSL 420pack is core in GL4.2, no need to check.
	m_features.cas_sharpening = ((GLAD_GL_VERSION_4_2 && GLAD_GL_ARB_compute_shader) || GLAD_GL_ES_VERSION_3_2) && CreateCASPrograms();

	// ****************************************************************
	// rasterization configuration
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Rasterization");

		glDisable(GL_CULL_FACE);
		glEnable(GL_SCISSOR_TEST);
		if (!m_is_gles)
		{
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
			glDisable(GL_MULTISAMPLE);
		}

		glDisable(GL_DITHER); // Honestly I don't know!
	}

	// ****************************************************************
	// DATE
	// ****************************************************************
	{
		GL_PUSH("GSDeviceOGL::Date");

		m_date.dss = new GSDepthStencilOGL();
		m_date.dss->EnableStencil();
		m_date.dss->SetStencil(GL_ALWAYS, GL_REPLACE);

		for (size_t i = 0; i < std::size(m_date.primid_ps); i++)
		{
			// Desktop GLSL preprocessors treat undefined identifiers in #if expressions as zero,
			// while some GLES drivers reject them and may select the wrong output declaration.
			// PrimID initialization reads RGBA and writes RGBA, so make its conversion contract
			// explicit just like the regular conversion shaders above.
			static constexpr std::string_view primid_macros =
				"#define HAS_BILN 0\n"
				"#define HAS_STENCIL_OUTPUT 0\n"
				"#define HAS_INTEGER_OUTPUT 0\n"
				"#define HAS_DEPTH_OUTPUT 0\n"
				"#define HAS_FLOAT32_INPUT 0\n"
				"#define HAS_FLOAT32_OUTPUT 0\n";
			const std::string ps(GetShaderSource(
				fmt::format("ps_primid_image_init_{}", i),
				GL_FRAGMENT_SHADER, *convert_glsl, primid_macros));
			m_shader_cache.GetProgram(&m_date.primid_ps[i], m_convert.vs, ps);
			m_date.primid_ps[i].SetFormattedName("PrimID Destination Alpha Init %d", i);
		}
	}

	// ****************************************************************
	// Use DX coordinate convention
	// ****************************************************************

	// Keep GS depth in [0, 1] from the vertex shader through the depth buffer.
	// Mapping small GS Z values to [-1, 1] first loses low bits and makes nearby
	// surfaces fight. GLES exposes the same depth convention through EXT. (AI-assisted)
	m_has_clip_control = false;
	const bool can_set_clip_control = m_is_gles ? (GLAD_GL_EXT_clip_control && glClipControlEXT) :
		((GLAD_GL_VERSION_4_5 || GLAD_GL_ARB_clip_control) && glClipControl);
	if (can_set_clip_control)
	{
		if (m_is_gles)
			glClipControlEXT(GL_LOWER_LEFT_EXT, GL_ZERO_TO_ONE_EXT);
		else
			glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);

		GLint depth_mode = GL_NEGATIVE_ONE_TO_ONE;
		glGetIntegerv(GL_CLIP_DEPTH_MODE, &depth_mode);
		m_has_clip_control = (depth_mode == GL_ZERO_TO_ONE);
	}
	if (!m_has_clip_control)
		Console.Warning("GL: Using legacy clip depth; small GS Z values lose precision.");
#if defined(__ANDROID__)
	EMUCOREX_DIAGNOSTIC_LOG_PRINT(ANDROID_LOG_INFO, "EmuCoreX", "OpenGL depth mapping: %s (GLES=%d EXT_clip_control=%d)",
		m_has_clip_control ? "zero-to-one" : "negative-one-to-one", m_is_gles, GLAD_GL_EXT_clip_control);
#endif

	// ****************************************************************
	// HW renderer shader
	// ****************************************************************
	if (!CreateTextureFX())
		return false;

#ifdef __ANDROID__
	WarmupCommonTFXPrograms();
#endif

	// ****************************************************************
	// Pbo Pool allocation
	// ****************************************************************
	if (!m_bugs.buggy_pbo)
	{
		m_texture_upload_buffer = GLStreamBuffer::Create(GL_PIXEL_UNPACK_BUFFER, TEXTURE_UPLOAD_BUFFER_SIZE);
		if (m_texture_upload_buffer)
		{
			// Don't keep it bound, we'll re-bind when we need it.
			// Otherwise non-PBO texture uploads break. Yay for global state.
			m_texture_upload_buffer->Unbind();
		}
		else
		{
			Console.Error("GL: Failed to create texture upload buffer. Using slow path.");
		}
	}

	if (!CreateImGuiProgram())
		return false;

	m_gpu_pipeline_statistics_supported = (GLAD_GL_ARB_pipeline_statistics_query != 0);

	// Basic to ensure structures are correctly packed
	static_assert(sizeof(VSSelector) == 1, "Wrong VSSelector size");
	static_assert(sizeof(PSSelector) == 16, "Wrong PSSelector size");
	static_assert(sizeof(PSSamplerSelector) == 1, "Wrong PSSamplerSelector size");
	static_assert(sizeof(OMDepthStencilSelector) == 1, "Wrong OMDepthStencilSelector size");
	static_assert(sizeof(OMColorMaskSelector) == 1, "Wrong OMColorMaskSelector size");

	return true;
}

void GSDeviceOGL::Destroy()
{
	// Frees GL objects, so it has to run before the context is dropped below.
	DestroyShaderChain();

	GSDevice::Destroy();

	if (m_gl_context)
	{
#ifdef __ANDROID__
		SaveLearnedTFXPrograms();
#endif

		DestroyTimestampQueries();
		DestroyPipelineStatisticsQueries();
		DestroyResources();

		m_gl_context->DoneCurrent();
		m_gl_context.reset();
	}
}

bool GSDeviceOGL::CreateTextureFX()
{
	GL_PUSH("GSDeviceOGL::CreateTextureFX");

	std::optional<std::string> vertex_shader = ReadShaderSource("shaders/opengl/tfx_vgs.glsl");
	std::optional<std::string> fragment_shader = ReadShaderSource("shaders/opengl/tfx_fs.glsl");
	if (!vertex_shader.has_value() || !fragment_shader.has_value())
	{
		Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/tfx_{vgs,fs}.glsl.");
		return false;
	}

	m_shader_tfx_vgs = std::move(*vertex_shader);
	m_shader_tfx_fs = std::move(*fragment_shader);

	// warning 1 sampler by image unit. So you cannot reuse m_ps_ss...
	m_palette_ss = CreateSampler(PSSamplerSelector(0));
	glBindSampler(1, m_palette_ss);

	// Enable all bits for stencil operations. Technically 1 bit is
	// enough but buffer is polluted with noise. Clear will be limited
	// to the mask.
	glStencilMask(0xFF);
	for (u32 key = 0; key < std::size(m_om_dss); key++)
	{
		m_om_dss[key] = CreateDepthStencil(OMDepthStencilSelector(key));
	}

	GLProgram::ResetLastProgram();
	return true;
}

// Startup self-test for a GLES framebuffer-fetch backend (GSDeviceOGL::CheckFeatures).
//
// Whether a fetch spelling orders overlapping primitives of ONE draw used to be decided by extension
// name alone (FbFetchOrdersOverlappingPrims). This measures it: a single glDrawArrays of many fully
// overlapping quads whose fragment shader reads the destination through the selected backend
// (gl_LastFragColorARM, or the EXT `inout` colour output) and writes back what it read plus one.
// Three draws over a cleared target must leave every pixel at clear + quads * draws, because every
// quad has to see the previous quad's write.
//
// Passed: the backend orders overlap. Failed: it does not (the renderer then keeps its per-primitive
// ordering for draws that read the destination). Inconclusive: the measurement itself could not be
// built or ran into a GL error (a shader that will not compile, an incomplete framebuffer); the caller
// keeps the extension-based answer, because a probe that cannot run says nothing about the hardware.
enum class GLFetchOverlapProbeResult { Inconclusive, Passed, Failed };

static GLFetchOverlapProbeResult RunGLFetchOverlapProbe(GSFramebufferFetchBackend backend, const char* backend_name)
{
	constexpr GLsizei size = 64, quads = 64, draws = 3;
	constexpr u8 clear_value[4] = {0, 16, 32, 0};
	static_assert(32 + quads * draws < 256);

	const auto start = std::chrono::steady_clock::now();
	const auto elapsed_ms = [&]() {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	};
	if (backend != GSFramebufferFetchBackend::ARM && backend != GSFramebufferFetchBackend::EXT)
		return GLFetchOverlapProbeResult::Inconclusive;

	while (glGetError() != GL_NO_ERROR)
	{
	}

	// Everything the probe touches is queried here and put back below, so the device's state is as
	// CheckFeatures found it.
	GLint prev_draw_fbo = 0, prev_read_fbo = 0, prev_program = 0, prev_vao = 0, prev_texture = 0, prev_viewport[4] = {};
	GLfloat prev_clear[4] = {};
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw_fbo);
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);
	glGetIntegerv(GL_CURRENT_PROGRAM, &prev_program);
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_texture);
	glGetIntegerv(GL_VIEWPORT, prev_viewport);
	glGetFloatv(GL_COLOR_CLEAR_VALUE, prev_clear);
	const GLboolean was_scissor = glIsEnabled(GL_SCISSOR_TEST), was_blend = glIsEnabled(GL_BLEND),
		was_depth = glIsEnabled(GL_DEPTH_TEST), was_stencil = glIsEnabled(GL_STENCIL_TEST),
		was_dither = glIsEnabled(GL_DITHER);

	GLuint texture = 0, fbo = 0, vao = 0, vs = 0, fs = 0, program = 0;
	const char* failure = nullptr;
	char detail[128] = {};
	bool mismatch = false;

	const auto compile = [&](GLenum type, const std::string& source) -> GLuint {
		const GLuint shader = glCreateShader(type);
		const char* text = source.c_str();
		glShaderSource(shader, 1, &text, nullptr);
		glCompileShader(shader);
		GLint ok = GL_FALSE;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
		if (ok)
			return shader;
		glDeleteShader(shader);
		return 0;
	};

	[&]() {
		const char* version = GLAD_GL_ES_VERSION_3_2 ? "#version 320 es\n" :
		                      GLAD_GL_ES_VERSION_3_1 ? "#version 310 es\n" : "#version 300 es\n";
		const std::string vertex_source = std::string(version) + R"(precision highp float;
const vec2 corners[6] = vec2[6](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
	vec2(-1.0, 1.0), vec2(1.0, -1.0), vec2(1.0, 1.0));
void main() { gl_Position = vec4(corners[gl_VertexID % 6], 0.0, 1.0); }
)";
		std::string fragment_source = version;
		if (backend == GSFramebufferFetchBackend::ARM)
			fragment_source += R"(#extension GL_ARM_shader_framebuffer_fetch : require
precision highp float;
highp vec4 gl_LastFragColorARM;
layout(location = 0) out vec4 o_col0;
void main() { o_col0 = gl_LastFragColorARM + vec4(1.0 / 255.0); }
)";
		else
			fragment_source += R"(#extension GL_EXT_shader_framebuffer_fetch : require
precision highp float;
layout(location = 0) inout vec4 o_col0;
void main() { o_col0 = o_col0 + vec4(1.0 / 255.0); }
)";
		vs = compile(GL_VERTEX_SHADER, vertex_source);
		fs = compile(GL_FRAGMENT_SHADER, fragment_source);
		if (!vs || !fs)
		{
			failure = "shader compile";
			return;
		}
		program = glCreateProgram();
		glAttachShader(program, vs);
		glAttachShader(program, fs);
		glLinkProgram(program);
		GLint linked = GL_FALSE;
		glGetProgramiv(program, GL_LINK_STATUS, &linked);
		if (!linked)
		{
			failure = "program link";
			return;
		}

		glGenTextures(1, &texture);
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		{
			failure = "framebuffer incomplete";
			return;
		}
		glGenVertexArrays(1, &vao);
		glBindVertexArray(vao);

		glViewport(0, 0, size, size);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_BLEND);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_STENCIL_TEST);
		glDisable(GL_DITHER);
		glClearColor(clear_value[0] / 255.0f, clear_value[1] / 255.0f, clear_value[2] / 255.0f, clear_value[3] / 255.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glUseProgram(program);
		for (GLsizei i = 0; i < draws; i++)
			glDrawArrays(GL_TRIANGLES, 0, quads * 6);

		std::vector<u8> pixels(static_cast<size_t>(size) * size * 4);
		glReadPixels(0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
		if (glGetError() != GL_NO_ERROR)
		{
			failure = "GL error";
			return;
		}
		u32 bad = 0;
		u8 first_bad[4] = {};
		for (GLsizei i = 0; i < size * size; i++)
		{
			bool exact = true;
			for (u32 c = 0; c < 4; c++)
				exact &= pixels[static_cast<size_t>(i) * 4 + c] == clear_value[c] + quads * draws;
			if (!exact && bad++ == 0)
				std::memcpy(first_bad, &pixels[static_cast<size_t>(i) * 4], 4);
		}
		if (bad)
		{
			mismatch = true;
			std::snprintf(detail, sizeof(detail), "%u/%d pixels wrong, first %u,%u,%u,%u, expected %u,%u,%u,%u", bad,
				size * size, first_bad[0], first_bad[1], first_bad[2], first_bad[3], clear_value[0] + quads * draws,
				clear_value[1] + quads * draws, clear_value[2] + quads * draws, clear_value[3] + quads * draws);
		}
	}();

	glUseProgram(static_cast<GLuint>(prev_program));
	glBindVertexArray(static_cast<GLuint>(prev_vao));
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prev_draw_fbo));
	glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prev_read_fbo));
	glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_texture));
	glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
	glClearColor(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
	const auto restore = [](GLenum cap, GLboolean on) { on ? glEnable(cap) : glDisable(cap); };
	restore(GL_SCISSOR_TEST, was_scissor);
	restore(GL_BLEND, was_blend);
	restore(GL_DEPTH_TEST, was_depth);
	restore(GL_STENCIL_TEST, was_stencil);
	restore(GL_DITHER, was_dither);
	if (vao)
		glDeleteVertexArrays(1, &vao);
	if (fbo)
		glDeleteFramebuffers(1, &fbo);
	if (texture)
		glDeleteTextures(1, &texture);
	if (program)
		glDeleteProgram(program);
	if (vs)
		glDeleteShader(vs);
	if (fs)
		glDeleteShader(fs);
	while (glGetError() != GL_NO_ERROR)
	{
	}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
	std::fprintf(stderr, "GL_FETCH_OVERLAP_PROBE backend=%s result=%s ms=%.2f %s%s\n", backend_name,
		failure ? "inconclusive" : mismatch ? "failed" : "passed", elapsed_ms(), failure ? failure : "", mismatch ? detail : "");
#endif
	if (failure)
	{
		Console.Warning("GL: fetch overlap self-test (%s) inconclusive: %s in %.2f ms, keeping the extension-based ordering.",
			backend_name, failure, elapsed_ms());
		return GLFetchOverlapProbeResult::Inconclusive;
	}
	if (mismatch)
	{
		Console.Warning("GL: fetch overlap self-test (%s) FAILED: overlapping reads were not ordered (%s) in %.2f ms.",
			backend_name, detail, elapsed_ms());
		return GLFetchOverlapProbeResult::Failed;
	}
	Console.WriteLn("GL: fetch overlap self-test (%s) PASSED in %.2f ms (%dx%d, %d overlapping quads x %d draws).",
		backend_name, elapsed_ms(), size, size, quads, draws);
	return GLFetchOverlapProbeResult::Passed;
}

bool GSDeviceOGL::CheckFeatures()
{
	bool vendor_id_nvidia = false;

	memset(&m_bugs, 0, sizeof(m_bugs));

	const char* vendor = (const char*)glGetString(GL_VENDOR);
	const char* renderer = (const char*)glGetString(GL_RENDERER);
	const char* version = (const char*)glGetString(GL_VERSION);
	const char* vendor_str = vendor ? vendor : "";
	const char* renderer_str = renderer ? renderer : "";
	const char* version_str = version ? version : "";
	m_bugs.rewrite_boolean_negation = IsQualcommProprietaryGLDriver(vendor_str, renderer_str, version_str);
	m_bugs.scalarize_vector_bitwise_and = IsArmOrImaginationProprietaryGLDriver(vendor_str, renderer_str, version_str);
	m_bugs.store_bitwise_negation_in_temporary = m_bugs.scalarize_vector_bitwise_and;
	if (std::strstr(vendor_str, "Advanced Micro Devices") || std::strstr(vendor_str, "ATI Technologies Inc.") ||
		std::strstr(vendor_str, "ATI"))
	{
		Console.WriteLn(Color_StrongRed, "GL: AMD GPU detected.");
	}
	else if (std::strstr(vendor_str, "NVIDIA Corporation"))
	{
		Console.WriteLn(Color_StrongGreen, "GL: NVIDIA GPU detected.");
		vendor_id_nvidia = true;
		m_bugs.broken_blend_coherency = true;
	}
	else if (std::strstr(vendor_str, "Intel"))
	{
		Console.WriteLn(Color_StrongBlue, "GL: Intel GPU detected.");
	}

	SetRuntimeGPUProfile(GpuProfileDetector::Detect(vendor_str, renderer_str));
	SetMediaTekSoC(GpuProfileDetector::DetectMediaTekSoC());
	Console.WriteLn("GL: GPU profile '%s' (renderer: %s%s).",
		GpuProfileDetector::RuntimeProfileToString(GetRuntimeGPUProfile()), renderer_str,
		IsMediaTekSoC() ? ", MediaTek SoC" : "");
	const bool gpu_profile_adreno = IsAdrenoGPUProfile();
	const bool qualcomm_family_gl = IsQualcommFamilyGLDriver(vendor_str, renderer_str, version_str);

	GLint major_gl = 0;
	GLint minor_gl = 0;
	glGetIntegerv(GL_MAJOR_VERSION, &major_gl);
	glGetIntegerv(GL_MINOR_VERSION, &minor_gl);
	// GLContext falls back to an ES 2.0 context when nothing newer can be created. That has no entry
	// points for vertex arrays, samplers or fences, so calling them would jump to a null pointer.
	if (m_is_gles ? !GLAD_GL_ES_VERSION_3_0 : !GLAD_GL_VERSION_3_3)
	{
		Host::ReportErrorAsync(
			"GS", fmt::format(TRANSLATE_FS("GSDeviceOGL", "OpenGL renderer is not supported. Only OpenGL {}.{}\n was found"), major_gl, minor_gl));
		return false;
	}

	// Log core identity information once. The full extension dump is very large on Android,
	// so keep it for explicit debug-device sessions instead of every startup.
	Console.WriteLn(fmt::format("GL_VENDOR: {}", reinterpret_cast<const char*>(glGetString(GL_VENDOR))));
	Console.WriteLn(fmt::format("GL_VERSION: {}", reinterpret_cast<const char*>(glGetString(GL_VERSION))));
	Console.WriteLn(fmt::format("GL_RENDERER: {}", reinterpret_cast<const char*>(glGetString(GL_RENDERER))));
	Console.WriteLn(fmt::format(
		"GL_SHADING_LANGUAGE_VERSION: {}", reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION))));
	if (GSConfig.UseDebugDevice)
	{
		std::string extensions = "GL_EXTENSIONS:";
		GLint num_extensions = 0;
		glGetIntegerv(GL_NUM_EXTENSIONS, &num_extensions);
		for (GLint i = 0; i < num_extensions; i++)
		{
			const char* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, i));
			if (ext)
			{
				extensions += ' ';
				extensions.append(ext);
			}
		}
		DevCon.WriteLn(std::move(extensions));
	}

	if (!m_is_gles && !GLAD_GL_ARB_shading_language_420pack)
	{
		Host::ReportFormattedErrorAsync(
			"GS", "GL_ARB_shading_language_420pack is not supported, this is required for the OpenGL renderer.");
		return false;
	}

	if (!m_is_gles && !GLAD_GL_VERSION_4_3 && !GLAD_GL_ARB_copy_image && !GLAD_GL_EXT_copy_image)
	{
		Host::AddOSDMessage(
			"GL_ARB_copy_image is not supported, copies will be slower.", Host::OSD_ERROR_DURATION);
	}
	if (!m_is_gles && !GLAD_GL_VERSION_4_5 && !GLAD_GL_ARB_clip_control)
	{
		Host::AddOSDMessage(
			"GL_ARB_clip_control is not supported, depth will be less accurate.", Host::OSD_ERROR_DURATION);
	}

	if (!GLAD_GL_ARB_viewport_array)
	{
		glScissorIndexed = ReplaceGL::ScissorIndexed;
		glViewportIndexedf = ReplaceGL::ViewportIndexedf;
		Console.Warning("GL_ARB_viewport_array is not supported! Function pointer will be replaced.");
	}

	if (!GLAD_GL_ARB_texture_barrier)
	{
		glTextureBarrier = ReplaceGL::TextureBarrier;
	}

	// Strict GLES drivers (and some ANGLE configurations) don't export the indexed
	// draw-buffer entry points at all, leaving GLAD with null pointers. Calling one faults
	// with an unresolvable immediate caller (Vitals: DoStretchRect -> Unknown on budget
	// devices), so fall back to the plain equivalents, which are identical for index 0.
	if (!glColorMaski)
	{
		if (GLAD_GL_OES_draw_buffers_indexed && glColorMaskiOES)
			glColorMaski = glColorMaskiOES;
		else if (GLAD_GL_EXT_draw_buffers_indexed && glColorMaskiEXT)
			glColorMaski = glColorMaskiEXT;
		else
			glColorMaski = ReplaceGL::ColorMaski;
	}
	if (!glEnablei)
		glEnablei = ReplaceGL::Enablei;
	if (!glDisablei)
		glDisablei = ReplaceGL::Disablei;
	if (!glBlendEquationSeparatei)
		glBlendEquationSeparatei = ReplaceGL::BlendEquationSeparatei;
	if (!glBlendFuncSeparatei)
		glBlendFuncSeparatei = ReplaceGL::BlendFuncSeparatei;

	if (!GLAD_GL_ARB_direct_state_access)
	{
		Console.Warning("GL_ARB_direct_state_access is not supported, this will reduce performance.");
		Emulate_DSA::Init();
	}

	// Don't use PBOs when we don't have ARB_buffer_storage, orphaning buffers probably ends up worse than just
	// using the normal texture update routines and letting the driver take care of it.
	if (!m_is_gles)
	{
		m_bugs.buggy_pbo = !GLAD_GL_VERSION_4_4 && !GLAD_GL_ARB_buffer_storage && !GLAD_GL_EXT_buffer_storage;
	}
	else
	{
		m_bugs.buggy_pbo = !GLAD_GL_EXT_buffer_storage;
	}
	if (m_bugs.buggy_pbo)
		Console.Warning("GL: Not using PBOs for texture uploads because buffer_storage is unavailable.");

	// Give the user the option to disable PBO usage for downloads.
	// Most drivers seem to be faster with PBO.
	m_disable_download_pbo = Host::GetBoolSettingValue("EmuCore/GS", "DisableGLDownloadPBO", false);
	if (m_disable_download_pbo)
		Console.Warning("GL: Not using PBOs for texture downloads, this may reduce performance.");

	// optional features based on context
	m_features.broken_point_sampler = false;
	m_features.primitive_id = true;

	const bool has_arm_framebuffer_fetch = GLAD_GL_ARM_shader_framebuffer_fetch;
	const bool has_ext_framebuffer_fetch = GLAD_GL_EXT_shader_framebuffer_fetch;
	const bool has_texture_barrier_extension = GLAD_GL_ARB_texture_barrier;
	bool disable_framebuffer_fetch = GSConfig.DisableFramebufferFetch;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
	// Debug experiment knob: take the copy road even where framebuffer fetch is advertised.
	if (std::getenv("EMUCOREX_GS_GL_NO_FETCH"))
		disable_framebuffer_fetch = true;
#endif
	const auto fetch = DecideGLFramebufferFetch(has_arm_framebuffer_fetch, has_ext_framebuffer_fetch,
		false, false, disable_framebuffer_fetch);
	const bool framebuffer_fetch = fetch.enabled;
	if (fetch.veto == GSFramebufferFetchVeto::UserSetting)
	{
		Host::AddOSDMessage(
			"Framebuffer fetch was found but is disabled. This will reduce performance.", Host::OSD_ERROR_DURATION);
	}
	GLboolean arm_mrt = GL_FALSE;
	if (has_arm_framebuffer_fetch)
		glGetBooleanv(GL_FRAGMENT_SHADER_FRAMEBUFFER_FETCH_MRT_ARM, &arm_mrt);
	m_fetch_caps = {fetch.backend, has_ext_framebuffer_fetch,
		GLAD_GL_ARM_shader_framebuffer_fetch_depth_stencil != 0, arm_mrt != GL_FALSE, gpu_profile_adreno,
		m_is_gles && RequiresSingleRGBA8EXTFetch(vendor_str, renderer_str, version_str)};

	m_features.provoking_vertex_last = true;
	m_features.astc_textures = GLAD_GL_KHR_texture_compression_astc_ldr || GLAD_GL_ES_VERSION_3_2;
	m_features.dxt_textures = GLAD_GL_EXT_texture_compression_s3tc;
	m_features.bptc_textures =
		GLAD_GL_VERSION_4_2 || GLAD_GL_ARB_texture_compression_bptc || GLAD_GL_EXT_texture_compression_bptc;
	m_features.prefer_new_textures = m_is_gles;
	m_features.stencil_buffer = true;
	m_features.rgba16_unorm = !m_is_gles || GLAD_GL_EXT_texture_norm16;

	if (GSConfig.OverrideTextureBarriers == 0)
		m_features.texture_barrier = false; // Disable native sampler barriers; coherent colour fetch is independent.
	else if (GSConfig.OverrideTextureBarriers == 1)
		m_features.texture_barrier = has_texture_barrier_extension;
	else
		m_features.texture_barrier = has_texture_barrier_extension;

	m_features.framebuffer_fetch = framebuffer_fetch;
	// Whether the selected fetch backend orders overlapping primitives of one draw: the extension-based
	// answer, demoted (never promoted) by a startup measurement. Only a backend the extensions already call
	// ordered (ARM) is probed: a pass is probabilistic, so it must not upgrade EXT, which stays unordered (only
	// full-barrier draws drop it, see DoRenderHW). A failed ARM backend loses the barrier-free
	// treatment too. The result is cached on disk per GL identity and build.
	bool fetch_orders_overlap = FbFetchOrdersOverlappingPrims(fetch.backend);
	if (fetch_orders_overlap && m_is_gles && fetch.enabled)
	{
		GSCacheFile::Stamp stamp;
		stamp.Add("probe", "gl-fetch-overlap-1");
		stamp.Add("build", GSCacheFile::GetBuildId());
		stamp.Add("vendor", vendor_str);
		stamp.Add("renderer", renderer_str);
		stamp.Add("version", version_str);
		stamp.Add("backend", static_cast<u64>(fetch.backend));
		const std::string probe_path =
			EmuFolders::Cache.empty() ? std::string() : Path::Combine(EmuFolders::Cache, "fetch_overlap_probe_gl.bin");
		std::vector<u8> stored;
		GLFetchOverlapProbeResult result;
		if (!probe_path.empty() &&
			GSCacheFile::ReadFramedFile(probe_path, GSCacheFile::KIND_FETCH_PROBE, stamp, &stored) ==
				GSCacheFile::ReadResult::Ok &&
			stored.size() == 1 && (stored[0] == 1 || stored[0] == 2))
		{
			result = stored[0] == 1 ? GLFetchOverlapProbeResult::Passed : GLFetchOverlapProbeResult::Failed;
			Console.WriteLn("GL: fetch overlap self-test cached %s", stored[0] == 1 ? "PASSED" : "FAILED");
		}
		else
		{
			result = RunGLFetchOverlapProbe(fetch.backend, "ARM");
			if (!probe_path.empty() && result != GLFetchOverlapProbeResult::Inconclusive)
			{
				const u8 value = result == GLFetchOverlapProbeResult::Passed ? 1 : 2;
				GSCacheFile::WriteFramedFile(probe_path, GSCacheFile::KIND_FETCH_PROBE, stamp, &value, 1);
			}
		}
		if (result == GLFetchOverlapProbeResult::Failed)
			fetch_orders_overlap = false;
	}
	m_features.framebuffer_fetch_orders_overlap = fetch_orders_overlap;
	// Framebuffer fetch only reads the current pixel. Sampling another location in an
	// attached texture still needs a snapshot when native texture barriers are unavailable.
	// Same-pixel tex-is-fb draws retain the framebuffer-fetch path in HandleTextureHazards.
	m_features.texture_feedback_requires_copy = !m_features.texture_barrier;
	m_features.dual_source_blend =
		!m_is_gles || GLAD_GL_EXT_blend_func_extended || GLAD_GL_ARB_blend_func_extended;
	// Unsupported ARM formats/MRT and depth reads retain a per-draw copy path.
	DevCon.WriteLn("GL: Mobile GPU caps: profile=%s framebuffer_fetch=%s texture_barrier=%s arm_fetch=%s ext_fetch=%s prefer_new=%s.",
		GpuProfileDetector::RuntimeProfileToString(GetRuntimeGPUProfile()),
		m_features.framebuffer_fetch ? "yes" : "no",
		m_features.texture_barrier ? "yes" : "no",
		has_arm_framebuffer_fetch ? "yes" : "no",
		has_ext_framebuffer_fetch ? "yes" : "no",
		m_features.prefer_new_textures ? "yes" : "no");

	if (!m_features.texture_barrier)
	{
		Host::AddOSDMessage(
			"GL_ARB_texture_barrier is not supported, blending will not be accurate.", Host::OSD_ERROR_DURATION);
	}

	// Without texture barriers on Android GLES, feedback hazards can be missed when a texture is sourced
	// from a region inside an existing render target. Keep inside-target tracking enabled in that case so
	// tex-in-RT draws are treated as target-backed sources instead of plain textures.
	if (ShouldUseOGLInsideTargetFallbackOnGLES(m_is_gles, m_features, GSConfig.UserHacks_TextureInsideRt))
	{
		GSConfig.UserHacks_TextureInsideRt = GSTextureInRtMode::InsideTargets;
	}

	// OpenGL/GLES can emulate barriered feedback via split draws and copy snapshots even when
	// texture_barrier is unavailable. Expose this so GSRendererHW doesn't disable full-barrier
	// paths before the OpenGL fallback in SendHWDraw() gets a chance to handle them.
	m_features.multidraw_fb_copy = !m_features.texture_barrier;
	// OpenGL framebuffer fetch reads the live target directly; without it, only the explicit copy fallback qualifies.
	m_features.cheap_rt_feedback_read = m_features.framebuffer_fetch || m_features.multidraw_fb_copy;

#if defined(__ANDROID__)
	EMUCOREX_DIAGNOSTIC_LOG_PRINT(ANDROID_LOG_INFO, "EmuCoreX",
		"OpenGL GS vendor=%s renderer=%s version=%s profile=%s "
		"armFetch=%d extFetch=%d fbfetch=%d textureBarrier=%d copyFallback=%d dualSrcBlend=%d",
		vendor_str, renderer_str, version_str ? version_str : "Unknown",
		GpuProfileDetector::RuntimeProfileToString(GetRuntimeGPUProfile()),
		has_arm_framebuffer_fetch ? 1 : 0, has_ext_framebuffer_fetch ? 1 : 0,
		m_features.framebuffer_fetch ? 1 : 0, m_features.texture_barrier ? 1 : 0,
		m_features.multidraw_fb_copy ? 1 : 0, m_features.dual_source_blend ? 1 : 0);
#endif

	m_features.test_and_sample_depth = m_features.texture_barrier;
	// Depth-as-RT feedback works from a copied R32 target, so it doesn't need texture barriers.
	// Direct depth uses native barriers, coherent ARM depth fetch, or explicit per-primitive copies.
	m_features.depth_feedback = GetOGLDepthFeedbackSupport(GSConfig.DepthFeedbackMode, qualcomm_family_gl && m_features.framebuffer_fetch);

	GLint max_vertex_ssbos = 0;
	// GLES 3.2 has SSBOs and base-vertex draws in core, without desktop ARB flags. (AI-assisted)
	const bool gles_vertex_expansion = m_is_gles && GLAD_GL_ES_VERSION_3_2;
	if (GLAD_GL_ARB_shader_storage_buffer_object || gles_vertex_expansion)
	{
		glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &max_vertex_ssbos);
		DevCon.WriteLn("GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS: %d", max_vertex_ssbos);
		const bool buggy_vs_expand =
			vendor_id_nvidia && (!GLAD_GL_ARB_bindless_texture && !GLAD_GL_NV_bindless_texture);
		if (buggy_vs_expand)
			Console.Warning("GL: Disabling vertex shader expand due to broken NVIDIA driver.");
		m_features.vs_expand = (!GSConfig.DisableVertexShaderExpand && !buggy_vs_expand && max_vertex_ssbos > 0 &&
								(GLAD_GL_ARB_gpu_shader5 || gles_vertex_expansion));
	}

	m_features.aa1 = GSConfig.HWAA1 && m_features.vs_expand && max_vertex_ssbos >= 2 && m_features.feedback_loops();

	if (!m_features.vs_expand)
		Console.Warning("GL: Vertex expansion is not supported. This will reduce performance.");

	GLint point_range[2] = {};
	glGetIntegerv(GL_ALIASED_POINT_SIZE_RANGE, point_range);
	m_features.point_expand =
		(point_range[0] <= GSConfig.UpscaleMultiplier && point_range[1] >= GSConfig.UpscaleMultiplier);
	m_features.line_expand = false;

#ifdef __ANDROID__
	const bool prefer_vertex_expansion_for_mobile = true;
#else
	const bool prefer_vertex_expansion_for_mobile = m_is_gles;
#endif
	if (prefer_vertex_expansion_for_mobile)
	{
		m_features.point_expand = false;
		m_features.line_expand = false;
	}

	GLint max_texture_size = 1024;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
	m_max_texture_size = std::max(1024u, static_cast<u32>(max_texture_size));

	Console.WriteLn("GL: Using %s for point expansion, %s for line expansion and %s for sprite expansion.",
		m_features.point_expand ? "hardware" : (m_features.vs_expand ? "vertex expanding" : "UNSUPPORTED"),
		m_features.line_expand ? "hardware" : (m_features.vs_expand ? "vertex expanding" : "UNSUPPORTED"),
		m_features.vs_expand ? "vertex expanding" : "CPU");

	if (!GLAD_GL_ARB_conservative_depth)
	{
		Console.Warning("GLAD_GL_ARB_conservative_depth is not supported. This will reduce performance.");
	}

	// Pass the uploaded vertex range to avoid per-offset index scans and caches.
	if (!glDrawRangeElementsBaseVertex)
	{
		if (GLAD_GL_OES_draw_elements_base_vertex && glDrawRangeElementsBaseVertexOES)
			glDrawRangeElementsBaseVertex = glDrawRangeElementsBaseVertexOES;
		else if (GLAD_GL_EXT_draw_elements_base_vertex && glDrawRangeElementsBaseVertexEXT)
			glDrawRangeElementsBaseVertex = glDrawRangeElementsBaseVertexEXT;
	}

	if (m_is_gles)
	{
		if (!glad_glGetQueryObjectui64v && glad_glGetQueryObjectui64vEXT)
			glad_glGetQueryObjectui64v = (PFNGLGETQUERYOBJECTUI64VPROC)glad_glGetQueryObjectui64vEXT;
		if (!glad_glDrawElementsBaseVertex && glad_glDrawElementsBaseVertexOES)
			glad_glDrawElementsBaseVertex = (PFNGLDRAWELEMENTSBASEVERTEXPROC)glad_glDrawElementsBaseVertexOES;
		if (!glad_glDrawElementsBaseVertex && glad_glDrawElementsBaseVertexEXT)
			glad_glDrawElementsBaseVertex = (PFNGLDRAWELEMENTSBASEVERTEXPROC)glad_glDrawElementsBaseVertexEXT;
	}

	return true;
}

void GSDeviceOGL::SetSwapInterval()
{
	if (m_window_info.type == WindowInfo::Type::Surfaceless)
		return;

	// OpenGL does not support mailbox, only effectively FIFO.
	// Fall back to manual throttling in this case.
	m_vsync_mode = (m_vsync_mode == GSVSyncMode::Mailbox) ? GSVSyncMode::FIFO : m_vsync_mode;

	// Window framebuffer has to be bound to call SetSwapInterval.
	const s32 interval = static_cast<s32>(m_vsync_mode == GSVSyncMode::FIFO);
	GLint current_fbo = 0;
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &current_fbo);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);

	if (!m_gl_context->SetSwapInterval(interval))
		WARNING_LOG("GL: Failed to set swap interval to {}", interval);

	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, current_fbo);
}

void GSDeviceOGL::DestroyResources()
{
	m_shader_cache.Close();

	if (m_palette_ss != 0)
		glDeleteSamplers(1, &m_palette_ss);

	m_last_tfx_program = nullptr;
	m_programs.clear();

	for (GSDepthStencilOGL* ds : m_om_dss)
		delete ds;

	if (m_ps_ss[0] != 0)
		glDeleteSamplers(std::size(m_ps_ss), m_ps_ss);

	m_imgui.ps.Destroy();
	if (m_imgui.vao != 0)
		glDeleteVertexArrays(1, &m_imgui.vao);

	m_cas.upscale_ps.Destroy();
	m_cas.sharpen_ps.Destroy();

	m_shadeboost.ps.Destroy();

	for (GLProgram& prog : m_date.primid_ps)
		prog.Destroy();
	delete m_date.dss;

	m_fxaa.ps.Destroy();

	for (GLProgram& prog : m_present)
		prog.Destroy();

	for (auto& prog : m_convert.ps)
		prog.Destroy();

	delete m_convert.dss;
	delete m_convert.dss_write;

	for (GLProgram& prog : m_interlace.ps)
		prog.Destroy();

	for (GLProgram& prog : m_merge_obj.ps)
		prog.Destroy();

	m_fragment_uniform_stream_buffer.reset();
	m_vertex_uniform_stream_buffer.reset();

	glBindVertexArray(0);
	if (m_expand_vao != 0)
		glDeleteVertexArrays(1, &m_expand_vao);
	if (m_vao != 0)
		glDeleteVertexArrays(1, &m_vao);

	m_index_stream_buffer.reset();
	m_expand_index_stream_buffer.reset();
	m_vertex_push_constants_stream_buffer.reset();
	if (m_dummy_vao != 0)
		glDeleteVertexArrays(1, &m_dummy_vao);
	m_vertex_stream_buffer.reset();
	m_texture_upload_buffer.reset();
	if (m_expand_ibo)
		glDeleteBuffers(1, &m_expand_ibo);

	if (m_fbo != 0)
		glDeleteFramebuffers(1, &m_fbo);
	if (m_fbo_read != 0)
		glDeleteFramebuffers(1, &m_fbo_read);
	if (m_fbo_write != 0)
		glDeleteFramebuffers(1, &m_fbo_write);
}

bool GSDeviceOGL::UpdateWindow()
{
	pxAssert(m_gl_context);

	DestroySurface();

	if (!AcquireWindow(false))
		return false;

	if (!m_gl_context->ChangeSurface(m_window_info))
	{
		Console.Error("GL: Failed to change surface");
		return false;
	}

	m_window_info = m_gl_context->GetWindowInfo();

	if (HasDrawableSurface())
	{
		// reset vsync rate, since it (usually) gets lost
		SetSwapInterval();
		RenderBlankFrame();
	}

	return true;
}

void GSDeviceOGL::ResizeWindow(u32 new_window_width, u32 new_window_height, float new_window_scale)
{
	m_window_info.surface_scale = new_window_scale;
	if (m_window_info.type == WindowInfo::Type::Surfaceless ||
		(m_window_info.surface_width == new_window_width &&
			m_window_info.surface_height == new_window_height))
	{
		return;
	}

	m_gl_context->ResizeSurface(new_window_width, new_window_height);
	m_window_info = m_gl_context->GetWindowInfo();
}

bool GSDeviceOGL::SupportsExclusiveFullscreen() const
{
	return false;
}

void GSDeviceOGL::DestroySurface()
{
	m_window_info = {};
	if (!m_gl_context->ChangeSurface(m_window_info))
		Console.Error("GL: Failed to switch to surfaceless");
}

std::string GSDeviceOGL::GetDriverInfo() const
{
	const char* gl_vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
	const char* gl_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
	const char* gl_version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	const char* gl_shading_language_version = reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
	return fmt::format(
		"OpenGL Context:\n{}\n{} {}\nGLSL: {}", gl_version, gl_vendor, gl_renderer, gl_shading_language_version);
}

bool GSDeviceOGL::HasDrawableSurface() const
{
	return m_window_info.type != WindowInfo::Type::Surfaceless && m_window_info.surface_width > 0 &&
	       m_window_info.surface_height > 0;
}

GSDevice::PresentResult GSDeviceOGL::BeginPresent(bool frame_skip)
{
	FlushDeferredDraws();
	if (frame_skip)
		return PresentResult::FrameSkipped;

	if (!HasDrawableSurface())
	{
#ifdef __ANDROID__
		// This is the silent black-screen state: emulation runs, but no frame can be
		// presented and nothing else logs why. Rate-limit so a wedged surface does not
		// spam logcat; the Android GS path retries the window attach while this persists.
		const u64 now = GetCPUTicks();
		if (m_last_skip_present_log_time == 0 ||
			(now - m_last_skip_present_log_time) >= GetTickFrequency())
		{
			m_last_skip_present_log_time = now;
			Console.Warning("GL: Skipping present, no drawable surface (type=%u %ux%u)",
				static_cast<u32>(m_window_info.type), m_window_info.surface_width,
				m_window_info.surface_height);
		}
#endif
		return PresentResult::FrameSkipped;
	}

	// Get the pipeline statistics for this frame before postprocessing.
	if (m_gpu_pipeline_statistics_enabled)
		PopPipelineStatisticsQuery();

	OMSetFBO(0);
	OMSetColorMaskState();

	glDisable(GL_SCISSOR_TEST);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glEnable(GL_SCISSOR_TEST);

	const GSVector2i size = GetWindowSize();
	SetViewport(size);
	SetScissor(GSVector4i::loadh(size));

	return PresentResult::OK;
}

void GSDeviceOGL::EndPresent()
{
	FlushDeferredDraws();
#ifndef __ANDROID__
	RenderImGui();
#endif

	if (m_gpu_timing_enabled)
		PopTimestampQuery();

	m_gl_context->SwapBuffers();

	if (m_gpu_timing_enabled)
		KickTimestampQuery();

	if (m_gpu_pipeline_statistics_enabled)
		KickPipelineStatisticsQuery();
}

void GSDeviceOGL::CreateTimestampQueries()
{
	glGenQueries(static_cast<u32>(m_timestamp_queries.size()), m_timestamp_queries.data());
	KickTimestampQuery();
}

void GSDeviceOGL::DestroyTimestampQueries()
{
	if (m_timestamp_queries[0] == 0)
		return;

	if (m_timestamp_query_started)
		glEndQuery(GL_TIME_ELAPSED);

	glDeleteQueries(static_cast<u32>(m_timestamp_queries.size()), m_timestamp_queries.data());
	m_timestamp_queries.fill(0);
	m_read_timestamp_query = 0;
	m_write_timestamp_query = 0;
	m_waiting_timestamp_queries = 0;
	m_timestamp_query_started = false;
}

void GSDeviceOGL::PopTimestampQuery()
{
	while (m_waiting_timestamp_queries > 0)
	{
		GLint available = 0;
		glGetQueryObjectiv(m_timestamp_queries[m_read_timestamp_query], GL_QUERY_RESULT_AVAILABLE, &available);

		if (!available)
			break;

		u64 result = 0;
		glGetQueryObjectui64v(m_timestamp_queries[m_read_timestamp_query], GL_QUERY_RESULT, &result);
		m_accumulated_gpu_time += static_cast<float>(static_cast<double>(result) / 1000000.0);
		m_read_timestamp_query = (m_read_timestamp_query + 1) % NUM_TIMESTAMP_QUERIES;
		m_waiting_timestamp_queries--;
	}

	if (m_timestamp_query_started)
	{
		glEndQuery(GL_TIME_ELAPSED);

		m_write_timestamp_query = (m_write_timestamp_query + 1) % NUM_TIMESTAMP_QUERIES;
		m_timestamp_query_started = false;
		m_waiting_timestamp_queries++;
	}
}

void GSDeviceOGL::KickTimestampQuery()
{
	if (m_timestamp_query_started || m_waiting_timestamp_queries == NUM_TIMESTAMP_QUERIES)
		return;

	glBeginQuery(GL_TIME_ELAPSED, m_timestamp_queries[m_write_timestamp_query]);
	m_timestamp_query_started = true;
}

bool GSDeviceOGL::SetGPUTimingEnabled(bool enabled)
{
	// On GLES, glGetQueryObjectiv (signed) is NOT part of the core spec — only glGetQueryObjectuiv is.
	// Even if GL_EXT_disjoint_timer_query is present and glGetQueryObjectui64v is loaded,
	// calling glGetQueryObjectiv in PopTimestampQuery will crash with a null pointer dereference.
	// Guard against all three functions being present before enabling GPU timing.
	if (enabled && (!GLAD_GL_EXT_disjoint_timer_query || !glad_glGetQueryObjectiv || !glad_glGetQueryObjectui64v))
		return false;

	if (m_gpu_timing_enabled == enabled)
		return true;

	m_gpu_timing_enabled = enabled;
	if (m_gpu_timing_enabled)
		CreateTimestampQueries();
	else
		DestroyTimestampQueries();

	return true;
}

float GSDeviceOGL::GetAndResetAccumulatedGPUTime()
{
	const float value = m_accumulated_gpu_time;
	m_accumulated_gpu_time = 0.0f;
	return value;
}

void GSDeviceOGL::PopPipelineStatisticsQuery()
{
	while (m_waiting_pipeline_statistics_queries > 0)
	{
		GLint available[2] = {};
		glGetQueryObjectiv(m_pipeline_statistics_queries[m_read_pipeline_statistics_query][0], GL_QUERY_RESULT_AVAILABLE, &available[0]);
		glGetQueryObjectiv(m_pipeline_statistics_queries[m_read_pipeline_statistics_query][1], GL_QUERY_RESULT_AVAILABLE, &available[1]);

		if (!(available[0] && available[1]))
			break;

		GPUPipelineStatistics stats = {};
		glGetQueryObjectui64v(m_pipeline_statistics_queries[m_read_pipeline_statistics_query][0], GL_QUERY_RESULT, &stats.vs_invocations);
		glGetQueryObjectui64v(m_pipeline_statistics_queries[m_read_pipeline_statistics_query][1], GL_QUERY_RESULT, &stats.ps_invocations);
		m_accumulated_gpu_pipeline_statistics.vs_invocations += stats.vs_invocations;
		m_accumulated_gpu_pipeline_statistics.ps_invocations += stats.ps_invocations;
		m_read_pipeline_statistics_query = (m_read_pipeline_statistics_query + 1) % NUM_PIPELINE_STATISTICS_QUERIES;
		m_waiting_pipeline_statistics_queries--;
	}

	if (m_pipeline_statistics_query_started)
	{
		glEndQuery(GL_VERTEX_SHADER_INVOCATIONS_ARB);
		glEndQuery(GL_FRAGMENT_SHADER_INVOCATIONS_ARB);

		m_write_pipeline_statistics_query = (m_write_pipeline_statistics_query + 1) % NUM_TIMESTAMP_QUERIES;
		m_pipeline_statistics_query_started = false;
		m_waiting_pipeline_statistics_queries++;
	}
}

void GSDeviceOGL::KickPipelineStatisticsQuery()
{
	if (m_pipeline_statistics_query_started || m_waiting_pipeline_statistics_queries == NUM_PIPELINE_STATISTICS_QUERIES)
		return;

	glBeginQuery(GL_VERTEX_SHADER_INVOCATIONS_ARB, m_pipeline_statistics_queries[m_write_pipeline_statistics_query][0]);
	glBeginQuery(GL_FRAGMENT_SHADER_INVOCATIONS_ARB, m_pipeline_statistics_queries[m_write_pipeline_statistics_query][1]);
	m_pipeline_statistics_query_started = true;
}

void GSDeviceOGL::CreatePipelineStatisticsQueries()
{
	for (int i = 0; i < NUM_PIPELINE_STATISTICS_QUERIES; i++)
	{
		glGenQueries(2, m_pipeline_statistics_queries[i].data());
	}
	KickPipelineStatisticsQuery();
}

void GSDeviceOGL::DestroyPipelineStatisticsQueries()
{
	if (m_pipeline_statistics_queries[0][0] == 0)
		return;

	if (m_pipeline_statistics_query_started)
	{
		glEndQuery(GL_VERTEX_SHADER_INVOCATIONS_ARB);
		glEndQuery(GL_FRAGMENT_SHADER_INVOCATIONS_ARB);
	}

	for (size_t i = 0; i < m_pipeline_statistics_queries.size(); i++)
	{
		glDeleteQueries(2, m_pipeline_statistics_queries[i].data());
		m_pipeline_statistics_queries[i].fill(0);
	}
	m_read_pipeline_statistics_query = 0;
	m_write_pipeline_statistics_query = 0;
	m_waiting_pipeline_statistics_queries = 0;
	m_pipeline_statistics_query_started = false;
}

GPUPipelineStatistics GSDeviceOGL::GetAndResetAccumulatedGPUPipelineStatistics()
{
	GPUPipelineStatistics stats = m_accumulated_gpu_pipeline_statistics;
	m_accumulated_gpu_pipeline_statistics = {};
	return stats;
}

bool GSDeviceOGL::SetGPUPipelineStatisticsEnabled(bool enabled)
{
	if (m_gpu_pipeline_statistics_enabled == enabled)
		return true;

	m_gpu_pipeline_statistics_enabled = enabled && m_gpu_pipeline_statistics_supported;

	if (m_gpu_pipeline_statistics_enabled)
		CreatePipelineStatisticsQueries();
	else
		DestroyPipelineStatisticsQueries();

	return (enabled == m_gpu_pipeline_statistics_enabled);
}

void GSDeviceOGL::DrawPrimitive()
{
	g_perfmon.Put(GSPerfMon::DrawCalls, 1);
	glDrawArrays(m_draw_topology, m_vertex.start, m_vertex.count);
}

// Indices are relative to base_vertex and lie in the uploaded vertex span.
static void DrawElementsInRange(GLenum mode, u32 vertex_count, GLsizei count, const void* indices, GLint base_vertex)
{
	if (glDrawRangeElementsBaseVertex && vertex_count > 0)
		glDrawRangeElementsBaseVertex(mode, 0, vertex_count - 1, count, GL_UNSIGNED_SHORT, indices, base_vertex);
	else
		glDrawElementsBaseVertex(mode, count, GL_UNSIGNED_SHORT, indices, base_vertex);
}

void GSDeviceOGL::DrawIndexedPrimitive()
{
	g_perfmon.Put(GSPerfMon::DrawCalls, 1);
	DrawElementsInRange(m_draw_topology, m_vertex.count, static_cast<u32>(m_index.count),
		reinterpret_cast<void*>(static_cast<u32>(m_index.start) * sizeof(u16)), static_cast<GLint>(m_vertex.start));
}

void GSDeviceOGL::DrawIndexedPrimitive(int offset, int count)
{
	//ASSERT(offset + count <= (int)m_index.count);

	g_perfmon.Put(GSPerfMon::DrawCalls, 1);
	DrawElementsInRange(m_draw_topology, m_vertex.count, count,
		reinterpret_cast<void*>((static_cast<u32>(m_index.start) + static_cast<u32>(offset)) * sizeof(u16)),
		static_cast<GLint>(m_vertex.start));
}

void GSDeviceOGL::CommitClear(GSTexture* t, bool use_write_fbo)
{
	GSTextureOGL* T = static_cast<GSTextureOGL*>(t);
	if (!T->IsRenderTargetOrDepthStencil() || T->GetState() == GSTexture::State::Dirty)
		return;

	// Usage is a bitmask: feedback/shader-write targets still need their
	// render-target or depth attachment when clearing through the scratch FBO.
	const bool is_render_target = t->IsRenderTarget();
	const bool is_depth_stencil = t->IsDepthStencil();

	// Clearing an MRT attachment through color slot 0 would replace the active RT.
	use_write_fbo |= (GLState::ds_as_rt != nullptr);
	if (use_write_fbo)
	{
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_fbo_write);
		glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
			is_render_target ? static_cast<GSTextureOGL*>(t)->GetID() : 0, 0);
		glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
			GL_TEXTURE_2D, is_depth_stencil ? static_cast<GSTextureOGL*>(t)->GetID() : 0, 0);
	}
	else
	{
		OMSetFBO(m_fbo);
		if (T->IsDepthStencil())
		{
			if (GLState::rt && GLState::rt->GetSize() != T->GetSize())
				OMAttachRt(nullptr);
			OMAttachDs(T);
		}
		else
		{
			if (GLState::ds && GLState::ds->GetSize() != T->GetSize())
				OMAttachDs(nullptr);
			OMAttachRt(T);
		}
	}

	if (T->GetState() == GSTexture::State::Invalidated)
	{
		if (GLAD_GL_VERSION_4_3 || GLAD_GL_ES_VERSION_3_0)
		{
			if (T->IsDepthStencil())
			{
				const GLenum attachments[] = {GL_DEPTH_STENCIL_ATTACHMENT};
				glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, std::size(attachments), attachments);
			}
			else
			{
				const GLenum attachments[] = {GL_COLOR_ATTACHMENT0};
				glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, std::size(attachments), attachments);
			}
		}
	}
	else
	{
		glDisable(GL_SCISSOR_TEST);

		if (T->IsDepthStencil())
		{
			const float d = T->GetClearDepth();
			if (GLState::depth_mask)
			{
				glClearBufferfv(GL_DEPTH, 0, &d);
			}
			else
			{
				GLState::depth_mask = true;
				glDepthMask(true);
				glClearBufferfv(GL_DEPTH, 0, &d);
				GLState::depth_mask = false;
				glDepthMask(false);
			}
		}
		else
		{
			const u32 old_color_mask = GLState::wrgba;
			OMSetColorMaskState();

			const GSVector4 c_unorm = T->GetClearForFormat();

			if (T->IsIntegerFormat())
			{
				if (T->IsUnsignedFormat())
					glClearBufferuiv(GL_COLOR, 0, c_unorm.U32);
				else
					glClearBufferiv(GL_COLOR, 0, c_unorm.I32);
			}
			else
			{
				glClearBufferfv(GL_COLOR, 0, c_unorm.v);
			}

			OMSetColorMaskState(OMColorMaskSelector(old_color_mask));
		}

		glEnable(GL_SCISSOR_TEST);
	}

	T->SetState(GSTexture::State::Dirty);

	if (use_write_fbo)
	{
		glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,
			is_render_target ? GL_COLOR_ATTACHMENT0 : GL_DEPTH_STENCIL_ATTACHMENT,
			GL_TEXTURE_2D, 0, 0);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLState::fbo);
	}
}

std::unique_ptr<GSDownloadTexture> GSDeviceOGL::CreateDownloadTexture(u32 width, u32 height, GSTexture::Format format)
{
	return GSDownloadTextureOGL::Create(width, height, format);
}

GLuint GSDeviceOGL::CreateSampler(PSSamplerSelector sel)
{
	GL_PUSH("Create Sampler");

	GLuint sampler;
	glCreateSamplers(1, &sampler);

	glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, sel.IsMagFilterLinear() ? GL_LINEAR : GL_NEAREST);
	if (!sel.UseMipmapFiltering())
	{
		glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, sel.IsMinFilterLinear() ? GL_LINEAR : GL_NEAREST);
	}
	else
	{
		if (sel.IsMipFilterLinear())
			glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, sel.IsMinFilterLinear() ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR);
		else
			glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, sel.IsMinFilterLinear() ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST);
	}

	glSamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, -1000.0f);
	glSamplerParameterf(sampler, GL_TEXTURE_MAX_LOD, sel.lodclamp ? 0.25f : 1000.0f);

	if (sel.tau)
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_REPEAT);
	else
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	if (sel.tav)
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_REPEAT);
	else
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

	const int anisotropy = GSConfig.MaxAnisotropy;
	if (anisotropy > 1 && sel.aniso)
	{
		if (GLAD_GL_ARB_texture_filter_anisotropic)
			glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY, static_cast<float>(anisotropy));
		else if (GLAD_GL_EXT_texture_filter_anisotropic)
			glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT, static_cast<float>(anisotropy));
	}

	return sampler;
}

GLuint GSDeviceOGL::GetSamplerID(PSSamplerSelector ssel)
{
	return m_ps_ss[ssel.key];
}

GSDepthStencilOGL* GSDeviceOGL::CreateDepthStencil(OMDepthStencilSelector dssel)
{
	GSDepthStencilOGL* dss = new GSDepthStencilOGL();

	if (dssel.date)
	{
		dss->EnableStencil();
		if (dssel.date_one)
			dss->SetStencil(GL_EQUAL, GL_ZERO);
		else
			dss->SetStencil(GL_EQUAL, GL_KEEP);
	}

	if (dssel.ztst != ZTST_ALWAYS || dssel.zwe)
	{
		static const GLenum ztst[] =
		{
			GL_NEVER,
			GL_ALWAYS,
			GL_GEQUAL,
			GL_GREATER
		};
		dss->EnableDepth();
		dss->SetDepth(ztst[dssel.ztst], dssel.zwe);
	}

	return dss;
}

GSTexture* GSDeviceOGL::InitPrimDateTexture(GSTexture* rt, const GSVector4i& area, SetDATM datm)
{
	const GSVector2i& rtsize = rt->GetSize();

	GSTexture* tex = CreateRenderTarget(rtsize.x, rtsize.y, GSTexture::Format::PrimID, false);
	if (!tex)
		return nullptr;

	GL_PUSH("PrimID Destination Alpha Clear");
	DoStretchRect(rt, GSVector4(area) / GSVector4(rtsize).xyxy(), tex, GSVector4(area), m_date.primid_ps[static_cast<u8>(datm)], Nearest);
	return tex;
}

std::string GSDeviceOGL::GetShaderSource(const std::string_view entry, GLenum type, const std::string_view glsl_h_code, const std::string_view macro_sel)
{
	std::string src = GenGlslHeader(entry, type, macro_sel);
	src += glsl_h_code;
	return src;
}

std::string GSDeviceOGL::GenGlslHeader(const std::string_view entry, GLenum type, const std::string_view macro)
{
	return GenGlslHeader(entry, type, macro, {static_cast<unsigned char>(m_fetch_caps.preferred)});
}

std::string GSDeviceOGL::GenGlslHeader(const std::string_view entry, GLenum type,
	const std::string_view macro, GLFramebufferFetchPlan fetch, bool dual_source)
{
	std::string header;

	if (m_is_gles)
	{
		if (GLAD_GL_ES_VERSION_3_2)
			header = "#version 320 es\n";
		else if (GLAD_GL_ES_VERSION_3_1)
			header = "#version 310 es\n";
		else
			header = "#version 300 es\n";

		if (dual_source && GLAD_GL_EXT_blend_func_extended)
			header += "#extension GL_EXT_blend_func_extended : require\n";
		if (dual_source && GLAD_GL_ARB_blend_func_extended)
			header += "#extension GL_ARB_blend_func_extended : require\n";
		if (fetch.Color() == GSFramebufferFetchBackend::ARM)
			header += "#extension GL_ARM_shader_framebuffer_fetch : require\n";
		if (fetch.Color() == GSFramebufferFetchBackend::EXT || fetch.Depth() == GLDepthFetch::EXT)
		{
			if (GLAD_GL_EXT_shader_framebuffer_fetch)
				header += "#extension GL_EXT_shader_framebuffer_fetch : require\n";
		}
		if (fetch.Depth() == GLDepthFetch::ARM)
			header += "#extension GL_ARM_shader_framebuffer_fetch_depth_stencil : require\n";

#ifdef __ANDROID__
		// highp is required for correct PS2 GS rendering — mediump causes visual corruption
		header += "precision highp float;\n";
		header += "precision highp int;\n";
		header += "precision highp sampler2D;\n";
		if (GLAD_GL_ES_VERSION_3_1)
			header += "precision highp sampler2DMS;\n";
		if (GLAD_GL_ES_VERSION_3_2)
			header += "precision highp usamplerBuffer;\n";
#else
		header += "precision highp float;\n";
		header += "precision highp int;\n";
		header += "precision highp sampler2D;\n";
		if (GLAD_GL_ES_VERSION_3_1)
			header += "precision highp sampler2DMS;\n";
		if (GLAD_GL_ES_VERSION_3_2)
			header += "precision highp usamplerBuffer;\n";
#endif

		if (!GLAD_GL_EXT_blend_func_extended && !GLAD_GL_ARB_blend_func_extended)
			header += "#define DISABLE_DUAL_SOURCE\n";
	}
	else
	{
		// Intel's GL driver doesn't like the readonly qualifier with 3.3 GLSL.
		if (m_features.vs_expand && GLAD_GL_VERSION_4_3)
		{
			header = "#version 430 core\n";
		}
		else
		{
			header = "#version 330 core\n";
			header += "#extension GL_ARB_shading_language_420pack : require\n";
			if (GLAD_GL_ARB_gpu_shader5)
				header += "#extension GL_ARB_gpu_shader5 : require\n";
			if (m_features.vs_expand)
				header += "#extension GL_ARB_shader_storage_buffer_object: require\n";
		}

		if ((fetch.Color() == GSFramebufferFetchBackend::EXT || fetch.Depth() == GLDepthFetch::EXT) && GLAD_GL_EXT_shader_framebuffer_fetch)
			header += "#extension GL_EXT_shader_framebuffer_fetch : require\n";
		if (GLAD_GL_ARB_shader_draw_parameters)
			header += "#extension GL_ARB_shader_draw_parameters : require\n";
	}

	// Extension directives must precede every real GLSL declaration.
	std::string conservative_depth;
	if (GLAD_GL_VERSION_4_2 || GLAD_GL_ARB_conservative_depth || GLAD_GL_AMD_conservative_depth)
	{
		if (!GLAD_GL_VERSION_4_2 && GLAD_GL_ARB_conservative_depth)
			conservative_depth = "#extension GL_ARB_conservative_depth : enable\n";
		else if (!GLAD_GL_VERSION_4_2 && GLAD_GL_AMD_conservative_depth)
			conservative_depth = "#extension GL_AMD_conservative_depth : enable\n";
		header += "#define PS_HAS_CONSERVATIVE_DEPTH 1\n";
	}
	else
		header += "#define PS_HAS_CONSERVATIVE_DEPTH 0\n";
	if (!conservative_depth.empty())
		header.insert(header.find('\n') + 1, conservative_depth);

	if (fetch.Color() != GSFramebufferFetchBackend::None)
		header += "#define HAS_FRAMEBUFFER_FETCH 1\n";
	else
		header += "#define HAS_FRAMEBUFFER_FETCH 0\n";
	header += fmt::format("#define COLOR_FETCH_BACKEND {}\n", static_cast<unsigned>(fetch.Color()));
	header += fmt::format("#define HAS_DEPTH_RT_FETCH {}\n", fetch.Depth() == GLDepthFetch::EXT ? 1 : 0);
	header += fmt::format("#define HAS_ARM_DEPTH_FETCH {}\n", fetch.Depth() == GLDepthFetch::ARM ? 1 : 0);
	header += fmt::format("#define HAS_EXT_SHADER_FRAMEBUFFER_FETCH {}\n", GLAD_GL_EXT_shader_framebuffer_fetch ? 1 : 0);
	header += fmt::format("#define HAS_ARM_SHADER_FRAMEBUFFER_FETCH {}\n", GLAD_GL_ARM_shader_framebuffer_fetch ? 1 : 0);
	header += fmt::format("#define HAS_EXT_SHADER_PIXEL_LOCAL_STORAGE {}\n", GLAD_GL_EXT_shader_pixel_local_storage ? 1 : 0);
	// Some ARM drivers miscompile vector bitwise AND, and some PowerVR GLSL compilers need the
	// negated result stored in a temporary. Both are cheap and applied to those proprietary
	// drivers only (see IsArmOrImaginationProprietaryGLDriver).
	header += fmt::format("#define DRIVER_SCALARIZE_VECTOR_BITWISE_AND {}\n", m_bugs.scalarize_vector_bitwise_and ? 1 : 0);
	header += fmt::format("#define DRIVER_STORE_BITWISE_NEGATION_IN_TEMPORARY {}\n", m_bugs.store_bitwise_negation_in_temporary ? 1 : 0);
	header += fmt::format("#define DRIVER_REWRITE_BOOLEAN_NEGATION {}\n", m_bugs.rewrite_boolean_negation ? 1 : 0);
	header += R"(
bool gpu_boolean_not(bool value)
{
#if DRIVER_REWRITE_BOOLEAN_NEGATION
	return value == false;
#else
	return !value;
#endif
}

#if DRIVER_SCALARIZE_VECTOR_BITWISE_AND
uvec2 gpu_bitwise_and(uvec2 a, uvec2 b)
{
	return uvec2(a.x & b.x, a.y & b.y);
}

uvec3 gpu_bitwise_and(uvec3 a, uvec3 b)
{
	return uvec3(a.x & b.x, a.y & b.y, a.z & b.z);
}

uvec4 gpu_bitwise_and(uvec4 a, uvec4 b)
{
	return uvec4(a.x & b.x, a.y & b.y, a.z & b.z, a.w & b.w);
}

ivec3 gpu_bitwise_and(ivec3 a, ivec3 b)
{
	return ivec3(a.x & b.x, a.y & b.y, a.z & b.z);
}
#else
#define gpu_bitwise_and(a, b) ((a) & (b))
#endif

#if DRIVER_STORE_BITWISE_NEGATION_IN_TEMPORARY
uvec4 gpu_bitwise_not(uvec4 value)
{
	uvec4 result = ~value;
	return result;
}
#else
#define gpu_bitwise_not(value) (~(value))
#endif
)";


	if (m_has_clip_control)
		header += "#define HAS_CLIP_CONTROL 1\n";
	else
		header += "#define HAS_CLIP_CONTROL 0\n";

	switch (m_features.depth_feedback)
	{
		case GSDevice::DepthFeedbackSupport::None:
			header += "#define DEPTH_FEEDBACK_SUPPORT 0\n"; // None
			static_assert(static_cast<int>(GSDevice::DepthFeedbackSupport::None) == 0);
			break;
		case GSDevice::DepthFeedbackSupport::Depth:
			header += "#define DEPTH_FEEDBACK_SUPPORT 1\n"; // Depth
			static_assert(static_cast<int>(GSDevice::DepthFeedbackSupport::Depth) == 1);
			break;
		case GSDevice::DepthFeedbackSupport::DepthAsRT:
			header += "#define DEPTH_FEEDBACK_SUPPORT 2\n"; // Depth as RT
			static_assert(static_cast<int>(GSDevice::DepthFeedbackSupport::DepthAsRT) == 2);
			break;
		default:
			pxFail("Incorrect depth feedback support."); // Impossible
	}


	// Allow to puts several shader in 1 files
	switch (type)
	{
		case GL_VERTEX_SHADER:
			header += "#define VERTEX_SHADER 1\n";
			break;
		case GL_GEOMETRY_SHADER:
			header += "#define GEOMETRY_SHADER 1\n";
			break;
		case GL_FRAGMENT_SHADER:
			header += "#define FRAGMENT_SHADER 1\n";
			break;
		default:
			pxAssert(0);
	}

	// Don't remove this, the recursive macro breaks some Intel drivers.
	if (entry != "main")
	{
		// Select the entry point ie the main function
		header += "#define ";
		header += entry;
		header += " main\n";
	}

	header += macro;

	return header;
}

std::string GSDeviceOGL::GetVSSource(VSSelector sel)
{
	DevCon.WriteLn("GL: Compiling new vertex shader with selector 0x%" PRIX64, sel.key);

	std::string macro = fmt::format("#define VS_FST {}\n", static_cast<u32>(sel.fst))
		+ fmt::format("#define VS_TME {}\n", static_cast<u32>(sel.tme))
		+ fmt::format("#define VS_IIP {}\n", static_cast<u32>(sel.iip))
		+ fmt::format("#define VS_POINT_SIZE {}\n", static_cast<u32>(sel.point_size))
		+ fmt::format("#define VS_EXPAND {}\n", static_cast<int>(sel.expand));

	std::string src = GenGlslHeader("vs_main", GL_VERTEX_SHADER, macro);
	src += m_shader_tfx_vgs;
	return src;
}

std::string GSDeviceOGL::GetPSSource(const PSSelector& sel)
{
	return GetPSSource(sel, SelectFetchPlan(sel, true,
		m_features.depth_feedback == DepthFeedbackSupport::DepthAsRT && sel.IsFeedbackLoopDepth()));
}

GLFramebufferFetchPlan GSDeviceOGL::SelectFetchPlan(const PSSelector& ps, bool color0_unorm, bool mrt, bool color0_rgba8) const
{
	return DecideGLFramebufferFetchPlan(m_fetch_caps, ps.IsFeedbackLoopRT(), ps.IsFeedbackLoopDepth(),
		m_features.depth_feedback == DepthFeedbackSupport::DepthAsRT, color0_unorm, mrt, color0_rgba8);
}

bool GSDeviceOGL::SupportsFetchPlan(GLFramebufferFetchPlan fetch) const
{
	if ((fetch.key & ~15u) || fetch.Color() > GSFramebufferFetchBackend::EXT || fetch.Depth() > GLDepthFetch::ARM)
		return false;
	if (fetch.Color() != GSFramebufferFetchBackend::None && fetch.Color() != m_fetch_caps.preferred)
		return false;
	if (fetch.Depth() == GLDepthFetch::ARM && (!m_fetch_caps.arm_depth || m_fetch_caps.preferred == GSFramebufferFetchBackend::None))
		return false;
	if (fetch.Depth() == GLDepthFetch::EXT && (!m_fetch_caps.ext || m_fetch_caps.preferred != GSFramebufferFetchBackend::EXT ||
		(m_fetch_caps.adreno && fetch.Color() == GSFramebufferFetchBackend::EXT)))
		return false;
	return true;
}

std::string GSDeviceOGL::GetPSSource(const PSSelector& sel, GLFramebufferFetchPlan fetch)
{
	DevCon.WriteLn("GL: Compiling new pixel shader with selector 0x%016" PRIX64 "_%016" PRIX64, sel.key_hi, sel.key_lo);

	std::string macro = fmt::format("#define PS_FST {}\n", sel.fst)
		+ fmt::format("#define PS_WMS {}\n", sel.wms)
		+ fmt::format("#define PS_WMT {}\n", sel.wmt)
		+ fmt::format("#define PS_ADJS {}\n", sel.adjs)
		+ fmt::format("#define PS_ADJT {}\n", sel.adjt)
		+ fmt::format("#define PS_AEM_FMT {}\n", sel.aem_fmt)
		+ fmt::format("#define PS_PAL_FMT {}\n", sel.pal_fmt)
		+ fmt::format("#define PS_DST_FMT {}\n", sel.dst_fmt)
		+ fmt::format("#define PS_DEPTH_FMT {}\n", sel.depth_fmt)
		+ fmt::format("#define PS_CHANNEL_FETCH {}\n", sel.channel)
		+ fmt::format("#define PS_URBAN_CHAOS_HLE {}\n", sel.urban_chaos_hle)
		+ fmt::format("#define PS_TALES_OF_ABYSS_HLE {}\n", sel.tales_of_abyss_hle)
		+ fmt::format("#define PS_TEX_IS_FB {}\n", sel.tex_is_fb)
		+ fmt::format("#define PS_AEM {}\n", sel.aem)
		+ fmt::format("#define PS_TFX {}\n", sel.tfx)
		+ fmt::format("#define PS_TCC {}\n", sel.tcc)
		+ fmt::format("#define PS_ATST {}\n", static_cast<u32>(sel.atst))
		+ fmt::format("#define PS_AFAIL {}\n", static_cast<u32>(sel.afail))
		+ fmt::format("#define PS_FOG {}\n", sel.fog)
		+ fmt::format("#define PS_BLEND_HW {}\n", sel.blend_hw)
		+ fmt::format("#define PS_A_MASKED {}\n", sel.a_masked)
		+ fmt::format("#define PS_FBA {}\n", sel.fba)
		+ fmt::format("#define PS_LTF {}\n", sel.ltf)
		+ fmt::format("#define PS_POINT_SAMPLER {}\n", sel.point_sampler)
		+ fmt::format("#define PS_AUTOMATIC_LOD {}\n", sel.automatic_lod)
		+ fmt::format("#define PS_MANUAL_LOD {}\n", sel.manual_lod)
		+ fmt::format("#define PS_COLCLIP {}\n", sel.colclip)
		+ fmt::format("#define PS_DATE {}\n", sel.date)
		+ fmt::format("#define PS_TCOFFSETHACK {}\n", sel.tcoffsethack)
		+ fmt::format("#define PS_REGION_RECT {}\n", sel.region_rect)
		+ fmt::format("#define PS_BLEND_A {}\n", sel.blend_a)
		+ fmt::format("#define PS_BLEND_B {}\n", sel.blend_b)
		+ fmt::format("#define PS_BLEND_C {}\n", sel.blend_c)
		+ fmt::format("#define PS_BLEND_D {}\n", sel.blend_d)
		+ fmt::format("#define PS_IIP {}\n", sel.iip)
		+ fmt::format("#define PS_SHUFFLE {}\n", sel.shuffle)
		+ fmt::format("#define PS_SHUFFLE_SAME {}\n", sel.shuffle_same)
		+ fmt::format("#define PS_PROCESS_BA {}\n", sel.process_ba)
		+ fmt::format("#define PS_PROCESS_RG {}\n", sel.process_rg)
		+ fmt::format("#define PS_SHUFFLE_ACROSS {}\n", sel.shuffle_across)
		+ fmt::format("#define PS_READ16_SRC {}\n", sel.real16src)
		+ fmt::format("#define PS_WRITE_RG {}\n", sel.write_rg)
		+ fmt::format("#define PS_FBMASK {}\n", sel.fbmask)
		+ fmt::format("#define PS_QUANTIZE_COLOR {}\n", sel.quantize_color)
		+ fmt::format("#define PS_SUBSTITUTE_ALPHA {}\n", sel.substitute_alpha)
		+ fmt::format("#define PS_BLEND_FACTOR_IN_ALPHA {}\n", sel.blend_factor_in_alpha)
		+ fmt::format("#define PS_COLCLIP_HW {}\n", sel.colclip_hw)
		+ fmt::format("#define PS_RTA_CORRECTION {}\n", sel.rta_correction)
		+ fmt::format("#define PS_RTA_SRC_CORRECTION {}\n", sel.rta_source_correction)
		+ fmt::format("#define PS_REPLACEMENT_ALPHA_SNAP {}\n", sel.replacement_alpha_snap)
		+ fmt::format("#define PS_DITHER {}\n", sel.dither)
		+ fmt::format("#define PS_DITHER_ADJUST {}\n", sel.dither_adjust)
		+ fmt::format("#define PS_ZCLAMP {}\n", sel.zclamp)
		+ fmt::format("#define PS_ZFLOOR {}\n", sel.zfloor)
		+ fmt::format("#define PS_ZWRITE {}\n", sel.zwrite)
		+ fmt::format("#define PS_BLEND_MIX {}\n", sel.blend_mix)
		+ fmt::format("#define PS_ROUND_INV {}\n", sel.round_inv)
		+ fmt::format("#define PS_FIXED_ONE_A {}\n", sel.fixed_one_a)
		+ fmt::format("#define PS_PABE {}\n", sel.pabe)
		+ fmt::format("#define PS_SCANMSK {}\n", sel.scanmsk)
		+ fmt::format("#define PS_NO_COLOR {}\n", sel.no_color)
		+ fmt::format("#define PS_NO_COLOR1 {}\n", sel.no_color1)
		+ fmt::format("#define PS_ZTST {}\n", sel.ztst)
		+ fmt::format("#define PS_COLOR_FEEDBACK {}\n", sel.color_feedback)
		+ fmt::format("#define PS_DEPTH_FEEDBACK {}\n", sel.depth_feedback)
		+ fmt::format("#define PS_AA1 {}\n", static_cast<u32>(sel.aa1))
		+ fmt::format("#define PS_NATIVE_TEXEL_GRID {}\n", sel.native_texel_grid)
		+ fmt::format("#define PS_ABE {}\n", sel.abe)
		+ fmt::format("#define PS_ANISOTROPIC_FILTERING {}\n", sel.sw_aniso)
	;

	std::string src = GenGlslHeader("ps_main", GL_FRAGMENT_SHADER, macro, fetch, !sel.no_color1);
	src += m_shader_tfx_fs;
	return src;
}

// Copy a sub part of texture (same as below but force a conversion)
void GSDeviceOGL::BlitRect(GSTexture* sTex, const GSVector4i& r, const GSVector2i& dsize, bool at_origin, Filter filter)
{
	g_perfmon.Put(GSPerfMon::TextureCopies, 1);

	CommitClear(sTex, true);

	GL_PUSH(fmt::format("CopyRectConv from {}", static_cast<GSTextureOGL*>(sTex)->GetID()).c_str());

	// NOTE: This previously used glCopyTextureSubImage2D(), but this appears to leak memory in
	// the loading screens of Evolution Snowboarding in Intel/NVIDIA drivers.
	glDisable(GL_SCISSOR_TEST);

	const GSVector4 float_r(r);

	GetConvertProgram(ShaderConvert::COPY).Bind();
	OMSetDepthStencilState(m_convert.dss);
	OMSetBlendState();
	OMSetColorMaskState();
	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(filter == Biln ? m_convert.ln : m_convert.pt);
	DrawStretchRect(float_r / (GSVector4(sTex->GetSize()).xyxy()), float_r, dsize);

	glEnable(GL_SCISSOR_TEST);
}

// Copy a sub part of a texture into another
void GSDeviceOGL::CopyRect(GSTexture* sTex, GSTexture* dTex, const GSVector4i& r, u32 destX, u32 destY)
{
	FlushDeferredDraws();
	// Empty rect, abort copy.
	if (r.rempty())
	{
		GL_INS("GL: CopyRect rect empty.");
		return;
	}

	const GLuint& sid = static_cast<GSTextureOGL*>(sTex)->GetID();
	const GLuint& did = static_cast<GSTextureOGL*>(dTex)->GetID();
	const GSVector4i dst_rect(0, 0, dTex->GetWidth(), dTex->GetHeight());
	const bool full_draw_copy = dst_rect.eq(r);

	// Source is cleared, if destination is a render target, we can carry the clear forward.
	if (sTex->GetState() == GSTexture::State::Cleared)
	{
		if (dTex->IsRenderTargetOrDepthStencil() && ProcessClearsBeforeCopy(sTex, dTex, full_draw_copy))
			return;

		// Commit clear for the source texture.
		CommitClear(sTex, false);
	}

	g_perfmon.Put(GSPerfMon::TextureCopies, 1);
	GL_PUSH("CopyRect from %d to %d", sid, did);

	// Commit destination clear if partially overwritten (color only).
	if (dTex->GetState() == GSTexture::State::Cleared && !full_draw_copy)
		CommitClear(dTex, false);

	if ((GLAD_GL_VERSION_4_3 || GLAD_GL_ARB_copy_image) && glCopyImageSubData)
	{
		glCopyImageSubData(sid, GL_TEXTURE_2D, 0, r.x, r.y, 0, did, GL_TEXTURE_2D,
			0, destX, destY, 0, r.width(), r.height(), 1);
	}
	else if (GLAD_GL_EXT_copy_image && glCopyImageSubDataEXT)
	{
		glCopyImageSubDataEXT(sid, GL_TEXTURE_2D, 0, r.x, r.y, 0, did, GL_TEXTURE_2D,
			0, destX, destY, 0, r.width(), r.height(), 1);
	}
	// Keep the established EXT path and depth/stencil behavior. Some GLES contexts
	// expose only core 3.2 or OES copy-image; color copies need not use an FBO there.
	else if (m_is_gles && !sTex->IsDepthStencil() && !dTex->IsDepthStencil() &&
		GLAD_GL_ES_VERSION_3_2 && glCopyImageSubData)
	{
		glCopyImageSubData(sid, GL_TEXTURE_2D, 0, r.x, r.y, 0, did, GL_TEXTURE_2D,
			0, destX, destY, 0, r.width(), r.height(), 1);
	}
	else if (!sTex->IsDepthStencil() && !dTex->IsDepthStencil() &&
		GLAD_GL_OES_copy_image && glCopyImageSubDataOES)
	{
		glCopyImageSubDataOES(sid, GL_TEXTURE_2D, 0, r.x, r.y, 0, did, GL_TEXTURE_2D,
			0, destX, destY, 0, r.width(), r.height(), 1);
	}
	else if (GLAD_GL_NV_copy_image && glCopyImageSubDataNV)
	{
		glCopyImageSubDataNV(sid, GL_TEXTURE_2D, 0, r.x, r.y, 0, did, GL_TEXTURE_2D,
			0, destX, destY, 0, r.width(), r.height(), 1);
	}
	else
	{
		const bool draw_in_depth = sTex->IsDepthStencil();
		const GLenum attachment = draw_in_depth ? GL_DEPTH_STENCIL_ATTACHMENT : GL_COLOR_ATTACHMENT0;

		// Bind attachments.
		glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo_read);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, sid, 0);
		glReadBuffer(draw_in_depth ? GL_NONE : GL_COLOR_ATTACHMENT0);

		// Do copy.
		glCopyTextureSubImage2D(did, 0, destX, destY, r.x, r.y, r.width(), r.height());

		// Unbind attachments.
		if (draw_in_depth)
			glReadBuffer(GL_COLOR_ATTACHMENT0);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, 0, 0);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	}

	dTex->SetState(GSTexture::State::Dirty);
}

void GSDeviceOGL::DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
	ShaderConvertSelector shader, Filter filter)
{
	const u8 mask = shader.Mask();
	shader = shader.SetMask(); // Mask is handled separately from program.
	filter = shader.SupportsBilinear() ? Nearest : filter; // Don't allow HW bilinear if SW bilinear is needed.
	DoStretchRect(sTex, sRect, dTex, dRect, GetConvertProgram(shader), false, OMColorMaskSelector(mask), filter);
}

void GSDeviceOGL::DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
	const GLProgram& ps, Filter filter)
{
	DoStretchRect(sTex, sRect, dTex, dRect, ps, false, OMColorMaskSelector(), filter);
}

void GSDeviceOGL::DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
	const GLProgram& ps, bool alpha_blend, OMColorMaskSelector cms, Filter filter)
{
	CommitClear(sTex, true);

	const bool draw_in_depth = dTex->IsDepthStencil();

	// ************************************
	// Init
	// ************************************

	GL_PUSH("StretchRect from %d to %d", static_cast<GSTextureOGL*>(sTex)->GetID(), static_cast<GSTextureOGL*>(dTex)->GetID());
	if (draw_in_depth)
		OMSetRenderTargets(nullptr, nullptr, dTex);
	else
		OMSetRenderTargets(dTex, nullptr, nullptr);

	ps.Bind();

	// ************************************
	// om
	// ************************************

	if (draw_in_depth)
		OMSetDepthStencilState(m_convert.dss_write);
	else
		OMSetDepthStencilState(m_convert.dss);

	OMSetBlendState(alpha_blend, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD);
	OMSetColorMaskState(cms);

	// ************************************
	// Texture
	// ************************************

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(filter == Biln ? m_convert.ln : m_convert.pt);

	// ************************************
	// Draw
	// ************************************
	DrawStretchRect(sRect, dRect, dTex->GetSize());
}

void GSDeviceOGL::PresentRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, PresentShader shader, float shaderTime, Filter filter)
{
	FlushDeferredDraws();
	CommitClear(sTex, true);

	const GSVector2i ds(dTex ? dTex->GetSize() : GSVector2i(GetWindowWidth(), GetWindowHeight()));
	DisplayConstantBuffer cb;
	cb.SetSource(sRect, sTex->GetSize());
	cb.SetTarget(dRect, ds);
	cb.SetTime(shaderTime);

	GLProgram& prog = m_present[static_cast<int>(shader)];
	prog.Bind();
	prog.Uniform4fv(0, cb.SourceRect.F32);
	prog.Uniform4fv(1, cb.TargetRect.F32);
	prog.Uniform2fv(2, &cb.SourceSize.x);
	prog.Uniform2fv(3, &cb.TargetSize.x);
	prog.Uniform2fv(4, &cb.TargetResolution.x);
	prog.Uniform2fv(5, &cb.RcpTargetResolution.x);
	prog.Uniform2fv(6, &cb.SourceResolution.x);
	prog.Uniform2fv(7, &cb.RcpSourceResolution.x);
	prog.Uniform1f(8, cb.TimeAndPad.x);

	OMSetDepthStencilState(m_convert.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(filter == Biln ? m_convert.ln : m_convert.pt);

	// Flip y axis only when we render in the backbuffer
	// By default everything is render in the wrong order (ie dx).
	// 1/ consistency between several pass rendering (interlace)
	// 2/ in case some GS code expect thing in dx order.
	// Only flipping the backbuffer is transparent (I hope)...
	const GSVector4 flip_sr(sRect.xwzy());
	DrawStretchRect(flip_sr, dRect, ds);
}

void GSDeviceOGL::UpdateCLUTTexture(GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, GSTexture* dTex, u32 dOffset, u32 dSize)
{
	FlushDeferredDraws();
	CommitClear(sTex, false);

	const ShaderConvert shader = (dSize == 16) ? ShaderConvert::CLUT_4 : ShaderConvert::CLUT_8;
	GLProgram& prog = GetConvertProgram(shader);
	prog.Bind();
	prog.Uniform3ui(0, offsetX, offsetY, dOffset);
	prog.Uniform1f(1, sScale);

	OMSetDepthStencilState(m_convert.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();
	OMSetRenderTargets(dTex, nullptr, nullptr);

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(m_convert.pt);

	const GSVector4 dRect(0, 0, dSize, 1);
	DrawStretchRect(GSVector4::zero(), dRect, dTex->GetSize());
}

void GSDeviceOGL::ConvertToIndexedTexture(GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, u32 SBW, u32 SPSM, GSTexture* dTex, u32 DBW, u32 DPSM)
{
	FlushDeferredDraws();
	CommitClear(sTex, false);

	const ShaderConvert shader = ((SPSM & 0xE) == 0) ? ShaderConvert::RGBA_TO_8I : ShaderConvert::RGB5A1_TO_8I;
	GLProgram& prog = GetConvertProgram(shader);
	prog.Bind();
	prog.Uniform1ui(0, SBW);
	prog.Uniform1ui(1, DBW);
	prog.Uniform1ui(2, SPSM);
	prog.Uniform1f(3, sScale);

	OMSetDepthStencilState(m_convert.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();
	OMSetRenderTargets(dTex, nullptr, nullptr);

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(m_convert.pt);

	const GSVector4 dRect(0, 0, dTex->GetWidth(), dTex->GetHeight());
	DrawStretchRect(GSVector4::zero(), dRect, dTex->GetSize());
}

void GSDeviceOGL::FilteredDownsampleTexture(GSTexture* sTex, GSTexture* dTex, u32 downsample_factor, const GSVector2i& clamp_min, const GSVector4& dRect)
{
	FlushDeferredDraws();
	CommitClear(sTex, false);

	constexpr ShaderConvert shader = ShaderConvert::DOWNSAMPLE_COPY;
	GLProgram& prog = GetConvertProgram(shader);
	prog.Bind();
	prog.Uniform2iv(0, clamp_min.v);
	prog.Uniform1i(1, downsample_factor);
	prog.Uniform1f(2, static_cast<float>(downsample_factor * downsample_factor));
	prog.Uniform1f(3, (GSConfig.UserHacks_NativeScaling > GSNativeScaling::Aggressive) ? 2.0f : 1.0f);

	OMSetDepthStencilState(m_convert.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();
	OMSetRenderTargets(dTex, nullptr, nullptr);

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	PSSetSamplerState(m_convert.pt);

	//const GSVector4 dRect = GSVector4(dTex->GetRect());
	DrawStretchRect(GSVector4::zero(), dRect, dTex->GetSize());
}

void GSDeviceOGL::DrawStretchRect(const GSVector4& sRect, const GSVector4& dRect, const GSVector2i& ds)
{
	g_perfmon.Put(GSPerfMon::TextureCopies, 1);

	const float inv_x = 2.0f / ds.x;
	const float inv_y = 2.0f / ds.y;

	const float left = dRect.x * inv_x - 1.0f;
	const float right = dRect.z * inv_x - 1.0f;
	const float top = -1.0f + dRect.y * inv_y;
	const float bottom = -1.0f + dRect.w * inv_y;

	const GSVertexPT1 vertices[] =
	{
		{GSVector4(left  , top   , 0.0f, 0.0f) , GSVector2(sRect.x , sRect.y)} ,
		{GSVector4(right , top   , 0.0f, 0.0f) , GSVector2(sRect.z , sRect.y)} ,
		{GSVector4(left  , bottom, 0.0f, 0.0f) , GSVector2(sRect.x , sRect.w)} ,
		{GSVector4(right , bottom, 0.0f, 0.0f) , GSVector2(sRect.z , sRect.w)} ,
	};

	IASetVAO(m_vao);
	IASetVertexBuffer(vertices, 4);
	IASetPrimitiveTopology(GL_TRIANGLE_STRIP);
	DrawPrimitive();
}

void GSDeviceOGL::DrawMultiStretchRects(
	const MultiStretchRect* rects, u32 num_rects, GSTexture* dTex, ShaderConvertSelector shader)
{
	FlushDeferredDraws();
	shader = shader.SetMask(); // Mask is handled separately from program.

	IASetVAO(m_vao);
	IASetPrimitiveTopology(GL_TRIANGLE_STRIP);
	OMSetDepthStencilState(shader.DepthOutput() ? m_convert.dss_write : m_convert.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();
	if (!dTex->IsDepthStencil())
		OMSetRenderTargets(dTex, nullptr, nullptr);
	else
		OMSetRenderTargets(nullptr, nullptr, dTex);
	GetConvertProgram(shader).Bind();

	const GSVector2 ds(static_cast<float>(dTex->GetWidth()), static_cast<float>(dTex->GetHeight()));
	GSTexture* last_tex = rects[0].src;
	Filter last_filter = rects[0].filter;
	u8 last_wmask = rects[0].wmask.wrgba;

	u32 first = 0;
	u32 count = 1;

	for (u32 i = 1; i < num_rects; i++)
	{
		if (rects[i].src == last_tex && rects[i].filter == last_filter && rects[i].wmask.wrgba == last_wmask)
		{
			count++;
			continue;
		}

		DoMultiStretchRects(rects + first, count, ds);
		last_tex = rects[i].src;
		last_filter = rects[i].filter;
		last_wmask = rects[i].wmask.wrgba;
		first += count;
		count = 1;
	}

	DoMultiStretchRects(rects + first, count, ds);
}

void GSDeviceOGL::DoMultiStretchRects(const MultiStretchRect* rects, u32 num_rects, const GSVector2& ds)
{
	g_perfmon.Put(GSPerfMon::TextureCopies, 1);

	const u32 vertex_reserve_size = num_rects * 4 * sizeof(GSVertexPT1);
	const u32 index_reserve_size = num_rects * 6 * sizeof(u16);
	auto vertex_map = m_vertex_stream_buffer->Map(sizeof(GSVertexPT1), vertex_reserve_size);
	auto index_map = m_index_stream_buffer->Map(sizeof(u16), index_reserve_size);
	m_vertex.start = vertex_map.index_aligned;
	m_index.start = index_map.index_aligned;

	// Don't use primitive restart here, it ends up slower on some drivers.
	GSVertexPT1* verts = reinterpret_cast<GSVertexPT1*>(vertex_map.pointer);
	u16* idx = reinterpret_cast<u16*>(index_map.pointer);
	u32 icount = 0;
	u32 vcount = 0;
	for (u32 i = 0; i < num_rects; i++)
	{
		const GSVector4& sRect = rects[i].src_rect;
		const GSVector4& dRect = rects[i].dst_rect;

		const float inv_x = 2.0f / ds.x;
		const float inv_y = 2.0f / ds.y;

		const float left = dRect.x * inv_x - 1.0f;
		const float right = dRect.z * inv_x - 1.0f;
		const float top = -1.0f + dRect.y * inv_y;
		const float bottom = -1.0f + dRect.w * inv_y;

		const u32 vstart = vcount;
		verts[vcount++] = { GSVector4(left  , top   , 0.0f, 0.0f) , GSVector2(sRect.x , sRect.y) };
		verts[vcount++] = { GSVector4(right , top   , 0.0f, 0.0f) , GSVector2(sRect.z , sRect.y) };
		verts[vcount++] = { GSVector4(left  , bottom, 0.0f, 0.0f) , GSVector2(sRect.x , sRect.w) };
		verts[vcount++] = { GSVector4(right , bottom, 0.0f, 0.0f) , GSVector2(sRect.z , sRect.w) };

		if (i > 0)
			idx[icount++] = vstart;

		idx[icount++] = vstart;
		idx[icount++] = vstart + 1;
		idx[icount++] = vstart + 2;
		idx[icount++] = vstart + 3;
		idx[icount++] = vstart + 3;
	};

	m_vertex.count = vcount;
	m_index.count = icount;
	m_vertex_stream_buffer->Unmap(vcount * sizeof(GSVertexPT1));
	m_index_stream_buffer->Unmap(icount * sizeof(u16));

	PSSetShaderResource(TEXTURE_TEXTURE, rects[0].src);
	PSSetSamplerState(rects[0].filter == Biln ? m_convert.ln : m_convert.pt);
	OMSetColorMaskState(rects[0].wmask);
	DrawIndexedPrimitive();
}

void GSDeviceOGL::DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const GSRegPMODE& PMODE, const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter)
{
	DoMerge(sTex, sRect, dTex, dRect, nullptr, PMODE, EXTBUF, c, filter);
}

void GSDeviceOGL::DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const MergeTopBand* top_band, const GSRegPMODE& PMODE, const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter)
{
	GL_PUSH("DoMerge");

	const GSVector4 full_r(0.0f, 0.0f, 1.0f, 1.0f);
	const bool feedback_write_2 = PMODE.EN2 && sTex[2] != nullptr && EXTBUF.FBIN == 1;
	const bool feedback_write_1 = PMODE.EN1 && sTex[2] != nullptr && EXTBUF.FBIN == 0;
	const bool feedback_write_2_but_blend_bg = feedback_write_2 && PMODE.SLBG == 1;

	// Merge the 2 source textures (sTex[0],sTex[1]). Final results go to dTex. Feedback write will go to sTex[2].
	// If either 2nd output is disabled or SLBG is 1, a background color will be used.
	// Note: background color is also used when outside of the unit rectangle area
	OMSetColorMaskState();
	ClearRenderTarget(dTex, c);

	if (sTex[1] && (PMODE.SLBG == 0 || feedback_write_2_but_blend_bg))
	{
		// 2nd output is enabled and selected. Copy it to destination so we can blend it with 1st output
		// Note: value outside of dRect must contains the background color (c)
		StretchRect(sTex[1], sRect[1], dTex, PMODE.SLBG ? dRect[2] : dRect[1], ShaderConvert::COPY, filter);
		if (top_band && top_band[1].enabled)
			StretchRect(sTex[1], top_band[1].src, dTex, top_band[1].dst, ShaderConvert::COPY, filter);
	}

	// Upload constant to select YUV algo
	if (feedback_write_2 || feedback_write_1)
	{
		// Write result to feedback loop
		GetConvertProgram(ShaderConvert::YUV).Bind();
		GetConvertProgram(ShaderConvert::YUV).Uniform2i(0, EXTBUF.EMODA, EXTBUF.EMODC);
	}

	// Save 2nd output
	if (feedback_write_2)
		StretchRect(dTex, full_r, sTex[2], dRect[2], ShaderConvert::YUV, filter);

	// Restore background color to process the normal merge
	if (feedback_write_2_but_blend_bg)
		ClearRenderTarget(dTex, c);

	if (sTex[0])
	{
		if (PMODE.AMOD == 1) // Keep the alpha from the 2nd output
			OMSetColorMaskState(OMColorMaskSelector(0x7));

		// 1st output is enabled. It must be blended
		if (PMODE.MMOD == 1)
		{
			// Blend with a constant alpha
			m_merge_obj.ps[1].Bind();
			m_merge_obj.ps[1].Uniform4fv(0, GSVector4::unorm8(c).v);
			DoStretchRect(sTex[0], sRect[0], dTex, dRect[0], m_merge_obj.ps[1], true, OMColorMaskSelector(), filter);
			if (top_band && top_band[0].enabled)
				DoStretchRect(sTex[0], top_band[0].src, dTex, top_band[0].dst, m_merge_obj.ps[1], true, OMColorMaskSelector(), filter);
		}
		else
		{
			// Blend with 2 * input alpha
			DoStretchRect(sTex[0], sRect[0], dTex, dRect[0], m_merge_obj.ps[0], true, OMColorMaskSelector(), filter);
			if (top_band && top_band[0].enabled)
				DoStretchRect(sTex[0], top_band[0].src, dTex, top_band[0].dst, m_merge_obj.ps[0], true, OMColorMaskSelector(), filter);
		}
	}

	if (feedback_write_1)
		StretchRect(dTex, full_r, sTex[2], dRect[2], ShaderConvert::YUV, filter);
}

void GSDeviceOGL::DoInterlace(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, ShaderInterlace shader, Filter filter, const InterlaceConstantBuffer& cb)
{
	OMSetColorMaskState();

	m_interlace.ps[static_cast<int>(shader)].Bind();
	m_interlace.ps[static_cast<int>(shader)].Uniform4fv(0, cb.ZrH.F32);
	m_interlace.ps[static_cast<int>(shader)].Uniform4fv(1, cb.FieldPad.F32);

	DoStretchRect(sTex, sRect, dTex, dRect, m_interlace.ps[static_cast<int>(shader)], filter);
}

bool GSDeviceOGL::CompileFXAAProgram()
{
	const std::string_view fxaa_macro = "#define FXAA_GLSL_130 1\n";
	const std::optional<std::string> shader = ReadShaderSource("shaders/common/fxaa.fx");
	if (!shader.has_value())
	{
		Console.Error("GL: Failed to read fxaa.fs");
		return false;
	}

	const std::string ps(GetShaderSource("main", GL_FRAGMENT_SHADER, shader->c_str(), fxaa_macro));
	std::optional<GLProgram> prog = m_shader_cache.GetProgram(m_convert.vs, ps);
	if (!prog.has_value())
	{
		Console.Error("GL: Failed to compile FXAA fragment shader");
		return false;
	}

	m_fxaa.ps = std::move(prog.value());
	return true;
}

void GSDeviceOGL::DoFXAA(GSTexture* sTex, GSTexture* dTex)
{
	if (!m_fxaa.ps.IsValid())
		return;

	GL_PUSH("DoFxaa");

	OMSetColorMaskState();

	const GSVector2i s = dTex->GetSize();

	const GSVector4 sRect(0, 0, 1, 1);
	const GSVector4 dRect(0, 0, s.x, s.y);

	DoStretchRect(sTex, sRect, dTex, dRect, m_fxaa.ps, Biln);
}

#ifdef ARMSX2_HAS_LIBRASHADER

static void ReportShaderChainError(const char* what, libra_error_t err)
{
	char* msg = nullptr;
	if (libra_error_write(err, &msg) == 0 && msg)
	{
		Console.Error("(GS) librashader GL: %s failed: %s", what, msg);
		libra_error_free_string(&msg);
	}
	else
	{
		Console.Error("(GS) librashader GL: %s failed (errno %d)", what, static_cast<int>(libra_error_errno(err)));
	}
	libra_error_free(&err);
}

// libra_gl_loader_t is a bare C function pointer with no userdata argument, so the context
// has to be reachable without one. Only ever one GL device exists at a time (g_gs_device),
// and the chain is created and run on the GS thread, so a file-static set at create time is
// enough вЂ” no need to thread the device through.
static GLContext* s_shader_chain_gl_context = nullptr;

static const void* ShaderChainGLLoader(const char* name)
{
	return s_shader_chain_gl_context ? s_shader_chain_gl_context->GetProcAddress(name) : nullptr;
}

#endif

void GSDeviceOGL::DestroyShaderChain()
{
#ifdef ARMSX2_HAS_LIBRASHADER
	if (m_shader_chain)
	{
		libra_gl_filter_chain_t chain = static_cast<libra_gl_filter_chain_t>(m_shader_chain);
		libra_gl_filter_chain_free(&chain);
		m_shader_chain = nullptr;
	}
#endif
	m_shader_chain_preset.clear();
	m_shader_chain_failed = false;
	m_shader_frame_count = 0;
	m_shader_param_generation = 0;
}

void GSDeviceOGL::ApplyShaderChainParams()
{
#ifdef ARMSX2_HAS_LIBRASHADER
	// Per-frame fast path: one atomic load. The lock and the copy only happen on the
	// frames where the user actually moved something.
	const u64 generation = GetShaderChainParamGeneration();
	if (generation == m_shader_param_generation)
		return;

	std::vector<std::pair<std::string, float>> params;
	if (GetShaderChainParams(m_shader_chain_preset, &params))
	{
		libra_gl_filter_chain_t chain = static_cast<libra_gl_filter_chain_t>(m_shader_chain);
		for (const auto& [name, value] : params)
		{
			// A preset can be swapped under a stale override set, so an unknown parameter
			// name is a routine miss, not a fault: report nothing and keep going, since
			// the remaining names are still valid.
			if (libra_error_t err = libra_gl_filter_chain_set_param(&chain, name.c_str(), value))
				libra_error_free(&err);
		}
	}

	// Set even when the store held another preset's values or none at all вЂ” otherwise this
	// re-runs the lookup on every frame for as long as the generation stays ahead.
	m_shader_param_generation = generation;
#endif
}

void GSDeviceOGL::RestoreGLStateAfterShaderChain()
{
	// librashader backs up and restores the fixed-function *enables* itself (BLEND,
	// CULL_FACE, DEPTH_TEST, STENCIL_TEST, SCISSOR_TEST, and PRIMITIVE_RESTART /
	// FRAMEBUFFER_SRGB where supported) via an RAII guard, and it never touches the blend
	// func/equation, depth func/mask, stencil func/op, or the scissor box вЂ” so all of those
	// stay in sync with GLState on their own. What it does clobber and leave behind is the
	// bound FBO (documented as "GL_FRAMEBUFFER is bound to 0" on return), VAO, program,
	// texture units, sampler bindings, the viewport and the colour mask.
	//
	// GLState's setters are all early-return-if-unchanged, so a stale cache means the state
	// would never be re-pushed and the next draw would silently render wrong. Rather than
	// invalidate the cache (it has no "unknown" sentinel вЂ” GLState::Clear() asserts defaults,
	// which is only true on a fresh context), push the cached values back into the driver so
	// reality matches the cache again. Same shape as the end of RenderImGui().
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLState::fbo);
	glBindVertexArray(GLState::vao);
	glViewport(0, 0, GLState::viewport.x, GLState::viewport.y);

	const OMColorMaskSelector cms(GLState::wrgba);
	glColorMaski(0, cms.wr, cms.wg, cms.wb, cms.wa);

	// The chain binds a texture and a sampler per pass, starting at unit 0. Only the units
	// GLState tracks matter; anything above them is never sampled by the TFX/utility draws.
	for (u32 i = 0; i < std::size(GLState::tex_unit); i++)
		glBindTextureUnit(i, GLState::tex_unit[i]);

	// Sampler unit 0 is the tracked one. Unit 1 is special: m_palette_ss is bound there once
	// at device creation and is expected to stay put for the device's lifetime (a sampler
	// object can't be shared across image units, hence the dedicated one), so it has to be
	// put back explicitly or every paletted texture silently samples wrong from here on.
	// GSDeviceOGL never binds a sampler to the remaining units and expects them to fall back
	// to the texture's own parameters, so any the chain left behind have to come back off.
	glBindSampler(0, GLState::ps_ss);
	glBindSampler(1, m_palette_ss);
	for (u32 i = 2; i < std::size(GLState::tex_unit); i++)
		glBindSampler(i, 0);

	// The program cache is a file-static in GLProgram rather than part of GLState, and it
	// has a purpose-built invalidator; the next Bind() re-pushes.
	GLProgram::ResetLastProgram();
}

bool GSDeviceOGL::DoApplyShaderChain(GSTexture* sTex, GSTexture* dTex)
{
#ifndef ARMSX2_HAS_LIBRASHADER
	return false;
#else
	// A preset that fails to compile must not be retried every frame вЂ” that would run a
	// full slang compile 60x/sec. Latch the failure until the user picks another preset.
	if (m_shader_chain_failed && m_shader_chain_preset == GSConfig.ShaderChainPreset)
		return false;

	if (!m_shader_chain || m_shader_chain_preset != GSConfig.ShaderChainPreset)
	{
		DestroyShaderChain();
		m_shader_chain_preset = GSConfig.ShaderChainPreset;

		libra_shader_preset_t preset = nullptr;
		if (libra_error_t err = libra_preset_create(m_shader_chain_preset.c_str(), &preset))
		{
			ReportShaderChainError("preset load", err);
			m_shader_chain_failed = true;
			return false;
		}

		filter_chain_gl_opt_t opt = {};
		opt.version = LIBRASHADER_CURRENT_VERSION;
		// 0 means "detect from the context": librashader asks glow for the version and picks
		// GLSL 300/310/320 ES on an ES context. Hardcoding 330 would emit desktop GLSL and
		// break every GLES device.
		opt.glsl_version = 0;
		// DSA is GL 4.5+ and simply does not exist on GLES. This implicitly disables
		// librashader's own shader cache, which is the documented trade-off.
		opt.use_dsa = false;
		opt.force_no_mipmaps = false;
		opt.disable_cache = false;

		// librashader resolves GL through this loader rather than linking it, the same way
		// the Vulkan chain rides the user's ICD.
		s_shader_chain_gl_context = m_gl_context.get();

		// create() invalidates `preset` unconditionally ("the shader preset is
		// immediately invalidated"), so it must NOT be freed afterwards on either path.
		libra_gl_filter_chain_t chain = nullptr;
		if (libra_error_t err = libra_gl_filter_chain_create(&preset, ShaderChainGLLoader, &opt, &chain))
		{
			ReportShaderChainError("chain create", err);
			m_shader_chain_failed = true;
			return false;
		}

		m_shader_chain = chain;
		m_shader_frame_count = 0;
		// The new chain sits at the preset's initial values, so whatever we last pushed is
		// gone with the old one вЂ” force ApplyShaderChainParams to feed it again.
		m_shader_param_generation = 0;
		Console.WriteLn("(GS) librashader GL: loaded preset '%s'", m_shader_chain_preset.c_str());
	}

	// GS thread, chain alive, before the frame call вЂ” the only place a set_param is safe.
	// Touches no GL state of its own (it writes librashader's own parameter map), so it is
	// fine ahead of the GL_PUSH and needs no state restore.
	ApplyShaderChainParams();

	GL_PUSH("ApplyShaderChain");

	GSTextureOGL* const src = static_cast<GSTextureOGL*>(sTex);
	GSTextureOGL* const dst = static_cast<GSTextureOGL*>(dTex);

	// librashader wants the sized internal format the texture was allocated with вЂ” that's
	// m_gl_format (GL_RGBA8), the one handed to glTextureStorage2D, NOT m_int_format, which
	// despite the name is the pixel-transfer format (GL_RGBA).
	const libra_image_gl_t in = {src->GetID(), src->GetGLFormat(),
		static_cast<uint32_t>(src->GetWidth()), static_cast<uint32_t>(src->GetHeight())};
	const libra_image_gl_t out = {dst->GetID(), dst->GetGLFormat(),
		static_cast<uint32_t>(dst->GetWidth()), static_cast<uint32_t>(dst->GetHeight())};
	const libra_viewport_t vp = {0.0f, 0.0f,
		static_cast<uint32_t>(dst->GetWidth()), static_cast<uint32_t>(dst->GetHeight())};

	// Every librashader entry point takes the chain handle by address, not by value.
	// Unlike Vulkan there's no command buffer вЂ” the chain issues its draws immediately.
	libra_gl_filter_chain_t chain = static_cast<libra_gl_filter_chain_t>(m_shader_chain);
	const libra_error_t err = libra_gl_filter_chain_frame(&chain, m_shader_frame_count, in, out, &vp, nullptr, nullptr);

	// Unconditional: the chain can fail part-way through, having already clobbered state.
	RestoreGLStateAfterShaderChain();

	if (err)
	{
		ReportShaderChainError("frame", err);
		m_shader_chain_failed = true;
		return false;
	}
	m_shader_frame_count++;

	dst->SetState(GSTexture::State::Dirty);
	return true;
#endif
}

bool GSDeviceOGL::CompileShadeBoostProgram()
{
	const std::optional<std::string> shader = ReadShaderSource("shaders/opengl/shadeboost.glsl");
	if (!shader.has_value())
	{
		Host::ReportErrorAsync("GS", "Failed to read shaders/opengl/shadeboost.glsl.");
		return false;
	}

	const std::string ps(GetShaderSource("ps_main", GL_FRAGMENT_SHADER, *shader));
	if (!m_shader_cache.GetProgram(&m_shadeboost.ps, m_convert.vs, ps))
		return false;
	m_shadeboost.ps.RegisterUniform("params");
	m_shadeboost.ps.SetName("Shadeboost pipe");
	return true;
}

void GSDeviceOGL::DoShadeBoost(GSTexture* sTex, GSTexture* dTex, const float params[4])
{
	GL_PUSH("DoShadeBoost");

	m_shadeboost.ps.Bind();
	m_shadeboost.ps.Uniform4fv(0, params);

	OMSetColorMaskState();

	const GSVector2i s = dTex->GetSize();

	const GSVector4 sRect(0, 0, 1, 1);
	const GSVector4 dRect(0, 0, s.x, s.y);

	DoStretchRect(sTex, sRect, dTex, dRect, m_shadeboost.ps, Nearest);
}

void GSDeviceOGL::SetupDATE(GSTexture* rt, GSTexture* ds, SetDATM datm, const GSVector4i& bbox)
{
	g_perfmon.Put(GSPerfMon::TextureCopies, 1);

	GL_PUSH("DATE First Pass");

	// sfex3 (after the capcom logo), vf4 (first menu fading in), ffxii shadows, rumble roses shadows, persona4 shadows

	OMSetRenderTargets(nullptr, nullptr, ds, &GLState::scissor);
	{
		constexpr GLint clear_color = 0;
		glClearBufferiv(GL_STENCIL, 0, &clear_color);
	}
	GetConvertProgram(SetDATMShader(datm)).Bind();

	// om

	OMSetDepthStencilState(m_date.dss);
	OMSetBlendState(false);
	OMSetColorMaskState();

	// ia

	const GSVector4 src = GSVector4(bbox) / GSVector4(ds->GetSize()).xyxy();
	const GSVector4 dst = src * 2.f - 1.f;

	const GSVertexPT1 vertices[] =
	{
		{GSVector4(dst.x, dst.y, 0.0f, 0.0f), GSVector2(src.x, src.y)},
		{GSVector4(dst.z, dst.y, 0.0f, 0.0f), GSVector2(src.z, src.y)},
		{GSVector4(dst.x, dst.w, 0.0f, 0.0f), GSVector2(src.x, src.w)},
		{GSVector4(dst.z, dst.w, 0.0f, 0.0f), GSVector2(src.z, src.w)},
	};

	IASetVAO(m_vao);
	IASetVertexBuffer(vertices, 4);
	IASetPrimitiveTopology(GL_TRIANGLE_STRIP);

	// Texture

	PSSetShaderResource(TEXTURE_TEXTURE, rt);
	PSSetSamplerState(m_convert.pt);

	DrawPrimitive();
}

void GSDeviceOGL::IASetVAO(GLuint vao)
{
	if (GLState::vao == vao)
		return;

	GLState::vao = vao;
	glBindVertexArray(vao);
}

void GSDeviceOGL::IASetVertexBuffer(const void* vertices, size_t count, size_t align_multiplier)
{
	const u32 size = static_cast<u32>(count) * sizeof(GSVertexPT1);
	auto res = m_vertex_stream_buffer->Map(sizeof(GSVertexPT1) * align_multiplier, size);
	std::memcpy(res.pointer, vertices, size);
	m_vertex.start = res.index_aligned * align_multiplier;
	m_vertex.count = count;
	m_vertex_stream_buffer->Unmap(size);
}

void GSDeviceOGL::IASetIndexBuffer(const void* index, size_t count)
{
	SetIndexBuffer(m_index_stream_buffer, index, count);
}

void GSDeviceOGL::DrawIndexedPrimitiveVSExpand(int offset, int count, bool vs_indexing, int vs_indexing_expansion)
{
	g_perfmon.Put(GSPerfMon::DrawCalls, 1);
	if (vs_indexing)
	{
		VSSetPushConstants(m_vertex.start, m_index.start + offset);
		glDrawArrays(m_draw_topology, 0, count * vs_indexing_expansion);
	}
	else
	{
		VSSetPushConstants(m_vertex.start);
		glDrawElementsBaseVertex(m_draw_topology, count, GL_UNSIGNED_SHORT,
			reinterpret_cast<void*>((static_cast<u32>(m_index.start) + static_cast<u32>(offset)) * sizeof(u16)), 0);
	}
}

void GSDeviceOGL::Draw(const GSHWDrawConfig& config, int offset, int count)
{
	if (config.vs.expand != GSHWDrawConfig::VSExpand::None)
	{
		const bool vs_indexing = config.vs.UseVSExpandIndexBuffer();
		const u32 vs_indexing_expansion = GetExpansionFactor(config.vs.expand);
		DrawIndexedPrimitiveVSExpand(offset, count, vs_indexing, vs_indexing_expansion);
	}
	else
	{
		DrawIndexedPrimitive(offset, count);
	}
}


void GSDeviceOGL::SetIndexBuffer(std::unique_ptr<GLStreamBuffer>& buffer, const void* index, size_t count)
{
	const u32 size = static_cast<u32>(count) * sizeof(u16);
	auto res = buffer->Map(sizeof(u16), size);
	m_index.start = res.index_aligned;
	m_index.count = count;
	std::memcpy(res.pointer, index, size);
	buffer->Unmap(size);
}

void GSDeviceOGL::VSSetIndexBuffer(const void* index, size_t count)
{
	SetIndexBuffer(m_expand_index_stream_buffer, index, count);
}

void GSDeviceOGL::Draw(const GSHWDrawConfig& config)
{
	Draw(config, 0, m_index.count);
}

void GSDeviceOGL::IASetPrimitiveTopology(GLenum topology)
{
	m_draw_topology = topology;
}

void GSDeviceOGL::PSSetShaderResource(int i, GSTexture* sr)
{
	pxAssert(i < static_cast<int>(std::size(GLState::tex_unit)));

	if (!sr)
	{
		// Defensive: unbind if null texture passed (matches Vulkan null_texture fallback)
		if (GLState::tex_unit[i] != 0)
		{
			GLState::tex_unit[i] = 0;
			glBindTextureUnit(i, 0);
		}
		return;
	}

	const GLuint id = static_cast<GSTextureOGL*>(sr)->GetID();
	if (GLState::tex_unit[i] != id)
	{
		GLState::tex_unit[i] = id;
		glBindTextureUnit(i, id);
	}
}

void GSDeviceOGL::PSSetSamplerState(GLuint ss)
{
	if (GLState::ps_ss != ss)
	{
		GLState::ps_ss = ss;
		glBindSampler(0, ss);
	}
}

void GSDeviceOGL::ClearSamplerCache()
{
	glDeleteSamplers(std::size(m_ps_ss), m_ps_ss);

	for (u32 key = 0; key < std::size(m_ps_ss); key++)
	{
		m_ps_ss[key] = CreateSampler(PSSamplerSelector(key));
	}
}

bool GSDeviceOGL::CreateCASPrograms()
{
	std::optional<std::string> cas_source = ReadShaderSource("shaders/opengl/cas.glsl");
	if (!cas_source.has_value() || !GetCASShaderSource(&cas_source.value()))
	{
		m_features.cas_sharpening = false;
		return false;
	}

	std::string header;
	if (m_is_gles)
	{
		if (GLAD_GL_ES_VERSION_3_2)
			header = "#version 320 es\n";
		else if (GLAD_GL_ES_VERSION_3_1)
			header = "#version 310 es\n";
		else
		{
			m_features.cas_sharpening = false;
			return false;
		}

#ifdef __ANDROID__
		header += "precision highp float;\n";
		header += "precision highp int;\n";
		header += "precision highp sampler2D;\n";
		header += "precision highp image2D;\n";
#else
		header += "precision highp float;\n";
		header += "precision highp int;\n";
		header += "precision highp sampler2D;\n";
		header += "precision highp image2D;\n";
#endif
	}
	else
	{
		header = "#version 420\n#extension GL_ARB_compute_shader : require\n";
	}
	const char* sharpen_params[2] = {
		"#define CAS_SHARPEN_ONLY false\n",
		"#define CAS_SHARPEN_ONLY true\n"};

	if (!m_shader_cache.GetComputeProgram(&m_cas.upscale_ps, fmt::format("{}{}{}", header, sharpen_params[0], cas_source.value())) ||
		!m_shader_cache.GetComputeProgram(&m_cas.sharpen_ps, fmt::format("{}{}{}", header, sharpen_params[1], cas_source.value())))
	{
		m_features.cas_sharpening = false;
		return false;
	}

	const auto link_uniforms = [](GLProgram& prog) {
		prog.RegisterUniform("const0");
		prog.RegisterUniform("const1");
		prog.RegisterUniform("srcOffset");
	};
	link_uniforms(m_cas.upscale_ps);
	link_uniforms(m_cas.sharpen_ps);

	return true;
}

bool GSDeviceOGL::DoCAS(GSTexture* sTex, GSTexture* dTex, bool sharpen_only, const std::array<u32, NUM_CAS_CONSTANTS>& constants)
{
	g_perfmon.Put(GSPerfMon::TextureCopies, 1);

	const GLProgram& prog = sharpen_only ? m_cas.sharpen_ps : m_cas.upscale_ps;
	prog.Bind();
	prog.Uniform4uiv(0, &constants[0]);
	prog.Uniform4uiv(1, &constants[4]);
	prog.Uniform2iv(2, reinterpret_cast<const s32*>(&constants[8]));

	PSSetShaderResource(TEXTURE_TEXTURE, sTex);
	glBindImageTexture(0, static_cast<GSTextureOGL*>(dTex)->GetID(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);

	static const int threadGroupWorkRegionDim = 16;
	const int dispatchX = (dTex->GetWidth() + (threadGroupWorkRegionDim - 1)) / threadGroupWorkRegionDim;
	const int dispatchY = (dTex->GetHeight() + (threadGroupWorkRegionDim - 1)) / threadGroupWorkRegionDim;
	glDispatchCompute(dispatchX, dispatchY, 1);
	glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

	return true;
}

bool GSDeviceOGL::CreateImGuiProgram()
{
	const std::optional<std::string> glsl = ReadShaderSource("shaders/opengl/imgui.glsl");
	if (!glsl.has_value())
	{
		Console.Error("GL: Failed to read imgui.glsl");
		return false;
	}

	std::optional<GLProgram> prog = m_shader_cache.GetProgram(
		GetShaderSource("vs_main", GL_VERTEX_SHADER, glsl.value()),
		GetShaderSource("ps_main", GL_FRAGMENT_SHADER, glsl.value()));
	if (!prog.has_value())
	{
		Console.Error("GL: Failed to compile imgui shaders");
		return false;
	}

	prog->SetName("ImGui Render");
	prog->RegisterUniform("ProjMtx");
	m_imgui.ps = std::move(prog.value());
	// Need a different VAO because the layout doesn't match GS
	glGenVertexArrays(1, &m_imgui.vao);
	glBindVertexArray(m_imgui.vao);
	m_vertex_stream_buffer->Bind();
	m_index_stream_buffer->Bind();

	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert), (GLvoid*)offsetof(ImDrawVert, pos));
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert), (GLvoid*)offsetof(ImDrawVert, uv));
	glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ImDrawVert), (GLvoid*)offsetof(ImDrawVert, col));

	// Check once whether glDrawElementsBaseVertex is available on this device
	// (on GLES 3.1 without OES/EXT extension it may be null)
	m_imgui.use_bind_vertex_buffer = (glDrawElementsBaseVertex == nullptr);


	glBindVertexArray(GLState::vao);
	return true;
}

void GSDeviceOGL::RenderImGui()
{
	ImGui::Render();
	const ImDrawData* draw_data = ImGui::GetDrawData();
	if (!draw_data || draw_data->CmdListsCount == 0)
		return;

	UpdateImGuiTextures();

	constexpr float L = 0.0f;
	const float R = static_cast<float>(m_window_info.surface_width);
	constexpr float T = 0.0f;
	const float B = static_cast<float>(m_window_info.surface_height);

	// clang-format off
	const float ortho_projection[4][4] =
	{
		{ 2.0f/(R-L),   0.0f,         0.0f,   0.0f },
		{ 0.0f,         2.0f/(T-B),   0.0f,   0.0f },
		{ 0.0f,         0.0f,        -1.0f,   0.0f },
		{ (R+L)/(L-R),  (T+B)/(B-T),  0.0f,   1.0f },
	};
	// clang-format on

	m_imgui.ps.Bind();
	m_imgui.ps.UniformMatrix4fv(0, &ortho_projection[0][0]);
	IASetVAO(m_imgui.vao);
	OMSetBlendState(true, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD);
	OMSetDepthStencilState(m_convert.dss);
	PSSetSamplerState(m_convert.ln);

	// Need to flip the scissor due to lower-left on the window framebuffer
	GSVector4i last_scissor = GSVector4i::xffffffff();

	// Render command lists
	for (int n = 0; n < draw_data->CmdListsCount; n++)
	{
		const ImDrawList* cmd_list = draw_data->CmdLists[n];

		// Different vertex format.
		u32 vertex_start;
		{
			const u32 size = static_cast<u32>(cmd_list->VtxBuffer.Size) * sizeof(ImDrawVert);
			auto res = m_vertex_stream_buffer->Map(sizeof(ImDrawVert), size);
			std::memcpy(res.pointer, cmd_list->VtxBuffer.Data, size);
			vertex_start = res.index_aligned;
			m_vertex_stream_buffer->Unmap(size);
		}

		IASetIndexBuffer(cmd_list->IdxBuffer.Data, cmd_list->IdxBuffer.Size);

		for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; cmd_i++)
		{
			const ImDrawCmd* pcmd = &cmd_list->CmdBuffer[cmd_i];
			pxAssert(!pcmd->UserCallback);

			const GSVector4 clip = GSVector4::load<false>(&pcmd->ClipRect);
			if ((clip.zwzw() <= clip.xyxy()).mask() != 0)
				continue;

			// Apply scissor/clipping rectangle (Y is inverted in OpenGL)
			const GSVector4i iclip = GSVector4i(clip);
			if (!last_scissor.eq(iclip))
			{
				glScissor(iclip.x, m_window_info.surface_height - iclip.w, iclip.width(), iclip.height());
				last_scissor = iclip;
			}

			// Since we don't have the GSTexture...
			const GLuint texture_id = static_cast<GLuint>(pcmd->GetTexID());
			if (GLState::tex_unit[0] != texture_id)
			{
				GLState::tex_unit[0] = texture_id;
				glBindTextureUnit(0, texture_id);
			}

			if (glDrawElementsBaseVertex)
			{
				DrawElementsInRange(GL_TRIANGLES, static_cast<u32>(cmd_list->VtxBuffer.Size) - pcmd->VtxOffset, (GLsizei)pcmd->ElemCount,
					(void*)(intptr_t)((pcmd->IdxOffset + m_index.start) * sizeof(ImDrawIdx)), pcmd->VtxOffset + vertex_start);
			}
			else
			{
				// GLES fallback: glDrawElementsBaseVertex is unavailable.
				// Re-specify attrib pointers with the vertex base offset baked in.
				const size_t vtx_offset_bytes = (pcmd->VtxOffset + vertex_start) * sizeof(ImDrawVert);
				m_vertex_stream_buffer->Bind();
				glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert), (GLvoid*)(offsetof(ImDrawVert, pos) + vtx_offset_bytes));
				glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert), (GLvoid*)(offsetof(ImDrawVert, uv) + vtx_offset_bytes));
				glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ImDrawVert), (GLvoid*)(offsetof(ImDrawVert, col) + vtx_offset_bytes));
				m_index_stream_buffer->Bind();
				glDrawElements(GL_TRIANGLES, (GLsizei)pcmd->ElemCount, GL_UNSIGNED_SHORT,
					(void*)(intptr_t)((pcmd->IdxOffset + m_index.start) * sizeof(ImDrawIdx)));
			}
		}

		g_perfmon.Put(GSPerfMon::DrawCalls, cmd_list->CmdBuffer.Size);
	}

	IASetVAO(m_vao);
	glScissor(GLState::scissor.x, GLState::scissor.y, GLState::scissor.width(), GLState::scissor.height());
}

void GSDeviceOGL::RenderBlankFrame()
{
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
	glDisable(GL_SCISSOR_TEST);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	m_gl_context->SwapBuffers();
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLState::fbo);
	glEnable(GL_SCISSOR_TEST);
}

void GSDeviceOGL::OMAttachRt(GSTexture* rt)
{
	if (GLState::rt == rt)
		return;

	GLState::rt = static_cast<GSTextureOGL*>(rt);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
		rt ? static_cast<GSTextureOGL*>(rt)->GetID() : 0, 0);
}

void GSDeviceOGL::OMAttachDsAsRt(GSTexture* ds_as_rt)
{
	if (GLState::ds_as_rt == ds_as_rt)
		return;

	GLState::ds_as_rt = static_cast<GSTextureOGL*>(ds_as_rt);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D,
		ds_as_rt ? static_cast<GSTextureOGL*>(ds_as_rt)->GetID() : 0, 0);
}

void GSDeviceOGL::OMAttachDs(GSTexture* ds)
{
	if (GLState::ds == ds)
		return;

	GLState::ds = static_cast<GSTextureOGL*>(ds);

	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
		ds ? static_cast<GSTextureOGL*>(ds)->GetID() : 0, 0);
}

void GSDeviceOGL::OMSetFBO(GLuint fbo)
{
	if (GLState::fbo != fbo)
	{
		GLState::fbo = fbo;
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
	}
}

void GSDeviceOGL::OMSetDepthStencilState(GSDepthStencilOGL* dss)
{
	dss->SetupDepth();
	dss->SetupStencil();
}

void GSDeviceOGL::OMSetColorMaskState(OMColorMaskSelector sel)
{
	if (sel.wrgba != GLState::wrgba)
	{
		GLState::wrgba = sel.wrgba;

		glColorMaski(0, sel.wr, sel.wg, sel.wb, sel.wa);
	}
}

void GSDeviceOGL::OMUnbindTexture(GSTextureOGL* tex)
{
	if (GLState::rt != tex && GLState::ds_as_rt != tex && GLState::ds != tex)
		return;

	OMSetFBO(m_fbo);
	if (GLState::rt == tex)
		OMAttachRt();
	if (GLState::ds_as_rt == tex)
		OMAttachDsAsRt();
	if (GLState::ds == tex)
		OMAttachDs();
}

void GSDeviceOGL::OMSetBlendState(bool enable, GLenum src_factor, GLenum dst_factor, GLenum op,
	GLenum src_factor_alpha, GLenum dst_factor_alpha, bool is_constant, u8 constant)
{
	if (enable)
	{
		if (!GLState::blend)
		{
			GLState::blend = true;
			glEnablei(GL_BLEND, 0);
		}

		if (is_constant && GLState::bf != constant)
		{
			GLState::bf = constant;
			const float bf = static_cast<float>(constant) / 128.0f;
			glBlendColor(bf, bf, bf, bf);
		}

		if (GLState::eq_RGB != op)
		{
			GLState::eq_RGB = op;
			glBlendEquationSeparatei(0, op, GL_FUNC_ADD);
		}

		if (GLState::f_sRGB != src_factor || GLState::f_dRGB != dst_factor ||
			GLState::f_sA != src_factor_alpha || GLState::f_dA != dst_factor_alpha)
		{
			GLState::f_sRGB = src_factor;
			GLState::f_dRGB = dst_factor;
			GLState::f_sA = src_factor_alpha;
			GLState::f_dA = dst_factor_alpha;
			glBlendFuncSeparatei(0, src_factor, dst_factor, src_factor_alpha, dst_factor_alpha);
		}
	}
	else
	{
		if (GLState::blend)
		{
			GLState::blend = false;
			glDisablei(GL_BLEND, 0);
		}
	}
}

void GSDeviceOGL::OMSetRenderTargets(GSTexture* rt, GSTexture* ds_as_rt, GSTexture* ds, const GSVector4i* scissor)
{
	const bool rt_changed = (rt != GLState::rt);
	const bool ds_as_rt_changed = (ds_as_rt != GLState::ds_as_rt);
	const bool ds_changed = (ds != GLState::ds);
	const u32 draw_buffers = GLState::draw_buffers;

	g_perfmon.Put(GSPerfMon::RenderPasses, static_cast<double>(rt_changed || ds_as_rt_changed || ds_changed));
	// Split up to avoid unbind/bind calls when clearing.

	OMSetFBO(m_fbo);

	GLState::rt_written = false;
	GLState::ds_as_rt_written = false;
	GLState::ds_written = false;

	if (rt)
	{
		OMAttachRt(rt);
		CommitClear(rt, false);
		GLState::rt_written = rt_changed;
	}
	else
		OMAttachRt();

	if (ds_as_rt)
	{
		OMAttachDsAsRt(ds_as_rt);
		CommitClear(ds_as_rt, false);
		GLState::ds_as_rt_written = ds_as_rt_changed;
	}
	else
		OMAttachDsAsRt();

	if (ds)
	{
		OMAttachDs(ds);
		CommitClear(ds, false);
		GLState::ds_written = ds_changed;
	}
	else
		OMAttachDs();

	if (rt || ds_as_rt || ds)
	{
		const GSVector2i size = rt ? rt->GetSize() : (ds_as_rt ? ds_as_rt->GetSize() : ds->GetSize());
		SetViewport(size);
		SetScissor(scissor ? *scissor : GSVector4i::loadh(size));
	}

	if (draw_buffers != GLState::UpdateDrawBuffers())
	{
		// Always write to the first and second buffer
		static constexpr GLenum target[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glDrawBuffers(GLState::draw_buffers, target);
	}
}

void GSDeviceOGL::SetViewport(const GSVector2i& viewport)
{
	if (GLState::viewport != viewport)
	{
		GLState::viewport = viewport;
		glViewport(0, 0, viewport.x, viewport.y);
	}
}

void GSDeviceOGL::SetScissor(const GSVector4i& scissor)
{
	if (!GLState::scissor.eq(scissor))
	{
		GLState::scissor = scissor;
		glScissor(scissor.x, scissor.y, scissor.width(), scissor.height());
	}
}

__fi static void WriteToStreamBuffer(GLStreamBuffer* sb, u32 index, u32 align, const void* data, u32 size)
{
	const auto res = sb->Map(align, size);
	std::memcpy(res.pointer, data, size);
	sb->Unmap(size);

	glBindBufferRange(GL_UNIFORM_BUFFER, index, sb->GetGLBufferId(), res.buffer_offset, size);
}

void GSDeviceOGL::VSSetPushConstants(u32 base_vertex, u32 base_index, bool force_update)
{
	GSHWDrawConfig::VSPushConstants vs_pc;
	vs_pc.base_vertex = base_vertex;
	vs_pc.base_index = base_index;

	if (m_vs_pc_cache.Update(vs_pc) || force_update)
	{
		WriteToStreamBuffer(m_vertex_push_constants_stream_buffer.get(), g_vs_pc_index,
			m_uniform_buffer_alignment, &vs_pc, sizeof(vs_pc));
	}
}

GLProgram& GSDeviceOGL::GetTFXProgram(const ProgramSelector& psel)
{
	if (m_last_tfx_program && m_last_tfx_program_selector == psel)
		return *m_last_tfx_program;

	auto it = m_programs.find(psel);
	if (it != m_programs.end())
	{
		m_last_tfx_program_selector = psel;
		m_last_tfx_program = &it->second;
		return *m_last_tfx_program;
	}

	const std::string vs(GetVSSource(psel.vs));
	const std::string ps(GetPSSource(psel.ps, psel.fetch));

	GLProgram prog;
	m_shader_cache.GetProgram(&prog, vs, ps);
	m_last_tfx_program_selector = psel;
	m_last_tfx_program = &m_programs.emplace(psel, std::move(prog)).first->second;
#ifdef __ANDROID__
	if (m_last_tfx_program->IsValid())
		RecordLearnedTFXProgram(psel);
#endif
	return *m_last_tfx_program;
}

namespace
{
#pragma pack(push, 4)
	struct LearnedTFXProgramsHeader
	{
		u32 magic;
		u32 version;
		u32 selector_size;
		u32 count;
		u32 shader_cache_version;
		u32 reserved;
		u64 driver_hash;
	};
#pragma pack(pop)

	static constexpr u32 LEARNED_TFX_PROGRAMS_MAGIC = 0x4C505847; // 'GXPL'
	static constexpr u32 LEARNED_TFX_PROGRAMS_VERSION = 2; // per-draw colour/depth fetch variant is part of the key

	static std::string GetLearnedTFXProgramsFileName()
	{
		return Path::Combine(EmuFolders::Cache, "gl_tfx_programs.bin");
	}
} // namespace

void GSDeviceOGL::LoadLearnedTFXPrograms()
{
	m_learned_programs_set.clear();
	m_learned_programs_order.clear();
	m_learned_programs_dirty = false;

	std::optional<std::vector<u8>> data = FileSystem::ReadBinaryFile(GetLearnedTFXProgramsFileName().c_str());
	if (!data.has_value() || data->size() < sizeof(LearnedTFXProgramsHeader))
		return;

	LearnedTFXProgramsHeader header;
	std::memcpy(&header, data->data(), sizeof(header));

	if (header.magic != LEARNED_TFX_PROGRAMS_MAGIC || header.version != LEARNED_TFX_PROGRAMS_VERSION ||
		header.selector_size != sizeof(ProgramSelector) || header.shader_cache_version != SHADER_CACHE_VERSION ||
		header.driver_hash != m_driver_hash)
	{
		return;
	}

	const size_t available = (data->size() - sizeof(header)) / sizeof(ProgramSelector);
	const size_t count = std::min<size_t>(header.count, available);
	for (size_t i = 0; i < count; i++)
	{
		ProgramSelector psel;
		std::memcpy(&psel, data->data() + sizeof(header) + i * sizeof(ProgramSelector), sizeof(psel));
		if (!SupportsFetchPlan(psel.fetch))
			continue; // settings/capability changes must not revive a learned fetch backend
		if (m_learned_programs_set.insert(psel).second)
			m_learned_programs_order.push_back(psel);
	}

	if (!m_learned_programs_order.empty())
		Console.WriteLn("GL: Loaded %zu learned TFX programs from previous sessions.", m_learned_programs_order.size());
}

void GSDeviceOGL::WarmupLearnedTFXPrograms()
{
	if (m_learned_programs_order.empty())
		return;

	size_t replayed = 0;
	for (const ProgramSelector& psel : m_learned_programs_order)
	{
		if (!SupportsFetchPlan(psel.fetch)) continue;
		const std::string vs(GetVSSource(psel.vs));
		const std::string ps(GetPSSource(psel.ps, psel.fetch));
		if (!m_shader_cache.HasProgram(vs, ps))
			continue;

		GetTFXProgram(psel);
		replayed++;
	}

	if (replayed > 0)
		Console.WriteLn("GL: Replayed %zu learned TFX programs from the binary cache.", replayed);
}

void GSDeviceOGL::SaveLearnedTFXPrograms()
{
	if (!m_learned_programs_dirty || m_learned_programs_order.empty())
		return;

	LearnedTFXProgramsHeader header = {};
	header.magic = LEARNED_TFX_PROGRAMS_MAGIC;
	header.version = LEARNED_TFX_PROGRAMS_VERSION;
	header.selector_size = sizeof(ProgramSelector);
	header.count = static_cast<u32>(m_learned_programs_order.size());
	header.shader_cache_version = SHADER_CACHE_VERSION;
	header.driver_hash = m_driver_hash;

	std::vector<u8> buffer(sizeof(header) + m_learned_programs_order.size() * sizeof(ProgramSelector));
	std::memcpy(buffer.data(), &header, sizeof(header));

	size_t offset = sizeof(header);
	for (const ProgramSelector& psel : m_learned_programs_order)
	{
		std::memcpy(buffer.data() + offset, &psel, sizeof(psel));
		offset += sizeof(psel);
	}

	if (FileSystem::WriteBinaryFile(GetLearnedTFXProgramsFileName().c_str(), buffer.data(), buffer.size()))
		m_learned_programs_dirty = false;
}

void GSDeviceOGL::RecordLearnedTFXProgram(const ProgramSelector& p)
{
	if (!m_learned_programs_set.insert(p).second)
		return;

	m_learned_programs_order.push_back(p);
	m_learned_programs_dirty = true;

	while (m_learned_programs_order.size() > MAX_LEARNED_TFX_PROGRAMS)
	{
		m_learned_programs_set.erase(m_learned_programs_order.front());
		m_learned_programs_order.pop_front();
	}
}

void GSDeviceOGL::SetupPipeline(const ProgramSelector& psel)
{
	GetTFXProgram(psel).Bind();
}

void GSDeviceOGL::WarmupCommonTFXPrograms()
{
	static constexpr std::array<u8, 3> tfx_modes = {{TFX_NONE, TFX_MODULATE, TFX_DECAL}};

	for (const u8 tfx : tfx_modes)
	{
		ProgramSelector psel = {};
		psel.vs.iip = true;
		psel.vs.fst = true;
		psel.vs.tme = (tfx != TFX_NONE);
		psel.ps.iip = true;
		psel.ps.fst = true;
		psel.ps.tfx = tfx;
		psel.ps.tcc = (tfx != TFX_NONE);
		GetTFXProgram(psel);
	}

	WarmupLearnedTFXPrograms();

	GLProgram::ResetLastProgram();
	Console.WriteLn("GL: Warmed %zu common TFX shader programs.", tfx_modes.size());
}

void GSDeviceOGL::SetupSampler(PSSamplerSelector ssel)
{
	PSSetSamplerState(m_ps_ss[ssel.key]);
}

GLuint GSDeviceOGL::GetPaletteSamplerID()
{
	return m_palette_ss;
}

void GSDeviceOGL::SetupOM(OMDepthStencilSelector dssel)
{
	OMSetDepthStencilState(m_om_dss[dssel.key]);
}

// clang-format off
static constexpr std::array<GLenum, 16> s_gl_blend_factors = { {
	GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
	GL_SRC1_COLOR, GL_ONE_MINUS_SRC1_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
	GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_SRC1_ALPHA, GL_ONE_MINUS_SRC1_ALPHA,
	GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR, GL_ONE, GL_ZERO
} };
static constexpr std::array<GLenum, 3> s_gl_blend_ops = { {
		GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT
} };
// clang-format on

void GSDeviceOGL::DoRenderHW(GSHWDrawConfig& config)
{
	if (!GLState::scissor.eq(config.scissor))
	{
		glScissor(config.scissor.x, config.scissor.y, config.scissor.width(), config.scissor.height());
		GLState::scissor = config.scissor;
	}

	if (config.tex)
		CommitClear(config.tex, true);
	if (config.pal)
		CommitClear(config.pal, true);

	GSVector2i rtsize = (config.rt ? config.rt : config.ds)->GetSize();

	GSTexture* primid_texture = nullptr;
	GSTexture* draw_rt_clone = nullptr;
	GSTexture* draw_ds_clone = nullptr;
	GSTexture* colclip_rt = g_gs_device->GetColorClipTexture();

	if (colclip_rt)
	{
		if (config.colclip_mode == GSHWDrawConfig::ColClipMode::EarlyResolve)
		{
			const GSVector2i size = config.rt->GetSize();
			const GSVector4 dRect(config.colclip_update_area);
			const GSVector4 sRect = dRect / GSVector4(size.x, size.y).xyxy();
			StretchRect(colclip_rt, sRect, config.rt, dRect, ShaderConvert::COLCLIP_RESOLVE, Nearest);
			Recycle(colclip_rt);

			g_gs_device->SetColorClipTexture(nullptr);

			colclip_rt = nullptr;
		}
		else
		{
			config.ps.colclip_hw = 1;
		}
	}

	if (config.ps.colclip_hw)
	{
		if (!colclip_rt)
		{
			config.colclip_update_area = config.drawarea;

			colclip_rt = CreateFeedbackTarget(rtsize.x, rtsize.y, GSTexture::Format::ColorClip, false);

			if (!colclip_rt)
			{
				Console.Warning("GL: Failed to allocate ColorClip render target, aborting draw.");

				return;
			}

			OMSetRenderTargets(colclip_rt, nullptr, config.ds, nullptr);

			g_gs_device->SetColorClipTexture(colclip_rt);

			const GSVector4 dRect = GSVector4((config.colclip_mode == GSHWDrawConfig::ColClipMode::ConvertOnly) ? GSVector4i::loadh(rtsize) : config.drawarea);
			const GSVector4 sRect = dRect / GSVector4(rtsize.x, rtsize.y).xyxy();
			StretchRect(config.rt, sRect, colclip_rt, dRect, ShaderConvert::COLCLIP_INIT, Nearest);
		}

	}

	// Destination Alpha Setup
	switch (config.destination_alpha)
	{
		case GSHWDrawConfig::DestinationAlphaMode::Off:
		case GSHWDrawConfig::DestinationAlphaMode::Full:
			break; // No setup
		case GSHWDrawConfig::DestinationAlphaMode::PrimIDTracking:
			primid_texture = InitPrimDateTexture(colclip_rt ? colclip_rt : config.rt, config.drawarea, config.datm);
			if (!primid_texture)
			{
				Console.Warning("GL: Failed to allocate DATE image, aborting draw.");
				return;
			}
			break;
		case GSHWDrawConfig::DestinationAlphaMode::StencilOne:
			if (m_features.texture_barrier)
			{
				// Cleared after RT bind.
				break;
			}
			[[fallthrough]];
		case GSHWDrawConfig::DestinationAlphaMode::Stencil:
			SetupDATE(colclip_rt ? colclip_rt : config.rt, config.ds, config.datm, config.drawarea);
			break;
	}

	IASetVertexBuffer(config.verts, config.nverts, GetVertexAlignment(config.vs.expand));

	if (config.vs.UseFixedExpandIndexBuffer())
	{
		IASetVAO(m_expand_vao);
		m_index.start = 0;
		m_index.count = config.nindices;
	}
	else if (config.vs.UseVSExpandIndexBuffer())
	{
		IASetVAO(m_dummy_vao); // Unbind vertex buffer from IA to prevent unwanted fetches.
		VSSetIndexBuffer(config.indices, config.nindices);
	}
	else
	{
		IASetVAO(m_vao);
		IASetIndexBuffer(config.indices, config.nindices);
	}

	GLenum topology = 0;
	switch (config.topology)
	{
		case GSHWDrawConfig::Topology::Point:    topology = GL_POINTS;    break;
		case GSHWDrawConfig::Topology::Line:     topology = GL_LINES;     break;
		case GSHWDrawConfig::Topology::Triangle: topology = GL_TRIANGLES; break;
	}
	IASetPrimitiveTopology(topology);

	if (config.tex)
		PSSetShaderResource(0, config.tex);
	if (config.pal)
		PSSetShaderResource(1, config.pal);
	BindFeedbackTextures(config, colclip_rt);

	SetupSampler(config.sampler);

	if (m_vs_cb_cache.Update(config.cb_vs))
	{
		WriteToStreamBuffer(m_vertex_uniform_stream_buffer.get(), g_vs_cb_index,
			m_uniform_buffer_alignment, &config.cb_vs, sizeof(config.cb_vs));
	}
	if (m_ps_cb_cache.Update(config.cb_ps))
	{
		WriteToStreamBuffer(m_fragment_uniform_stream_buffer.get(), g_ps_cb_index,
			m_uniform_buffer_alignment, &config.cb_ps, sizeof(config.cb_ps));
	}

	const GSTexture* const fetch_target = colclip_rt ? colclip_rt : config.rt;
	const bool fetch_unorm = fetch_target && OGLStorageSupportsARMColorFetch(
		static_cast<const GSTextureOGL*>(fetch_target)->GetGLFormat());
	const bool fetch_mrt = fetch_target && config.ds_as_rt;
	const bool fetch_rgba8 = fetch_target && static_cast<const GSTextureOGL*>(fetch_target)->GetGLFormat() == GL_RGBA8;
	// An in-tile read that does not order overlapping primitives (framebuffer_fetch_orders_overlap)
	// cannot serve a draw split into drawlist groups: the groups only touch each other when they overlap,
	// and nothing separates their reads and writes. Such a draw reads its colour from a snapshot per group.
	const auto ordered_fetch = [&](GLFramebufferFetchPlan plan, bool full_barrier) {
		if (full_barrier && !m_features.texture_barrier && !m_features.framebuffer_fetch_orders_overlap)
			plan.key &= static_cast<unsigned char>(~3u);
		return plan;
	};
	const auto primary_fetch = ordered_fetch(
		SelectFetchPlan(config.ps, fetch_unorm, fetch_mrt, fetch_rgba8), config.require_full_barrier);
	const auto alpha_fetch = ordered_fetch(SelectFetchPlan(config.alpha_second_pass.ps, fetch_unorm, fetch_mrt, fetch_rgba8),
		config.alpha_second_pass.require_full_barrier);
	const bool copy_color = !m_features.texture_barrier &&
		((config.ps.IsFeedbackLoopRT() && primary_fetch.Color() == GSFramebufferFetchBackend::None) ||
		 (config.alpha_second_pass.enable && config.alpha_second_pass.ps.IsFeedbackLoopRT() &&
		  alpha_fetch.Color() == GSFramebufferFetchBackend::None));
	const bool copy_depth = !m_features.texture_barrier &&
		((config.ps.IsFeedbackLoopDepth() && primary_fetch.Depth() == GLDepthFetch::Sampler) ||
		 (config.alpha_second_pass.enable && config.alpha_second_pass.ps.IsFeedbackLoopDepth() &&
		  alpha_fetch.Depth() == GLDepthFetch::Sampler) || config.tex_hazard == GSHWDrawConfig::TEX_HAZARD_DEPTH ||
		 (config.tex && (config.tex == config.ds || config.tex == config.ds_as_rt)));
	ProgramSelector psel;
	psel.vs = config.vs;
	psel.ps.key_hi = config.ps.key_hi;
	psel.ps.key_lo = config.ps.key_lo;
	psel.fetch = primary_fetch;
	std::memset(psel.pad, 0, sizeof(psel.pad));

	SetupPipeline(psel);

	bool rt_hazard_barrier = config.tex && (config.tex == config.ds || config.tex == config.rt || config.tex == config.ds_as_rt);
	// In Time Crisis:
	// 1. Fullscreen sprite reads depth and writes alpha (rt_hazard_barrier true from config.ds == config.tex)
	// 2. Fullscreen sprite writes gray, rta hw blend blends based on dst alpha.
	// On Nvidia, 2 seems to not pick up the data written by 1 unless we add a second barrier.
	// Pretty sure GL is supposed to guarantee that the blend unit is coherent with previous pixel write out, so calling this a bug.
	bool broken_blend_coherency_barrier = false;
	if (m_bugs.broken_blend_coherency)
		broken_blend_coherency_barrier = (config.IsFeedbackLoopRT(psel.ps) || psel.ps.blend_c == 1) && GLState::rt == config.rt;
	if (config.require_one_barrier || !m_features.texture_barrier)
	{
		broken_blend_coherency_barrier = false;
	}

	// additional non-pipeline config stuff
	const bool point_size_enabled = config.vs.point_size;
	if (GLState::point_size != point_size_enabled)
	{
		if (point_size_enabled)
			glEnable(GL_PROGRAM_POINT_SIZE);
		else
			glDisable(GL_PROGRAM_POINT_SIZE);
		GLState::point_size = point_size_enabled;
	}
	if (config.topology == GSHWDrawConfig::Topology::Line)
	{
		const float line_width = config.line_expand ? config.cb_ps.ScaleFactor.z : 1.0f;
		if (GLState::line_width != line_width)
		{
			GLState::line_width = line_width;
			glLineWidth(line_width);
		}
	}

	if (primid_texture)
	{
		GL_PUSH("Destination Alpha PrimID Init");

		OMSetRenderTargets(primid_texture, nullptr, config.ds, &config.scissor);
		OMColorMaskSelector mask;
		mask.wrgba = 0;
		mask.wr = true;
		OMSetColorMaskState(mask);
		OMSetBlendState(true, GL_ONE, GL_ONE, GL_MIN);
		OMDepthStencilSelector dss = config.depth;
		dss.zwe = 0; // Don't write depth
		SetupOM(dss);

		// Compute primitiveID max that pass the date test (Draw without barrier)
		Draw(config);

		psel.ps.date = 3;
		config.alpha_second_pass.ps.date = 3;
		psel.fetch = SelectFetchPlan(psel.ps, fetch_unorm, fetch_mrt, fetch_rgba8);
		SetupPipeline(psel);
		PSSetShaderResource(TEXTURE_PRIMID, primid_texture);
	}

	if (config.ds_as_rt)
	{
		// We must clear the blend equation of any dual source blending factors or
		// it may interact badly with MRTs, even if blending is disabled.
		OMSetBlendState(true);
	}

	if (config.blend.IsEffective(config.colormask))
	{
		OMSetBlendState(config.blend.enable, s_gl_blend_factors[config.blend.src_factor],
			s_gl_blend_factors[config.blend.dst_factor], s_gl_blend_ops[config.blend.op],
			s_gl_blend_factors[config.blend.src_factor_alpha], s_gl_blend_factors[config.blend.dst_factor_alpha],
			config.blend.constant_enable, config.blend.constant);
	}
	else
	{
		OMSetBlendState();
	}

	GSTexture* draw_rt = colclip_rt ? colclip_rt : config.rt;
	GSTexture* draw_ds_as_rt = config.ds_as_rt;
	GSTexture* draw_ds = config.ds;

	// Clear texture binding when it's bound to RT or DS.
	if (!config.tex && ((draw_rt && static_cast<GSTextureOGL*>(draw_rt)->GetID() == GLState::tex_unit[0]) ||
		(draw_ds && static_cast<GSTextureOGL*>(draw_ds)->GetID() == GLState::tex_unit[0])))
	{
		GLState::tex_unit[0] = 0;
		glBindTextureUnit(0, 0);
	}

	// Avoid changing framebuffer just to switch from rt+depth to rt and vice versa.
	bool fb_optimization_needs_barrier = false;
	if (!(draw_rt || draw_ds_as_rt) && draw_ds && GLState::rt && GLState::rt->GetSize() == draw_ds->GetSize() &&
		!(m_features.texture_feedback_requires_copy && config.tex == GLState::rt))
	{
		draw_rt = GLState::rt;
		fb_optimization_needs_barrier = !GLState::rt_written && GLState::ds == draw_ds;
	}
	else if (!(draw_ds || draw_ds_as_rt) && draw_rt && GLState::ds && GLState::ds->GetSize() == draw_rt->GetSize() &&
		!(m_features.texture_feedback_requires_copy && config.tex == GLState::ds))
	{
		draw_ds = GLState::ds;
		fb_optimization_needs_barrier = !GLState::ds_written && GLState::rt == draw_rt;
	}

	// Be careful of the rt already being bound and the blend using the RT without a barrier.
	if (ShouldIssueOGLHazardBarrier(m_features, fb_optimization_needs_barrier,
		broken_blend_coherency_barrier, rt_hazard_barrier))
	{
		// Ensure all depth writes are finished before sampling
		GL_INS("GL: Texture barrier to flush depth or rt before reading");
		g_perfmon.Put(GSPerfMon::Barriers, 1);
		glTextureBarrier();
	}

	const bool multidraw_fb_copy = HasOGLMultiDrawCopyFallback(m_features, config);

	if (draw_rt && !m_features.texture_barrier && (copy_color ||
		config.tex_hazard == GSHWDrawConfig::TEX_HAZARD_RT || (config.tex && config.tex == config.rt)))
	{
		// Requires a copy of the RT.
		draw_rt_clone = CreateTexture(rtsize.x, rtsize.y, 1, draw_rt->GetFormat(), true);
		if (draw_rt_clone)
		{
			GL_PUSH("GL: Copy RT to temp texture {%d,%d %dx%d}",
				config.drawarea.left, config.drawarea.top,
				config.drawarea.width(), config.drawarea.height());
			const GSVector4i snapped_drawarea = ProcessCopyArea(GSVector4i(0, 0, rtsize.x, rtsize.y), config.drawarea);
			CopyRect(draw_rt, draw_rt_clone, snapped_drawarea, snapped_drawarea.left, snapped_drawarea.top);
			if (config.require_one_barrier)
				PSSetShaderResource(2, draw_rt_clone);
			if (config.tex && config.tex == config.rt)
				PSSetShaderResource(0, draw_rt_clone);
		}
		else
			Console.Warning("GL: Failed to allocate temp texture for RT copy.");
	}

	GSTexture* const depth_copy_source = draw_ds_as_rt ? draw_ds_as_rt : draw_ds;
	if (depth_copy_source && copy_depth)
	{
		const GSVector2i dssize = depth_copy_source->GetSize();
		draw_ds_clone = CreateTexture(dssize.x, dssize.y, 1, depth_copy_source->GetFormat(), true);
		if (draw_ds_clone)
		{
			GL_PUSH("GL: Copy depth-feedback RT to temp texture {%d,%d %dx%d}",
				config.drawarea.left, config.drawarea.top,
				config.drawarea.width(), config.drawarea.height());
			const GSVector4i snapped_drawarea = ProcessCopyArea(GSVector4i(0, 0, dssize.x, dssize.y), config.drawarea);
			CopyRect(depth_copy_source, draw_ds_clone, snapped_drawarea, snapped_drawarea.left, snapped_drawarea.top);
			PSSetShaderResource(4, draw_ds_clone);
		}
		else
		{
			Console.Warning("GL: Failed to allocate temp texture for depth feedback copy.");
		}
	}

	OMSetRenderTargets(draw_rt, draw_ds_as_rt, draw_ds, &config.scissor);
	OMSetColorMaskState(config.colormask);
	SetupOM(config.depth);

	// Clear stencil as close as possible to the RT bind, to avoid framebuffer swaps.
	if (config.destination_alpha == GSHWDrawConfig::DestinationAlphaMode::StencilOne &&
		(m_features.texture_barrier || multidraw_fb_copy))
	{
		constexpr GLint clear_color = 1;
		glClearBufferiv(GL_STENCIL, 0, &clear_color);
	}

	SendHWDraw(config, draw_rt_clone, draw_rt, draw_ds_clone, depth_copy_source,
		config.require_one_barrier, config.require_full_barrier, psel.ps, psel.fetch);

	if (config.blend_multi_pass.enable)
	{
		if (config.blend.IsEffective(config.colormask))
		{
			OMSetBlendState(config.blend_multi_pass.blend.enable, s_gl_blend_factors[config.blend_multi_pass.blend.src_factor],
				s_gl_blend_factors[config.blend_multi_pass.blend.dst_factor], s_gl_blend_ops[config.blend_multi_pass.blend.op],
				s_gl_blend_factors[config.blend_multi_pass.blend.src_factor_alpha], s_gl_blend_factors[config.blend_multi_pass.blend.dst_factor_alpha],
				config.blend_multi_pass.blend.constant_enable, config.blend_multi_pass.blend.constant);
		}
		else
		{
			OMSetBlendState();
		}
		config.blend_multi_pass.ApplyTo(psel.ps);
		psel.fetch = ordered_fetch(SelectFetchPlan(psel.ps, fetch_unorm, fetch_mrt, fetch_rgba8), config.require_full_barrier);
		SetupPipeline(psel);
		SendHWDraw(config, draw_rt_clone, draw_rt, draw_ds_clone, depth_copy_source,
			config.require_one_barrier, config.require_full_barrier, psel.ps, psel.fetch);
	}

	if (config.alpha_second_pass.enable)
	{
		// cbuffer will definitely be dirty if aref changes, no need to check it
		if (config.cb_ps.FogColor_AREF.a != config.alpha_second_pass.ps_aref)
		{
			config.cb_ps.FogColor_AREF.a = config.alpha_second_pass.ps_aref;
			WriteToStreamBuffer(m_fragment_uniform_stream_buffer.get(), g_ps_cb_index,
				m_uniform_buffer_alignment, &config.cb_ps, sizeof(config.cb_ps));
		}

		psel.ps = config.alpha_second_pass.ps;
		psel.fetch = ordered_fetch(SelectFetchPlan(psel.ps, fetch_unorm, fetch_mrt, fetch_rgba8), config.alpha_second_pass.require_full_barrier);
		SetupPipeline(psel);
		OMSetColorMaskState(config.alpha_second_pass.colormask);
		if (config.blend.IsEffective(config.alpha_second_pass.colormask))
		{
			OMSetBlendState(config.blend.enable, s_gl_blend_factors[config.blend.src_factor],
				s_gl_blend_factors[config.blend.dst_factor], s_gl_blend_ops[config.blend.op],
				s_gl_blend_factors[config.blend.src_factor_alpha], s_gl_blend_factors[config.blend.dst_factor_alpha],
				config.blend.constant_enable, config.blend.constant);
		}
		else
		{
			OMSetBlendState();
		}
		SetupOM(config.alpha_second_pass.depth);
		SendHWDraw(config, draw_rt_clone, draw_rt, draw_ds_clone, depth_copy_source,
			config.alpha_second_pass.require_one_barrier, config.alpha_second_pass.require_full_barrier, psel.ps, psel.fetch);
	}

	if (primid_texture)
		Recycle(primid_texture);
	if (draw_rt_clone)
		Recycle(draw_rt_clone);
	if (draw_ds_clone)
		Recycle(draw_ds_clone);

	if (colclip_rt)
	{
		config.colclip_update_area = config.colclip_update_area.runion(config.drawarea);

		if ((config.colclip_mode == GSHWDrawConfig::ColClipMode::ResolveOnly || config.colclip_mode == GSHWDrawConfig::ColClipMode::ConvertAndResolve))
		{
			const GSVector2i size = config.rt->GetSize();
			const GSVector4 dRect(config.colclip_update_area);
			const GSVector4 sRect = dRect / GSVector4(size.x, size.y).xyxy();
			StretchRect(colclip_rt, sRect, config.rt, dRect, ShaderConvert::COLCLIP_RESOLVE, Nearest);
			Recycle(colclip_rt);

			g_gs_device->SetColorClipTexture(nullptr);
		}
	}
}

void GSDeviceOGL::FeedbackCopyAndBind(const GSHWDrawConfig& config,
	GSTexture* rt, GSTexture* rt_clone, GSTexture* ds, GSTexture* ds_clone, const GSVector4i& copyarea)
{
	if (rt_clone)
	{
		CopyRect(rt, rt_clone, copyarea, copyarea.left, copyarea.top);
		PSSetShaderResource(2, rt_clone);
		if (config.tex_hazard == GSHWDrawConfig::TEX_HAZARD_RT ||
			(config.tex && (config.tex == rt || config.tex == config.rt)))
			PSSetShaderResource(0, rt_clone);
	}
	if (ds_clone)
	{
		CopyRect(ds, ds_clone, copyarea, copyarea.left, copyarea.top);
		PSSetShaderResource(4, ds_clone);
		if (config.tex_hazard == GSHWDrawConfig::TEX_HAZARD_DEPTH ||
			(config.tex && (config.tex == ds || config.tex == config.ds || config.tex == config.ds_as_rt)))
			PSSetShaderResource(0, ds_clone);
	}
}

void GSDeviceOGL::FeedbackCopyAndBind(const GSHWDrawConfig& config,
	GSTexture* rt, GSTexture* rt_clone, GSTexture* ds, GSTexture* ds_clone,
	const GSVector4i& copyarea, const GSVector4i& samplearea)
{
	const GSVector4i rtsize = (rt ? rt : ds)->GetRect();

	if (config.tex_hazard != GSHWDrawConfig::TEX_HAZARD_NONE)
	{
		const GSVector4i union_rect = copyarea.runion(samplearea);
		const u32 size_union = union_rect.width() * union_rect.height();
		const u32 size_indiv = copyarea.width() * copyarea.height() + samplearea.width() * samplearea.height();

		if (size_union > size_indiv)
		{
			FeedbackCopyAndBind(config, rt, rt_clone, ds, ds_clone, ProcessCopyArea(rtsize, copyarea));
			FeedbackCopyAndBind(config, rt, rt_clone, ds, ds_clone, ProcessCopyArea(rtsize, samplearea));
		}
		else
		{
			FeedbackCopyAndBind(config, rt, rt_clone, ds, ds_clone, ProcessCopyArea(rtsize, union_rect));
		}
	}
	else
	{
		FeedbackCopyAndBind(config, rt, rt_clone, ds, ds_clone, ProcessCopyArea(rtsize, copyarea));
	}
}

void GSDeviceOGL::BindFeedbackTextures(const GSHWDrawConfig& config, GSTexture* colclip_rt)
{
	if (ShouldBindOGLColorFeedbackTexture(m_features, config))
		PSSetShaderResource(2, colclip_rt ? colclip_rt : config.rt);
	if (ShouldBindOGLDepthFeedbackTexture(m_features, config))
		PSSetShaderResource(4, GetOGLDepthFeedbackTexture(m_features, config));
}

void GSDeviceOGL::SendHWDraw(const GSHWDrawConfig& config, GSTexture* draw_rt_clone, GSTexture* draw_rt,
	GSTexture* draw_ds_clone, GSTexture* draw_ds, bool one_barrier, bool full_barrier,
	const PSSelector& ps, GLFramebufferFetchPlan fetch)
{
	const bool sampler_color = ps.IsFeedbackLoopRT() && fetch.Color() == GSFramebufferFetchBackend::None;
	const bool sampler_depth = ps.IsFeedbackLoopDepth() && fetch.Depth() == GLDepthFetch::Sampler;
	const bool attached_alias = config.tex && (config.tex == draw_rt || config.tex == config.rt || config.tex == draw_ds ||
		config.tex == config.ds || config.tex == config.ds_as_rt);
	const bool sampler_read = sampler_color || sampler_depth || attached_alias || config.tex_hazard != GSHWDrawConfig::TEX_HAZARD_NONE;
	// A colour-only snapshot read follows the barriers the renderer asked for: one snapshot for the draw, or
	// one per drawlist group of primitives that do not touch. Depth reads and sampled attachments keep the
	// snapshot per primitive below.
	const bool snapshot_per_barrier = sampler_color && !sampler_depth && !attached_alias && config.tex_hazard == GSHWDrawConfig::TEX_HAZARD_NONE &&
		(full_barrier ? (config.drawlist && !config.drawlist->empty() && config.drawlist_bbox &&
							config.drawlist_bbox->size() == config.drawlist->size()) :
						one_barrier);
	if (!m_features.texture_barrier && sampler_read && !snapshot_per_barrier)
	{
		// A copied depth/HDR/MRT read must observe prior primitives even if
		// the HW planner dropped colour-only barriers for ARM coherent fetch.
		const u32 step = config.indices_per_prim;
		pxAssert(step && config.nindices % step == 0);
		if (!step || config.nindices % step) return;
		for (u32 i = 0; i < config.nindices; i += step)
		{
			FeedbackCopyAndBind(config, draw_rt, draw_rt_clone, draw_ds, draw_ds_clone,
				config.drawarea, config.samplearea);
			Draw(config, i, step);
		}
		return;
	}
	if (!sampler_read && m_features.framebuffer_fetch_orders_overlap)
		one_barrier = full_barrier = false;

#ifdef PCSX2_DEVBUILD
	if ((one_barrier || full_barrier) && !(config.IsFeedbackLoopRT(config.ps) || config.IsFeedbackLoopDepth(config.ps))) [[unlikely]]
		Console.Warning("OpenGL: Possible unnecessary barrier detected.");
#endif

	if (full_barrier)
	{
		pxAssert(config.drawlist && !config.drawlist->empty());
		
		GL_PUSH("Split the draw");
#if defined(_DEBUG)
		// Check how draw call is split.
		std::map<size_t, size_t> frequency;
		for (const auto& it : *config.drawlist)
			++frequency[it];

		std::string message;
		for (const auto& it : frequency)
			message += " " + std::to_string(it.first) + "(" + std::to_string(it.second) + ")";

		GL_PERF("Split single draw (%d primitives) into %zu draws: consecutive draws(frequency):%s",
		        config.nindices / config.indices_per_prim, config.drawlist->size(), message.c_str());
#endif

		const u32 indices_per_prim = config.indices_per_prim;
		const u32 draw_list_size = static_cast<u32>(config.drawlist->size());

		if (m_features.texture_barrier)
			g_perfmon.Put(GSPerfMon::Barriers, draw_list_size);
		else
			pxAssert(config.drawlist_bbox && static_cast<u32>(config.drawlist_bbox->size()) == draw_list_size);

		if (!m_features.texture_barrier && config.tex_hazard != config.TEX_HAZARD_NONE)
			FeedbackCopyAndBind(config, draw_rt, draw_rt_clone, draw_ds, draw_ds_clone, config.samplearea);

		for (u32 n = 0, p = 0; n < draw_list_size; n++)
		{
			const u32 count = config.drawlist->at(n) * indices_per_prim;

			if (m_features.texture_barrier)
			{
				glTextureBarrier();
			}
			else
			{
				const GSVector4i bbox = config.drawlist_bbox->at(n).rintersect(config.drawarea);
				FeedbackCopyAndBind(config, draw_rt, draw_rt_clone, draw_ds, draw_ds_clone, bbox);
			}

			Draw(config, p, count);
			p += count;
		}

		return;
	}

	if (one_barrier)
	{
		if (m_features.texture_barrier)
		{
			g_perfmon.Put(GSPerfMon::Barriers, 1);
			glTextureBarrier();
		}
		else
		{
			FeedbackCopyAndBind(config, draw_rt, draw_rt_clone, draw_ds, draw_ds_clone,
				config.drawarea, config.samplearea);
		}
	}

	Draw(config);
}

// Note: used as a callback of DebugMessageCallback. Don't change the signature
void GSDeviceOGL::DebugMessageCallback(GLenum gl_source, GLenum gl_type, GLuint id, GLenum gl_severity, GLsizei gl_length, const GLchar* gl_message, const void* userParam)
{
	std::string message(gl_message, gl_length >= 0 ? gl_length : strlen(gl_message));
	std::string type, severity, source;
	switch (gl_type)
	{
		case GL_DEBUG_TYPE_ERROR_ARB               : type = "Error"; break;
		case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR_ARB : type = "Deprecated bhv"; break;
		case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR_ARB  : type = "Undefined bhv"; break;
		case GL_DEBUG_TYPE_PORTABILITY_ARB         : type = "Portability"; break;
		case GL_DEBUG_TYPE_PERFORMANCE_ARB         : type = "Perf"; break;
		case GL_DEBUG_TYPE_OTHER_ARB               : type = "Oth"; break;
		case GL_DEBUG_TYPE_PUSH_GROUP              : return; // Don't print message injected by myself
		case GL_DEBUG_TYPE_POP_GROUP               : return; // Don't print message injected by myself
		default                                    : type = "TTT"; break;
	}
	switch (gl_severity)
	{
		case GL_DEBUG_SEVERITY_HIGH_ARB   : severity = "High"; break;
		case GL_DEBUG_SEVERITY_MEDIUM_ARB : severity = "Mid"; break;
		case GL_DEBUG_SEVERITY_LOW_ARB    : severity = "Low"; break;
		default:
			if (id == 0xFEAD)
				severity = "Cache";
			else if (id == 0xB0B0)
				severity = "REG";
			else if (id == 0xD0D0)
				severity = "EXTRA";
			break;
	}
	switch (gl_source)
	{
		case GL_DEBUG_SOURCE_API_ARB             : source = "API"; break;
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM_ARB   : source = "WINDOW"; break;
		case GL_DEBUG_SOURCE_SHADER_COMPILER_ARB : source = "COMPILER"; break;
		case GL_DEBUG_SOURCE_THIRD_PARTY_ARB     : source = "3rdparty"; break;
		case GL_DEBUG_SOURCE_APPLICATION_ARB     : source = "Application"; break;
		case GL_DEBUG_SOURCE_OTHER_ARB           : source = "Others"; break;
		default                                  : source = "???"; break;
	}

	// Don't spam noisy information on the terminal
	if (gl_severity != GL_DEBUG_SEVERITY_NOTIFICATION && gl_source != GL_DEBUG_SOURCE_APPLICATION)
	{
		Console.Error("T:%s\tID:%d\tS:%s\t=> %s", type.c_str(), GSState::s_n, severity.c_str(), message.c_str());
	}
}

#ifdef ENABLE_OGL_DEBUG
static int s_debugGroupDepth = 0;
#endif
void GSDeviceOGL::PushDebugGroup(const char* fmt, ...)
{
#ifdef ENABLE_OGL_DEBUG
	if (!glPushDebugGroup || !GSConfig.UseDebugDevice)
		return;

	std::va_list ap;
	va_start(ap, fmt);
	const std::string buf(StringUtil::StdStringFromFormatV(fmt, ap));
	va_end(ap);

	if (!buf.empty())
	{
		glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0xBAD, -1, buf.c_str());

		// Make sure the calls succeed first.
		if (glGetError() == GL_NO_ERROR)
			s_debugGroupDepth++;
	}
#endif
}

void GSDeviceOGL::PopDebugGroup()
{
#ifdef ENABLE_OGL_DEBUG
	if (!glPopDebugGroup || !GSConfig.UseDebugDevice || (s_debugGroupDepth <= 0))
		return;

	glPopDebugGroup();
	s_debugGroupDepth--;
#endif
}

void GSDeviceOGL::InsertDebugMessage(DebugMessageCategory category, const char* fmt, ...)
{
#ifdef ENABLE_OGL_DEBUG
	if (!glDebugMessageInsert || !GSConfig.UseDebugDevice)
		return;

	GLenum type, id, severity;
	switch (category)
	{
	case GSDevice::DebugMessageCategory::Cache:
			type = GL_DEBUG_TYPE_OTHER;
			id = 0xFEAD;
			severity = GL_DEBUG_SEVERITY_NOTIFICATION;
		break;
	case GSDevice::DebugMessageCategory::Reg:
		type = GL_DEBUG_TYPE_OTHER;
		id = 0xB0B0;
		severity = GL_DEBUG_SEVERITY_NOTIFICATION;
		break;
	case GSDevice::DebugMessageCategory::Debug:
		type = GL_DEBUG_TYPE_OTHER;
		id = 0xD0D0;
		severity = GL_DEBUG_SEVERITY_NOTIFICATION;
		break;
	case GSDevice::DebugMessageCategory::Message:
		type = GL_DEBUG_TYPE_ERROR;
		id = 0xDEAD;
		severity = GL_DEBUG_SEVERITY_MEDIUM;
		break;
	case GSDevice::DebugMessageCategory::Performance:
	default:
		type = GL_DEBUG_TYPE_PERFORMANCE;
		id = 0xFEE1;
		severity = GL_DEBUG_SEVERITY_NOTIFICATION;
		break;
	}

	std::va_list ap;
	va_start(ap, fmt);
	const std::string buf(StringUtil::StdStringFromFormatV(fmt, ap));
	va_end(ap);
	if (!buf.empty())
		glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, type, id, severity, buf.size(), buf.c_str());
#endif
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
#include "GLFramebufferFetchTests.inl"
#include "GLFramebufferFetchPlanTests.inl"
#include "GLFramebufferFetchPixelTests.inl"
#include "GLFramebufferFetchPlannerTests.inl"
#endif

void GSDeviceOGL::SetGameIdentity(const std::string& serial,u32 crc) { m_shader_cache.SetGame(serial,crc); }
void GSDeviceOGL::PrepareShaderCacheClear() { /* DeleteAll empties registered live packs in place. */ }
void GSDeviceOGL::RequestShaderCacheFlush() { m_shader_cache.RequestFlush(); }
