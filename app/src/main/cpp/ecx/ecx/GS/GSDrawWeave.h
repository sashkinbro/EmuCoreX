// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GS/GSBackQueue.h"
#include "GS/GSDrawingEnvironment.h"
#include "GS/GSFusedVertexTrace.h"
#include "GS/GSVector.h"
#include "GS/Renderers/Common/GSVertex.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

/// Games build many small things out of the same few layers: a blade of grass and its shade, a patch of fur and its
/// strands, a car panel and its two reflections. The registers then go A B A B A B, every piece is a draw of its own,
/// and the renderer works out the same two states again and again (Harry Potter and the Half-Blood Prince: 57 of 60
/// thousand draws have the registers of the draw before the last one).
///
/// Here such pieces wait and are given to the renderer as one draw for each layer. The layers are not drawn one after
/// another - blended pieces would show it - but in steps of index ranges that keep the order of the game wherever two
/// pieces can share a pixel. Rounds (one piece of each layer) that do not touch each other take the same step.
namespace GSDrawWeave
{
	inline constexpr u32 MAX_LAYERS = 4;
	inline constexpr u32 MAX_PARTS = 12; // draws of one group
	inline constexpr u32 MAX_ROUNDS = 512;
	inline constexpr u32 MAX_VERTICES = 16384; // of one layer
	inline constexpr u32 MAX_INDICES = 3 * MAX_VERTICES;

	/// The texture levels that a draw takes, the first and the last one.
	GSVector2i MipLevels(const GIFRegTEX1& TEX1, const GSVector2& lod, bool fst);

	/// Whether a draw with the registers `a` has those of `b`. What is made from the registers is not looked at, and
	/// neither are K and L of TEX1 where the texture has no levels.
	bool SameRegisters(const GSDrawingEnvironment& a, const GSDrawingEnvironment& b);

	/// A range of a part's indices; the steps are drawn one after another.
	struct Step
	{
		u32 part, first, count;
	};

	/// Copies indices and adds `base` to them. Most pieces have three or six, for which a loop made for many costs more
	/// than the copy. Reads and writes nothing past the end.
	__forceinline_odr void AddToIndices(u16* out, const u16* in, u32 count, u32 base)
	{
		if (count >= 8)
		{
			const uint16x8_t add = vdupq_n_u16(static_cast<u16>(base));
			for (u32 i = 0; i + 8 < count; i += 8)
				vst1q_u16(out + i, vaddq_u16(vld1q_u16(in + i), add));
			vst1q_u16(out + count - 8, vaddq_u16(vld1q_u16(in + count - 8), add)); // some of them a second time
		}
		else if (count >= 4)
		{
			const uint16x4_t add = vdup_n_u16(static_cast<u16>(base));
			vst1_u16(out, vadd_u16(vld1_u16(in), add));
			vst1_u16(out + count - 4, vadd_u16(vld1_u16(in + count - 4), add));
		}
		else
		{
#pragma clang loop vectorize(disable) unroll(disable)
			for (u32 i = 0; i < count; i++)
				out[i] = static_cast<u16>(in[i] + base);
		}
	}

	/// Copies indices eight at a time. Up to seven more are read and written behind them.
	__forceinline_odr void CopyIndices(u16* out, const u16* in, u32 count)
	{
		u32 i = 0;
		do
			vst1q_u16(out + i, vld1q_u16(in + i));
		while ((i += 8) < count);
	}

	/// Gives each round the earliest place behind all earlier rounds it shares pixels with.
	class Order
	{
	public:
		void Clear() { m_count = m_depth = 0; }
		u32 Count() const { return m_count; }
		u32 Depth() const { return m_depth; }
		u32 Level(u32 round) const { return m_level[round]; }

		/// `area` in pixels, the right and bottom sides are not part of it.
		void Add(const GSVector4i& area)
		{
			// What lies past the 16 bits is taken as the row or the column at their end, not as nothing.
			const auto low = [](int v) { return static_cast<s16>(std::clamp(v, -32768, 32766)); };
			const auto high = [](int v) { return static_cast<s16>(std::clamp(v, -32767, 32767)); };
			const s16 x0 = low(area.x), y0 = low(area.y), x1 = high(area.z), y1 = high(area.w);
			const u32 count = m_count;
			// The newest ones first, eight at a time: none can put it behind more than all levels there are, and where
			// everything lies on one another the first eight say so already.
			u32 level = 0;
			if (count % 8 == 0)
			{
				for (u32 i = count; i < count + 8; i++) // meet nothing until they are filled
				{
					m_x0[i] = m_y0[i] = 32767;
					m_x1[i] = m_y1[i] = -32768;
				}
			}
			for (u32 end = (count + 7) / 8 * 8; end != 0 && level < m_depth; end -= 8)
			{
				// The compiler makes eight tests with branches of a plain loop.
				const u32 i = end - 8;
				const uint16x8_t meets = vandq_u16(
					vandq_u16(vcltq_s16(vld1q_s16(m_x0 + i), vdupq_n_s16(x1)), vcgtq_s16(vld1q_s16(m_x1 + i), vdupq_n_s16(x0))),
					vandq_u16(vcltq_s16(vld1q_s16(m_y0 + i), vdupq_n_s16(y1)), vcgtq_s16(vld1q_s16(m_y1 + i), vdupq_n_s16(y0))));
				// A mask is -1: the level behind each one that is met, 0 for the others
				const uint16x8_t behind = vandq_u16(vsubq_u16(vld1q_u16(m_level + i), meets), meets);
				level = std::max<u32>(level, vmaxvq_u16(behind));
			}
			m_x0[count] = x0;
			m_y0[count] = y0;
			m_x1[count] = x1;
			m_y1[count] = y1;
			m_level[count] = static_cast<u16>(level);
			m_count++;
			m_depth = std::max<u32>(m_depth, level + 1u);
		}

	private:
		alignas(16) s16 m_x0[MAX_ROUNDS];
		alignas(16) s16 m_y0[MAX_ROUNDS];
		alignas(16) s16 m_x1[MAX_ROUNDS];
		alignas(16) s16 m_y1[MAX_ROUNDS];
		alignas(16) u16 m_level[MAX_ROUNDS];
		u32 m_count = 0;
		u32 m_depth = 0;
	};

	/// The state of one of the last draws; while pieces wait, also of all pieces of that layer.
	struct Slot
	{
		GSDrawingEnvironment env, next_env;
		GSVertex next_v;
		GSBackQueue::DrawPrivRegs priv;
		GSBackQueue::ClutLoadRecord clut;
		int backed_up_ctx;
		u32 dirty_gs_regs;
		int flush_reason;
		u8 cluts; // palette loads right before the draw
		bool packed_uv_hack_flag;
		bool valid; // the whole state is here
		bool plain; // the renderer made exactly one draw of it, and nothing else
	};

	struct Piece
	{
		u32 vertex, index, vertices, indices, next;
		GSVector4i rect, native_rect;
		u64 serial;
		GSFusedVertexTrace::Accumulator bounds;
		GSVector4 corners, texels; // the least and the greatest place and texture coordinates of its vertices
		bool bounded; // the parser has left the bounds
		u8 alpha_min, alpha_max; // of its vertices
	};

	/// The pieces of one layer that get the same state: from the registers, and from what the renderer decides by
	/// the vertices (`kind`).
	struct Part
	{
		u64 kind;
		u32 layer;
		u8 slot;
		bool tme, fst;
		// Room for the most that a part may have, from its first use on: a page that was never needed is not there.
		std::unique_ptr<GSVertex[]> vertices;
		std::unique_ptr<u16[]> indices; // already counted from the part's first vertex
		std::unique_ptr<Piece[]> pieces;
		u32 vertex_count = 0, index_count = 0, piece_count = 0;

		// Of the pieces whose rounds are whole; those come first.
		u32 whole_vertices = 0;
		bool bounded;
		GSFusedVertexTrace::Accumulator bounds;
		GSVector4i rect, native_rect;

		void Start(u64 its_kind, u32 its_layer, u8 its_slot, const GIFRegPRIM& prim)
		{
			if (!vertices)
			{
				vertices = std::make_unique_for_overwrite<GSVertex[]>(MAX_VERTICES);
				indices = std::make_unique_for_overwrite<u16[]>(MAX_INDICES + 8);
				pieces = std::make_unique_for_overwrite<Piece[]>(MAX_ROUNDS);
			}
			kind = its_kind;
			layer = its_layer;
			slot = its_slot;
			tme = prim.TME;
			fst = prim.FST;
			vertex_count = index_count = piece_count = whole_vertices = 0;
			bounded = true;
			bounds.Reset(tme, fst);
		}

		/// The round of the piece is whole.
		void Join(const Piece& piece)
		{
			rect = whole_vertices ? rect.runion(piece.rect) : piece.rect;
			native_rect = whole_vertices ? native_rect.runion(piece.native_rect) : piece.native_rect;
			bounds.Join(piece.bounds, tme, fst);
			bounded &= piece.bounded;
			whole_vertices = piece.vertex + piece.vertices;
		}
	};

	/// Buffers in the shape Draw() takes them. It may grow or rewrite what is in them.
	struct Buffers
	{
		GSBackQueue::VertexBuff vb = {};
		GSBackQueue::IndexBuff ib = {};

		Buffers();
		~Buffers();
		Buffers(const Buffers&) = delete;
		Buffers& operator=(const Buffers&) = delete;
	};

	struct State
	{
		// What nearly always tells two draws apart. In most games hardly a draw comes again, so there the whole state of
		// one is kept only when a draw like it was among the last ones. That costs a group its first round, and the groups
		// of the games that have them are short, so for a while after a group every state is kept.
		struct Mark
		{
			u64 prim, tex0;
			bool valid;
		};
		Mark marks[MAX_LAYERS] = {}; // of the slots
		Slot slots[MAX_LAYERS] = {};
		u8 order[MAX_LAYERS] = {0, 1, 2, 3}; // slots, the last draw at the end
		u32 period = 0; // draws after which the registers repeat, 0 = they do not
		u32 repeats = 0; // draws in a row for which that was so
		u32 clut_loads = 0; // since the last draw
		GSBackQueue::ClutLoadRecord clut;
		u32 rest = 0; // draws to go before the next try, after a group that was not as expected
		u32 fails = 0; // such groups in a row
		static constexpr u32 KEEP_FOR = 1 << 16;
		u32 keep = 0; // draws to go for which every state is kept

		// Pieces that wait, in the order they came. The first one belongs to layer 0, whichever that is for the game.
		struct Waiting
		{
			u32 part, piece;
		};
		Waiting waiting[MAX_ROUNDS * MAX_LAYERS];
		u32 waiting_count = 0;
		bool clut_waits = false;
		bool running = false;
		u32 making = 0; // the part that is being made
		bool apart = false; // no pixel is drawn twice inside a step of the part that is being made
		GSVector4i round_area;
		u32 part_count = 0;
		Part parts[MAX_PARTS];
		Order rounds;
		std::vector<Step> steps;
		u16 level_start[MAX_ROUNDS + 1];
		u16 sorted[MAX_ROUNDS];
		std::vector<u16> indices; // of the part that is being made, as it was given to Draw()
		std::unique_ptr<Buffers> buffers[MAX_PARTS];

		// Statistics for the tests.
		u64 groups = 0, grouped = 0, made = 0, drawn = 0, alone = 0, spilled = 0, bounded = 0;
		GSClut::Contents palette; // from before the group
	};
} // namespace GSDrawWeave
