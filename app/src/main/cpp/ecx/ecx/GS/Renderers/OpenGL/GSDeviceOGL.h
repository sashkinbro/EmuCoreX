// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/OpenGL/GLProgram.h"
#include "GS/Renderers/OpenGL/GLShaderCache.h"
#include "GS/Renderers/OpenGL/GLState.h"
#include "GS/Renderers/OpenGL/GLFramebufferFetchPlan.h"
#include "GS/Renderers/OpenGL/GLStreamBuffer.h"
#include "GS/Renderers/OpenGL/GSTextureOGL.h"
#include "GS/GS.h"

#include "common/HashCombine.h"

#include <deque>
#include <unordered_set>

class GLContext;

class GSDepthStencilOGL
{
	bool m_depth_enable;
	GLenum m_depth_func;
	bool m_depth_mask;
	// Note front face and back might be split but it seems they have same parameter configuration
	bool m_stencil_enable;
	GLenum m_stencil_func;
	GLenum m_stencil_spass_dpass_op;

public:
	GSDepthStencilOGL()
		: m_depth_enable(false)
		, m_depth_func(GL_ALWAYS)
		, m_depth_mask(0)
		, m_stencil_enable(false)
		, m_stencil_func(0)
		, m_stencil_spass_dpass_op(GL_KEEP)
	{
	}

	void EnableDepth() { m_depth_enable = true; }
	void EnableStencil() { m_stencil_enable = true; }

	void SetDepth(GLenum func, bool mask)
	{
		m_depth_func = func;
		m_depth_mask = mask;
	}
	void SetStencil(GLenum func, GLenum pass)
	{
		m_stencil_func = func;
		m_stencil_spass_dpass_op = pass;
	}

	void SetupDepth()
	{
		if (GLState::depth != m_depth_enable)
		{
			GLState::depth = m_depth_enable;
			if (m_depth_enable)
				glEnable(GL_DEPTH_TEST);
			else
				glDisable(GL_DEPTH_TEST);
		}

		if (m_depth_enable)
		{
			if (GLState::depth_func != m_depth_func)
			{
				GLState::depth_func = m_depth_func;
				glDepthFunc(m_depth_func);
			}
			if (GLState::depth_mask != m_depth_mask)
			{
				GLState::depth_mask = m_depth_mask;
				glDepthMask((GLboolean)m_depth_mask);
			}
		}
	}

	void SetupStencil()
	{
		if (GLState::stencil != m_stencil_enable)
		{
			GLState::stencil = m_stencil_enable;
			if (m_stencil_enable)
				glEnable(GL_STENCIL_TEST);
			else
				glDisable(GL_STENCIL_TEST);
		}

		if (m_stencil_enable)
		{
			// Note: here the mask control which bitplane is considered by the operation
			if (GLState::stencil_func != m_stencil_func)
			{
				GLState::stencil_func = m_stencil_func;
				glStencilFunc(m_stencil_func, 1, 1);
			}
			if (GLState::stencil_pass != m_stencil_spass_dpass_op)
			{
				GLState::stencil_pass = m_stencil_spass_dpass_op;
				glStencilOp(GL_KEEP, GL_KEEP, m_stencil_spass_dpass_op);
			}
		}
	}

	bool IsMaskEnable() { return m_depth_mask != GL_FALSE; }
};

class GSDeviceOGL final : public GSDevice
{
public:
    void SetGameIdentity(const std::string& serial,u32 crc) override;
    void PrepareShaderCacheClear() override;
    void RequestShaderCacheFlush() override;
	using VSSelector = GSHWDrawConfig::VSSelector;
	using PSSelector = GSHWDrawConfig::PSSelector;
	using PSSamplerSelector = GSHWDrawConfig::SamplerSelector;
	using OMDepthStencilSelector = GSHWDrawConfig::DepthStencilSelector;
	using OMColorMaskSelector = GSHWDrawConfig::ColorMaskSelector;

	enum TextureUnit : u32
	{
		TEXTURE_TEXTURE,
		TEXTURE_PALETTE,
		TEXTURE_RT,
		TEXTURE_PRIMID,
		TEXTURE_DEPTH,
	};

	struct alignas(16) ProgramSelector
	{
		PSSelector ps;
		VSSelector vs;
		GLFramebufferFetchPlan fetch;
		u8 pad[14];

		// Compare only the meaningful key fields, matching ProgramSelectorHash. BitEqual()
		// memcmp'd all 32 bytes including padding, so logically identical selectors could hash
		// to the same bucket yet fail equality, making m_programs.find() miss.
		__fi bool operator==(const ProgramSelector& p) const
		{
			return (vs.key == p.vs.key && ps.key_hi == p.ps.key_hi && ps.key_lo == p.ps.key_lo && fetch == p.fetch);
		}
		__fi bool operator!=(const ProgramSelector& p) const { return !(*this == p); }
	};
	static_assert(sizeof(ProgramSelector) == 32, "Program selector is 32 bytes");
	static_assert(offsetof(ProgramSelector, pad) + sizeof(ProgramSelector::pad) == sizeof(ProgramSelector));

	struct ProgramSelectorHash
	{
		__fi std::size_t operator()(const ProgramSelector& p) const noexcept
		{
			std::size_t h = 0;
			HashCombine(h, p.vs.key, p.ps.key_hi, p.ps.key_lo, p.fetch.key);
			return h;
		}
	};

private:
	static constexpr u8 NUM_TIMESTAMP_QUERIES = 5;
	static constexpr u8 NUM_PIPELINE_STATISTICS_QUERIES = 5;

	std::unique_ptr<GLContext> m_gl_context;
	bool m_is_gles = false;
	bool m_has_clip_control = false;

	struct
	{
		bool rewrite_boolean_negation : 1; ///< Qualcomm proprietary GL compiler negated-boolean workaround
		bool scalarize_vector_bitwise_and : 1; ///< ARM/Imagination proprietary GL compiler miscompiles vector bitwise AND
		bool store_bitwise_negation_in_temporary : 1; ///< ARM/Imagination proprietary GL compiler needs ~x stored in a temporary
		bool buggy_pbo              : 1; ///< Avoid PBOs and just use glTextureSubImage2D with immediate data
		bool broken_blend_coherency : 1; ///< Issue on Nvidia GPUs where some blend modes don't seem to be properly coherent, see comment in RenderHW
	} m_bugs;

	bool m_disable_download_pbo = false;
	GLFramebufferFetchCaps m_fetch_caps;
	GLFramebufferFetchPlan SelectFetchPlan(const PSSelector& ps, bool color0_unorm, bool mrt, bool color0_rgba8 = true) const;
	bool SupportsFetchPlan(GLFramebufferFetchPlan fetch) const;

	GLuint m_fbo = 0; // frame buffer container
	GLuint m_fbo_read = 0; // frame buffer container only for reading
	GLuint m_fbo_write = 0;	// frame buffer container only for writing

	std::unique_ptr<GLStreamBuffer> m_texture_upload_buffer;

	std::unique_ptr<GLStreamBuffer> m_vertex_stream_buffer;
	std::unique_ptr<GLStreamBuffer> m_index_stream_buffer;
	std::unique_ptr<GLStreamBuffer> m_expand_index_stream_buffer;
	std::unique_ptr<GLStreamBuffer> m_vertex_push_constants_stream_buffer;
	GLuint m_dummy_vao = 0;
	GLuint m_expand_ibo = 0;
	GLuint m_vao = 0;
	GLuint m_expand_vao = 0;
	GLenum m_draw_topology = 0;

	std::unique_ptr<GLStreamBuffer> m_vertex_uniform_stream_buffer;
	std::unique_ptr<GLStreamBuffer> m_fragment_uniform_stream_buffer;
	GLint m_uniform_buffer_alignment = 0;

	struct
	{
		GLProgram ps[2]; // program object
	} m_merge_obj;

	struct
	{
		GLProgram ps[NUM_INTERLACE_SHADERS]; // program object
	} m_interlace;

	struct
	{
		std::string vs;
		std::vector<GLProgram> ps; // program object
		GLuint ln = 0; // sampler object
		GLuint pt = 0; // sampler object
		GSDepthStencilOGL* dss = nullptr;
		GSDepthStencilOGL* dss_write = nullptr;
	} m_convert;

	GLProgram& GetConvertProgram(ShaderConvertSelector shader)
	{
		return m_convert.ps[shader.Index()];
	}

	GLProgram& GetConvertProgram(ShaderConvert shader)
	{
		return m_convert.ps[ShaderConvertSelector(shader).Index()];
	}

	GLProgram m_present[static_cast<int>(PresentShader::Count) * 2]; // [shader * 2 + with the colour settings]

	struct
	{
		GLProgram ps;
	} m_fxaa;

	struct
	{
		GSDepthStencilOGL* dss = nullptr;
		GLProgram primid_ps[4];
	} m_date;

	struct
	{
		GLProgram ps;
	} m_shadeboost;

	struct
	{
		GLProgram upscale_ps;
		GLProgram sharpen_ps;
	} m_cas;

	struct
	{
		GLProgram ps;
		GLuint vao = 0;
		bool use_bind_vertex_buffer = false; ///< GLES 3.1: use glBindVertexBuffer to emulate base vertex
	} m_imgui;

	GLuint m_ps_ss[1 << 8];
	GSDepthStencilOGL* m_om_dss[1 << 5] = {};
	std::unordered_map<ProgramSelector, GLProgram, ProgramSelectorHash> m_programs;
	ProgramSelector m_last_tfx_program_selector = {};
	GLProgram* m_last_tfx_program = nullptr;
	GLShaderCache m_shader_cache;

	// Learned TFX program set. Programs seen in a session are replayed from the
	// binary cache at the start of the next session, so GL stops compiling them
	// mid-gameplay (the context is thread-affine, workers are not possible).
	static constexpr u32 MAX_LEARNED_TFX_PROGRAMS = 4096;

	void LoadLearnedTFXPrograms();
	void WarmupLearnedTFXPrograms();
	void SaveLearnedTFXPrograms();
	void RecordLearnedTFXProgram(const ProgramSelector& p);

	std::unordered_set<ProgramSelector, ProgramSelectorHash> m_learned_programs_set;
	std::deque<ProgramSelector> m_learned_programs_order;
	bool m_learned_programs_dirty = false;
	u64 m_driver_hash = 0;

	GLuint m_palette_ss = 0;

	std::array<GLuint, NUM_TIMESTAMP_QUERIES> m_timestamp_queries = {};
	float m_accumulated_gpu_time = 0.0f;
	u8 m_read_timestamp_query = 0;
	u8 m_write_timestamp_query = 0;
	u8 m_waiting_timestamp_queries = 0;
	bool m_timestamp_query_started = false;
	bool m_gpu_timing_enabled = false;

	std::array<std::array<GLuint, 2>, NUM_PIPELINE_STATISTICS_QUERIES> m_pipeline_statistics_queries = {};
	GPUPipelineStatistics m_accumulated_gpu_pipeline_statistics = {};
	u8 m_read_pipeline_statistics_query = 0;
	u8 m_write_pipeline_statistics_query = 0;
	u8 m_waiting_pipeline_statistics_queries = 0;
	bool m_pipeline_statistics_query_started = false;
	bool m_gpu_pipeline_statistics_enabled = false;
	bool m_gpu_pipeline_statistics_supported = false;

	GSHWDrawConfig::VSConstantBuffer m_vs_cb_cache;
	GSHWDrawConfig::VSPushConstants m_vs_pc_cache;
	GSHWDrawConfig::PSConstantBuffer m_ps_cb_cache;

	std::string m_shader_tfx_vgs;
	std::string m_shader_tfx_fs;

	bool CheckFeatures();

	void SetSwapInterval();
	void DestroyResources();

	void CreateTimestampQueries();
	void DestroyTimestampQueries();
	void PopTimestampQuery();
	void KickTimestampQuery();

	GSTexture* CreateSurface(GSTexture::Usage usage, int width, int height, int levels, GSTexture::Format format) override;

	void CreatePipelineStatisticsQueries();
	void DestroyPipelineStatisticsQueries();
	void PopPipelineStatisticsQuery();
	void KickPipelineStatisticsQuery();

	void DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const GSRegPMODE& PMODE, const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter) override;
	void DoMerge(GSTexture* sTex[3], GSVector4* sRect, GSTexture* dTex, GSVector4* dRect, const MergeTopBand* top_band, const GSRegPMODE& PMODE, const GSRegEXTBUF& EXTBUF, u32 c, const Filter filter) override;
	void DoInterlace(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, ShaderInterlace shader, Filter filter, const InterlaceConstantBuffer& cb) override;

	bool CompileFXAAProgram();
	void DoFXAA(GSTexture* sTex, GSTexture* dTex) override;

	bool DoApplyShaderChain(GSTexture* sTex, GSTexture* dTex) override;

	/// librashader filter chain state. The handle is void* rather than
	/// libra_gl_filter_chain_t so this header doesn't need librashader.h — that header
	/// only exists when the Rust toolchain built the lib (ARMSX2_HAS_LIBRASHADER).
	/// The chain is rebuilt only when the preset path changes: creating it compiles the
	/// whole slang chain, while the per-frame call is just draw submission.
	void* m_shader_chain = nullptr;
	std::string m_shader_chain_preset;
	bool m_shader_chain_failed = false;
	size_t m_shader_frame_count = 0;
	/// Last parameter-override generation pushed into m_shader_chain. Zeroed whenever the
	/// chain is (re)created, because a new chain starts at the preset's initial values and
	/// has to be re-fed regardless of whether the store changed.
	u64 m_shader_param_generation = 0;
	void DestroyShaderChain();
	void ApplyShaderChainParams();
	/// The chain binds its own program/VAO/FBO/textures and does not put them back, so
	/// GLState's cache would go stale behind our back. Re-pushes what it clobbers.
	void RestoreGLStateAfterShaderChain();

	bool CompileShadeBoostProgram();
	void DoShadeBoost(GSTexture* sTex, GSTexture* dTex, const float params[4]) override;

	bool CreateCASPrograms();
	bool DoCAS(GSTexture* sTex, GSTexture* dTex, bool sharpen_only, const std::array<u32, NUM_CAS_CONSTANTS>& constants) override;

	bool CreateImGuiProgram();
	void RenderImGui();
	void RenderBlankFrame();

	// True only when the EGL surface actually has a drawable extent. ANGLE reports the real
	// size in the context's window info, which can be zero while the Android surface isn't
	// laid out yet; issuing default-framebuffer work (glClear/SwapBuffers) then drops into
	// the Vulkan driver's AcquireNextImage, which faults on some drivers (MTK).
	bool HasDrawableSurface() const;

	// Rate limit for the "skipping present, no drawable surface" diagnostic on Android.
	u64 m_last_skip_present_log_time = 0;

	void OMAttachRt(GSTexture* rt = nullptr);
	void OMAttachDsAsRt(GSTexture* ds_as_rt = nullptr);
	void OMAttachDs(GSTexture* ds = nullptr);
	void OMSetFBO(GLuint fbo);

	void DrawStretchRect(const GSVector4& sRect, const GSVector4& dRect, const GSVector2i& ds);

protected:
	using GSDevice::DoStretchRect; // Suppress overloaded virtual function warning
	virtual void DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect,
		ShaderConvertSelector shader, Filter filter) override;
public:
	GSDeviceOGL();
	virtual ~GSDeviceOGL();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static void TestFramebufferFetch(void (*check)(bool, const char*));
	void TestFramebufferFetchPlanProof(void (*check)(bool, const char*));
	void TestFramebufferFetchPixelProof(void (*check)(bool, const char*));
	void TestFramebufferFetchPlannerProof(void (*check)(bool, const char*));
#endif
	static std::vector<GSAdapterInfo> GetAdapterInfo();

	__fi static GSDeviceOGL* GetInstance() { return static_cast<GSDeviceOGL*>(g_gs_device.get()); }

	// Used by OpenGL, so the same calling convention is required.
	static void GLAPIENTRY DebugMessageCallback(GLenum gl_source, GLenum gl_type, GLuint id, GLenum gl_severity, GLsizei gl_length, const GLchar* gl_message, const void* userParam);

	__fi bool IsDownloadPBODisabled() const { return m_disable_download_pbo; }
	__fi bool IsGLESDevice() const { return m_is_gles; }
	__fi u32 GetFBORead() const { return m_fbo_read; }
	__fi u32 GetFBOWrite() const { return m_fbo_write; }
	__fi GLStreamBuffer* GetTextureUploadBuffer() const { return m_texture_upload_buffer.get(); }
	void CommitClear(GSTexture* t, bool use_write_fbo);

	RenderAPI GetRenderAPI() const override;
	bool HasSurface() const override;

	bool Create(GSVSyncMode vsync_mode, bool allow_present_throttle) override;
	void Destroy() override;

	bool UpdateWindow() override;
	void ResizeWindow(u32 new_window_width, u32 new_window_height, float new_window_scale) override;
	bool SupportsExclusiveFullscreen() const override;
	void DestroySurface() override;
	std::string GetDriverInfo() const override;

	void SetVSyncMode(GSVSyncMode mode, bool allow_present_throttle) override;

	PresentResult BeginPresent(bool frame_skip) override;
	void EndPresent() override;

	bool SetGPUTimingEnabled(bool enabled) override;
	float GetAndResetAccumulatedGPUTime() override;
	bool SetGPUPipelineStatisticsEnabled(bool enabled) override;
	GPUPipelineStatistics GetAndResetAccumulatedGPUPipelineStatistics() override;

	void DrawPrimitive();
	void DrawIndexedPrimitive();
	void DrawIndexedPrimitive(int offset, int count);
	void DrawIndexedPrimitiveVSExpand(int offset, int count, bool vs_indexing, int vs_indexing_expansion);
	void Draw(const GSHWDrawConfig& config);
	void Draw(const GSHWDrawConfig& config, int offset, int count);

	std::unique_ptr<GSDownloadTexture> CreateDownloadTexture(u32 width, u32 height, GSTexture::Format format) override;

	GSTexture* InitPrimDateTexture(GSTexture* rt, const GSVector4i& area, SetDATM datm);

	void CopyRect(GSTexture* sTex, GSTexture* dTex, const GSVector4i& r, u32 destX, u32 destY) override;

	void PushDebugGroup(const char* fmt, ...) override;
	void PopDebugGroup() override;
	void InsertDebugMessage(DebugMessageCategory category, const char* fmt, ...) override;

	// BlitRect *does* mess with GL state, be sure to re-bind.
	void BlitRect(GSTexture* sTex, const GSVector4i& r, const GSVector2i& dsize, bool at_origin, Filter filter);

	void DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, const GLProgram& ps, Filter filter);
	void DoStretchRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, const GLProgram& ps, bool alpha_blend, OMColorMaskSelector cms, Filter filter);
	void PresentRect(GSTexture* sTex, const GSVector4& sRect, GSTexture* dTex, const GSVector4& dRect, PresentShader shader, float shaderTime, Filter filter) override;
	void UpdateCLUTTexture(GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, GSTexture* dTex, u32 dOffset, u32 dSize) override;
	void ConvertToIndexedTexture(GSTexture* sTex, float sScale, u32 offsetX, u32 offsetY, u32 SBW, u32 SPSM, GSTexture* dTex, u32 DBW, u32 DPSM) override;
	void FilteredDownsampleTexture(GSTexture* sTex, GSTexture* dTex, u32 downsample_factor, const GSVector2i& clamp_min, const GSVector4& dRect) override;

	void DrawMultiStretchRects(const MultiStretchRect* rects, u32 num_rects, GSTexture* dTex, ShaderConvertSelector shader) override;
	void DoMultiStretchRects(const MultiStretchRect* rects, u32 num_rects, const GSVector2& ds);

	void DoRenderHW(GSHWDrawConfig& config) override;
	void FeedbackCopyAndBind(const GSHWDrawConfig& config,
		GSTexture* rt, GSTexture* rt_clone, GSTexture* ds, GSTexture* ds_clone, const GSVector4i& copyarea);
	void FeedbackCopyAndBind(const GSHWDrawConfig& config,
		GSTexture* rt, GSTexture* rt_clone, GSTexture* ds, GSTexture* ds_clone,
		const GSVector4i& copyarea, const GSVector4i& samplearea);
	void BindFeedbackTextures(const GSHWDrawConfig& config, GSTexture* colclip_rt);
	void SendHWDraw(const GSHWDrawConfig& config, GSTexture* draw_rt_clone, GSTexture* draw_rt,
		GSTexture* draw_ds_clone, GSTexture* draw_ds, bool one_barrier, bool full_barrier,
		const PSSelector& ps, GLFramebufferFetchPlan fetch);

	void SetupDATE(GSTexture* rt, GSTexture* ds, SetDATM datm, const GSVector4i& bbox);

	void IASetVAO(GLuint vao);
	void IASetPrimitiveTopology(GLenum topology);
	void IASetVertexBuffer(const void* vertices, size_t count, size_t align_multiplier = 1);
	void IASetIndexBuffer(const void* index, size_t count);
	void SetIndexBuffer(std::unique_ptr<GLStreamBuffer>& buffer, const void* index, size_t count);
	void VSSetIndexBuffer(const void* index, size_t count);
	void VSSetPushConstants(u32 base_vertex, u32 base_index = 0, bool force_update = false);

	void PSSetShaderResource(int i, GSTexture* sr);
	void PSSetSamplerState(GLuint ss);
	void ClearSamplerCache() override;

	void OMSetDepthStencilState(GSDepthStencilOGL* dss);
	void OMSetBlendState(bool enable = false, GLenum src_factor = GL_ONE, GLenum dst_factor = GL_ZERO, GLenum op = GL_FUNC_ADD,
		GLenum src_factor_alpha = GL_ONE, GLenum dst_factor_alpha = GL_ZERO, bool is_constant = false, u8 constant = 0);
	void OMSetRenderTargets(GSTexture* rt, GSTexture* ds_as_rt, GSTexture* ds, const GSVector4i* scissor = nullptr);
	void OMSetColorMaskState(OMColorMaskSelector sel = OMColorMaskSelector());
	void OMUnbindTexture(GSTextureOGL* tex);

	void SetViewport(const GSVector2i& viewport);
	void SetScissor(const GSVector4i& scissor);

	bool CreateTextureFX();
	std::string GetShaderSource(const std::string_view entry, GLenum type, const std::string_view glsl_h_code,
		const std::string_view macro_sel = std::string_view());
	std::string GenGlslHeader(const std::string_view entry, GLenum type, const std::string_view macro);
	std::string GenGlslHeader(const std::string_view entry, GLenum type, const std::string_view macro, GLFramebufferFetchPlan fetch, bool dual_source = false);
	std::string GetVSSource(VSSelector sel);
	std::string GetPSSource(const PSSelector& sel);
	std::string GetPSSource(const PSSelector& sel, GLFramebufferFetchPlan fetch);
	GLuint CreateSampler(PSSamplerSelector sel);
	GSDepthStencilOGL* CreateDepthStencil(OMDepthStencilSelector dssel);

	GLProgram& GetTFXProgram(const ProgramSelector& psel);
	void SetupPipeline(const ProgramSelector& psel);
	void WarmupCommonTFXPrograms();
	void SetupSampler(PSSamplerSelector ssel);
	void SetupOM(OMDepthStencilSelector dssel);
	GLuint GetSamplerID(PSSamplerSelector ssel);
	GLuint GetPaletteSamplerID();
};
