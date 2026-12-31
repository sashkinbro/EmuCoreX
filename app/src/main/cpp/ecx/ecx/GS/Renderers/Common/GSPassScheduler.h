// SPDX-FileCopyrightText: 2026 ARMSX2 Contributors
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GS/Renderers/Common/GSDevice.h"

#include <array>
#include <memory>
#include <vector>

/// Holds hardware draws back so that draws to the same render target can be emitted
/// together, as one render pass instead of one pass each.
///
/// This exists for tiling GPUs. On a desktop GPU a render pass boundary is close to free;
/// on Adreno or Mali each one is a full tile load followed by a full tile store, so a game
/// that alternates between two targets pays for the whole framebuffer twice per switch.
/// Dirge of Cerberus is the motivating case: 1234 draws per frame ping-ponging 1:1 between
/// a colour target and a mask target, 822 switches, ~887 render passes, and only 11 draws
/// that actually read across the pair. Keeping a run open per target turns that alternation
/// into two passes, removing both the tile traffic and the per-pass CPU cost the driver
/// charges on the GS thread.
///
/// Correctness rests on two things. Draws within a run keep their order, so same-target
/// results are never affected. Draws in *different* runs are reordered, which is only legal
/// while the runs are independent - so every way one run could observe another is a flush:
/// overlapping attachments, one run sampling what another writes, or one run writing what
/// another sampled.
///
/// The scheduler deliberately knows nothing about GS memory; it works on GSTexture identity
/// and relies on GSDevice::FlushDeferredDraws() being unavoidable, since anything that could
/// observe a target goes through an entry point that flushes first. Layers that know more -
/// the texture cache, which can see two GSTextures aliasing the same GS block range - flush
/// explicitly.
class GSPassScheduler
{
public:
	GSPassScheduler();
	~GSPassScheduler();

	enum class Disposition
	{
		Queued,     ///< Taken; the caller is done with this draw.
		NeedsFlush, ///< Caller must emit the backlog, then retry once.
	};

	__fi u32 GetCount() const { return m_queued; }
	__fi u32 GetRunCount() const { return m_run_count; }
	/// Why the last TryEnqueue() returned NeedsFlush. Only meaningful right after such a return.
	__fi GSFlushCause GetLastRefusal() const { return m_last_refusal; }
	__fi bool IsEmpty() const { return m_queued == 0; }

	/// True when a draw uses only ordinary attachment/sampler accesses: no barrier,
	/// feedback, destination alpha test, colclip or ROV. Ordinary auxiliary alpha/blend
	/// passes travel atomically with the record into the same attachments. Their own
	/// selectors and barriers must qualify too; local stencil/logic-op modes stay immediate.
	/// `held`: HoldDrawGeometry() has taken its vertices and indices already.
	static bool IsDeferrable(const GSHWDrawConfig& config, bool held = false);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	static bool TestQueueSafety();
#endif

	/// True if any queued draw reads or writes this texture.
	bool References(const GSTexture* tex) const;
	/// Shared gate used by texture updates, clears, state changes, and recycling.
	bool ShouldFlushForTextureMutation(const GSTexture* tex, bool flushing) const
	{
		return !flushing && !IsEmpty() && References(tex);
	}

	/// Copies the draw into whichever run it belongs to, opening one if there is room.
	/// Returns NeedsFlush when the draw would be reordered against something it can see, or
	/// when a cap is reached. The geometry is copied because config.verts and config.indices
	/// point into GSState's per-draw buffers, which the next draw overwrites.
	/// With `dev` the copy goes straight into the memory that the GPU reads, if there is room.
	Disposition TryEnqueue(const GSHWDrawConfig& config, GSDevice* dev = nullptr, bool held = false);

	/// So much is held for draws that came in as held ones; it stays until the queue is emptied.
	u32 GetHeldVertices() const { return m_held_vertices; }
	void NoteHeld(u32 vertices, u32 indices)
	{
		m_held_vertices += vertices;
		m_held_indices += indices;
	}

	/// Renders every queued draw and empties the queue. Runs are emitted one after another
	/// so each becomes a single render pass; order within a run is preserved.
	void Emit(GSDevice* dev);

	/// Drops the queue without rendering. Only for device teardown, where the targets are
	/// going away anyway.
	void Clear();

private:
	// Two runs covers the plain ping-pong; the rest is headroom for the third and later
	// targets that show up once the queue lives long enough to see them. Every extra run does
	// widen the window in which an aliasing draw forces everything to flush. Dirge needed
	// no more than four; Need for Speed Most Wanted cycles through five or more small
	// targets per frame, hence eight. Runs are searched linearly and nothing else is sized
	// or masked by this value.
	static constexpr u32 MAX_RUNS = 8;

	// Caps exist so a pathological frame cannot grow the queue without bound. Hitting one is
	// not an error: it forces an earlier flush, which costs a render pass, not correctness.
	// Sized well above Dirge's ~600-draw runs.
	static constexpr u32 MAX_DRAWS = 2048;
	static constexpr u32 MAX_VERTEX_BYTES = 4 * 1024 * 1024;
	static constexpr u32 MAX_INDEX_BYTES = 1 * 1024 * 1024;

	struct Record
	{
		GSHWDrawConfig config; ///< verts/indices are dangling here; fixed up in Emit()
		u32 vertex_offset; ///< HELD: the device has the geometry
		u32 index_offset;
		Record(const GSHWDrawConfig& c, u32 vertex, u32 index) : config(c), vertex_offset(vertex), index_offset(index) {}
	};

	static constexpr u32 HELD = ~0u;

	struct Run
	{
		GSTexture* rt = nullptr;
		GSTexture* ds = nullptr;

		/// What the attachments' State was when the run opened. The backend consumes it at
		/// emit time to pick a load op; see TryEnqueue() for why it cannot just stay there.
		GSTexture::State rt_state = GSTexture::State::Dirty;
		GSTexture::State ds_state = GSTexture::State::Dirty;
		std::vector<Record> records;
	};

	/// True when this draw could see, or be seen by, a draw already queued in another run.
	bool ConflictsWithQueued(const GSHWDrawConfig& config) const;

	bool IsAttachmentOfAnyRun(const GSTexture* tex) const;
	bool WasSampled(const GSTexture* tex) const;

	std::array<Run, MAX_RUNS> m_runs;
	u32 m_run_count = 0;
	u32 m_queued = 0;
	GSFlushCause m_last_refusal = GSFlushCause::Other;

	/// Every texture that a queued draw samples carries this number. No queue, nor this one after it was
	/// emptied, has it a second time, so nothing has to be taken off the textures again.
	u64 m_number;
	static inline u64 s_last_number = 0;

	// Room for all that a queue may hold, from the first draw on. Nobody writes to it but the copies
	// of the draws, so a page that was never needed was never touched and is not there.
	std::unique_ptr<GSVertex[]> m_vertices;
	std::unique_ptr<u16[]> m_indices;
	u32 m_vertex_count = 0;
	u32 m_index_count = 0;
	u32 m_held_vertices = 0; // what the device keeps for the queue
	u32 m_held_indices = 0;

	template <typename EmitFn>
	void EmitRuns(EmitFn&& emit)
	{
		// Runs are independent by construction, so emit them contiguously. The callback is
		// the production path used by GSDevice::FlushDeferredDrawsImpl and lets the native
		// self-test verify output ordering without creating a GPU device.
		for (u32 i = 0; i < m_run_count; i++)
		{
			m_runs[i].rt->SetStateForDeferral(m_runs[i].rt_state);
			if (m_runs[i].ds)
				m_runs[i].ds->SetStateForDeferral(m_runs[i].ds_state);

			for (Record& rec : m_runs[i].records)
			{
				if (rec.vertex_offset != HELD)
				{
					rec.config.verts = m_vertices.get() + rec.vertex_offset;
					rec.config.indices = m_indices.get() + rec.index_offset;
				}
				emit(rec.config);
			}
		}

		Clear();
	}
};
