// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/GSDrawWeave.h"
#include "GS/GSState.h"
#include "GS/GSUtil.h"

#include "common/AlignedMalloc.h"
#include "common/Assertions.h"

#include <cmath>
#include <cstring>
#include <span>

using namespace GSDrawWeave;

GSDrawWeave::Buffers::Buffers()
{
	vb.maxcount = MAX_VERTICES;
	vb.buff = static_cast<GSVertex*>(_aligned_malloc(sizeof(GSVertex) * (MAX_VERTICES + 3), 32));
	vb.buff_copy = static_cast<GSVertex*>(_aligned_malloc(sizeof(GSVertex) * (MAX_VERTICES + 3), 32));
	ib.buff = static_cast<u16*>(_aligned_malloc(sizeof(u16) * (MAX_VERTICES + 3) * 6, 32));
	if (!vb.buff || !vb.buff_copy || !ib.buff)
		pxFailRel("GS: failed to allocate the buffers of grouped draws");
}

GSDrawWeave::Buffers::~Buffers()
{
	_aligned_free(vb.buff);
	_aligned_free(vb.buff_copy);
	_aligned_free(ib.buff);
}

GSVector2i GSDrawWeave::MipLevels(const GIFRegTEX1& TEX1, const GSVector2& lod, bool fst)
{
	const int interpolation = (TEX1.MMIN & 1) + 1; // 1: round, 2: tri
	int k = (TEX1.K + 8) >> 4;
	int lcm = TEX1.LCM;
	const int mxl = std::min<int>(static_cast<int>(TEX1.MXL), 6);
	GSVector2i levels;

	if (static_cast<int>(lod.x) >= mxl)
	{
		k = mxl; // set lod to max level
		lcm = 1; // constant lod
	}
	if (fst)
		lcm = 1;

	if (lcm == 1)
	{
		levels.x = std::max<int>(k, 0);
		levels.y = levels.x;
	}
	else
	{
		if (interpolation == 2)
		{
			// Mipmap Linear. Both layers are sampled, only take the big one
			levels.x = std::max<int>(static_cast<int>(std::floor(lod.x)), 0);
		}
		else
		{
			// On GS lod is a fixed float number 7:4 (4 bit for the frac part). A bigger margin on rounding avoids
			// 1 undrawn pixels around the edge which trigger the load of the big layer.
			if (std::ceil(lod.x) < lod.y)
				levels.x = std::max<int>(static_cast<int>(std::round(lod.x + 0.0625 + 0.01)), 0);
			else
				levels.x = std::max<int>(static_cast<int>(std::round(lod.x + 0.0625)), 0);
		}
		levels.y = std::max<int>(static_cast<int>(std::ceil(lod.y)), 0);
	}
	levels.x = std::min<int>(levels.x, mxl);
	levels.y = std::min<int>(levels.y, mxl);
	return levels;
}

namespace
{
	// Whether BYTES bytes are the same: for so few a call of memcmp costs more than the comparison.
	template <size_t BYTES>
	__forceinline bool SameBytes(const void* a, const void* b)
	{
		static_assert(BYTES >= 16);
		const u8* const x = static_cast<const u8*>(a);
		const u8* const y = static_cast<const u8*>(b);
		uint8x16_t other = veorq_u8(vld1q_u8(x + BYTES - 16), vld1q_u8(y + BYTES - 16));
		for (size_t i = 0; i + 16 < BYTES; i += 16)
			other = vorrq_u8(other, veorq_u8(vld1q_u8(x + i), vld1q_u8(y + i)));
		return vmaxvq_u32(vreinterpretq_u32_u8(other)) == 0;
	}

	__forceinline bool SameContext(const GSDrawingContext& a, const GSDrawingContext& b)
	{
		static_assert(offsetof(GSDrawingContext, TEX1) == 16 && offsetof(GSDrawingContext, CLAMP) == 24 &&
		              offsetof(GSDrawingContext, ZBUF) == 88);
		// Without levels K and L say nothing, and games change them for each piece.
		const u64 tex1 = a.TEX1.U64 ^ b.TEX1.U64;
		if (tex1 != 0 && (a.TEX1.MXL != 0 || (tex1 & TEX1_REG_MASK & ~TEX1_LEVEL_MASK) != 0))
			return false;
		return SameBytes<16>(&a, &b) && SameBytes<72>(&a.CLAMP, &b.CLAMP);
	}
} // namespace

namespace GSDrawWeave
{
	bool SameRegisters(const GSDrawingEnvironment& a, const GSDrawingEnvironment& b)
	{
		// The part that nearly always tells first.
		const u32 ctx = b.PRIM.CTXT;
		if (((a.PRIM.U64 ^ b.PRIM.U64) | (a.CTXT[ctx].TEX0.U64 ^ b.CTXT[ctx].TEX0.U64)) != 0)
			return false;
		return SameBytes<offsetof(GSDrawingEnvironment, BITBLTBUF)>(&a, &b) && SameContext(a.CTXT[0], b.CTXT[0]) && SameContext(a.CTXT[1], b.CTXT[1]);
	}
} // namespace GSDrawWeave

namespace
{
	bool SameClut(const GSBackQueue::ClutLoadRecord& a, const GSBackQueue::ClutLoadRecord& b)
	{
		return a.TEX0.U64 == b.TEX0.U64 && a.TEXCLUT.U64 == b.TEXCLUT.U64;
	}
} // namespace

u64 GSState::WeaveKind() const
{
	// Called right after m_vt.Update(), so these are the numbers that Draw() would see.
	const int alpha_min = m_vt.m_min.c.a, alpha_max = m_vt.m_max.c.a;
	const u32 max_z = 0xFFFFFFFFu >> (GSLocalMemory::m_psm[m_context->ZBUF.PSM].fmt * 8);
	u64 kind = 0;
	u32 at = 0;
	const auto bits = [&kind, &at](u64 value, u32 count) {
		kind |= (value & ((1ull << count) - 1)) << at;
		at += count;
	};
	// First the one that WeaveRunParts() asks for: whether PrimitiveOverlap() would say that nothing overlaps.
	bits(m_vertex.next < 4 || (m_index.tail == 6 && TwoTrianglesAreQuad()), 1);
	bits(alpha_max <= 128, 1);
	bits(alpha_max < 128, 1);
	bits(alpha_min >= 128, 1);
	bits(alpha_min == alpha_max, 1);
	bits((m_vt.m_max.c > GSVector4i::zero()).mask() & 0x1111, 13);
	bits(static_cast<u32>(GSVector4i(m_vt.m_min.p).z) >= (1u << 23), 1);
	bits(static_cast<u32>(GSVector4i(m_vt.m_max.p).z) > max_z, 1);
	if (PRIM->TME)
	{
		bits(m_vt.m_accurate_stq, 1);
		bits(m_vt.IsLinear(), 1);
		bits(m_vt.IsRealLinear(), 1);
		bits(m_vt.IsFilterCrossover(), 1);
		if (m_context->TEX1.MXL > 0)
		{
			const bool mipmap = m_context->TEX1.MMIN >= 2 && m_context->TEX1.MMIN <= 5 && m_vt.m_lod.y > 0;
			const GSVector2i levels = mipmap ? GSDrawWeave::MipLevels(m_context->TEX1, m_vt.m_lod, PRIM->FST) : GSVector2i(0, 0);
			bits(mipmap, 1);
			bits(levels.x, 3);
			bits(levels.y, 3);
		}
	}
	pxAssert(at <= 64);
	return kind;
}

bool GSState::WeaveAlphaHolds(const Part& part)
{
	// The alpha of the texture is only known after Draw(): with it a piece may be on another side of the numbers
	// that the way to blend is chosen by than the whole is.
	const auto side = [this](u8 vertex_min, u8 vertex_max) {
		const auto [min, max] = SourceAlpha(vertex_min, vertex_max, m_texture_alpha.first, m_texture_alpha.second);
		const u32 one = PRIM->ABE && m_context->ALPHA.C == 0 && min == max ? min + 1 : 0; // blends by a constant
		return static_cast<u32>(max == 0) | (max < 128) << 1 | (max <= 128) << 2 | (min < 128) << 3 | (min <= 128) << 4 | one << 5;
	};
	const std::span<const Piece> pieces(part.pieces.get(), part.piece_count);
	u8 alpha_min = 255, alpha_max = 0;
	for (const Piece& piece : pieces)
	{
		alpha_min = std::min(alpha_min, piece.alpha_min);
		alpha_max = std::max(alpha_max, piece.alpha_max);
	}
	const u32 whole = side(alpha_min, alpha_max);
	u32 last = ~0u;
	for (const Piece& piece : pieces)
	{
		const u32 alpha = piece.alpha_min | piece.alpha_max << 8;
		if (alpha != last && side(piece.alpha_min, piece.alpha_max) != whole)
			return false;
		last = alpha;
	}
	return true;
}

GSVector4i GSState::WeaveTexels(GIFRegTEX0 TEX0, GIFRegCLAMP CLAMP, int level)
{
	const Part& part = m_weave->parts[m_weave->making];
	const std::span<const Piece> pieces(part.pieces.get(), part.piece_count);
	const GSVertexBuff saved_vertex = m_vertex;
	const GSIndexBuff saved_index = m_index;
	const auto saved_min = m_vt.m_min, saved_max = m_vt.m_max;
	const GSVector4i saved_r = m_r;
	const NoGapsType saved_gaps = m_primitive_covers_without_gaps;
	const bool saved_union = m_primitive_union_covers_rect;
	const GSVector4 scale(1.0f / static_cast<float>(1 << level));
	std::vector<u16> indices;
	GSVector4i texels = GSVector4i::zero();
	for (const Piece& piece : pieces)
	{
		indices.resize(piece.indices);
		for (u32 i = 0; i < piece.indices; i++)
			indices[i] = static_cast<u16>(part.indices[piece.index + i] - piece.vertex);
		m_vertex.buff = part.vertices.get() + piece.vertex; // nothing here writes to them
		m_vertex.tail = piece.vertices;
		m_vertex.next = piece.next;
		m_index.buff = indices.data();
		m_index.tail = piece.indices;
		m_vt.m_min.p = piece.corners.xyzw(saved_min.p);
		m_vt.m_max.p = piece.corners.zwzw(saved_max.p);
		m_vt.m_min.t = piece.texels.xyzw(saved_min.t) * scale;
		m_vt.m_max.t = piece.texels.zwzw(saved_max.t) * scale;
		// As Draw() does it.
		m_r = GSVector4i((piece.corners + GSVector4(0.4f)).round<Round_NearestInt>());
		m_r = m_r.blend8(m_r + GSVector4i::cxpr(0, 0, 1, 1), (m_r.xyxy() == m_r.zwzw())).rintersect(m_context->scissor.in);
		m_quad_check_valid = m_quad_check_valid_shuffle = false;
		CalculatePrimitiveCoversWithoutGaps(false);
		texels = texels.runion(GetTextureMinMax(TEX0, CLAMP, m_vt.IsLinear(), false).coverage);
	}
	m_vertex = saved_vertex;
	m_index = saved_index;
	m_vt.m_min = saved_min;
	m_vt.m_max = saved_max;
	m_r = saved_r;
	m_primitive_covers_without_gaps = saved_gaps;
	m_primitive_union_covers_rect = saved_union;
	m_quad_check_valid = m_quad_check_valid_shuffle = false;
	return texels;
}

bool GSState::WeaveMatches(const Slot& slot) const
{
	return slot.valid && slot.cluts == m_weave->clut_loads && slot.backed_up_ctx == m_backed_up_ctx &&
	       slot.flush_reason == static_cast<int>(m_state_flush_reason) && slot.packed_uv_hack_flag == m_isPackedUV_HackFlag &&
	       SameRegisters(slot.env, m_prev_env) && SameRegisters(slot.next_env, m_env) &&
	       (slot.cluts == 0 || SameClut(slot.clut, m_weave->clut)) &&
	       slot.priv.dispfb_fbp[0] == m_draw_priv.dispfb_fbp[0] && slot.priv.dispfb_fbp[1] == m_draw_priv.dispfb_fbp[1] &&
	       slot.priv.display_enabled[0] == m_draw_priv.display_enabled[0] &&
	       slot.priv.display_enabled[1] == m_draw_priv.display_enabled[1] && slot.priv.field_render == m_draw_priv.field_render;
}

bool GSState::WeaveClutIsApart(const Slot& slot) const
{
	// The palette of a layer is read once for all its pieces, so no piece may draw over it.
	const State& w = *m_weave;
	for (u32 i = 0; i < w.period; i++)
	{
		const Slot& drawn = w.slots[w.order[MAX_LAYERS - 1 - i]];
		const GSDrawingContext& ctx = drawn.env.CTXT[drawn.env.PRIM.CTXT];
		const GSVector4i area(0, 0, ctx.SCISSOR.SCAX1 + 1, ctx.SCISSOR.SCAY1 + 1);
		const GIFRegTEX0& clut = slot.clut.TEX0;
		if (clut.CSM != 0 || ctx.FRAME.FBW == 0)
			return false;
		const GSVector4i palette(0, 0, 16, 16);
		if (GSLocalMemory::HasOverlap(clut.CBP, 1, clut.CPSM, palette, ctx.FRAME.Block(), ctx.FRAME.FBW, ctx.FRAME.PSM, area) ||
			GSLocalMemory::HasOverlap(clut.CBP, 1, clut.CPSM, palette, ctx.ZBUF.Block(), ctx.FRAME.FBW, ctx.ZBUF.PSM, area))
			return false;
	}
	return true;
}

bool GSState::WeaveIsReady() const
{
	const State& w = *m_weave;
	if (w.period == 0 || w.repeats < w.period || w.rest != 0)
		return false;
	for (u32 i = 0; i < w.period; i++)
	{
		const Slot& slot = w.slots[w.order[MAX_LAYERS - 1 - i]];
		if (!slot.plain || slot.cluts > 1 || (slot.cluts == 1 && !WeaveClutIsApart(slot)))
			return false;
	}
	return true;
}

bool GSState::WeaveTakeClut(const GSBackQueue::ClutLoadRecord& rec)
{
	if (!m_weave || m_weave->running)
		return false;
	State& w = *m_weave;
	if (w.clut_loads == 0 && !w.clut_waits && (w.waiting_count != 0 || WeaveIsReady()))
	{
		const Slot& next = w.slots[w.order[MAX_LAYERS - w.period]];
		if (next.cluts == 1 && SameClut(next.clut, rec) && WeaveAllowed())
		{
			w.clut = rec;
			w.clut_loads = 1;
			w.clut_waits = true;
			return true;
		}
	}
	FlushWeave();
	w.clut = rec;
	w.clut_loads++;
	return false;
}

void GSState::WeaveMoveToEnd(u32 position)
{
	std::rotate(m_weave->order + position, m_weave->order + position + 1, m_weave->order + MAX_LAYERS);
}

bool GSState::WeaveTake(u64 draw_serial)
{
	State& w = *m_weave;
	const u32 position = MAX_LAYERS - w.period;
	const bool triangles = GSUtil::GetPrimClass(PRIM->PRIM) == GS_TRIANGLE_CLASS && !PRIM->AA1;

	if ((w.waiting_count != 0 || WeaveIsReady()) && triangles && WeaveAllowed() && m_index.tail != 0 &&
		WeaveMatches(w.slots[w.order[position]]))
	{
		// Draw() would refresh the live scissor of the draw's context.
		m_env.CTXT[PRIM->CTXT].UpdateScissor();
		m_vt.Update(m_vertex.buff, m_index.buff, m_vertex.tail, m_index.tail, GS_TRIANGLE_CLASS);
		const bool bounded = m_fused_trace.Covers(m_vertex.tail, m_index.tail, GSFusedVertexTrace::Key(*PRIM));
		const u32 layer = w.waiting_count % w.period;
		const u32 vertices = m_vertex.tail; // those that no index names have a say in whether the depth is flat
		const u64 kind = WeaveKind();
		u32 part = 0;
		while (part < w.part_count && (w.parts[part].layer != layer || w.parts[part].kind != kind))
			part++;
		// A draw of one depth gets its texture coordinates rounded, which a draw of many does not. Its depth has to
		// come out the same without the short ways for flat ones, too.
		const GSVector4i min_z(m_vt.m_min.p), max_z(m_vt.m_max.p);
		const bool same_depth = !m_vt.m_eq.z || !m_context->TEST.ZTE ||
			((static_cast<u32>(min_z.z) >= (1u << 23) || (m_context->ZBUF.ZMSK && m_context->TEST.ZTST != ZTST_GREATER)) &&
				static_cast<u32>(max_z.z) <= (0xFFFFFFFFu >> (GSLocalMemory::m_psm[m_context->ZBUF.PSM].fmt * 8)));
		const bool rounds_texels = same_depth && RoundsTexels();
		if (rounds_texels)
			RoundTexels();
		if (same_depth && part < MAX_PARTS && (layer != 0 || w.rounds.Count() < MAX_ROUNDS) &&
			(part == w.part_count || (w.parts[part].vertex_count + vertices <= MAX_VERTICES &&
										 w.parts[part].index_count + m_index.tail <= MAX_INDICES)) &&
			vertices <= MAX_VERTICES && m_index.tail <= MAX_INDICES)
		{
			Part& to = w.parts[part];
			if (part == w.part_count)
			{
				w.part_count++;
				const u8 slot = w.order[position];
				to.Start(kind, layer, slot, w.slots[slot].env.PRIM);
			}
			static_assert(sizeof(GSVertex) == 32);
			GSVertex* const out = to.vertices.get() + to.vertex_count;
#pragma clang loop vectorize(disable) unroll(disable)
			for (u32 i = 0; i < vertices; i++)
				out[i] = m_vertex.buff[i];
			AddToIndices(to.indices.get() + to.index_count, m_index.buff, m_index.tail, to.vertex_count);

			w.waiting[w.waiting_count++] = {part, to.piece_count};
			Piece& piece = to.pieces[to.piece_count++];
			piece.vertex = to.vertex_count;
			piece.index = to.index_count;
			piece.vertices = vertices;
			piece.indices = m_index.tail;
			piece.next = m_vertex.next;
			piece.rect = temp_draw_rect;
			piece.native_rect = temp_native_draw_rect;
			piece.serial = draw_serial;
			piece.bounds = m_fused_trace.acc;
			piece.corners = m_vt.m_min.p.xyxy(m_vt.m_max.p);
			piece.texels = m_vt.m_min.t.xyxy(m_vt.m_max.t);
			piece.bounded = bounded && !rounds_texels;
			piece.alpha_min = static_cast<u8>(m_vt.m_min.c.a);
			piece.alpha_max = static_cast<u8>(m_vt.m_max.c.a);
			to.vertex_count += vertices;
			to.index_count += m_index.tail;

			// One pixel around, for the ways an upscaled picture moves and rounds the sides.
			const GSVector4i area = GSVector4i(m_vt.m_min.p.floor().upld(m_vt.m_max.p.ceil())) + GSVector4i(-1, -1, 2, 2);
			w.round_area = layer == 0 ? area : w.round_area.runion(area);
			if (layer + 1 == w.period)
			{
				w.rounds.Add(w.round_area);
				for (u32 i = w.waiting_count - w.period; i < w.waiting_count; i++)
				{
					Part& whole = w.parts[w.waiting[i].part];
					whole.Join(whole.pieces[w.waiting[i].piece]);
				}
			}
			w.clut_loads = 0;
			w.clut_waits = false;
			WeaveMoveToEnd(position);
			return true;
		}
	}

	FlushWeave();
	return false;
}

void GSState::WeaveNote()
{
	// The draw is about to be made alone: remember its registers, and whether they are those of a draw before it.
	State& w = *m_weave;
	if (w.rest != 0)
		w.rest--;
	if (w.keep != 0)
		w.keep--;

	const State::Mark mark = {m_prev_env.PRIM.U64, m_prev_env.CTXT[m_prev_env.PRIM.CTXT].TEX0.U64,
		GSUtil::GetPrimClass(PRIM->PRIM) == GS_TRIANGLE_CLASS && !PRIM->AA1};
	u32 alike = 0; // slots, by their place in the order
	for (u32 i = 0; i < MAX_LAYERS && mark.valid; i++)
	{
		const State::Mark& other = w.marks[w.order[i]];
		alike |= static_cast<u32>(other.valid & (((other.prim ^ mark.prim) | (other.tex0 ^ mark.tex0)) == 0)) << i;
	}

	u32 found = 0;
	const auto matches = [&](u32 period) {
		return ((alike >> (MAX_LAYERS - period)) & 1) != 0 && WeaveMatches(w.slots[w.order[MAX_LAYERS - period]]);
	};
	if (w.period != 0 && matches(w.period))
		found = w.period;
	for (u32 period = 1; period <= MAX_LAYERS && found == 0 && alike != 0; period++)
	{
		if (matches(period))
			found = period;
	}

	if (found != 0)
	{
		w.repeats = found == w.period ? w.repeats + 1 : 1;
		w.period = found;
		WeaveMoveToEnd(MAX_LAYERS - found);
	}
	else
	{
		w.period = w.repeats = 0;
		WeaveMoveToEnd(0);
		w.marks[w.order[MAX_LAYERS - 1]] = mark;
		Slot& slot = w.slots[w.order[MAX_LAYERS - 1]];
		slot.valid = mark.valid && (alike != 0 || w.keep != 0);
		if (slot.valid)
		{
			slot.env = m_prev_env;
			slot.next_env = m_env;
			slot.next_v = m_v;
			slot.priv = m_draw_priv;
			slot.clut = w.clut;
			slot.cluts = static_cast<u8>(std::min(w.clut_loads, 255u));
			slot.backed_up_ctx = m_backed_up_ctx;
			slot.dirty_gs_regs = m_dirty_gs_regs;
			slot.flush_reason = static_cast<int>(m_state_flush_reason);
			slot.packed_uv_hack_flag = m_isPackedUV_HackFlag;
		}
	}
	w.slots[w.order[MAX_LAYERS - 1]].plain = false; // until the renderer has said so
	w.clut_loads = 0;
}

void GSState::WeaveInstall(const Slot& slot)
{
	m_prev_env = slot.env;
	m_env = slot.next_env;
	m_v = slot.next_v;
	m_draw_priv = slot.priv;
	m_backed_up_ctx = slot.backed_up_ctx;
	m_dirty_gs_regs = slot.dirty_gs_regs;
	m_state_flush_reason = static_cast<GSFlushReason>(slot.flush_reason);
	m_isPackedUV_HackFlag = slot.packed_uv_hack_flag;
	m_draw_env = &m_prev_env;
	PRIM = &m_prev_env.PRIM;
	UpdateContext();
}

void GSState::WeaveRunPiece(u32 number)
{
	State& w = *m_weave;
	const Part& from = w.parts[w.waiting[number].part];
	const Piece& piece = from.pieces[w.waiting[number].piece];
	const Slot& slot = w.slots[from.slot];
	if (slot.cluts != 0)
		LoadClut(slot.clut);

	WeaveInstall(slot);
	if (!w.buffers[0])
		w.buffers[0] = std::make_unique<Buffers>();
	Buffers& to = *w.buffers[0];
	std::memcpy(to.vb.buff, from.vertices.get() + piece.vertex, sizeof(GSVertex) * piece.vertices);
	AddToIndices(to.ib.buff, from.indices.get() + piece.index, piece.indices, 0u - piece.vertex);
	m_vertex = to.vb;
	m_vertex.tail = piece.vertices;
	m_vertex.next = piece.next;
	m_index = to.ib;
	m_index.tail = piece.indices;
	temp_draw_rect = piece.rect;
	temp_native_draw_rect = piece.native_rect;
	s_n = piece.serial;
	RunDrawTail(piece.serial);
	to.vb = m_vertex; // Draw() may have taken larger ones
	to.ib = m_index;
	w.alone++;
}

void GSState::WeaveForget()
{
	if (!m_weave)
		return;
	State& w = *m_weave;
	for (Slot& slot : w.slots)
		slot.valid = false;
	for (State::Mark& mark : w.marks)
		mark.valid = false;
	w.period = w.repeats = w.clut_loads = w.rest = w.fails = w.keep = 0;
}

bool GSState::WeaveRunParts()
{
	State& w = *m_weave;
	const u32 rounds = w.rounds.Count(), depth = w.rounds.Depth();

	// The rounds of one level next to each other; in every part, too.
	std::fill_n(w.level_start, depth + 1, u16(0));
	for (u32 i = 0; i < rounds; i++)
		w.level_start[w.rounds.Level(i) + 1]++;
	for (u32 i = 0; i < depth; i++)
		w.level_start[i + 1] += w.level_start[i];
	for (u32 i = 0; i < rounds; i++)
		w.sorted[w.level_start[w.rounds.Level(i)]++] = static_cast<u16>(i);

	// The parts of layer 0 first: a level draws its pieces layer by layer.
	bool taken = true, loads = false;
	// A layer that loads no palette takes the one that the layer before it has left.
	for (u32 part = 0; part < w.part_count; part++)
		loads |= w.slots[w.parts[part].slot].cluts != 0;
	if (loads)
		m_mem.m_clut.Save(w.palette);
	u32 numbers[MAX_PARTS], made_count = 0, counts[MAX_PARTS] = {};
	u8 made_of[MAX_PARTS];
	for (u32 layer = 0; layer < w.period; layer++)
	{
		for (u32 part = 0; part < w.part_count; part++)
		{
			if (w.parts[part].layer != layer)
				continue;
			if (!w.buffers[made_count])
				w.buffers[made_count] = std::make_unique<Buffers>();
			made_of[part] = static_cast<u8>(made_count);
			numbers[made_count++] = part;
		}
	}

	// The vertices stay in the order they came, only the indices are put into that of the steps.
	w.steps.clear();
	for (u32 level = 0, at = 0; level < depth; level++)
	{
		u32 first[MAX_PARTS];
		std::copy_n(counts, made_count, first);
		for (const u32 end = w.level_start[level]; at < end; at++)
		{
			const State::Waiting* const round = w.waiting + w.sorted[at] * w.period;
			for (u32 layer = 0; layer < w.period; layer++)
			{
				const Part& from = w.parts[round[layer].part];
				const Piece& piece = from.pieces[round[layer].piece];
				const u32 to = made_of[round[layer].part];
				CopyIndices(w.buffers[to]->ib.buff + counts[to], from.indices.get() + piece.index, piece.indices);
				counts[to] += piece.indices;
			}
		}
		for (u32 i = 0; i < made_count; i++)
		{
			if (counts[i] != first[i])
				w.steps.push_back({i, first[i], counts[i] - first[i]});
		}
	}

	u32 made = 0;
	for (; made < made_count && taken; made++)
	{
		const u32 part = numbers[made];
		const Part& from = w.parts[part];
		Buffers& to = *w.buffers[made];
		const u32 count = counts[made], vertices = from.whole_vertices;
		// Draw() may write to them, and if the group fails the pieces are drawn one by one.
		std::memcpy(to.vb.buff, from.vertices.get(), sizeof(GSVertex) * vertices);
		GSFusedVertexTrace::State trace;
		trace.acc = from.bounds;
		trace.valid = from.bounded;

		const u64 serial = from.pieces[from.piece_count - 1].serial;
		const Slot& slot = w.slots[from.slot];
		if (slot.cluts != 0)
			LoadClut(slot.clut);
		WeaveInstall(slot);
		m_vertex = to.vb;
		m_vertex.tail = m_vertex.next = vertices;
		m_index = to.ib;
		m_index.tail = count;
		temp_draw_rect = from.rect;
		temp_native_draw_rect = from.native_rect;
		s_n = serial;
		w.indices.assign(to.ib.buff, to.ib.buff + count);
		trace.indices = count;
		trace.vertexEnd = trace.watermark = vertices;
		trace.key = GSFusedVertexTrace::Key(*PRIM);
		m_fused_trace = trace;
		w.bounded += trace.valid;
		WeaveBeginPart(made);
		w.making = part;
		w.apart = (from.kind & 1) != 0; // and pieces of one step are apart
		m_texture_alpha.first = -1;
		if (count != 0) // all of its pieces may be in the round that is not whole
			RunDrawTail(serial);
		w.apart = false;
		const bool holds = m_texture_alpha.first < 0 || WeaveAlphaHolds(from); // nobody asked for it, or it is the same
		taken = WeaveEndPart(made, vertices, holds); // what the others would do to the targets is not wanted then
		to.vb = m_vertex; // Draw() may have taken larger ones
		to.ib = m_index;
	}
	if (!WeaveEmit(w.steps.data(), static_cast<u32>(w.steps.size())))
	{
		w.spilled++;
		// Where it was only the moment, as after a clear, the next one goes well. Where it is the game, trying costs.
		w.rest = 8u << std::min(w.fails++ * 2, 8u);
		if (loads)
			m_mem.m_clut.Restore(w.palette);
		return false;
	}
	w.fails = 0;
	w.groups++;
	w.keep = State::KEEP_FOR;
	w.grouped += static_cast<u64>(rounds) * w.period;
	w.made += made;
	w.drawn += w.steps.size();
	return true;
}

void GSState::FlushWeave()
{
	if (!m_weave || m_weave->running || (m_weave->waiting_count == 0 && !m_weave->clut_waits))
		return;

	State& w = *m_weave;
	w.running = true;
	if (w.waiting_count != 0)
	{
		// The parser (or the draw that comes now) goes on with its own state afterwards.
		const GSDrawingEnvironment saved_prev_env = m_prev_env, saved_env = m_env;
		const GSVertex saved_v = m_v;
		const GSVector4i saved_rect = temp_draw_rect, saved_native_rect = temp_native_draw_rect;
		const GSVertexBuff saved_vertex = m_vertex;
		const GSIndexBuff saved_index = m_index;
#if defined(ARCH_ARM64)
		const auto saved_trace = m_fused_trace;
		m_fused_trace.Invalidate();
#endif
		const int saved_ctx = m_backed_up_ctx;
		const u32 saved_dirty = m_dirty_gs_regs;
		const u64 saved_serial = s_n;
		const GSFlushReason saved_reason = m_state_flush_reason;
		const bool saved_packed = m_isPackedUV_HackFlag;
		const GSBackQueue::DrawPrivRegs saved_priv = m_draw_priv;
		const GSDrawingEnvironment* const saved_draw_env = m_draw_env;
		const GIFRegPRIM* const saved_prim = PRIM;
		GSDrawingContext* const saved_context = m_context;
		const GSClut::Decision saved_decision = m_mem.m_clut.GetDecision();

		// A last round that is not whole follows piece by piece, and so does a group of nothing to share.
		const u32 count = w.waiting_count, whole = w.rounds.Count() * w.period;
		const bool grouped = whole > w.part_count && WeaveRunParts();
		for (u32 i = grouped ? whole : 0; i < count; i++)
			WeaveRunPiece(i);

		m_prev_env = saved_prev_env;
		m_env = saved_env;
		m_v = saved_v;
		temp_draw_rect = saved_rect;
		temp_native_draw_rect = saved_native_rect;
		m_vertex = saved_vertex;
		m_index = saved_index;
#if defined(ARCH_ARM64)
		m_fused_trace = saved_trace;
#endif
		m_backed_up_ctx = saved_ctx;
		m_dirty_gs_regs = saved_dirty;
		s_n = saved_serial;
		m_state_flush_reason = saved_reason;
		m_isPackedUV_HackFlag = saved_packed;
		m_draw_priv = saved_priv;
		m_draw_env = saved_draw_env;
		PRIM = saved_prim;
		m_context = saved_context;
		// Where one object parses and draws, the parser has decided about later palettes already.
		if (!m_split_back)
			m_mem.m_clut.SetDecision(saved_decision);

		w.waiting_count = 0;
		w.rounds.Clear();
		w.part_count = 0;
	}
	if (w.clut_waits)
	{
		w.clut_waits = false;
		const GSClut::Decision saved_decision = m_mem.m_clut.GetDecision();
		LoadClut(w.clut);
		if (!m_split_back)
			m_mem.m_clut.SetDecision(saved_decision);
	}
	w.running = false;
	WeaveDone();
}

bool GSState::WeaveIsRunning() const
{
	return m_weave && m_weave->running;
}
