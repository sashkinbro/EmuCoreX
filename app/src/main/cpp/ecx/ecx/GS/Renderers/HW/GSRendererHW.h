// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once
#include "GS/Renderers/Common/GSNativeTexelGridPolicy.h"

#include "GSTextureCache.h"
#include "GS/Renderers/HW/GSDrawAlphaMask.h"
#include "GS/Renderers/Common/GSFunctionMap.h"
#include "GS/Renderers/Common/GSBlendCarry.h"
#include "GS/Renderers/Common/GSRenderer.h"
#include "GS/Renderers/Common/GSSwPrimRender.h"
#include "GS/Renderers/Common/GSShaderEnums.h"
#include "GS/Renderers/SW/GSTextureCacheSW.h"
#include "GS/GSState.h"
#include "GS/MultiISA.h"

class GSRendererHW;
MULTI_ISA_DEF(class GSRendererHWFunctions;)
MULTI_ISA_DEF(void GSRendererHWPopulateFunctions(GSRendererHW& renderer);)

class GSHwHack;

enum ClearType
{
	NotClear,
	NormalClear,
	ClearWithDraw
};

class GSRendererHW : public GSRenderer
{
	MULTI_ISA_FRIEND(GSRendererHWFunctions);
	friend GSHwHack;

public:
	static constexpr int MAX_FRAMEBUFFER_HEIGHT = 1280;

private:
	static constexpr float SSR_UV_TOLERANCE = 1.0f;

	using GSC_Ptr = bool(*)(GSRendererHW& r, int& skip);	// GSC - Get Skip Count
	using OI_Ptr = bool(*)(GSRendererHW& r, GSTexture* rt, GSTexture* ds, GSTextureCache::Source* t); // OI - Before draw
	using MV_Ptr = bool(*)(GSRendererHW& r); // MV - Move

	// We modify some of the context registers to optimize away unnecessary operations.
	// Instead of messing with the real context, we copy them and use those instead.
	struct HWCachedCtx
	{
		GIFRegTEX0 TEX0;
		GIFRegTEXA TEXA;
		GIFRegCLAMP CLAMP;
		GIFRegTEST TEST;
		GIFRegFRAME FRAME;
		GIFRegZBUF ZBUF;

		__ri bool DepthRead() const { return TEST.ZTE && (TEST.ZTST == ZTST_GEQUAL || TEST.ZTST == ZTST_GREATER); }

		__ri bool DepthWrite() const
		{
			if (TEST.ATE && TEST.ATST == ATST_NEVER &&
				TEST.AFAIL != AFAIL_ZB_ONLY)
			{
				return false;
			}

			if (TEST.ZTE && TEST.ZTST == ZTST_NEVER)
			{
				return false;
			}

			return ZBUF.ZMSK == 0 && TEST.ZTE != 0;
		}
	};

	// Require special argument
	bool OI_BlitFMV(GSTextureCache::Target* _rt, GSTextureCache::Source* t, const GSVector4i& r_draw);
	bool TryGSMemClear(bool no_rt, bool preserve_rt, bool invalidate_rt, u32 rt_end_bp, bool no_ds,
		bool preserve_z, bool invalidate_z, u32 ds_end_bp);
	void ClearGSLocalMemory(const GSOffset& off, const GSVector4i& r, u32 vert_color);
	bool DetectDoubleHalfClear(bool& no_rt, bool& no_ds);
	bool DetectStripedDoubleClear(bool& no_rt, bool& no_ds);
	bool DetectRedundantBufferClear(bool& no_rt, bool& no_ds, u32 fm_mask);
	bool TryTargetClear(GSTextureCache::Target* rt, GSTextureCache::Target* ds, bool preserve_rt_color, bool preserve_depth);
	void SetNewFRAME(u32 bp, u32 bw, u32 psm);
	void SetNewZBUF(u32 bp, u32 psm);

	u16 Interpolate_UV(float alpha, int t0, int t1);
	float alpha0(int L, int X0, int X1);
	float alpha1(int L, int X0, int X1);
	void SwSpriteRender();
	bool CanUseSwSpriteRender();
	int IsScalingDraw(GSTextureCache::Source* src, bool no_gaps);
	ClearType IsConstantDirectWriteMemClear();
	u32 GetConstantDirectWriteMemClearColor() const;
	u32 GetConstantDirectWriteMemClearDepth() const;
	bool IsReallyDithered() const;
	bool AreAnyPixelsDiscarded() const;
	bool IsDiscardingDstColor();
	bool IsDiscardingDstRGB();
	bool IsDiscardingDstAlpha() const;
	bool TextureCoversWithoutGapsNotEqual();

	using PS_ATST = GSShader::PS_ATST;
	using PS_AFAIL = GSShader::PS_AFAIL;

	enum class CLUTDrawTestResult
	{
		NotCLUTDraw,
		CLUTDrawOnCPU,
		CLUTDrawOnGPU,
	};

	enum ShuffleProcessing
	{
		SHUFFLE_READ = 1,
		SHUFFLE_WRITE,
		SHUFFLE_READWRITE,
	};

	struct DATEOptions
	{
		bool enabled;
		bool barrier;
		bool primid;
		bool stencil_one;
	};

	enum class TextureShuffleType
	{
		None,
		Copy,
		Offset,
		RegionRepeat8,
		RegionRepeat16,
		Reverse,
		Swizzle,
		SwizzleTex32,
		TwoPixel,
		GappedSwizzle,
		HackShuffle,
	};

	enum TextureShuffleChannels : u32
	{
		TextureShuffleChannels_None = 0x0,
		TextureShuffleChannels_RedToBlue = 0x1,
		TextureShuffleChannels_BlueToRed = 0x2,
		TextureShuffleChannels_GreenToAlpha = 0x4,
		TextureShuffleChannels_AlphaToGreen = 0x8,
		TextureShuffleChannels_RedCopy = 0x10,
		TextureShuffleChannels_GreenCopy = 0x20,
		TextureShuffleChannels_BlueCopy = 0x40,
		TextureShuffleChannels_AlphaCopy = 0x80,
		TextureShuffleChannels_BlueToAlpha = 0x100,

		TextureShuffleChannels_ReadRed = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_RedCopy,
		TextureShuffleChannels_ReadGreen = TextureShuffleChannels_GreenToAlpha | TextureShuffleChannels_GreenCopy,
		TextureShuffleChannels_ReadBlue = TextureShuffleChannels_BlueToRed | TextureShuffleChannels_BlueCopy |
		                                  TextureShuffleChannels_BlueToAlpha,
		TextureShuffleChannels_ReadAlpha = TextureShuffleChannels_AlphaToGreen | TextureShuffleChannels_AlphaCopy,

		TextureShuffleChannels_WriteRed = TextureShuffleChannels_BlueToRed | TextureShuffleChannels_RedCopy,
		TextureShuffleChannels_WriteGreen = TextureShuffleChannels_AlphaToGreen | TextureShuffleChannels_GreenCopy,
		TextureShuffleChannels_WriteBlue = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_BlueCopy,
		TextureShuffleChannels_WriteAlpha = TextureShuffleChannels_GreenToAlpha | TextureShuffleChannels_AlphaCopy |
		                                    TextureShuffleChannels_BlueToAlpha,

		TextureShuffleChannels_ReadRedGreen = TextureShuffleChannels_ReadRed | TextureShuffleChannels_ReadGreen,
		TextureShuffleChannels_ReadBlueAlpha = TextureShuffleChannels_ReadBlue | TextureShuffleChannels_ReadAlpha,

		TextureShuffleChannels_WriteRedGreen = TextureShuffleChannels_WriteRed | TextureShuffleChannels_WriteGreen,
		TextureShuffleChannels_WriteBlueAlpha = TextureShuffleChannels_WriteBlue | TextureShuffleChannels_WriteAlpha,

		TextureShuffleChannels_ShuffleAcross = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_GreenToAlpha |
		                                       TextureShuffleChannels_BlueToRed | TextureShuffleChannels_AlphaToGreen |
		                                       TextureShuffleChannels_BlueToAlpha,

		TextureShuffleChannels_SameGroup = TextureShuffleChannels_BlueToAlpha,
	};

	struct TextureShuffleInfo
	{
		TextureShuffleType type = TextureShuffleType::None;
		TextureShuffleChannels channels = TextureShuffleChannels_None;
		bool real_16_bit_source = false;

		operator bool() const
		{
			return type != TextureShuffleType::None;
		}

		void Disable()
		{
			type = TextureShuffleType::None;
		}

		bool SameGroupShuffle() const
		{
			return (channels & TextureShuffleChannels_SameGroup) != 0;
		}
	};

	bool HasEEUpload(GSVector4i r);
	CLUTDrawTestResult PossibleCLUTDraw();
	CLUTDrawTestResult PossibleCLUTDrawAggressive();
	bool CanUseSwPrimRender(bool no_rt, bool no_ds, bool draw_sprite_tex);
	bool (*SwPrimRender)(GSRendererHW&, bool invalidate_tc, bool add_ee_transfer);

	template <bool linear>
	void RoundSpriteOffset();

	bool SnapSpriteEdgesToPixelGrid();
	void CorrectSpriteCoverageForUpscale(GSTextureCache::Target* rt);

	void DrawPrims(GSTextureCache::Target* rt, GSTextureCache::Target* ds, GSTextureCache::Source* tex, const TextureMinMaxResult& tmm);

	void ResetStates();
	void HandleFlatShadedVertices();
	bool SetupIA(float target_scale, float sx, float sy, bool req_vert_backup, const bool no_rt);
	void EmulateTextureShuffleAndFbmask(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	u8 DecideExactAlphaMaskDrop(const GSTextureCache::Target* rt, u32 fbmask);
	void ResolveHeldAlphaMask();
	u32 RequestedAlphaFbMask() const
	{
		return GSDrawAlphaMask::AsRequested(m_exact_alpha_drop_fbmask_a, m_conf.ps.fbmask != 0,
			static_cast<u32>(m_conf.cb_ps.FbMask.a));
	}
	bool AllDepthTestsPassOnClearedTarget(const GSTextureCache::Target* ds);
	u32 EmulateChannelShuffle(GSTextureCache::Target* src, bool test_only, GSTextureCache::Target* rt = nullptr);
	void EmulateBlending(int rt_alpha_min, int rt_alpha_max, DATEOptions& date_options, GSTextureCache::Target* rt,
		bool can_scale_rt_alpha, bool& new_rt_alpha_scale);
	__fi bool EmulateBlendingWithIdentity(int blend_alpha_min, int blend_alpha_max, DATEOptions& date_options,
		GSTextureCache::Target* rt, bool can_scale_rt_alpha, bool& new_scale_rt_alpha);
	__fi void CarryBlendBeforeSubmit(GSTextureCache::Target* rt, GSTextureCache::Target* ds, bool identity);
	__fi void InvalidateBlendCarry();
	void ResolveColClip(GSTextureCache::Target* rt);
	void FinishColClip();
	__fi void SubmitHardwareDraw();
	__fi void SubmitDrawPrims(GSTextureCache::Target* rt, GSTextureCache::Target* ds, bool identity);
	int m_exact_alpha_drop_fbmask_a = GSDrawAlphaMask::NothingDropped;

	// An exact alpha-mask decision held over the blend selection. While fbmask is non-zero the
	// shader has no mask but the blend decisions read the barrier that mask would have required,
	// so the blend road cannot move because of the decision. ResolveHeldAlphaMask() settles it.
	// Reset per draw by ResetStates().
	struct HeldAlphaMask
	{
		u32 fbmask = 0; ///< FBMSK as the draw asked for it; zero means nothing is held
		u32 ps_fbmask = 0; ///< the shader's four-channel nibble for that mask
		bool substitute = false; ///< what is held is the substitution, not the drop
		/// The two constants a standing substitution hands the shader. Applied in
		/// ResolveHeldAlphaMask() rather than at the framebuffer-mask site, so a substitution
		/// that gets put back leaves the constant buffer exactly as it found it.
		GSDrawAlphaMask::Substitution substitution;
	};
	HeldAlphaMask m_held_alpha_mask;

	GSTexture* m_date_chain_rt = nullptr;
	u8 m_date_chain_datm = 0;
	bool m_date_draw_shares_copy = false;
	GSBlendCarry::Donor m_blend_carry;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	void (*m_blend_carry_capture)(const GSHWDrawConfig&,void*) = nullptr;
	void* m_blend_carry_capture_context = nullptr;
#endif
	void CleanupDraw(bool invalidate_temp_src);

	bool DrawReadsTexelsAsColours() const;
    void EmulateTextureSampler(const GSTextureCache::Target* rt, const GSTextureCache::Target* ds,
		GSTextureCache::Source* tex, const TextureMinMaxResult& tmm, GSDevice::RecycledTexture& src_copy);
	void HandleTextureHazards(const GSTextureCache::Target* rt, const GSTextureCache::Target* ds,
		const GSTextureCache::Source* tex, const TextureMinMaxResult& tmm, GSTextureCache::SourceRegion& source_region,
		bool& target_region, GSVector2i& unscaled_size, float& scale, GSDevice::RecycledTexture& src_copy);
	bool HazardCopyCoversSampling(const GSTextureCache::Target* rt, const GSTextureCache::Target* ds,
		const GSTextureCache::Source* tex, const GSVector4& copied_rect, const GSVector2i& copy_size,
		const GSVector2i& scaled_copy_size, float scale);
	bool CanUseTexIsFB(const GSTextureCache::Target* rt, const GSTextureCache::Source* tex,
		const TextureMinMaxResult& tmm);

	void EmulateZbuffer(const GSTextureCache::Target* ds);
	void EmulateAA1(float target_scale);
	static void GetAlphaTestConfigPS(const u32 atst, const u8 aref, const bool invert_test, PS_ATST& ps_atst_out, float& aref_out);
	void EmulateAlphaTest(DATEOptions& date_options);
	void EmulateAlphaTestSecondPass();
	void ConfigureDepthFeedback(bool rov_depth = false);

	void CalculateAlphaRange(GSTextureCache::Target* rt, GSTextureCache::Target* ds, DATEOptions& date_options,
		int& blend_alpha_min, int& blend_alpha_max, int& rt_new_alpha_min, int& rt_new_alpha_max, GSAlphaKnownBits::Known& rt_new_alpha_known, bool& rt_new_alpha_via_union);
	void DetermineAlphaScaling(GSTextureCache::Target* rt, GSTextureCache::Source* tex,
		bool req_source_update, int rt_new_alpha_max, bool& can_scale_rt_alpha, bool& new_scale_rt_alpha);

	bool EmulateDATEEarlyFail(DATEOptions& date, GSTextureCache::Target* rt);
	void EmulateDATESelectMethod(DATEOptions& date, GSTextureCache::Target* rt, int& blend_alpha_min, int& blend_alpha_max);
	void EmulateDATEGetConfig(DATEOptions& date, bool scale_rt_alpha, GSDevice::RecycledTexture& temp_ds);

	void EmulateDither();
	u32 GetDitherPhase(const GIFRegDIMX& DIMX, float scale);
	u64 m_dither_phase_dimx = 0;
    bool m_source_is_native_texels = false;
	float m_dither_phase_scale = -1.0f;
	u32 m_dither_phase = 0;

	void DetermineVSConfig(GSTextureCache::Target* rt, float rtscale, const GSVector2i& rtsize,
		const GSVector2i& unscaled_size, float& vs_scale_x, float& vs_scale_y);
	void DetermineBarriers(GSTextureCache::Target* rt, GSTextureCache::Source* tex);

	void GetForcedROVUsage(bool& color_cov, bool& depth_rov);
	void DetermineROVUsage(GSTextureCache::Target* rt, GSTextureCache::Target* ds);
	void ConfigureROV(bool color_rov, bool depth_rov);
	void ConvertTextureTypeROV(GSTextureCache::Target* rt, GSTextureCache::Target* ds);
	void ConvertTextureTypeROVSingle(GSTextureCache::Target* tgt, bool shader_write);

	void SetTCOffset();
	bool IsFastStencilShadowDraw() const;
	bool m_fast_stencil_shadow = false;
	bool IsColClipCounterDraw() const;
	bool SetupStencilCounterDraw(GSTextureCache::Target* rt);
	std::vector<u16> m_stencil_counter_indices;
	std::vector<u8> m_stencil_counter_signs;
	bool NextDrawColClip() const;
	bool IsPossibleChannelShuffle() const;
	bool IsPageCopy() const;
	bool NextDrawMatchesShuffle() const;

	bool IsSplitTextureShuffle(GIFRegTEX0& rt_TEX0, GSVector4i& valid_area);
	void FixSplitTextureShuffleState();
	GSVector4i GetSplitTextureShuffleDrawRect() const;
	u32 GetEffectiveTextureShuffleFbmsk() const;
	template<u32 primclass, bool fst>
	TextureShuffleInfo DetectTextureShuffleImpl();
	void SyncTextureShuffleCompatibility();
	void DetectTextureShuffle();
	void DetectTextureShuffleSecondPass(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	template<u32 primclass, bool fst>
	void ConvertSpriteTextureShuffleImpl(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	void ConvertSpriteTextureShuffle(GSTextureCache::Target* rt, GSTextureCache::Source* tex);

	static u32 Convert32BitTo16BitMask(u32 m);

	static GSVector4i GetDrawRectForPages(u32 bw, u32 psm, u32 num_pages);
	bool IsSinglePageDraw() const;
	bool TryToResolveSinglePageFramebuffer(GIFRegFRAME& FRAME, bool only_next_draw);

	bool IsSplitClearActive() const;
	bool CheckNextDrawForSplitClear(const GSVector4i& r, u32* pages_covered_by_this_draw) const;
	bool IsStartingSplitClear();
	bool ContinueSplitClear();
	void FinishSplitClear();

	bool NeedsBlending();
	bool IsRTWritten();
	bool IsDepthAlwaysPassing();
	bool IsUsingCsInBlend();
	bool IsUsingAsInBlend();

	// CRC Hacks
	bool IsBadFrame();
	GSC_Ptr m_gsc = nullptr;
	OI_Ptr m_oi = nullptr;
	MV_Ptr m_mv = nullptr;
	int m_skip = 0;
	int m_skip_offset = 0;

	TextureShuffleInfo m_texture_shuffle_info;

	u32 m_split_texture_shuffle_pages = 0;
	u32 m_split_texture_shuffle_pages_high = 0;
	u32 m_split_texture_shuffle_start_FBP = 0;
	u32 m_split_texture_shuffle_start_TBP = 0;
	u32 m_split_texture_shuffle_fbw = 0;

	u32 m_last_channel_shuffle_fbmsk = 0;
	u32 m_last_channel_shuffle_fbp = 0;
	u32 m_last_channel_shuffle_tbp = 0;
	u32 m_last_channel_shuffle_end_block = 0;
	bool m_channel_shuffle_rebuilt_quad = false;
	bool m_sprite_edge_clamp = false;
	std::vector<GSVector2> m_sprite_edge_limits;
	u32 m_channel_shuffle_width = 0;
	GSVector4i m_channel_shuffle_src_valid = GSVector4i::zero();
	bool m_full_screen_shuffle = false;

	GSTextureCache::Target* m_last_rt;

	GSTexture* m_cached_ds_as_rt = nullptr;
	GSVector2i m_cached_ds_as_rt_size = GSVector2i(0, 0);

	GIFRegFRAME m_split_clear_start = {};
	GIFRegZBUF m_split_clear_start_Z = {};
	u32 m_split_clear_pages = 0;
	u32 m_split_clear_color = 0;

	bool m_userhacks_tcoffset = false;
	bool m_force_synchronous_local_readback = false;
	float m_userhacks_tcoffset_x = 0.0f;
	float m_userhacks_tcoffset_y = 0.0f;

	GSVector2i m_lod = {};

	GIFRegALPHA m_optimized_blend = {}; // Save for ROV setup

	GSHWDrawConfig m_conf = {};
	HWCachedCtx m_cached_ctx;

	// software sprite renderer state
	GSSwPrimRenderState m_sw_prim;

public:
	GSRendererHW();
	virtual ~GSRendererHW() override;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static void TestDepthFloor(void (*check)(bool, const char*));
	static void TestFeedbackBlendStages(void (*check)(bool, const char*));
	static void TestBlendCarry(void (*check)(bool, const char*));
	static void TestProvokingFallback(void (*check)(bool, const char*));
	static void TestStencilCounter(void (*check)(bool,const char*));
	static void TestNativeGeometry(void (*check)(bool, const char*));
	static void TestExactAlphaMask(void (*check)(bool, const char*));
	static void TestLargeST(void (*check)(bool, const char*));
	static void TestChannelShuffleGeometry(void (*check)(bool, const char*));
	static void TestTextureShuffleParity(void (*check)(bool, const char*));
	static void TestHazardCopyCoverage(void (*check)(bool, const char*));
	static void TestChannelShuffleHazards(void (*check)(bool, const char*));
	static void TestMaliDirtyRectUnion(void (*check)(bool, const char*));
	static bool PrepareBlendCarryGPU(GSTexture* target, const GSVertex* vertices, const u16* indices,
		GSHWDrawConfig* legacy, GSHWDrawConfig* carried, bool interpolate);
#endif

	__fi static GSRendererHW* GetInstance() { return static_cast<GSRendererHW*>(g_gs_renderer.get()); }
	GSSwPrimRenderState& GetSwPrimState() { return m_sw_prim; }
	__fi HWCachedCtx* GetCachedCtx() { return &m_cached_ctx; }
	__fi u32 GetLastChannelShuffleFBP() { return m_last_channel_shuffle_fbp; }
	void Destroy() override;

	void UpdateRenderFixes() override;

	bool CanUpscale() override;
	float GetUpscaleMultiplier() override;
	void Lines2Sprites();
	bool VerifyIndices();
	void ExpandLineIndices();
	enum class LineRunResult { Converted, NothingLit, Refused };
	LineRunResult LinesToPixelRuns(bool aa1);
	bool AA1LineExpandsAboveNative(float target_scale);
	void SnapPointsToNativePixel();
	bool GetAgreedSpriteTexelSteps(GSNativeTexelStep& step_u, GSNativeTexelStep& step_v) const;
	GSVector4 RealignTargetTextureCoordinate(const GSTextureCache::Source* tex);
	void ApplyNativeWTexOffset(const GSTextureCache::Source* tex, const GSTextureCache::Target* rt,
		const GSTextureCache::Target* ds, GSVector2& texture_offset);
	GSVector4i ComputeBoundingBoxRT(const GSVector2i& rtsize, float rtscale);
	GSVector4i ComputeBoundingBoxTex(const GSVector2i& texsize, const GSVector4i& coverage, const GSVector4i& region, float texscale);
	void MergeSprite(GSTextureCache::Source* tex);
	float GetTextureScaleFactor() override;
	GSVector2i GetValidSize(const GSTextureCache::Source* tex = nullptr, const bool is_shuffle = false);
	GSVector2i GetTargetSize(const GSTextureCache::Source* tex = nullptr, const bool can_expand = true, const bool is_shuffle = false);

	void Reset(bool hardware_reset) override;
	void UpdateSettings(const EcxConfig::GSOptions& old_config) override;
	void VSync(u32 field, bool registers_written, bool idle_frame) override;

	GSTexture* GetOutput(int i, float& scale, int& y_offset) override;
	GSTexture* GetFeedbackOutput(float& scale) override;
	void InvalidateVideoMem(const GIFRegBITBLTBUF& BITBLTBUF, const GSVector4i& r) override;
	void InvalidateLocalMem(const GIFRegBITBLTBUF& BITBLTBUF, const GSVector4i& r, bool clut = false) override;
	void Move() override;
	bool HasMoveHook() const override { return m_mv != nullptr; }
	bool DrawClearsScanMask() const override;
	bool WeaveAllowed() const override;
	/// A target is about to be copied to hold its alpha in the other way. False: a part of a group must not do that.
	bool WeaveLetsConvertAlpha(const GSTextureCache::Target* target, bool scaled, bool to_draw);
	bool WeaveReadsTarget(const GIFRegTEX0& TEX0, const GSVector4i& texels) const;
	void WeaveTargetUpdated(const GSTextureCache::Target* target, const GSTextureCache::Target::DrawnState& before);
	bool WeaveDrawWasPlain() override;
	void WeaveBeginPart(u32 part) override;
	bool WeaveEndPart(u32 part, u32 vertices, bool holds) override;
	bool WeaveEmit(const GSDrawWeave::Step* steps, u32 count) override;
	void WeaveDone() override;
	bool m_weave_taken = false; // every part of the group so far was one plain draw
	/// What a part's state was chosen by. Were it another by the end of the group, then the later pieces of that
	/// layer would have been drawn in another way.
	struct WeaveGround
	{
		const GSTextureCache::Target* target;
		int alpha_min, alpha_max;
		GSAlphaKnownBits::Known alpha_known;
		bool alpha_range, alpha_scale;
		bool Holds() const;
	};
	std::vector<WeaveGround> m_weave_grounds;
	void WeaveReliesOn(const GSTextureCache::Target* target);
	/// What the parts of a group note about the targets, to be taken back when its pieces are drawn one by one after
	/// all: they would choose other ways to draw by what later pieces have done.
	struct WeaveTarget
	{
		GSTextureCache::Target* target;
		GSTextureCache::Target::DrawnState state;
	};
	std::vector<WeaveTarget> m_weave_targets;
	u32 m_weave_part = 0;
	void WeaveTakeBack();
	/// How far all pieces of a part reach together would make a target larger before its time, and the pieces before that
	/// would be drawn at another scale of the clip space: rounded differently. The group is given up then, untouched.
	bool WeaveRefusesGrowth(bool grows);
	void Draw() override;

	void PurgeTextureCache(bool sources, bool targets, bool hash_cache) override;
	void ReadbackTextureCache() override;

	GSTexture* LookupPaletteSource(u32 CBP, u32 CPSM, u32 CBW, GSVector2i& offset, float* scale, const GSVector2i& size) override;

	/// Called by the texture cache to know for certain whether there is a channel shuffle.
	bool TestChannelShuffle(GSTextureCache::Target* src);

	/// Returns true if the Frame and TEX0 are sharing channels
	bool ChannelsSharedTEX0FRAME();

	/// Returns true if the specified texture address matches the frame or Z buffer.
	bool IsTBPFrameOrZ(u32 tbp, bool frame_only = false);

	/// Returns true if the draws appear to be a manual deswizzle.
	void HandleManualDeswizzle();

	/// Offsets the current draw, used for RT-in-RT. Offsets are relative to the *current* FBP, not the new FBP.
	void OffsetDraw(s32 fbp_offset, s32 zbp_offset, s32 xoffset, s32 yoffset);

	/// Replaces vertices with the specified fullscreen quad.
	void ReplaceVerticesWithSprite(const GSVector4i& unscaled_rect, const GSVector4i& unscaled_uv_rect,
		const GSVector2i& unscaled_size, const GSVector4i& scissor);
	void ReplaceVerticesWithSprite(const GSVector4i& unscaled_rect, const GSVector2i& unscaled_size);

	/// Starts a HLE'ed hardware draw, which can be further customized by the caller.
	GSHWDrawConfig& BeginHLEHardwareDraw(
		GSTexture* rt, GSTexture* ds, float rt_scale, GSTexture* tex, float tex_scale, const GSVector4i& unscaled_rect);

	/// Submits a previously set up HLE hardware draw, copying any textures as needed if there's hazards.
	void EndHLEHardwareDraw(bool force_copy_on_hazard = false);

	/// Compute the drawlist (if not already present) and bounding boxes for the current draw.
	std::size_t ComputeDrawlistGetSize(float scale);

	/// Create a temporary color clone of depth for depth feedback (DX12 and GL only right now)
	void StartDepthAsRTFeedback();
	void CleanupDepthAsRTFeedback();

	bool IsCoverageAlphaSupported() override;
};
