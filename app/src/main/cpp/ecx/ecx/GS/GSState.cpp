// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#include "GS/GSState.h"
#include "GS/GSDrawWeave.h"
#include "GS/Renderers/Common/GSFastStencilShadow.h"
#include "VMManager.h"
#include "PerformanceMetrics.h"
#if defined(__linux__)
#include <sys/prctl.h>
#include <sched.h>
#endif
#include "GS/GSSpriteCover.h"
#include "GS/GSDump.h"
#include "GS/GSGL.h"
#include "GS/GSPerfMon.h"
#include "GS/GSUtil.h"
#include "GS/GSStripKickKernel.h"
#include "GS/GSVertexKickKernel.h"

#include "common/Console.h"
#include "common/BitUtils.h"
#include "common/Path.h"
#include "common/StringUtil.h"

#include <algorithm>
#include <cfloat>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <bit>

u64 GSState::s_n = 0;
u64 GSState::s_last_transfer_draw_n = 0;
u64 GSState::s_transfer_n = 0;

GSHWAutoFlushLevel GSState::GetAutoFlushLevel() const
{
    return GSIsHardwareRenderer()?GSConfig.UserHacks_AutoFlush:
        (GSConfig.AutoFlushSW?GSHWAutoFlushLevel::Enabled:GSHWAutoFlushLevel::Disabled);
}

constexpr int GSState::GetSaveStateSize(int version)
{
	int size = 0;

	size += sizeof(STATE_VERSION);
	size += sizeof(m_env.PRIM);
	size += sizeof(m_env.PRMODECONT);
	size += sizeof(m_env.TEXCLUT);
	size += sizeof(m_env.SCANMSK);
	size += sizeof(m_env.TEXA);
	size += sizeof(m_env.FOGCOL);
	size += sizeof(m_env.DIMX);
	size += sizeof(m_env.DTHE);
	size += sizeof(m_env.COLCLAMP);
	size += sizeof(m_env.PABE);
	size += sizeof(m_env.BITBLTBUF);
	size += sizeof(m_env.TRXDIR);
	size += sizeof(m_env.TRXPOS);
	size += sizeof(m_env.TRXREG);
	size += sizeof(m_env.TRXREG); // obsolete

	for (int i = 0; i < 2; i++)
	{
		size += sizeof(m_env.CTXT[i].XYOFFSET);
		size += sizeof(m_env.CTXT[i].TEX0);
		size += sizeof(m_env.CTXT[i].TEX1);
		size += sizeof(m_env.CTXT[i].CLAMP);
		size += sizeof(m_env.CTXT[i].MIPTBP1);
		size += sizeof(m_env.CTXT[i].MIPTBP2);
		size += sizeof(m_env.CTXT[i].SCISSOR);
		size += sizeof(m_env.CTXT[i].ALPHA);
		size += sizeof(m_env.CTXT[i].TEST);
		size += sizeof(m_env.CTXT[i].FBA);
		size += sizeof(m_env.CTXT[i].FRAME);
		size += sizeof(m_env.CTXT[i].ZBUF);
	}

	size += sizeof(m_v.RGBAQ);
	size += sizeof(m_v.ST);
	size += sizeof(m_v.UV);
	size += sizeof(m_v.FOG);
	size += sizeof(m_v.XYZ);
	size += sizeof(GIFReg); // obsolete

	size += sizeof(m_tr.x);
	size += sizeof(m_tr.y);
	if (version >= 9)
	{
		size += sizeof(m_tr.w);
		size += sizeof(m_tr.h);
		size += sizeof(m_tr.m_blit);
		size += sizeof(m_tr.m_pos);
		size += sizeof(m_tr.m_reg);
		size += sizeof(m_tr.rect);
		size += sizeof(m_tr.total);
		size += sizeof(m_tr.start);
		size += sizeof(m_tr.end);
		size += sizeof(m_tr.write);
	}
	size += GSLocalMemory::m_vmsize;
	size += (sizeof(GIFPath::tag) + sizeof(GIFPath::reg)) * 4 /* std::size(GSState::m_path) */; // std::size won't work without an instance.
	size += sizeof(m_q);

	return size;
}

GSVertexKernels::CullGrid GSState::CullGridFor(float scale, GSHalfPixelOffset hpo, bool native_scale_targets)
{
	int shift = 0;
	int phase = 0;

	if (scale == 1.0f)
	{
		shift = 4;
	}
	else if (hpo != GSHalfPixelOffset::Normal)
	{
		shift = GSVertexKernels::DeviceCullGridShift(scale);
		if (shift != 0 && hpo == GSHalfPixelOffset::Native)
		{
			if (native_scale_targets)
			{
				// A target drawn at scale 1 samples at the whole-pixel sub-texels 16k, which the
				// phased grid below misses entirely (8k+4 at 2x). The grid one binade finer with no
				// phase holds both sets: the phased points are its odd multiples, 16k its multiples
				// of 16 / step. At 8x that leaves no grid, which is the safe answer.
				shift--;
			}
			else
			{
				phase = 1 << (shift - 1); // half a device step, per the derivation above
			}
		}
	}

	// Sprites move after the cull at every upscale (CorrectSpriteCoverageForUpscale
	// pushes a far edge out to the next whole pixel), so only the native grid --
	// where that pass returns early -- is decided on the coordinates that get
	// rasterised.
	return GSVertexKernels::MakeCullGrid(shift, (shift == 4) ? 4 : 0, phase, phase);
}

GSVertexKernels::CullGrid GSState::ConfigCullGrid()
{
	// Native scaling and native palette draws render some targets at scale 1 whatever the upscale.
	const bool native_scale_targets =
		GSConfig.UserHacks_NativeScaling != GSNativeScaling::Off || GSConfig.UserHacks_NativePaletteDraw;
	return CullGridFor(GSConfig.UpscaleMultiplier, GSConfig.UserHacks_HalfPixelOffset, native_scale_targets);
}

GSState::GSState(GSBackQueue::Channel* shared_chan, bool is_front_parser)
	: m_vt(this)
{
	// m_nativeres seems to be a hack. Unfortunately it impacts draw call number which make debug painful in the replayer.
	// Let's keep it disabled to ease debug.
	m_nativeres = GSConfig.UpscaleMultiplier == 1.0f;
	SetCullGrid(ConfigCullGrid());
	m_mipmap = GSConfig.Mipmap;

	if (!shared_chan) { s_n = 0; s_transfer_n = 0; }
	else
	{
		pxAssertRel(shared_chan->consumer_running,"GS front object requires a running back thread");
		m_chan=shared_chan; m_back_records=true; m_front_draw_serial=s_n; AdoptTransferBuffer();
	}

	memset(&m_v, 0, sizeof(m_v));
	memset(&m_vertex, 0, sizeof(m_vertex));
	memset(&m_index, 0, sizeof(m_index));
	memset(m_mem.m_vm8, 0, m_mem.m_vmsize);
	m_mem.MarkAllPagesWritten();
	SyncAsyncReadbackMemory();

	m_v.RGBAQ.Q = 1.0f;

	GrowVertexBuffer();

	PRIM = &m_env.PRIM;
	//CSR->rREV = 0x20;
	m_env.PRMODECONT.AC = 1;
	Reset(false);

	ResetHandlers();
	if (!shared_chan && GSConfig.BackThreadResolved)
	{
		m_chan_storage=std::make_unique<GSBackQueue::Channel>();
		m_chan=m_chan_storage.get();
		SYNCPROF_SET_TAG(m_chan->sema, GsBack);
		StartBackThread();
	}
}

GSState::~GSState()
{
	StopBackThread();
	for(int i=0;i<MAX_DRAW_BUFFERS;i++) if(i!=m_active_buffer_idx)
	{
		_aligned_free(m_vertex_buffers[i].buff);_aligned_free(m_vertex_buffers[i].buff_copy);_aligned_free(m_index_buffers[i].buff);
	}
	if (m_vertex.buff)
		_aligned_free(m_vertex.buff);
	if (m_vertex.buff_copy)
		_aligned_free(m_vertex.buff_copy);
	if (m_index.buff)
		_aligned_free(m_index.buff);
	if (m_draw_vertex.buff)
		_aligned_free(m_draw_vertex.buff);
	if (m_draw_index.buff)
		_aligned_free(m_draw_index.buff);
	// GV7-1c: every mode drains before teardown, so all pool nodes hold their
	// own arrays here (records in flight would alias them otherwise). Only this
	// object's own channel storage is freed — a front object pointing at the
	// back's channel has empty arenas of its own.
	if (m_chan_storage) for (GSBackQueue::DrawNode* node : m_chan_storage->draw_arena)
	{
		if (node->vb.buff)
			_aligned_free(node->vb.buff);
		if (node->vb.buff_copy)
			_aligned_free(node->vb.buff_copy);
		if (node->ib.buff)
			_aligned_free(node->ib.buff);
		delete node;
	}

	// On the front m_tr.buff aliases a payload node; the arena owns it, and
	// ~GSTransferBuffer must not free it a second time.
	if (m_back_records)
		m_tr.buff = nullptr;
	if (m_chan_storage) for (GSBackQueue::PayloadNode* node : m_chan_storage->payload_arena)
	{
		_aligned_free(node->buff);
		delete node;
	}
}

GSFrontState::GSFrontState(GSState* back)
	: GSState(back->GetBackChannel(), true)
	, m_back(back)
{
	m_mem_target = back;
	back->m_split_back = true;
	back->m_parse_target = this;
	// The base constructor took the config's grid. The front culls for the back's engine, so it
	// takes the back's -- the software renderer's is native whatever the upscale setting says.
	SetCullGrid(EngineCullGrid());
	ResetHandlers();
	// The front splits draws for the back's engine, so it leaves unsplit what that engine does.
	m_unsplit_stencil_counter = back->m_unsplit_stencil_counter;

}

GSFrontState::~GSFrontState()
{
	// Pool nodes referenced by in-flight records belong to the back's channel
	// and outlive us, but drain anyway so teardown never depends on ordering.
	DrainBackQueue();
	m_back->m_parse_target = m_back;
}

void GSFrontState::Draw()
{
	pxFailRel("Draw() called on the GS front parser object");
}

bool GSFrontState::IsCoverageAlphaSupported()
{
	// The kick cull path evaluates this per AA1 prim. Single-object semantics
	// are a mixed read: PRIM and the blending ALPHA reg are the LIVE parse
	// state, while the primclass / cached ctx / alpha min-max come from the
	// LAST EXECUTED draw — state that under pipelining may not exist yet (and
	// whose alpha clause can read CLUT bytes, so it isn't front-computable).
	// Draining first makes the read exact AND deterministic: post-drain back
	// state is a pure function of the record stream, not of thread timing.
	// The inputs only change per flushed draw (s_n) or on a live ALPHA write,
	// so the memo bounds this to at most one drain per AA1 draw.
	if (!PRIM->AA1)
		return false;

	const u64 alpha = m_context->ALPHA.U64;
	if (ParseDrawSerial() != m_cov_epoch || alpha != m_cov_alpha)
	{
		DrainBackQueue();
		m_cov_epoch = ParseDrawSerial();
		m_cov_alpha = alpha;

		if (!(m_back->m_vt.m_primclass == GS_LINE_CLASS || m_back->m_vt.m_primclass == GS_TRIANGLE_CLASS))
			m_cov_answer = false; // IsCoverageAlpha(), with the last draw's primclass
		else if (GSGetCurrentRenderer() == GSRendererType::Null)
			m_cov_answer = false;
		else if (!GSIsHardwareRenderer())
			m_cov_answer = true; // SW: IsCoverageAlpha() alone
		else
		{
			auto* const prim=m_back->PRIM;
			const auto alpha=m_back->m_context->ALPHA;
			m_back->PRIM=PRIM;
			m_back->m_context->ALPHA=m_context->ALPHA;
			m_cov_answer=m_back->IsCoverageAlphaSupported();
			m_back->PRIM=prim;
			m_back->m_context->ALPHA=alpha;
		}
	}

	return m_cov_answer;
}

void GSFrontState::MirrorPostVsyncState()
{
	// The vsync executed on the (drained) back object on this thread; Merge
	// decremented the back's scanmask copy and bumped its draw serial. Both
	// objects are quiesced here — re-mirror so next frame's front parse sees
	// what a single object would have.
	m_scanmask_used = m_back->m_scanmask_used;
	m_front_draw_serial = s_n;
}


#ifndef EMUCOREX_DISABLE_GS_DIAGNOSTICS
std::string GSState::GetDrawDumpPath(const char* format, ...)
{
	std::va_list ap;
	va_start(ap, format);
	const std::string& base = GSIsHardwareRenderer() ? GSConfig.HWDumpDirectory : GSConfig.SWDumpDirectory;
	std::string ret(Path::Combine(base, StringUtil::StdStringFromFormatV(format, ap)));
	va_end(ap);
	return ret;
}

#endif

GSBackQueue::DrawNode* GSState::AcquireDrawNode()
{
	// Recycle first; grow the arena while under the cap; past the cap the ring
	// IS the backpressure (wait for the consumer to release a batch).
	for (;;)
	{
		if (GSBackQueue::DrawNode** slot = m_chan->draw_free.Peek())
		{
			GSBackQueue::DrawNode* node = *slot;
			m_chan->draw_free.Pop();
			return node;
		}

		if (m_chan->draw_arena.size() < GSBackQueue::Channel::kMaxDrawNodes)
			break;

		m_chan->space.Wait([this]() {
			return m_chan->draw_free.Size() >= GSBackQueue::Channel::kDrawRefill;
		});
	}

	// Fresh node, arrays sized like the buffer they're about to replace
	// (GrowVertexBuffer's maxcount is alloc-3).
	GSBackQueue::DrawNode* node = new GSBackQueue::DrawNode();
	const u32 alloc_maxcount = m_vertex.maxcount + 3;
	std::memset(node, 0, sizeof(*node));
	node->vb.buff = static_cast<GSVertex*>(_aligned_malloc(sizeof(GSVertex) * alloc_maxcount, 32));
	node->vb.buff_copy = static_cast<GSVertex*>(_aligned_malloc(sizeof(GSVertex) * alloc_maxcount, 32));
	node->ib.buff = static_cast<u16*>(_aligned_malloc(sizeof(u16) * alloc_maxcount * 6, 32));
	if (!node->vb.buff || !node->vb.buff_copy || !node->ib.buff)
		pxFailRel("GS: draw-node pool allocation failed");
	node->vb.maxcount = m_vertex.maxcount;
	m_chan->draw_arena.push_back(node);
	return node;
}

void GSState::ReleaseDrawNode(GSBackQueue::DrawNode* node)
{
	// Cannot fail: the free ring's capacity equals the arena cap.
	GSBackQueue::DrawNode** slot = m_chan->draw_free.BeginPush();
	pxAssert(slot);
	*slot = node;
	m_chan->draw_free.CommitPush();
}

void GSState::AdoptTransferBuffer()
{
	// Run by the staging object at construction: m_tr's original heap buffer
	// becomes payload node 0, and from here on m_tr.buff always aliases the
	// current node's buffer. The channel's storage owner frees it.
	GSBackQueue::PayloadNode* node = new GSBackQueue::PayloadNode{m_tr.buff};
	m_chan->payload_arena.push_back(node);
	m_tr_payload_node = node;
}

GSBackQueue::PayloadNode* GSState::AcquirePayloadNode()
{
	for (;;)
	{
		if (GSBackQueue::PayloadNode** slot = m_chan->payload_free.Peek())
		{
			GSBackQueue::PayloadNode* node = *slot;
			m_chan->payload_free.Pop();
			return node;
		}

		if (m_chan->payload_arena.size() < GSBackQueue::Channel::kMaxPayloadNodes)
			break;

		m_chan->space.Wait([this]() {
			return m_chan->payload_free.Size() >= GSBackQueue::Channel::kPayloadRefill;
		});
	}

	constexpr size_t alloc_size = 1024 * 1024 * 4; // = GSTransferBuffer's buffer
	GSBackQueue::PayloadNode* node = new GSBackQueue::PayloadNode{
		static_cast<u8*>(_aligned_malloc(alloc_size, 32))};
	if (!node->buff)
		pxFailRel("GS: payload pool allocation failed");
	m_chan->payload_arena.push_back(node);
	return node;
}

void GSState::RotateTransferPayload()
{
	// Front side, at transfer Init. No-op until a record referenced the current
	// buffer; then hand it to the record stream and stage into a fresh one —
	// the pending TRANSFER records keep reading the old node.
	if (!m_back_records || !m_tr_payload_referenced)
		return;

	GSBackQueue::ReleasePayloadRecord rec;
	rec.node = m_tr_payload_node;
	PushRecord(GSBackQueue::RecordType::ReleasePayload, rec);

	m_tr_payload_node = AcquirePayloadNode();
	m_tr.buff = m_tr_payload_node->buff;
	m_tr_payload_referenced = false;
}

void GSState::ExecReleasePayloadRecord(const GSBackQueue::ReleasePayloadRecord& rec)
{
	// Cannot fail: the free ring's capacity equals the arena cap.
	GSBackQueue::PayloadNode** slot = m_chan->payload_free.BeginPush();
	pxAssert(slot);
	*slot = rec.node;
	m_chan->payload_free.CommitPush();
}

void GSState::StartBackThread()
{
	m_back_thread_exit.store(false, std::memory_order_release);
	m_chan->consumer_running = true;
	// Claim the empty-wait for this thread (the MTGS thread — every drain site
	// runs on it). See Channel::drain_thread.
	m_chan->drain_thread = std::this_thread::get_id();
#if defined(__linux__)
	// This thread is the producer, and its waits for ring or pool space are
	// timed in tens of microseconds (GSBackQueue::SpaceWait). The default 50us
	// timer slack would stretch every one of them past the point where the back
	// thread has to wake it with a post, which is the cost the timeout avoids.
	prctl(PR_SET_TIMERSLACK, 1000UL, 0UL, 0UL, 0UL);
#endif
	m_back_thread = std::thread(&GSState::BackThreadLoop, this);
	Console.WriteLn("GS: back thread started (pipelined).");
}

void GSState::StopBackThread()
{
	if (!m_back_thread.joinable())
		return;

	DrainBackQueue();
	m_back_thread_exit.store(true, std::memory_order_release);
	m_chan->sema.NotifyOfWork();
	m_back_thread.join();
	PerformanceMetrics::SetGSBackThread({});
	m_chan->consumer_running = false;
}

void GSState::DrainBackQueue()
{
	// Keyed on the channel, not this object's producer flag, so drains work
	// from either side of the two-object split.
	if (!m_chan || !m_chan->consumer_running)
	{
		FlushWeave();
		return;
	}

	// Only the thread that started the consumer may wait for empty; a second
	// waiter hangs for good. Checked here rather than relying on WaitForEmpty's
	// own assert, which only trips when the two waits happen to overlap — this
	// one trips on the first off-thread drain, whatever the timing.
	pxAssertMsg(std::this_thread::get_id() == m_chan->drain_thread,
		"GS back queue drained off the MTGS thread (single empty-waiter channel)");

	m_chan->sema.WaitForEmpty();
}

void GSState::BackThreadLoop()
{
	Threading::SetNameOfCurrentThread("GS Back");

	Threading::ThreadHandle handle(Threading::ThreadHandle::GetForCallingThread());

	// VMManager places this thread next to the MTGS thread (see SetEmuThreadAffinities). The
	// registration applies that placement now, including replacing the MTGS thread's mask this
	// thread inherited, which may be a single core and would re-serialize the split.
	const u64 placed = VMManager::Internal::RegisterGSBackThread(&handle);
#if !defined(EMUCOREX_DISABLE_GS_DIAGNOSTICS) && !defined(NDEBUG)
	Console.WriteLn("GS: back thread starts on CPU mask 0x%llx (0 = any; re-placed when thread affinities are applied); first ran on CPU %d.",
		static_cast<unsigned long long>(placed), sched_getcpu());
#else
	(void)placed;
#endif

	// Half the GS work runs here under the split, and the OSD's "GS" figure is the MTGS
	// thread alone — so without this the mode reads as a large GS saving that is really
	// just work moved off the measured thread.
	PerformanceMetrics::SetGSBackThread(std::move(handle));

	for (;;)
	{
		m_chan->sema.WaitForWorkWithSpin();

		if (m_back_thread_exit.load(std::memory_order_acquire))
			break;

		while (GSBackQueue::RecordSlot* slot = m_chan->ring.Peek())
		{
			ExecRecordSlot(*slot);
			m_chan->ring.Pop();
			m_chan->space.NotifyRetired([this]() { return m_chan->ring.Size(); });
		}
		// Whoever waits for the queue to be empty expects all draws to be made.
		FlushWeave();
		m_chan->space.NotifyIdle();
	}

	// Before the thread exits, so a placement change never targets a dead thread id.
	VMManager::Internal::RegisterGSBackThread(nullptr);
}

void GSState::ExecRecordSlot(const GSBackQueue::RecordSlot& slot)
{
	using namespace GSBackQueue;

	switch (slot.type)
	{
		case RecordType::Transfer:
			ExecTransferRecord(*slot.As<TransferRecord>());
			break;
		case RecordType::Move:
			ExecMoveRecord(*slot.As<MoveRecord>());
			break;
		case RecordType::ClutLoad:
			ExecClutLoadRecord(*slot.As<ClutLoadRecord>());
			break;
		case RecordType::PcrtcSync:
			ExecPcrtcSyncRecord(*slot.As<PcrtcSyncRecord>());
			break;
		case RecordType::Vsync:
			ExecVsyncRecord(*slot.As<VsyncRecord>());
			break;
		case RecordType::Draw:
		{
			const DrawRecord& rec = *slot.As<DrawRecord>();
			ExecDrawRecord(rec);
			if (rec.node)
				ReleaseDrawNode(rec.node);
			break;
		}
		case RecordType::ReleasePayload:
			ExecReleasePayloadRecord(*slot.As<ReleasePayloadRecord>());
			break;
		default:
			ASSUME(0);
	}
}

void GSState::ExecVsyncRecord(const GSBackQueue::VsyncRecord& rec)
{
	// Overridden by GSRenderer; a bare GSState never sees VSYNC records.
	pxFailRel("VSYNC record executed on a non-renderer GSState");
}


void GSState::Reset(bool hardware_reset)
{
	DrainBackQueue();
	Flush(GSFlushReason::RESET);
	ResetDrawBuffers();
    InvalidateNativeMirror();

	// FIXME: bios logo not shown cut in half after reset, missing graphics in GoW after first FMV
	memset(&m_path, 0, sizeof(m_path));
	memset(&m_v, 0, sizeof(m_v));

	m_env.Reset();
	m_mem.m_clut.Reset();

	PRIM = &m_env.PRIM;

	UpdateContext();

	UpdateVertexKick();

	for (u32 i = 0; i < 2; i++)
	{
		m_env.CTXT[i].UpdateScissor();

		// What is this nonsense? Basically, GOW does a 32x448 draw after resetting the GS, thinking the PSM for the framebuffer is going
		// to be set to C24, therefore the alpha bits get left alone. Because of the reset, in ECX, it ends up as C32, and the TC gets
		// confused, leading to a later texture load using this render target instead of local memory. It's a problem because the game
		// uploads texture data on startup to the beginning of VRAM, and never overwrites it.
		//
		// In the software renderer, if we let the draw happen, it gets scissored to 1x1 (because the scissor is inclusive of the
		// upper bounds). This doesn't seem to destroy the chest texture, presumably it's further out in memory.
		//
		// Hardware test show that VRAM gets corrupted on CSR reset, but the first page remains intact. We're guessing this has something
		// to do with DRAM refresh, and perhaps the internal counters used for refresh also getting reset. We're obviously not going
		// to emulate this, but to work around the aforementioned issue, in the hardware renderers, we set the scissor to an out of
		// bounds value. This means that draws get skipped until the game sets a proper scissor up, which is definitely going to happen
		// after reset (otherwise it'd only ever render 1x1).
		//
		if (!hardware_reset && GSIsHardwareRenderer())
			m_env.CTXT[i].scissor.cull = GSVector4i::xffffffff();

		m_env.CTXT[i].offset.fb = m_mem.GetOffset(m_env.CTXT[i].FRAME.Block(), m_env.CTXT[i].FRAME.FBW, m_env.CTXT[i].FRAME.PSM);
		m_env.CTXT[i].offset.zb = m_mem.GetOffset(m_env.CTXT[i].ZBUF.Block(), m_env.CTXT[i].FRAME.FBW, m_env.CTXT[i].ZBUF.PSM);
		m_env.CTXT[i].offset.fzb4 = m_mem.GetPixelOffset4(m_env.CTXT[i].FRAME, m_env.CTXT[i].ZBUF);
	}

	UpdateScissor();

	m_vertex.head = 0;
	m_vertex.tail = 0;
	m_vertex.next = 0;
	m_index.tail = 0;
#if defined(ARCH_ARM64)
	m_fused_trace.Invalidate();
#endif
	m_scanmask_used = 0;
	m_texflush_flag = false;
	m_channel_shuffle = false;
	m_dirty_gs_regs = 0;
	m_backed_up_ctx = -1;
	WeaveForget();

	memcpy(&m_prev_env, &m_env, sizeof(m_prev_env));

	m_perfmon_draw.Reset();
	m_perfmon_frame.Reset();
}

template <u32 prim, GSCarryingVertex::Layout layout, bool auto_flush>
constexpr GSState::GIFPackedRegHandlerC GSState::CarryingHandlerOrNull()
{
	using GSCarryingVertex::Layout;
	if constexpr ((prim == GS_TRIANGLESTRIP && (layout == Layout::NopTriple || layout == Layout::NopTripleXYZ2 ||
			layout == Layout::STQPair || layout == Layout::RGBAPair || layout == Layout::RGBAPairXYZF2 || layout == Layout::UVTriple)) ||
		(prim == GS_TRIANGLELIST && (layout == Layout::NopTriple || layout == Layout::NopTripleXYZ2 || layout == Layout::RGBAPairXYZF2)) ||
		(prim == GS_SPRITE && (layout == Layout::STQPair || layout == Layout::UVPair)))
		return &GSState::GIFPackedRegHandlerCarrying<prim, layout, auto_flush>;
	else
		return nullptr;
}

template<bool auto_flush, bool sprites_only>
void GSState::SetPrimHandlers()
{
	constexpr bool non_sprite_af = auto_flush && !sprites_only;

#define SetHandlerXYZ(P, auto_flush) \
	m_fpGIFPackedRegHandlerXYZ[P][0] = &GSState::GIFPackedRegHandlerXYZF2<P, 0, auto_flush>; \
	m_fpGIFPackedRegHandlerXYZ[P][1] = &GSState::GIFPackedRegHandlerXYZF2<P, 1, auto_flush>; \
	m_fpGIFPackedRegHandlerXYZ[P][2] = &GSState::GIFPackedRegHandlerXYZ2<P, 0, auto_flush>; \
	m_fpGIFPackedRegHandlerXYZ[P][3] = &GSState::GIFPackedRegHandlerXYZ2<P, 1, auto_flush>; \
	m_fpGIFRegHandlerXYZ[P][0] = &GSState::GIFRegHandlerXYZF2<P, 0, auto_flush>; \
	m_fpGIFRegHandlerXYZ[P][1] = &GSState::GIFRegHandlerXYZF2<P, 1, auto_flush>; \
	m_fpGIFRegHandlerXYZ[P][2] = &GSState::GIFRegHandlerXYZ2<P, 0, auto_flush>; \
	m_fpGIFRegHandlerXYZ[P][3] = &GSState::GIFRegHandlerXYZ2<P, 1, auto_flush>; \
	m_fpGIFPackedRegHandlerSTQRGBAXYZF2[P] = &GSState::GIFPackedRegHandlerSTQRGBAXYZF2<P, auto_flush>; \
	m_fpGIFPackedRegHandlerSTQRGBAXYZ2[P] = &GSState::GIFPackedRegHandlerSTQRGBAXYZ2<P, auto_flush>; \
	m_fpGIFPackedCarrying[0][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::NopTriple, auto_flush>(); \
	m_fpGIFPackedCarrying[1][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::STQPair, auto_flush>(); \
	m_fpGIFPackedCarrying[2][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::UVPair, auto_flush>(); \
	m_fpGIFPackedCarrying[3][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::RGBAPair, auto_flush>(); \
	m_fpGIFPackedCarrying[4][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::UVTriple, auto_flush>(); \
	m_fpGIFPackedCarrying[5][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::NopTripleXYZ2, auto_flush>(); \
	m_fpGIFPackedCarrying[6][P] = CarryingHandlerOrNull<P, GSCarryingVertex::Layout::RGBAPairXYZF2, auto_flush>();

	SetHandlerXYZ(GS_POINTLIST, true);
	SetHandlerXYZ(GS_LINELIST, non_sprite_af);
	SetHandlerXYZ(GS_LINESTRIP, non_sprite_af);
	SetHandlerXYZ(GS_TRIANGLELIST, non_sprite_af);
	SetHandlerXYZ(GS_TRIANGLESTRIP, non_sprite_af);
	SetHandlerXYZ(GS_TRIANGLEFAN, non_sprite_af);
	SetHandlerXYZ(GS_SPRITE, auto_flush);
	SetHandlerXYZ(GS_INVALID, non_sprite_af);

#undef SetHandlerXYZ

	if(GSConfig.UserHacks_DrawBuffering)SetBufferedPrimHandlers<auto_flush,sprites_only>();
}

void GSState::ResetHandlers()
{
	m_track_native_draw_rect=GSConfig.UserHacks_DrawBuffering && !m_nativeres;
	std::fill(std::begin(m_fpGIFPackedRegHandlers), std::end(m_fpGIFPackedRegHandlers), &GSState::GIFPackedRegHandlerNull);

	m_fpGIFPackedRegHandlers[GIF_REG_PRIM] = (GIFPackedRegHandler)(GIFRegHandler)&GSState::GIFRegHandlerPRIM;
	m_fpGIFPackedRegHandlers[GIF_REG_RGBA] = &GSState::GIFPackedRegHandlerRGBA;
	m_fpGIFPackedRegHandlers[GIF_REG_STQ] = &GSState::GIFPackedRegHandlerSTQ;
	m_fpGIFPackedRegHandlers[GIF_REG_UV] = GSConfig.UserHacks_ForceEvenSpritePosition ? &GSState::GIFPackedRegHandlerUV_Hack : &GSState::GIFPackedRegHandlerUV;
	m_fpGIFPackedRegHandlers[GIF_REG_TEX0_1] = (GIFPackedRegHandler)(GIFRegHandler)&GSState::GIFRegHandlerTEX0<0>;
	m_fpGIFPackedRegHandlers[GIF_REG_TEX0_2] = (GIFPackedRegHandler)(GIFRegHandler)&GSState::GIFRegHandlerTEX0<1>;
	m_fpGIFPackedRegHandlers[GIF_REG_CLAMP_1] = (GIFPackedRegHandler)(GIFRegHandler)&GSState::GIFRegHandlerCLAMP<0>;
	m_fpGIFPackedRegHandlers[GIF_REG_CLAMP_2] = (GIFPackedRegHandler)(GIFRegHandler)&GSState::GIFRegHandlerCLAMP<1>;
	m_fpGIFPackedRegHandlers[GIF_REG_FOG] = &GSState::GIFPackedRegHandlerFOG;
	m_fpGIFPackedRegHandlers[GIF_REG_A_D] = &GSState::GIFPackedRegHandlerA_D;
	m_fpGIFPackedRegHandlers[GIF_REG_NOP] = &GSState::GIFPackedRegHandlerNOP;

	m_auto_flush_level=GetAutoFlushLevel();
	if (m_auto_flush_level!=GSHWAutoFlushLevel::Disabled)
	{
		if (m_auto_flush_level == GSHWAutoFlushLevel::SpritesOnly)
			SetPrimHandlers<true, true>();
		else
			SetPrimHandlers<true, false>();
	}
	else
		SetPrimHandlers<false, false>();

	std::fill(std::begin(m_fpGIFRegHandlers), std::end(m_fpGIFRegHandlers), &GSState::GIFRegHandlerNull);

	m_fpGIFRegHandlers[GIF_A_D_REG_PRIM] = &GSState::GIFRegHandlerPRIM;
	m_fpGIFRegHandlers[GIF_A_D_REG_RGBAQ] = &GSState::GIFRegHandlerRGBAQ;
	m_fpGIFRegHandlers[GIF_A_D_REG_RGBAQ + 0x10] = &GSState::GIFRegHandlerRGBAQ;
	m_fpGIFRegHandlers[GIF_A_D_REG_ST] = &GSState::GIFRegHandlerST;
	m_fpGIFRegHandlers[GIF_A_D_REG_UV] = GSConfig.UserHacks_ForceEvenSpritePosition ? &GSState::GIFRegHandlerUV_Hack : &GSState::GIFRegHandlerUV;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX0_1] = &GSState::GIFRegHandlerTEX0<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX0_2] = &GSState::GIFRegHandlerTEX0<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_CLAMP_1] = &GSState::GIFRegHandlerCLAMP<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_CLAMP_2] = &GSState::GIFRegHandlerCLAMP<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_FOG] = &GSState::GIFRegHandlerFOG;
	m_fpGIFRegHandlers[GIF_A_D_REG_NOP] = &GSState::GIFRegHandlerNOP;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX1_1] = &GSState::GIFRegHandlerTEX1<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX1_2] = &GSState::GIFRegHandlerTEX1<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX2_1] = &GSState::GIFRegHandlerTEX2<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEX2_2] = &GSState::GIFRegHandlerTEX2<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_XYOFFSET_1] = &GSState::GIFRegHandlerXYOFFSET<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_XYOFFSET_2] = &GSState::GIFRegHandlerXYOFFSET<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_PRMODECONT] = &GSState::GIFRegHandlerPRMODECONT;
	m_fpGIFRegHandlers[GIF_A_D_REG_PRMODE] = &GSState::GIFRegHandlerPRMODE;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEXCLUT] = &GSState::GIFRegHandlerTEXCLUT;
	m_fpGIFRegHandlers[GIF_A_D_REG_SCANMSK] = &GSState::GIFRegHandlerSCANMSK;
	m_fpGIFRegHandlers[GIF_A_D_REG_MIPTBP1_1] = &GSState::GIFRegHandlerMIPTBP1<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_MIPTBP1_2] = &GSState::GIFRegHandlerMIPTBP1<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_MIPTBP2_1] = &GSState::GIFRegHandlerMIPTBP2<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_MIPTBP2_2] = &GSState::GIFRegHandlerMIPTBP2<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEXA] = &GSState::GIFRegHandlerTEXA;
	m_fpGIFRegHandlers[GIF_A_D_REG_FOGCOL] = &GSState::GIFRegHandlerFOGCOL;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEXFLUSH] = &GSState::GIFRegHandlerTEXFLUSH;
	m_fpGIFRegHandlers[GIF_A_D_REG_SCISSOR_1] = &GSState::GIFRegHandlerSCISSOR<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_SCISSOR_2] = &GSState::GIFRegHandlerSCISSOR<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_ALPHA_1] = &GSState::GIFRegHandlerALPHA<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_ALPHA_2] = &GSState::GIFRegHandlerALPHA<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_DIMX] = &GSState::GIFRegHandlerDIMX;
	m_fpGIFRegHandlers[GIF_A_D_REG_DTHE] = &GSState::GIFRegHandlerDTHE;
	m_fpGIFRegHandlers[GIF_A_D_REG_COLCLAMP] = &GSState::GIFRegHandlerCOLCLAMP;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEST_1] = &GSState::GIFRegHandlerTEST<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_TEST_2] = &GSState::GIFRegHandlerTEST<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_PABE] = &GSState::GIFRegHandlerPABE;
	m_fpGIFRegHandlers[GIF_A_D_REG_FBA_1] = &GSState::GIFRegHandlerFBA<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_FBA_2] = &GSState::GIFRegHandlerFBA<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_FRAME_1] = &GSState::GIFRegHandlerFRAME<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_FRAME_2] = &GSState::GIFRegHandlerFRAME<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_ZBUF_1] = &GSState::GIFRegHandlerZBUF<0>;
	m_fpGIFRegHandlers[GIF_A_D_REG_ZBUF_2] = &GSState::GIFRegHandlerZBUF<1>;
	m_fpGIFRegHandlers[GIF_A_D_REG_BITBLTBUF] = &GSState::GIFRegHandlerBITBLTBUF;
	m_fpGIFRegHandlers[GIF_A_D_REG_TRXPOS] = &GSState::GIFRegHandlerTRXPOS;
	m_fpGIFRegHandlers[GIF_A_D_REG_TRXREG] = &GSState::GIFRegHandlerTRXREG;
	m_fpGIFRegHandlers[GIF_A_D_REG_TRXDIR] = &GSState::GIFRegHandlerTRXDIR;
	m_fpGIFRegHandlers[GIF_A_D_REG_HWREG] = &GSState::GIFRegHandlerHWREG;

	m_fpGIFRegHandlers[GIF_A_D_REG_SIGNAL] = &GSState::GIFRegHandlerNull;
	m_fpGIFRegHandlers[GIF_A_D_REG_FINISH] = &GSState::GIFRegHandlerNull;
	m_fpGIFRegHandlers[GIF_A_D_REG_LABEL] = &GSState::GIFRegHandlerNull;
	UpdateVertexKick();
	UpdateVertexKick();
}

void GSState::ResetPCRTC()
{
	PCRTCDisplays.SetVideoMode(GetVideoMode());
	PCRTCDisplays.EnableDisplays(m_regs->PMODE, m_regs->SMODE2, isReallyInterlaced());
	PCRTCDisplays.SetRects(0, m_regs->DISP[0].DISPLAY, m_regs->DISP[0].DISPFB);
	PCRTCDisplays.SetRects(1, m_regs->DISP[1].DISPLAY, m_regs->DISP[1].DISPFB);
}

void GSState::UpdateSettings(const EcxConfig::GSOptions& old_config)
{
	SetCullGrid(EngineCullGrid());
	m_track_native_draw_rect=GSConfig.UserHacks_DrawBuffering && !m_nativeres;
	m_mipmap = GSConfig.Mipmap;

	if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous &&
		old_config.HWDownloadMode != GSHardwareDownloadMode::Asynchronous)
	{
		SyncAsyncReadbackMemory();
	}

	if (
		GSConfig.UserHacks_DrawBuffering != old_config.UserHacks_DrawBuffering ||
		GSConfig.AutoFlushSW != old_config.AutoFlushSW ||
		GSConfig.UserHacks_AutoFlush != old_config.UserHacks_AutoFlush ||
		GSConfig.UserHacks_ForceEvenSpritePosition != old_config.UserHacks_ForceEvenSpritePosition)
	{
		ResetHandlers();
	}
}

bool GSState::isinterlaced()
{
	return !!m_regs->SMODE2.INT;
}

bool GSState::isReallyInterlaced()
{
	// The FIELD register only flips if the CMOD field in SMODE1 is set to anything but 0 and Front Porch bottom bit in SYNCV is set.
	return (m_regs->SYNCV.VFP & 0x1) && m_regs->SMODE1.CMOD;
}

GSVideoMode GSState::GetVideoMode()
{
	// TODO: Get confirmation of videomode from SYSCALL ? not necessary but would be nice.
	// Other videomodes can't be detected on our side without the help of the data from core
	// You can only identify a limited number of video modes based on the info from CRTC registers.

	const u8 Colorburst = m_regs->SMODE1.CMOD; // Subcarrier frequency
	const u8 PLL_Divider = m_regs->SMODE1.LC;  // Phased lock loop divider

	switch (Colorburst)
	{
		case 0:
			if (isinterlaced() && PLL_Divider == 22)
				return GSVideoMode::HDTV_1080I;
			else if (!isinterlaced() && PLL_Divider == 22)
				return GSVideoMode::HDTV_720P;
			else if (!isinterlaced() && PLL_Divider == 32)
				return GSVideoMode::SDTV_480P; // TODO: 576P will also be reported as 480P, find some way to differeniate.
			else
				return GSVideoMode::VESA;
		case 2:
			return GSVideoMode::NTSC;
		case 3:
			return GSVideoMode::PAL;
		default:
			return GSVideoMode::Unknown;
	}

	ASSUME(0); // unreachable
}

float GSState::GetTvRefreshRate()
{
	const GSVideoMode videomode = GetVideoMode();

	//TODO: Check vertical frequencies for VESA video modes, old ones were untested.

	switch (videomode)
	{
		case GSVideoMode::NTSC:
		case GSVideoMode::SDTV_480P:
			return (60 / 1.001f);
		case GSVideoMode::PAL:
			return 50;
		case GSVideoMode::HDTV_720P:
		case GSVideoMode::HDTV_1080I:
			return 60;
		default:
			Console.Error("GS: Unknown video mode. Please report: https://github.com/sashkinbro/EmuCoreX/issues");
			return 0;
	}

	ASSUME(0); // unreachable
}

const char* GSState::GetFlushReasonString(GSFlushReason reason)
{
	switch (reason)
	{
		case GSFlushReason::RESET:
			return "RESET";
		case GSFlushReason::CONTEXTCHANGE:
			return "CONTEXT CHANGE";
		case GSFlushReason::CLUTCHANGE:
			return "CLUT CHANGE (RELOAD REQ)";
		case GSFlushReason::GSTRANSFER:
			return "GS TRANSFER";
		case GSFlushReason::UPLOADDIRTYTEX:
			return "GS UPLOAD OVERWRITES CURRENT TEXTURE OR CLUT";
		case GSFlushReason::UPLOADDIRTYFRAME:
			return "GS UPLOAD OVERWRITES CURRENT FRAME BUFFER";
		case GSFlushReason::UPLOADDIRTYZBUF:
			return "GS UPLOAD OVERWRITES CURRENT ZBUFFER";
		case GSFlushReason::LOCALTOLOCALMOVE:
			return "GS LOCAL TO LOCAL OVERWRITES CURRENT TEXTURE OR CLUT";
		case GSFlushReason::DOWNLOADFIFO:
			return "DOWNLOAD FIFO";
		case GSFlushReason::SAVESTATE:
			return "SAVESTATE";
		case GSFlushReason::LOADSTATE:
			return "LOAD SAVESTATE";
		case GSFlushReason::AUTOFLUSH:
			return "AUTOFLUSH OVERLAP DETECTED";
		case GSFlushReason::VSYNC:
			return "VSYNC";
		case GSFlushReason::GSREOPEN:
			return "GS REOPEN";
		case GSFlushReason::VERTEXCOUNT:
			return "VERTEX COUNT";
		case GSFlushReason::UNKNOWN:
		default:
			return "UNKNOWN";
	}
}

#ifndef EMUCOREX_DISABLE_GS_DIAGNOSTICS
void GSState::DumpDrawInfo(bool dump_regs, bool dump_verts, bool dump_transfers)
{
	std::string s;

	// Dump Register state
	if (dump_regs)
	{
		s = GetDrawDumpPath("%05lld_context.txt", s_n);

		m_draw_env->Dump(s);
		m_context->Dump(s);
	}

	// Dump vertices
	if (dump_verts)
	{
		s = GetDrawDumpPath("%05lld_vertex.txt", s_n);
		DumpVertices(s);
	}

	// Dump transfers
	if (dump_transfers)
	{
		s = GetDrawDumpPath("%05lld_transfers.txt", s_n);
		DumpTransferList(s);
	}
}

void GSState::DumpVertices(const std::string& filename)
{
	std::ofstream file(filename);

	if (!file.is_open())
		return;

	file.imbue(std::locale::classic()); // Disable integer separators.

	constexpr const char* DEL = ", ";
	constexpr const char* INDENT = "  ";
	constexpr const char* LIST_ITEM = "- ";
	constexpr const char* OPEN_MAP = "{";
	constexpr const char* CLOSE_MAP = "}";
	
	constexpr int TRACE_INDEX_WIDTH = 10;
	constexpr int XYUV_WIDTH = 10;
	constexpr int Z_WIDTH = 10;
	constexpr int RGBA_WIDTH = 3;
	constexpr int SCI_FLOAT_WIDTH = 15;
	constexpr int STQ_BITS_WIDTH = 10;

	const int n = GSUtil::GetClassVertexCount(m_vt.m_primclass);

	auto WriteVertexIndex = [&file](int index) {
		file << std::left << std::dec << " # " << index;
	};

	auto WriteTraceIndex = [&file](const char* index) {
		file << std::left << std::dec << std::setw(TRACE_INDEX_WIDTH) << std::setfill(' ') << index;
	};

	auto WriteXYZ_vec = [&file](const GSVector4& v) {
		file << std::dec << std::right << std::fixed;
		file << "X: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << v.x << DEL;
		file << "Y: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << v.y << DEL;
		file << "Z: " << std::setw(Z_WIDTH) << std::setfill(' ') << static_cast<u32>(v.z);
	};

	// Different handler because we have full precision on Z
	auto WriteXYZ_vert = [this, &file](const GSVertex& v) {
		const float x = (static_cast<int>(v.XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX)) / 16.0f;
		const float y = (static_cast<int>(v.XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY)) / 16.0f;
		file << std::dec << std::right << std::fixed;
		file << "X: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << x << DEL;
		file << "Y: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << y << DEL;
		file << "Z: " << std::setw(Z_WIDTH) << std::setfill(' ') << v.XYZ.Z;
	};

	auto WriteUV_vec = [this, &file](const GSVector4& v) {
		file << std::right;
		if (PRIM->FST)
		{
			file << std::fixed;
			file << "U: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << v.x << DEL;
			file << "V: " << std::setprecision(4) << std::setw(XYUV_WIDTH) << std::setfill(' ') << v.y;
		}
		else
		{
			file << std::defaultfloat;
			file << "U: " << std::setw(SCI_FLOAT_WIDTH) << std::setfill(' ') << v.x << DEL;
			file << "V: " << std::setw(SCI_FLOAT_WIDTH) << std::setfill(' ') << v.y;
		}
	};

	auto WriteUV_vert = [this, WriteUV_vec](const GSVertex& v) {
		GSVector4 vec;
		if (PRIM->FST)
			vec = GSVector4(v.U / 16.0f, v.V / 16.0f);
		else
			vec = GSVector4(
				(v.ST.S / v.RGBAQ.Q) * (1 << m_context->TEX0.TW),
				(v.ST.T / v.RGBAQ.Q) * (1 << m_context->TEX0.TH)
			);
		WriteUV_vec(vec);
	};

	auto WriteRGBA_vec = [&file](const GSVector4i& v) {
		file << std::dec << std::right;
		file << "R: " << std::setw(RGBA_WIDTH) << std::setfill(' ') << v.r << DEL;
		file << "G: " << std::setw(RGBA_WIDTH) << std::setfill(' ') << v.g << DEL;
		file << "B: " << std::setw(RGBA_WIDTH) << std::setfill(' ') << v.b << DEL;
		file << "A: " << std::setw(RGBA_WIDTH) << std::setfill(' ') << v.a;
	};

	auto WriteRGBA_vert = [WriteRGBA_vec](const GSVertex& v) {
		GSVector4i vec = GSVector4i(v.RGBAQ.R, v.RGBAQ.G, v.RGBAQ.B, v.RGBAQ.A);
		WriteRGBA_vec(vec);
	};

	auto WriteF = [&file](const int f) {
		file << "F: " << std::setw(RGBA_WIDTH) << std::setfill(' ') << f;
	};

	auto WriteSTQ_vec = [&file](const GSVector4& v) {
		file << std::defaultfloat << std::right;
		file << "S: " << std::setw(SCI_FLOAT_WIDTH) << std::setfill(' ') << v.x << DEL;
		file << "T: " << std::setw(SCI_FLOAT_WIDTH) << std::setfill(' ') << v.y << DEL;
		file << "Q: " << std::setw(SCI_FLOAT_WIDTH) << std::setfill(' ') << v.z;
	};

	auto WriteSTQ_bits = [&file](const GSVector4& v) {
		file << std::hex << std::showbase << std::right;
		file << "Si: " << std::setw(STQ_BITS_WIDTH) << std::setfill('0') << std::bit_cast<u32>(v.x) << DEL;
		file << "Ti: " << std::setw(STQ_BITS_WIDTH) << std::setfill('0') << std::bit_cast<u32>(v.y) << DEL;
		file << "Qi: " << std::setw(STQ_BITS_WIDTH) << std::setfill('0') << std::bit_cast<u32>(v.z);
	};

	auto WriteSTQ_vert = [&file, WriteSTQ_vec, WriteSTQ_bits](const GSVertex& v) {
		GSVector4 vec = GSVector4(v.ST.S, v.ST.T, v.RGBAQ.Q, v.RGBAQ.Q);
		WriteSTQ_vec(vec);
		file << DEL;
		WriteSTQ_bits(vec);
	};

	auto WriteBools = [&file](std::vector<const char*> names, std::vector<u32> values) {
		for (int i = 0; i < static_cast<int>(names.size()); i++)
		{
			if (i > 0)
				file << DEL;
			file << names[i] << ": " << static_cast<bool>(values[i]);
		}
	};

	// Dump flush reason
	file << "flush_reason: \"" << GetFlushReasonString(m_state_flush_reason);
	if (m_state_flush_reason != GSFlushReason::CONTEXTCHANGE && m_dirty_gs_regs)
		file << " AND POSSIBLE CONTEXT CHANGE";
	file << "\"" << std::endl;

	file << std::endl;

	// Dump vertices
	file << "vertex: # " << GSUtil::GetPrimClassName(m_vt.m_primclass) << std::endl;
	const u32 count = m_index.tail;
	GSVertex* buffer = &m_vertex.buff[0];
	for (u32 i = 0; i < count; ++i)
	{
		GSVertex v = buffer[m_index.buff[i]];

		if ((n > 1) && (i > 0) && ((i % n) == 0))
			file << std::endl;
		
		file << INDENT << LIST_ITEM << OPEN_MAP;
		WriteXYZ_vert(v);
		if (PRIM->TME)
		{
			file << DEL;
			WriteUV_vert(v);
		}
		file << DEL;
		WriteRGBA_vert(v);
		if (PRIM->FGE)
		{
			file << DEL;
			WriteF(v.FOG);
		}
		file << CLOSE_MAP;

		WriteVertexIndex(i);

		file << std::endl;
	}

	file << std::endl;

	// Dump extra info for STQ
	if (PRIM->TME && !PRIM->FST)
	{
		file << "vertex_stq: # " << GSUtil::GetPrimClassName(m_vt.m_primclass) << std::endl;
		for (u32 i = 0; i < count; ++i)
		{
			if ((n > 1) && (i > 0) && ((i % n) == 0))
				file << std::endl;

			file << INDENT << LIST_ITEM << OPEN_MAP;
			WriteSTQ_vert(buffer[m_index.buff[i]]);
			file << CLOSE_MAP;

			WriteVertexIndex(i);

			file << std::endl;
		}
		
		file << std::endl;
	}

	// Dump vertex trace
	file << "vertex_trace:" << std::endl;

	file << INDENT;
	WriteTraceIndex("min_xyz: ");
	file << OPEN_MAP;
	WriteXYZ_vec(m_vt.m_min.p);
	file << CLOSE_MAP << std::endl;

	file << INDENT;
	WriteTraceIndex("max_xyz: ");
	file << OPEN_MAP;
	WriteXYZ_vec(m_vt.m_max.p);
	file << CLOSE_MAP << std::endl;

	if (PRIM->TME)
	{
		if (PRIM->FST)
		{
			file << INDENT;
			WriteTraceIndex("min_uv: ");
			file << OPEN_MAP;
			WriteUV_vec(m_vt.m_min.t);
			file << CLOSE_MAP << std::endl;

			file << INDENT;
			WriteTraceIndex("max_uv: ");
			file << OPEN_MAP;
			WriteUV_vec(m_vt.m_max.t);
			file << CLOSE_MAP << std::endl;
		}
		else
		{
			// Note: The vertex trace does not actually track the min/max of raw ST values
			// hence the labels "min_uvq" and "max_uvq" are used instead of "min_stq" and "max_stq".
			file << INDENT;
			WriteTraceIndex("min_uvq: ");
			file << OPEN_MAP;
			WriteSTQ_vec(m_vt.m_min.t);
			file << CLOSE_MAP << std::endl;

			file << INDENT;
			WriteTraceIndex("max_uvq: ");
			file << OPEN_MAP;
			WriteSTQ_vec(m_vt.m_max.t);
			file << CLOSE_MAP << std::endl;
		}
	}
	
	file << INDENT;
	WriteTraceIndex("min_rgba: ");
	file << OPEN_MAP;
	WriteRGBA_vec(m_vt.m_min.c);
	file << CLOSE_MAP << std::endl;

	file << INDENT;
	WriteTraceIndex("max_rgba: ");
	file << OPEN_MAP;
	WriteRGBA_vec(m_vt.m_max.c);
	file << CLOSE_MAP << std::endl;

	if (PRIM->FGE)
	{
		file << INDENT;
		WriteTraceIndex("min_f: ");
		file << OPEN_MAP;
		WriteF(m_vt.m_min.p.w);
		file << CLOSE_MAP << std::endl;

		file << INDENT;
		WriteTraceIndex("max_f: ");
		file << OPEN_MAP;
		WriteF(m_vt.m_max.p.w);
		file << CLOSE_MAP << std::endl;
	}

	file << std::endl;

	file << INDENT;
	WriteTraceIndex("eq_xyz: ");
	file << OPEN_MAP;
	WriteBools({"X", "Y", "Z"}, {m_vt.m_eq.x, m_vt.m_eq.y, m_vt.m_eq.z});
	file << CLOSE_MAP << std::endl;

	if (PRIM->TME)
	{
		if (PRIM->FST)
		{
			file << INDENT;
			WriteTraceIndex("eq_uv: ");
			file << OPEN_MAP;
			WriteBools({"U", "V"}, {m_vt.m_eq.s, m_vt.m_eq.t});
			file << CLOSE_MAP << std::endl;
		}
		else
		{
			// Note: The vertex trace does not actually track the min/max of raw ST values
			// hence the labels "eq_uvq" is used instead of "eq_stq".
			file << INDENT;
			WriteTraceIndex("eq_uvq: ");
			file << OPEN_MAP;
			WriteBools({"U", "V", "Q"}, {m_vt.m_eq.s, m_vt.m_eq.t, m_vt.m_eq.q});
			file << CLOSE_MAP << std::endl;
		}
	}

	file << INDENT;
	WriteTraceIndex("eq_rgba: ");
	file << OPEN_MAP;
	WriteBools({"R", "G", "B", "A"}, {m_vt.m_eq.r, m_vt.m_eq.g, m_vt.m_eq.b, m_vt.m_eq.a});
	file << CLOSE_MAP << std::endl;

	if (PRIM->FGE)
	{
		file << INDENT;
		WriteTraceIndex("eq_f: ");
		file << OPEN_MAP;
		WriteBools({"F"}, {m_vt.m_eq.f});
		file << CLOSE_MAP << std::endl;
	}
}

void GSState::DumpTransferList(const std::string& filename)
{
	// Only create the file if there are transfers to dump
	std::optional<std::ofstream> file;

	constexpr const char* LIST_ITEM = "- ";
	constexpr const char* DEL = ", ";
	constexpr const char* INDENT = "  ";
	constexpr const char* OPEN_MAP = "{";
	constexpr const char* CLOSE_MAP = "}";
	constexpr const char* COMMENT = " # ";

	int n_dumped = 0; // Number of transfers dumped for this draw.
	for (int i = 0; i < static_cast<int>(m_draw_transfers.size()); ++i)
	{
		if (m_draw_transfers[i].draw != s_n - 1)
			continue; // skip transfers that did not start in the previous draw

		if (!file.has_value())
		{
			file.emplace(filename);
			if (!file->is_open())
				return; // failed to open file
			file->imbue(std::locale::classic()); // Disable integer separators.
		}

		const GSUploadQueue& transfer = m_draw_transfers[i];

		if (n_dumped > 0)
			(*file) << std::endl;

		// clear, EE->GS, or GS->GS
		(*file) << LIST_ITEM << "type: " << ((transfer.transfer_type == EEGS_TransferType::Clear) ? "clear" : ((transfer.transfer_type == EEGS_TransferType::EE_to_GS) ? "EE_to_GS" : "GS_to_GS")) << std::endl;

		// Dump BITBLTBUF
		(*file) << INDENT << "BITBLTBUF: " << OPEN_MAP;

		const bool gs_to_gs = (transfer.transfer_type == EEGS_TransferType::GS_to_GS) && transfer.transfer_type != EEGS_TransferType::Clear;

		if (gs_to_gs)
		{
			// Transferring GS->GS so the source info is relevant
			(*file) << "SBP: " << std::hex << std::showbase << transfer.blit.SBP << DEL <<
				"SBW: " << std::dec << transfer.blit.SBW << DEL <<
				"SPSM: " << std::hex << std::showbase << transfer.blit.SPSM << DEL;
		}

		(*file) << "DBP: " << std::hex << std::showbase << transfer.blit.DBP << DEL <<
			"DBW: " << std::dec << transfer.blit.DBW << DEL <<
			"DPSM: " << std::hex << std::showbase << transfer.blit.DPSM << CLOSE_MAP;

		(*file) << COMMENT; // Write the human-readable PSM in comments

		if (gs_to_gs)
		{
			// Transferring GS->GS so the source info is relevant
			(*file) << GSUtil::GetPSMName(transfer.blit.SPSM) << " -> ";
		}

		(*file) << GSUtil::GetPSMName(transfer.blit.DPSM) << std::endl;

		// Dump rectangle
		(*file) << INDENT << "rect: [" << std::dec << transfer.rect.x << DEL << transfer.rect.y << DEL <<
			transfer.rect.z << DEL << transfer.rect.w << "]" << std::endl;

		n_dumped++;
	}
}

void GSState::DumpTransferImages()
{
	// Only create the file if there are transfers to dump
	std::optional<std::ofstream> file;

	int transfer_n = 0;
	for (int i = 0; i < static_cast<int>(m_draw_transfers.size()); ++i)
	{
		if (m_draw_transfers[i].draw != s_n - 1)
			continue; // skip transfers that did not start in the previous draw

		const GSUploadQueue& transfer = m_draw_transfers[i];

		std::string filename;
		if ((transfer.transfer_type == EEGS_TransferType::EE_to_GS) || transfer.transfer_type == EEGS_TransferType::Clear)
		{
			// clear or EE->GS: only the destination info is relevant.
			filename = GetDrawDumpPath("%05lld_transfer%02d_%s_%04x_%d_%s_%d_%d_%d_%d.png",
				s_n, transfer_n++, ((transfer.transfer_type == EEGS_TransferType::Clear) ? "clear" : "EE_to_GS"), transfer.blit.DBP, transfer.blit.DBW,
				GSUtil::GetPSMName(transfer.blit.DPSM), transfer.rect.x, transfer.rect.y, transfer.rect.z, transfer.rect.w);
		}
		else
		{
			// GS->GS: the source and destination info are both relevant.
			filename = GetDrawDumpPath("%05lld_transfer%02d_GS_to_GS_%04x_%d_%s_%04x_%d_%s_%d_%d_%d_%d.bmp",
				s_n, transfer_n++, transfer.blit.SBP, transfer.blit.SBW, GSUtil::GetPSMName(transfer.blit.SPSM),
				transfer.blit.DBP, transfer.blit.DBW, GSUtil::GetPSMName(transfer.blit.DPSM),
				transfer.rect.x, transfer.rect.y, transfer.rect.z, transfer.rect.w);
		}

		m_mem.SaveBMP(filename, transfer.blit.DBP, transfer.blit.DBW, transfer.blit.DPSM,
			transfer.rect.width(), transfer.rect.height(), transfer.rect.x, transfer.rect.y);
	}
}

#endif

__inline void GSState::CheckFlushes()
{
	if (m_dirty_gs_regs && m_index.tail > 0)
	{
		if (TestDrawChanged())
		{
			if (!GSConfig.UserHacks_DrawBuffering && m_used_buffers_idx==1) { Flush(CONTEXTCHANGE); return; }
			SetDrawBuffDirty();
			if (!CanBufferNewDraw())
			{
				FlushBuffers(false, false);
				ResetDrawBufferIdx();
			}
		}
	}
}

void GSState::GIFPackedRegHandlerNull(const GIFPackedReg* RESTRICT r)
{
}

// NOPs advance the source pointer but have no state effects. Only ordered
// descriptor sets with the existing scalar carry semantics are recognized.
__noinline bool GIFClassifyPaddedLayout(const GSVector4i& regs, u32 nreg, u32& type, GIFPackedLayout& layout)
{
	u32 positions[3] = {}, count = 0;
	u8 descriptors[3] = {};
	for (u32 i = 0; i < nreg; ++i)
	{
		const u8 descriptor = regs.U8[i];
		if (descriptor == GIF_REG_NOP) continue;
		if (count == 3) return false;
		positions[count] = i; descriptors[count++] = descriptor;
	}
	if (count == 3 && descriptors[1] == GIF_REG_RGBA && descriptors[2] == GIF_REG_XYZF2)
	{
		if (descriptors[0] == GIF_REG_STQ) type = GIFPath::TYPE_NOPSTQRGBAXYZF2;
		else if (descriptors[0] == GIF_REG_UV) type = GIFPath::TYPE_UVRGBAQXYZF2;
		else return false;
		layout = {nreg, positions[0], positions[1], positions[2]};
		return true;
	}
	if (count == 3 && descriptors[1] == GIF_REG_RGBA && descriptors[2] == GIF_REG_XYZ2 && descriptors[0] == GIF_REG_STQ)
	{
		type = GIFPath::TYPE_NOPSTQRGBAXYZ2;
		layout = {nreg, positions[0], positions[1], positions[2]};
		return true;
	}
	if (count == 2 && descriptors[1] == GIF_REG_XYZ2)
	{
		if (descriptors[0] == GIF_REG_STQ) type = GIFPath::TYPE_STQXYZ2;
		else if (descriptors[0] == GIF_REG_UV) type = GIFPath::TYPE_UVXYZ2;
		else if (descriptors[0] == GIF_REG_RGBA) type = GIFPath::TYPE_RGBAQXYZ2;
		else return false;
		layout = {nreg, positions[0], 0, positions[1]};
		return true;
	}
	if (count == 2 && descriptors[1] == GIF_REG_XYZF2 && descriptors[0] == GIF_REG_RGBA)
	{
		type = GIFPath::TYPE_RGBAQXYZF2;
		layout = {nreg, positions[0], 0, positions[1]};
		return true;
	}
	return false;
}

void GSState::GIFPackedRegHandlerRGBA(const GIFPackedReg* RESTRICT r)
{
	const GSVector4i mask = GSVector4i::load(0x0c080400);
	const GSVector4i v = GSVector4i::load<false>(r).shuffle8(mask);

	m_v.RGBAQ.U32[0] = (u32)GSVector4i::store(v);

	m_v.RGBAQ.Q = m_q;
}

void GSState::GIFPackedRegHandlerSTQ(const GIFPackedReg* RESTRICT r)
{
	const GSVector4i st = GSVector4i::loadl(&r->U64[0]);

	GSVector4i q = GSVector4i::loadl(&r->U64[1]);
	GSVector4i::storel(&m_v.ST, st);

	// Vexx (character shadow)
	// q = 0 (st also 0 on the first 16 vertices), setting it to 1.0f to avoid div by zero later
	q = q.blend8(GSVector4i::cast(GSVector4(FLT_MIN)), q == GSVector4i::zero());

	// Suikoden 4
	// creates some nan for Q. Let's avoid undefined behavior (See GIFRegHandlerRGBAQ)
	q = GSVector4i::cast(GSVector4::cast(q).replace_nan(GSVector4::m_max));

	GSVector4::store(&m_q, GSVector4::cast(q));

	// hide behind a define for now to avoid spam in the above cases for users
#if defined(ECX_DEVBUILD) || defined(_DEBUG)
	if (std::isnan(m_v.ST.S) || std::isnan(m_v.ST.T))
		Console.Warning("S or T is nan");
#endif
}

void GSState::GIFPackedRegHandlerUV(const GIFPackedReg* RESTRICT r)
{
	const GSVector4i v = GSVector4i::loadl(r) & GSVector4i::x00003fff();

	m_v.UV = (u32)GSVector4i::store(v.ps32(v));
}

void GSState::GIFPackedRegHandlerUV_Hack(const GIFPackedReg* RESTRICT r)
{
	const GSVector4i v = GSVector4i::loadl(r) & GSVector4i::x00003fff();

	m_v.UV = (u32)GSVector4i::store(v.ps32(v));

	m_isPackedUV_HackFlag = true;
}

template <u32 prim, u32 adc, bool auto_flush>
void GSState::GIFPackedRegHandlerXYZF2(const GIFPackedReg* RESTRICT r)
{
	const bool skip = adc || r->XYZF2.Skip();

	if (!skip || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM) != GSUtil::GetPrimClass(m_env.PRIM.PRIM) || (m_dirty_gs_regs & (1 << DIRTY_REG_XYOFFSET)))
		CheckFlushes();

	// The packed GS register already exposes the exact scalar fields needed by
	// GSVertex.  Loading the whole register and reshuffling it costs several
	// NEON instructions on AArch64, while UV is intentionally preserved here.
	m_v.XYZ.X = r->XYZF2.X;
	m_v.XYZ.Y = r->XYZF2.Y;
	m_v.XYZ.Z = r->XYZF2.Z;
	m_v.FOG = r->XYZF2.F;

	VertexKick<prim, auto_flush>(skip);
}

template <u32 prim, u32 adc, bool auto_flush>
void GSState::GIFPackedRegHandlerXYZ2(const GIFPackedReg* RESTRICT r)
{
	const bool skip = adc || r->XYZ2.Skip();

	if (!skip || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM) != GSUtil::GetPrimClass(m_env.PRIM.PRIM) || (m_dirty_gs_regs & (1 << DIRTY_REG_XYOFFSET)))
		CheckFlushes();

	// Preserve UV/FOG and write the three fields directly.  This is bit-identical
	// to the vector unpack below and avoids its shuffle chain on AArch64.
	m_v.XYZ.X = r->XYZ2.X;
	m_v.XYZ.Y = r->XYZ2.Y;
	m_v.XYZ.Z = r->XYZ2.Z;

	VertexKick<prim, auto_flush>(skip);
}

void GSState::GIFPackedRegHandlerFOG(const GIFPackedReg* RESTRICT r)
{
	m_v.FOG = r->FOG.F;
}

void GSState::GIFPackedRegHandlerA_D(const GIFPackedReg* RESTRICT r)
{
	(this->*m_fpGIFRegHandlers[r->A_D.ADDR & 0x7F])(&r->r);
}

void GSState::GIFPackedRegHandlerNOP(const GIFPackedReg* RESTRICT r)
{
}

// Build ST/RGBA/Q without floating-point operations: only raw +0 Q becomes FLT_MIN.
template <bool reference = false>
static __fi GSVector4i GSPackSTQRGBA(const GIFPackedReg* RESTRICT r)
{
#if defined(__ANDROID__) && defined(ARCH_ARM64)
	if constexpr (!reference)
	{
		uint32x4_t stq = vld1q_u32(r[0].U32);
		const uint32x4_t q_min = {0, 0, 0x00800000, 0};
		stq = vorrq_u32(stq, vandq_u32(vceqq_u32(stq, vdupq_n_u32(0)), q_min));
		const uint8x16x2_t table = {{vreinterpretq_u8_u32(stq), vreinterpretq_u8_u32(vld1q_u32(r[1].U32))}};
		const uint8x16_t indices = {0, 1, 2, 3, 4, 5, 6, 7, 16, 20, 24, 28, 8, 9, 10, 11};
		return GSVector4i(vreinterpretq_s32_u8(vqtbl2q_u8(table, indices)));
	}
#endif
	const GSVector4i st = GSVector4i::loadl(&r[0].U64[0]);
	GSVector4i q = GSVector4i::loadl(&r[0].U64[1]);
	const GSVector4i rgba = (GSVector4i::load<false>(&r[1]) & GSVector4i::x000000ff()).ps32().pu16();
	q = q.blend8(GSVector4i::cast(GSVector4(FLT_MIN)), q == GSVector4i::zero());
	return st.upl64(rgba.upl32(q));
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// Actual conductor observation, compiled out of release builds.
static thread_local bool s_gsAllScaleKernelEnabled = true;
static thread_local u64 s_gsAllScaleKernelStats[4] = {}; // chunks, vertices, predicate-false chunks, live runs
extern "C" void EmuCoreXOracleSetGSAllScaleKernel(bool enabled)
{
    s_gsAllScaleKernelEnabled=enabled;
    std::fill(std::begin(s_gsAllScaleKernelStats),std::end(s_gsAllScaleKernelStats),0);
}
extern "C" void EmuCoreXOracleGSAllScaleKernelStats(u64* values)
{
    std::copy(std::begin(s_gsAllScaleKernelStats),std::end(s_gsAllScaleKernelStats),values);
}
static thread_local bool s_gsPackedBatchEnabled = true;
static thread_local bool s_gsPackedBatchObserve = false;
static thread_local u64 s_gsPackedBatchStats[3] = {};
// Native single-kick mirror RED observation; fast rejection is added only
// after the independent native baseline has demonstrated the missing path.
static thread_local bool s_gsNativeMirrorEnabled = true;
static thread_local bool s_gsNativeMirrorObserve = false;
static thread_local u32 s_gsNativeMirrorMutation = 0;
static thread_local u64 s_gsNativeMirrorStats[8] = {}; // fast, reject, legacy, build, refresh, batch, invalidation, fallback
#if defined(__ANDROID__) && defined(ARCH_ARM64)
static thread_local bool s_gsXYZ2BatchEnabled = true;
static thread_local bool s_gsXYZ2BatchObserve = false;
static thread_local u32 s_gsXYZ2BatchMutation = 0;
static thread_local u64 s_gsXYZ2BatchStats[5] = {}; // eligible tags, eligible vertices, scalar dispatches, batches, batched vertices
extern "C" void EmuCoreXOracleSetGSXYZ2Batch(bool enabled, bool observe, u32 mutation)
{
	s_gsXYZ2BatchEnabled = enabled;
	s_gsXYZ2BatchObserve = observe;
	s_gsXYZ2BatchMutation = mutation;
	std::fill(std::begin(s_gsXYZ2BatchStats), std::end(s_gsXYZ2BatchStats), 0);
}
extern "C" void EmuCoreXOracleGSXYZ2BatchStats(u64* values)
{
	std::copy(std::begin(s_gsXYZ2BatchStats), std::end(s_gsXYZ2BatchStats), values);
}
#endif
extern "C" void EmuCoreXOracleSetGSNativeMirror(bool enabled,bool observe,u32 mutation)
{
    s_gsNativeMirrorEnabled=enabled;s_gsNativeMirrorObserve=observe;s_gsNativeMirrorMutation=mutation;
    std::fill(std::begin(s_gsNativeMirrorStats),std::end(s_gsNativeMirrorStats),0);
}
extern "C" void EmuCoreXOracleGSNativeMirrorStats(u64* values)
{
    std::copy(std::begin(s_gsNativeMirrorStats),std::end(s_gsNativeMirrorStats),values);
}
static thread_local bool s_gsStripKernelEnabled = true;
static thread_local bool s_gsStripKernelObserve = false;
static thread_local u32 s_gsStripKernelMutation = 0;
static thread_local u64 s_gsStripKernelStats[4] = {}; // chunks, vertices, direct vector culls, scalar culls
// Native ownership observation is off by default and compiled out of Release.
static thread_local bool s_gsStripOutlineEnabled = true;
static thread_local bool s_gsStripOutlineObserve = false;
static thread_local u64 s_gsStripOutlineStats[3] = {}; // outlined chunks, inline chunks, outlined vertices
extern "C" void EmuCoreXOracleSetGSStripOutline(bool enabled, bool observe)
{
    s_gsStripOutlineEnabled = enabled;
    s_gsStripOutlineObserve = observe;
    std::fill(std::begin(s_gsStripOutlineStats), std::end(s_gsStripOutlineStats), 0);
}
extern "C" void EmuCoreXOracleGSStripOutlineStats(u64* values)
{
    std::copy(std::begin(s_gsStripOutlineStats), std::end(s_gsStripOutlineStats), values);
}
extern "C" void EmuCoreXOracleSetGSLocalFmm(bool enabled,bool observe)
{
    GSStripKickKernel::LocalFmmEnabled=enabled;
    GSStripKickKernel::LocalFmmObserve=observe;
    GSStripKickKernel::LocalFmmMutation=0;
    std::fill(std::begin(GSStripKickKernel::LocalFmmStats),std::end(GSStripKickKernel::LocalFmmStats),0);
    GSStripKickKernel::MemberFmmChunks=0;
}
extern "C" void EmuCoreXOracleGSLocalFmmStats(u64* values)
{
    std::copy(std::begin(GSStripKickKernel::LocalFmmStats),std::end(GSStripKickKernel::LocalFmmStats),values);
}
extern "C" u64 EmuCoreXOracleGSMemberFmmChunks(){return GSStripKickKernel::MemberFmmChunks;}
extern "C" void EmuCoreXOracleSetGSLocalFmmMutation(u32 value){GSStripKickKernel::LocalFmmMutation=value;}
thread_local bool g_gsCarryingLayoutsEnabled = true;
static thread_local bool s_gsCarryingLayoutsObserve = false;
static thread_local u64 s_gsCarryingLayoutsStats[4] = {}; // handlers, vertices, kernel vertices, scalar descriptors
static thread_local u64 s_gsCarryingStagedVertices = 0;

extern "C" void EmuCoreXOracleSetGSCarryingLayouts(bool enabled, bool observe)
{
	g_gsCarryingLayoutsEnabled = enabled;
	s_gsCarryingLayoutsObserve = observe;
	std::fill(std::begin(s_gsCarryingLayoutsStats), std::end(s_gsCarryingLayoutsStats), 0);
	s_gsCarryingStagedVertices = 0;
}
extern "C" void EmuCoreXOracleGSCarryingLayoutsStats(u64* values)
{
	std::copy(std::begin(s_gsCarryingLayoutsStats), std::end(s_gsCarryingLayoutsStats), values);
}
extern "C" u64 EmuCoreXOracleGSCarryingStagedVertices() { return s_gsCarryingStagedVertices; }
extern "C" bool EmuCoreXOracleGSClassifyCarryingLayout(const GIFPackedReg* tag, u32* info)
{
	GIFPath path{};
	path.SetTag(tag);
	std::fill(info, info + 8, 0);
	info[0] = path.type; info[1] = path.nreg; info[2] = path.nloop; info[3] = path.reg;
	if (path.type > GIFPath::TYPE_STQRGBAXYZ2)
	{
		info[4] = path.layout.stride; info[5] = path.layout.off_a;
		info[6] = path.layout.off_rgba; info[7] = path.layout.off_xyz;
	}
	return path.type > GIFPath::TYPE_STQRGBAXYZ2;
}

extern "C" void EmuCoreXOracleSetGSStripKernel(bool enabled, bool observe, u32 mutation)
{
	s_gsStripKernelEnabled = enabled;
	s_gsStripKernelObserve = observe;
	s_gsStripKernelMutation = mutation;
	std::fill(std::begin(s_gsStripKernelStats), std::end(s_gsStripKernelStats), 0);
}

#if defined(ARCH_ARM64)
extern "C" void EmuCoreXOracleSetGSMirrorObserve(bool enabled)
{
    GSStripKickKernel::MirrorObserve=enabled;
    std::fill(std::begin(GSStripKickKernel::MirrorStats),std::end(GSStripKickKernel::MirrorStats),0);
}
extern "C" void EmuCoreXOracleGSMirrorStats(u64* values)
{
    std::copy(std::begin(GSStripKickKernel::MirrorStats),std::end(GSStripKickKernel::MirrorStats),values);
}
extern "C" void EmuCoreXOracleGSStripParse(const GIFPackedReg* packet,u32 count,GSVertex* vertices,
    u64* xy,u64* meta,const s32* bounds,s32 ofx,s32 ofy,u64 uvfog,bool fog,u32 depth)
{
    const GSStripKickKernel::Bounds b{bounds[0],bounds[1],bounds[2],bounds[3]};
    const auto run=[&]<bool F,GSLimit24BitDepth D>(){
        GSStripKickKernel::Parse<F,D>(packet,count,vertices,xy,meta,b,ofx,ofy,uvfog);
    };
    if(fog)
    {
        if(depth==static_cast<u32>(GSLimit24BitDepth::PrioritizeUpper))run.operator()<true,GSLimit24BitDepth::PrioritizeUpper>();
        else if(depth==static_cast<u32>(GSLimit24BitDepth::PrioritizeLower))run.operator()<true,GSLimit24BitDepth::PrioritizeLower>();
        else run.operator()<true,GSLimit24BitDepth::Disabled>();
    }
    else
    {
        if(depth==static_cast<u32>(GSLimit24BitDepth::PrioritizeUpper))run.operator()<false,GSLimit24BitDepth::PrioritizeUpper>();
        else if(depth==static_cast<u32>(GSLimit24BitDepth::PrioritizeLower))run.operator()<false,GSLimit24BitDepth::PrioritizeLower>();
        else run.operator()<false,GSLimit24BitDepth::Disabled>();
    }
}
extern "C" void EmuCoreXOracleGSCarryingParse(u32 layout,const GIFPackedReg* packet,u32 count,
    GSVertex* vertices,u64* xy,u64* meta,const GIFPackedLayout* offsets,u64 uvfog,
    const GSVector4i* current,u32 latch,const s32* bounds,s32 ofx,s32 ofy,u32 depth)
{
    const GSStripKickKernel::Bounds b{bounds[0],bounds[1],bounds[2],bounds[3]};
    const auto run=[&]<GSCarryingVertex::Layout L>(){
        const GSCarryingVertex::BatchParser<L> parser{*offsets,uvfog,GSCarryingVertex::MakeCarry(L,*current,latch),
            GSCarryingVertex::Consts{},static_cast<GSLimit24BitDepth>(depth)};
        parser(packet,count,vertices,xy,meta,b,ofx,ofy);
    };
    using Layout=GSCarryingVertex::Layout;
    switch(layout)
    {
        case 0:run.operator()<Layout::NopTriple>();break;
        case 1:run.operator()<Layout::STQPair>();break;
        case 2:run.operator()<Layout::UVPair>();break;
        case 3:run.operator()<Layout::RGBAPair>();break;
        case 4:run.operator()<Layout::UVTriple>();break;
        default:pxFail("Invalid carrying parse oracle layout");break;
    }
}

#endif

extern "C" void EmuCoreXOracleGSStripKernelStats(u64* values)
{
	std::copy(std::begin(s_gsStripKernelStats), std::end(s_gsStripKernelStats), values);
}

extern "C" u32 EmuCoreXOracleGSStripCull(const s32* positions, const s32* scissor, bool candidate)
{
	if (candidate && GSStripKickKernel::InDomain(positions[0],positions[1]) &&
		GSStripKickKernel::InDomain(positions[2],positions[3]) &&
		GSStripKickKernel::InDomain(positions[4],positions[5]) &&
		GSStripKickKernel::ScissorInDomain(GSVector4i::load<false>(scissor)))
	{
		const auto bounds=GSStripKickKernel::BandedBounds(GSVector4i::load<false>(scissor));
		const auto a=GSStripKickKernel::MakeEntry(positions[0],positions[1],bounds);
		const auto b=GSStripKickKernel::MakeEntry(positions[2],positions[3],bounds);
		const auto c=GSStripKickKernel::MakeEntry(positions[4],positions[5],bounds);
		return GSStripKickKernel::Reject(a.xy,a.meta,b.xy,b.meta,c.xy,c.meta);
	}
	const GSVector4i a(positions[0], positions[1], positions[0], positions[1]);
	const GSVector4i b(positions[2], positions[3], positions[2], positions[3]);
	const GSVector4i c(positions[4], positions[5], positions[4], positions[5]);
	const GSVector4i raw = a.runion(b).runion(c);
	const GSVector4i bbox = ((raw + GSVector4i(15, 15, -1, -1)) & GSVector4i(~15)) + GSVector4i(0, 0, 1, 1);
	return GSVertexIsRejected<GS_TRIANGLE_CLASS>(bbox, GSVector4i::load<false>(scissor), a, b, c);
}

extern "C" void EmuCoreXOracleSetGSPackedBatch(bool enabled, bool observe)
{
	s_gsPackedBatchEnabled = enabled;
	s_gsPackedBatchObserve = observe;
	std::fill(std::begin(s_gsPackedBatchStats), std::end(s_gsPackedBatchStats), 0);
}

extern "C" void EmuCoreXOracleGSPackedBatchStats(u64* values)
{
	std::copy(std::begin(s_gsPackedBatchStats), std::end(s_gsPackedBatchStats), values);
}

extern "C" void EmuCoreXOraclePackSTQRGBA(const GIFPackedReg* input, GSVector4i* output, u32 vertices, bool reference)
{
	if (reference)
		for (u32 i = 0; i < vertices; ++i) output[i] = GSPackSTQRGBA<true>(input + i * 3);
	else
		for (u32 i = 0; i < vertices; ++i) output[i] = GSPackSTQRGBA(input + i * 3);
}
#endif

// Parse directly into vectors and retain the live buffer cursors across a
// complete fused packet. Auto-flush handlers retain the staged path below.
template <u32 prim>
void GSState::KickPackedXYZ2Batch(const GIFPackedReg* RESTRICT r, u32 size)
{
	static_assert(prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLEFAN);
	constexpr bool strip = prim == GS_TRIANGLESTRIP; // a fan has no chunks
#if defined(ARCH_ARM64)
	if constexpr (strip) if (!m_nativeres && size >= GSVertexKickKernel::kMinKernelVertices && AllScaleKickApplies<prim>()
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		&& s_gsXYZ2BatchMutation != 1
#endif
	)
	{
		m_packed_layout = {1, 0, 0, 0};
		KickPackedAllScale<prim, GSVertexKernels::PackedLayout::SingleXYZ2, false>(r, size);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__)
		if (s_gsXYZ2BatchObserve)
		{
			++s_gsXYZ2BatchStats[3];
			s_gsXYZ2BatchStats[4] += size;
		}
#endif
		return;
	}
#endif
	VertexKickCursor c;
	c.Load(*this);
	const GSLimit24BitDepth depth = GetDepthClampMode();
	const GSVector4i m0(m_v.m[0]);
	GSVector4i m1(m_v.m[1]);
#if defined(ARCH_ARM64)
	u64 uvfog;
	std::memcpy(&uvfog, &m_v.UV, sizeof(uvfog));
	const GSCarryingVertex::BatchParser<GSCarryingVertex::Layout::Position> parser{{1, 0, 0, 0}, uvfog, m0, GSCarryingVertex::Consts{}, depth};
#endif
	for (u32 i = 0; i < size; ++i)
	{
#if defined(ARCH_ARM64)
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsXYZ2BatchMutation != 1)
#endif
		if constexpr (strip)
		{
			GSVector4i last0;
			if (const u32 consumed = KickPackedStripChunkParsed<prim>(r + i, size - i, c, parser, last0, m1))
			{
				i += consumed - 1;
				continue;
			}
		}
#endif
		const GIFPackedReg& packed = r[i];
		m1.U32[0] = static_cast<u32>(packed.XYZ2.X) | (static_cast<u32>(packed.XYZ2.Y) << 16);
		m1.U32[1] = packed.XYZ2.Z;
		if (depth == GSLimit24BitDepth::PrioritizeUpper)
			m1.U32[1] = ((m1.U32[1] >> 8) & ~0xFF) | (m1.U32[1] & 0xFF);
		else if (depth == GSLimit24BitDepth::PrioritizeLower)
			m1.U32[1] &= 0x00FFFFFF;
		u32 skip = packed.XYZ2.Skip();
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && defined(ARCH_ARM64)
		if (s_gsXYZ2BatchMutation == 1 && i == 17)
			skip ^= 1;
#endif
		VertexKickDirect<prim>(skip, m0, m1, c);
	}
	c.Store(*this);
	m_v.m[1] = m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && defined(ARCH_ARM64)
	if (s_gsXYZ2BatchObserve)
	{
		++s_gsXYZ2BatchStats[3];
		s_gsXYZ2BatchStats[4] += size;
	}
#endif
}

template <u32 prim, bool xyzf2>
void GSState::KickPackedBatch(const GIFPackedReg* RESTRICT r, u32 size)
{
	u64 uvfog;
	std::memcpy(&uvfog, &m_v.UV, sizeof(uvfog));
	const GSLimit24BitDepth depth = GetDepthClampMode();
	VertexKickCursor c;
	c.Load(*this);
	GSVector4i m0, m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[1];
#endif
	for (const GIFPackedReg* end = r + size; r < end;)
	{
		if constexpr (prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLELIST || prim == GS_SPRITE)
		{
			const u32 consumed = KickPackedStripChunk<prim, xyzf2>(r, static_cast<u32>((end - r) / 3), c, uvfog, depth, m0, m1);
			if (consumed)
			{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				if (s_gsPackedBatchObserve) s_gsPackedBatchStats[0] += consumed;
#endif
				r += consumed * 3;
				continue;
			}
		}
		m0 = GSPackSTQRGBA(r);
		if constexpr (xyzf2)
		{
			const uint8x16_t raw = vld1q_u8(reinterpret_cast<const u8*>(&r[2]));
			const uint8x16x2_t table = {{raw, vreinterpretq_u8_u32(vshrq_n_u32(vreinterpretq_u32_u8(raw), 4))}};
			const uint8x16_t indices = {0, 1, 4, 5, 24, 25, 26, 255, 255, 255, 255, 255, 28, 255, 255, 255};
			m1 = GSVector4i(vreinterpretq_s32_u32(vsetq_lane_u32(static_cast<u32>(uvfog), vreinterpretq_u32_u8(vqtbl2q_u8(table, indices)), 2)));
		}
		else
		{
			const GSVector4i xy = GSVector4i::loadl(&r[2].U64[0]);
			const GSVector4i z = GSVector4i::loadl(&r[2].U64[1]);
			m1 = xy.upl16(xy.srl<4>()).upl32(z).upl64(GSVector4i::loadl(&uvfog));
		}
		if (depth == GSLimit24BitDepth::PrioritizeUpper)
			m1.U32[1] = ((m1.U32[1] >> 8) & ~0xFF) | (m1.U32[1] & 0xFF);
		else if (depth == GSLimit24BitDepth::PrioritizeLower)
			m1.U32[1] &= 0x00FFFFFF;
		VertexKickDirect<prim>(r[2].XYZ2.Skip(), m0, m1, c);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[0];
#endif
		r += 3;
	}
	c.Store(*this);
	m_v.m[0] = m0;
	m_v.m[1] = m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[2];
#endif
}

template <u32 prim, bool auto_flush>
void GSState::GIFPackedRegHandlerSTQRGBAXYZF2(const GIFPackedReg* RESTRICT r, u32 size)
{
	pxAssert(size > 0 && size % 3 == 0);

	CheckFlushes();

    if constexpr(prim==GS_TRIANGLESTRIP || prim==GS_TRIANGLELIST || prim==GS_SPRITE)
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(s_gsPackedBatchEnabled)
#endif
        if((auto_flush || !m_nativeres) && size/3>=GSVertexKickKernel::kMinKernelVertices && AllScaleKickApplies<prim>())
        {
            KickPackedAllScale<prim,GSVertexKernels::PackedLayout::TripleXYZF2,auto_flush>(r,size/3);
            m_q=r[size-3].STQ.Q;
            return;
        }
    }

	if constexpr (!auto_flush)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchEnabled)
#endif
		{
			KickPackedBatch<prim, true>(r, size);
			m_q = r[size - 3].STQ.Q;
			return;
		}
	}

	const GIFPackedReg* RESTRICT r_end = r + size;

	while (r < r_end)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[2];
#endif
		m_v.m[0] = GSPackSTQRGBA(r); // TODO: only store the last one

		// A single complete XYZ/UV/FOG store avoids forwarding several narrow
		// stores into the full vertex loads in VertexKick. UV is retained.
		const uint8x16_t raw = vld1q_u8(reinterpret_cast<const u8*>(&r[2]));
		const uint8x16x2_t table = {{raw, vreinterpretq_u8_u32(vshrq_n_u32(vreinterpretq_u32_u8(raw), 4))}};
		const uint8x16_t indices = {0, 1, 4, 5, 24, 25, 26, 255, 255, 255, 255, 255, 28, 255, 255, 255};
		m_v.m[1] = vreinterpretq_s32_u32(vsetq_lane_u32(m_v.UV, vreinterpretq_u32_u8(vqtbl2q_u8(table, indices)), 2));

		VertexKick<prim, auto_flush>(r[2].XYZF2.Skip());

		r += 3;
	}

	m_q = r[-3].STQ.Q; // remember the last one, STQ outputs this to the temp Q each time
}

template <u32 prim, bool auto_flush>
void GSState::GIFPackedRegHandlerSTQRGBAXYZ2(const GIFPackedReg* RESTRICT r, u32 size)
{
	pxAssert(size > 0 && size % 3 == 0);

	CheckFlushes();

    if constexpr(prim==GS_TRIANGLESTRIP || prim==GS_TRIANGLELIST || prim==GS_SPRITE)
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(s_gsPackedBatchEnabled)
#endif
        if((auto_flush || !m_nativeres) && size/3>=GSVertexKickKernel::kMinKernelVertices && AllScaleKickApplies<prim>())
        {
            KickPackedAllScale<prim,GSVertexKernels::PackedLayout::TripleXYZ2,auto_flush>(r,size/3);
            m_q=r[size-3].STQ.Q;
            return;
        }
    }

	if constexpr (!auto_flush)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchEnabled)
#endif
		{
			KickPackedBatch<prim, false>(r, size);
			m_q = r[size - 3].STQ.Q;
			return;
		}
	}

	const GIFPackedReg* RESTRICT r_end = r + size;

	while (r < r_end)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[2];
#endif
		m_v.m[0] = GSPackSTQRGBA(r); // TODO: only store the last one

		m_v.XYZ.X = r[2].XYZ2.X;
		m_v.XYZ.Y = r[2].XYZ2.Y;
		m_v.XYZ.Z = r[2].XYZ2.Z;

		VertexKick<prim, auto_flush>(r[2].XYZ2.Skip());

		r += 3;
	}

	m_q = r[-3].STQ.Q; // remember the last one, STQ outputs this to the temp Q each time
}

void GSState::GIFPackedRegHandlerNOP(const GIFPackedReg* RESTRICT r, u32 size)
{
}

void GSState::GIFRegHandlerNull(const GIFReg* RESTRICT r)
{
}

__forceinline void GSState::ApplyPRIM(u32 prim)
{
	if (m_env.PRMODECONT.AC == 1)
	{
		m_env.PRIM.U32[0] = prim;

		UpdateContext();
	}
	else
		m_env.PRIM.PRIM = prim & 0x7;

	if ((m_prev_env.PRIM.U32[0] ^ m_env.PRIM.U32[0]) & PRIM_REG_MASK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_PRIM);
	else
		m_dirty_gs_regs &= ~(1<< DIRTY_REG_PRIM);

	UpdateVertexKick();

	pxAssert(m_index.tail == 0 || m_index.buff[m_index.tail - 1] + 1 == m_vertex.next);

	if (m_index.tail == 0)
		m_vertex.next = 0;

	m_vertex.head = m_vertex.tail = m_vertex.next; // remove unused vertices from the end of the vertex buffer
#if defined(ARCH_ARM64)
	m_fused_trace.Rewind(m_vertex.next);
#endif
}

void GSState::GIFRegHandlerPRIM(const GIFReg* RESTRICT r)
{
	ALIGN_STACK(32);

	ApplyPRIM(r->PRIM.U32[0]);
}

void GSState::GIFRegHandlerRGBAQ(const GIFReg* RESTRICT r)
{
	const GSVector4i rgbaq = (GSVector4i)r->RGBAQ;

	GSVector4i q = rgbaq.blend8(GSVector4i::cast(GSVector4::m_one), rgbaq == GSVector4i::zero()).yyyy(); // see GIFPackedRegHandlerSTQ

	// Silent Hill output a nan in Q to emulate the flash light. Unfortunately it
	// breaks GSVertexTrace code that rely on min/max.

	q = GSVector4i::cast(GSVector4::cast(q).replace_nan(GSVector4::m_max));

	m_v.RGBAQ = rgbaq.upl32(q);
}

void GSState::GIFRegHandlerST(const GIFReg* RESTRICT r)
{
	m_v.ST = r->ST;

#if defined(ECX_DEVBUILD) || defined(_DEBUG)
	if (std::isnan(m_v.ST.S) || std::isnan(m_v.ST.T))
		Console.Warning("S or T is nan");
#endif
}

void GSState::GIFRegHandlerUV(const GIFReg* RESTRICT r)
{
	m_v.UV = r->UV.U32[0] & 0x3fff3fff;
}

void GSState::GIFRegHandlerUV_Hack(const GIFReg* RESTRICT r)
{
	m_v.UV = r->UV.U32[0] & 0x3fff3fff;

	m_isPackedUV_HackFlag = false;
}

template <u32 prim, u32 adc, bool auto_flush>
void GSState::GIFRegHandlerXYZF2(const GIFReg* RESTRICT r)
{
	if (!adc || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM) != GSUtil::GetPrimClass(m_env.PRIM.PRIM) || (m_dirty_gs_regs & (1 << DIRTY_REG_XYOFFSET)))
		CheckFlushes();

	const GSVector4i xyzf = GSVector4i::loadl(&r->XYZF);
	const GSVector4i xyz = xyzf & (GSVector4i::xffffffff().upl32(GSVector4i::x00ffffff()));
	const GSVector4i uvf = GSVector4i::load((int)m_v.UV).upl32(xyzf.srl32<24>().srl<4>());

	m_v.m[1] = xyz.upl64(uvf);

	VertexKick<prim, auto_flush>(adc);
}

template <u32 prim, u32 adc, bool auto_flush>
void GSState::GIFRegHandlerXYZ2(const GIFReg* RESTRICT r)
{
	if (!adc || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM) != GSUtil::GetPrimClass(m_env.PRIM.PRIM) || (m_dirty_gs_regs & (1 << DIRTY_REG_XYOFFSET)))
		CheckFlushes();

	m_v.m[1] = GSVector4i::load(&r->XYZ, &m_v.UV);

	VertexKick<prim, auto_flush>(adc);
}

template <int i>
void GSState::ApplyTEX0(GIFRegTEX0& TEX0)
{
	// TODO: Paletted Formats
	// 8-bit and 4 bit formats need to be addressed with a buffer width divisible 2.
	// However, not doing so is possible and does have a behavior on the GS.
	// When implementing such code care must be taken not to apply it unless it is
	// used for a draw. Galaxy Angel will send TEX0 with a PSM of T8 and a TBW of 7
	// only to immediately update it to CT32 with TEX2. The old code used to apply a
	// correction on the TEX0 setting which caused the game to draw the CT32 texture
	// with an incorrect buffer width.
	//
	// Bouken Jidai Katsugeki Goemon apparently uses a TBW of 1 but this game is currently
	// extremely broken for the same reasons as MLB Power Pros in that it spams TEX0 with
	// complete garbage making for a nice 1G heap of GSOffset.

	GL_REG("Apply TEX0_%d = 0x%x_%x", i, TEX0.U32[1], TEX0.U32[0]);

	if ((TEX0.PSM & 0x7) >= 3 && m_mem.m_clut.CanLoadCLUT(TEX0))
	{
		m_mem.m_clut.ClearDrawInvalidity();
		m_mem.m_clut.SetNextCLUTTEX0(TEX0.U64);
		CheckCLUTValidity(m_prev_env.PRIM.PRIM);
	}

	// Even if TEX0 did not change, a new palette may have been uploaded and will overwrite the currently queued for drawing.
	const bool wt = m_mem.m_clut.WriteTest(TEX0, m_env.TEXCLUT);

	// No need to flush on CLUT if we aren't texture mapping.
	if (wt)
	{
		for (int b = 0; b < m_used_buffers_idx; b++)
		{
			const GSDrawingEnvironment& buffered_env = BufferEnv(b);
			if ((buffered_env.PRIM.TME && (buffered_env.CTXT[buffered_env.PRIM.CTXT].TEX0.PSM & 0x7) >= 3) || (m_mem.m_clut.IsInvalid() & 2))
				Flush(GSFlushReason::CLUTCHANGE);
		}
		FlushWrite();
		// Abort any channel shuffle skipping, since this is likely part of a new shuffle.
		// Test case: Tomb Raider series. This is gated by the CBP actually changing, because
		// Urban Chaos writes to the memory backing the CLUT in the middle of a shuffle, and
		// it's unclear whether the CLUT would actually get reloaded in that case.
		if (TEX0.CBP != m_mem.m_clut.GetCLUTCBP())
			m_channel_shuffle_finish = true;
	}

	TEX0.CPSM &= 0xa; // 1010b

	m_env.CTXT[i].TEX0 = TEX0;

	if (wt)
		SubmitClutLoad(m_env.CTXT[i].TEX0, m_env.TEXCLUT);

	u64 mask = 0x1fffffffffull; // TBP0 TBW PSM TW TH TCC TFX
	if ((TEX0.PSM & 0x7) >= 3)
		mask |= 0x1f78000000000000ull; // CPSM CSA

	if (i == m_prev_env.PRIM.CTXT)
	{
		if (m_prev_env.CTXT[i].TEX0.TBP0 != m_env.CTXT[i].TEX0.TBP0)
			m_texflush_flag = false;

		if ((m_prev_env.CTXT[i].TEX0.U64 ^ m_env.CTXT[i].TEX0.U64) & mask)
			m_dirty_gs_regs |= (1 << DIRTY_REG_TEX0);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_TEX0);
	}
}

template <int i>
void GSState::GIFRegHandlerTEX0(const GIFReg* RESTRICT r)
{
	GL_REG("TEX0_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	GIFRegTEX0 TEX0 = r->TEX0;
	// Max allowed MTBA size for 32bit swizzled textures (including 8H 4HL etc) is 512, 16bit and normal 8/4bit formats can be 1024
	const u32 maxTex = (GSLocalMemory::m_psm[TEX0.PSM].bpp < 32) ? 10 : 9;

	// Spec max is 10, but bitfield allows for up to 15
	// However STQ calculations expect the written size to be used for denormalization (Simple 2000 Series Vol 105 The Maid)
	// This is clamped to 10 in the FixedTEX0 functions so texture sizes don't exceed 1024x1024, but STQ can calculate properly (with invalid_tex0)
	//
	// Yakuza (minimap)
	// Sets TW/TH to 0
	// Drawn using solid colors, the texture is really a 1x1 white texel,
	// modulated by the vertex color. Cannot change the dimension because S/T are normalized.
	//
	// Tokyo Xtreme Racer Drift 2 (text)
	// Sets TW/TH to 0
	// there used to be a case to force this to 10
	// but GetSizeFixedTEX0 sorts this now
	TEX0.TW = std::clamp<u32>(TEX0.TW, 0, 15);
	TEX0.TH = std::clamp<u32>(TEX0.TH, 0, 15);

	// MTBA loads are triggered by writes to TEX0 (but not TEX2!)
	// Textures MUST be a minimum width of 32 pixels
	// Format must be a color, Z formats do not trigger MTBA (but are valid for Mipmapping)
	if (m_env.CTXT[i].TEX1.MTBA && TEX0.TW >= 5 && TEX0.TW <= maxTex && (TEX0.PSM & 0x30) != 0x30)
	{
		GIFRegMIPTBP1& mip_tbp1 = m_env.CTXT[i].MIPTBP1;
		// NOTE 1: TEX1.MXL must not be automatically set to 3 here and it has no effect on MTBA.
		// NOTE 2: Mipmap levels are packed with a minimum distance between them of 1 block, even down at 4bit textures under 16x16.
		// NOTE 3: Everything is derrived from the width of the texture, TBW and TH are completely ignored (useful for handling non-rectangular ones)
		// NOTE 4: Cartoon Network Racing's menu is VERY sensitive to this as it uses 4bit sized textures for the sky.
		u32 bp = TEX0.TBP0;
		u32 bw = std::max(1u, (1u << TEX0.TW) >> 6);

		// Address is calculated as a 4bit address space, then converted (/8) to 32bit address space
		// ((w * w * bpp) / 8) / 64. No the 'w' is not a typo ;)
		const u32 bpp = GSLocalMemory::m_psm[TEX0.PSM].bpp >> 2;
		u32 tex_size = ((1u << TEX0.TW) * (1u << TEX0.TW) * bpp) >> 9;

		bp += tex_size;
		bw = std::max<u32>(bw >> 1, 1);
		tex_size = std::max<u32>(tex_size >> 2, 1);

		mip_tbp1.TBP1 = bp;
		mip_tbp1.TBW1 = bw;

		bp += tex_size;
		bw = std::max<u32>(bw >> 1, 1);
		tex_size = std::max<u32>(tex_size >> 2, 1);

		mip_tbp1.TBP2 = bp;
		mip_tbp1.TBW2 = bw;

		bp += tex_size;
		bw = std::max<u32>(bw >> 1, 1);

		mip_tbp1.TBP3 = bp;
		mip_tbp1.TBW3 = bw;

		if (i == m_prev_env.PRIM.CTXT)
		{
			if ((m_prev_env.CTXT[i].MIPTBP1.U64 ^ mip_tbp1.U64) & MIPTBP_REG_MASK)
				m_dirty_gs_regs |= (1 << DIRTY_REG_MIPTBP1);
			else
				m_dirty_gs_regs &= ~(1 << DIRTY_REG_MIPTBP1);
		}
	}

	ApplyTEX0<i>(TEX0);
}

template <int i>
void GSState::GIFRegHandlerCLAMP(const GIFReg* RESTRICT r)
{
	GL_REG("CLAMP_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	m_env.CTXT[i].CLAMP = r->CLAMP;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].CLAMP.U64 ^ m_env.CTXT[i].CLAMP.U64) & CLAMP_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_CLAMP);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_CLAMP);
	}
}

void GSState::GIFRegHandlerFOG(const GIFReg* RESTRICT r)
{
	m_v.FOG = r->FOG.F;
}

void GSState::GIFRegHandlerNOP(const GIFReg* RESTRICT r)
{
}

template <int i>
void GSState::GIFRegHandlerTEX1(const GIFReg* RESTRICT r)
{
	GL_REG("TEX1_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	m_env.CTXT[i].TEX1 = r->TEX1;

	if (i == m_prev_env.PRIM.CTXT)
	{
		// Without mip levels (MXL 0) nothing takes a level of detail: K and L are then free to change. Games
		// write one K for each object even so (Need for Speed: Most Wanted, a quarter of its draws).
		const bool no_levels = m_prev_env.CTXT[i].TEX1.MXL == 0 && m_env.CTXT[i].TEX1.MXL == 0;
		if ((m_prev_env.CTXT[i].TEX1.U64 ^ m_env.CTXT[i].TEX1.U64) & TEX1_REG_MASK & ~(no_levels ? TEX1_LEVEL_MASK : 0ULL))
			m_dirty_gs_regs |= (1 << DIRTY_REG_TEX1);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_TEX1);
	}
}

template <int i>
void GSState::GIFRegHandlerTEX2(const GIFReg* RESTRICT r)
{
	GL_REG("TEX2_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	// TEX2 is a masked write to TEX0, for performing CLUT swaps (palette swaps).
	// It only applies the following fields:
	//    CLD, CSA, CSM, CPSM, CBP, PSM.
	// It ignores these fields (uses existing values in the context):
	//    TFX, TCC, TH, TW, TBW, and TBP0

	constexpr u64 mask = 0xFFFFFFE003F00000ull; // TEX2 bits

	GIFRegTEX0 TEX0{};

	TEX0.U64 = (m_env.CTXT[i].TEX0.U64 & ~mask) | (r->U64 & mask);

	ApplyTEX0<i>(TEX0);
}

template <int i>
void GSState::GIFRegHandlerXYOFFSET(const GIFReg* RESTRICT r)
{
	GL_REG("XYOFFSET_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	const u64 r_masked = r->U64 & XYOFFSET_REG_MASK;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].XYOFFSET.U64 ^ r_masked) & XYOFFSET_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_XYOFFSET);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_XYOFFSET);
	}

	if (m_env.CTXT[i].XYOFFSET.U64 == r_masked)
		return;

	m_env.CTXT[i].XYOFFSET.U64 = r_masked;

	m_env.CTXT[i].UpdateScissor();

	UpdateScissor();
}

void GSState::GIFRegHandlerPRMODECONT(const GIFReg* RESTRICT r)
{
	GL_REG("PRMODECONT = 0x%x_%x", r->U32[1], r->U32[0]);

	m_env.PRMODECONT.AC = r->PRMODECONT.AC;
}

void GSState::GIFRegHandlerPRMODE(const GIFReg* RESTRICT r)
{
	GL_REG("PRMODE = 0x%x_%x", r->U32[1], r->U32[0]);

	// We're in PRIM mode, need to ignore any writes
	if (m_env.PRMODECONT.AC)
		return;

	const u32 _PRIM = m_env.PRIM.PRIM;
	m_env.PRIM = r->PRMODE;
	m_env.PRIM.PRIM = _PRIM;

	if ((m_prev_env.PRIM.U32[0] ^ m_env.PRIM.U32[0]) & PRIM_REG_MASK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_PRIM);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_PRIM);

	UpdateContext();
}

void GSState::GIFRegHandlerTEXCLUT(const GIFReg* RESTRICT r)
{
	GL_REG("TEXCLUT = 0x%x_%x", r->U32[1], r->U32[0]);

	m_env.TEXCLUT = r->TEXCLUT;
}

void GSState::GIFRegHandlerSCANMSK(const GIFReg* RESTRICT r)
{
	m_env.SCANMSK = r->SCANMSK;

	if (m_env.SCANMSK.MSK & 2)
		m_scanmask_used = 2;

	if (m_prev_env.SCANMSK.MSK != m_env.SCANMSK.MSK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_SCANMSK);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_SCANMSK);
}

template <int i>
void GSState::GIFRegHandlerMIPTBP1(const GIFReg* RESTRICT r)
{
	GL_REG("MIPTBP1_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	m_env.CTXT[i].MIPTBP1 = r->MIPTBP1;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].MIPTBP1.U64 ^ m_env.CTXT[i].MIPTBP1.U64) & MIPTBP_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_MIPTBP1);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_MIPTBP1);
	}
}

template <int i>
void GSState::GIFRegHandlerMIPTBP2(const GIFReg* RESTRICT r)
{
	GL_REG("MIPTBP2_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	m_env.CTXT[i].MIPTBP2 = r->MIPTBP2;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].MIPTBP2.U64 ^ m_env.CTXT[i].MIPTBP2.U64) & MIPTBP_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_MIPTBP2);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_MIPTBP2);
	}
}

void GSState::GIFRegHandlerTEXA(const GIFReg* RESTRICT r)
{
	GL_REG("TEXA = 0x%x_%x", r->U32[1], r->U32[0]);

	m_env.TEXA = r->TEXA;

	if ((m_prev_env.TEXA.U64 ^ m_env.TEXA.U64) & TEXA_REG_MASK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_TEXA);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_TEXA);
}

void GSState::GIFRegHandlerFOGCOL(const GIFReg* RESTRICT r)
{
	GL_REG("FOGCOL = 0x%x_%x", r->U32[1], r->U32[0]);

	m_env.FOGCOL = r->FOGCOL;

	if ((m_prev_env.FOGCOL.U32[0] ^ m_env.FOGCOL.U32[0]) & FOGCOL_REG_MASK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_FOGCOL);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_FOGCOL);
}

void GSState::GIFRegHandlerTEXFLUSH(const GIFReg* RESTRICT r)
{
	GL_REG("TEXFLUSH = 0x%x_%x PRIM TME %x", r->U32[1], r->U32[0], PRIM->TME);

	// No need to do a flush if TEX0 has changed
	if (!(m_dirty_gs_regs & (1 << DIRTY_REG_TEX0)))
		m_texflush_flag = true;
}

template <int i>
void GSState::GIFRegHandlerSCISSOR(const GIFReg* RESTRICT r)
{
	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].SCISSOR.U64 ^ r->SCISSOR.U64) & SCISSOR_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_SCISSOR);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_SCISSOR);
	}

	if (m_env.CTXT[i].SCISSOR.U64 == r->SCISSOR.U64)
		return;

	m_env.CTXT[i].SCISSOR = r->SCISSOR;
	m_env.CTXT[i].UpdateScissor();

	UpdateScissor();
}

// A/B/C/D are two-bit selectors. Hardware treats 3 as 2; clear each low
// selector bit when its high bit is set, preserving FIX and reserved bits.
static __fi u64 GSNormalizeAlphaSelectors(u64 value)
{
	return value & ~((value >> 1) & 0x55ull);
}

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
extern "C" __noinline u64 EmuCoreXOracleNormalizeGSAlpha(u64 value, bool reference)
{
	if (!reference)
		return GSNormalizeAlphaSelectors(value);
	GIFRegALPHA alpha;
	alpha.U64 = value;
	alpha.A = std::clamp<u32>(alpha.A, 0, 2);
	alpha.B = std::clamp<u32>(alpha.B, 0, 2);
	alpha.C = std::clamp<u32>(alpha.C, 0, 2);
	alpha.D = std::clamp<u32>(alpha.D, 0, 2);
	return alpha.U64;
}
#endif

template <int i>
void GSState::GIFRegHandlerALPHA(const GIFReg* RESTRICT r)
{
	GL_REG("ALPHA = 0x%x_%x", r->U32[1], r->U32[0]);

	m_env.CTXT[i].ALPHA.U64 = GSNormalizeAlphaSelectors(r->ALPHA.U64);

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].ALPHA.U64 ^ m_env.CTXT[i].ALPHA.U64) & ALPHA_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_ALPHA);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_ALPHA);
	}
}

void GSState::GIFRegHandlerDIMX(const GIFReg* RESTRICT r)
{
	m_env.DIMX = r->DIMX;

	if ((m_prev_env.DIMX.U64 ^ m_env.DIMX.U64) & DIMX_REG_MASK)
		m_dirty_gs_regs |= (1 << DIRTY_REG_DIMX);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_DIMX);
}

void GSState::GIFRegHandlerDTHE(const GIFReg* RESTRICT r)
{
	m_env.DTHE = r->DTHE;

	if (m_prev_env.DTHE.DTHE != m_env.DTHE.DTHE)
		m_dirty_gs_regs |= (1 << DIRTY_REG_DTHE);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_DTHE);
}

void GSState::GIFRegHandlerCOLCLAMP(const GIFReg* RESTRICT r)
{
	m_env.COLCLAMP = r->COLCLAMP;

	if (m_prev_env.COLCLAMP.CLAMP != m_env.COLCLAMP.CLAMP)
		m_dirty_gs_regs |= (1 << DIRTY_REG_COLCLAMP);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_COLCLAMP);
}

template <int i>
void GSState::GIFRegHandlerTEST(const GIFReg* RESTRICT r)
{
	m_env.CTXT[i].TEST = r->TEST;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].TEST.U32[0] ^ m_env.CTXT[i].TEST.U32[0]) & TEST_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_TEST);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_TEST);
	}
}

void GSState::GIFRegHandlerPABE(const GIFReg* RESTRICT r)
{
	m_env.PABE = r->PABE;

	if (m_prev_env.PABE.PABE != m_env.PABE.PABE)
		m_dirty_gs_regs |= (1 << DIRTY_REG_PABE);
	else
		m_dirty_gs_regs &= ~(1 << DIRTY_REG_PABE);
}

template <int i>
void GSState::GIFRegHandlerFBA(const GIFReg* RESTRICT r)
{
	m_env.CTXT[i].FBA = r->FBA;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if (m_prev_env.CTXT[i].FBA.FBA != m_env.CTXT[i].FBA.FBA)
			m_dirty_gs_regs |= (1 << DIRTY_REG_FBA);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_FBA);
	}
}

template <int i>
void GSState::GIFRegHandlerFRAME(const GIFReg* RESTRICT r)
{
	GL_REG("FRAME_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	GIFRegFRAME NewFrame = r->FRAME;
	// FBW is clamped to 32
	NewFrame.FBW = std::min(NewFrame.FBW, 32U);

	if ((NewFrame.PSM & 0x30) == 0x30)
		m_env.CTXT[i].ZBUF.PSM &= ~0x30;
	else
		m_env.CTXT[i].ZBUF.PSM |= 0x30;

	if ((m_env.CTXT[i].FRAME.U32[0] ^ NewFrame.U32[0]) & 0x3f3f01ff) // FBP FBW PSM
	{
		m_env.CTXT[i].offset.fb = m_mem.GetOffset(NewFrame.Block(), NewFrame.FBW, NewFrame.PSM);
		m_env.CTXT[i].offset.zb = m_mem.GetOffset(m_env.CTXT[i].ZBUF.Block(), NewFrame.FBW, m_env.CTXT[i].ZBUF.PSM);
		m_env.CTXT[i].offset.fzb4 = m_mem.GetPixelOffset4(NewFrame, m_env.CTXT[i].ZBUF);
	}

	m_env.CTXT[i].FRAME = NewFrame;

	switch (m_env.CTXT[i].FRAME.PSM)
	{
		case PSMT8H:
			// Berserk uses the format to only update the alpha channel
			GL_INS("CORRECT FRAME FORMAT replaces PSMT8H by PSMCT32/0x00FF_FFFF");
			m_env.CTXT[i].FRAME.PSM = PSMCT32;
			m_env.CTXT[i].FRAME.FBMSK = 0x00FFFFFF;
			break;
		case PSMT4HH: // Not tested. Based on PSMT8H behavior
			GL_INS("CORRECT FRAME FORMAT replaces PSMT4HH by PSMCT32/0x0FFF_FFFF");
			m_env.CTXT[i].FRAME.PSM = PSMCT32;
			m_env.CTXT[i].FRAME.FBMSK = 0x0FFFFFFF;
			break;
		case PSMT4HL: // Not tested. Based on PSMT8H behavior
			GL_INS("CORRECT FRAME FORMAT replaces PSMT4HL by PSMCT32/0xF0FF_FFFF");
			m_env.CTXT[i].FRAME.PSM = PSMCT32;
			m_env.CTXT[i].FRAME.FBMSK = 0xF0FFFFFF;
			break;
		default:
			break;
	}

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].FRAME.U64 ^ m_env.CTXT[i].FRAME.U64) & FRAME_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_FRAME);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_FRAME);
	}
}

template <int i>
void GSState::GIFRegHandlerZBUF(const GIFReg* RESTRICT r)
{
	GL_REG("ZBUF_%d = 0x%x_%x", i, r->U32[1], r->U32[0]);

	GIFRegZBUF ZBUF = r->ZBUF;

	// We tested this on the PS2 and it seems to be that when the FRAME is a Z format,
	// the Z buffer is forced to use color swizzling.
	// Powerdrome relies on this behavior to clear the z buffer by drawing 32 pixel wide strips, skipping 32,
	// causing the FRAME to do one strip and the Z to do the other 32 due to the block arrangement.
	// Other games listed here also hit this Color/Z swap behaviour without masking Z so could be problematic:
	// Black, Driver Parallel Lines, Driv3r, Dropship, DT Racer, Scarface, The Simpsons, THP8
	if ((m_env.CTXT[i].FRAME.PSM & 0x30) == 0x30)
		ZBUF.PSM &= ~0x30;
	else
		ZBUF.PSM |= 0x30;

	if ((m_env.CTXT[i].ZBUF.U32[0] ^ ZBUF.U32[0]) & 0x3f0001ff) // ZBP PSM
	{
		m_env.CTXT[i].offset.zb = m_mem.GetOffset(ZBUF.Block(), m_env.CTXT[i].FRAME.FBW, ZBUF.PSM);
		m_env.CTXT[i].offset.fzb4 = m_mem.GetPixelOffset4(m_env.CTXT[i].FRAME, ZBUF);
	}

	m_env.CTXT[i].ZBUF = ZBUF;

	if (i == m_prev_env.PRIM.CTXT)
	{
		if ((m_prev_env.CTXT[i].ZBUF.U64 ^ m_env.CTXT[i].ZBUF.U64) & ZBUF_REG_MASK)
			m_dirty_gs_regs |= (1 << DIRTY_REG_ZBUF);
		else
			m_dirty_gs_regs &= ~(1 << DIRTY_REG_ZBUF);
	}
}

void GSState::GIFRegHandlerBITBLTBUF(const GIFReg* RESTRICT r)
{
	// TODO: Paletted formats
	// There is a memory bug on the GS as it relates to the transfering of
	// 8-bit and 4-bit formats needing an even buffer width due to the
	// second half of the page being addressed by TBW/2
	//
	// namcoXcapcom: Apparently uses DBW of 5 and 11 (and refers to them
	// in TEX0 later as 4 and 10 respectively). However I can find no
	// documentation on this problem, nothing in the game to suggest
	// it is broken and the code here for it was likely incorrect to begin with.

	GL_REG("BITBLTBUF = 0x%x_%x", r->U32[1], r->U32[0]);

	if (r->BITBLTBUF != m_env.BITBLTBUF)
		FlushWrite();

	m_env.BITBLTBUF = r->BITBLTBUF;
}

void GSState::GIFRegHandlerTRXPOS(const GIFReg* RESTRICT r)
{
	GL_REG("TRXPOS = 0x%x_%x", r->U32[1], r->U32[0]);

	if (r->TRXPOS != m_env.TRXPOS)
		FlushWrite();

	m_env.TRXPOS = r->TRXPOS;
}

void GSState::GIFRegHandlerTRXREG(const GIFReg* RESTRICT r)
{
	GL_REG("TRXREG = 0x%x_%x", r->U32[1], r->U32[0]);
	if (r->TRXREG != m_env.TRXREG)
		FlushWrite();

	m_env.TRXREG = r->TRXREG;
}

void GSState::GIFRegHandlerTRXDIR(const GIFReg* RESTRICT r)
{
	GL_REG("TRXDIR = 0x%x_%x", r->U32[1], r->U32[0]);

	FlushWrite();

	m_env.TRXDIR = r->TRXDIR;

	switch (m_env.TRXDIR.XDIR)
	{
		case 0: // host -> local
			RotateTransferPayload();
			m_tr.Init(m_env.TRXPOS, m_env.TRXREG, m_env.BITBLTBUF, true);
			break;
		case 1: // local -> host
			RotateTransferPayload();
			m_tr.Init(m_env.TRXPOS, m_env.TRXREG, m_env.BITBLTBUF, false);
			break;
		case 2: // local -> local
			CheckWriteOverlap(true, true);
			SubmitMove();
			break;
		default: // 3 deactivated as stated by manual. Tested on hardware and no transfers happen.
			break;
	}
}

void GSState::GIFRegHandlerHWREG(const GIFReg* RESTRICT r)
{
	GL_REG("HWREG = 0x%x_%x", r->U32[1], r->U32[0]);

	// don't bother if not host -> local
	// real hw ignores
	if (m_env.TRXDIR.XDIR != 0)
		return;

	Write(reinterpret_cast<const u8*>(r), 8); // haunting ground
}

void GSState::FlushDraw(GSFlushReason reason)
{
	if(GSConfig.UserHacks_DrawBuffering){FlushDrawBuffered(reason);return;}
	FlushWrite();

	if (m_index.tail > 0)
	{
		// Unless Vsync really needs the pending draw, don't do it when VSync happens as it can really screw up our heuristics when looking ahead.
		if (reason == VSYNC)
		{
			GSDrawingContext* draw_ctx = &m_prev_env.CTXT[m_prev_env.PRIM.CTXT];
			const u32 start_bp = GSLocalMemory::GetStartBlockAddress(draw_ctx->FRAME.Block(), draw_ctx->FRAME.FBW, draw_ctx->FRAME.PSM, temp_draw_rect);
			const u32 end_bp = GSLocalMemory::GetEndBlockAddress(draw_ctx->FRAME.Block(), draw_ctx->FRAME.FBW, draw_ctx->FRAME.PSM, temp_draw_rect);
			bool needs_flush[2] = {PCRTCDisplays.PCRTCDisplays[0].enabled, PCRTCDisplays.PCRTCDisplays[1].enabled};

			if (PCRTCDisplays.PCRTCDisplays[1].enabled)
			{
				const u32 out_start_bp = GSLocalMemory::GetStartBlockAddress(PCRTCDisplays.PCRTCDisplays[1].Block(), PCRTCDisplays.PCRTCDisplays[1].FBW, PCRTCDisplays.PCRTCDisplays[1].PSM, PCRTCDisplays.PCRTCDisplays[1].framebufferRect);
				const u32 out_end_bp = GSLocalMemory::GetEndBlockAddress(PCRTCDisplays.PCRTCDisplays[1].Block(), PCRTCDisplays.PCRTCDisplays[1].FBW, PCRTCDisplays.PCRTCDisplays[1].PSM, PCRTCDisplays.PCRTCDisplays[1].framebufferRect);

				if (out_start_bp > end_bp || out_end_bp < start_bp)
					needs_flush[1] = false;
			}
			
			if (PCRTCDisplays.PCRTCDisplays[0].enabled)
			{
				const u32 out_start_bp = GSLocalMemory::GetStartBlockAddress(PCRTCDisplays.PCRTCDisplays[0].Block(), PCRTCDisplays.PCRTCDisplays[0].FBW, PCRTCDisplays.PCRTCDisplays[0].PSM, PCRTCDisplays.PCRTCDisplays[0].framebufferRect);
				const u32 out_end_bp = GSLocalMemory::GetEndBlockAddress(PCRTCDisplays.PCRTCDisplays[0].Block(), PCRTCDisplays.PCRTCDisplays[0].FBW, PCRTCDisplays.PCRTCDisplays[0].PSM, PCRTCDisplays.PCRTCDisplays[0].framebufferRect);

				if (out_start_bp > end_bp || out_end_bp < start_bp)
					needs_flush[0] = false;
			}

			if (!needs_flush[0] && !needs_flush[1])
			{
				return;
			}
		}
		m_state_flush_reason = reason;

		// Used to prompt the current draw that it's modifying its own CLUT.
		CheckCLUTValidity(m_prev_env.PRIM.PRIM);

		if (m_dirty_gs_regs)
		{
			m_draw_env = &m_prev_env;
			PRIM = &m_prev_env.PRIM;
			UpdateContext();

			FlushPrim();

			m_draw_env = &m_env;
			PRIM = &m_env.PRIM;
			UpdateContext();

			m_backed_up_ctx = -1;
		}
		else
		{
			FlushPrim();
		}

		m_dirty_gs_regs = 0;
		temp_draw_rect = GSVector4i::zero();
	}

	m_state_flush_reason = GSFlushReason::UNKNOWN;
}

void GSState::Flush(GSFlushReason reason)
{
	if (!GSConfig.UserHacks_DrawBuffering && m_used_buffers_idx==1) { FlushDraw(reason); return; }
	SetDrawBuffDirty();FlushWrite();FlushBuffers(false,true,reason);ResetDrawBufferIdx();
}

void GSState::FlushWrite()
{
	if (m_back_records) { if (m_tr.write) FlushWriteSlow(); return; }
	if (!m_tr.write)
		return;

	const int len = m_tr.end - m_tr.start;

	if (len <= 0)
		return;

	GSVector4i r;

	r = m_tr.rect;

	// If the end isn't where it said it would be, we need to calculate the end point.
	// Star Wars - The Clone Wars just sets the rect to 16x4095 then YOLO's about half a page, then kills the transfer.
	// If we just nuke the whole lot, even though nothing has been transferred, we risk killing data we don't mean to.
	if (m_tr.end < m_tr.total && GSIsHardwareRenderer())
	{
		const GSLocalMemory::psm_t& psm_s = GSLocalMemory::m_psm[m_tr.m_blit.DPSM];
		// Convert to nibbles then back to bytes after, in case trbpp is 4.
		const u32 in_data_pixel_count = (((len * 2) + ((psm_s.trbpp / 4) - 1)) / (psm_s.trbpp / 4));
		const u32 rect_pixel_count = r.width() * r.height();

		if (rect_pixel_count > in_data_pixel_count)
		{
			const int calculated_height = ((in_data_pixel_count + (r.width() - 1)) / r.width());
			
			// Just setting the height should be okay...
			r.w = std::max(r.y + calculated_height, psm_s.bs.y);

			if (m_draw_transfers.size() > 0 && m_tr.m_blit.DBP == m_draw_transfers.back().blit.DBP)
			{
				m_draw_transfers.back().rect = m_draw_transfers.back().rect.runion(r);
			}
		}
	}

	FlushWeave();
	InvalidateVideoMem(m_env.BITBLTBUF, r);

	const GSLocalMemory::writeImage wi = GSLocalMemory::m_psm[m_env.BITBLTBUF.DPSM].wi;

	const int start_x = m_tr.x;
	const int start_y = m_tr.y;
	wi(m_mem, m_tr.x, m_tr.y, &m_tr.buff[m_tr.start], len, m_tr.m_blit, m_tr.m_pos, m_tr.m_reg);
	m_mem.MarkPagesWritten(m_mem.GetOffset(m_tr.m_blit.DBP, m_tr.m_blit.DBW, m_tr.m_blit.DPSM), m_tr.rect);
	if (m_env.BITBLTBUF.DPSM != m_tr.m_blit.DPSM)
		m_mem.MarkPagesWritten(m_mem.GetOffset(m_tr.m_blit.DBP, m_tr.m_blit.DBW, m_env.BITBLTBUF.DPSM), m_tr.rect);
	if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous)
	{
		const std::lock_guard lock(m_async_readback_mutex);
		int async_x = start_x;
		int async_y = start_y;
		wi(m_async_readback_mem, async_x, async_y, &m_tr.buff[m_tr.start], len, m_tr.m_blit, m_tr.m_pos, m_tr.m_reg);
		MarkAsyncReadbackPagesWritten(
			m_async_readback_mem.GetOffset(m_tr.m_blit.DBP, m_tr.m_blit.DBW, m_tr.m_blit.DPSM), r);
	}

	m_tr.start += len;

	g_perfmon.Put(GSPerfMon::Swizzle, len);
	s_transfer_n++;
	if (m_tr.start >= m_tr.total)
		m_env.TRXDIR.XDIR = 3;
}

// This function decides if the context has changed in a way which warrants flushing the draw.
inline bool GSState::TestDrawChanged()
{
	// Check if PRIM has changed we need to check if it's just a different triangle or the context is changing.
	if (m_dirty_gs_regs & (1 << DIRTY_REG_PRIM))
	{
		u32 prim_mask = PRIM_REG_MASK;

		if (GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM) == GSUtil::GetPrimClass(m_env.PRIM.PRIM))
			prim_mask &= ~0x7;
		else
			return true;

		if ((m_env.PRIM.U32[0] ^ m_prev_env.PRIM.U32[0]) & prim_mask)
			return true;

		m_dirty_gs_regs &= ~(1 << DIRTY_REG_PRIM);

		// Shortcut, a bunch of games just change the prim reg
		if (!m_dirty_gs_regs)
			return false;
	}

	if ((m_dirty_gs_regs & ((1 << DIRTY_REG_TEST) | (1 << DIRTY_REG_SCISSOR) | (1 << DIRTY_REG_XYOFFSET) | (1 << DIRTY_REG_SCANMSK) | (1 << DIRTY_REG_DTHE))) || ((m_dirty_gs_regs & (1 << DIRTY_REG_DIMX)) && m_prev_env.DTHE.DTHE))
		return true;

	if (m_prev_env.PRIM.ABE && (m_dirty_gs_regs & ((1 << DIRTY_REG_ALPHA) | (1 << DIRTY_REG_PABE))))
		return true;

	if (m_prev_env.PRIM.FGE && (m_dirty_gs_regs & (1 << DIRTY_REG_FOGCOL)))
		return true;

	const int context = m_prev_env.PRIM.CTXT;
	const GSDrawingContext& ctx = m_prev_env.CTXT[context];
	// If the frame is getting updated check the FRAME, otherwise, we can ignore it
	if ((ctx.TEST.ATST != ATST_NEVER) || !ctx.TEST.ATE || (ctx.TEST.AFAIL & 1) || ctx.TEST.DATE)
	{
		if ((m_dirty_gs_regs & ((1 << DIRTY_REG_FRAME) | (1 << DIRTY_REG_COLCLAMP) | (1 << DIRTY_REG_FBA))))
			return true;
	}

	if ((ctx.TEST.ATST != ATST_NEVER) || !ctx.TEST.ATE || ctx.TEST.AFAIL == AFAIL_ZB_ONLY)
	{
		if (m_dirty_gs_regs & (1 << DIRTY_REG_ZBUF))
			return true;
	}

	if (m_prev_env.PRIM.TME)
	{
		if (m_dirty_gs_regs & ((1 << DIRTY_REG_TEX0) | (1 << DIRTY_REG_TEX1) | (1 << DIRTY_REG_CLAMP) | (1 << DIRTY_REG_TEXA)))
			return true;

		if(ctx.TEX1.MXL > 0 && (m_dirty_gs_regs & ((1 << DIRTY_REG_MIPTBP1) | (1 << DIRTY_REG_MIPTBP2))))
			return true;
	}

	m_dirty_gs_regs = 0;

	return false;
}

u32 GSState::CalcMask(int exp, int max_exp)
{
	const int amount = 9 + (max_exp - exp);

	return (1 << std::min(amount, 23)) - 1;
}

void GSState::FlushPrim()
{
	InvalidateNativeMirror();
	if (m_index.tail == 0)
		return;

	// Front side: clear texture cache flushed flag, since we're reading from it.
	// Front-computable (PRIM is the draw env's) and read by the front-side
	// autoflush/overlap checks — never crosses in the record.
	m_texflush_flag = PRIM->TME ? false : m_texflush_flag;

	// Front side: capture the carry-over window before the executor's texel
	// rounding and Draw() mutate the vertex buffer in place — carried vertices
	// stay pre-rounding, same as today.
	GSVertex buff[2];
	u32 unused = 0;

	const u32 head = m_vertex.head;
	const u32 tail = m_vertex.tail;
	const u32 next = m_vertex.next;

	if (tail > head)
	{
		switch (m_env.PRIM.PRIM)
		{
			case GS_POINTLIST:
				pxAssert(0);
				break;
			case GS_LINELIST:
			case GS_LINESTRIP:
			case GS_SPRITE:
				unused = 1;
				buff[0] = m_vertex.buff[tail - 1];
				break;
			case GS_TRIANGLELIST:
			case GS_TRIANGLESTRIP:
				unused = std::min<u32>(tail - head, 2);
				memcpy(buff, &m_vertex.buff[tail - unused], sizeof(GSVertex) * 2);
				break;
			case GS_TRIANGLEFAN:
				buff[0] = m_vertex.buff[head];
				unused = 1;
				if (tail - 1 > head)
				{
					buff[1] = m_vertex.buff[tail - 1];
					unused = 2;
				}
				break;
			case GS_INVALID:
				break;
			default:
				ASSUME(0);
		}

		pxAssert((int)unused < GSUtil::GetVertexCount(PRIM->PRIM));
	}

	// Front side: draw serials are front-assigned — the front decides draw order.
	if (m_back_records) ++m_front_draw_serial; else ++s_n;

	const GSBackQueue::DrawPrivRegs priv = CaptureDrawPrivRegs();

	if (m_back_records)
	{
		// Hand the live buffers to a pool node: snapshot the buffer structs into
		// the node, then exchange heap arrays — the node keeps the draw's data
		// for the consumer, the parse slot takes the node's recycled arrays as
		// its fresh buffers. Everything else about the slot (xy ring, counters)
		// is untouched, and the reset below re-initializes it exactly as today.
		GSBackQueue::DrawNode* node = AcquireDrawNode();
		GSVertex* fresh_vbuff = node->vb.buff;
		GSVertex* fresh_vcopy = node->vb.buff_copy;
		const u32 fresh_maxcount = node->vb.maxcount;
		u16* fresh_ibuff = node->ib.buff;

#if defined(ARCH_ARM64)
		node->fused_trace=m_fused_trace;
#endif
		node->vb = m_vertex;
		node->ib = m_index;

		m_vertex.buff = fresh_vbuff;
		m_vertex.buff_copy = fresh_vcopy;
		m_vertex.maxcount = fresh_maxcount;
		m_index.buff = fresh_ibuff;

		GSBackQueue::DrawRecord rec;
		std::memcpy(&rec.draw_env, &m_prev_env, sizeof(rec.draw_env));
		std::memcpy(&rec.next_env, &m_env, sizeof(rec.next_env));
		rec.next_v = m_v;
		rec.draw_rect = temp_draw_rect;
		rec.native_draw_rect = temp_native_draw_rect;
		rec.vertex = &node->vb;
		rec.index = &node->ib;
		rec.node = node;
		rec.draw_serial = ParseDrawSerial();
		rec.backed_up_ctx = m_backed_up_ctx;
		rec.dirty_gs_regs = m_dirty_gs_regs;
		rec.flush_reason = m_state_flush_reason;
		rec.channel_shuffle_finish = m_channel_shuffle_finish;
		rec.packed_uv_hack_flag = m_isPackedUV_HackFlag;
		rec.priv = priv;

		// m_channel_shuffle_finish is written on BOTH sides: the front's
		// ApplyTEX0 sets it as a one-shot "abort shuffle skip" message, while
		// the draw path sets AND clears it as back-persistent shuffle state.
		// On the split front the capture above delivers the message, so clear
		// our copy (edge semantics) — the executor ORs it into the back's
		// authoritative copy instead of level-installing. On a single object
		// the member IS the authoritative copy: leave it alone.
		if (m_mem_target != this)
			m_channel_shuffle_finish = false;

		// The consumer releases the node after the tail runs.
		PushRecord(GSBackQueue::RecordType::Draw, rec);
#if defined(ARCH_ARM64)
		m_fused_trace.Invalidate();
#endif

		// GSC_IRem clears SCANMSK in the parse environment at the start of the draw, and on a
		// single object that clear lasts until the game writes SCANMSK again. On the split the
		// hook clears the back's installed copy, which the next record overwrites, so repeat it
		// here for every draw that reaches Draw(). Not exact for a draw the hook's own skip
		// counter lets through (back-side state): a single object leaves the mask set there.
		if (m_mem_target != this && m_mem_target->DrawClearsScanMask() &&
			!(m_context->TEST.ZTE && m_context->TEST.ZTST == ZTST_NEVER))
		{
			m_env.SCANMSK.MSK = 0;
			m_prev_env.SCANMSK.MSK = 0;
		}
	}
	else
	{
		// Off path: every field the record would carry is captured from live
		// state and installed back over the same live state, so the round-trip
		// is an identity — skip it and run the tail directly.
		m_draw_priv = priv;
		DrawRecordTail(ParseDrawSerial());
	}

	// Front side: reset the buffer and rebuild the carry-over window. Inline this
	// must run after the executor (Draw reads the buffer); with the pool handoff
	// (GV7-1) it targets the fresh front buffer instead.
	m_index.tail = 0;
	m_vertex.head = 0;

	if (unused > 0)
	{
		memcpy(m_vertex.buff, buff, sizeof(GSVertex) * unused);

		m_vertex.tail = unused;
		m_vertex.next = next > head ? next - head : 0;

		// If it's a Triangle fan the XY buffer needs to be updated to point to the correct head vert
		// Jak 3 shadows get spikey (with autoflush) if you don't.
		if (m_env.PRIM.PRIM == GS_TRIANGLEFAN)
		{
			for (u32 i = 0; i < unused; i++)
			{
				GSVector4i* RESTRICT vert_ptr = (GSVector4i*)&m_vertex.buff[i];
				GSVector4i v = vert_ptr[1];
				v = v.xxxx().u16to32().sub32(m_xyof);
				m_vertex.xy[i & 3] = v;
				m_vertex.xy_tail = unused;
			}
		}
	}
	else
	{
		m_vertex.tail = 0;
		m_vertex.next = 0;
	}
}
GSVector4i GSState::GetTEX0Rect(const GSDrawingContext& prev_ctx)
{
	GSVector4i ret = GSVector4i::zero();

	if (prev_ctx.CLAMP.WMS <= 1) // CLAMP/REPEAT
	{
		ret.x = 0;
		ret.z = 1 << prev_ctx.TEX0.TW;
	}
	else if (prev_ctx.CLAMP.WMS == 3) // REGION_REPEAT
	{
		ret.x = prev_ctx.CLAMP.MAXU;
		ret.z = prev_ctx.CLAMP.MAXU | prev_ctx.CLAMP.MINU;
	}
	else // 2 REGION_CLAMP
	{
		ret.x = prev_ctx.CLAMP.MINU;
		ret.z = prev_ctx.CLAMP.MAXU;
	}

	if (prev_ctx.CLAMP.WMT <= 1) // CLAMP/REPEAT
	{
		ret.y = 0;
		ret.w = 1 << prev_ctx.TEX0.TH;
	}
	else if (prev_ctx.CLAMP.WMT == 3) // REGION_REPEAT
	{
		ret.y = prev_ctx.CLAMP.MAXV;
		ret.w = prev_ctx.CLAMP.MAXV | prev_ctx.CLAMP.MINV;
	}
	else // 2 REGION_CLAMP
	{
		ret.y = prev_ctx.CLAMP.MINV;
		ret.w = prev_ctx.CLAMP.MAXV;
	}

	return ret;
}

void GSState::CheckWriteOverlap(bool req_write, bool req_read)
{
	const int w = m_env.TRXREG.RRW;
	const int h = m_env.TRXREG.RRH;
	const GIFRegBITBLTBUF& blit = m_env.BITBLTBUF;

	const GSVector4i write_rect = GSVector4i(m_env.TRXPOS.DSAX, m_env.TRXPOS.DSAY, m_env.TRXPOS.DSAX + w, m_env.TRXPOS.DSAY + h);
	const u32 write_start_bp = GSLocalMemory::GetStartBlockAddress(blit.DBP, blit.DBW, blit.DPSM, write_rect);
	const u32 write_end_bp = ((GSLocalMemory::GetEndBlockAddress(blit.DBP, blit.DBW, blit.DPSM, write_rect) + 1) + (GS_BLOCKS_PER_PAGE - 1)) & ~(GS_BLOCKS_PER_PAGE - 1);
	const GSVector4i read_rect = GSVector4i(m_env.TRXPOS.SSAX, m_env.TRXPOS.SSAY, m_env.TRXPOS.SSAX + w, m_env.TRXPOS.SSAY + h);
	// The same for every draw that waits, so worked out once.
	const GSLocalMemory::BlockSpan write_span = req_write ? GSLocalMemory::GetBlockSpan(blit.DBP, blit.DBW, blit.DPSM, write_rect) : GSLocalMemory::BlockSpan{};
	const GSLocalMemory::BlockSpan read_span = req_read ? GSLocalMemory::GetBlockSpan(blit.SBP, blit.SBW, blit.SPSM, read_rect) : GSLocalMemory::BlockSpan{};
	const auto written = [&write_span](u32 bp, u32 bw, u32 psm, const GSVector4i& rect) {
		return GSLocalMemory::HasOverlap(write_span, GSLocalMemory::GetBlockSpan(bp, bw, psm, rect));
	};
	const auto read = [&read_span](u32 bp, u32 bw, u32 psm, const GSVector4i& rect) {
		return GSLocalMemory::HasOverlap(read_span, GSLocalMemory::GetBlockSpan(bp, bw, psm, rect));
	};

	for (int i = 0; i < m_used_buffers_idx; i++)
	{
		GSIndexBuff* cur_index_buff = &m_index_buffers[i];
		GSVertexBuff* cur_vertex_buff = &m_vertex_buffers[i];
		const GSDrawingEnvironment& prev_env = BufferEnv(i);
		const GSDrawingContext& prev_ctx = prev_env.CTXT[prev_env.PRIM.CTXT];

		if (cur_index_buff->tail > 0)
		{
			GSVector4i tex_rect = prev_env.PRIM.TME ? GetTEX0Rect(prev_ctx) : GSVector4i::zero();
			// Only flush on a NEW transfer if a pending one is using the same address or overlap.
			// Check Fast & Furious (Hardare mode) and Assault Suits Valken (either renderer) and Tomb Raider - Angel of Darkness menu (TBP != DBP but overlaps).
			// Cartoon Network overwrites its own Z buffer in the middle of a draw.
			// Alias wraps its transfers, so be careful
			if (req_write && prev_env.PRIM.TME)
			{
				// Tex rect could be invalid showing 1024x1024 when it isn't. If the frame is only 1 page wide, it's either a big strip or a single page draw.
				// This large texture causes misdetection of overlapping writes, causing our heuristics in the hardware renderer for future draws to be missing.
				// Either way if we check the queued up coordinates, it should give us a fair idea. (Cabela's Trophy Bucks)
				if (prev_ctx.FRAME.FBW == 1 && static_cast<u32>(tex_rect.width()) > (prev_ctx.TEX0.TBW * 64))
				{
					GSVector4i tex_draw_rect = GSVector4i::zero();
					for (u32 i = 0; i < cur_index_buff->tail; i++)
					{
						const GSVertex* v = &cur_vertex_buff->buff[cur_index_buff->buff[i]];
						GSVector2i tex_coord;
						if (PRIM->FST)
						{
							tex_coord.x = v->U >> 4;
							tex_coord.y = v->V >> 4;
						}
						else
						{
							const float s = std::min((v->ST.S / v->RGBAQ.Q), 1.0f);
							const float t = std::min((v->ST.T / v->RGBAQ.Q), 1.0f);

							tex_coord.x = static_cast<int>(std::round((1 << prev_ctx.TEX0.TW) * s));
							tex_coord.y = static_cast<int>(std::round((1 << prev_ctx.TEX0.TH) * t));
						}

						if (i == 0)
						{
							tex_draw_rect.x = tex_coord.x;
							tex_draw_rect.y = tex_coord.y;
							tex_draw_rect.z = tex_coord.x;
							tex_draw_rect.w = tex_coord.y;

							continue;
						}

						tex_draw_rect.x = std::min(tex_draw_rect.x, tex_coord.x);
						tex_draw_rect.z = std::max(tex_draw_rect.z, tex_coord.x);
						tex_draw_rect.y = std::min(tex_draw_rect.y, tex_coord.y);
						tex_draw_rect.w = std::max(tex_draw_rect.w, tex_coord.y);
					}

					tex_rect = tex_rect.rintersect(tex_draw_rect);
				}

				if (written(prev_ctx.TEX0.TBP0, prev_ctx.TEX0.TBW, prev_ctx.TEX0.PSM, tex_rect))
				{
					Flush(GSFlushReason::UPLOADDIRTYTEX);
					continue;
				}
				if (prev_ctx.TEX1.MXL > 0 && prev_ctx.TEX1.MMIN >= 2 && prev_ctx.TEX1.MMIN <= 5)
				{
					switch (prev_ctx.TEX1.MXL)
					{
						case 6:
							if (written(prev_ctx.MIPTBP2.TBP6, prev_ctx.MIPTBP2.TBW6, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 6, tex_rect.y >> 6, tex_rect.z >> 6, tex_rect.w >> 6)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							[[fallthrough]];
						case 5:
							if (written(prev_ctx.MIPTBP2.TBP5, prev_ctx.MIPTBP2.TBW5, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 5, tex_rect.y >> 5, tex_rect.z >> 5, tex_rect.w >> 5)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							[[fallthrough]];
						case 4:
							if (written(prev_ctx.MIPTBP2.TBP4, prev_ctx.MIPTBP2.TBW4, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 4, tex_rect.y >> 4, tex_rect.z >> 4, tex_rect.w >> 4)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							[[fallthrough]];
						case 3:
							if (written(prev_ctx.MIPTBP1.TBP3, prev_ctx.MIPTBP1.TBW3, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 3, tex_rect.y >> 3, tex_rect.z >> 3, tex_rect.w >> 3)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							[[fallthrough]];
						case 2:
							if (written(prev_ctx.MIPTBP1.TBP2, prev_ctx.MIPTBP1.TBW2, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 2, tex_rect.y >> 2, tex_rect.z >> 2, tex_rect.w >> 2)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							[[fallthrough]];
						case 1:
							if (written(prev_ctx.MIPTBP1.TBP1, prev_ctx.MIPTBP1.TBW1, prev_ctx.TEX0.PSM, GSVector4i(tex_rect.x >> 1, tex_rect.y >> 1, tex_rect.z >> 1, tex_rect.w >> 1)))
							{
								Flush(GSFlushReason::UPLOADDIRTYTEX);
								continue;
							}
							break;
					}
				}
			}

			const u32 frame_mask = GSLocalMemory::m_psm[prev_ctx.FRAME.PSM].fmsk;
			const bool frame_required = (!(prev_ctx.TEST.ATE && prev_ctx.TEST.ATST == 0 && (prev_ctx.TEST.AFAIL == 2 || prev_ctx.TEST.AFAIL == 0)) && ((prev_ctx.FRAME.FBMSK & frame_mask) != frame_mask)) || prev_ctx.TEST.DATE;
			const GSVector4i draw_rect = (m_current_buffer_idx == i) ? temp_draw_rect : m_env_buffers[i].draw_rect;
			if (frame_required)
			{
				const GSFlushReason reason = req_write ? (req_read ? GSFlushReason::LOCALTOLOCALMOVE : GSFlushReason::UPLOADDIRTYFRAME) : GSFlushReason::DOWNLOADFIFO;

				if ((req_write && (blit.DBP == prev_ctx.FRAME.Block() || written(prev_ctx.FRAME.Block(), prev_ctx.FRAME.FBW, prev_ctx.FRAME.PSM, draw_rect))) ||
					(req_read && (blit.DBP == prev_ctx.FRAME.Block() || read(prev_ctx.FRAME.Block(), prev_ctx.FRAME.FBW, prev_ctx.FRAME.PSM, draw_rect))))
				{
					Flush(reason);
					continue;
				}
			}

			const bool zbuf_required = (!(prev_ctx.TEST.ATE && prev_ctx.TEST.ATST == 0 && prev_ctx.TEST.AFAIL != 2) && !prev_ctx.ZBUF.ZMSK) || (prev_ctx.TEST.ZTE && prev_ctx.TEST.ZTST > ZTST_ALWAYS);
			if (zbuf_required)
			{
				const GSFlushReason reason = req_write ? (req_read ? GSFlushReason::LOCALTOLOCALMOVE : GSFlushReason::UPLOADDIRTYZBUF) : GSFlushReason::DOWNLOADFIFO;

				if ((req_write && (blit.DBP == prev_ctx.ZBUF.Block() || written(prev_ctx.ZBUF.Block(), prev_ctx.FRAME.FBW, prev_ctx.ZBUF.PSM, draw_rect))) ||
					(req_read && (blit.DBP == prev_ctx.ZBUF.Block() || read(prev_ctx.ZBUF.Block(), prev_ctx.FRAME.FBW, prev_ctx.ZBUF.PSM, draw_rect))))
				{
					Flush(reason);
					continue;
				}
			}
		}
	}

	if (req_write)
	{
		// Invalid the CLUT if it crosses paths.
		m_mem.m_clut.InvalidateRange(write_start_bp, write_end_bp);
	}
}

void GSState::Write(const u8* mem, int len)
{
	if (m_back_records) { WriteQueued(mem,len); return; }
	if (m_env.TRXDIR.XDIR == 3)
		return;

	CheckWriteOverlap(true, false);

	if (!m_tr.Update(m_tr.w, m_tr.h, GSLocalMemory::m_psm[m_tr.m_blit.DPSM].trbpp, len))
	{
		m_env.TRXDIR.XDIR = 3;
		return;
	}

	GIFRegBITBLTBUF& blit = m_tr.m_blit;
	const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[blit.DPSM];

	if (m_tr.end == 0)
	{
		FlushWeave();
		GSVector4i r;

		r = m_tr.rect;

		s_last_transfer_draw_n = s_n;
		// Store the transfer for preloading new RT's.
		if ((m_draw_transfers.size() > 0 && blit.DBP == m_draw_transfers.back().blit.DBP && m_draw_transfers.back().transfer_type == EEGS_TransferType::EE_to_GS))
		{
			// Same BP, let's update the rect.
			GSUploadQueue transfer = m_draw_transfers.back();
			m_draw_transfers.pop_back();
			transfer.rect = transfer.rect.runion(r);
			transfer.draw = s_n;
			m_draw_transfers.push_back(transfer);
		}
		else
		{
			const GSUploadQueue new_transfer = {blit, s_n, r, EEGS_TransferType::EE_to_GS};
			m_draw_transfers.push_back(new_transfer);
		}

		GL_CACHE("Write! %u ...  => 0x%x W:%d F:%s (DIR %d%d), dPos(%d %d) size(%d %d) draw %lld", s_transfer_n,
				blit.DBP, blit.DBW, GSUtil::GetPSMName(blit.DPSM),
				m_tr.m_pos.DIRX, m_tr.m_pos.DIRY,
				m_tr.x, m_tr.y, m_tr.w, m_tr.h, s_n);

		if (len >= m_tr.total)
		{
			// received all data in one piece, no need to buffer it
			InvalidateVideoMem(blit, r);

			const int start_x = m_tr.x;
			const int start_y = m_tr.y;
			psm.wi(m_mem, m_tr.x, m_tr.y, mem, m_tr.total, blit, m_tr.m_pos, m_tr.m_reg);
			m_mem.MarkPagesWritten(m_mem.GetOffset(blit.DBP, blit.DBW, blit.DPSM), m_tr.rect);
			if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous)
			{
				const std::lock_guard lock(m_async_readback_mutex);
				int async_x = start_x;
				int async_y = start_y;
				psm.wi(m_async_readback_mem, async_x, async_y, mem, m_tr.total, blit, m_tr.m_pos, m_tr.m_reg);
				MarkAsyncReadbackPagesWritten(
					m_async_readback_mem.GetOffset(blit.DBP, blit.DBW, blit.DPSM), r);
			}

			m_tr.start = m_tr.end = m_tr.total;

			g_perfmon.Put(GSPerfMon::Swizzle, len);
			s_transfer_n++;
			m_env.TRXDIR.XDIR = 3;
			return;
		}
	}

	memcpy(&m_tr.buff[m_tr.end], mem, len);

	m_tr.end += len;

	if (m_tr.end >= m_tr.total)
		FlushWrite();
}

void GSState::InitReadFIFO(u8* mem, int len)
{
	DrainBackQueue();
	// No size or already a transfer in progress.
	if (len <= 0 || m_tr.total != 0)
		return;

	if (m_env.TRXDIR.XDIR == 3)
		return;

	const int w = m_env.TRXREG.RRW;
	const int h = m_env.TRXREG.RRH;

	const u16 bpp = GSLocalMemory::m_psm[m_env.BITBLTBUF.SPSM].trbpp;

	CheckWriteOverlap(false, true);

	if (!m_tr.Update(w, h, bpp, len))
		return;

	const int sx = m_env.TRXPOS.SSAX;
	const int sy = m_env.TRXPOS.SSAY;
	const GSVector4i r(sx, sy, sx + w, sy + h);

	DrainBackQueue();
	if (m_tr.x == sx && m_tr.y == sy)
		m_mem_target->InvalidateLocalMem(m_env.BITBLTBUF, r);

	// Read the image all in one go.
	m_mem_target->m_mem.ReadImageX(m_tr.x, m_tr.y, m_tr.buff, m_tr.total, m_env.BITBLTBUF, m_env.TRXPOS, m_env.TRXREG);

	if (GSConfig.SaveTransferImages && GSConfig.ShouldDump(s_n, g_perfmon.GetFrame()))
	{
		const std::string s(GetDrawDumpPath(
			"%05lld_read_%05x_%d_%s_%d_%d_%d_%d.bmp",
			s_n, (int)m_env.BITBLTBUF.SBP, (int)m_env.BITBLTBUF.SBW, GSUtil::GetPSMName(m_env.BITBLTBUF.SPSM),
			r.left, r.top, r.right, r.bottom));

		m_mem_target->m_mem.SaveBMP(s, m_env.BITBLTBUF.SBP, m_env.BITBLTBUF.SBW, m_env.BITBLTBUF.SPSM, r.right, r.bottom);
	}
}

// NOTE: called from outside MTGS
void GSState::Read(u8* mem, int len)
{
	DrainBackQueue();
	if (len <= 0 || m_tr.total == 0)
		return;

	if (m_env.TRXDIR.XDIR == 3)
		return;

	const int w = m_env.TRXREG.RRW;
	const int h = m_env.TRXREG.RRH;
	const u16 bpp = GSLocalMemory::m_psm[m_env.BITBLTBUF.SPSM].trbpp;

	CheckWriteOverlap(false, true);

	if (!m_tr.Update(w, h, bpp, len))
		return;

	const u64 draw = s_n;

	if (draw != s_n)
		DevCon.Warning("Warning! Possible incorrect data download");

	// If it wraps memory, we need to break it up so we don't read out of bounds.
	if ((m_tr.end + len) > m_mem.m_vmsize)
	{
		const int first_transfer = m_mem.m_vmsize - m_tr.end;
		const int second_transfer = len - first_transfer;
		memcpy(mem, &m_tr.buff[m_tr.end], first_transfer);
		m_tr.end = 0;
		memcpy(&mem[first_transfer], m_tr.buff, second_transfer);
		m_tr.end = second_transfer;
	}
	else
	{
		memcpy(mem, &m_tr.buff[m_tr.end], len);
		m_tr.end += len;
	}

	if(m_tr.end >= m_tr.total)
		m_env.TRXDIR.XDIR = 3;
}

void GSState::Move()
{
	// ffxii uses this to move the top/bottom of the scrolling menus offscreen and then blends them back over the text to create a shading effect
	// guitar hero copies the far end of the board to do a similar blend too
	s_transfer_n++;

	if (m_env.TRXDIR.XDIR == 3)
		return;

	int sx = m_env.TRXPOS.SSAX;
	int sy = m_env.TRXPOS.SSAY;
	int dx = m_env.TRXPOS.DSAX;
	int dy = m_env.TRXPOS.DSAY;

	const int w = m_env.TRXREG.RRW;
	const int h = m_env.TRXREG.RRH;

	GL_CACHE("Move! 0x%x W:%d F:%s => 0x%x W:%d F:%s (DIR %d%d), sPos(%d %d) dPos(%d %d) size(%d %d)",
			 m_env.BITBLTBUF.SBP, m_env.BITBLTBUF.SBW, GSUtil::GetPSMName(m_env.BITBLTBUF.SPSM),
			 m_env.BITBLTBUF.DBP, m_env.BITBLTBUF.DBW, GSUtil::GetPSMName(m_env.BITBLTBUF.DPSM),
			 m_env.TRXPOS.DIRX, m_env.TRXPOS.DIRY,
			 sx, sy, dx, dy, w, h);

	InvalidateLocalMem(m_env.BITBLTBUF, GSVector4i(sx, sy, sx + w, sy + h));
	InvalidateVideoMem(m_env.BITBLTBUF, GSVector4i(dx, dy, dx + w, dy + h));
	GSVector4i r;
	r.left = m_env.TRXPOS.DSAX;
	r.top = m_env.TRXPOS.DSAY;
	r.right = r.left + m_env.TRXREG.RRW;
	r.bottom = r.top + m_env.TRXREG.RRH;

	s_last_transfer_draw_n = s_n;
	// Store the transfer for preloading new RT's.
	if ((m_draw_transfers.size() > 0 && m_env.BITBLTBUF.DBP == m_draw_transfers.back().blit.DBP && m_draw_transfers.back().transfer_type == EEGS_TransferType::GS_to_GS))
	{
		// Same BP, let's update the rect.
		GSUploadQueue transfer = m_draw_transfers.back();
		m_draw_transfers.pop_back();
		transfer.rect = transfer.rect.runion(r);
		transfer.draw = s_n;
		m_draw_transfers.push_back(transfer);
	}
	else
	{
		const GSUploadQueue new_transfer = {m_env.BITBLTBUF, s_n, r, EEGS_TransferType::GS_to_GS};
		m_draw_transfers.push_back(new_transfer);
	}

	m_mem.Move(m_env.BITBLTBUF, m_env.TRXPOS, m_env.TRXREG);
	if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous)
	{
		const std::lock_guard lock(m_async_readback_mutex);
		m_async_readback_mem.Move(m_env.BITBLTBUF, m_env.TRXPOS, m_env.TRXREG);
		MarkAsyncReadbackPagesWritten(m_async_readback_mem.GetOffset(m_env.BITBLTBUF.DBP, m_env.BITBLTBUF.DBW, m_env.BITBLTBUF.DPSM), r);
	}

	m_env.TRXDIR.XDIR = 3;
}

void GSState::SoftReset(u32 mask)
{
	DrainBackQueue();
	if (mask & 1)
	{
		memset(&m_path[0], 0, sizeof(GIFPath));
		memset(&m_path[3], 0, sizeof(GIFPath));
	}

	if (mask & 2)
		memset(&m_path[1], 0, sizeof(GIFPath));

	if (mask & 4)
		memset(&m_path[2], 0, sizeof(GIFPath));

	m_env.TRXDIR.XDIR = 3; //-1 ; set it to invalid value

	m_q = 1.0f;
}

void GSState::ReadFIFO(u8* mem, int size)
{
	size *= 16;

	Read(mem, size);

#ifndef EMUCOREX_DISABLE_GS_DIAGNOSTICS
	if (m_mem_target->m_dump)
		m_mem_target->m_dump->ReadFIFO(size / 16);
#endif
}

void GSState::ReadLocalMemoryUnsync(u8* mem, int qwc, GIFRegBITBLTBUF BITBLTBUF, GIFRegTRXPOS TRXPOS, GIFRegTRXREG TRXREG)
{
	const int w = TRXREG.RRW;
	const int h = TRXREG.RRH;

	const u16 bpp = GSLocalMemory::m_psm[BITBLTBUF.SPSM].trbpp;

	// This runs on the EE thread. Keep a separate transfer cursor so an asynchronous read
	// never races with or advances the renderer's GS-thread transfer state.
	static thread_local GSTransferBuffer tb;
	if (tb.end >= tb.total || tb.write || tb.m_blit.U64 != BITBLTBUF.U64 ||
		tb.m_pos.U64 != TRXPOS.U64 || tb.m_reg.U64 != TRXREG.U64)
		tb.Init(TRXPOS, TRXREG, BITBLTBUF, false);

	int len = qwc * 16;
	if (!tb.Update(w, h, bpp, len))
		return;

	if (tb.start == 0)
	{
		if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous)
		{
			// Only hold the CPU mutex while taking a coherent snapshot. GPU completion is
			// polled before publishing, so this never waits for a fence or stalls the GPU.
			const std::lock_guard lock(m_async_readback_mutex);
			m_async_readback_mem.ReadImageX(tb.x, tb.y, tb.buff, tb.total, BITBLTBUF, TRXPOS, TRXREG);
		}
		else
		{
			m_mem.ReadImageX(tb.x, tb.y, tb.buff, tb.total, BITBLTBUF, TRXPOS, TRXREG);
		}
		tb.start = tb.total;
	}

	if ((tb.end + len) > m_mem.m_vmsize)
	{
		const int masked_end = tb.end & 0x3FFFFF; // 4mb.
		const int first_transfer = m_mem.m_vmsize - masked_end;
		const int second_transfer = len - first_transfer;
		memcpy(mem, &tb.buff[masked_end], first_transfer);
		memcpy(&mem[first_transfer], tb.buff, second_transfer);
		tb.end += len;
	}
	else
	{
		memcpy(mem, &tb.buff[tb.end], len);
		tb.end += len;
	}
}

void GSState::SyncAsyncReadbackMemory()
{
	if (m_mem_target != this) { m_mem_target->SyncAsyncReadbackMemory(); return; }
	const std::lock_guard lock(m_async_readback_mutex);
	std::memcpy(m_async_readback_mem.m_vm8, m_mem.m_vm8, m_mem.m_vmsize);
	m_async_readback_page_generations.fill(++m_async_readback_generation);
}

void GSState::MarkAsyncReadbackPagesWritten(const GSOffset& offset, const GSVector4i& rect)
{
	const u64 generation = ++m_async_readback_generation;
	offset.loopPages(rect, [this, generation](u32 page)
	{
		m_async_readback_page_generations[page] = generation;
	});
}

u64 GSState::CaptureAsyncReadbackGeneration()
{
	if (m_mem_target != this) { return m_mem_target->CaptureAsyncReadbackGeneration(); }
	const std::lock_guard lock(m_async_readback_mutex);
	return m_async_readback_generation;
}

bool GSState::AreAsyncReadbackPagesCurrent(u64 captured_generation,
	const GIFRegTEX0& TEX0, const GSVector4i& rect)
{
	if (m_mem_target != this) { return m_mem_target->AreAsyncReadbackPagesCurrent(captured_generation,TEX0,rect); }
	const std::lock_guard lock(m_async_readback_mutex);
	bool current = true;
	// Page generations are assigned from the monotonically increasing global generation.
	// A page is therefore stale for this download iff it was assigned after the capture.
	m_async_readback_mem.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM).loopPages(rect,
		[this, captured_generation, &current](u32 page)
		{
			current &= (m_async_readback_page_generations[page] <= captured_generation);
		});
	return current;
}

void GSState::MarkAsyncReadbackPagesWrittenLocked(const GIFRegTEX0& TEX0, const GSVector4i& rect)
{
	if (m_mem_target != this) { m_mem_target->MarkAsyncReadbackPagesWrittenLocked(TEX0,rect); return; }
	MarkAsyncReadbackPagesWritten(
		m_async_readback_mem.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM), rect);
}

void GSState::PurgeTextureCache(bool sources, bool targets, bool hash_cache)
{
}

void GSState::ReadbackTextureCache()
{
}

template void GSState::Transfer<0>(const u8* mem, u32 size);
template void GSState::Transfer<1>(const u8* mem, u32 size);
template void GSState::Transfer<2>(const u8* mem, u32 size);
template void GSState::Transfer<3>(const u8* mem, u32 size);

template <int index>
void GSState::Transfer(const u8* mem, u32 size)
{
	const u8* start = mem;

	GIFPath& path = m_path[index];

	while (size > 0)
	{
		if (path.nloop == 0)
		{
			path.SetTag(mem);

			mem += sizeof(GIFTag);
			size--;

			// eeuser 7.2.2. GIFtag:
			// "... when NLOOP is 0, the GIF does not output anything, and values other than the EOP field are disregarded."
			if (path.nloop > 0)
			{
				m_q = 1.0f;

				// ASSERT(!(path.tag.PRE && path.tag.FLG == GIF_FLG_REGLIST)); // kingdom hearts

				if (path.tag.PRE && path.tag.FLG == GIF_FLG_PACKED)
					ApplyPRIM(path.tag.PRIM);

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && defined(ARCH_ARM64)
				if constexpr (index == 3)
				{
					if (s_gsXYZ2BatchObserve && path.tag.FLG == GIF_FLG_PACKED &&
						path.nreg == 1 && path.GetReg(0) == GIF_REG_XYZ2 &&
						m_env.PRIM.PRIM == GS_TRIANGLESTRIP && m_dirty_gs_regs == 0 &&
						m_auto_flush_level == GSHWAutoFlushLevel::Disabled)
					{
						++s_gsXYZ2BatchStats[0];
						s_gsXYZ2BatchStats[1] += path.nloop;
					}
				}
#endif
			}
		}
		else
		{
			u32 total;

			switch (path.tag.FLG)
			{
				case GIF_FLG_PACKED:
					// get to the start of the loop
					if (path.reg != 0)
					{
						do
						{
							(this->*m_fpGIFPackedRegHandlers[path.GetReg()])((GIFPackedReg*)mem);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
							if (s_gsCarryingLayoutsObserve) ++s_gsCarryingLayoutsStats[3];
#endif

							mem += sizeof(GIFPackedReg);
							size--;
						} while (path.StepReg() && size > 0 && path.reg != 0);
						// The partial loop can consume the input or finish the tag.
						// Do not enter a bulk handler with zero remaining registers.
						if (size == 0 || path.nloop == 0)
							break;
					}

					// all data available? usually is

					total = path.nloop * path.nreg;

					if (size >= total)
					{
						size -= total;

						switch (path.type)
						{
							case GIFPath::TYPE_NOPSTQRGBAXYZF2:
							case GIFPath::TYPE_STQXYZ2:
							case GIFPath::TYPE_UVXYZ2:
							case GIFPath::TYPE_RGBAQXYZ2:
							case GIFPath::TYPE_UVRGBAQXYZF2:
							case GIFPath::TYPE_NOPSTQRGBAXYZ2:
							case GIFPath::TYPE_RGBAQXYZF2:
							{
								const auto handler = m_fpGIFPackedCarryingC[path.type - GIFPath::TYPE_NOPSTQRGBAXYZF2];
								if (handler)
								{
									m_packed_layout = path.layout;
									(this->*handler)((GIFPackedReg*)mem, total);
									mem += total * sizeof(GIFPackedReg);
									break;
								}
							}
							[[fallthrough]];
							case GIFPath::TYPE_UNKNOWN:
							{
								#if defined(__ANDROID__) && defined(ARCH_ARM64) && defined(__ANDROID__) && defined(ARCH_ARM64)
								if constexpr (index == 3)
								{
								#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
									const bool xyz2BatchEnabled = s_gsXYZ2BatchEnabled;
								#else
									constexpr bool xyz2BatchEnabled = true;
									#endif
									// The setting for sprites only leaves the handlers of triangles as they are.
									const bool xyz2Tag = !GSConfig.UserHacks_DrawBuffering && xyz2BatchEnabled && path.nreg == 1 &&
										path.GetReg(0) == GIF_REG_XYZ2 && (m_env.PRIM.PRIM == GS_TRIANGLESTRIP || m_env.PRIM.PRIM == GS_TRIANGLEFAN) &&
										m_auto_flush_level != GSHWAutoFlushLevel::Enabled;
									if (xyz2Tag)
									{
										const GIFPackedReg* vertex = (const GIFPackedReg*)mem;
										mem += total * sizeof(GIFPackedReg);
										while (total != 0 && DrawChangePending())
										{
											const bool skip = vertex->XYZ2.Skip();
											(this->*m_fpGIFPackedRegHandlers[GIF_REG_XYZ2])(vertex);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
											if (s_gsXYZ2BatchObserve)
												++s_gsXYZ2BatchStats[2];
#endif
											++vertex;
											--total;
											if (!skip)
												break;
										}
										if (total != 0)
										{
											if (m_env.PRIM.PRIM == GS_TRIANGLESTRIP)
												KickPackedXYZ2Batch<GS_TRIANGLESTRIP>(vertex, total);
											else
												KickPackedXYZ2Batch<GS_TRIANGLEFAN>(vertex, total);
										}
										break;
									}
								}
								#endif
								u32 reg = 0;

								do
								{
									const u32 cur_reg = path.GetReg(reg++);
									(this->*m_fpGIFPackedRegHandlers[cur_reg])((GIFPackedReg*)mem);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && defined(ARCH_ARM64)
								if constexpr (index == 3)
								{
									if (s_gsXYZ2BatchObserve && path.tag.FLG == GIF_FLG_PACKED && path.nreg == 1 &&
										path.GetReg(0) == GIF_REG_XYZ2 && m_env.PRIM.PRIM == GS_TRIANGLESTRIP &&
										m_dirty_gs_regs == 0 && m_auto_flush_level == GSHWAutoFlushLevel::Disabled)
										++s_gsXYZ2BatchStats[2];
								}
#endif
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
									if (s_gsCarryingLayoutsObserve) ++s_gsCarryingLayoutsStats[3];
#endif

									mem += sizeof(GIFPackedReg);

									reg = reg & ((int)(reg - path.nreg) >> 31); // resets reg back to 0 when it becomes equal to path.nreg
								} while (--total > 0);
							}
							break;
							case GIFPath::TYPE_ADONLY: // very common
								do
								{
									(this->*m_fpGIFRegHandlers[((GIFPackedReg*)mem)->A_D.ADDR & 0x7F])(&((GIFPackedReg*)mem)->r);

									mem += sizeof(GIFPackedReg);
								} while (--total > 0);

								break;
							case GIFPath::TYPE_STQRGBAXYZF2: // majority of the vertices are formatted like this
								(this->*m_fpGIFPackedRegHandlersC[GIF_REG_STQRGBAXYZF2])((GIFPackedReg*)mem, total);

								mem += total * sizeof(GIFPackedReg);

								break;
							case GIFPath::TYPE_STQRGBAXYZ2:
								(this->*m_fpGIFPackedRegHandlersC[GIF_REG_STQRGBAXYZ2])((GIFPackedReg*)mem, total);

								mem += total * sizeof(GIFPackedReg);

								break;
							default:
								ASSUME(0);
						}

						path.nloop = 0;
					}
					else
					{
						do
						{
							(this->*m_fpGIFPackedRegHandlers[path.GetReg()])((GIFPackedReg*)mem);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && defined(__ANDROID__) && defined(ARCH_ARM64)
						if constexpr (index == 3)
						{
							if (s_gsXYZ2BatchObserve && path.tag.FLG == GIF_FLG_PACKED && path.nreg == 1 &&
								path.GetReg(0) == GIF_REG_XYZ2 && m_env.PRIM.PRIM == GS_TRIANGLESTRIP &&
								m_dirty_gs_regs == 0 && m_auto_flush_level == GSHWAutoFlushLevel::Disabled)
								++s_gsXYZ2BatchStats[2];
						}
#endif
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
							if (s_gsCarryingLayoutsObserve) ++s_gsCarryingLayoutsStats[3];
#endif

							mem += sizeof(GIFPackedReg);
							size--;
						} while (path.StepReg() && size > 0);
					}

					break;
				case GIF_FLG_REGLIST:
					// TODO: do it similar to packed operation

					size *= 2;

					do
					{
						(this->*m_fpGIFRegHandlers[path.GetReg() & 0x7F])((GIFReg*)mem);

						mem += sizeof(GIFReg);
						size--;
					} while (path.StepReg() && size > 0);

					if (size & 1)
						mem += sizeof(GIFReg);

					size /= 2;

					break;
			case GIF_FLG_IMAGE2:
				// hmmm
				// Fall through here fixes a crash in Wallace and Gromit Project Zoo
				// and according to Pseudonym we shouldn't even land in this code. So hmm indeed. (rama)
			case GIF_FLG_IMAGE:
			{
				const int len = (int)std::min(size, path.nloop);

				switch (m_env.TRXDIR.XDIR)
				{
				case 0:
					Write(mem, len * 16);
					break;
				case 2:
					SubmitMove();
					break;
				default: // 1 and 3
					// 1 is invalid because downloads can only be done
					// with a reverse fifo operation (vif)
					// 3 is spec prohibited, its behavior is not known
					// lets do nothing for now
					break;
				}

				mem += len * 16;
				path.nloop -= len;
				size -= len;

				break;
			}
			default:
				ASSUME(0);
		}
		}

		if (index == 0)
		{
			if (path.tag.EOP && path.nloop == 0)
				break;
		}
	}

#ifndef EMUCOREX_DISABLE_GS_DIAGNOSTICS
	if (m_mem_target->m_dump && mem > start)
		m_mem_target->m_dump->Transfer(index, start, mem - start);
#endif

	if (index == 0)
	{
		if (size == 0 && path.nloop > 0)
		{
			// Hackfix for BIOS, which sends an incomplete packet when it does an XGKICK without
			// having an EOP specified anywhere in VU1 memory.  Needed until ECX is fixed to
			// handle it more properly (ie, without looping infinitely).

			path.nloop = 0;
		}
	}
}

template <class T>
static void WriteState(u8*& dst, T* src, size_t len = sizeof(T))
{
	memcpy(dst, src, len);
	dst += len;
}

template <class T>
static void ReadState(T* dst, u8*& src, size_t len = sizeof(T))
{
	memcpy(dst, src, len);
	src += len;
}

int GSState::Freeze(freezeData* fd, bool sizeonly)
{
	DrainBackQueue();
	const u32 version = STATE_VERSION;
	if (sizeonly)
	{
		fd->size = GetSaveStateSize(version);
		return 0;
	}

	if (!fd->data || fd->size < GetSaveStateSize(version))
		return -1;

	Flush(GSFlushReason::SAVESTATE);
	DrainBackQueue();
	if(m_mem_target!=this && m_tr.write && m_tr.total>0)
	{m_tr.x=m_mem_target->m_exec_tr_x;m_tr.y=m_mem_target->m_exec_tr_y;}

	if (GSConfig.UserHacks_ReadTCOnClose)
		m_mem_target->ReadbackTextureCache();

	u8* data = fd->data;

	WriteState(data, &version);
	WriteState(data, &m_env.PRIM);
	WriteState(data, &m_env.PRMODECONT);
	WriteState(data, &m_env.TEXCLUT);
	WriteState(data, &m_env.SCANMSK);
	WriteState(data, &m_env.TEXA);
	WriteState(data, &m_env.FOGCOL);
	WriteState(data, &m_env.DIMX);
	WriteState(data, &m_env.DTHE);
	WriteState(data, &m_env.COLCLAMP);
	WriteState(data, &m_env.PABE);
	WriteState(data, &m_env.BITBLTBUF);
	WriteState(data, &m_env.TRXDIR);
	WriteState(data, &m_env.TRXPOS);
	WriteState(data, &m_env.TRXREG);
	WriteState(data, &m_env.TRXREG); // obsolete

	for (int i = 0; i < 2; i++)
	{
		WriteState(data, &m_env.CTXT[i].XYOFFSET);
		WriteState(data, &m_env.CTXT[i].TEX0);
		WriteState(data, &m_env.CTXT[i].TEX1);
		WriteState(data, &m_env.CTXT[i].CLAMP);
		WriteState(data, &m_env.CTXT[i].MIPTBP1);
		WriteState(data, &m_env.CTXT[i].MIPTBP2);
		WriteState(data, &m_env.CTXT[i].SCISSOR);
		WriteState(data, &m_env.CTXT[i].ALPHA);
		WriteState(data, &m_env.CTXT[i].TEST);
		WriteState(data, &m_env.CTXT[i].FBA);
		WriteState(data, &m_env.CTXT[i].FRAME);
		WriteState(data, &m_env.CTXT[i].ZBUF);
	}

	WriteState(data, &m_v.RGBAQ);
	WriteState(data, &m_v.ST);
	WriteState(data, &m_v.UV);
	WriteState(data, &m_v.FOG);
	WriteState(data, &m_v.XYZ);
	data += sizeof(GIFReg); // obsolite
	WriteState(data, &m_tr.x);
	WriteState(data, &m_tr.y);
	// Version 9 up.
	WriteState(data, &m_tr.w);
	WriteState(data, &m_tr.h);
	WriteState(data, &m_tr.m_blit);
	WriteState(data, &m_tr.m_pos);
	WriteState(data, &m_tr.m_reg);
	WriteState(data, &m_tr.rect);
	WriteState(data, &m_tr.total);
	WriteState(data, &m_tr.start);
	WriteState(data, &m_tr.end);
	WriteState(data, &m_tr.write);
	// End of version 9 changes.
	WriteState(data,m_mem_target->m_mem.m_vm8,m_mem_target->m_mem.m_vmsize);

	for (GIFPath& path : m_path)
	{
		path.tag.NREG = path.nreg;
		path.tag.NLOOP = path.nloop;
		path.tag.REGS = 0;

		for (size_t j = 0; j < std::size(path.regs.U8); j++)
		{
			path.tag.U32[2 + (j >> 3)] |= path.regs.U8[j] << ((j & 7) << 2);
		}

		WriteState(data, &path.tag);
		WriteState(data, &path.reg);
	}

	WriteState(data, &m_q);

	return 0;
}

int GSState::Defrost(const freezeData* fd)
{
	DrainBackQueue();
	if (!fd || !fd->data || fd->size == 0)
		return -1;

	u8* data = fd->data;

	u32 version;

	ReadState(&version, data);

	if (fd->size < GetSaveStateSize(version))
		return -1;

	if (version > STATE_VERSION)
	{
		Console.Error("GS: Savestate version is incompatible.  Load aborted.");
		return -1;
	}

	Flush(GSFlushReason::LOADSTATE);
	DrainBackQueue();

	Reset(true);
	if(m_mem_target!=this)m_mem_target->Reset(true);

	ReadState(&m_env.PRIM, data);

	if (version <= 6)
		data += sizeof(GIFRegPRMODE);

	ReadState(&m_env.PRMODECONT, data);
	ReadState(&m_env.TEXCLUT, data);
	ReadState(&m_env.SCANMSK, data);
	ReadState(&m_env.TEXA, data);
	ReadState(&m_env.FOGCOL, data);
	ReadState(&m_env.DIMX, data);
	ReadState(&m_env.DTHE, data);
	ReadState(&m_env.COLCLAMP, data);
	ReadState(&m_env.PABE, data);
	ReadState(&m_env.BITBLTBUF, data);
	ReadState(&m_env.TRXDIR, data);
	ReadState(&m_env.TRXPOS, data);
	ReadState(&m_env.TRXREG, data);
	ReadState(&m_env.TRXREG, data); // obsolete

	for (int i = 0; i < 2; i++)
	{
		ReadState(&m_env.CTXT[i].XYOFFSET, data);
		ReadState(&m_env.CTXT[i].TEX0, data);
		ReadState(&m_env.CTXT[i].TEX1, data);

		if (version <= 6)
			data += sizeof(GIFRegTEX2);

		ReadState(&m_env.CTXT[i].CLAMP, data);
		ReadState(&m_env.CTXT[i].MIPTBP1, data);
		ReadState(&m_env.CTXT[i].MIPTBP2, data);
		ReadState(&m_env.CTXT[i].SCISSOR, data);
		ReadState(&m_env.CTXT[i].ALPHA, data);
		ReadState(&m_env.CTXT[i].TEST, data);
		ReadState(&m_env.CTXT[i].FBA, data);
		ReadState(&m_env.CTXT[i].FRAME, data);
		ReadState(&m_env.CTXT[i].ZBUF, data);

		m_env.CTXT[i].XYOFFSET.OFX &= 0xffff;
		m_env.CTXT[i].XYOFFSET.OFY &= 0xffff;

		if (version <= 4)
			data += sizeof(u32) * 7; // skip
	}

	ReadState(&m_v.RGBAQ, data);
	ReadState(&m_v.ST, data);
	ReadState(&m_v.UV, data);
	ReadState(&m_v.FOG, data);
	ReadState(&m_v.XYZ, data);
	data += sizeof(GIFReg); // obsolite
	ReadState(&m_tr.x, data);
	ReadState(&m_tr.y, data);

	if (version >= 9)
	{
		ReadState(&m_tr.w, data);
		ReadState(&m_tr.h, data);
		ReadState(&m_tr.m_blit, data);
		ReadState(&m_tr.m_pos, data);
		ReadState(&m_tr.m_reg, data);
		ReadState(&m_tr.rect, data);
		ReadState(&m_tr.total, data);
		ReadState(&m_tr.start, data);
		ReadState(&m_tr.end, data);
		ReadState(&m_tr.write, data);
	}
	else
	{
		m_tr.w = m_env.TRXREG.RRW;
		m_tr.h = m_env.TRXREG.RRH;
		m_tr.m_blit = m_env.BITBLTBUF;
		m_tr.m_pos = m_env.TRXPOS;
		m_tr.m_reg = m_env.TRXREG;
		// Assume the last transfer was a write (but nuke it).
		m_tr.rect = GSVector4i(m_env.TRXPOS.DSAX, m_env.TRXPOS.DSAY, m_env.TRXPOS.DSAX + m_tr.w, m_env.TRXPOS.DSAY + m_tr.h);
		m_tr.total = 0;
		m_tr.start = 0;
		m_tr.end = 0;
		m_tr.write = true;
	}

	ReadState(m_mem_target->m_mem.m_vm8,data,m_mem_target->m_mem.m_vmsize);
	m_mem_target->m_mem.MarkAllPagesWritten();
	SyncAsyncReadbackMemory();
	if(m_mem_target!=this){m_mem_target->m_exec_tr_x=m_tr.x;m_mem_target->m_exec_tr_y=m_tr.y;}

	for (GIFPath& path : m_path)
	{
		ReadState(&path.tag, data);
		u32 saved_reg;
		ReadState(&saved_reg, data);

		path.SetTag(&path.tag); // expand regs
		path.reg = saved_reg; // SetTag resets the cursor; resume the serialized descriptor.
	}

	ReadState(&m_q, data);

	PRIM = &m_env.PRIM;

	UpdateContext();

	UpdateVertexKick();

	for (u32 i = 0; i < 2; i++)
	{
		m_env.CTXT[i].UpdateScissor();

		m_env.CTXT[i].offset.fb = m_mem.GetOffset(m_env.CTXT[i].FRAME.Block(), m_env.CTXT[i].FRAME.FBW, m_env.CTXT[i].FRAME.PSM);
		m_env.CTXT[i].offset.zb = m_mem.GetOffset(m_env.CTXT[i].ZBUF.Block(), m_env.CTXT[i].FRAME.FBW, m_env.CTXT[i].ZBUF.PSM);
		m_env.CTXT[i].offset.fzb4 = m_mem.GetPixelOffset4(m_env.CTXT[i].FRAME, m_env.CTXT[i].ZBUF);
	}

	UpdateScissor();

	// Back up the reconstructed contexts, including the inactive context's
	// derived scissor/offset caches, rather than the values left by Reset.
	m_prev_env = m_env;

	// Force CLUT to be reloaded.
	m_mem.m_clut.Reset();
	if(m_mem_target!=this)m_mem_target->m_mem.m_clut.Reset();
	(PRIM->CTXT == 0) ? ApplyTEX0<0>(m_context->TEX0) : ApplyTEX0<1>(m_context->TEX0);

	g_perfmon.SetFrame(0);

	ResetPCRTC();
	if(m_mem_target!=this)SubmitPcrtcSync();

	return 0;
}

//

void GSState::UpdateContext()
{
	const bool ctx_switch = (m_context != &m_draw_env->CTXT[PRIM->CTXT]);

	if (ctx_switch)
		GL_REG("Context Switch %d", PRIM->CTXT);

	m_context = const_cast<GSDrawingContext*>(&m_draw_env->CTXT[PRIM->CTXT]);

	UpdateScissor();
}

void GSState::UpdateScissor()
{
	m_xyof = m_context->scissor.xyof;
	m_scissor_invalid = m_context->scissor.in.rempty();
}

void GSState::UpdateVertexKick()
{
    InvalidateNativeMirror();
	const u32 prim = PRIM->PRIM;

	m_fpGIFPackedRegHandlers[GIF_REG_XYZF2] = m_fpGIFPackedRegHandlerXYZ[prim][0];
	m_fpGIFPackedRegHandlers[GIF_REG_XYZF3] = m_fpGIFPackedRegHandlerXYZ[prim][1];
	m_fpGIFPackedRegHandlers[GIF_REG_XYZ2] = m_fpGIFPackedRegHandlerXYZ[prim][2];
	m_fpGIFPackedRegHandlers[GIF_REG_XYZ3] = m_fpGIFPackedRegHandlerXYZ[prim][3];

	m_fpGIFRegHandlers[GIF_A_D_REG_XYZF2] = m_fpGIFRegHandlerXYZ[prim][0];
	m_fpGIFRegHandlers[GIF_A_D_REG_XYZF3] = m_fpGIFRegHandlerXYZ[prim][1];
	m_fpGIFRegHandlers[GIF_A_D_REG_XYZ2] = m_fpGIFRegHandlerXYZ[prim][2];
	m_fpGIFRegHandlers[GIF_A_D_REG_XYZ3] = m_fpGIFRegHandlerXYZ[prim][3];

	m_fpGIFPackedRegHandlersC[GIF_REG_STQRGBAXYZF2] = m_fpGIFPackedRegHandlerSTQRGBAXYZF2[prim];
	m_fpGIFPackedRegHandlersC[GIF_REG_STQRGBAXYZ2] = m_fpGIFPackedRegHandlerSTQRGBAXYZ2[prim];
	for (u32 i = 0; i < GIF_REG_COMPLEX_COUNT - 2; ++i)
		m_fpGIFPackedCarryingC[i] = m_fpGIFPackedCarrying[i][prim];
}

static void GrowBuffer(void** pbuff, size_t old_size, size_t new_size, bool vertices)
{
	void* new_buff = _aligned_malloc(new_size, 32);
	if (!new_buff)
	{
		Console.Error("GS: failed to allocate %zu bytes for %s.", new_size, vertices ? "vertices" : "indices");
		pxFailRel("Memory allocation failed");
	}
	if (*pbuff)
	{
		if (old_size)
		{
			std::memcpy(new_buff, *pbuff, old_size);
		}
		_aligned_free(*pbuff);
	}
	*pbuff = new_buff;
}

template <typename T>
static void GrowBuffer(T** pbuff, size_t old_count, size_t new_count)
{
	static_assert(std::is_same_v<T, GSVertex> || std::is_same_v<T, u16>, "For use with indices or vertices");
	GrowBuffer(reinterpret_cast<void**>(pbuff), old_count * sizeof(T), new_count * sizeof(T), std::is_same_v<T, GSVertex>);
}

// The draw staging arrays are not grown here: EnsureDrawStaging owns their size. They are shared by all
// draw buffers, so their capacity has no relation to this buffer's counts.
void GSState::GrowVertexBuffer()
{
	const u32 maxcount = std::max<u32>(m_vertex.maxcount * 3 / 2, 10000);
	const u32 new_index_count = maxcount * 6; // Worst case is a point list with VS expansion.

	GrowBuffer(&m_vertex.buff, m_vertex.tail, maxcount);
	GrowBuffer(&m_vertex.buff_copy, 0, maxcount);
	GrowBuffer(&m_index.buff, m_index.tail, new_index_count);

	m_vertex.maxcount = maxcount - 3; // -3 to have some space at the end of the buffer before DrawingKick can grow it
}

// For returning order of vertices to form a right triangle
struct TriangleOrdering
{
	// Describes a right triangle laid out in one of the following orientations
	// b   c | c  b | a     |     a
	// a     |    a | b   c | c   b
	u32 a; // Same x as b
	u32 b; // Same x as a, same y as c
	u32 c; // Same y as b
};

struct alignas(2) TriangleOrderingBC
{
	u8 b;
	u8 c;
};

alignas(16) static constexpr TriangleOrderingBC triangle_order_lut[6] =
{
		TriangleOrderingBC{/*a=0,*/ 1, 2},
		TriangleOrderingBC{/*a=0,*/ 2, 1},
		TriangleOrderingBC{/*a=1,*/ 0, 2},
		TriangleOrderingBC{/*a=1,*/ 2, 0},
		TriangleOrderingBC{/*a=2,*/ 0, 1},
		TriangleOrderingBC{/*a=2,*/ 1, 0},
};

// Helper struct for IsTriangleRight and AreTrianglesRight
static constexpr u8 TriangleFinalCmp(u8 value) { return value & 3; }

static constexpr TriangleOrdering TriangleFinalOrder(u8 value)
{
	u32 order = static_cast<u32>(value) >> 2;
	TriangleOrderingBC bc = triangle_order_lut[order];
	return {order >> 1, bc.b, bc.c};
}

// Helper table for IsTriangleRight/AreTrianglesRight functions
static constexpr u8 triangle_comparison_lut[16] =
	{
		0 | (0 << 2), // 0000 => None equal, no sprite possible
		2 | (0 << 2), // 0001 => x0 = x1, requires y1 = y2
		1 | (5 << 2), // 0010 => y0 = y1, requires x1 = x2
		2 | (0 << 2), // 0011 => x0 = x1, y0 = y1, (no area) requires x1 = x2 or y1 = y2
		2 | (1 << 2), // 0100 => x0 = x2, requires y1 = y2
		2 | (0 << 2), // 0101 => x0 = x1, x0 = x2, (no area) requires y1 = y2
		0 | (4 << 2), // 0110 => y0 = y1, x0 = x2, requires nothing
		0 | (4 << 2), // 0111 => x0 = y1, y0 = y1, x0 = x2, (no area) requires nothing
		1 | (3 << 2), // 1000 => y0 = y2, requires x1 = x2
		0 | (2 << 2), // 1001 => x0 = x1, y0 = y2, requires nothing
		1 | (3 << 2), // 1010 => y0 = y1, y0 = y2, (no area) requires x1 = x2
		0 | (2 << 2), // 1011 => x0 = x1, y0 = y1, y0 = y2, (unlikely) requires nothing
		2 | (1 << 2), // 1100 => x0 = x2, y0 = y2, (no area) requires x1 = x2 or y1 = y2
		0 | (2 << 2), // 1101 => x0 = x1, x0 = x2, y0 = y2, (no area) requires nothing
		0 | (4 << 2), // 1110 => y0 = y1, x0 = x2, y0 = y2, (no area) requires nothing
		0 | (2 << 2), // 1111 => x0 = x1, y0 = y1, x0 = x2, y0 = y2, (no area) requires nothing
};

// Determines ordering of two triangles in parallel if both are right.
// More efficient than calling IsTriangleRight twice.
template <u32 tme, u32 fst>
__forceinline bool AreTrianglesRight(const GSVertex* RESTRICT vin, const u16* RESTRICT index0, const u16* RESTRICT index1,
	TriangleOrdering* out_triangle0, TriangleOrdering* out_triangle1)
{
	GSVector4i mask;
	if (tme && fst)
	{
		// Compare xy and uv together
		mask = GSVector4i::cxpr8(
			(s8)0, (s8)1, (s8)8, (s8)9,
			(s8)2, (s8)3, (s8)10, (s8)11,
			(s8)0, (s8)1, (s8)8, (s8)9,
			(s8)2, (s8)3, (s8)10, (s8)11);
	}
	else
	{
		// ignore uv, compare st instead later
		mask = GSVector4i::cxpr8(
			(s8)0, (s8)1, (s8)0x80, (s8)0x80,
			(s8)2, (s8)3, (s8)0x80, (s8)0x80,
			(s8)0, (s8)1, (s8)0x80, (s8)0x80,
			(s8)2, (s8)3, (s8)0x80, (s8)0x80);
	}
	GSVector4i xy0 = GSVector4i(vin[index0[0]].m[1]).shuffle8(mask); // Triangle 0 vertex 0
	GSVector4i xy1 = GSVector4i(vin[index0[1]].m[1]).shuffle8(mask); // Triangle 0 vertex 1
	GSVector4i xy2 = GSVector4i(vin[index0[2]].m[1]).shuffle8(mask); // Triangle 0 vertex 2
	GSVector4i xy3 = GSVector4i(vin[index1[0]].m[1]).shuffle8(mask); // Triangle 1 vertex 0
	GSVector4i xy4 = GSVector4i(vin[index1[1]].m[1]).shuffle8(mask); // Triangle 1 vertex 1
	GSVector4i xy5 = GSVector4i(vin[index1[2]].m[1]).shuffle8(mask); // Triangle 1 vertex 2
	GSVector4i vcmp0 = xy0.eq32(xy1.upl64(xy2));
	GSVector4i vcmp1 = xy3.eq32(xy4.upl64(xy5));
	GSVector4i vcmp2 = xy1.upl64(xy4).eq32(xy2.upl64(xy5));
	if (tme && !fst)
	{
		// do the st comparisons
		GSVector4 st0 = GSVector4::cast(GSVector4i(vin[index0[0]].m[0]));
		GSVector4 st1 = GSVector4::cast(GSVector4i(vin[index0[1]].m[0]));
		GSVector4 st2 = GSVector4::cast(GSVector4i(vin[index0[2]].m[0]));
		GSVector4 st3 = GSVector4::cast(GSVector4i(vin[index1[0]].m[0]));
		GSVector4 st4 = GSVector4::cast(GSVector4i(vin[index1[1]].m[0]));
		GSVector4 st5 = GSVector4::cast(GSVector4i(vin[index1[2]].m[0]));

		vcmp0 = vcmp0 & GSVector4i::cast(st0.xyxy() == st1.upld(st2));
		vcmp1 = vcmp1 & GSVector4i::cast(st3.xyxy() == st4.upld(st5));
		vcmp2 = vcmp2 & GSVector4i::cast(st1.upld(st4) == st2.upld(st5));
	}
	int cmp0 = GSVector4::cast(vcmp0).mask();
	int cmp1 = GSVector4::cast(vcmp1).mask();
	int cmp2 = GSVector4::cast(vcmp2).mask();
	if (!cmp0 || !cmp1) // Either triangle 0 or triangle 1 isn't a right triangle
		return false;
	u8 triangle0cmp = triangle_comparison_lut[cmp0];
	u8 triangle1cmp = triangle_comparison_lut[cmp1];
	int required_cmp2 = TriangleFinalCmp(triangle0cmp) | (TriangleFinalCmp(triangle1cmp) << 2);
	if ((cmp2 & required_cmp2) != required_cmp2)
		return false;
	// Both t0 and t1 are right triangles!
	*out_triangle0 = TriangleFinalOrder(triangle0cmp);
	*out_triangle1 = TriangleFinalOrder(triangle1cmp);
	return true;
}

template <u32 tme, u32 fst>
__forceinline bool IsTriangleRight(const GSVertex* RESTRICT vin, const u16* RESTRICT index, TriangleOrdering* out_triangle)
{
	GSVector4i mask;
	if (tme && fst)
	{
		// Compare xy and uv together
		mask = GSVector4i::cxpr8(
			(s8)0, (s8)1, (s8)8, (s8)9,
			(s8)2, (s8)3, (s8)10, (s8)11,
			(s8)0, (s8)1, (s8)8, (s8)9,
			(s8)2, (s8)3, (s8)10, (s8)11);
	}
	else
	{
		// ignore uv, compare st instead later
		mask = GSVector4i::cxpr8(
			(s8)0, (s8)1, (s8)0x80, (s8)0x80,
			(s8)2, (s8)3, (s8)0x80, (s8)0x80,
			(s8)0, (s8)1, (s8)0x80, (s8)0x80,
			(s8)2, (s8)3, (s8)0x80, (s8)0x80);
	}
	GSVector4i xy0 = GSVector4i(vin[index[0]].m[1]).shuffle8(mask); // Triangle 0 vertex 0
	GSVector4i xy1 = GSVector4i(vin[index[1]].m[1]).shuffle8(mask); // Triangle 0 vertex 1
	GSVector4i xy2 = GSVector4i(vin[index[2]].m[1]).shuffle8(mask); // Triangle 0 vertex 2
	GSVector4i vcmp0 = xy0.eq32(xy1.upl64(xy2));
	GSVector4i vcmp1 = xy1.eq32(xy2); // ignore top 64 bits
	if (tme && !fst)
	{
		// do the st comparisons
		GSVector4 st0 = GSVector4::cast(GSVector4i(vin[index[0]].m[0]));
		GSVector4 st1 = GSVector4::cast(GSVector4i(vin[index[1]].m[0]));
		GSVector4 st2 = GSVector4::cast(GSVector4i(vin[index[2]].m[0]));

		vcmp0 = vcmp0 & GSVector4i::cast(st0.xyxy() == st1.upld(st2));
		vcmp1 = vcmp1 & GSVector4i::cast(st1 == st2); // ignore top 64 bits
	}
	int cmp0 = GSVector4::cast(vcmp0).mask();
	int cmp1 = GSVector4::cast(vcmp1).mask() & 0x3;
	if (!cmp0) // Either triangle 0 or triangle 1 isn't a right triangle
		return false;
	u8 trianglecmp = triangle_comparison_lut[cmp0];
	int required_cmp1 = TriangleFinalCmp(trianglecmp);
	if (cmp1 != required_cmp1)
		return false;
	// Both t0 and t1 are right triangles!
	*out_triangle = TriangleFinalOrder(trianglecmp);
	return true;
}

// Determines whether the triangle are right and form a quad
template <u32 tme, u32 fst>
__forceinline bool AreTrianglesQuad(const GSVertex* RESTRICT vin, const u16* RESTRICT index0, const u16* RESTRICT index1,
	TriangleOrdering* out_triangle0, TriangleOrdering* out_triangle1)
{
	if (!AreTrianglesRight<tme, fst>(vin, index0, index1, out_triangle0, out_triangle1))
		return false;

	// The two triangles are now laid out in one of these four orderings:
	// b   c | c  b | a     |     a
	// a     |    a | b   c | c   b
	// To form a quad we must have a0 == c1 and a1 == c0
	bool are_quad = vin[index0[out_triangle0->a]].XYZ.U32[0] == vin[index1[out_triangle1->c]].XYZ.U32[0] &&
	                vin[index0[out_triangle0->c]].XYZ.U32[0] == vin[index1[out_triangle1->a]].XYZ.U32[0];

	if (tme)
	{
		if (fst)
		{
			const u32 uv_a0 = vin[index0[out_triangle0->a]].UV;
			const u32 uv_c0 = vin[index0[out_triangle0->c]].UV;
			const u32 uv_a1 = vin[index1[out_triangle1->a]].UV;
			const u32 uv_c1 = vin[index1[out_triangle1->c]].UV;
			are_quad = are_quad && uv_a0 == uv_c1 && uv_c0 == uv_a1;
		}
		else
		{
			const u64 st_a0 = vin[index0[out_triangle0->a]].ST.U64;
			const u64 st_c0 = vin[index0[out_triangle0->c]].ST.U64;
			const u64 st_a1 = vin[index1[out_triangle1->a]].ST.U64;
			const u64 st_c1 = vin[index1[out_triangle1->c]].ST.U64;
			are_quad = are_quad && st_a0 == st_c1 && st_c0 == st_a1;
		}
	}
	return are_quad;
}

__forceinline bool AreTrianglesQuadNonAA(const GSVertex* RESTRICT vin, const u16* RESTRICT index0, const u16* RESTRICT index1)
{
	u32 v0[3] = {
		vin[index0[0]].XYZ.U32[0],
		vin[index0[1]].XYZ.U32[0],
		vin[index0[2]].XYZ.U32[0],
	};

	u32 v1[3] = {
		vin[index1[0]].XYZ.U32[0],
		vin[index1[1]].XYZ.U32[0],
		vin[index1[2]].XYZ.U32[0],
	};

	// Pack vertices to represent edges XY are stored in a single u32. Reverse the order
	// for some of the fields to allow checking for different vertex order in the same instruction.
	GSVector4i e0[3] = {
		GSVector4i(v0[0], v0[1]).xyxy(),
		GSVector4i(v0[1], v0[2]).xyxy(),
		GSVector4i(v0[2], v0[0]).xyxy(),
	};
	GSVector4i e1[3] = {
		GSVector4i(v1[0], v1[1]).xyyx(),
		GSVector4i(v1[1], v1[2]).xyyx(),
		GSVector4i(v1[2], v1[0]).xyyx(),
	};

	// Hope this is unrolled.
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			const int m = (e0[i] == e1[j]).mask();
			if (m == 0x00FF || m == 0xFF00)
			{
				// Shared vertices
				const int xs0 = static_cast<int>((v0[(i + 0) % 3] >> 0) & 0xFFFF);
				const int ys0 = static_cast<int>((v0[(i + 0) % 3] >> 16) & 0xFFFF);
				const int xs1 = static_cast<int>((v0[(i + 1) % 3] >> 0) & 0xFFFF);
				const int ys1 = static_cast<int>((v0[(i + 1) % 3] >> 16) & 0xFFFF);

				// Non-shared vertices
				const int xn0 = static_cast<int>((v0[(i + 2) % 3] >> 0) & 0xFFFF);
				const int yn0 = static_cast<int>((v0[(i + 2) % 3] >> 16) & 0xFFFF);
				const int xn1 = static_cast<int>((v1[(j + 2) % 3] >> 0) & 0xFFFF);
				const int yn1 = static_cast<int>((v1[(j + 2) % 3] >> 16) & 0xFFFF);

				// Deltas of the edges
				const int dxs = xs1 - xs0;
				const int dys = ys1 - ys0;

				const int dx0 = xn0 - xs0;
				const int dy0 = yn0 - ys0;

				const int dx1 = xn1 - xs0;
				const int dy1 = yn1 - ys0;

				// Cross products
				const int cross0 = dx0 * dys - dy0 * dxs;
				const int cross1 = dx1 * dys - dy1 * dxs;

				// Check if opposite sides of the shared edge
				return (cross0 < 0) != (cross1 < 0);
			}
		}
	}

	return false;
}

template<bool shuffle_check>
bool GSState::TrianglesAreQuadsImpl()
{
	// are_quads: triangles form axis-aligned quads and they line up end-to-end.
	// In a shuffle check we want the bboxes
	// to line up end-to-end when we shift the coordinates by 8 pixels horizontally.
	// Special case: when only 2 triangles, the quad need not be axis aligned.
	
	bool& quad_check_valid = shuffle_check ? m_quad_check_valid_shuffle : m_quad_check_valid;
	bool& are_quads = shuffle_check ? m_are_quads_shuffle : m_are_quads;

	// Check if the result is cached.
	if (quad_check_valid)
		return are_quads;

	quad_check_valid = true;
	are_quads = true;

	if (m_index.tail % 6 != 0)
	{
		are_quads = false;
		return false;
	}

	constexpr GSVector4i offset = shuffle_check ? GSVector4i::cxpr(8 << 4, 0, 8 << 4, 0) : GSVector4i::cxpr(0);

	const GSVertex* RESTRICT v = m_vertex.buff;
	const u16* RESTRICT index = m_index.buff;
	const size_t count = m_index.tail;

	if (m_index.tail == 6)
	{
		// Non-axis aligned check when only two triangles
		are_quads = AreTrianglesQuadNonAA(v, &index[0], &index[3]);
	}
	else
	{
		GSVector4i prev_bbox;

		for (u32 i = 0; i < count; i += 6)
		{
			const u16* RESTRICT idx0 = &index[i + 0];
			const u16* RESTRICT idx1 = &index[i + 3];
			TriangleOrdering tri0;
			TriangleOrdering tri1;

			if (!AreTrianglesQuad<0, 0>(v, idx0, idx1, &tri0, &tri1))
			{
				are_quads = false;
				break;
			}

			// tri.b is right angle corner
			GSVector4i corner0 = GSVector4i(v[idx0[tri0.b]].m[1]).upl16().xyxy();
			GSVector4i corner1 = GSVector4i(v[idx1[tri1.b]].m[1]).upl16().xyxy();
			GSVector4i bbox = corner0.runion(corner1);

			if (are_quads && i > 0)
			{
				GSVector4i bbox_offset = bbox - offset;

				// Check that the two bboxes have exactly 1 edge in common.
				int m = GSVector4::cast(bbox_offset == prev_bbox).mask();
				bool valign = (m & 0b0101) == 0b0101; // X-range identical.
				bool halign = (m & 0b1010) == 0b1010; // Y-range identical.
				int vadj = GSVector4::cast(bbox_offset.ywyw() == prev_bbox.wywy()).mask() & 3;
				int hadj = GSVector4::cast(bbox_offset.xzxz() == prev_bbox.zxzx()).mask() & 3;

				bool adjacent =
					(halign && (hadj == 0b01 || hadj == 0b10)) || // Quads share vertical edge.
					(valign && (vadj == 0b01 || vadj == 0b10)); // Quads share horizontal edge.

				if (!adjacent)
				{
					are_quads = false;
				}
			}

			if (!are_quads)
				break;

			prev_bbox = bbox;
		}
	}

	return are_quads;
}

bool GSState::TwoTrianglesAreQuad() const
{
	return AreTrianglesQuadNonAA(m_vertex.buff, &m_index.buff[0], &m_index.buff[3]);
}

bool GSState::TrianglesAreQuads(bool shuffle_check)
{
	return shuffle_check ? TrianglesAreQuadsImpl<true>() : TrianglesAreQuadsImpl<false>();
}

template<u32 primclass>
GSState::PRIM_OVERLAP GSState::GetPrimitiveOverlapDrawlistImpl(bool save_drawlist, bool save_bbox, float bbox_scale, u32* max_size)
{
	const GSVector4i xyof = m_context->scissor.xyof.xyxy();

	// Process the bbox to be in window coordinates and scaled appropriately.
	const auto ProcessBBox = [&xyof, bbox_scale](GSVector4i bbox) {
		bbox -= xyof;
		if (bbox_scale != 1.0f)
		{
			GSVector4 bboxf = GSVector4(bbox) * bbox_scale;
			bboxf = bboxf.floor().xyzw(bboxf.ceil());
			bbox = GSVector4i(bboxf);
		}
		// floor min, ceil max, and +1 on all sides for bilinear.
		bbox = (bbox + GSVector4i(-0x10, -0x10, 0x1F, 0x1F)).sra32<4>();
		return bbox;
	};

	constexpr int n = GSUtil::GetClassVertexCount(primclass);

	// We should should only have to compute the drawlist/bboxes once per draw.
	pxAssert(!save_drawlist || m_drawlist.empty());
	pxAssert(!save_bbox || m_drawlist_bbox.empty());
	
	pxAssert(!save_bbox || save_drawlist); // We should only save bboxes when saving drawlist.

	const GSVertex* RESTRICT v = m_vertex.buff;
	const u16* RESTRICT index = m_index.buff;
	const u32 count = m_index.tail;

	const auto GetPoint = [&](int i) -> GSVector4i {
		if constexpr (primclass == GS_SPRITE_CLASS || primclass == GS_POINT_CLASS)
			return GSVector4i(v[i].m[1]).upl16(); // Optimize out using the indices.
		else
			return GSVector4i(v[index[i]].m[1]).upl16();
	};

	// Batch prim into groups so that within each group the cumulative bboxes are non-overlapping.
	// Allows faster comparison than using O(n^2) for full pairwise intersections.
	// Check Virtua Fighter for example.

	if (primclass == GS_TRIANGLE_CLASS && m_quad_check_valid && m_are_quads)
	{
		// The triangles-are-quads check already ensures that there is no overlap.
		m_drawlist.push_back(m_index.tail / n);
		if (save_bbox)
		{
			const GSVector4i draw_area = GSVector4i(m_vt.m_min.p.upld(m_vt.m_max.p) * GSVector4(16.0f)) + xyof;
			m_drawlist_bbox.push_back(ProcessBBox(draw_area));
		}
		return PRIM_OVERLAP_NO;
	}

	PRIM_OVERLAP overlap = PRIM_OVERLAP_NO;
	bool check_quads = (primclass == GS_TRIANGLE_CLASS);

	u32 drawlist_size = 0;
	u32 i = 0;
	u32 skip = 0; // Number of indices to skip if we have the bbox from the previous iteration.
	
	// To cache a tristrip for the next iteration if we cannot use it in this iteration.
	struct SavedTristrip {
		bool saved = false;
		u32 skip;
		BoundingOct bbox;
	} saved_tristrip;

	BoundingOct all;

	while (i < count)
	{
		u32 j = i + skip;

		skip = 0;

		BoundingOct bbox;

		while (j < count)
		{
			bool got_bbox = false;

			// Test overlap of two adjacent triangles give the indices of the
			// shared edge and two unshared points.
			const auto TrianglesOverlap = [GetPoint]
				(u32 s0, u32 s1, u32 u0, u32 u1, bool& sign_out) -> bool {

				const GSVector4i shared0 = GetPoint(s0);
				const GSVector4i shared1 = GetPoint(s1) - shared0;
				const GSVector4i unshared0 = GetPoint(u0) - shared0;
				const GSVector4i unshared1 = GetPoint(u1) - shared0;

				// Determine which side of the shared edge each triangle is on.
				const bool sign0 = unshared0.x * shared1.y - unshared0.y * shared1.x >= 0;
				const bool sign1 = unshared1.x * shared1.y - unshared1.y * shared1.x >= 0;

				sign_out = sign0; // Output side of the first triangle with respect to the shared edge.

				// Cross product signs comparison. If true, triangles are on same side of the shared edge.
				return sign0 == sign1;
			};

			// Helper to detect triangles strips/fans (template 0 for strips, 1 for fans).
			const auto CheckTriangleQuads = [index, count, TrianglesOverlap, GetPoint]
				<int type>(u32 i, u32& skip, BoundingOct& bbox) -> bool {

				// Assuming that indices 0-5 represent two triangles:
				// Triangle strips: indices 1, 2 are identical to indices 3, 4. Indices 0, 5 are different.
				// Triangles fans: indices 0, 2 are identical to indices 3, 4. Indices 1, 5 are different.
				// Warning: this depends on how the vertices are arranged in the vertex kick.
				// if that changes this detection will break.
				constexpr std::array<std::array<std::array<int, 3>, 2>, 2> tri_order({
					// Triangle strip expected indices.
					std::array{ std::array<int, 3>{ 1, 2, 0 }, std::array<int, 3>{ 3, 4, 5 } },

					// Triangle fan expected indices.
					std::array{ std::array<int, 3>{ 0, 2, 1 }, std::array<int, 3>{ 3, 4, 5 } },
				});

				constexpr std::array<int, 3> tri0 = tri_order[type][0];
				constexpr std::array<int, 3> tri1 = tri_order[type][1];

				// Check that the initial two triangles form a strip.
				if (!(primclass == GS_TRIANGLE_CLASS && i + 6 <= count &&
					index[i + tri0[0]] == index[i + tri1[0]] &&
					index[i + tri0[1]] == index[i + tri1[1]]))
				{
					return false;
				}

				u32 j = i;

				// Get the initial triangle bbox.
				bbox = BoundingOct::FromPoint(GetPoint(j + 0));
				bbox = bbox.Union(GetPoint(j + 1));
				bbox = bbox.Union(GetPoint(j + 2));

				while (true)
				{
					// Check if the two triangles overlap.
					[[maybe_unused]] bool sign;// ignore
					if (TrianglesOverlap(j + tri1[0], j + tri1[1], j + tri0[2], j + tri1[2], sign))
					{
						break;
					}

					// Corners are on opposite sides so we can assume a non-axis-aligned quad.
					// Take union with the single unshared point.
					bbox = bbox.Union(GetPoint(j + tri1[2]));
					j += 3;

					if (!(j + 6 <= count &&
						index[j + tri0[0]] == index[j + tri1[0]] &&
						index[j + tri0[1]] == index[j + tri1[1]]))
					{
						// Cannot continue the strip/fan.
						break;
					}
				}

				if (j == i)
				{
					return false; // Only a single triangle in the strip.
				}

				skip = j - i + 3; // Number of vertices in the loop + first triangle.

				return true;
			};

			// Helper functions to find a common edge between two triangles and check if they overlap.
			// Template parameter indicates if the triangle is at the end of the strip or beginning.
			const auto MatchTriangles = [v, index, TrianglesOverlap]<bool end0, bool end1>
				(u32 tri0, u32 tri1, bool& sign) -> bool {

				// For the end triangle only consider the last edge of the triangle.
				// For the start triangle only consider the first edge of the triangle.
				const u32 base0 = end0 ? 1 : 0;
				const u32 base1 = end1 ? 1 : 0;

				for (int i0 = base0; i0 < base0 + 2; i0++)
				{
					for (int i1 = base1; i1 < base1 + 2; i1++)
					{
						if (v[index[tri0 + i0]].XYZ.U32[0] == v[index[tri1 + i1]].XYZ.U32[0])
						{
							// Get the index that should be shared between the adjacent triangles.
							const int j0 = end0 ? (i0 == 2 ? 0 : i0 - 4) : (i0 == 0 ? 2 : i0 + 4);
							const int j1 = end1 ? (i1 == 2 ? 0 : i1 - 4) : (i1 == 0 ? 2 : i1 + 4);

							if (v[index[tri0 + j0]].XYZ.U32[0] != v[index[tri1 + j1]].XYZ.U32[0])
							{
								return false; // Edge is not shared.
							}

							// Get the indices that should be unshared.
							const int k0 = end0 ? 3 - i0 : 1 - i0;
							const int k1 = end1 ? 3 - i1 : 1 - i1;

							// Get the shared edge in the order of the first strip's increasing indices.
							// Consistency is important for the sign check to work correctly.
							const int s0 = std::min(i0, j0);
							const int t0 = std::max(i0, j0);

							return !TrianglesOverlap(tri0 + s0, tri0 + t0, tri0 + k0, tri1 + k1, sign);
						}
					}
				}

				return false;
			};

			// Helper function to detect triangles strips and merge them together into
			// a grid of triangles strips.
			const auto CheckTriangleStrips = [count, CheckTriangleQuads, MatchTriangles, GetPoint]
				(u32 i, u32& skip, BoundingOct& bbox_all, SavedTristrip& saved_tristrip) -> bool {

				if (!(primclass == GS_TRIANGLE_CLASS && i + 6 <= count))
				{
					return false;
				}

				u32 j = i;

				u32 prev_tri0; // First triangle of previous tristrip.
				u32 prev_tri1; // Last triangle of previous tristrip.
				
				bool all_small; // Whether all strips so far have 2 triangles only.
				
				u32 n_tristrips = 0; // Number of tristrips merged so far.

				// Used to make sure the tristrips are adjacent in the same direction so there's not overlap.
				bool expected_sign;

				// For another heuristic to determine if the tristrips are overlapping themselves.
				// Stores the maximum difference in X/Y from the starting point.
				GSVector4i start_pt;
				GSVector4i max_delta(0, 0);

				// Whether the current tristrip is oriented in the same direction as the first.
				bool orientation = true;

				BoundingOct bbox; // BBox of current strip.

				// Check for the first tristrip in the chain.
				if (saved_tristrip.saved)
				{
					// Have a tristrip saved from a previous iteration.
					skip = saved_tristrip.skip;
					bbox = saved_tristrip.bbox;
					saved_tristrip.saved = false;
				}
				else if (!CheckTriangleQuads.template operator()<0>(j, skip, bbox))
				{
					return false;// Could not find a new tristrip.
				}

				// Initialize loop variables.
				prev_tri0 = j;
				prev_tri1 = j + skip - 3;
				all_small = (skip <= 6);
				bbox_all = bbox;
				start_pt = GetPoint(prev_tri0);
				n_tristrips++;
				j += skip;

				while (j < count)
				{
					if (!CheckTriangleQuads.template operator()<0>(j, skip, bbox))
					{
						break; // Cannot continue tristrip grid.
					}

					// Save the tristrip in case it can be used on the next iteration.
					saved_tristrip.saved = true;
					saved_tristrip.skip = skip;
					saved_tristrip.bbox = bbox;

					// Get first/last triangle of current tristrip.
					const u32 tri0 = j;
					const u32 tri1 = j + skip - 3;
					
					all_small = all_small && (skip <= 6);

					// First heuristic: check if the previous and this tristrip are part of a grid by
					// checking if the first/last triangles in each strip have a common edge and do not overlap.
					bool sign0, sign1; // Orientation of how the first and last triangles are adjacent.
					bool flip; // Whether to flip the expected orientation because the two strips are in opposite directions.

					// Check the first two vertices of first triangles and last two vertices of last triangles.
					if (MatchTriangles.template operator()<false, false>(prev_tri0, tri0, sign0) &&
						MatchTriangles.template operator()<true, true>(prev_tri1, tri1, sign1))
					{
						flip = false; // Tristrips are in the same directions.
					}
					else if (MatchTriangles.template operator()<false, true>(prev_tri0, tri1, sign0) &&
						MatchTriangles.template operator()<true, false>(prev_tri1, tri0, sign1))
					{
						flip = true; // Tristrips are in opposite directions.
					}
					else
					{
						break; // Cannot continue the tristrip chain.
					}

					// Second heuristic: make sure the new tristrip is always on the same side as the previous one.
					if (n_tristrips >= 2)
					{
						if (!(sign0 == expected_sign && sign1 == expected_sign))
						{
							break; // New tristrip is on the wrong side.
						}
					}
					else
					{
						if (sign0 != sign1)
						{
							break; // First/last triangles are on different sides.
						}
						expected_sign = sign0;
					}

					if (flip)
					{
						expected_sign = !expected_sign;
						orientation = !orientation;
					}

					// Third heuristic: for small tristrips make sure that we never move closer to
					// the first tristrip in the grid. Small tristrips appears to be more likely to
					// overlap themself.
					const GSVector4i curr_pt = GetPoint(orientation ? tri0 : tri1 + 2);
					const GSVector4i curr_delta = (curr_pt - start_pt).abs32();

					// Check if we moved closer.
					if (n_tristrips >= 2 && all_small)
					{
						if (((curr_delta <= max_delta).mask() & 0xFF) == 0xFF)
						{
							break; // We moved closer to the start point in both X/Y so end the merging.
						}
					}

					// Update maximum displacement from start.
					max_delta = max_delta.max_i32(curr_delta);

					prev_tri0 = tri0;
					prev_tri1 = tri1;
					bbox_all = bbox_all.Union(bbox);
					j += skip;
					saved_tristrip.saved = false; // We consumed the new tristrip.
					n_tristrips++;
				}

				skip = j - i;

				return true;
			};

			// Helper functions to detect when two triangles form an axis-aligned quad.
			const auto GetBBoxAxisAlignedTriangles = [v, index, count, GetPoint]
				(u32 i, u32& skip, BoundingOct& bbox) -> bool {

				if (!(primclass == GS_TRIANGLE_CLASS && i + 6 <= count))
				{
					return false;
				}

				const u32 off0 = i + 0;
				const u32 off1 = i + 3;
				TriangleOrdering tri0;
				TriangleOrdering tri1;

				if (!AreTrianglesQuad<0, 0>(v, index + off0, index + off1, &tri0, &tri1))
				{
					return false;
				}

				// tri.b is right angle corner
				const GSVector4i pt0 = GetPoint(off0 + tri0.b);
				const GSVector4i pt1 = GetPoint(off1 + tri1.b);
				bbox = BoundingOct::FromSprite(pt0, pt1);
				skip = 6;

				return true;
			};

			// Helper functions to just get the individual prim bbox.
			const auto GetBBox = [GetPoint](u32 i, u32& skip, BoundingOct& bbox) -> bool {
				if constexpr (primclass == GS_SPRITE_CLASS)
				{
					bbox = BoundingOct::FromSprite(GetPoint(i + 0), GetPoint(i + 1));
				}
				else
				{
					bbox = BoundingOct::FromPoint(GetPoint(i + 0));
					for (u32 j = 1; j < n; j++) // Unroll
					{
						bbox = bbox.Union(GetPoint(i + j));
					}
				}
				skip = n;
				return true;
			};

			// First check: see if the triangles are part of a triangle strip.
			if (!got_bbox)
			{
				got_bbox = CheckTriangleStrips(j, skip, bbox, saved_tristrip);
			}

			// Second check: see if the triangles are part of triangle fan.
			if (!got_bbox)
			{
				got_bbox = CheckTriangleQuads.template operator()<1>(j, skip, bbox);
			}

			// Third check: see if a pair of triangles are an axis-aligned quad.
			// This doesn't require indices to match like the tristrip check.
			if (!got_bbox && check_quads)
			{
				got_bbox = GetBBoxAxisAlignedTriangles(j, skip, bbox);

				// If we fail a quad check assume the rest are not quads since the check is relatively expensive.
				check_quads = got_bbox;
			}
			
			// Default case: just take the bbox of the prim vertices.
			if (!got_bbox)
			{
				got_bbox = GetBBox(j, skip, bbox);
			}

			// Avoid degenerate bbox.
			bbox = bbox.FixDegenerate();

			if (all.Intersects(bbox))
			{
				overlap = PRIM_OVERLAP_YES;
				break;
			}

			all = all.Union(bbox);
			j += skip;
			skip = 0;
		}

		if (save_drawlist)
		{
			m_drawlist.push_back((j - i) / n); // Prim count
		}
		else if (max_size)
		{
			// If the max size pointer is passed it means we just want to peek at
			// the drawlist size up to the given limit to avoid unecessary work.
			drawlist_size++;
			if (drawlist_size >= *max_size)
			{
				*max_size = drawlist_size;
				return drawlist_size > 0 ? PRIM_OVERLAP_YES : PRIM_OVERLAP_UNKNOW;
			}
		}
		else if (j < count)
		{
			return PRIM_OVERLAP_YES; // Early exit if not saving drawlist.
		}

		if (save_bbox)
		{
			m_drawlist_bbox.push_back(ProcessBBox(all.ToBBox()));
		}

		all = bbox;
		i = j;
	}

	if (max_size)
	{
		*max_size = drawlist_size;
	}

	return overlap;
}

GSState::PRIM_OVERLAP GSState::GetPrimitiveOverlapDrawlist(bool save_drawlist, bool save_bbox, float bbox_scale, u32* max_size)
{
	switch (m_vt.m_primclass)
	{
		case GS_POINT_CLASS:
			return GetPrimitiveOverlapDrawlistImpl<GS_POINT_CLASS>(save_drawlist, save_bbox, bbox_scale, max_size);
		case GS_LINE_CLASS:
			return GetPrimitiveOverlapDrawlistImpl<GS_LINE_CLASS>(save_drawlist, save_bbox, bbox_scale, max_size);
		case GS_TRIANGLE_CLASS:
			return GetPrimitiveOverlapDrawlistImpl<GS_TRIANGLE_CLASS>(save_drawlist, save_bbox, bbox_scale, max_size);
		case GS_SPRITE_CLASS:
			return GetPrimitiveOverlapDrawlistImpl<GS_SPRITE_CLASS>(save_drawlist, save_bbox, bbox_scale, max_size);
		default:
			pxFail("Invalid primclass."); // Impossible.
			return PRIM_OVERLAP_UNKNOW;
	}
}

GSState::PRIM_OVERLAP GSState::PrimitiveOverlap(bool save_drawlist)
{
	// A group of draws has to be blended as each of them would be.
	if (m_weave && m_weave->apart)
		return PRIM_OVERLAP_NO;
	// Assume that 1 triangle, 1 sprite, 1 line, or 3 points can't overlap.
	// Not fully accurate for points but low probability that they overlap.
	if (m_vertex.next < 4)
		return PRIM_OVERLAP_NO;

	if (m_vt.m_primclass == GS_TRIANGLE_CLASS)
		return (m_index.tail == 6 && TrianglesAreQuads()) ? PRIM_OVERLAP_NO : PRIM_OVERLAP_UNKNOW;
	else if (m_vt.m_primclass != GS_SPRITE_CLASS)
		return PRIM_OVERLAP_UNKNOW; // maybe, maybe not

	return GetPrimitiveOverlapDrawlist(save_drawlist);
}

bool GSState::SpriteDrawWithoutGaps()
{
	// Check that the height matches. Xenosaga 3 draws a letterbox around
	// the FMV with a sprite at the top and bottom of the framebuffer.
	const GSVertex* v = &m_vertex.buff[0];
	const int first_dpY = v[1].XYZ.Y - v[0].XYZ.Y;
	const int first_dpX = v[1].XYZ.X - v[0].XYZ.X;
	const u32 next_count = m_vertex.next;
	// Horizontal Match.
	if (((first_dpX + 8) >> 4) == m_r_no_scissor.z)
	{
		// Borrowed from MergeSprite() modified to calculate heights.
		for (u32 i = 2; i < m_vertex.next; i += 2)
		{
			const int last_pY = v[i - 1].XYZ.Y;
			const int dpY = v[i + 1].XYZ.Y - v[i].XYZ.Y;

			if (std::abs(dpY - first_dpY) >= 16 || std::abs(static_cast<int>(v[i].XYZ.Y) - last_pY) >= 16)
				return false;
		}

		return true;
	}

	// Vertical Match.
	if (((first_dpY + 8) >> 4) == m_r_no_scissor.w)
	{
		// Borrowed from MergeSprite().
		const int offset_X = m_context->XYOFFSET.OFX;
		for (u32 i = 2; i < m_vertex.next; i += 2)
		{
			const int last_pX = v[i - 1].XYZ.X;
			const int this_start_X = v[i].XYZ.X;
			const int last_start_X = v[i - 2].XYZ.X;

			const int dpX = v[i + 1].XYZ.X - v[i].XYZ.X;

			if (this_start_X < last_start_X)
			{
				const int prev_X = last_start_X - offset_X;
				if (std::abs(dpX - prev_X) >= 16 || std::abs(this_start_X - offset_X) >= 16)
					return false;
			}
			else
			{
				const int dpY = v[i + 1].XYZ.Y - v[i].XYZ.Y;
				if ((std::abs(dpY - first_dpY) >= 16 && (i + 2) < m_vertex.next) || std::abs(this_start_X - last_pX) >= 16)
					return false;
			}
		}

		return true;
	}

	// Assume it's small sprites. NFSMW and a few other games draw 32x32 sprites in rows to fill the screen.
	if (((first_dpY + 8) >> 4) == GSLocalMemory::m_psm[m_context->FRAME.PSM].pgs.y)
	{
		int lastXEdge = std::max(v[1].XYZ.X, v[0].XYZ.X);
		int lastYEdge = std::max(v[1].XYZ.Y, v[0].XYZ.Y);
		for (u32 i = 2; i < m_vertex.next; i += 2)
		{
			const int dpY = v[i + 1].XYZ.Y - v[i].XYZ.Y;
			
			if (first_dpY != dpY)
				return false;

			const int newYStart = std::min(v[i + 1].XYZ.Y, v[i].XYZ.Y);
			const int newXEdge = std::max(v[i + 1].XYZ.X, v[i].XYZ.X);
			if (lastYEdge != newYStart)
			{
				if (newYStart != static_cast<int>(m_context->XYOFFSET.OFY))
					return false;

				const int newXStart = std::min(v[i + 1].XYZ.X, v[i].XYZ.X);

				if (newXStart != lastXEdge)
					return false;
			}
			else
			{
				const int dpX = v[i + 1].XYZ.X - v[i].XYZ.X;
				if (first_dpX != dpX || lastXEdge != newXEdge)
					return false;
			}

			lastXEdge = newXEdge;
			lastYEdge = std::max(v[i + 1].XYZ.Y, v[i].XYZ.Y);
		}

		m_prim_overlap = PRIM_OVERLAP_NO;

		return true;
	}

	return false;
}

bool GSState::SpriteUnionCoversDrawRect()
{
	const u32 count = m_vertex.next / 2;
	if (count < 2 || count > GSSpriteCover::MaxSprites)
		return false;

	const int off_x = static_cast<int>(m_context->XYOFFSET.OFX);
	const int off_y = static_cast<int>(m_context->XYOFFSET.OFY);
	const GSVertex* v = &m_vertex.buff[0];

	// floor(v + 0.5) then ceil(v), as the two conventions.
	static constexpr int kRoundingBias[2] = {8, 15};
	for (const int bias : kRoundingBias)
	{
		GSVector4i rects[GSSpriteCover::MaxSprites];
		u32 n = 0;
		for (u32 i = 0; i < count; i++)
		{
			int x0 = static_cast<int>(v[i * 2].XYZ.X) - off_x;
			int x1 = static_cast<int>(v[i * 2 + 1].XYZ.X) - off_x;
			int y0 = static_cast<int>(v[i * 2].XYZ.Y) - off_y;
			int y1 = static_cast<int>(v[i * 2 + 1].XYZ.Y) - off_y;
			if (x0 > x1)
				std::swap(x0, x1);
			if (y0 > y1)
				std::swap(y0, y1);

			const GSVector4i sprite((x0 + bias) >> 4, (y0 + bias) >> 4, (x1 + bias) >> 4, (y1 + bias) >> 4);
			const GSVector4i r = sprite.rintersect(m_r);
			if (!r.rempty())
				rects[n++] = r;
		}

		if (!GSSpriteCover::UnionCoversRect(rects, n, m_r))
			return false;
	}

	return true;
}

void GSState::CalculatePrimitiveCoversWithoutGaps(bool union_cover)
{
	m_primitive_covers_without_gaps = FullCover;
	m_primitive_union_covers_rect = false;

	// Draw shouldn't be offset.
	if (((m_r.eq32(GSVector4i::zero())).mask() & 0xff) != 0xff)
		m_primitive_covers_without_gaps = GapsFound;

	if (m_vt.m_primclass == GS_POINT_CLASS)
	{
		m_primitive_covers_without_gaps = (m_vertex.next < 2) ? m_primitive_covers_without_gaps : GapsFound;
		return;
	}
	else if (m_vt.m_primclass == GS_TRIANGLE_CLASS)
	{
		m_primitive_covers_without_gaps = ((m_index.tail == 6 || ((m_index.tail % 6) == 0 && m_primitive_covers_without_gaps == FullCover)) && TrianglesAreQuads()) ? m_primitive_covers_without_gaps : GapsFound;
		return;
	}
	else if (m_vt.m_primclass != GS_SPRITE_CLASS)
	{
		m_primitive_covers_without_gaps = GapsFound;
		return;
	}

	// Simple case: one sprite.
	if (m_primitive_covers_without_gaps != GapsFound && m_index.tail == 2)
		return;

	m_primitive_covers_without_gaps = SpriteDrawWithoutGaps() ? (m_primitive_covers_without_gaps == GapsFound ? SpriteNoGaps : m_primitive_covers_without_gaps) : GapsFound;

	// Asked only where the tiling test refused, and answered onto a flag of its own.
	if (union_cover && m_primitive_covers_without_gaps == GapsFound)
		m_primitive_union_covers_rect = SpriteUnionCoversDrawRect();
}

__forceinline bool GSState::EarlyDetectShuffle(u32 prim)
{
	// We only handle sprites here and need one sprite in the queue.
	// Texture mapping must be enabled for a shuffle.
	if (m_index.tail < 2 || prim != GS_SPRITE || !PRIM->TME)
		return false;

	const GSVertex* RESTRICT vertex = &m_vertex.buff[0];
	const u16* RESTRICT index = &m_index.buff[0];

	if (GSLocalMemory::m_psm[m_context->FRAME.PSM].bpp == 16 && GSLocalMemory::m_psm[m_context->TEX0.PSM].bpp == 16)
	{
		// Handle shuffles where the source and destination are both 16 bits.

		const int x0 = static_cast<int>(vertex[index[0]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int x1 = static_cast<int>(vertex[index[0]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int xn = static_cast<int>(m_v.XYZ.X) - static_cast<int>(static_cast<int>(m_context->XYOFFSET.OFX));

		int u0, un;
		if (PRIM->FST)
		{
			u0 = static_cast<int>(vertex[index[0]].U);
			un = static_cast<int>(m_v.U);
		}
		else
		{
			const float q0 = vertex[index[0]].RGBAQ.Q == 0.0f ? FLT_MIN : vertex[index[0]].RGBAQ.Q;
			u0 = static_cast<int>((1 << m_context->TEX0.TW) * (vertex[index[0]].ST.S / q0) * 16.0f);

			const float qn = m_v.RGBAQ.Q == 0.0f ? FLT_MIN : m_v.RGBAQ.Q;
			un = static_cast<int>((1 << m_context->TEX0.TW) * (m_v.ST.S / qn) * 16.0f);
		}
		
		// Check that the X-U offsets are the same for the first and current vertex and
		// that the width of the first sprite is at most 16 pixels.
		return std::abs(u0 - x0) == std::abs(un - xn) && std::abs(x1 - x0) <= 0x100;
	}

	if (GSLocalMemory::m_psm[m_context->FRAME.PSM].bpp == 16 && GSLocalMemory::m_psm[m_context->TEX0.PSM].bpp == 32)
	{
		// Handle shuffles where the source is 32/24 bits and destination is 16 bits.
		// Example: The Godfather.

		// These shuffles usually mask R and G (lower 10 bits in 16 bit format) so that they
		// write only to B and A (top 6 bits in 16 bit format).
		if (GSUtil::GetChannelMask(m_context->FRAME.PSM, m_context->FRAME.FBMSK) != 0xC)
			return false;

		const int x0 = static_cast<int>(vertex[index[0]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int y0 = static_cast<int>(vertex[index[0]].XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY);

		const int x1 = static_cast<int>(vertex[index[1]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int y1 = static_cast<int>(vertex[index[1]].XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY);

		int u0, v0, u1, v1;

		if (PRIM->FST)
		{
			u0 = static_cast<int>(vertex[index[0]].U);
			v0 = static_cast<int>(vertex[index[0]].V);

			u1 = static_cast<int>(vertex[index[1]].U);
			v1 = static_cast<int>(vertex[index[1]].V);
		}
		else
		{
			// Sprites have constant Q so use the second.
			const float q1 = vertex[index[1]].RGBAQ.Q == 0.0f ? FLT_MIN : vertex[index[1]].RGBAQ.Q;

			u0 = static_cast<int>((1 << m_context->TEX0.TW) * (vertex[index[0]].ST.S / q1) * 16.0f);
			v0 = static_cast<int>((1 << m_context->TEX0.TH) * (vertex[index[0]].ST.T / q1) * 16.0f);

			u1 = static_cast<int>((1 << m_context->TEX0.TW) * (vertex[index[1]].ST.S / q1) * 16.0f);
			v1 = static_cast<int>((1 << m_context->TEX0.TH) * (vertex[index[1]].ST.T / q1) * 16.0f);
		}

		// Check that the source and destination sprite are exactly 8 pixel squares.
		// We do not use the current vertex in this check because it doesn't have a
		// clean correspondence with the first shuffle for 32->16 bit shuffles
		// (the coordinates manually swizzle between 32 and 16 bits).
		const bool const_spacing =
			(std::abs(x1 - x0) == 0x80) && (std::abs(y1 - y0) == 0x80) &&
			(std::abs(u1 - u0) == 0x80) && (std::abs(v1 - v0) == 0x80);

		// The purpose of these shuffles is to write the alpha channel,
		// so the coordinates should write to upper 16 bits regions only.
		const bool write_ba = (std::min(x0, x1) & 0x80) != 0;

		return const_spacing && write_ba;
	}

	if (GSLocalMemory::m_psm[m_context->FRAME.PSM].bpp == 32 && GSLocalMemory::m_psm[m_context->TEX0.PSM].bpp == 16)
	{
		// Handle shuffles where the source is 16 bits and destination is 32/16 bits.
		// Example: DT Racer.

		// These shuffles usually mask RGB (lower 24 bits in 32 bit format) so that they
		// write only to A.
		if (GSUtil::GetChannelMask(m_context->FRAME.PSM, m_context->FRAME.FBMSK) != 8)
			return false;

		const int x0 = static_cast<int>(vertex[index[0]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int y0 = static_cast<int>(vertex[index[0]].XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY);

		const int x1 = static_cast<int>(vertex[index[1]].XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX);
		const int y1 = static_cast<int>(vertex[index[1]].XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY);

		int u0, v0, u1, v1;

		if (PRIM->FST)
		{
			u0 = static_cast<int>(vertex[index[0]].U);
			v0 = static_cast<int>(vertex[index[0]].V);

			u1 = static_cast<int>(vertex[index[1]].U);
			v1 = static_cast<int>(vertex[index[1]].V);
		}
		else
		{
			// Sprites have constant Q so use the second.
			const float q1 = vertex[index[1]].RGBAQ.Q == 0.0f ? FLT_MIN : vertex[index[1]].RGBAQ.Q;
			
			u0 = static_cast<int>((1 << m_context->TEX0.TW) * (vertex[index[0]].ST.S / q1) * 16.0f);
			v0 = static_cast<int>((1 << m_context->TEX0.TH) * (vertex[index[0]].ST.T / q1) * 16.0f);

			u1 = static_cast<int>((1 << m_context->TEX0.TW) * (vertex[index[1]].ST.S / q1) * 16.0f);
			v1 = static_cast<int>((1 << m_context->TEX0.TH) * (vertex[index[1]].ST.T / q1) * 16.0f);
		}

		// Check that the source and destination sprite are exactly 8 pixel squares.
		// We do not use the current vertex in this check because it doesn't have a
		// clean correspondence with the first shuffle for 32->16 bit shuffles
		// (the coordinates manually swizzle between 32 and 16 bits).
		const bool const_spacing =
			(std::abs(x1 - x0) == 0x80) && (std::abs(y1 - y0) == 0x80) &&
			(std::abs(u1 - u0) == 0x80) && (std::abs(v1 - v0) == 0x80);

		// The purpose of these shuffles is to read the green channel,
		// so the coordinates should read the lower 16 bits only.
		const bool read_rg = (std::min(u0, u1) & 0x80) == 0;

		return const_spacing && read_rg;
	}

	if (m_context->TEX0.PSM == PSMT8)
	{
		// Handle channel shuffles.

		// Heuristics to detect channel shuffle based on first sprite and clamp mode.
		const auto CheckWidthOrClampMode = [this]() -> bool {
			const GSVertex* v = &m_vertex.buff[0];

			const int draw_width = std::abs(v[1].XYZ.X - v[0].XYZ.X) >> 4;
			const int draw_height = std::abs(v[1].XYZ.Y - v[0].XYZ.Y) >> 4;

			// Checks if using region clamp or region repeat for U or V.
			// Might used used when the sprites are 16 pixels wide.
			const bool clamp_region = ((m_context->CLAMP.WMS | m_context->CLAMP.WMT) & 0x2) != 0;

			// Channel shuffles usually draw 8 x 2 sprites.
			const bool draw_match = (draw_height == 2) || (draw_width == 8);

			return draw_match || clamp_region;
		};

		const bool single_page_x = temp_draw_rect.width() <= 64;
		const bool single_page_y = temp_draw_rect.height() <= 64;
		if (single_page_x && single_page_y)
		{
			return CheckWidthOrClampMode();
		}
		else if (!single_page_x)
		{
			// Not a single page in width.
			return false;
		}

		// WRC 4 does channel shuffles in vertical strips. So check for page alignment.
		// Texture TBW should also be twice the framebuffer FBW, because the page is twice as wide.
		if (m_context->TEX0.TBW == (m_context->FRAME.FBW * 2) &&
			GSLocalMemory::IsPageAligned(m_context->FRAME.PSM, temp_draw_rect))
		{
			return CheckWidthOrClampMode();
		}
	}

	return false;
}

__forceinline bool GSState::IsAutoFlushDraw(u32 prim, int& tex_layer)
{
    return IsAutoFlushDrawImpl<true>(prim,tex_layer);
}

template<bool check_shuffle>
__forceinline bool GSState::IsAutoFlushDrawImpl(u32 prim,int& tex_layer)
{
	if (!PRIM->TME || (m_auto_flush_level == GSHWAutoFlushLevel::SpritesOnly && prim != GS_SPRITE))
		return false;

	// Not using the same channels.
	if (!(GSUtil::GetChannelMask(m_context->TEX0.PSM) & GSUtil::GetChannelMask(m_context->FRAME.PSM, m_context->FRAME.FBMSK | ~(GSLocalMemory::m_psm[m_context->FRAME.PSM].fmsk))))
		return false;

	if (m_unsplit_stencil_counter && (prim == GS_TRIANGLELIST || prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLEFAN) &&
		GSFastStencilShadow::IsCounterShape(*PRIM, m_context->TEX0, m_context->TEX1, m_context->TEST, m_context->FRAME,
			m_context->ZBUF, m_context->FBA))
	{
		return false;
	}

	// Try to detect shuffles, because these will not autoflush, they by design clash.
	if (check_shuffle && EarlyDetectShuffle(prim))
		return false;

	// Check if one of the texture being used is the same as the FRAME or ZBUF.
	// In the case of possible mip-mapping, we need to check all possible layers.
	bool frame_addr_hit = false;
	bool zbuf_addr_hit = false;
	const bool possible_mip_map = m_context->TEX1.MXL > 0 && m_context->TEX1.MMIN >= 2 && m_context->TEX1.MMIN <= 5;
	int min_possible_layer = 0;
	int max_possible_layer = 0;
	if (possible_mip_map)
	{
		if (m_context->TEX1.LCM)
		{
			// Fixed LOD.
			min_possible_layer = std::clamp(m_context->TEX1.K >> 4, 0, static_cast<int>(m_context->TEX1.MXL));
			max_possible_layer = std::clamp((m_context->TEX1.K + 0xF) >> 4, 0, static_cast<int>(m_context->TEX1.MXL));
		}
		else
		{
			// Variable LOD based on vertex Q.
			max_possible_layer = static_cast<int>(m_context->TEX1.MXL);
		}
	}
	
	GIFRegTEX0 TEX0_hit;
	for (tex_layer = min_possible_layer; tex_layer <= max_possible_layer; tex_layer++)
	{
		TEX0_hit = GetTex0Layer(tex_layer);
		if (TEX0_hit.TBP0 == m_context->FRAME.Block())
		{
			frame_addr_hit = true;
			break;
		}
		if (TEX0_hit.TBP0 == m_context->ZBUF.Block())
		{
			zbuf_addr_hit = true;
			break;
		}
	}

	const u32 frame_mask = GSLocalMemory::m_psm[m_context->FRAME.PSM].fmsk;
	const bool frame_hit = frame_addr_hit && !(m_context->TEST.ATE && m_context->TEST.ATST == 0 && m_context->TEST.AFAIL == 2) && ((m_context->FRAME.FBMSK & frame_mask) != frame_mask);
	// There's a strange behaviour we need to test on a PS2 here, if the FRAME is a Z format, like Powerdrome something swaps over, and it seems Alpha Fail of "FB Only" writes to the Z.. it's odd.
	const bool z_needed = !(m_context->TEST.ATE && m_context->TEST.ATST == 0 && m_context->TEST.AFAIL != 2) && !m_context->ZBUF.ZMSK;
	const bool zbuf_hit = zbuf_addr_hit && z_needed;
	const u32 frame_z_psm = frame_hit ? m_context->FRAME.PSM : m_context->ZBUF.PSM;
	const u32 frame_z_bp = frame_hit ? m_context->FRAME.Block() : m_context->ZBUF.Block();

	if ((frame_hit || zbuf_hit) && GSUtil::HasSharedBits(frame_z_bp, frame_z_psm, TEX0_hit.TBP0, TEX0_hit.PSM))
		return true;

	return false;
}

static constexpr u32 NumIndicesForPrim(u32 prim)
{
	switch (prim)
	{
		case GS_POINTLIST:
		case GS_INVALID:
			return 1;
		case GS_LINELIST:
		case GS_SPRITE:
		case GS_LINESTRIP:
			return 2;
		case GS_TRIANGLELIST:
		case GS_TRIANGLESTRIP:
		case GS_TRIANGLEFAN:
			return 3;
		default:
			return 0;
	}
}

static constexpr u32 MaxVerticesForPrim(u32 prim)
{
	switch (prim)
	{
		// Four indices per 1 vertex.
		case GS_POINTLIST:
		case GS_INVALID:

		// Indices are shifted left by 2 to form quads.
		case GS_LINELIST:
		case GS_LINESTRIP:
			return (std::numeric_limits<u16>::max() / 4) - 4;

		// Four indices per two vertices.
		case GS_SPRITE:
			return (std::numeric_limits<u16>::max() / 2) - 2;

		case GS_TRIANGLELIST:
		case GS_TRIANGLESTRIP:
		case GS_TRIANGLEFAN:
		default:
			return (std::numeric_limits<u16>::max() - 3);
	}
}

void GSState::InvalidateNativeMirror()
{
    m_vertex.native_mirror.valid_mask=0;
    m_vertex.native_mirror.bounds_valid=false;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[6];
#endif
}

bool GSState::RefreshNativeMirrorBounds(const GSVector4i& cull)
{
    auto& cache=m_vertex.native_mirror;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    // Deliberately stale bounds are an oracle-only fault injection.
    if(s_gsNativeMirrorMutation==1&&cache.bounds_valid)return true;
#endif
    if(!GSStripKickKernel::ScissorInDomain(cull))
    {
        InvalidateNativeMirror();return false;
    }
    cache.cull_source=cull;cache.bounds=GSStripKickKernel::BandedBounds(cull);cache.bounds_valid=true;
    for(u32 i=0;i<4;++i)if(cache.valid_mask&(1u<<i))
    {
        const u64 xy=cache.ring[i].xy;
        // These are already offset-subtracted window coordinates. A new
        // XYOFFSET must not be applied to vertices kicked before its write.
        cache.ring[i]=GSStripKickKernel::MakeEntry(static_cast<s32>(static_cast<u32>(xy)),
            static_cast<s32>(static_cast<u32>(xy>>32)),cache.bounds);
    }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[4];
#endif
    return true;
}

bool GSState::RepairNativeMirror(u32 xy_tail)
{
    auto& cache=m_vertex.native_mirror;
    for(u32 j=1;j<=3;++j)
    {
        const u32 slot=(xy_tail-j)&3,bit=1u<<slot;
        if(cache.valid_mask&bit)continue;
        const GSVector4i xy=m_vertex.xy[slot];
        if(xy.x!=xy.z||xy.y!=xy.w||!GSStripKickKernel::InDomain(xy.x,xy.y))return false;
        cache.ring[slot]=GSStripKickKernel::MakeEntry(xy.x,xy.y,cache.bounds);cache.valid_mask|=bit;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[3];
#endif
    }
    return true;
}

template<u32 prim>
__fi bool GSState::RecordNativeMirror(u32 slot,u32 xraw,u32 yraw)
{
    auto& cache=m_vertex.native_mirror;const u32 bit=1u<<slot;
#if defined(ARCH_ARM64)
    if constexpr(prim==GS_TRIANGLESTRIP||prim==GS_TRIANGLELIST)
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(!s_gsNativeMirrorEnabled){cache.valid_mask&=~bit;return false;}
#endif
        const s32 ofx=m_xyof.x,ofy=m_xyof.y;
        if(m_nativeres&&!PRIM->AA1&&!m_scissor_invalid&&
            !(m_context->XYOFFSET.U64&~0x0000ffff0000ffffull)&&
            m_xyof.z==ofx&&m_xyof.w==ofy&&ofx>=0&&ofx<=65535&&ofy>=0&&ofy<=65535)
        {
            const GSVector4i cull=m_context->scissor.cull;
            if((cache.bounds_valid&&cache.cull_source.eq(cull))||RefreshNativeMirrorBounds(cull))
            {
                cache.ring[slot]=GSStripKickKernel::MakeEntry(static_cast<s32>(xraw)-ofx,static_cast<s32>(yraw)-ofy,cache.bounds);
                cache.valid_mask|=bit;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[3];
#endif
                return true;
            }
        }
    }
#endif
    cache.valid_mask&=~bit;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[7];
#endif
    return false;
}

__fi bool GSState::TryNativeMirror(u32 xy_tail,u32& reject)
{
    auto& cache=m_vertex.native_mirror;
    const u32 needed=15u^(1u<<(xy_tail&3));
    if((cache.valid_mask&needed)!=needed&&!RepairNativeMirror(xy_tail))return false;
    const auto& a=cache.ring[(xy_tail-1)&3];const auto& b=cache.ring[(xy_tail-2)&3];const auto& c=cache.ring[(xy_tail-3)&3];
    reject=GSStripKickKernel::Reject(a.xy,a.meta,b.xy,b.meta,c.xy,c.meta);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(s_gsNativeMirrorObserve){++s_gsNativeMirrorStats[0];s_gsNativeMirrorStats[1]+=reject!=0;}
#endif
    return true;
}

void GSState::PublishNativeMirror(u32 xy_tail,u32 count,const GSVector4i& cull,
    const GSStripKickKernel::Bounds& bounds,const u64* xy,const u64* meta)
{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(!s_gsNativeMirrorEnabled){InvalidateNativeMirror();return;}
    if(s_gsNativeMirrorMutation==2)return; // omitted publication must be observable
#endif
    auto& cache=m_vertex.native_mirror;
    cache.cull_source=cull;cache.bounds=bounds;cache.bounds_valid=true;
    for(u32 j=count-4;j<count;++j)
        cache.ring[(xy_tail-count+j)&3]={xy[j],meta[j]&~GSStripKickKernel::kAdc};
    cache.valid_mask=15;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[5];
#endif
}

// The existing native/no-autoflush kernels above remain the native road. This
// driver carries the pinned two-pass kernel across upscale and auto-flush runs.
template<u32 prim>
__fi bool GSState::AllScaleKickApplies()
{
    constexpr int primclass=GSUtil::GetPrimClass(prim);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    if(!s_gsAllScaleKernelEnabled)return false;
#endif
    if(m_scissor_invalid)return false;
    // Native rounding and native sampling must describe the same live state.
    // In particular, differential callers can deliberately select a non-native
    // legacy rectangle while retaining the configuration's native grid.
    if((m_cull_grid.ShiftFor<primclass>()==4)!=m_nativeres)return false;
    if(PRIM->AA1 && IsCoverageAlphaSupported())return false;
    for(const auto& xy:m_vertex.xy)
        if(xy.x!=xy.z || xy.y!=xy.w)return false;
    return true;
}

/// The state of a draw is that of its first primitive.
__forceinline void GSState::SnapshotDrawEnv()
{
    if(m_backed_up_ctx==m_env.PRIM.CTXT && !m_dirty_gs_regs)return;
    const int ctx=m_env.PRIM.CTXT;
    std::memcpy(&m_prev_env,&m_env,88);
    std::memcpy(&m_prev_env.CTXT[ctx],&m_env.CTXT[ctx],96);
    std::memcpy(&m_prev_env.CTXT[ctx].offset,&m_env.CTXT[ctx].offset,sizeof(m_env.CTXT[ctx].offset));
    std::memcpy(&m_prev_env.CTXT[ctx].scissor,&m_env.CTXT[ctx].scissor,sizeof(m_env.CTXT[ctx].scissor));
    m_dirty_gs_regs=0;
    m_backed_up_ctx=ctx;
}

template<GSVertexKernels::PackedLayout layout>
__fi void GSState::LatchAllScaleQ(const GIFPackedReg* r)
{
    // The existing contiguous triples deliberately retain their raw-Q/tag-exit
    // policy. Carrying layouts match scalar descriptor replay at every seam.
    if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout) &&
        GSVertexKernels::LayoutLatchesQ(layout))
    {
        const u32 q=GSCarryingVertex::NormalizeQ(r[m_packed_layout.off_a].U32[2]);
        std::memcpy(&m_q,&q,sizeof(q));
    }
}

template<u32 prim,GSVertexKernels::PackedLayout layout,bool auto_flush>
__noinline void GSState::KickAllScaleOne(const GIFPackedReg* r,u64 uvfog,GSLimit24BitDepth depth)
{
    GSVector4i m0,m1;
    if constexpr(GSVertexKernels::LayoutIsContiguousTriple(layout))
        GSVertexKernels::ParsePackedRecord_Fast<layout>(r,m_packed_layout,uvfog,GSVector4i::zero(),m0,m1);
    else
    {
        std::memcpy(&uvfog,&m_v.UV,sizeof(uvfog));
        const auto carry=GSVertexKernels::MakeLayoutCarry(layout,GSVector4i(m_v.m[0]),m_q);
        GSVertexKernels::ParsePackedRecord_Fast<layout>(r,m_packed_layout,uvfog,carry,m0,m1);
    }
    LatchAllScaleQ<layout>(r);
    const u32 off=GSVertexKernels::LayoutOffXyz<layout>(m_packed_layout);
    m_v.m[0]=m0;m_v.m[1]=m1;
    if(GSConfig.UserHacks_DrawBuffering)BeforeBufferedVertex<prim>();
    const auto previous_tail=m_index.tail;const auto previous_serial=ParseDrawSerial();
    if constexpr(auto_flush)
    {
        m_v.m[0]=m0;m_v.m[1]=m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout))
            if(s_gsCarryingLayoutsObserve)++s_gsCarryingStagedVertices;
#endif
        VertexKick<prim,true>(r[off].XYZ2.Skip());
    }
    else
    {
        GSCarryingVertex::ClampDepth(m1,depth);
        m_v.m[0]=m0;m_v.m[1]=m1;
        VertexKickCursor c;c.Load(*this);
        VertexKickDirect<prim>(r[off].XYZ2.Skip(),m0,m1,c);
        c.Store(*this);
    }
    if(GSConfig.UserHacks_DrawBuffering)FinishBufferedVertex<prim>(previous_tail,previous_serial);
}

template<u32 prim,GSVertexKernels::PackedLayout layout>
__noinline void GSState::KickAllScaleStagedRun(const GIFPackedReg* r,u32 count)
{
    const u32 stride=GSVertexKernels::LayoutStride<layout>(m_packed_layout);
    const u32 off=GSVertexKernels::LayoutOffXyz<layout>(m_packed_layout);
    const auto* end=r+count*stride;
    while(r<end)
    {
        u64 uvfog;std::memcpy(&uvfog,&m_v.UV,sizeof(uvfog));
        GSVector4i m0,m1;
        GSVector4i carry=GSVector4i::zero();
        if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout))
            carry=GSVertexKernels::MakeLayoutCarry(layout,GSVector4i(m_v.m[0]),m_q);
        GSVertexKernels::ParsePackedRecord_Fast<layout>(r,m_packed_layout,uvfog,carry,m0,m1);
        LatchAllScaleQ<layout>(r);
        m_v.m[0]=m0;m_v.m[1]=m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout))
            if(s_gsCarryingLayoutsObserve)++s_gsCarryingStagedVertices;
#endif
        if(GSConfig.UserHacks_DrawBuffering)BeforeBufferedVertex<prim>();
        const auto previous_tail=m_index.tail;const auto previous_serial=ParseDrawSerial();
        VertexKick<prim,true>(r[off].XYZ2.Skip());
        if(GSConfig.UserHacks_DrawBuffering)FinishBufferedVertex<prim>(previous_tail,previous_serial);
        r+=stride;
    }
}

/// Vertices that cannot end a primitive yet, right after a PRIM write: they are only kept. Returns how many there were.
template<u32 prim,GSVertexKernels::PackedLayout layout>
__fi u32 GSState::StoreAheadOfPrimitive(const GIFPackedReg* r,u32 count,u64 uvfog,GSLimit24BitDepth depth)
{
    constexpr u32 last=NumIndicesForPrim(prim)-1;
    const u32 pending=m_vertex.tail-m_vertex.head,stored=pending<last?std::min(count,last-pending):0;
    for(u32 i=0;i<stored;++i,r+=GSVertexKernels::LayoutStride<layout>(m_packed_layout))
    {
        GSVector4i m0,m1;
        GSVertexKernels::ParsePackedRecord_Fast<layout>(r,m_packed_layout,uvfog,GSVector4i::zero(),m0,m1);
        GSCarryingVertex::ClampDepth(m1,depth);
        m_v.m[0]=m0;m_v.m[1]=m1;
        GSVertex& kept=m_vertex.buff[m_vertex.tail++];
        kept.m[0]=m0;kept.m[1]=m1;
        m_vertex.xy[m_vertex.xy_tail++&3]=m1.upl16().xyxy().sub32(m_xyof);
    }
    return stored;
}

template<u32 prim,GSVertexKernels::PackedLayout layout,bool auto_flush>
void GSState::KickPackedAllScale(const GIFPackedReg* r,u32 count)
{
    constexpr u32 vertex_limit=MaxVerticesForPrim(prim);
    const u32 stride=GSVertexKernels::LayoutStride<layout>(m_packed_layout);
    u64 uvfog;std::memcpy(&uvfog,&m_v.UV,sizeof(uvfog));
    const auto depth=GetDepthClampMode();
    GSVertexKickKernel::Invariants inv{};
    inv.uvfog=uvfog;inv.last_out=&m_v;
    inv.clamp_enabled=depth!=GSLimit24BitDepth::Disabled;
    if(inv.clamp_enabled)GSVertexKickKernel::MakeDepthClampMasks(depth,inv.clamp_keep,inv.clamp_shifted);
    inv.off=m_packed_layout;
    // The queue/draw-buffering owner wires the second rectangle once an actual
    // record consumes it. The current renderer consumes only temp_draw_rect.
    inv.track_native_rect=m_track_native_draw_rect;
    for(u32 k=0;k<count;)
    {
        bool cull_ok=AllScaleKickApplies<prim>();
        if constexpr(auto_flush)
        {
            if(!cull_ok)
            {
                const u32 run=std::min(count-k,GSVertexKickKernel::kChunkVertices);
                KickAllScaleStagedRun<prim,layout>(r+k*stride,run);k+=run;continue;
            }
        }
        // The first primitive of a buffer is looked at before it is kicked. Its last vertex has to be the
        // current one for that, and those before it have to be in the buffer.
        if constexpr(!auto_flush && GSVertexKernels::LayoutIsContiguousTriple(layout))
        {
            if(cull_ok && GSConfig.UserHacks_DrawBuffering && m_recent_buffer_switch)
            {
                k+=StoreAheadOfPrimitive<prim,layout>(r+k*stride,count-k,uvfog,depth);
                if(k==count)
                {
                    InvalidateNativeMirror();
                    break;
                }
                GSVector4i m0,m1;
                GSVertexKernels::ParsePackedRecord_Fast<layout>(r+k*stride,m_packed_layout,uvfog,GSVector4i::zero(),m0,m1);
                m_v.m[0]=m0;m_v.m[1]=m1;
                BeforeBufferedVertex<prim>();
                cull_ok=AllScaleKickApplies<prim>(); // that may have flushed: everything below is read after it
            }
        }
        // Where the primitives themselves may flush, one vertex at a time until there is one: the state of the
        // draw has to be known then. Every such vertex can flush; all that is below is read again after it.
        if(!cull_ok || (auto_flush && m_index.tail==0) || (GSConfig.UserHacks_DrawBuffering && m_recent_buffer_switch))
        {
            KickAllScaleOne<prim,layout,auto_flush>(r+k*stride,uvfog,depth);++k;continue;
        }
        u32 chunk=std::min(count-k,GSVertexKickKernel::kChunkVertices);
        if constexpr(vertex_limit!=0)
            chunk=std::min(chunk,vertex_limit>m_vertex.tail+1?vertex_limit-1-m_vertex.tail:0u);
        if(chunk==0)
        {
            KickAllScaleOne<prim,layout,auto_flush>(r+k*stride,uvfog,depth);++k;continue;
        }
        if constexpr(auto_flush)
        {
            int layer=0;
            const bool live=prim==GS_SPRITE?IsAutoFlushDrawImpl<false>(prim,layer):IsAutoFlushDraw(prim,layer);
            if(live)
            {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                ++s_gsAllScaleKernelStats[3];
#endif
                KickAllScaleStagedRun<prim,layout>(r+k*stride,chunk);k+=chunk;continue;
            }
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            ++s_gsAllScaleKernelStats[2];
#endif
        }
        while(m_vertex.tail+chunk+3>m_vertex.maxcount)GrowVertexBuffer();
        inv.xyof=m_xyof;inv.grid=m_cull_grid;
        // Above native a sprite has no grid, whatever the triangles' one is: its bands must not be theirs.
        if constexpr(prim==GS_SPRITE)
            if(inv.grid.sprite_shift!=inv.grid.shift)inv.grid=GSVertexKernels::MakeCullGrid(0,0);
        inv.bounds=inv.grid.shift==4?GSVertexKernels::MakeBandedCullBounds(m_context->scissor.cull):
            GSVertexKernels::MakeRawCullBounds(m_context->scissor.cull);
        inv.shade=GSFusedVertexTrace::Key(*PRIM);
        inv.sprite_q_fix=prim==GS_SPRITE&&!m_env.PRIM.FST;
        if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout))
        {
            std::memcpy(&inv.uvfog,&m_v.UV,sizeof(inv.uvfog));
            inv.carry_m0=GSVertexKernels::MakeLayoutCarry(layout,GSVector4i(m_v.m[0]),m_q);
        }
        // xy is authoritative across old native kernels, scalar kicks, flush
        // carry and scissor changes; only the vertices that wait for a primitive are made of it, newest first.
        for(u32 i=0;i<std::min(m_vertex.tail-m_vertex.head,2u);++i)
        {
            const auto& xy=m_vertex.xy[(m_vertex.xy_tail-1-i)&3];
            inv.pending[i]=inv.grid.shift==4?
                GSVertexKernels::MakeCullMirrorEntry<true>(xy.x,xy.y,inv.bounds,inv.grid.shift,inv.grid.band_bias_x,inv.grid.band_bias_y):
                GSVertexKernels::MakeCullMirrorEntry<false>(xy.x,xy.y,inv.bounds,inv.grid.shift,inv.grid.band_bias_x,inv.grid.band_bias_y);
        }
        const bool first_of_draw=m_index.tail==0;
        u32 acc_state=GSVertexKickKernel::kAccEmpty;GSVector4i native_rect=GSVector4i::zero();
        const auto rect=GSVertexKickKernel::RunChunk<prim,layout>(r+k*stride,chunk,&m_vertex,&m_index,
            m_strip_side_xy,m_strip_side_meta,inv,&acc_state,&native_rect,m_fused_trace);
        if(first_of_draw && m_index.tail!=0)SnapshotDrawEnv();
        InvalidateNativeMirror();
        if(acc_state!=GSVertexKickKernel::kAccEmpty)
            temp_draw_rect=(acc_state==GSVertexKickKernel::kAccReplace?rect:temp_draw_rect.runion(rect)).rintersect(m_context->scissor.in);
        if(inv.track_native_rect && acc_state!=GSVertexKickKernel::kAccEmpty)
            temp_native_draw_rect=(acc_state==GSVertexKickKernel::kAccReplace?native_rect:temp_native_draw_rect.runion(native_rect)).rintersect(m_context->scissor.in);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        ++s_gsAllScaleKernelStats[0];s_gsAllScaleKernelStats[1]+=chunk;
        if constexpr(!GSVertexKernels::LayoutIsContiguousTriple(layout))
            if(s_gsCarryingLayoutsObserve)s_gsCarryingLayoutsStats[2]+=chunk;
#endif
        k+=chunk;
    }
    // Chunks take Q from the records and leave the latch behind; the next RGBAQ write reads it.
    if(count!=0)LatchAllScaleQ<layout>(r+(count-1)*stride);
}


template <u32 prim, bool xyzf2>
u32 GSState::KickPackedStripChunk(const GIFPackedReg* RESTRICT r, u32 remaining,
    VertexKickCursor& c, u64 uvfog, GSLimit24BitDepth depth, GSVector4i& last0, GSVector4i& last1)
{
    return KickPackedStripChunkParsed<prim>(r, remaining, c, GSCarryingVertex::TripleBatchParser<xyzf2>{uvfog, depth}, last0, last1);
}

template <u32 prim, class Parser>
u32 GSState::KickPackedStripChunkParsed(const GIFPackedReg* RESTRICT r, u32 remaining,
    VertexKickCursor& c, const Parser& parser, GSVector4i& last0, GSVector4i& last1)
{
	using namespace GSStripKickKernel;
	static_assert(prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLELIST || prim == GS_SPRITE);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (!s_gsStripKernelEnabled) return 0;
#endif
	if (remaining < kMinVertices || !m_nativeres || PRIM->AA1 || m_scissor_invalid ||
		(m_context->XYOFFSET.U64 & ~0x0000ffff0000ffffull)) return 0;
	constexpr u32 vertexLimit = MaxVerticesForPrim(prim);
	if (c.tail >= c.maxcount || c.tail >= vertexLimit) return 0;
	const u32 indexLimit = (c.maxcount + 3) * 6;
	if (c.itail >= indexLimit) return 0;
	const u32 count = std::min({remaining, kChunkVertices, c.maxcount - c.tail - 1,
		vertexLimit - c.tail - 1, (indexLimit - c.itail) / (prim == GS_SPRITE ? 2u : 3u)});
	if (count < kMinVertices) return 0;
	const GSVector4i cull = m_context->scissor.cull;
	if (!ScissorInDomain(cull)) return 0;
	const Bounds bounds = BandedBounds(cull);
	// A primitive takes at most two vertices from before the chunk.
	Entry seed[4];
	for (u32 back = 1; back <= 2; ++back)
	{
		const u32 i = (c.xy_tail - back) & 3;
		const GSVector4i xy = m_vertex.xy[i];
		// A carried entry can predate the current XYOFFSET. Do not reinterpret
		// a previous pad-bit/wrapped coordinate as a native pixel band.
		if (xy.x != xy.z || xy.y != xy.w || !InDomain(xy.x, xy.y)) return 0;
		seed[i] = MakeEntry(xy.x, xy.y, bounds);
	}
	static_assert(sizeof(m_strip_side_xy) == kChunkVertices * sizeof(u64));
	const bool snapshot = c.itail == 0 && ((m_backed_up_ctx != m_env.PRIM.CTXT) || m_dirty_gs_regs);
	const s32 ofx = m_xyof.x, ofy = m_xyof.y;
	// Current offsets must also be the proved, duplicated native lanes.
	if (m_xyof.z != ofx || m_xyof.w != ofy || ofx < 0 || ofx > 65535 || ofy < 0 || ofy > 65535) return 0;
	const bool spriteQFix = prim == GS_SPRITE && !m_env.PRIM.FST;
	u32 accState = 0, scalarCulls = 0;
	GSVector4i rect;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (!s_gsStripOutlineEnabled)
	{
		// Native differential control: execute the exact previous inline body.
		if (s_gsStripOutlineObserve) ++s_gsStripOutlineStats[1];
		GSVertex* const provisional = c.vb + c.tail;
		parser(r, count, provisional, m_strip_side_xy, m_strip_side_meta, bounds, ofx, ofy);
		last0 = GSVector4i(provisional[count - 1].m[0]);
		last1 = GSVector4i(provisional[count - 1].m[1]);
		if (s_gsStripKernelObserve)
		{
			if (s_gsStripKernelMutation == 1)
				rect = Emit<prim, false, true>(c, m_vertex.xy, seed, m_strip_side_xy, m_strip_side_meta, count, accState, scalarCulls, m_fused_trace, GSFusedVertexTrace::Key(*PRIM), nullptr, s_gsStripKernelMutation, spriteQFix);
			else
				rect = Emit<prim, true, true>(c, m_vertex.xy, seed, m_strip_side_xy, m_strip_side_meta, count, accState, scalarCulls, m_fused_trace, GSFusedVertexTrace::Key(*PRIM), nullptr, s_gsStripKernelMutation, spriteQFix);
		}
		else
			rect = Emit<prim, true, false>(c, m_vertex.xy, seed, m_strip_side_xy, m_strip_side_meta, count, accState, scalarCulls, m_fused_trace, GSFusedVertexTrace::Key(*PRIM), nullptr, 0, spriteQFix);
	}
	else
#endif
	{
		const ChunkInvariants<Parser> inv{parser, bounds, ofx, ofy, seed, m_vertex.xy,
			m_strip_side_xy, m_strip_side_meta, &m_fused_trace, GSFusedVertexTrace::Key(*PRIM)
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
			, s_gsStripOutlineObserve ? s_gsStripOutlineStats : nullptr, s_gsStripKernelMutation
#endif
			, spriteQFix};
		ChunkOutput output;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsStripKernelObserve)
		{
			if (s_gsStripKernelMutation == 1)
				RunChunk<prim, false, true>(r, count, c, inv, output);
			else
				RunChunk<prim, true, true>(r, count, c, inv, output);
		}
		else
#endif
			RunChunk<prim, true, false>(r, count, c, inv, output);
		last0 = output.last0; last1 = output.last1;
		rect = output.rect; accState = output.accState; scalarCulls = output.scalarCulls;
	}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_gsStripKernelObserve)
	{
		++s_gsStripKernelStats[0]; s_gsStripKernelStats[1] += count; s_gsStripKernelStats[3] += scalarCulls;
	}
#endif
	PublishNativeMirror(c.xy_tail,count,cull,bounds,m_strip_side_xy,m_strip_side_meta);
	if (accState)
	{
		// No helper observes the environment inside the chunk. Capture it only
		// when a primitive was accepted, just as the direct path does.
		if (snapshot)
		{
			const int ctx = m_env.PRIM.CTXT;
			std::memcpy(&m_prev_env, &m_env, 88);
			std::memcpy(&m_prev_env.CTXT[ctx], &m_env.CTXT[ctx], 96);
			std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env.CTXT[ctx].offset, sizeof(m_env.CTXT[ctx].offset));
			std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env.CTXT[ctx].scissor, sizeof(m_env.CTXT[ctx].scissor));
			m_dirty_gs_regs = 0; m_backed_up_ctx = m_env.PRIM.CTXT;
		}
		temp_draw_rect = (accState == 2 ? rect : temp_draw_rect.runion(rect)).rintersect(m_context->scissor.in);
	}
	return count;
}

__forceinline void GSState::CheckCLUTValidity(u32 prim)
{
	if (m_mem.m_clut.IsInvalid() & 2)
		return;

	u32 n = NumIndicesForPrim(prim);

	for (int i = 0; i < m_used_buffers_idx; i++)
	{
		const GSDrawingEnvironment& buffered_env = BufferEnv(i);
		const GSDrawingContext& ctx = buffered_env.CTXT[buffered_env.PRIM.CTXT];
		if ((m_index_buffers[i].tail > 0 || (m_vertex_buffers[i].tail == n - 1)) && (GSLocalMemory::m_psm[ctx.TEX0.PSM].pal == 0 || !buffered_env.PRIM.TME))
		{
			const GSLocalMemory::psm_t& fpsm = GSLocalMemory::m_psm[ctx.FRAME.PSM];
			const bool frame_needed = !(ctx.TEST.ATE && ctx.TEST.ATST == 0 && ctx.TEST.AFAIL == 2) && ((ctx.FRAME.FBMSK & fpsm.fmsk) != fpsm.fmsk);
			if (frame_needed && GSLocalMemory::m_psm[m_mem.m_clut.GetCLUTCPSM()].bpp == fpsm.bpp)
			{
				const u32 startbp = fpsm.info.bn(temp_draw_rect.x, temp_draw_rect.y, ctx.FRAME.Block(), ctx.FRAME.FBW);

				// If it's a point, then we only have one coord, so the address for start and end will be the same, which is bad for the following check.
				u32 endbp = startbp;
				// otherwise calculate the end.
				if (prim != GS_POINTLIST || (m_index_buffers[i].tail > 1))
					endbp = fpsm.info.bn(temp_draw_rect.z - 1, temp_draw_rect.w - 1, ctx.FRAME.Block(), ctx.FRAME.FBW);

				m_mem.m_clut.InvalidateRange(startbp, endbp, true);
			}
		}
	}
}

template<u32 prim>
__forceinline void GSState::HandleAutoFlush()
{
	// Kind of a cheat, making the assumption that 2 consecutive fan/strip triangles won't overlap each other (*should* be safe)
	if ((m_index.tail & 1) && (prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLEFAN) && !m_texflush_flag)
		return;

	// To briefly explain what's going on here, what we are checking for is draws over a texture when the source and destination are themselves.
	// Because one page of the texture gets buffered in the Texture Cache (the PS2's one) if any of those pixels are overwritten, you still read the old data.
	// So we need to calculate if a page boundary is being crossed for the format it is in and if the same part of the texture being written and read inside the draw.
	int tex_layer = 0;
	if (IsAutoFlushDraw(prim, tex_layer))
	{
		int  n = 1;
		u32 buff[3];
		const u32 head = m_vertex.head;
		const u32 tail = m_vertex.tail;

		switch (prim)
		{
			case GS_POINTLIST:
				buff[0] = tail - 1;
				n = 1;
				break;
			case GS_LINELIST:
			case GS_LINESTRIP:
			case GS_SPRITE:
				buff[0] = tail - 1;
				n = 2;
				break;
			case GS_TRIANGLELIST:
			case GS_TRIANGLESTRIP:
				buff[0] = tail - 2;
				buff[1] = tail - 1;
				n = 3;
				break;
			case GS_TRIANGLEFAN:
				buff[0] = head;
				buff[1] = tail - 1;
				n = 3;
				break;
			case GS_INVALID:
			default:
				break;
		}

		const bool possible_mipmap = m_context->TEX1.MXL > 0 && m_context->TEX1.MMIN >= 2 && m_context->TEX1.MMIN <= 5;
		const float K = static_cast<float>(m_context->TEX1.K) / 16;
		const float powL = static_cast<float>(1 << m_context->TEX1.L);

		GSVector4i xy_coord;
		GSVector4i tex_coord;
		float vert_lod = K;
		
		// Prepare the currently processed vertex.
		xy_coord.x = (static_cast<int>(m_v.XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX)) >> 4;
		xy_coord.y = (static_cast<int>(m_v.XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY)) >> 4;
		if (PRIM->FST)
		{
			tex_coord.x = (m_v.U >> 4) >> tex_layer;
			tex_coord.y = (m_v.V >> 4) >> tex_layer;
		}
		else
		{
			const float s = std::min((m_v.ST.S / m_v.RGBAQ.Q), 1.0f);
			const float t = std::min((m_v.ST.T / m_v.RGBAQ.Q), 1.0f);

			tex_coord.x = static_cast<int>((1 << m_context->TEX0.TW) * s) >> tex_layer;
			tex_coord.y = static_cast<int>((1 << m_context->TEX0.TH) * t) >> tex_layer;

			if (possible_mipmap && !m_context->TEX1.LCM)
				vert_lod = -std::log2(std::abs(m_v.RGBAQ.Q)) * powL + K;
		}

		GSVector4i xy_rect = xy_coord.xyxy();
		GSVector4i tex_rect = tex_coord.xyxy();
		GSVector2i lod_range = GSVector2i(static_cast<int>(std::floor(vert_lod)), static_cast<int>(std::ceil(vert_lod)));

		const GSLocalMemory::psm_t tex_psm = GSLocalMemory::m_psm[m_context->TEX0.PSM];
		const GSLocalMemory::psm_t frame_psm = GSLocalMemory::m_psm[m_context->FRAME.PSM];
		// Get the rest of the rect.
		for (int i = 0; i < (n - 1); i++)
		{
			const GSVertex* v = &m_vertex.buff[buff[i]];

			xy_coord.x = (static_cast<int>(v->XYZ.X) - static_cast<int>(m_context->XYOFFSET.OFX)) >> 4;
			xy_coord.y = (static_cast<int>(v->XYZ.Y) - static_cast<int>(m_context->XYOFFSET.OFY)) >> 4;
			if (PRIM->FST)
			{
				tex_coord.x = (v->U >> 4) >> tex_layer;
				tex_coord.y = (v->V >> 4) >> tex_layer;
			}
			else
			{
				const float s = std::min((v->ST.S / v->RGBAQ.Q), 1.0f);
				const float t = std::min((v->ST.T / v->RGBAQ.Q), 1.0f);

				tex_coord.x = static_cast<int>(std::round((1 << m_context->TEX0.TW) * s)) >> tex_layer;
				tex_coord.y = static_cast<int>(std::round((1 << m_context->TEX0.TH) * t)) >> tex_layer;

				if (possible_mipmap && !m_context->TEX1.LCM)
					vert_lod = -std::log2(std::abs(v->RGBAQ.Q)) * powL + K;
			}

			xy_rect.x = std::min(xy_rect.x, xy_coord.x);
			xy_rect.z = std::max(xy_rect.z, xy_coord.x);
			xy_rect.y = std::min(xy_rect.y, xy_coord.y);
			xy_rect.w = std::max(xy_rect.w, xy_coord.y);
			tex_rect.x = std::min(tex_rect.x, tex_coord.x);
			tex_rect.z = std::max(tex_rect.z, tex_coord.x);
			tex_rect.y = std::min(tex_rect.y, tex_coord.y);
			tex_rect.w = std::max(tex_rect.w, tex_coord.y);
			lod_range.x = std::min(lod_range.x, static_cast<int>(std::floor(vert_lod)));
			lod_range.y = std::max(lod_range.y, static_cast<int>(std::ceil(vert_lod)));
		}

		// If the current prim does not use the correct mipmap layer then we don't need to flush.
		if (possible_mipmap && !(lod_range.x <= tex_layer && tex_layer <= lod_range.y))
			return;

		// If the draw was 1 line thick, make it larger as rects are exclusive of ends.
		if (xy_rect.x == xy_rect.z)
			xy_rect += GSVector4i::cxpr(0, 0, 1, 0);
		if (xy_rect.y == xy_rect.w)
			xy_rect += GSVector4i::cxpr(0, 0, 0, 1);
		if (tex_rect.x == tex_rect.z)
			tex_rect += GSVector4i::cxpr(0, 0, 1, 0);
		if (tex_rect.y == tex_rect.w)
			tex_rect += GSVector4i::cxpr(0, 0, 0, 1);

		// If the current prim fails the scissor test then we don't need to flush.
		if (xy_rect.rintersect(m_context->scissor.in).rempty())
			return;

		// Get the last texture position from the last draw.
		const GSVertex* v = &m_vertex.buff[m_index.buff[m_index.tail - 1]];

		if (PRIM->FST)
		{
			tex_coord.x = (v->U >> 4) >> tex_layer;
			tex_coord.y = (v->V >> 4) >> tex_layer;
		}
		else
		{
			const float s = std::min((v->ST.S / v->RGBAQ.Q), 1.0f);
			const float t = std::min((v->ST.T / v->RGBAQ.Q), 1.0f);

			tex_coord.x = static_cast<int>(std::round((1 << m_context->TEX0.TW) * s)) >> tex_layer;
			tex_coord.y = static_cast<int>(std::round((1 << m_context->TEX0.TH) * t)) >> tex_layer;
		}

		const int clamp_minu = m_context->CLAMP.MINU >> tex_layer;
		const int clamp_maxu = m_context->CLAMP.MAXU >> tex_layer;
		const int clamp_minv = m_context->CLAMP.MINV >> tex_layer;
		const int clamp_maxv = m_context->CLAMP.MAXV >> tex_layer;

		switch (m_context->CLAMP.WMS)
		{
			case CLAMP_REGION_CLAMP:
				tex_rect.x = std::max(tex_rect.x, clamp_minu);
				tex_rect.z = std::max(tex_rect.z, clamp_minu);
				tex_coord.x = std::max(tex_coord.x, clamp_minu);
				tex_rect.x = std::min(tex_rect.x, clamp_maxu);
				tex_rect.z = std::min(tex_rect.z, clamp_maxu);
				tex_coord.x = std::min(tex_coord.x, clamp_maxu);
				break;

			case CLAMP_REGION_REPEAT:
				tex_rect.x = std::max(tex_rect.x, clamp_maxu);
				tex_rect.z = std::max(tex_rect.z, clamp_maxu);
				tex_coord.x = std::max(tex_coord.x, clamp_maxu);
				tex_rect.x = std::min(tex_rect.x, (clamp_maxu | clamp_minu));
				tex_rect.z = std::min(tex_rect.z, (clamp_maxu | clamp_minu));
				tex_coord.x = std::min(tex_coord.x, (clamp_maxu | clamp_minu));
				break;
			default:
				break;
		}

		switch (m_context->CLAMP.WMT)
		{
			case CLAMP_REGION_CLAMP:
				tex_rect.y = std::max(tex_rect.y, clamp_minv);
				tex_rect.w = std::max(tex_rect.w, clamp_minv);
				tex_coord.y = std::max(tex_coord.y, clamp_minv);
				tex_rect.y = std::min(tex_rect.y, clamp_maxv);
				tex_rect.w = std::min(tex_rect.w, clamp_maxv);
				tex_coord.y = std::min(tex_coord.y, clamp_maxv);
				break;
			case CLAMP_REGION_REPEAT:
				tex_rect.y = std::max(tex_rect.y, clamp_maxv);
				tex_rect.w = std::max(tex_rect.w, clamp_maxv);
				tex_coord.y = std::max(tex_coord.y, clamp_maxv);
				tex_rect.y = std::min(tex_rect.y, (clamp_maxv | clamp_minv));
				tex_rect.w = std::min(tex_rect.w, (clamp_maxv | clamp_minv));
				tex_coord.y = std::min(tex_coord.y, (clamp_maxv | clamp_minv));
				break;
			default:
				break;
		}

		// Nothing being drawn intersect with the new texture, so no point in checking further.
		if (tex_psm.depth == frame_psm.depth && tex_rect.rintersect(temp_draw_rect).rempty())
			return;
		else if (m_texflush_flag)
		{
			Flush(GSFlushReason::AUTOFLUSH);
			return;
		}

		const int tex_page_mask_x = ~(tex_psm.pgs.x - 1);
		const int tex_page_mask_y = ~(tex_psm.pgs.y - 1);
		const GSVector4i tex_page_mask = { tex_page_mask_x, tex_page_mask_y, tex_page_mask_x, tex_page_mask_y };
		const GSVector4i last_tex_page = tex_coord.xyxy() & tex_page_mask;
		const GSVector4i tex_page = tex_rect.xyxy() & tex_page_mask;

		// Crossed page since last draw end
		if (!tex_page.eq(last_tex_page))
		{
			// Make sure the format matches, otherwise the coordinates aren't gonna match, so the draws won't intersect.
			if (tex_psm.bpp == frame_psm.bpp && (m_context->FRAME.FBW == m_context->TEX0.TBW))
			{
				const GSVector2i offset = GSVector2i(m_context->XYOFFSET.OFX, m_context->XYOFFSET.OFY);
				const GSVector4i scissor = m_context->scissor.in;
				GSVector4i old_draw_rect = GSVector4i::zero();
				int current_draw_end = m_index.tail;

				while (current_draw_end >= n)
				{
					for (int i = current_draw_end - 1; i >= current_draw_end - n; i--)
					{
						const GSVertex* v = &m_vertex.buff[m_index.buff[i]];

						if (prim == GS_SPRITE && (i & 1))
						{
							tex_coord.x = ((static_cast<int>(v->XYZ.X) - offset.x) >> 4) - 1;
							tex_coord.y = ((static_cast<int>(v->XYZ.Y) - offset.y) >> 4) - 1;
						}
						else
						{
							tex_coord.x = (static_cast<int>(v->XYZ.X) - offset.x) >> 4;
							tex_coord.y = (static_cast<int>(v->XYZ.Y) - offset.y) >> 4;
						}

						if (tex_psm.depth != frame_psm.depth)
						{
							tex_coord.x ^= (frame_psm.pgs.x / 2);
							tex_coord.y ^= (frame_psm.pgs.y / 2);
						}

						if (prim == GS_SPRITE && (i & 1))
						{
							tex_coord.x += 1;
							tex_coord.y += 1;
						}

						if (i == (current_draw_end - 1))
						{
							old_draw_rect = tex_coord.xyxy();
						}
						else
						{
							old_draw_rect.x = std::min(old_draw_rect.x, tex_coord.x);
							old_draw_rect.z = std::max(old_draw_rect.z, tex_coord.x);
							old_draw_rect.y = std::min(old_draw_rect.y, tex_coord.y);
							old_draw_rect.w = std::max(old_draw_rect.w, tex_coord.y);
						}
					}

					if (old_draw_rect.x == old_draw_rect.z)
						old_draw_rect += GSVector4i::cxpr(0, 0, 1, 0);
					if (old_draw_rect.y == old_draw_rect.w)
						old_draw_rect += GSVector4i::cxpr(0, 0, 0, 1);

					old_draw_rect = tex_rect.rintersect(old_draw_rect);
					if (!old_draw_rect.rintersect(scissor).rempty())
					{
						Flush(GSFlushReason::AUTOFLUSH);
						return;
					}

					current_draw_end -= n;
				}
			}
			else // Storage of the TEX and FRAME/Z is different, so uhh, just fall back to flushing each page. It's slower, sorry.
			{
				const int frame_width = (m_context->FRAME.FBW * 64) / frame_psm.pgs.x;
				const int tex_width = (m_context->TEX0.TBW * 64) / tex_psm.pgs.x;
				if ((frame_width == tex_width) || ((tex_rect.w / tex_psm.pgs.y) <= 1 && frame_width >= tex_width))
				{
					tex_rect += GSVector4i(0, 0, tex_psm.pgs.x - 1, tex_psm.pgs.y - 1); // round up to the next page as we will be comparing by page.
					//We know we've changed page, so let's set the dimension to cover the page they're in (for different pixel orders)
					tex_rect &= tex_page_mask;
					tex_rect = GSVector4i(tex_rect.x / tex_psm.pgs.x, tex_rect.y / tex_psm.pgs.y, tex_rect.z / tex_psm.pgs.x, tex_rect.w / tex_psm.pgs.y);
					
					const int frame_page_mask_x = ~(frame_psm.pgs.x - 1);
					const int frame_page_mask_y = ~(frame_psm.pgs.y - 1);
					const GSVector4i frame_page_mask = { frame_page_mask_x, frame_page_mask_y, frame_page_mask_x, frame_page_mask_y };
					GSVector4i area_out = temp_draw_rect;
					area_out += GSVector4i(0, 0, frame_psm.pgs.x - 1, frame_psm.pgs.y - 1); // round up to the next page as we will be comparing by page.
					area_out &= frame_page_mask;
					area_out = GSVector4i(area_out.x / frame_psm.pgs.x, area_out.y / frame_psm.pgs.y, area_out.z / frame_psm.pgs.x, area_out.w / frame_psm.pgs.y);

					if (!area_out.rintersect(tex_rect).rempty())
						Flush(GSFlushReason::AUTOFLUSH);
				}
				else // Formats are too different so just flush it.
					Flush(GSFlushReason::AUTOFLUSH);
			}
		}
	}
}

template <u32 prim, bool auto_flush>
__forceinline void GSState::VertexKick(u32 skip)
{
	constexpr u32 n = NumIndicesForPrim(prim);
	constexpr int primclass = GSUtil::GetPrimClass(prim);
	static_assert(n > 0);

	pxAssert(m_vertex.tail < m_vertex.maxcount + 3);

	if constexpr (prim == GS_INVALID)
	{
		m_vertex.tail = m_vertex.head;
		return;
	}

	if (auto_flush && skip == 0 && m_index.tail > 0 && ((m_vertex.tail + 1) - m_vertex.head) >= n)
	{
		HandleAutoFlush<prim>();
	}

	u32 head = m_vertex.head;
	u32 tail = m_vertex.tail;
	u32 next = m_vertex.next;
	u32 xy_tail = m_vertex.xy_tail;

	// This hack is disabled by default. Check its cheap global selector before touching the
	// renderer state, drawing context, and PSM table on every submitted vertex.
	const GSLimit24BitDepth limit_24bit_depth = GSConfig.UserHacks_Limit24BitDepth;
	if (limit_24bit_depth != GSLimit24BitDepth::Disabled && GSIsHardwareRenderer() &&
		GSLocalMemory::m_psm[m_context->ZBUF.PSM].bpp == 32)
	{
		if (limit_24bit_depth == GSLimit24BitDepth::PrioritizeUpper)
			m_v.XYZ.Z = ((m_v.XYZ.Z >> 8) & ~0xFF) | (m_v.XYZ.Z & 0xFF);
		else if (limit_24bit_depth == GSLimit24BitDepth::PrioritizeLower)
			m_v.XYZ.Z &= 0x00FFFFFF;
	}

	// callers should write XYZUVF to m_v.m[1] in one piece to have this load store-forwarded, either by the cpu or the compiler when this function is inlined

	const GSVector4i new_v0(m_v.m[0]);
	const GSVector4i new_v1(m_v.m[1]);

	GSVector4i* RESTRICT tailptr = (GSVector4i*)&m_vertex.buff[tail];

	tailptr[0] = new_v0;
	tailptr[1] = new_v1;

	// We maintain the X/Y coordinates for the last 4 vertices, as well as the head for triangle fans, so we can compute
	// the min/max, and cull degenerate triangles, which saves draws in some cases. Why 4? Mod 4 is cheaper than Mod 3.
	// The 2.8 rectangle culler expects all four lanes in GS fixed-point units:
	// <X, Y, X, Y>. Mixing pixel coordinates into Z/W shrinks the upper bounds
	// by 16 and incorrectly rejects almost every primitive. (AI-assisted)
	const GSVector4i xy = new_v1.upl16().xyxy().sub32(m_xyof);
	m_vertex.xy[xy_tail & 3] = xy;
    const u32 raw_xy=new_v1.U32[0];
    const bool native_mirror_ready=RecordNativeMirror<prim>(xy_tail&3,raw_xy&65535u,raw_xy>>16);

	// Backup head for triangle fans so we can read it later, otherwise it'll get lost after the 4th vertex.
	if (prim == GS_TRIANGLEFAN && tail == head)
		m_vertex.xyhead = xy;

	m_vertex.tail = ++tail;
	m_vertex.xy_tail = ++xy_tail;

	const u32 m = tail - head;

	if (m < n)
		return;


	// Skip draws when scissor is out of range (i.e. bottom-right is less than top-left), since everything will get clipped.
	skip |= static_cast<u32>(m_scissor_invalid);

	GSVector4i bbox;
    bool native_mirror_handled=false;
    if(skip==0&&native_mirror_ready)
    {
        u32 native_reject=0;
        native_mirror_handled=TryNativeMirror(xy_tail,native_reject);
        if(native_mirror_handled)skip|=native_reject;
    }
	if (skip == 0)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsStripKernelObserve) ++s_gsStripKernelStats[2];
#endif
		const GSVector4i v0 = m_vertex.xy[(xy_tail - 1) & 3];
		const GSVector4i v1 = m_vertex.xy[(xy_tail - 2) & 3];
		const GSVector4i v2 = (prim == GS_TRIANGLEFAN) ? m_vertex.xyhead : m_vertex.xy[(xy_tail - 3) & 3];

		if constexpr (n == 1)
		{
			bbox = v0;
		}
		else if constexpr (n == 2)
		{
			bbox = v0.runion(v1);
		}
		else if constexpr (n == 3)
		{
			bbox = v0.runion(v1).runion(v2);
		}

		if constexpr (primclass == GS_TRIANGLE_CLASS || primclass == GS_SPRITE_CLASS)
		{
			if (m_nativeres)
			{
				// For triangles and sprites at native res take the interior pixel centers.
				const GSVector4i interior = (bbox + GSVector4i(0xF, 0xF, -1, -1)) & GSVector4i(~0xF);
				bbox = interior + GSVector4i(0, 0, 1, 1); // +1 to bottom/right so empty test works correctly.
			}
			else
			{
				// Keep the shipped accepted-primitive rectangle; the phase grid only
				// rejects primitives that span no device sample, as in upstream.
				skip |= GSVertexKernels::CullGridEmpty<primclass>(bbox, m_cull_grid,
					PRIM->AA1 && IsCoverageAlphaSupported());
				// For upscaling, remove bottom/right subtexels.
				bbox -= ((bbox & GSVector4i(0xF)) == GSVector4i(0)) & GSVector4i(0, 0, 1, 1);
			}

			// For AA1 triangles and lines, expand the bounds by 1 pixel on all sides.
			// Note: redundant check for the AA1 flag to avoid calling a function if not needed.
			if (PRIM->AA1 && IsCoverageAlphaSupported())
			{
				bbox += GSVector4i(-0x10, -0x10, 0x10, 0x10);
			}
		}

        if(!native_mirror_handled)
        {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[2];
#endif
		    skip |= static_cast<u32>(GSVertexIsRejected<static_cast<GS_PRIM_CLASS>(primclass)>(
			    bbox,m_context->scissor.cull,v0,v1,v2));
        }
	}

	if (skip != 0)
	{
		switch (prim)
		{
			case GS_POINTLIST:
			case GS_LINELIST:
			case GS_TRIANGLELIST:
			case GS_SPRITE:
				m_vertex.tail = head; // no need to check or grow the buffer length
				break;
			case GS_LINESTRIP:
			case GS_TRIANGLESTRIP:
				m_vertex.head = head + 1;
				[[fallthrough]];
			case GS_TRIANGLEFAN:
				if (tail >= m_vertex.maxcount)
					GrowVertexBuffer(); // in case too many vertices were skipped
				break;
			default:
				ASSUME(0);
		}

		return;
	}

	if (tail >= m_vertex.maxcount)
		GrowVertexBuffer();

	if (m_index.tail == 0 && ((m_backed_up_ctx != m_env.PRIM.CTXT) || m_dirty_gs_regs))
	{
		const int ctx = m_env.PRIM.CTXT;
		std::memcpy(&m_prev_env, &m_env, 88);
		std::memcpy(&m_prev_env.CTXT[ctx], &m_env.CTXT[ctx], 96);
		std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env.CTXT[ctx].offset, sizeof(m_env.CTXT[ctx].offset));
		std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env.CTXT[ctx].scissor, sizeof(m_env.CTXT[ctx].scissor));
		m_dirty_gs_regs = 0;
		m_backed_up_ctx = m_env.PRIM.CTXT;
	}

	u16* RESTRICT buff = &m_index.buff[m_index.tail];

	switch (prim)
	{
		case GS_POINTLIST:
			buff[0] = static_cast<u16>(head + 0);
			m_vertex.head = head + 1;
			m_vertex.next = head + 1;
			m_index.tail += 1;
			break;
		case GS_LINELIST:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			m_vertex.head = head + 2;
			m_vertex.next = head + 2;
			m_index.tail += 2;
			break;
		case GS_LINESTRIP:
			if (next < head)
			{
				m_vertex.buff[next + 0] = m_vertex.buff[head + 0];
				m_vertex.buff[next + 1] = m_vertex.buff[head + 1];
				head = next;
				m_vertex.tail = next + 2;
			}
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			m_vertex.head = head + 1;
			m_vertex.next = head + 2;
			m_index.tail += 2;
			break;
		case GS_TRIANGLELIST:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			buff[2] = static_cast<u16>(head + 2);
			m_vertex.head = head + 3;
			m_vertex.next = head + 3;
			m_index.tail += 3;
			break;
		case GS_TRIANGLESTRIP:
			if (next < head)
			{
				m_vertex.buff[next + 0] = m_vertex.buff[head + 0];
				m_vertex.buff[next + 1] = m_vertex.buff[head + 1];
				m_vertex.buff[next + 2] = m_vertex.buff[head + 2];
#if defined(ARCH_ARM64)
				m_fused_trace.Rewind(next);
#endif
				head = next;
				m_vertex.tail = next + 3;
			}
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			buff[2] = static_cast<u16>(head + 2);
			m_vertex.head = head + 1;
			m_vertex.next = head + 3;
			m_index.tail += 3;
			break;
		case GS_TRIANGLEFAN:
			// TODO: remove gaps, next == head && head < tail - 3 || next > head && next < tail - 2 (very rare)
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(tail - 2);
			buff[2] = static_cast<u16>(tail - 1);
			m_vertex.next = tail;
			m_index.tail += 3;
			break;
		case GS_SPRITE:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);

			// Update the first vert's Q for ease of doing Autoflush
			if (!m_env.PRIM.FST)
				m_vertex.buff[buff[0]].RGBAQ.Q = m_vertex.buff[buff[1]].RGBAQ.Q;

			m_vertex.head = head + 2;
			m_vertex.next = head + 2;
			m_index.tail += 2;
			break;
		default:
			ASSUME(0);
	}

#if defined(ARCH_ARM64)
	if constexpr (prim == GS_TRIANGLELIST || prim == GS_TRIANGLESTRIP)
		m_fused_trace.Triangle(m_vertex.buff, head, m_index.tail, GSFusedVertexTrace::Key(*PRIM));
	else
		m_fused_trace.Invalidate();
#endif

	// Update the current draw rectangle using exclusive pixel endpoints.
	const GSVector4i draw_rect = bbox.sra32<4>() + GSVector4i(0, 0, 1, 1);
	if (m_index.tail != n)
		temp_draw_rect = temp_draw_rect.runion(draw_rect);
	else
		temp_draw_rect = draw_rect;
	temp_draw_rect = temp_draw_rect.rintersect(m_context->scissor.in);

	constexpr u32 max_vertices = MaxVerticesForPrim(prim);
	if (max_vertices != 0 && m_vertex.tail >= max_vertices)
		Flush(VERTEXCOUNT);
}

// Resolve the existing depth policy once per fused batch. Context and config
// are stable across the only internal flush (which restores the current context).
__forceinline GSLimit24BitDepth GSState::GetDepthClampMode() const
{
	const GSLimit24BitDepth mode = GSConfig.UserHacks_Limit24BitDepth;
	if (mode != GSLimit24BitDepth::Disabled && GSIsHardwareRenderer() &&
		GSLocalMemory::m_psm[m_context->ZBUF.PSM].bpp == 32)
		return mode;
	return GSLimit24BitDepth::Disabled;
}

// Keep the staged VertexKick above as the independent reference. This path
// changes vertex transport and cursor ownership, retaining local cull equations.
template <u32 prim>
__forceinline void GSState::VertexKickDirect(u32 skip, const GSVector4i& new_v0, const GSVector4i& new_v1, VertexKickCursor& c)
{
	constexpr u32 n = NumIndicesForPrim(prim);
	constexpr int primclass = GSUtil::GetPrimClass(prim);
	static_assert(n > 0);

	pxAssert(c.tail < c.maxcount + 3);

	if constexpr (prim == GS_INVALID)
	{
		c.tail = c.head;
		return;
	}

	u32 head = c.head;
	u32 tail = c.tail;
	u32 next = c.next;
	u32 xy_tail = c.xy_tail;

	GSVector4i* RESTRICT tailptr = (GSVector4i*)&c.vb[tail];

	tailptr[0] = new_v0;
	tailptr[1] = new_v1;

	// We maintain the X/Y coordinates for the last 4 vertices, as well as the head for triangle fans, so we can compute
	// the min/max, and cull degenerate triangles, which saves draws in some cases. Why 4? Mod 4 is cheaper than Mod 3.
	// The 2.8 rectangle culler expects all four lanes in GS fixed-point units:
	// <X, Y, X, Y>. Mixing pixel coordinates into Z/W shrinks the upper bounds
	// by 16 and incorrectly rejects almost every primitive. (AI-assisted)
	const GSVector4i xy = new_v1.upl16().xyxy().sub32(m_xyof);
	m_vertex.xy[xy_tail & 3] = xy;
    const u32 raw_xy=new_v1.U32[0];
    const bool native_mirror_ready=RecordNativeMirror<prim>(xy_tail&3,raw_xy&65535u,raw_xy>>16);

	// Backup head for triangle fans so we can read it later, otherwise it'll get lost after the 4th vertex.
	if (prim == GS_TRIANGLEFAN && tail == head)
		m_vertex.xyhead = xy;

	c.tail = ++tail;
	c.xy_tail = ++xy_tail;

	const u32 m = tail - head;

	if (m < n)
		return;


	// Skip draws when scissor is out of range (i.e. bottom-right is less than top-left), since everything will get clipped.
	skip |= static_cast<u32>(m_scissor_invalid);

	GSVector4i bbox;
    bool native_mirror_handled=false;
    if(skip==0&&native_mirror_ready)
    {
        u32 native_reject=0;
        native_mirror_handled=TryNativeMirror(xy_tail,native_reject);
        if(native_mirror_handled)skip|=native_reject;
    }
	if (skip == 0)
	{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsStripKernelObserve) ++s_gsStripKernelStats[2];
#endif
		const GSVector4i v0 = m_vertex.xy[(xy_tail - 1) & 3];
		const GSVector4i v1 = m_vertex.xy[(xy_tail - 2) & 3];
		const GSVector4i v2 = (prim == GS_TRIANGLEFAN) ? m_vertex.xyhead : m_vertex.xy[(xy_tail - 3) & 3];

		if constexpr (n == 1)
		{
			bbox = v0;
		}
		else if constexpr (n == 2)
		{
			bbox = v0.runion(v1);
		}
		else if constexpr (n == 3)
		{
			bbox = v0.runion(v1).runion(v2);
		}

		if constexpr (primclass == GS_TRIANGLE_CLASS || primclass == GS_SPRITE_CLASS)
		{
			if (m_nativeres)
			{
				// For triangles and sprites at native res take the interior pixel centers.
				const GSVector4i interior = (bbox + GSVector4i(0xF, 0xF, -1, -1)) & GSVector4i(~0xF);
				bbox = interior + GSVector4i(0, 0, 1, 1); // +1 to bottom/right so empty test works correctly.
			}
			else
			{
				// Keep the shipped accepted-primitive rectangle; the phase grid only
				// rejects primitives that span no device sample, as in upstream.
				skip |= GSVertexKernels::CullGridEmpty<primclass>(bbox, m_cull_grid,
					PRIM->AA1 && IsCoverageAlphaSupported());
				// For upscaling, remove bottom/right subtexels.
				bbox -= ((bbox & GSVector4i(0xF)) == GSVector4i(0)) & GSVector4i(0, 0, 1, 1);
			}

			// For AA1 triangles and lines, expand the bounds by 1 pixel on all sides.
			// Note: redundant check for the AA1 flag to avoid calling a function if not needed.
			if (PRIM->AA1 && IsCoverageAlphaSupported())
			{
				bbox += GSVector4i(-0x10, -0x10, 0x10, 0x10);
			}
		}

        if(!native_mirror_handled)
        {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(s_gsNativeMirrorObserve)++s_gsNativeMirrorStats[2];
#endif
		    skip |= static_cast<u32>(GSVertexIsRejected<static_cast<GS_PRIM_CLASS>(primclass)>(
			    bbox,m_context->scissor.cull,v0,v1,v2));
        }
	}

	if (skip != 0)
	{
		switch (prim)
		{
			case GS_POINTLIST:
			case GS_LINELIST:
			case GS_TRIANGLELIST:
			case GS_SPRITE:
				c.tail = head; // no need to check or grow the buffer length
				break;
			case GS_LINESTRIP:
			case GS_TRIANGLESTRIP:
				c.head = head + 1;
				[[fallthrough]];
			case GS_TRIANGLEFAN:
				if (tail >= c.maxcount)
					{ // in case too many vertices were skipped
						c.Store(*this);
						GrowVertexBuffer();
						c.Load(*this);
					}
				break;
			default:
				ASSUME(0);
		}

		return;
	}

	if (tail >= c.maxcount)
		{
			c.Store(*this);
			GrowVertexBuffer();
			c.Load(*this);
		}

	if (c.itail == 0 && ((m_backed_up_ctx != m_env.PRIM.CTXT) || m_dirty_gs_regs))
	{
		const int ctx = m_env.PRIM.CTXT;
		std::memcpy(&m_prev_env, &m_env, 88);
		std::memcpy(&m_prev_env.CTXT[ctx], &m_env.CTXT[ctx], 96);
		std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env.CTXT[ctx].offset, sizeof(m_env.CTXT[ctx].offset));
		std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env.CTXT[ctx].scissor, sizeof(m_env.CTXT[ctx].scissor));
		m_dirty_gs_regs = 0;
		m_backed_up_ctx = m_env.PRIM.CTXT;
	}

	u16* RESTRICT buff = &c.ib[c.itail];

	switch (prim)
	{
		case GS_POINTLIST:
			buff[0] = static_cast<u16>(head + 0);
			c.head = head + 1;
			c.next = head + 1;
			c.itail += 1;
			break;
		case GS_LINELIST:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			c.head = head + 2;
			c.next = head + 2;
			c.itail += 2;
			break;
		case GS_LINESTRIP:
			if (next < head)
			{
				c.vb[next + 0] = c.vb[head + 0];
				c.vb[next + 1] = c.vb[head + 1];
				head = next;
				c.tail = next + 2;
			}
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			c.head = head + 1;
			c.next = head + 2;
			c.itail += 2;
			break;
		case GS_TRIANGLELIST:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			buff[2] = static_cast<u16>(head + 2);
			c.head = head + 3;
			c.next = head + 3;
			c.itail += 3;
			break;
		case GS_TRIANGLESTRIP:
			if (next < head)
			{
				c.vb[next + 0] = c.vb[head + 0];
				c.vb[next + 1] = c.vb[head + 1];
				c.vb[next + 2] = c.vb[head + 2];
#if defined(ARCH_ARM64)
				m_fused_trace.Rewind(next);
#endif
				head = next;
				c.tail = next + 3;
			}
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);
			buff[2] = static_cast<u16>(head + 2);
			c.head = head + 1;
			c.next = head + 3;
			c.itail += 3;
			break;
		case GS_TRIANGLEFAN:
			// TODO: remove gaps, next == head && head < tail - 3 || next > head && next < tail - 2 (very rare)
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(tail - 2);
			buff[2] = static_cast<u16>(tail - 1);
			c.next = tail;
			c.itail += 3;
			break;
		case GS_SPRITE:
			buff[0] = static_cast<u16>(head + 0);
			buff[1] = static_cast<u16>(head + 1);

			// Update the first vert's Q for ease of doing Autoflush
			if (!m_env.PRIM.FST)
				c.vb[buff[0]].RGBAQ.Q = c.vb[buff[1]].RGBAQ.Q;

			c.head = head + 2;
			c.next = head + 2;
			c.itail += 2;
			break;
		default:
			ASSUME(0);
	}

#if defined(ARCH_ARM64)
	if constexpr (prim == GS_TRIANGLELIST || prim == GS_TRIANGLESTRIP)
		m_fused_trace.Triangle(c.vb, head, c.itail, GSFusedVertexTrace::Key(*PRIM));
	else
		m_fused_trace.Invalidate();
#endif

	// Update the current draw rectangle using exclusive pixel endpoints.
	const GSVector4i draw_rect = bbox.sra32<4>() + GSVector4i(0, 0, 1, 1);
	if (c.itail != n)
		temp_draw_rect = temp_draw_rect.runion(draw_rect);
	else
		temp_draw_rect = draw_rect;
	temp_draw_rect = temp_draw_rect.rintersect(m_context->scissor.in);

	constexpr u32 max_vertices = MaxVerticesForPrim(prim);
	if (max_vertices != 0 && c.tail >= max_vertices)
	{
		// The renderer reads current m_v (including UV) during Draw. Publish the
		// incoming vertex before a real flush, not only at the end of the batch.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (!(s_gsStripKernelEnabled && s_gsStripKernelMutation == 2))
#endif
		{
		m_v.m[0] = new_v0;
		m_v.m[1] = new_v1;
		}
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsPackedBatchObserve) ++s_gsPackedBatchStats[2];
#endif
		c.Store(*this);
		Flush(VERTEXCOUNT);
		c.Load(*this);
	}
}

// New layouts replace scalar descriptor replay, so dirty prefixes must retain
// its exact check/alpha/ADC order. The existing two triples stay unchanged.
template <u32 prim, GSCarryingVertex::Layout layout, bool auto_flush>
void GSState::GIFPackedRegHandlerCarrying(const GIFPackedReg* RESTRICT r, u32 size)
{
	using namespace GSCarryingVertex;
	const GIFPackedLayout off = m_packed_layout;
	pxAssert(size > 0 && off.stride > 0 && size % off.stride == 0);
	const u32 count = size / off.stride;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
	if (s_gsCarryingLayoutsObserve)
	{
		++s_gsCarryingLayoutsStats[0]; s_gsCarryingLayoutsStats[1] += count;
	}
#endif
	const auto latch = [&](const GIFPackedReg* record) {
		if constexpr (LatchesQ(layout))
		{
			const u32 q = NormalizeQ(record[off.off_a].U32[2]);
			std::memcpy(&m_q, &q, sizeof(q));
		}
	};
	const auto replay = [&](u32 descriptor, const GIFPackedReg* value) {
		(this->*m_fpGIFPackedRegHandlers[descriptor])(value);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
		if (s_gsCarryingLayoutsObserve) ++s_gsCarryingLayoutsStats[3];
#endif
	};
	u32 done = 0;
	while (done < count && (GSConfig.UserHacks_DrawBuffering ? m_dirty_gs_regs != 0 : DrawChangePending()))
	{
		const GIFPackedReg* record = r + done * off.stride;
		constexpr u32 first = HasUV(layout) ? GIF_REG_UV : (layout == Layout::RGBAPair || layout == Layout::RGBAPairXYZF2) ? GIF_REG_RGBA : GIF_REG_STQ;
		replay(first, record + off.off_a);
		if constexpr (HasRGBA(layout)) replay(GIF_REG_RGBA, record + off.off_rgba);
		replay(XYZF(layout) ? GIF_REG_XYZF2 : GIF_REG_XYZ2, record + off.off_xyz);
		++done;
		if (!GSConfig.UserHacks_DrawBuffering && !record[off.off_xyz].XYZ2.Skip())
			break;
	}
	if constexpr (HasUV(layout))
		if (GSConfig.UserHacks_ForceEvenSpritePosition) m_isPackedUV_HackFlag = true;
	if (done < count)
	{
        if constexpr(prim==GS_TRIANGLESTRIP || prim==GS_TRIANGLELIST || prim==GS_SPRITE)
        {
            if((auto_flush || !m_nativeres) && count-done>=GSVertexKickKernel::kMinKernelVertices && AllScaleKickApplies<prim>())
            {
                KickPackedAllScale<prim,KernelLayout(layout),auto_flush>(r+done*off.stride,count-done);
                latch(r+(count-1)*off.stride);
                return;
            }
        }
		const Consts constants;
		if constexpr (auto_flush)
		{
			for (; done < count; ++done)
			{
				const GIFPackedReg* record = r + done * off.stride;
				u64 uvfog; std::memcpy(&uvfog, &m_v.UV, sizeof(uvfog));
				u32 q; std::memcpy(&q, &m_q, sizeof(q));
				const GSVector4i carry = MakeCarry(layout, GSVector4i(m_v.m[0]), q);
				GSVector4i m0, m1; Parse<layout>(record, off, uvfog, carry, constants, m0, m1);
				latch(record); m_v.m[0] = m0; m_v.m[1] = m1;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
				if (s_gsCarryingLayoutsObserve) ++s_gsCarryingStagedVertices;
#endif
				// VertexKick applies depth policy and observes incoming m_v for autoflush.
				VertexKick<prim, true>(record[off.off_xyz].XYZ2.Skip());
			}
		}
		else
		{
			u64 uvfog; std::memcpy(&uvfog, &m_v.UV, sizeof(uvfog));
			u32 q; std::memcpy(&q, &m_q, sizeof(q));
			const GSVector4i carry = MakeCarry(layout, GSVector4i(m_v.m[0]), q);
			const GSLimit24BitDepth depth = GetDepthClampMode();
			VertexKickCursor c; c.Load(*this);
			GSVector4i m0, m1;
			while (done < count)
			{
				const GIFPackedReg* record = r + done * off.stride;
#if defined(ARCH_ARM64)
				if constexpr (prim == GS_TRIANGLESTRIP || prim == GS_SPRITE)
				{
					const BatchParser<layout> parser{off, uvfog, carry, constants, depth};
					const u32 consumed = KickPackedStripChunkParsed<prim>(record, count - done, c, parser, m0, m1);
					if (consumed)
					{
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
						if (s_gsCarryingLayoutsObserve) s_gsCarryingLayoutsStats[2] += consumed;
#endif
						done += consumed;
						continue;
					}
				}
#endif
				Parse<layout>(record, off, uvfog, carry, constants, m0, m1);
				ClampDepth(m1, depth);
				// Helper-free chunks defer the latch store, but a real Flush
				// must observe the same current Q as scalar descriptor replay.
				if (c.tail + 1 >= MaxVerticesForPrim(prim)) latch(record);
				VertexKickDirect<prim>(record[off.off_xyz].XYZ2.Skip(), m0, m1, c);
				++done;
			}
			c.Store(*this); m_v.m[0] = m0; m_v.m[1] = m1;
		}
	}
	latch(r + (count - 1) * off.stride);
}

/// Checks if region repeat is used (applying it does something to at least one of the values in min...max)
/// Also calculates the real min and max values seen after applying the region repeat to all values in min...max
static bool UsesRegionRepeat(int fix, int msk, int min, int max, int* min_out, int* max_out)
{
	if ((min < 0) != (max < 0))
	{
		// Algorithm doesn't work properly if bits overflow when incrementing (happens on the -1 → 0 crossing)
		// Conveniently, crossing zero guarantees you use the full range
		*min_out = fix;
		*max_out = (fix | msk) + 1;
		return true;
	}

	const int cleared_bits = ~msk & ~fix; // Bits that are always cleared by applying msk and fix
	const int set_bits = fix; // Bits that are always set by applying msk and fix
	unsigned long msb;
	int variable_bits = min ^ max;
	if (_BitScanReverse(&msb, variable_bits))
		variable_bits |= (1 << msb) - 1; // Fill in all lower bits

	const int always_set = min & ~variable_bits;   // Bits that are set in every value in min...max
	const int sometimes_set = min | variable_bits; // Bits that are set in at least one value in min...max

	const bool sets_bits = (set_bits | always_set) != always_set; // At least one bit in min...max is set by applying msk and fix
	const bool clears_bits = (cleared_bits & sometimes_set) != 0; // At least one bit in min...max is cleared by applying msk and fix

	const int overwritten_variable_bits = (cleared_bits | set_bits) & variable_bits;
	// A variable bit that's `0` in `min` will at some point switch to a `1` (because it's variable)
	// When it does, all bits below it will switch to a `0` (that's how incrementing works)
	// If the 0 to 1 switch is reflected in the final output (not masked and not replaced by a fixed value),
	// the final value would be larger than the previous.  Otherwise, the final value will be less.
	// The true minimum value is `min` with all bits below the most significant replaced variable `0` bit cleared
	const int min_overwritten_variable_zeros = ~min & overwritten_variable_bits;
	if (_BitScanReverse(&msb, min_overwritten_variable_zeros))
		min &= (~0u << msb);
	// Similar thing for max, but the first masked `1` bit
	const int max_overwritten_variable_ones = max & overwritten_variable_bits;
	if (_BitScanReverse(&msb, max_overwritten_variable_ones))
		max |= (1 << msb) - 1;

	*min_out = (msk & min) | fix;
	*max_out = ((msk & max) | fix) + 1;

	return sets_bits || clears_bits;
}

GSState::TextureMinMaxResult GSState::GetTextureMinMax(GIFRegTEX0 TEX0, GIFRegCLAMP CLAMP, bool linear, bool clamp_to_tsize)
{
	// TODO: some of the +1s can be removed if linear == false

	const int tw = TEX0.TW;
	const int th = TEX0.TH;

	const int w = 1 << tw;
	const int h = 1 << th;
	const int tw_mask = (1 << tw) - 1;
	const int th_mask = (1 << th) - 1;

	GSVector4i tr(0, 0, w, h);

	const int wms = CLAMP.WMS;
	const int wmt = CLAMP.WMT;

	const int minu = (int)CLAMP.MINU;
	const int minv = (int)CLAMP.MINV;
	const int maxu = (int)CLAMP.MAXU;
	const int maxv = (int)CLAMP.MAXV;

	GSVector4i vr = tr;

	if (wms > CLAMP_CLAMP)
	{
		switch (wms)
		{
			case CLAMP_REGION_CLAMP:
				vr.x = minu;
				vr.z = maxu + 1;
				break;
			case CLAMP_REGION_REPEAT:
				vr.x = maxu;
				vr.z = (maxu | minu) + 1;
				break;
			default:
				ASSUME(0);
		}
	}

	if (wmt > CLAMP_CLAMP)
	{
		switch (wmt)
		{
			case CLAMP_REGION_CLAMP:
				vr.y = minv;
				vr.w = maxv + 1;
				break;
			case CLAMP_REGION_REPEAT:
				vr.y = maxv;
				vr.w = (maxv | minv) + 1;
				break;
			default:
				ASSUME(0);
		}
	}

	// Software renderer fixes TEX0 so that TW/TH contain MAXU/MAXV.
	// Hardware renderer doesn't, and handles it in the texture cache, so don't clamp here.
	if (clamp_to_tsize)
		vr = vr.rintersect(tr);
	else
		tr = tr.runion(vr);

	u8 uses_border = 0;

	if (m_vt.m_max.t.x >= FLT_MAX || m_vt.m_min.t.x <= -FLT_MAX ||
		m_vt.m_max.t.y >= FLT_MAX || m_vt.m_min.t.y <= -FLT_MAX)
	{
		// If any of the min/max values are +-FLT_MAX we can't rely on them
		// so just assume full texture.
		uses_border = 0xF;
	}
	else
	{
		// Optimisation aims to reduce the amount of texture loaded to only the bit which will be read
		GSVector4 st = m_vt.m_min.t.xyxy(m_vt.m_max.t);
		if (linear)
		{
			st += GSVector4(-0.5f, 0.5f).xxyy();
			
			// If it's the start of the texture and our little adjustment is all that pushed it over, clamp it to 0.
			// This stops the border check failing when using repeat but needed less than the full texture
			// since this was making it take the full texture even though it wasn't needed.
			if (!clamp_to_tsize)
			{
				const u32 mask = (m_vt.m_min.t.floor() == GSVector4::zero()).mask();
				if (mask & 1) // X == 0
					st.x = st.max(GSVector4::zero()).x;
				if (mask & 2) // Y == 0
					st.y = st.max(GSVector4::zero()).y;
			}
		}

		// draw will get scissored, adjust UVs to suit
		const GSVector2 pos_range(std::max(m_vt.m_max.p.x - m_vt.m_min.p.x, 1.0f), std::max(m_vt.m_max.p.y - m_vt.m_min.p.y, 1.0f));
		const GSVector2 uv_range(m_vt.m_max.t.x - m_vt.m_min.t.x, m_vt.m_max.t.y - m_vt.m_min.t.y);
		const GSVector2 grad(uv_range / pos_range);
		// Adjust texture range when sprites get scissor clipped. Since we linearly interpolate, this
		// optimization doesn't work when perspective correction is enabled.
		// Allowing for quads when the gradiant is 1. It's not guaranteed (would need to check the grandient on each vector), but should be close enough.
		if (m_primitive_covers_without_gaps != NoGapsType::GapsFound && (m_vt.m_primclass == GS_SPRITE_CLASS || (m_vt.m_primclass == GS_TRIANGLE_CLASS && grad.x == 1.0f && grad.y == 1.0f && TrianglesAreQuads(false))))
		{
			// When coordinates are fractional, GS appears to draw to the right/bottom (effectively
			// taking the ceiling), not to the top/left (taking the floor).
			const GSVector4i int_rc(m_vt.m_min.p.ceil().xyxy(m_vt.m_max.p.floor()));
			const GSVector4i scissored_rc(int_rc.rintersect(m_context->scissor.in));
			if (!int_rc.eq(scissored_rc))
			{

				const GSVertex* vert_first = &m_vertex.buff[m_index.buff[0]];
				const GSVertex* vert_second = &m_vertex.buff[m_index.buff[1]];
				const GSVertex* vert_third = &m_vertex.buff[m_index.buff[2]];

				GSVector4 new_st = st;
				bool u_forward_check = PRIM->FST ? (vert_first->U < vert_second->U) : ((vert_first->ST.S / vert_first->RGBAQ.Q) < (vert_second->ST.S / vert_first->RGBAQ.Q));
				bool x_forward_check = vert_first->XYZ.X < vert_second->XYZ.X;

				if (m_vt.m_primclass == GS_TRIANGLE_CLASS)
				{
					u_forward_check |= PRIM->FST ? (vert_first->U < vert_third->U) : ((vert_first->ST.S / vert_first->RGBAQ.Q) < (vert_third->ST.S / vert_third->RGBAQ.Q));
					x_forward_check |= vert_first->XYZ.X < vert_third->XYZ.X;
				}

				// Check if the UV coords are going in a different direction to the verts, if they match direction, no need to swap
				const bool swap_x = u_forward_check != x_forward_check;

				if (int_rc.left < scissored_rc.left)
				{
					if (!swap_x)
						new_st.x += floor(static_cast<float>(scissored_rc.left - int_rc.left) * grad.x);
					else
						new_st.z -= floor(static_cast<float>(scissored_rc.left - int_rc.left) * grad.x);
				}
				if (int_rc.right > scissored_rc.right)
				{
					if (!swap_x)
						new_st.z -= floor(static_cast<float>(int_rc.right - scissored_rc.right) * grad.x);
					else
						new_st.x += floor(static_cast<float>(int_rc.right - scissored_rc.right) * grad.x);
				}
				// we need to check that it's not going to repeat over the non-clipped part
				if (wms != CLAMP_REGION_REPEAT && (wms != CLAMP_REPEAT || (static_cast<int>(new_st.x) & ~tw_mask) == (static_cast<int>(new_st.z - 1) & ~tw_mask)))
				{
					st.x = new_st.x;
					st.z = new_st.z;
				}
				bool v_forward_check = PRIM->FST ? (vert_first->V < vert_second->V) : ((vert_first->ST.T / vert_first->RGBAQ.Q) < (vert_second->ST.T / vert_first->RGBAQ.Q));
				bool y_forward_check = vert_first->XYZ.Y < vert_second->XYZ.Y;

				if (m_vt.m_primclass == GS_TRIANGLE_CLASS)
				{
					v_forward_check |= PRIM->FST ? (vert_first->V < vert_third->V) : ((vert_first->ST.T / vert_first->RGBAQ.Q) < (vert_third->ST.T / vert_third->RGBAQ.Q));
					y_forward_check |= vert_first->XYZ.Y < vert_third->XYZ.Y;
				}

				const bool swap_y = v_forward_check != y_forward_check;

				if (int_rc.top < scissored_rc.top)
				{
					if (!swap_y)
						new_st.y += floor(static_cast<float>(scissored_rc.top - int_rc.top) * grad.y);
					else
						new_st.w -= floor(static_cast<float>(scissored_rc.top - int_rc.top) * grad.y);
				}
				if (int_rc.bottom > scissored_rc.bottom)
				{
					if (!swap_y)
						new_st.w -= floor(static_cast<float>(int_rc.bottom - scissored_rc.bottom) * grad.y);
					else
						new_st.y += floor(static_cast<float>(int_rc.bottom - scissored_rc.bottom) * grad.y);
				}
				if (wmt != CLAMP_REGION_REPEAT && (wmt != CLAMP_REPEAT || (static_cast<int>(new_st.y) & ~th_mask) == (static_cast<int>(new_st.w - 1) & ~th_mask)))
				{
					st.y = new_st.y;
					st.w = new_st.w;
				}
			}
		}

		const GSVector4i uv = GSVector4i(st.floor());
		uses_border = GSVector4::cast((uv < vr).blend32<0xc>(uv >= vr)).mask();

		// Need to make sure we don't oversample, this can cause trouble in grabbing textures.
		// This may be inaccurate depending on the draw, but adding 1 all the time is wrong too.
		// FIXME: It breaks sw renderer so let's still use 1 for SW mode for now.
		const int inclusive_x_req = GSIsHardwareRenderer() ? (((m_vt.m_primclass < GS_TRIANGLE_CLASS) || (grad.x < 1.0f || (grad.x == 1.0f && m_vt.m_max.p.x != floor(m_vt.m_max.p.x)))) ? 1 : 0) : 1;
		const int inclusive_y_req = GSIsHardwareRenderer() ? (((m_vt.m_primclass < GS_TRIANGLE_CLASS) || (grad.y < 1.0f || (grad.y == 1.0f && m_vt.m_max.p.y != floor(m_vt.m_max.p.y)))) ? 1 : 0) : 1;
	
		// Roughly cut out the min/max of the read (Clamp)
		switch (wms)
		{
			case CLAMP_REPEAT:
				if ((uv.x & ~tw_mask) == (uv.z & ~tw_mask))
				{
					vr.x = std::max(vr.x, uv.x & tw_mask);
					vr.z = std::min(vr.z, (uv.z & tw_mask) + inclusive_x_req);
				}
				break;
			case CLAMP_CLAMP:
			case CLAMP_REGION_CLAMP:
				if (vr.x < uv.x)
					vr.x = std::min(uv.x, vr.z - 1);
				if (vr.z > (uv.z + 1))
					vr.z = std::max(uv.z, vr.x) + inclusive_x_req;
				break;
			case CLAMP_REGION_REPEAT:
				if (UsesRegionRepeat(maxu, minu, uv.x, uv.z, &vr.x, &vr.z) || maxu >= tw)
					uses_border |= TextureMinMaxResult::USES_BOUNDARY_U;
				break;
		}

		switch (wmt)
		{
			case CLAMP_REPEAT:
				if ((uv.y & ~th_mask) == (uv.w & ~th_mask))
				{
					vr.y = std::max(vr.y, uv.y & th_mask);
					vr.w = std::min(vr.w, (uv.w & th_mask) + inclusive_y_req);
				}
				break;
			case CLAMP_CLAMP:
			case CLAMP_REGION_CLAMP:
				if (vr.y < uv.y)
					vr.y = std::min(uv.y, vr.w - 1);
				if (vr.w > (uv.w + 1))
					vr.w = std::max(uv.w, vr.y) + inclusive_y_req;
				break;
			case CLAMP_REGION_REPEAT:
				if (UsesRegionRepeat(maxv, minv, uv.y, uv.w, &vr.y, &vr.w) || maxv >= th)
					uses_border |= TextureMinMaxResult::USES_BOUNDARY_V;
				break;
		}
	}

	vr = vr.rintersect(tr);

	// This really shouldn't happen now except with the clamping region set entirely outside the texture,
	// special handling should be written for that case.
	if (vr.rempty())
	{
		// NOTE: this can happen when texcoords are all outside the texture or clamping area is zero, but we can't
		// let the texture cache update nothing, the sampler will still need a single texel from the border somewhere
		// examples:
		// - THPS (no visible problems)
		// - NFSMW (strange rectangles on screen, might be unrelated)
		// - Lupin 3rd (huge problems, textures sizes seem to be randomly specified)

		const bool inc_x = vr.x < tr.z;
		const bool inc_y = vr.y < tr.w;
		vr = (vr + GSVector4i(inc_x ? 0 : -1, inc_y ? 0 : -1, inc_x ? 1 : 0, inc_y ? 1 : 0)).rintersect(tr);
	}
	else if (vr.xxzz().rempty())
	{
		const bool inc_x = vr.x < tr.z;
		vr = (vr + GSVector4i(inc_x ? 0 : -1, 0, inc_x ? 1 : 0, 0)).rintersect(tr);
	}
	else if (vr.yyww().rempty())
	{
		const bool inc_y = vr.y < tr.w;
		vr = (vr + GSVector4i(0, inc_y ? 0 : -1, 0, inc_y ? 1 : 0)).rintersect(tr);
	}

	return { vr, uses_border };
}

void GSState::CalcAlphaMinMax(const int tex_alpha_min, const int tex_alpha_max)
{
	if (m_vt.m_alpha.valid && tex_alpha_min == 0 && tex_alpha_max == 255)
		return;

	m_texture_alpha = {tex_alpha_min, tex_alpha_max};
	std::tie(m_vt.m_alpha.min, m_vt.m_alpha.max) = SourceAlpha(m_vt.m_min.c.a, m_vt.m_max.c.a, tex_alpha_min, tex_alpha_max);
	m_vt.m_alpha.valid = true;
}

std::pair<int, int> GSState::SourceAlpha(int vertex_min, int vertex_max, int tex_alpha_min, int tex_alpha_max)
{
	// We wanted to force an update as we now know the alpha of the non-indexed texture.
	// Limit max to 255 as we send 500 when we don't know, makes calculating 24/16bit easier.
	int min = tex_alpha_min, max = std::min(tex_alpha_max, 255);

	if (IsCoverageAlpha())
	{
		// HW renderer doesn't currently support AA, so its min is 128.
		// If we add AA support to the HW renderer, this will need to be changed.
		// (Will probably only be supported with ROV/FBFetch so we would want to check for that.)
		min = GSIsHardwareRenderer() ? 128 : 0;
		max = 128;
	}
	else
	{
		const GSDrawingContext* context = m_context;
		GSVector4i a(vertex_min, vertex_min, vertex_max, vertex_max);
		if (PRIM->TME && context->TEX0.TCC)
		{
			const GSDrawingEnvironment& env = *m_draw_env;

			switch (GSLocalMemory::m_psm[context->TEX0.PSM].fmt)
			{
				case 0:
					a.y = min;
					a.w = max;
					break;
				case 1:
					// If we're using the alpha from the texture, not the whole range, we can just use tex_alpha_min/max.
					// AEM and TA0 re precomputed with GSBlock::ReadAndExpandBlock24, so already worked out for tex_alpha.
					a.y = (tex_alpha_max < INVALID_ALPHA_MINMAX) ? min : (env.TEXA.AEM ? 0 : env.TEXA.TA0);
					a.w = (tex_alpha_max < INVALID_ALPHA_MINMAX) ? max : env.TEXA.TA0;
					break;
				case 2:
					// If we're using the alpha from the texture, not the whole range, we can just use tex_alpha_min/max.
					// AEM, TA0 and TA1 are precomputed with GSBlock::ReadAndExpandBlock16, so already worked out for tex_alpha.
					a.y = (tex_alpha_max < INVALID_ALPHA_MINMAX) ? min : (env.TEXA.AEM ? 0 : std::min(env.TEXA.TA0, env.TEXA.TA1));
					a.w = (tex_alpha_max < INVALID_ALPHA_MINMAX) ? max : std::max(env.TEXA.TA0, env.TEXA.TA1);
					break;
				case 3:
					if (tex_alpha_max < INVALID_ALPHA_MINMAX)
					{
						a.y = min;
						a.w = max;
					}
					else
					{
						m_mem.m_clut.GetAlphaMinMax32(a.y, a.w);
					}
					break;
				default:
					ASSUME(0);
			}

			switch (context->TEX0.TFX)
			{
				case TFX_MODULATE:
					a.x = (a.x * a.y) >> 7;
					a.z = (a.z * a.w) >> 7;
					if (a.x > 0xff)
						a.x = 0xff;
					if (a.z > 0xff)
						a.z = 0xff;
					break;
				case TFX_DECAL:
					a.x = a.y;
					a.z = a.w;
					break;
				case TFX_HIGHLIGHT:
					a.x = a.x + a.y;
					a.z = a.z + a.w;
					if (a.x > 0xff)
						a.x = 0xff;
					if (a.z > 0xff)
						a.z = 0xff;
					break;
				case TFX_HIGHLIGHT2:
					a.x = a.y;
					a.z = a.w;
					break;
				default:
					ASSUME(0);
			}
		}
		min = a.x;
		max = a.z;
	}

	return {min, max};
}

void GSState::CorrectATEAlphaMinMax(const u32 atst, const int aref)
{
	const GSVertexTrace::VertexAlpha& aminmax = GetAlphaMinMax();
	int amin = aminmax.min;
	int amax = aminmax.max;
	switch (atst)
	{
		case ATST_LESS:
			amin = std::min(amin, std::max(aref - 1, amin));
			amax = std::min(amax, std::max(aref - 1, amin));
			break;
		case ATST_LEQUAL:
			amin = std::min(amin, std::max(aref, amin));
			amax = std::min(amax, std::max(aref, amin));
			break;
		case ATST_EQUAL:
			amax = aref;
			amin = aref;
			break;
		case ATST_GEQUAL:
			amax = std::max(amax, std::min(aref, amax));
			amin = std::max(amin, std::min(aref, amax));
			break;
		case ATST_GREATER:
			amax = std::max(amax, std::min(aref + 1, amax));
			amin = std::max(amin, std::min(aref + 1, amax));
			break;
		default:
			break;
	}

	m_vt.m_alpha.min = amin;
	m_vt.m_alpha.max = amax;
}

bool GSState::TryAlphaTest(u32& fm, u32& zm)
{
	// Shortcut for the easy case
	if (m_context->TEST.ATST == ATST_ALWAYS)
		return true;

	const u32 framemask = GSLocalMemory::m_psm[m_context->FRAME.PSM].fmsk;
	const u32 framemaskalpha = GSLocalMemory::m_psm[m_context->FRAME.PSM].fmsk & 0xFF000000;
	const u32 fail_type = m_context->TEST.GetAFAIL(m_context->FRAME.PSM);
	// Alpha test can only control the write of some channels. If channels are already masked
	// the alpha test is therefore a nop.
	switch (fail_type)
	{
		case AFAIL_KEEP:
			break;
		case AFAIL_FB_ONLY:
			if (zm == 0xFFFFFFFF)
				return true;
			break;
		case AFAIL_ZB_ONLY:
			if ((fm & framemask) == framemask)
				return true;
			break;
		case AFAIL_RGB_ONLY:
			if (zm == 0xFFFFFFFF && (fm & framemaskalpha) == framemaskalpha)
				return true;
			break;
		default:
			ASSUME(0);
	}

	bool pass = true;

	if (m_context->TEST.ATST == ATST_NEVER)
	{
		pass = false; // Shortcut to avoid GetAlphaMinMax below
	}
	else
	{
		const GSVertexTrace::VertexAlpha& aminmax = GetAlphaMinMax();
		const int amin = aminmax.min;
		const int amax = aminmax.max;

		const int aref = m_context->TEST.AREF;

		switch (m_context->TEST.ATST)
		{
			case ATST_NEVER:
				pass = false;
				break;
			case ATST_ALWAYS:
				pass = true;
				break;
			case ATST_LESS:
				if (amax < aref)
					pass = true;
				else if (amin >= aref)
					pass = false;
				else
					return false;
				break;
			case ATST_LEQUAL:
				if (amax <= aref)
					pass = true;
				else if (amin > aref)
					pass = false;
				else
					return false;
				break;
			case ATST_EQUAL:
				if (amin == aref && amax == aref)
					pass = true;
				else if (amin > aref || amax < aref)
					pass = false;
				else
					return false;
				break;
			case ATST_GEQUAL:
				if (amin >= aref)
					pass = true;
				else if (amax < aref)
					pass = false;
				else
					return false;
				break;
			case ATST_GREATER:
				if (amin > aref)
					pass = true;
				else if (amax <= aref)
					pass = false;
				else
					return false;
				break;
			case ATST_NOTEQUAL:
				if (amin == aref && amax == aref)
					pass = false;
				else if (amin > aref || amax < aref)
					pass = true;
				else
					return false;
				break;
			default:
				ASSUME(0);
		}
	}

	if (!pass)
	{
		switch (fail_type)
		{
			case AFAIL_KEEP:
				fm = zm = 0xffffffff;
				break;
			case AFAIL_FB_ONLY:
				zm = 0xffffffff;
				break;
			case AFAIL_ZB_ONLY:
				fm = 0xffffffff;
				break;
			case AFAIL_RGB_ONLY:
				fm |= 0xff000000;
				zm = 0xffffffff;
				break;
			default:
				ASSUME(0);
		}
	}

	return true;
}

bool GSState::IsOpaque()
{
	if (PRIM->AA1)
		return false;

	if (!PRIM->ABE)
		return true;

	const GSDrawingContext* context = m_context;
	const u32 fmsk = GSLocalMemory::m_psm[context->FRAME.PSM].fmsk;

	// If we aren't drawing color, it's equivilant to opaque.
	if ((context->FRAME.FBMSK & fmsk) == (fmsk & 0x00FFFFFF))
		return true;

	int amin = 0;
	int amax = 0xff;

	if (context->ALPHA.A != context->ALPHA.B)
	{
		if (context->ALPHA.C == 0)
		{
			amin = GetAlphaMinMax().min;
			amax = GetAlphaMinMax().max;
		}
		else if (context->ALPHA.C == 1)
		{
			if (context->FRAME.PSM == PSMCT24 || context->FRAME.PSM == PSMZ24)
				amin = amax = 0x80;
		}
		else if (context->ALPHA.C == 2)
		{
			amin = amax = context->ALPHA.FIX;
		}
	}

	return context->ALPHA.IsOpaque(amin, amax);
}

bool GSState::IsMipMapDraw()
{
	return m_context->TEX1.MXL > 0 && m_context->TEX1.MMIN >= 2 && m_context->TEX1.MMIN <= 5 && m_vt.m_lod.y > 0;
}

bool GSState::IsMipMapActive()
{
	return m_mipmap && IsMipMapDraw();
}

bool GSState::IsCoverageAlpha()
{
	return !PRIM->ABE && PRIM->AA1 && (m_vt.m_primclass == GS_LINE_CLASS || m_vt.m_primclass == GS_TRIANGLE_CLASS);
}

GIFRegTEX0 GSState::GetTex0Layer(u32 lod)
{
	// Shortcut
	if (lod == 0)
		return m_context->TEX0;

	GIFRegTEX0 TEX0 = m_context->TEX0;

	switch (lod)
	{
		case 1:
			TEX0.TBP0 = m_context->MIPTBP1.TBP1;
			TEX0.TBW = m_context->MIPTBP1.TBW1;
			break;
		case 2:
			TEX0.TBP0 = m_context->MIPTBP1.TBP2;
			TEX0.TBW = m_context->MIPTBP1.TBW2;
			break;
		case 3:
			TEX0.TBP0 = m_context->MIPTBP1.TBP3;
			TEX0.TBW = m_context->MIPTBP1.TBW3;
			break;
		case 4:
			TEX0.TBP0 = m_context->MIPTBP2.TBP4;
			TEX0.TBW = m_context->MIPTBP2.TBW4;
			break;
		case 5:
			TEX0.TBP0 = m_context->MIPTBP2.TBP5;
			TEX0.TBW = m_context->MIPTBP2.TBW5;
			break;
		case 6:
			TEX0.TBP0 = m_context->MIPTBP2.TBP6;
			TEX0.TBW = m_context->MIPTBP2.TBW6;
			break;
		default:
			Console.Error("GS: Invalid guest lod setting. Please report: https://github.com/sashkinbro/EmuCoreX/issues");
	}

	// Correct the texture size
	if (TEX0.TH <= lod)
		TEX0.TH = 0;
	else
		TEX0.TH -= lod;

	if (TEX0.TW <= lod)
		TEX0.TW = 0;
	else
		TEX0.TW -= lod;

	return TEX0;
}

// Fix large ST coorindates that may cause graphical glitches.
template <u32 primclass>
void GSState::RewriteVerticesIfLargeSTImpl(const GSVector4& large_val, bool check_clamp_mode)
{
	// Need to be texture mapping with ST and not have so many vertices that rewritten indices will overflow.
	if (PRIM->TME && PRIM->FST == 0)
	{
		const float tw = static_cast<float>(1 << m_context->TEX0.TW);
		const float th = static_cast<float>(1 << m_context->TEX0.TH);
		const GSVector4 tsize = GSVector4(tw, th, 1.0f, 1.0f);

		// Only rewrite big/small S or T when the clamping mode is CLAMP or REGION_CLAMP (if requested).
		const GIFRegCLAMP& clamp = m_context->CLAMP;
		const GSVector4 clamp_mask =
			check_clamp_mode ?
				GSVector4::cast(GSVector4i(
					(clamp.WMS == CLAMP_CLAMP || clamp.WMS == CLAMP_REGION_CLAMP) ? 0xFFFFFFFF : 0,
					(clamp.WMT == CLAMP_CLAMP || clamp.WMT == CLAMP_REGION_CLAMP) ? 0xFFFFFFFF : 0,
					0,
					0)) :
				GSVector4::cast(GSVector4i::cxpr(0xFFFFFFFF));

		const GSVector4 tex_bbox = m_vt.m_min.t.xyxy(m_vt.m_max.t) / tsize.xyxy();
		const bool large_st = ((tex_bbox.abs() >= large_val) & clamp_mask).mask() || m_vt.nan.value;

		if (large_st)
		{
			GL_PUSH("Large ST detected, rewriting vertices.");
			if (m_index.tail > UINT16_MAX)
			{
				GL_INS("Too many vertices to rewrite safely, exiting.");
				DevCon.Warning("Large ST detected but too many vertices to rewrite safely.");
				return;
			}

			constexpr int n = GSUtil::GetClassVertexCount(primclass);

			// Make sure the copy buffer is large enough.
			while (m_vertex.maxcount < m_index.tail)
				GrowVertexBuffer();

			GSVertex* RESTRICT vertex = m_vertex.buff;
			GSVertex* RESTRICT vertex_copy = m_vertex.buff_copy;
			u16* RESTRICT index = m_index.buff;
			const int count = static_cast<int>(m_index.tail);

			for (int i = 0; i < count; i += n)
			{
				GSVector4 stcq[n];

				// Load STQ for this primitive.
				for (int j = 0; j < n; j++)
					stcq[j] = GSVector4::cast(GSVector4i(vertex[index[i + j]].m[0]));

				// Perform Q division and see which values need to be rewritten.
				GSVector4 uv[n];
				GSVector4 small{}, big{}, nan{};
				for (int j = 0; j < n; j++)
				{
					// For sprites always use Q of second vertex.
					const GSVector4 q = primclass == GS_SPRITE_CLASS ? stcq[1].wwww() : stcq[j].wwww();
					uv[j] = (stcq[j] / q).xyzw(GSVector4::zero());
					small |= (uv[j] <= -large_val);
					big |= (uv[j] >= large_val);
					nan |= (uv[j] != uv[j]);
				}

				// Get the new values for fields that will be rewritten.
				// The follows rules are used:
				// 1. If there are small values but not big or nans, make all vertices small.
				// 2. If there are big values but not small or nans, make all vertices big.
				// 3. If there are both big and small values, or nans, make all vertices zero.
				GSVector4 uv_new = GSVector4::zero();
				uv_new = uv_new.blend32(-large_val, small);
				uv_new = uv_new.blend32(large_val, big);
				uv_new = uv_new.blend32(GSVector4::zero(), (small & big) | nan);

				const GSVector4 rewrite = (((small | big) & clamp_mask) | nan).xyxy(GSVector4::zero());

				// If both S and T are rewritten, no point in keeping Q. Just set it to 1.0f;
				if ((rewrite.mask() & 3) == 3)
				{
					for (int j = 0; j < n; j++)
						stcq[j] = stcq[j].template insert32<0, 3>(GSVector4::m_one);
				}

				// Rewrite the fields that require it and write to the copy buffer.
				for (int j = 0; j < n; j++)
				{
					// For sprites always use Q of second vertex.
					const GSVector4 q = (primclass == GS_SPRITE_CLASS) ? stcq[1].wwww() : stcq[j].wwww();
					stcq[j] = stcq[j].blend32(uv_new * q, rewrite);

					vertex_copy[i + j].m[0] = GSVector4i::cast(stcq[j]);
					vertex_copy[i + j].m[1] = vertex[index[i + j]].m[1];
					index[i + j] = i + j;
				}
			}

			// Swap the buffers and fix the counts.
			std::swap(m_vertex.buff, m_vertex.buff_copy);
			m_vertex.head = m_vertex.next = m_vertex.tail = m_index.tail;

			// Recalculate ST min/max/eq in the vertex trace.
			GSVector4 tmin = GSVector4::cxpr(FLT_MAX);
			GSVector4 tmax = GSVector4::cxpr(-FLT_MAX);
			for (int i = 0; i < count; i += n)
			{
				for (int j = 0; j < n; j++)
				{
					GSVector4 stcq = GSVector4::cast(GSVector4i(m_vertex.buff[i + j].m[0]));
					const float q = (primclass == GS_SPRITE_CLASS) ? m_vertex.buff[i + 1].RGBAQ.Q : stcq.w;
					stcq = (stcq / q).xyzw(stcq);

					tmin = tmin.min(stcq);
					tmax = tmax.max(stcq);
				}
			}
			m_vt.m_min.t = tmin.xyww() * tsize;
			m_vt.m_max.t = tmax.xyww() * tsize;
			m_vt.m_eq.stq = (m_vt.m_min.t == m_vt.m_max.t).mask();

			// Dump vertices if needed.
			if (GSConfig.ShouldDump(s_n, g_perfmon.GetFrame()) && GSConfig.SaveInfo)
			{
				DumpVertices(GetDrawDumpPath("%05lld_vertices_st_rewrite.txt", s_n));
			}
		}
	}
}

void GSState::RewriteVerticesIfLargeST(const GSVector4& large_val, bool check_clamp_mode)
{
	switch (m_vt.m_primclass)
	{
		case GS_POINT_CLASS:
			RewriteVerticesIfLargeSTImpl<GS_POINT_CLASS>(large_val, check_clamp_mode);
			break;
		case GS_LINE_CLASS:
			RewriteVerticesIfLargeSTImpl<GS_LINE_CLASS>(large_val, check_clamp_mode);
			break;
		case GS_SPRITE_CLASS:
			RewriteVerticesIfLargeSTImpl<GS_SPRITE_CLASS>(large_val, check_clamp_mode);
			break;
		case GS_TRIANGLE_CLASS:
			RewriteVerticesIfLargeSTImpl<GS_TRIANGLE_CLASS>(large_val, check_clamp_mode);
			break;
		default:
			pxFail("Invalid primclass"); // Impossible
			break;
	}
}

bool GSState::AA1LineCoverageFromPixelRuns()
{
	return AA1LineCoverageFromPixelRunsLive(PRIM->TME, m_context->TEX0.TCC);
}

bool GSState::AA1LineCoverageFromPixelRunsLive(bool tme, bool tcc)
{
	// Whether an AA1 LINE draw can carry the GS's per-pixel coverage on the pixel-run rectangles
	// the hardware renderer already builds a line out of (GSRendererHW::LinesToPixelRuns).
	//
	// The coverage travels as the pixel's alpha, because that is what the GS does with it: the
	// coverage REPLACES the alpha, and everything downstream -- the blend factor, the alpha test,
	// what lands in memory -- reads the replaced value (gs-prim Results 4, 7, 8 and 9). So a
	// rectangle whose vertex alpha is the coverage needs no shader work, no vertex-shader
	// expansion and no feedback loop, which is the whole difference from the HWAA1 road.
	//
	// That only holds while the alpha reaching the fragment IS the vertex alpha. A texture that
	// contributes alpha rewrites it, and the coverage would be thrown away with it, so those
	// draws decline and keep the un-antialiased pixels they get today.
	if (m_vt.m_primclass != GS_LINE_CLASS)
		return false;

	if (g_gs_device->Features().aa1)
		return false; // the vertex-shader expansion owns AA1 wherever it is available

	if (tme && tcc)
		return false;

	// Turning safe features off turns the whole pixel-run correction off, coverage included.
	return !GSConfig.UserHacks_DisableSafeFeatures;
}

// GSTransferBuffer

GSState::GSTransferBuffer::GSTransferBuffer()
{
	constexpr size_t alloc_size = 1024 * 1024 * 4;
	buff = reinterpret_cast<u8*>(_aligned_malloc(alloc_size, 32));
}

GSState::GSTransferBuffer::~GSTransferBuffer()
{
	_aligned_free(buff);
}

void GSState::GSTransferBuffer::Init(GIFRegTRXPOS& TRXPOS, GIFRegTRXREG& TRXREG, const GIFRegBITBLTBUF& blit, bool is_write)
{
	x = is_write ? TRXPOS.DSAX : TRXPOS.SSAX;
	y = is_write ? TRXPOS.DSAY : TRXPOS.SSAY;
	w = TRXREG.RRW;
	h = TRXREG.RRH;
	rect = GSVector4i(x, y, x + w, y + h);
	total = 0;
	start = 0;
	end = 0;
	m_blit = blit;
	m_pos = TRXPOS;
	m_reg = TRXREG;
	write = is_write;
}

bool GSState::GSTransferBuffer::Update(int tw, int th, int bpp, int& len)
{
	int tex_size = (((tw * th * bpp) + 7) >> 3); // Round to nearest byte
	int packet_size = (tex_size + 15) & ~0xF; // Round up to the nearest quadword

	if (total == 0)
		total = std::min<int>(tex_size, 1024 * 1024 * 4);

	const int remaining = total - end;

	if (len > remaining)
	{
		if (len > packet_size)
		{
#if defined(_DEBUG)
			Console.Warning("GS transfer buffer overflow len %d remaining %d, tex_size %d tw %d th %d bpp %d", len, remaining, tex_size, tw, th, bpp);
#endif
		}

		len = remaining;
	}

	return len > 0;
}

// The horizontal offset values (under z) for PAL and NTSC have been tweaked
// they should be apparently 632 and 652 respectively, but that causes a thick black line on the left
// these values leave a small black line on the right in a bunch of games, but it's not so bad.
// The only conclusion I can come to is there is horizontal overscan expected so there would normally
// be black borders either side anyway, or both sides slightly covered.
static inline constexpr GSVector4i VideoModeOffsets[6] = {
	GSVector4i::cxpr(640, 224, 642, 25),
	GSVector4i::cxpr(640, 256, 676, 36),
	GSVector4i::cxpr(640, 480, 276, 34),
	GSVector4i::cxpr(720, 480, 232, 35),
	GSVector4i::cxpr(1280, 720, 302, 24),
	GSVector4i::cxpr(1920, 540, 238, 40)
};

static inline constexpr GSVector4i VideoModeOffsetsOverscan[6] = {
	GSVector4i::cxpr(711, 240, 498, 17),
	GSVector4i::cxpr(711, 288, 532, 21),
	GSVector4i::cxpr(640, 480, 276, 34),
	GSVector4i::cxpr(720, 480, 232, 35),
	GSVector4i::cxpr(1280, 720, 302, 24),
	GSVector4i::cxpr(1920, 540, 238, 40)
};

static inline constexpr GSVector4i VideoModeDividers[6] = {
	GSVector4i::cxpr(3, 0, 2559, 239),
	GSVector4i::cxpr(3, 0, 2559, 287),
	GSVector4i::cxpr(1, 0, 1279, 479),
	GSVector4i::cxpr(1, 0, 1439, 479),
	GSVector4i::cxpr(0, 0, 1279, 719),
	GSVector4i::cxpr(0, 0, 1919, 1079)
};

bool GSState::GSPCRTCRegs::IsAnalogue()
{
	const GSVideoMode video = static_cast<GSVideoMode>(videomode + 1);
	return video == GSVideoMode::NTSC || video == GSVideoMode::PAL || video == GSVideoMode::HDTV_1080I;
}

// Calculates which display is closest to matching zero offsets in either direction.
GSVector2i GSState::GSPCRTCRegs::NearestToZeroOffset()
{
	GSVector2i returnValue = { 1, 1 };

	if (!PCRTCDisplays[0].enabled && !PCRTCDisplays[1].enabled)
		return returnValue;

	for (int i = 0; i < 2; i++)
	{
		if (!PCRTCDisplays[i].enabled)
		{
			returnValue.x = 1 - i;
			returnValue.y = 1 - i;
			return returnValue;
		}
	}

	if (abs(PCRTCDisplays[0].displayOffset.x - VideoModeOffsets[videomode].z) <
		abs(PCRTCDisplays[1].displayOffset.x - VideoModeOffsets[videomode].z))
		returnValue.x = 0;

	// When interlaced, the vertical base offset is doubled
	const int verticalOffset = VideoModeOffsets[videomode].w * (1 << interlaced);

	if (abs(PCRTCDisplays[0].displayOffset.y - verticalOffset) <
		abs(PCRTCDisplays[1].displayOffset.y - verticalOffset))
		returnValue.y = 0;

	return returnValue;
}

void GSState::GSPCRTCRegs::SetVideoMode(GSVideoMode videoModeIn)
{
	videomode = static_cast<int>(videoModeIn) - 1;
}

// Enable each of the displays.
void GSState::GSPCRTCRegs::EnableDisplays(GSRegPMODE pmode, GSRegSMODE2 smode2, bool smodetoggle)
{
	PCRTCDisplays[0].enabled = pmode.EN1;
	PCRTCDisplays[1].enabled = pmode.EN2;

	interlaced = smode2.INT && IsAnalogue();
	FFMD = smode2.FFMD;
	toggling_field = smodetoggle && IsAnalogue();
}

void GSState::GSPCRTCRegs::CheckSameSource()
{
	if (PCRTCDisplays[0].enabled != PCRTCDisplays[1].enabled || (PCRTCDisplays[0].enabled | PCRTCDisplays[1].enabled) == false)
	{
		PCRTCSameSrc = false;
		return;
	}

	PCRTCSameSrc = PCRTCDisplays[0].FBP == PCRTCDisplays[1].FBP &&
	PCRTCDisplays[0].FBW == PCRTCDisplays[1].FBW &&
	GSUtil::HasCompatibleBits(PCRTCDisplays[0].PSM, PCRTCDisplays[1].PSM);
}
		
bool GSState::GSPCRTCRegs::FrameWrap()
{
	const GSVector4i combined_rect = GSVector4i(PCRTCDisplays[0].framebufferRect.runion(PCRTCDisplays[1].framebufferRect));
	return combined_rect.w >= 2048 || combined_rect.z >= 2048;
}

// If the start point of both frames match, we can do a single read
bool GSState::GSPCRTCRegs::FrameRectMatch()
{
	return PCRTCSameSrc;
}

GSVector2i GSState::GSPCRTCRegs::GetResolution()
{
	GSVector2i resolution;

	const GSVector4i offsets = !GSConfig.PCRTCOverscan ? VideoModeOffsets[videomode] : VideoModeOffsetsOverscan[videomode];
	const bool is_full_height = interlaced || (toggling_field && GSConfig.InterlaceMode != GSInterlaceMode::Off) || GSConfig.InterlaceMode == GSInterlaceMode::Off;

	if (!GSConfig.PCRTCOffsets)
	{
		if (PCRTCDisplays[0].enabled && PCRTCDisplays[1].enabled)
		{
			const GSVector4i combined_size = PCRTCDisplays[0].displayRect.runion(PCRTCDisplays[1].displayRect);
			resolution = { combined_size.width(), combined_size.height() };
		}
		else if (PCRTCDisplays[0].enabled)
		{
			resolution = { PCRTCDisplays[0].displayRect.width(), PCRTCDisplays[0].displayRect.height() };
		}
		else
		{
			resolution = { PCRTCDisplays[1].displayRect.width(), PCRTCDisplays[1].displayRect.height() };
		}
	}
	else
	{
		const int shift = is_full_height ? 1 : 0;
		resolution = { offsets.x, offsets.y << shift };
	}

	resolution.x = std::min(resolution.x, offsets.x);
	resolution.y = std::min(resolution.y, is_full_height ? offsets.y << 1 : offsets.y);

	return resolution;
}

GSVector4i GSState::GSPCRTCRegs::GetFramebufferRect(int display)
{
	if (display == -1)
	{
		return GSVector4i(PCRTCDisplays[0].framebufferRect.runion(PCRTCDisplays[1].framebufferRect));
	}
	else
	{
		return PCRTCDisplays[display].framebufferRect;
	}
}

int GSState::GSPCRTCRegs::GetFramebufferBitDepth()
{
	if (PCRTCDisplays[0].enabled)
		return GSLocalMemory::m_psm[PCRTCDisplays[0].PSM].bpp;
	else if (PCRTCDisplays[1].enabled)
		return GSLocalMemory::m_psm[PCRTCDisplays[1].PSM].bpp;

	return 32;
}

GSVector2i GSState::GSPCRTCRegs::GetFramebufferSize(int display)
{
	int max_height = !GSConfig.PCRTCOverscan ? VideoModeOffsets[videomode].y : VideoModeOffsetsOverscan[videomode].y;

	if (!(FFMD && interlaced))
	{
		max_height *= 2;
	}

	if (display == -1)
	{
		GSVector4i combined_rect = PCRTCDisplays[0].framebufferRect.runion(PCRTCDisplays[1].framebufferRect);

		if (combined_rect.z >= 2048)
		{
			const int high_x = (PCRTCDisplays[0].framebufferRect.x > PCRTCDisplays[1].framebufferRect.x) ? PCRTCDisplays[0].framebufferRect.x : PCRTCDisplays[1].framebufferRect.x;
			combined_rect.z -= GSIsHardwareRenderer() ? 2048 : high_x;
			combined_rect.x = 0;
		}

		if (combined_rect.w >= 2048)
		{
			const int high_y = (PCRTCDisplays[0].framebufferRect.y > PCRTCDisplays[1].framebufferRect.y) ? PCRTCDisplays[0].framebufferRect.y : PCRTCDisplays[1].framebufferRect.y;
			combined_rect.w -= GSIsHardwareRenderer() ? 2048 : high_y;
			combined_rect.y = 0;
		}

		// Cap the framebuffer read to the maximum display height, otherwise the hardware renderer gets messy.
		const int min_mag = std::max(1, std::min(PCRTCDisplays[0].magnification.y, PCRTCDisplays[1].magnification.y));
		int offset = PCRTCDisplays[0].displayRect.runion(PCRTCDisplays[1].displayRect).y;

		if (FFMD && interlaced)
		{
			offset = (offset - 1) / 2;
		}

		// Hardware mode needs a wider framebuffer as it can't offset the read.
		if (GSIsHardwareRenderer())
		{
			combined_rect.z += std::max(PCRTCDisplays[0].framebufferOffsets.x, PCRTCDisplays[1].framebufferOffsets.x);
			combined_rect.w += std::max(PCRTCDisplays[0].framebufferOffsets.y, PCRTCDisplays[1].framebufferOffsets.y);
		}

		max_height += combined_rect.y;

		offset = (max_height / min_mag) - offset;
		combined_rect.w = std::min(combined_rect.w, offset);
		return GSVector2i(combined_rect.z, combined_rect.w);
	}
	else
	{
		GSVector4i out_rect = PCRTCDisplays[display].framebufferRect;

		if (out_rect.z >= 2048)
			out_rect.z -= out_rect.x;

		if (out_rect.w >= 2048)
			out_rect.w -= out_rect.y;

		// Cap the framebuffer read to the maximum display height, otherwise the hardware renderer gets messy.
		const int min_mag = std::max(1, PCRTCDisplays[display].magnification.y);
		int offset = PCRTCDisplays[display].displayRect.y;

		if (FFMD && interlaced)
		{
			offset = (offset - 1) / 2;
		}

		max_height += out_rect.y;

		offset = (max_height / min_mag) - offset;
		out_rect.w = std::min(out_rect.w, offset);

		return GSVector2i(out_rect.z, out_rect.w);
	}
}

// Sets up the rectangles for both the framebuffer read and the displays for the merge circuit.
void GSState::GSPCRTCRegs::SetRects(int display, GSRegDISPLAY displayReg, GSRegDISPFB framebufferReg)
{
	// Save framebuffer information first, while we're here.
	PCRTCDisplays[display].prevFramebufferReg.FBP = PCRTCDisplays[display].FBP;
	PCRTCDisplays[display].prevFramebufferReg.FBW = PCRTCDisplays[display].FBW;
	PCRTCDisplays[display].prevFramebufferReg.PSM = PCRTCDisplays[display].PSM;
	PCRTCDisplays[display].prevFramebufferReg.DBX = PCRTCDisplays[display].DBX;
	PCRTCDisplays[display].prevFramebufferReg.DBY = PCRTCDisplays[display].DBY;
	PCRTCDisplays[display].FBP = framebufferReg.FBP;
	PCRTCDisplays[display].FBW = framebufferReg.FBW;
	PCRTCDisplays[display].PSM = framebufferReg.PSM;
	PCRTCDisplays[display].DBX = framebufferReg.DBX;
	PCRTCDisplays[display].DBY = framebufferReg.DBY;
	// Probably not really enabled but will cause a mess.
	// Q-Ball Billiards enables both circuits but doesn't set one of them up.
	if (PCRTCDisplays[display].FBW == 0 && displayReg.DW == 0 && displayReg.DH == 0 && displayReg.MAGH == 0)
	{
		PCRTCDisplays[display].enabled = false;
		return;
	}
	PCRTCDisplays[display].magnification = GSVector2i(displayReg.MAGH + 1, displayReg.MAGV + 1);
	const u32 DW = displayReg.DW + 1;
	const u32 DH = displayReg.DH + 1;

	const int renderWidth = DW / PCRTCDisplays[display].magnification.x;
	const int renderHeight = DH / PCRTCDisplays[display].magnification.y;

	u32 finalDisplayWidth = renderWidth;
	u32 finalDisplayHeight = renderHeight;
	// When using screen offsets the screen gets squashed/resized in to the actual screen size.
	if (GSConfig.PCRTCOffsets)
	{
		finalDisplayWidth = DW / (VideoModeDividers[videomode].x + 1);
		finalDisplayHeight = DH / (VideoModeDividers[videomode].y + 1);
	}
	else
	{
		finalDisplayWidth = std::min(finalDisplayWidth ,DW / (VideoModeDividers[videomode].x + 1));
		finalDisplayHeight = std::min(finalDisplayHeight, DH / (VideoModeDividers[videomode].y + 1));
	}

	// Framebuffer size and offsets.
	PCRTCDisplays[display].prevFramebufferOffsets = PCRTCDisplays[display].framebufferOffsets;
	PCRTCDisplays[display].framebufferRect.x = 0;
	PCRTCDisplays[display].framebufferRect.y = 0;
	PCRTCDisplays[display].framebufferRect.z = renderWidth;

	if(FFMD && interlaced) // Round up the height as if it's an odd value, this will cause havok with the merge circuit.
		PCRTCDisplays[display].framebufferRect.w = (renderHeight + 1) >> (FFMD * interlaced); // Half height read if FFMD + INT enabled.
	else
		PCRTCDisplays[display].framebufferRect.w = renderHeight;
	PCRTCDisplays[display].framebufferOffsets.x = framebufferReg.DBX;
	PCRTCDisplays[display].framebufferOffsets.y = framebufferReg.DBY;

	const bool is_interlaced_resolution = interlaced || (toggling_field && GSConfig.InterlaceMode != GSInterlaceMode::Off);

	// If the interlace flag isn't set, but it's still interlacing, the height is likely reported wrong.
	// Q-Ball Billiards.
	if (is_interlaced_resolution && !interlaced)
		finalDisplayHeight *= 2;

	// Display size and offsets.
	PCRTCDisplays[display].displayRect.x = 0;
	PCRTCDisplays[display].displayRect.y = 0;
	PCRTCDisplays[display].displayRect.z = finalDisplayWidth;
	PCRTCDisplays[display].displayRect.w = finalDisplayHeight;
	PCRTCDisplays[display].prevDisplayOffset = PCRTCDisplays[display].displayOffset;
	PCRTCDisplays[display].displayOffset.x = displayReg.DX;
	PCRTCDisplays[display].displayOffset.y = displayReg.DY;
}

// Calculate framebuffer read offsets, should be considered if only one circuit is enabled, or difference is more than 1 line.
// Only considered if "Anti-blur" is enabled.
void GSState::GSPCRTCRegs::CalculateFramebufferOffset(bool scanmask, GSRegDISPFB framebuffer0Reg, GSRegDISPFB framebuffer1Reg)
{
	GSVector2i fb0 = GSVector2i(PCRTCDisplays[0].framebufferOffsets.x, PCRTCDisplays[0].framebufferOffsets.y);
	GSVector2i fb1 = GSVector2i(PCRTCDisplays[1].framebufferOffsets.x, PCRTCDisplays[1].framebufferOffsets.y);

	if (fb0.x + PCRTCDisplays[0].displayRect.z > 2048)
	{
		fb0.x -= 2048;
		PCRTCDisplays[0].framebufferOffsets.x = fb0.x;
	}
	if (fb0.y + PCRTCDisplays[0].displayRect.w > 2048)
	{
		fb0.y -= 2048;
		PCRTCDisplays[0].framebufferOffsets.y = fb0.y;
	}
	if (fb1.x + PCRTCDisplays[1].displayRect.z > 2048)
	{
		fb1.x -= 2048;
		PCRTCDisplays[1].framebufferOffsets.x = fb1.x;
	}
	if (fb1.y + PCRTCDisplays[1].displayRect.w > 2048)
	{
		fb1.y -= 2048;
		PCRTCDisplays[1].framebufferOffsets.y = fb1.y;
	}

	if (GSConfig.PCRTCAntiBlur && PCRTCSameSrc && !scanmask)
	{
		
		if (abs(fb1.x - fb0.x) == 1 && PCRTCDisplays[0].displayRect.x == PCRTCDisplays[1].displayRect.x)
		{
			if (fb1.x < fb0.x)
				PCRTCDisplays[0].framebufferOffsets.x = fb1.x;
			else
				PCRTCDisplays[1].framebufferOffsets.x = fb0.x;
		}
	}
	PCRTCDisplays[0].framebufferRect.x += PCRTCDisplays[0].framebufferOffsets.x;
	PCRTCDisplays[0].framebufferRect.z += PCRTCDisplays[0].framebufferOffsets.x;
	PCRTCDisplays[0].framebufferRect.y += PCRTCDisplays[0].framebufferOffsets.y;
	PCRTCDisplays[0].framebufferRect.w += PCRTCDisplays[0].framebufferOffsets.y;

	PCRTCDisplays[1].framebufferRect.x += PCRTCDisplays[1].framebufferOffsets.x;
	PCRTCDisplays[1].framebufferRect.z += PCRTCDisplays[1].framebufferOffsets.x;
	PCRTCDisplays[1].framebufferRect.y += PCRTCDisplays[1].framebufferOffsets.y;
	PCRTCDisplays[1].framebufferRect.w += PCRTCDisplays[1].framebufferOffsets.y;

	if (GSConfig.PCRTCAntiBlur && PCRTCSameSrc && !scanmask && abs(fb1.y - fb0.y) <= 1)
	{
		const bool alternating_0 = framebuffer0Reg.DBY != PCRTCDisplays[0].prevFramebufferReg.DBY;
		const bool alternating_1 = framebuffer1Reg.DBY != PCRTCDisplays[1].prevFramebufferReg.DBY;

		if (alternating_0 && alternating_1)
		{
			const int index = (static_cast<u32>(PCRTCDisplays[1].framebufferRect.y) < static_cast<u32>(PCRTCDisplays[0].framebufferRect.y)) ? 0 : 1;
			const int offset = PCRTCDisplays[1 - index].framebufferRect.y - PCRTCDisplays[index].framebufferRect.y;

			if (std::abs(offset) <= 4)
			{
				PCRTCDisplays[index].framebufferRect.y += offset;
				PCRTCDisplays[index].framebufferRect.w += offset;
			}
		}
		else // Only one rect is alternating
		{
			// A lot of ternary operating going on here.
			// Basically if display 1 is alternating, use that, otherwise use 0 if display 0 is alternating
			// if neither are alternating, pick the one with the lowest offset.
			const int index = alternating_1 ? 1 : (alternating_0 ? 0 : ((static_cast<u32>(PCRTCDisplays[1].framebufferRect.y) < static_cast<u32>(PCRTCDisplays[0].framebufferRect.y)) ? 0 : 1));
			const int offset = PCRTCDisplays[1 - index].framebufferRect.y - PCRTCDisplays[index].framebufferRect.y;

			if (std::abs(offset) <= 4)
			{
				PCRTCDisplays[index].framebufferRect.y += offset;
				PCRTCDisplays[index].framebufferRect.w += offset;
			}
		}
	}
}

// Used in software mode to align the buffer when reading. Offset is accounted for (block aligned) by GetOutput.
void GSState::GSPCRTCRegs::RemoveFramebufferOffset(int display)
{
	if (display >= 0)
	{
		// Hardware needs nothing but handling for wrapped framebuffers.
		if (GSIsHardwareRenderer())
		{
			if (PCRTCDisplays[display].framebufferRect.z >= 2048)
			{
				PCRTCDisplays[display].displayRect.x += 2048 - PCRTCDisplays[display].framebufferRect.x;
				PCRTCDisplays[display].displayRect.z += 2048 - PCRTCDisplays[display].framebufferRect.x;
				PCRTCDisplays[display].framebufferRect.x = 0;
				PCRTCDisplays[display].framebufferRect.z -= 2048;
			}
			if (PCRTCDisplays[display].framebufferRect.w >= 2048)
			{
				PCRTCDisplays[display].displayRect.y += 2048 - PCRTCDisplays[display].framebufferRect.y;
				PCRTCDisplays[display].displayRect.w += 2048 - PCRTCDisplays[display].framebufferRect.y;
				PCRTCDisplays[display].framebufferRect.y = 0;
				PCRTCDisplays[display].framebufferRect.w -= 2048;
			}
		}
		else
		{
			const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[PCRTCDisplays[display].PSM];

			// Software mode - See note below.
			GSVector4i r = PCRTCDisplays[display].framebufferRect;
			r = r.ralign<Align_Outside>(psm.bs);

			PCRTCDisplays[display].framebufferRect.z -= r.x;
			PCRTCDisplays[display].framebufferRect.w -= r.y;
			PCRTCDisplays[display].framebufferRect.x -= r.x;
			PCRTCDisplays[display].framebufferRect.y -= r.y;
		}
	}
	else
	{
		// Software Mode Note:
		// This code is to read the framebuffer nicely block aligned in software, then leave the remaining offset in to the block.
		// In hardware mode this doesn't happen, it reads the whole framebuffer, so we need to keep the offset.
		if (!GSIsHardwareRenderer())
		{
			const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[PCRTCDisplays[1].PSM];

			GSVector4i r = PCRTCDisplays[0].framebufferRect.runion(PCRTCDisplays[1].framebufferRect);
			r = r.ralign<Align_Outside>(psm.bs);

			PCRTCDisplays[0].framebufferRect.x -= r.x;
			PCRTCDisplays[0].framebufferRect.y -= r.y;
			PCRTCDisplays[0].framebufferRect.z -= r.x;
			PCRTCDisplays[0].framebufferRect.w -= r.y;
			PCRTCDisplays[1].framebufferRect.x -= r.x;
			PCRTCDisplays[1].framebufferRect.y -= r.y;
			PCRTCDisplays[1].framebufferRect.z -= r.x;
			PCRTCDisplays[1].framebufferRect.w -= r.y;
		}
	}
}

// If the two displays are offset from each other, move them to the correct offsets.
// If using screen offsets, calculate the positions here.
void GSState::GSPCRTCRegs::CalculateDisplayOffset(bool scanmask)
{
	const bool both_enabled = PCRTCDisplays[0].enabled && PCRTCDisplays[1].enabled;
	// Offsets are generally ignored, the "hacky" way of doing the displays, but direct to framebuffers.
	if (!GSConfig.PCRTCOffsets)
	{
		const GSVector4i offsets = !GSConfig.PCRTCOverscan ? VideoModeOffsets[videomode] : VideoModeOffsetsOverscan[videomode];
		int int_off[2] = { 0, 0 };
		GSVector2i zeroDisplay = NearestToZeroOffset();
		GSVector2i baseOffset = PCRTCDisplays[zeroDisplay.y].displayOffset;

		if (both_enabled)
		{
			int blurOffset = abs(PCRTCDisplays[1].displayOffset.y - PCRTCDisplays[0].displayOffset.y);
			if (GSConfig.PCRTCAntiBlur && !scanmask && blurOffset < 4)
			{
				if (PCRTCDisplays[1].displayOffset.y > PCRTCDisplays[0].displayOffset.y)
					PCRTCDisplays[1].displayOffset.y -= blurOffset;
				else
					PCRTCDisplays[0].displayOffset.y -= blurOffset;
			}
		}

		// If there's a single pixel offset, account for it else it can throw interlacing out.
		for (int i = 0; i < 2; i++)
		{
			if (!PCRTCDisplays[i].enabled)
				continue;

			// Should this be MAGV/H in the DISPLAY register rather than the "default" magnification?
			const int offset = (PCRTCDisplays[i].displayOffset.y - (offsets.w * (interlaced + 1))) / (VideoModeDividers[videomode].y + 1);

			if (offset > 4)
				continue;

			int_off[i] = offset & 1;
			if (offset < 0)
				int_off[i] = -int_off[i];

			PCRTCDisplays[i].displayRect.y += int_off[i];
			PCRTCDisplays[i].displayRect.w += int_off[i];
		}

		// Handle difference in offset between the two displays, used in games like DmC and Time Crisis 2 (for split screen).
		// Offset is not screen based, but relative to each other.
		if (both_enabled)
		{
			GSVector2i offset = {
				(PCRTCDisplays[1 - zeroDisplay.x].displayOffset.x - PCRTCDisplays[zeroDisplay.x].displayOffset.x) / (VideoModeDividers[videomode].x + 1),
				(PCRTCDisplays[1 - zeroDisplay.y].displayOffset.y - PCRTCDisplays[zeroDisplay.y].displayOffset.y) / (VideoModeDividers[videomode].y + 1)
			};

			if (offset.x >= 4 || !GSConfig.PCRTCAntiBlur || scanmask)
			{
				PCRTCDisplays[1 - zeroDisplay.x].displayRect.x += offset.x;
				PCRTCDisplays[1 - zeroDisplay.x].displayRect.z += offset.x;
			}
			if (offset.y >= 4 || !GSConfig.PCRTCAntiBlur || scanmask)
			{
				PCRTCDisplays[1 - zeroDisplay.y].displayRect.y += offset.y - int_off[1 - zeroDisplay.y];
				PCRTCDisplays[1 - zeroDisplay.y].displayRect.w += offset.y - int_off[1 - zeroDisplay.y];
			}

			baseOffset = PCRTCDisplays[zeroDisplay.y].displayOffset;
		}

		// Handle any large vertical offset from the zero position on the screen.
		// Example: Hokuto no Ken, does a rougly -14 offset to bring the screen up.
		// Ignore the lowest bit, we've already accounted for this
		int vOffset = ((static_cast<int>(baseOffset.y) - (offsets.w * (interlaced + 1))) / (VideoModeDividers[videomode].y + 1));

		if(vOffset <= 4 && vOffset != 0)
		{
			PCRTCDisplays[0].displayRect.y += vOffset - int_off[0];
			PCRTCDisplays[0].displayRect.w += vOffset - int_off[0];
			PCRTCDisplays[1].displayRect.y += vOffset - int_off[1];
			PCRTCDisplays[1].displayRect.w += vOffset - int_off[1];
		}
	}
	else // We're using screen offsets, so just calculate the entire offset.
	{
		const GSVector4i offsets = !GSConfig.PCRTCOverscan ? VideoModeOffsets[videomode] : VideoModeOffsetsOverscan[videomode];
		GSVector2i zeroDisplay = NearestToZeroOffset();

		if (both_enabled)
		{
			int blurOffset = abs(PCRTCDisplays[1].displayOffset.y - PCRTCDisplays[0].displayOffset.y);
			if (GSConfig.PCRTCAntiBlur && !scanmask && blurOffset < 4)
			{
				if (PCRTCDisplays[1].displayOffset.y > PCRTCDisplays[0].displayOffset.y)
					PCRTCDisplays[1].displayOffset.y -= blurOffset;
				else
					PCRTCDisplays[0].displayOffset.y -= blurOffset;
			}
		}

		for (int i = 0; i < 2; i++)
		{
			// Should this be MAGV/H in the DISPLAY register rather than the "default" magnification?
			const GSVector2i offset = {
				(static_cast<int>(PCRTCDisplays[i].displayOffset.x) - offsets.z) / (VideoModeDividers[videomode].x + 1),
				(static_cast<int>(PCRTCDisplays[i].displayOffset.y) - (offsets.w * (interlaced + 1))) / (VideoModeDividers[videomode].y + 1)
			};

			PCRTCDisplays[i].displayRect.x += offset.x;
			PCRTCDisplays[i].displayRect.z += offset.x;
			PCRTCDisplays[i].displayRect.y += offset.y;
			PCRTCDisplays[i].displayRect.w += offset.y;
		}

		if (both_enabled)
		{
			const GSVector2i offset = {
				(PCRTCDisplays[1 - zeroDisplay.x].displayRect.x - PCRTCDisplays[zeroDisplay.x].displayRect.x),
				(PCRTCDisplays[1 - zeroDisplay.y].displayRect.y - PCRTCDisplays[zeroDisplay.y].displayRect.y)
			};

			if (offset.x > 0 && offset.x < 4 && GSConfig.PCRTCAntiBlur)
			{
				PCRTCDisplays[1 - zeroDisplay.x].displayRect.x -= offset.x;
				PCRTCDisplays[1 - zeroDisplay.x].displayRect.z -= offset.x;
			}
			if (offset.y > 0 && offset.y < 4 && GSConfig.PCRTCAntiBlur)
			{
				PCRTCDisplays[1 - zeroDisplay.y].displayRect.y -= offset.y;
				PCRTCDisplays[1 - zeroDisplay.y].displayRect.w -= offset.y;
			}
		}
	}
}

// Vertex/Quad utility functions (ported from old core)

bool GSState::IsFlatShaded()
{
	return m_vt.m_eq.rgba == 0xFFFF || m_vt.m_primclass == GS_SPRITE_CLASS ||
	       m_vt.m_primclass == GS_POINT_CLASS || !PRIM->IIP;
}

bool GSState::IsCoverageAlphaFixedOne()
{
	return IsCoverageAlpha() && !PRIM->ABE && !IsCoverageAlphaSupported();
}

bool GSState::IsCoverageAlphaSupported()
{
	pxFailRel("Not implemented");
	return false;
}

__fi GSVector4 GSState::GetXYWindow(const GSVertex& v)
{
	return GSVector4(GetVertexXY(v) - m_context->scissor.xyof.xyxy()) / 16.0f;
}

template<bool fst>
__fi GSVector4 GSState::GetTexCoordsImpl(const GSVertex& v, float q)
{
	if constexpr (fst)
	{
		return GSVector4(GetVertexUV(v)) / 16.0f;
	}
	else
	{
		const float tw = static_cast<float>(1 << m_context->TEX0.TW);
		const float th = static_cast<float>(1 << m_context->TEX0.TH);
		const GSVector4 tex_size(tw, th, tw, th);
		return GSVector4(GetVertexST(v) / q * tex_size);
	}
}

template<bool fst>
__fi GSVector4 GSState::GetTexCoordsImpl(const GSVertex& v)
{
	return GetTexCoordsImpl<fst>(v, v.RGBAQ.Q);
}

__fi GSVector4 GSState::GetTexCoords(const GSVertex& v, float q)
{
	if (PRIM->FST)
	{
		return GetTexCoordsImpl<true>(v, q);
	}
	else
	{
		return GetTexCoordsImpl<false>(v, q);
	}
}

__fi GSVector4 GSState::GetTexCoords(const GSVertex& v)
{
	return GetTexCoords(v, v.RGBAQ.Q);
}

template<u32 primclass, bool tme, bool fst>
bool GSState::GetQuadCornersImpl(const GSVertex* v, const u16* i, GSVertex& vout0, GSVertex& vout1)
{
	static_assert(primclass == GS_SPRITE_CLASS || primclass == GS_TRIANGLE_CLASS);

	if constexpr (primclass == GS_TRIANGLE_CLASS)
	{
		TriangleOrdering tri0;
		TriangleOrdering tri1;

		const u16* i0 = i + 0;
		const u16* i1 = i + 3;

		if (!AreTrianglesQuad<tme, fst>(v, i0, i1, &tri0, &tri1))
			return false;

		vout0 = v[i0[tri0.b]];
		vout1 = v[i1[tri1.b]];
	}
	else
	{
		// primclass == GS_SPRITE_CLASS
		vout0 = v[i[0]];
		vout1 = v[i[1]];
	}

	return true;
}

template<u32 primclass>
void GSState::GetQuadBBoxWindowImpl(const GSVertex& v0, const GSVertex& v1, GSVector4& xyout)
{
	const GSVector4 xy0 = GetXYWindow(v0);
	const GSVector4 xy1 = GetXYWindow(v1);

	xyout = xy0.min(xy1).xyzw(xy0.max(xy1));
}

template<u32 primclass, bool tme, bool fst>
void GSState::GetQuadBBoxWindowImpl(const GSVertex& v0, const GSVertex& v1, GSVector4& xyout, GSVector4& texout, bool keep_tex_order)
{
	if constexpr (!tme)
	{
		GetQuadBBoxWindowImpl<primclass>(v0, v1, xyout);
		return;
	}

	GSVector4 xy0 = GetXYWindow(v0);
	GSVector4 xy1 = GetXYWindow(v1);
	GSVector4 tex0 = GetTexCoordsImpl<fst>(v0, primclass == GS_SPRITE_CLASS ? v1.RGBAQ.Q : v0.RGBAQ.Q);
	GSVector4 tex1 = GetTexCoordsImpl<fst>(v1, v1.RGBAQ.Q);

	if (!keep_tex_order)
	{
		xyout = xy0.min(xy1).xyzw(xy0.max(xy1));
		texout = tex0.min(tex1).xyzw(tex0.max(tex1));
	}
	else
	{
		xyout = xy0.xyzw(xy1);
		texout = tex0.xyzw(tex1);

		const int swap = (xy0 > xy1).mask();

		if (swap & 1)
		{
			xyout = xyout.zyxw();
			texout = texout.zyxw();
		}

		if (swap & 2)
		{
			xyout = xyout.xwzy();
			texout = texout.xwzy();
		}
	}
}

#define GEN_TMPL_SELECT_1(func, ...) \
if (m_vt.m_primclass == GS_TRIANGLE_CLASS) \
{ \
	func<GS_TRIANGLE_CLASS>(__VA_ARGS__); \
} \
else if (m_vt.m_primclass == GS_SPRITE_CLASS) \
{ \
	func<GS_SPRITE_CLASS>(__VA_ARGS__); \
} \
else \
{ \
	pxFail("Wrong prim class."); \
}


#define GEN_TMPL_SELECT_2(func, ...) \
if (m_vt.m_primclass == GS_TRIANGLE_CLASS) \
{ \
	if (PRIM->TME) \
	{ \
		if (PRIM->FST) \
		{ \
			return func<GS_TRIANGLE_CLASS, true, true>(__VA_ARGS__); \
		} \
		else \
		{ \
			return func<GS_TRIANGLE_CLASS, true, false>(__VA_ARGS__); \
		} \
	} \
	else \
	{ \
		return func<GS_TRIANGLE_CLASS>(__VA_ARGS__); \
	} \
} \
else if (m_vt.m_primclass == GS_SPRITE_CLASS) \
{ \
	if (PRIM->TME) \
	{ \
		if (PRIM->FST) \
		{ \
			return func<GS_SPRITE_CLASS, true, true>(__VA_ARGS__); \
		} \
		else \
		{ \
			return func<GS_SPRITE_CLASS, true, false>(__VA_ARGS__); \
		} \
	} \
	else \
	{ \
		return func<GS_SPRITE_CLASS>(__VA_ARGS__); \
	} \
} \
else \
{ \
	pxFail("Wrong prim class."); \
}

bool GSState::GetQuadCorners(const GSVertex* v, const u16* i, GSVertex& vout0, GSVertex& vout1)
{
	GEN_TMPL_SELECT_2(GetQuadCornersImpl, v, i, vout0, vout1);
	return false;
}

void GSState::GetQuadBBoxWindow(const GSVertex& v0, const GSVertex& v1, GSVector4& xyout)
{
	GEN_TMPL_SELECT_1(GetQuadBBoxWindowImpl, v0, v1, xyout);
}

void GSState::GetQuadBBoxWindow(const GSVertex& v0, const GSVertex& v1, GSVector4& xyout, GSVector4& texout, bool keep_tex_order)
{
	GEN_TMPL_SELECT_2(GetQuadBBoxWindowImpl, v0, v1, xyout, texout, keep_tex_order);
}

#undef GEN_TMPL_SELECT_2
#undef GEN_TMPL_SELECT_1

void GSState::GetQuadRasterizedPoints(GSVector4& xy, GSVector4& tex, bool keep_order)
{
	const int swap = (xy.xyxy() > xy.zwzw()).mask();

	if (swap & 1)
	{
		xy = xy.zyxw();
		tex = tex.zyxw();
	}

	if (swap & 2)
	{
		xy = xy.xwzy();
		tex = tex.xwzy();
	}

	const GSVector4 grad = (tex.zwzw() - tex.xyxy()) / (xy.zwzw() - xy.xyxy());

	GSVector4 xy_round = xy.ceil().xyzw(xy.floor());
	const GSVector4 bottom_right = GSVector4::zero().xyzw(xy == xy_round);
	xy_round = xy_round.blend32(xy_round - GSVector4(1.0f), bottom_right);

	tex += grad * (xy_round - xy);

	xy = xy_round;

	if (keep_order)
	{
		if (swap & 1)
		{
			xy = xy.zyxw();
			tex = tex.zyxw();
		}

		if (swap & 2)
		{
			xy = xy.xwzy();
			tex = tex.xwzy();
		}
	}
}

void GSState::GetQuadRasterizedPoints(GSVector4& xy, bool keep_order)
{
	GSVector4 tex_ignore;
	GetQuadRasterizedPoints(xy, tex_ignore, keep_order);
}

#ifdef EMUCOREX_ENABLE_NATIVE_SELF_TESTS
#include "GSCullGridTests.inl"
#include "GSBackQueueTests.inl"
#endif

void GSState::FlushWriteSlow()
{
	const int len = m_tr.end - m_tr.start;

	if (len <= 0)
		return;

	GSBackQueue::TransferRecord rec;
	rec.blit = m_tr.m_blit;
	rec.env_blit = m_env.BITBLTBUF;
	rec.pos = m_tr.m_pos;
	rec.reg = m_tr.m_reg;
	rec.rect = m_tr.rect;
	rec.payload = &m_tr.buff[m_tr.start];
	rec.len = len;
	rec.stat_len = len;
	rec.end = m_tr.end;
	rec.total = m_tr.total;
	rec.init_x = m_tr.x;
	rec.init_y = m_tr.y;
	rec.draw_serial = ParseDrawSerial();
	rec.first_slice = (m_tr.start == 0);



	// The record references a slice of the pooled staging buffer; the next
	// transfer Init rotates it out instead of reusing it.
	m_tr_payload_referenced = m_back_records;

	if (m_back_records)
		PushRecord(GSBackQueue::RecordType::Transfer, rec);
	else
		ExecTransferRecord(rec);

	// Single object: keep the front-side cursor coherent (savestates serialize
	// m_tr.x/y; the executor owns the live cursor across slices). On the split
	// front the executor's cursor lives on the back object and is only read at
	// drained seams (Freeze).
	if (m_mem_target == this)
	{
		m_tr.x = m_exec_tr_x;
		m_tr.y = m_exec_tr_y;
	}

	m_tr.start += len;

	if (m_tr.start >= m_tr.total)
		m_env.TRXDIR.XDIR = 3;
}

void GSState::ExecTransferRecord(const GSBackQueue::TransferRecord& rec)
{
	FlushWeave();
	if (rec.first_slice)
	{
		m_exec_tr_x = rec.init_x;
		m_exec_tr_y = rec.init_y;

		s_last_transfer_draw_n = rec.draw_serial;

		// Store the transfer for preloading new RT's.
		if ((m_draw_transfers.size() > 0 && rec.blit.DBP == m_draw_transfers.back().blit.DBP && m_draw_transfers.back().transfer_type == EEGS_TransferType::EE_to_GS))
		{
			// Same BP, let's update the rect.
			GSUploadQueue transfer = m_draw_transfers.back();
			m_draw_transfers.pop_back();
			transfer.rect = transfer.rect.runion(rec.rect);
			transfer.draw = rec.draw_serial;
			m_draw_transfers.push_back(transfer);
		}
		else
		{
			const GSUploadQueue new_transfer = {rec.blit, rec.draw_serial, rec.rect, EEGS_TransferType::EE_to_GS};
			m_draw_transfers.push_back(new_transfer);
		}
	}

	GSVector4i r = rec.rect;

	// If the end isn't where it said it would be, we need to calculate the end point.
	// Star Wars - The Clone Wars just sets the rect to 16x4095 then YOLO's about half a page, then kills the transfer.
	// If we just nuke the whole lot, even though nothing has been transferred, we risk killing data we don't mean to.
	if (rec.end < rec.total && GSIsHardwareRenderer())
	{
		const GSLocalMemory::psm_t& psm_s = GSLocalMemory::m_psm[rec.blit.DPSM];
		// Convert to nibbles then back to bytes after, in case trbpp is 4.
		const u32 in_data_pixel_count = (((rec.len * 2) + ((psm_s.trbpp / 4) - 1)) / (psm_s.trbpp / 4));
		const u32 rect_pixel_count = r.width() * r.height();

		if (rect_pixel_count > in_data_pixel_count)
		{
			const int calculated_height = ((in_data_pixel_count + (r.width() - 1)) / r.width());

			// Just setting the height should be okay...
			r.w = std::max(r.y + calculated_height, psm_s.bs.y);

			if (m_draw_transfers.size() > 0 && rec.blit.DBP == m_draw_transfers.back().blit.DBP)
			{
				m_draw_transfers.back().rect = m_draw_transfers.back().rect.runion(r);
			}
		}
	}

	InvalidateVideoMem(rec.env_blit, r);

	const GSLocalMemory::writeImage wi = GSLocalMemory::m_psm[rec.env_blit.DPSM].wi;

	// wi advances the cursor and takes mutable register refs.
	GIFRegBITBLTBUF blit = rec.blit;
	GIFRegTRXPOS pos = rec.pos;
	GIFRegTRXREG reg = rec.reg;
	const int async_start_x = m_exec_tr_x;
	const int async_start_y = m_exec_tr_y;
	wi(m_mem, m_exec_tr_x, m_exec_tr_y, rec.payload, rec.len, blit, pos, reg);

	// The whole rectangle, not the shrunk `r`: a slice after the first starts below the top of the rectangle.
	// The writers take the address from rec.blit but, in some paths, the swizzle from rec.env_blit.DPSM, so if the
	// two differ mark both layouts.
	m_mem.MarkPagesWritten(m_mem.GetOffset(rec.blit.DBP, rec.blit.DBW, rec.blit.DPSM), rec.rect);
	if (rec.env_blit.DPSM != rec.blit.DPSM)
		m_mem.MarkPagesWritten(m_mem.GetOffset(rec.blit.DBP, rec.blit.DBW, rec.env_blit.DPSM), rec.rect);

	// This EE upload is authoritative: replay it into the shadow and bump the covered
	// pages so an already-queued (older) GPU download can't roll them back.
	if (GSConfig.HWDownloadMode == GSHardwareDownloadMode::Asynchronous )
	{
		GIFRegBITBLTBUF async_blit = rec.blit;
		GIFRegTRXPOS async_pos = rec.pos;
		GIFRegTRXREG async_reg = rec.reg;
		int async_x = async_start_x;
		int async_y = async_start_y;
		const std::lock_guard lock(m_async_readback_mutex);
		wi(m_async_readback_mem, async_x, async_y, rec.payload, rec.len, async_blit, async_pos, async_reg);
		MarkAsyncReadbackPagesWritten(
			m_async_readback_mem.GetOffset(rec.blit.DBP, rec.blit.DBW, rec.blit.DPSM), r);
	}

	g_perfmon.Put(GSPerfMon::Swizzle, rec.stat_len);
	// The executing object counts the same slice stream the submitter did, so
	// its own copy tracks serial order (the split front bumps its copy at
	// submit; a single object counts here only).
	s_transfer_n++;
}

void GSState::SubmitMove()
{
	GSBackQueue::MoveRecord rec;
	rec.blit = m_env.BITBLTBUF;
	rec.pos = m_env.TRXPOS;
	rec.reg = m_env.TRXREG;
	rec.dir = m_env.TRXDIR;
	rec.draw_serial = ParseDrawSerial();

	if (m_back_records)
		PushRecord(GSBackQueue::RecordType::Move, rec);
	else
		ExecMoveRecord(rec);

	// Split front: Move() sets TRXDIR to 3 on the back. A single object would see that in its
	// own env, and the IMAGE tag, FIFO read and savestate paths here test it. The ordinary move
	// always ends at 3; a move hook may take the move and leave 2, and only the back knows
	// whether it did, so with a hook armed wait for the move and copy its result.
	if (m_mem_target != this)
	{
		if (m_mem_target->HasMoveHook())
		{
			DrainBackQueue();
			m_env.TRXDIR.XDIR = m_mem_target->m_env.TRXDIR.XDIR;
		}
		else
		{
			m_env.TRXDIR.XDIR = 3;
		}
	}
}

void GSState::ExecMoveRecord(const GSBackQueue::MoveRecord& rec)
{
	FlushWeave();
	// Install the record's registers and run the virtual Move chain (HW hack ->
	// TC move -> software blit) unchanged. Inline this is a self-assignment; on
	// the back object (GV7-1) it is the real record install.
	m_env.BITBLTBUF = rec.blit;
	m_env.TRXPOS = rec.pos;
	m_env.TRXREG = rec.reg;
	m_env.TRXDIR = rec.dir;

	s_n = rec.draw_serial;
	Move();
}

void GSState::SubmitClutLoad(const GIFRegTEX0& TEX0, const GIFRegTEXCLUT& TEXCLUT)
{
	// Front side: the decision state (m_write / m_CBP) must be current before
	// the next WriteTest, so it updates at submit time, not at record execution.
	m_mem.m_clut.WriteDecision(TEX0, TEXCLUT);

	GSBackQueue::ClutLoadRecord rec;
	rec.TEX0 = TEX0;
	rec.TEXCLUT = TEXCLUT;

	if (m_back_records)
		PushRecord(GSBackQueue::RecordType::ClutLoad, rec);
	else
		ExecClutLoadRecord(rec);
}

void GSState::ExecClutLoadRecord(const GSBackQueue::ClutLoadRecord& rec)
{
	if (!WeaveTakeClut(rec))
		LoadClut(rec);
}

void GSState::LoadClut(const GSBackQueue::ClutLoadRecord& rec)
{
	// The palette's source memory must be current before it is read: the software renderer
	// waits for rasterizer threads still drawing into it, the hardware renderer reads back
	// targets that overlap it. This runs here rather than at submit because only the object
	// that owns local memory can do either.
	const GIFRegTEX0& TEX0 = rec.TEX0;
	GIFRegBITBLTBUF BITBLTBUF = {};
	GSVector4i r;

	if (TEX0.CSM == 0)
	{
		BITBLTBUF.SBP = TEX0.CBP;
		BITBLTBUF.SBW = 1;
		BITBLTBUF.SPSM = TEX0.CPSM;

		r.left = 0;
		r.top = 0;
		r.right = GSLocalMemory::m_psm[TEX0.CPSM].bs.x;
		r.bottom = GSLocalMemory::m_psm[TEX0.CPSM].bs.y;

		int blocks = 4;

		if (GSLocalMemory::m_psm[TEX0.CPSM].trbpp == 16)
			blocks >>= 1;

		if (GSLocalMemory::m_psm[TEX0.PSM].trbpp == 4)
			blocks >>= 1;

		// Invalidating videomem is slow, so *only* do it when it's definitely a CLUT draw in HW mode.
		for (int j = 0; j < blocks; j++, BITBLTBUF.SBP++)
			InvalidateLocalMem(BITBLTBUF, r, true);
	}
	else
	{
		BITBLTBUF.SBP = TEX0.CBP;
		BITBLTBUF.SBW = rec.TEXCLUT.CBW;
		BITBLTBUF.SPSM = TEX0.CPSM;

		r.left = rec.TEXCLUT.COU;
		r.top = rec.TEXCLUT.COV;
		r.right = r.left + GSLocalMemory::m_psm[TEX0.CPSM].pal;
		r.bottom = r.top + 1;

		InvalidateLocalMem(BITBLTBUF, r, true);
	}

	// The load decision (which palette is current, and that it is clean) was recorded on the
	// submitting object. With multi-threading on that is the front, and the draw-time palette
	// readers on this object (CSM2 offsets, PossibleCLUTDraw) need it too. With it off this
	// repeats the same assignment.
	m_mem.m_clut.WriteDecision(rec.TEX0, rec.TEXCLUT);
	m_mem.m_clut.WriteLoad(rec.TEX0, rec.TEXCLUT);
}

void GSState::SubmitPcrtcSync()
{
	GSBackQueue::PcrtcSyncRecord rec;
	std::memcpy(&rec.displays, &PCRTCDisplays, sizeof(rec.displays));
	rec.scanmask_used = m_scanmask_used;

	if (m_back_records)
		PushRecord(GSBackQueue::RecordType::PcrtcSync, rec);
	else
		ExecPcrtcSyncRecord(rec);
}

void GSState::ExecPcrtcSyncRecord(const GSBackQueue::PcrtcSyncRecord& rec)
{
	FlushWeave();
	// Inline this re-writes the digest it was captured from; on the back object
	// (GV7-1) it refreshes the copy read by the Draw() heuristics and the Merge
	// circuit. Merge's scanmask decrement stays back-side; the front mirrors it
	// at enqueue once the copies are distinct.
	std::memcpy(&PCRTCDisplays, &rec.displays, sizeof(PCRTCDisplays));
	m_scanmask_used = rec.scanmask_used;
}

void GSState::WriteQueued(const u8* mem, int len)
{
	if (m_env.TRXDIR.XDIR == 3)
		return;

	CheckWriteOverlap(true, false);

	if (!m_tr.Update(m_tr.w, m_tr.h, GSLocalMemory::m_psm[m_tr.m_blit.DPSM].trbpp, len))
	{
		m_env.TRXDIR.XDIR = 3;
		return;
	}

	GIFRegBITBLTBUF& blit = m_tr.m_blit;

	if (m_tr.end == 0)
	{
		GL_CACHE("Write! %u ...  => 0x%x W:%d F:%s (DIR %d%d), dPos(%d %d) size(%d %d) draw %lld", 0u,
				blit.DBP, blit.DBW, GSUtil::GetPSMName(blit.DPSM),
				m_tr.m_pos.DIRX, m_tr.m_pos.DIRY,
				m_tr.x, m_tr.y, m_tr.w, m_tr.h, ParseDrawSerial());

		if (len >= m_tr.total)
		{
			// received all data in one piece, no need to buffer it
			GSBackQueue::TransferRecord rec;
			rec.blit = blit;
			// The fast path invalidates and selects wi via m_tr.m_blit (the
			// staged path uses the live m_env.BITBLTBUF) — preserved exactly.
			rec.env_blit = blit;
			rec.pos = m_tr.m_pos;
			rec.reg = m_tr.m_reg;
			rec.rect = m_tr.rect;
			if (m_back_records)
			{
				// The incoming GIF packet memory is transient — a queued
				// consumer would read freed data. Stage through the pooled
				// buffer instead (fresh at this point: Init just ran, so any
				// referenced buffer was rotated out). The plan accepts this
				// fast path degrading to a staged copy in record modes.
				memcpy(m_tr.buff, mem, m_tr.total);
				rec.payload = m_tr.buff;
				m_tr_payload_referenced = true;
			}
			else
			{
				rec.payload = mem;
			}
			rec.len = m_tr.total;
			rec.stat_len = len;
			rec.end = m_tr.total;
			rec.total = m_tr.total;
			rec.init_x = m_tr.x;
			rec.init_y = m_tr.y;
			rec.draw_serial = ParseDrawSerial();
			rec.first_slice = true;



			if (m_back_records)
				PushRecord(GSBackQueue::RecordType::Transfer, rec);
			else
				ExecTransferRecord(rec);

			// See FlushWrite: exec cursor is back-side on the split front.
			if (m_mem_target == this)
			{
				m_tr.x = m_exec_tr_x;
				m_tr.y = m_exec_tr_y;
			}
			m_tr.start = m_tr.end = m_tr.total;

			m_env.TRXDIR.XDIR = 3;
			return;
		}
	}

	memcpy(&m_tr.buff[m_tr.end], mem, len);

	m_tr.end += len;

	if (m_tr.end >= m_tr.total)
		FlushWrite();
}

void GSState::ExecDrawRecord(const GSBackQueue::DrawRecord& rec)
{
	// Install the record's state. Inline this re-writes exactly what FlushPrim
	// captured moments ago (and FlushDraw keeps PRIM/m_draw_env/m_context aimed
	// at m_prev_env around this call, so no re-aim is needed); on the back
	// object (GV7-1) this becomes the real staging install, which also aims the
	// draw pointers the way FlushDraw does today.
	std::memcpy(&m_prev_env, &rec.draw_env, sizeof(m_prev_env));
	std::memcpy(&m_env, &rec.next_env, sizeof(m_env));
	m_v = rec.next_v;
	temp_draw_rect = rec.draw_rect;
	temp_native_draw_rect = rec.native_draw_rect;
	const GSVertexBuff saved_vertex=m_vertex;
	const GSIndexBuff saved_index=m_index;
	m_vertex = *rec.vertex;
#if defined(ARCH_ARM64)
	const auto saved_trace=m_fused_trace;
	if(rec.node)m_fused_trace=rec.node->fused_trace;else m_fused_trace.Invalidate();
#endif
	m_index = *rec.index;
	m_backed_up_ctx = rec.backed_up_ctx;
	m_dirty_gs_regs = rec.dirty_gs_regs;
	// Serial install: TC timestamps and the draw heuristics all read s_n, and
	// under pipelining the front's counter has run ahead — the executing
	// draw's serial is the record's. Single object: self-assign.
	s_n = rec.draw_serial;
	m_state_flush_reason = static_cast<GSFlushReason>(rec.flush_reason);
	// Split back: OR the front's one-shot abort edge into the back-owned
	// shuffle state (a level-install would clobber the draw path's own
	// sets/clears). Single object: identity re-install of the live value.
	if (m_split_back)
		m_channel_shuffle_finish |= rec.channel_shuffle_finish;
	else
		m_channel_shuffle_finish = rec.channel_shuffle_finish;
	m_isPackedUV_HackFlag = rec.packed_uv_hack_flag;
	m_draw_priv = rec.priv;

	// On a split back object nobody ran FlushDraw here — aim the draw pointers
	// at the installed draw env exactly as FlushDraw does on the front, and
	// restore after, so non-draw records execute with pointers at m_env like
	// serial execution between draws. On a single object FlushDraw owns both
	// (its restore must stay AFTER FlushPrim's carry-over rebuild).
	if (m_split_back)
	{
		m_draw_env = &m_prev_env;
		PRIM = &m_prev_env.PRIM;
		UpdateContext();
	}

	DrawRecordTail(rec.draw_serial);

	if (m_split_back)
	{
		m_draw_env = &m_env;
		PRIM = &m_env.PRIM;
		UpdateContext();
	}
	*rec.vertex=m_vertex;
	*rec.index=m_index;
	m_vertex=saved_vertex;
#if defined(ARCH_ARM64)
	m_fused_trace=saved_trace;
#endif
	m_index=saved_index;
}
GSBackQueue::DrawPrivRegs GSState::CaptureDrawPrivRegs()
{
	GSBackQueue::DrawPrivRegs priv;
	priv.dispfb_fbp[0] = m_regs->DISP[0].DISPFB.FBP;
	priv.dispfb_fbp[1] = m_regs->DISP[1].DISPFB.FBP;
	priv.display_enabled[0] = m_regs->PMODE.EN1;
	priv.display_enabled[1] = m_regs->PMODE.EN2;
	priv.field_render = m_regs->SMODE2.FFMD && isReallyInterlaced();
	return priv;
}
void GSState::DrawRecordTail(u64 draw_serial)
{
	if (!m_weave || !WeaveTake(draw_serial))
		RunDrawTail(draw_serial);
}

bool GSState::RoundsTexels()
{
	// Texel coordinate rounding
	// Helps Manhunt (lights shining through objects).
	// Can help with some alignment issues when upscaling too, and is for both Software and Hardware renderers.
	// Sometimes hardware doesn't get affected, likely due to the difference in how GPU's handle textures (Persona minimap).
	return PRIM->TME && (GSUtil::GetPrimClass(PRIM->PRIM) == GS_PRIM_CLASS::GS_SPRITE_CLASS || m_vt.m_eq.z) && !BuildsConsolePlane();
}

void GSState::RoundTexels()
{
	if (!PRIM->FST) // STQ's
	{
		const bool is_sprite = GSUtil::GetPrimClass(PRIM->PRIM) == GS_PRIM_CLASS::GS_SPRITE_CLASS;
		// ST's have the lowest 9 bits (or greater depending on exponent difference) rounding down (from hardware tests).
		for (int i = m_index.tail - 1; i >= 0; i--)
		{
			GSVertex* v = &m_vertex.buff[m_index.buff[i]];

			// Only Q on the second vertex is valid
			if (!(i & 1) && is_sprite)
				v->RGBAQ.Q = m_vertex.buff[m_index.buff[i + 1]].RGBAQ.Q;

			int T = std::bit_cast<int>(v->ST.T);
			int Q = std::bit_cast<int>(v->RGBAQ.Q);
			int S = std::bit_cast<int>(v->ST.S);
			const int expS = (S >> 23) & 0xff;
			const int expT = (T >> 23) & 0xff;
			const int expQ = (Q >> 23) & 0xff;
			int max_exp = std::max(expS, expQ);

			u32 mask = CalcMask(expS, max_exp);
			S &= ~mask;
			v->ST.S = std::bit_cast<float>(S);
			max_exp = std::max(expT, expQ);
			mask = CalcMask(expT, max_exp);
			T &= ~mask;
			v->ST.T = std::bit_cast<float>(T);
			Q &= ~0xff;

			if (!is_sprite || (i & 1))
				v->RGBAQ.Q = std::bit_cast<float>(Q);

			m_vt.m_min.t.x = std::min(m_vt.m_min.t.x, (v->ST.S / v->RGBAQ.Q) * (1 << m_context->TEX0.TW));
			m_vt.m_min.t.y = std::min(m_vt.m_min.t.y, (v->ST.T / v->RGBAQ.Q) * (1 << m_context->TEX0.TH));
		}
	}
}

void GSState::RunDrawTail(u64 draw_serial)
{
	const u32 FRAME_FBP=m_context->FRAME.FBP;
	if ((m_draw_priv.dispfb_fbp[0]==FRAME_FBP && m_draw_priv.display_enabled[0]) ||
		(m_draw_priv.dispfb_fbp[1]==FRAME_FBP && m_draw_priv.display_enabled[1]))
		g_perfmon.AddDisplayFramebufferSpriteBlit();
	// If the PSM format of Z is invalid, but it is masked (no write) and ZTST is set to ALWAYS pass (no test, just allow)
	// we can ignore the Z format, since it won't be used in the draw (Star Ocean 3 transitions)
#ifdef ECX_DEVBUILD
	const bool ignoreZ = m_context->ZBUF.ZMSK && m_context->TEST.ZTST == 1;
	if (GSLocalMemory::m_psm[m_context->FRAME.PSM].fmt >= 3 || (GSLocalMemory::m_psm[m_context->ZBUF.PSM].fmt >= 3 && !ignoreZ))
	{
		Console.Warning("GS: Possible invalid draw, Frame PSM %x ZPSM %x", m_context->FRAME.PSM, m_context->ZBUF.PSM);
	}
#endif
	// Update scissor, it may have been modified by a previous draw
	m_env.CTXT[PRIM->CTXT].UpdateScissor();
	m_vt.Update(m_vertex.buff, m_index.buff, m_vertex.tail, m_index.tail, GSUtil::GetPrimClass(PRIM->PRIM));
	const bool weave_watches = m_weave && !WeaveIsRunning();
	if (weave_watches)
		WeaveNote();
#if defined(ARCH_ARM64)
	// Rounding and renderer transforms may mutate referenced vertex bytes.
	// Any carried window belongs to a fresh draw after this point.
	m_fused_trace.Invalidate();
#endif

	if (RoundsTexels())
		RoundTexels();

	// Skip draw if Z test is enabled, but set to fail all pixels.
	const bool skip_draw = (m_context->TEST.ZTE && m_context->TEST.ZTST == ZTST_NEVER);
	m_quad_check_valid = false;
	m_quad_check_valid_shuffle = false;
	m_drawlist.clear();
	m_drawlist_bbox.clear();

	if (GSConfig.ShouldDump(draw_serial, g_perfmon.GetFrame()))
	{
		if (GSConfig.SaveInfo)
		{
			// Only dump registers/vertices if we are drawing.
			// Always dump the transfers since these are relevant for debugging regardless of
			// whether the draw is skipped or not.
			DumpDrawInfo(!skip_draw, !skip_draw, true);
		}

		if (GSConfig.SaveTransferImages)
			DumpTransferImages();
	}

	if (!skip_draw)
		Draw();
	if (weave_watches)
		m_weave->slots[m_weave->order[GSDrawWeave::MAX_LAYERS - 1]].plain = WeaveDrawWasPlain() && !skip_draw;

	g_perfmon.Put(GSPerfMon::Draw, 1);
	g_perfmon.Put(GSPerfMon::Prim, m_index.tail / GSUtil::GetVertexCount(PRIM->PRIM));

	if (GSConfig.ShouldDump(draw_serial, g_perfmon.GetFrame()))
	{
		if (GSConfig.SaveDrawStats)
		{
			m_perfmon_draw = g_perfmon - m_perfmon_draw;
			m_perfmon_draw.Dump(GetDrawDumpPath("%05lld_draw_stats.txt", draw_serial), GSIsHardwareRenderer());
			m_perfmon_draw = g_perfmon;
		}
	}

}

void GSState::EnsureDrawStaging(u32 vertex_count, u32 index_count)
{
	// Grow-only, and sized from the caller's live counts rather than from
	// m_vertex/m_index capacity: the arrays being staged are the pooled node
	// arrays the front object grew, so this object's own buffers are no bound on
	// them. Contents are not preserved — every caller overwrites the full range it
	// asked for before reading it back.
	if (vertex_count > m_draw_vertex_alloc)
	{
		if (m_draw_vertex.buff)
			_aligned_free(m_draw_vertex.buff);

		m_draw_vertex.buff = static_cast<GSVertex*>(_aligned_malloc(sizeof(GSVertex) * vertex_count, 32));
		if (!m_draw_vertex.buff)
		{
			m_draw_vertex_alloc = 0;
			Console.Error("GS: failed to allocate %zu bytes for draw staging vertices.", sizeof(GSVertex) * vertex_count);
			pxFailRel("Memory allocation failed");
		}
		m_draw_vertex_alloc = vertex_count;
	}

	if (index_count > m_draw_index_alloc)
	{
		if (m_draw_index.buff)
			_aligned_free(m_draw_index.buff);

		m_draw_index.buff = static_cast<u16*>(_aligned_malloc(sizeof(u16) * index_count, 32));
		if (!m_draw_index.buff)
		{
			m_draw_index_alloc = 0;
			Console.Error("GS: failed to allocate %zu bytes for draw staging indices.", sizeof(u16) * index_count);
			pxFailRel("Memory allocation failed");
		}
		m_draw_index_alloc = index_count;
	}
}

void GSState::SelectDrawBuffer(int i)
{
	if (i==m_active_buffer_idx) return;
#if defined(ARCH_ARM64)
	m_buffer_fused_trace[m_active_buffer_idx]=m_fused_trace;
#endif
	m_vertex_buffers.inactive[m_active_buffer_idx]=m_vertex;
	m_index_buffers.inactive[m_active_buffer_idx]=m_index;
	m_vertex=m_vertex_buffers.inactive[i];
	m_index=m_index_buffers.inactive[i];
	m_vertex_buffers.inactive[i]={};m_index_buffers.inactive[i]={};
	m_active_buffer_idx=i;
	if (!m_vertex.buff) GrowVertexBuffer();
#if defined(ARCH_ARM64)
	m_fused_trace=m_buffer_fused_trace[i];
#endif
}
void GSState::ResetDrawBuffers()
{
	SelectDrawBuffer(0);
	m_used_buffers_idx=1;m_current_buffer_idx=0;m_recent_buffer_switch=false;
	for (int i=0;i<MAX_DRAW_BUFFERS;i++)
	{
		auto& vb=m_vertex_buffers[i];vb.head=vb.tail=vb.next=vb.xy_tail=0;
		vb.native_mirror.valid_mask=0;vb.native_mirror.bounds_valid=false;
		m_index_buffers[i].tail=0;m_env_buffers[i]={};m_env_buffers[i].m_dirty_regs=0xffff;
	}
	ResetLayers();
}

// Buffers were flushed: tracking starts again when nothing is pending, else it waits for the next flush.
void GSState::ResetLayers()
{
	m_layers.exact = m_layers.enabled && GSConfig.UserHacks_DrawBuffering && m_used_buffers_idx == 1 && m_index.tail == 0;
	m_layers.pieces = 0;
	m_layers.base_start = m_layers.base_end = 0;
	std::fill(std::begin(m_layers.start), std::end(m_layers.start), 0u);
	std::fill_n(m_layers.first_prim[0], 3, 0u);
	if (m_layers.exact)
		m_recent_buffer_switch = true; // the first primitive of the first piece is to be noted too
}

bool GSState::LayerTextureIsApart(const GSDrawBufferEnv& buf) const
{
	const GSDrawingEnvironment& env = buf.m_env;
	if (!env.PRIM.TME)
		return true;

	const GSDrawingContext& ctx = env.CTXT[env.PRIM.CTXT];
	if (ctx.TEX0.TBW == 0 || ctx.TEX1.MXL != 0)
		return false;

	const GSVector4i tex_rect(0, 0, 1 << std::min<u32>(ctx.TEX0.TW, 10), 1 << std::min<u32>(ctx.TEX0.TH, 10));
	const u32 tex_end = GSLocalMemory::GetEndBlockAddress(ctx.TEX0.TBP0, ctx.TEX0.TBW, ctx.TEX0.PSM, tex_rect);
	const u32 frame_start = ctx.FRAME.Block(), z_start = ctx.ZBUF.Block();
	const GSVector4i rect = GSVector4i(0, 0, std::max(buf.draw_rect.z, 1), std::max(buf.draw_rect.w, 1));
	const u32 frame_end = GSLocalMemory::GetEndBlockAddress(frame_start, std::max<u32>(ctx.FRAME.FBW, 1), ctx.FRAME.PSM, rect);
	const u32 z_end = GSLocalMemory::GetEndBlockAddress(z_start, std::max<u32>(ctx.FRAME.FBW, 1), ctx.ZBUF.PSM, rect);

	// A range that wraps around the end of memory is not worth telling apart.
	if (tex_end < ctx.TEX0.TBP0 || frame_end < frame_start || z_end < z_start)
		return false;
	return (tex_end < frame_start || ctx.TEX0.TBP0 > frame_end) && (tex_end < z_start || ctx.TEX0.TBP0 > z_end);
}

// Every pixel the base passes gets its colour and its Z, and nothing of what was there stays.
bool GSState::IsLayerBase(const GSDrawBufferEnv& buf) const
{
	const GSDrawingEnvironment& env = buf.m_env;
	const GSDrawingContext& ctx = env.CTXT[env.PRIM.CTXT];
	const bool all_texels_pass = !ctx.TEST.ATE || ctx.TEST.ATST == ATST_ALWAYS || (ctx.TEST.ATST == ATST_GEQUAL && ctx.TEST.AREF == 0);
	return (!env.PRIM.ABE || (ctx.ALPHA.IsOpaque() && !env.PABE.PABE)) && !env.PRIM.AA1 && all_texels_pass &&
		!ctx.TEST.DATE && ctx.TEST.ZTE && ctx.TEST.ZTST == ZTST_GEQUAL && !ctx.ZBUF.ZMSK && env.SCANMSK.MSK < 2 &&
		LayerTextureIsApart(buf);
}

// A repeat tests Z against its own base, writes none, and touches only what the base has written.
bool GSState::IsLayerRepeat(const GSDrawBufferEnv& buf) const
{
	const GSDrawingEnvironment& env = buf.m_env;
	const GSDrawingContext& ctx = env.CTXT[env.PRIM.CTXT];
	const GSDrawingEnvironment& base_env = m_env_buffers[0].m_env;
	const GSDrawingContext& base = base_env.CTXT[base_env.PRIM.CTXT];
	return env.PRIM.ABE && !env.PRIM.AA1 && !ctx.TEST.DATE && ctx.TEST.ZTE && ctx.TEST.ZTST == ZTST_GEQUAL && ctx.ZBUF.ZMSK &&
		env.SCANMSK.MSK < 2 && ctx.FRAME.FBP == base.FRAME.FBP && ctx.FRAME.FBW == base.FRAME.FBW && ctx.FRAME.PSM == base.FRAME.PSM &&
		ctx.ZBUF.ZBP == base.ZBUF.ZBP && ctx.ZBUF.PSM == base.ZBUF.PSM && !(base.FRAME.FBMSK & ~ctx.FRAME.FBMSK) &&
		ctx.XYOFFSET.U64 == base.XYOFFSET.U64 && LayerTextureIsApart(buf);
}

// The buffer in use is about to be left: is what it got since it was entered a base piece or a true repeat of one?
void GSState::FinishLayerPiece()
{
	if (!m_layers.exact)
		return;

	const int cur = m_current_buffer_idx;
	const u32 begin = m_layers.start[cur], end = m_index.tail;
	if (cur == 0)
	{
		if (end < begin + 3 || m_layers.pieces == LayeredPieces::MAX_PIECES || !IsLayerBase(m_env_buffers[0]) ||
			GSUtil::GetPrimClass(m_env_buffers[0].m_env.PRIM.PRIM) != GS_TRIANGLE_CLASS)
		{
			m_layers.exact = false;
			return;
		}
		m_layers.pieces++;
		m_layers.base_start = begin;
		m_layers.base_end = end;
		return;
	}

	// The base goes on in one piece over primitives that got no repeat, so a repeat is the end of it.
	const u32 count = end - begin;
	if (end < begin || count > m_layers.base_end - m_layers.base_start || !IsLayerRepeat(m_env_buffers[cur]))
	{
		m_layers.exact = false;
		return;
	}

	const GSVertex* const base_vertex = m_vertex_buffers[0].buff;
	const u16* const base_index = m_index_buffers[0].buff + (m_layers.base_end - count);
	const GSVertex* const vertex = m_vertex.buff;
	const u16* const index = m_index.buff + begin;
	u64 differs = 0;
	for (u32 i = 0; i < count; i++)
		differs |= base_vertex[base_index[i]].XYZ.U64 ^ vertex[index[i]].XYZ.U64;
	if (differs)
		m_layers.exact = false;
}

void GSState::BeginLayerPiece()
{
	if (!m_layers.exact)
		return;

	m_layers.start[m_current_buffer_idx] = m_index.tail;

	// A piece of the first repeat is drawn before the older pieces of the second one, and only its end tells
	// that it was other geometry. Sums come out the same in any order, so with two repeats both have to add.
	if (m_current_buffer_idx == 2)
	{
		const auto adds = [](const GSDrawingEnvironment& env) {
			const GIFRegALPHA& alpha = env.CTXT[env.PRIM.CTXT].ALPHA;
			return alpha.A == 0 && alpha.B == 2 && alpha.D == 1 && env.COLCLAMP.CLAMP && !env.PABE.PABE;
		};
		m_layers.exact = adds(m_env_buffers[1].m_env) && adds(m_env);
	}
}

// Called with the first primitive of a piece, whose last vertex has only its position in m_v yet. A repeat may
// always join. A new base may not when it is an older piece once more: equal Z would let the waiting repeats through.
bool GSState::LayerPieceFits(u32 n)
{
	if (m_current_buffer_idx != 0)
		return true;
	if (n != 3 || m_layers.pieces == LayeredPieces::MAX_PIECES)
		return false;

	const u32 oldest = m_env.PRIM.PRIM == GS_TRIANGLEFAN ? m_vertex.head : m_vertex.tail - 2;
	const u32 p[3] = {m_vertex.buff[oldest].XYZ.U32[0], m_vertex.buff[m_vertex.tail - 1].XYZ.U32[0], m_v.XYZ.U32[0]};
	for (u32 i = 0; i < m_layers.pieces; i++)
	{
		const u32* const q = m_layers.first_prim[i];
		if ((p[0] == q[0] || p[0] == q[1] || p[0] == q[2]) && (p[1] == q[0] || p[1] == q[1] || p[1] == q[2]) &&
			(p[2] == q[0] || p[2] == q[1] || p[2] == q[2]))
			return false;
	}
	std::copy_n(p, 3, m_layers.first_prim[m_layers.pieces]);
	return true;
}

void GSState::ResetDrawBufferIdx()
{
#if defined(ARCH_ARM64)
	m_buffer_fused_trace[m_active_buffer_idx]=m_fused_trace;
#endif
	// One buffer, and it is the current one: the loop below keeps it in place and
	// changes nothing but its rects when it is empty.
	if (m_used_buffers_idx == 1 && m_current_buffer_idx == 0) [[likely]]
	{
		SelectDrawBuffer(0);
		if (m_index.tail == 0)
		{
			m_env_buffers[0].draw_rect = GSVector4i::zero();
			m_env_buffers[0].native_draw_rect = GSVector4i::zero();
			m_backed_up_ctx = -1;
			m_dirty_gs_regs = 0;
		}
		else
		{
			m_dirty_gs_regs = m_env_buffers[0].m_dirty_regs;
			temp_draw_rect = m_env_buffers[0].draw_rect;
			temp_native_draw_rect = m_env_buffers[0].native_draw_rect;
		}
		ResetLayers();
		return;
	}

	int entry_ptr = 0;

	for (int i = 0; i < m_used_buffers_idx; i++)
	{
		// There can be situations like VSync where it won't purge the draws, this is bad for us!
		if (m_index_buffers[i].tail > 0 || i == m_current_buffer_idx)
		{
			if (m_index_buffers[i].tail == 0)
			{
				m_env_buffers[i].draw_rect = GSVector4i::zero();
				m_env_buffers[i].native_draw_rect = GSVector4i::zero();
			}

			if (entry_ptr == i && (m_index_buffers[i].tail > 0 || i == m_current_buffer_idx))
			{
				entry_ptr++;
				continue;
			}

			// Hand the pending arrays to the empty slot rather than copying into its own. Slots
			// grow independently, and on the split every flush exchanges a slot's arrays for a
			// pool node's, so the destination's arrays can be smaller than what is pending.
			std::swap(m_vertex_buffers[entry_ptr].buff, m_vertex_buffers[i].buff);
			std::swap(m_vertex_buffers[entry_ptr].buff_copy, m_vertex_buffers[i].buff_copy);
			std::swap(m_vertex_buffers[entry_ptr].maxcount, m_vertex_buffers[i].maxcount);
			std::swap(m_index_buffers[entry_ptr].buff, m_index_buffers[i].buff);

			m_vertex_buffers[entry_ptr].native_mirror = m_vertex_buffers[i].native_mirror;
			m_buffer_fused_trace[entry_ptr]=m_buffer_fused_trace[i];
			m_vertex_buffers[entry_ptr].head = m_vertex_buffers[i].head;
			m_vertex_buffers[entry_ptr].tail = m_vertex_buffers[i].tail;
			m_vertex_buffers[entry_ptr].next = m_vertex_buffers[i].next;

			m_index_buffers[entry_ptr].tail = m_index_buffers[i].tail;

			if (m_vertex_buffers[entry_ptr].tail != 0)
			{
				memcpy(m_vertex_buffers[entry_ptr].xy, m_vertex_buffers[i].xy, sizeof(m_vertex_buffers[i].xy));
				m_vertex_buffers[entry_ptr].xyhead = m_vertex_buffers[i].xyhead;
				m_vertex_buffers[entry_ptr].xy_tail = m_vertex_buffers[i].xy_tail;
			}
			else
			{
				m_vertex_buffers[entry_ptr].xy_tail = 0;
			}

			memcpy(&m_env_buffers[entry_ptr], &m_env_buffers[i], sizeof(m_env_buffers[i]));


			if (i == m_current_buffer_idx)
				m_current_buffer_idx = entry_ptr;

			entry_ptr++;
		}

		if (i != (entry_ptr - 1))
		{
			m_index_buffers[i].tail = 0;
			memset(&m_env_buffers[i], 0, sizeof(GSDrawBufferEnv));
			m_vertex_buffers[i].head = m_vertex_buffers[i].tail = m_vertex_buffers[i].next = 0;
			m_vertex_buffers[i].xy_tail = 0;
		}
	}

	if (entry_ptr == 0)
	{
		m_used_buffers_idx = 1;
		m_current_buffer_idx = 0;
	}
	else
	{
		m_used_buffers_idx = std::max(1, entry_ptr);
	}

	SelectDrawBuffer(m_current_buffer_idx);

	if (m_index.tail == 0)
	{
		m_backed_up_ctx = -1;
		m_dirty_gs_regs = 0;
	}
	else
	{
		m_dirty_gs_regs = m_env_buffers[m_current_buffer_idx].m_dirty_regs;
		temp_draw_rect = m_env_buffers[m_current_buffer_idx].draw_rect;
		temp_native_draw_rect = m_env_buffers[m_current_buffer_idx].native_draw_rect;
	}
	ResetLayers();
}

void GSState::FlushBuffers(bool flush_base_only, bool use_flush_reason, GSFlushReason flush_reason)
{
	// Draw by reference. With buffering off there is one buffer and its draw's
	// environment is already in m_prev_env (the kick's first-primitive snapshot),
	// so the copy in and the copy back that the loop below makes are both the
	// identity -- except for what the draw itself writes into m_prev_env, which is
	// SCANMSK (the GSC_IRem hook and the split's repeat of it), restored here as
	// the copy back used to.
	if (m_used_buffers_idx == 1 && m_current_buffer_idx == 0 && !GSConfig.UserHacks_DrawBuffering) [[likely]]
	{
		if (m_index_buffers[0].tail == 0)
			return;

		SelectDrawBuffer(0);
		m_backed_up_ctx = m_env_buffers[0].m_backed_up_ctx;
		m_dirty_gs_regs = m_env_buffers[0].m_dirty_regs;
		temp_draw_rect = m_env_buffers[0].draw_rect;
		temp_native_draw_rect = m_env_buffers[0].native_draw_rect;

		const GIFRegSCANMSK scanmsk = m_prev_env.SCANMSK;

		FlushDraw(use_flush_reason ? flush_reason : GSFlushReason::CONTEXTCHANGE);

		SelectDrawBuffer(0);
		m_prev_env.SCANMSK = scanmsk;
		return;
	}

	const int current_idx = m_current_buffer_idx;
	bool restore_env = false;

	if (m_used_buffers_idx > 0)
	{
		if (m_used_buffers_idx > 1)
		{
			restore_env = true;
			memcpy(&m_temp_env, &m_env, sizeof(m_env));
		}
		else if (m_index_buffers[0].tail == 0)
			return;

		const int max_flushes = flush_base_only ? 1 : m_used_buffers_idx;
		for (int i = 0; i < max_flushes; i++)
		{
			m_current_buffer_idx = i;

			SelectDrawBuffer(m_current_buffer_idx);
			m_backed_up_ctx = m_env_buffers[m_current_buffer_idx].m_backed_up_ctx;
			m_dirty_gs_regs = m_env_buffers[m_current_buffer_idx].m_dirty_regs;
			temp_draw_rect = m_env_buffers[m_current_buffer_idx].draw_rect;
			temp_native_draw_rect = m_env_buffers[m_current_buffer_idx].native_draw_rect;

			std::memcpy(&m_prev_env, &m_env_buffers[m_current_buffer_idx].m_env, 88);
			std::memcpy(&m_prev_env.CTXT[0], &m_env_buffers[m_current_buffer_idx].m_env.CTXT[0], 96);
			std::memcpy(&m_prev_env.CTXT[1], &m_env_buffers[m_current_buffer_idx].m_env.CTXT[1], 96);

			const int ctx = m_env_buffers[m_current_buffer_idx].m_backed_up_ctx;
			std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env_buffers[i].m_env.CTXT[ctx].offset, sizeof(m_env_buffers[i].m_env.CTXT[ctx].offset));
			std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env_buffers[i].m_env.CTXT[ctx].scissor, sizeof(m_env_buffers[i].m_env.CTXT[ctx].scissor));

			if ((i + 1) < m_used_buffers_idx)
			{
				const int next_backed_ctx = m_env_buffers[m_current_buffer_idx + 1].m_backed_up_ctx;

				if (next_backed_ctx < 0)
					continue;

				std::memcpy(&m_env, &m_env_buffers[m_current_buffer_idx + 1].m_env, 88);
				std::memcpy(&m_env.CTXT[0], &m_env_buffers[m_current_buffer_idx + 1].m_env.CTXT[0], 96);
				std::memcpy(&m_env.CTXT[1], &m_env_buffers[m_current_buffer_idx + 1].m_env.CTXT[1], 96);
			}
			else if (restore_env)
				memcpy(&m_env, &m_temp_env, sizeof(m_env));

			if (use_flush_reason && (i == current_idx || flush_reason == VSYNC))
				FlushDraw(flush_reason);
			else
				FlushDraw(GSFlushReason::CONTEXTCHANGE);
		}
	}

	// Restore the environment
	m_current_buffer_idx = current_idx;
	SelectDrawBuffer(m_current_buffer_idx);

	const int ctx = std::max(0,m_env_buffers[m_current_buffer_idx].m_backed_up_ctx);
	std::memcpy(&m_prev_env, &m_env_buffers[m_current_buffer_idx].m_env, 88);
	std::memcpy(&m_prev_env.CTXT[0], &m_env_buffers[m_current_buffer_idx].m_env.CTXT[0], 96);
	std::memcpy(&m_prev_env.CTXT[1], &m_env_buffers[m_current_buffer_idx].m_env.CTXT[1], 96);
	std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env_buffers[m_current_buffer_idx].m_env.CTXT[ctx].offset, sizeof(m_env_buffers[m_current_buffer_idx].m_env.CTXT[ctx].offset));
	std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env_buffers[m_current_buffer_idx].m_env.CTXT[ctx].scissor, sizeof(m_env_buffers[m_current_buffer_idx].m_env.CTXT[ctx].scissor));
}

void GSState::PushBuffer()
{
	// Just in case it tries to overflow.
	if (m_used_buffers_idx >= MAX_DRAW_BUFFERS)
	{
		FlushBuffers(false, false);
		ResetDrawBufferIdx();
		return;
	}

	if (m_used_buffers_idx < MAX_DRAW_BUFFERS)
	{
		SelectDrawBuffer(m_used_buffers_idx);

		const u32 base = m_vertex_buffers[m_current_buffer_idx].head;
		const u32 copy_amt = m_vertex_buffers[m_current_buffer_idx].tail - base;

		m_vertex.tail = 0;

		if (copy_amt)
			memcpy(m_vertex.buff, &m_vertex_buffers[m_current_buffer_idx].buff[base], sizeof(GSVertex) * copy_amt);

		m_vertex.head = 0;
		m_vertex.next = 0;
		m_vertex.tail += copy_amt;

		if (copy_amt)
		{
			for (u32 i = 0; i < copy_amt; i++)
			{
				const u32 src = ((m_vertex_buffers[m_current_buffer_idx].xy_tail - copy_amt) + i) & 3;
				m_vertex.xy[i & 3] = m_vertex_buffers[m_current_buffer_idx].xy[src];
				m_vertex.xy_tail++;

				if (i == 0)
					m_vertex.xyhead = m_vertex_buffers[m_current_buffer_idx].xyhead;
			}
		}
		else
			m_vertex.xy_tail = 0;

		m_current_buffer_idx = m_used_buffers_idx;
		m_backed_up_ctx=-1;
		temp_draw_rect = GSVector4i::zero();
		temp_native_draw_rect = GSVector4i::zero();
		m_dirty_gs_regs = 0;
		m_used_buffers_idx++;
		m_recent_buffer_switch = true;
	}
}

bool GSState::CanBufferNewDraw()
{
	if (!GSConfig.UserHacks_DrawBuffering)
		return false;

	GSDrawingContext& cur_context = m_env.CTXT[m_env.PRIM.CTXT];
	GSDrawingContext& base_context = m_env_buffers[0].m_env.CTXT[m_env_buffers[0].m_env.PRIM.CTXT];

	// If the base draw isn't writing to the Z buffer, but following draws do, we can't use it.
	// Also the base draw needs to be solid, not an alpha blend.
	if (base_context.ZBUF.ZMSK || cur_context.FRAME.FBP != base_context.FRAME.FBP || cur_context.ZBUF.ZBP != base_context.ZBUF.ZBP || (m_env_buffers[0].m_env.PRIM.TME &&
		(base_context.TEX0.TFX > TFX_DECAL || (m_env_buffers[0].m_env.PRIM.ABE && !base_context.TEX0.TCC && m_v.RGBAQ.A != 128))) ||
		((base_context.TEST.ATE && base_context.TEST.ATST > ATST_ALWAYS && base_context.TEST.AREF != 0) && (base_context.TEST.AFAIL & AFAIL_FB_ONLY) == AFAIL_KEEP))
	{
		// Incompatible base.
		return false;
	}

	// If the base ends up blending with Ad, we might have draws in the wrong order, as it could be relying on the new data.
	// Let it reorient. (Jak water)
	if (m_env_buffers[0].m_env.PRIM.ABE && base_context.ALPHA.C == 1)
		return false;

	// Find any previous context which matches.
	for (int i = 0; i < m_used_buffers_idx; i++)
	{
		const int ctx = m_env.PRIM.CTXT;
		if (ctx != m_env_buffers[i].m_env.PRIM.CTXT)
			continue;

		if (!std::memcmp(&m_env_buffers[i].m_env, &m_env, 88))
		{
			GSDrawingEnvironment& buffered_ctx = m_env_buffers[i].m_env;
			if (m_index_buffers[i].tail > m_index_buffers[0].tail)
				return false;

			if (buffered_ctx.CTXT[ctx].SCISSOR.U64 ^ cur_context.SCISSOR.U64)
				continue;

			if (m_env.PRIM.FGE && buffered_ctx.FOGCOL != m_env.FOGCOL)
				continue;

			if (m_env.PRIM.TME)
			{
				u64 mask = 0x1fffffffffull; // TBP0 TBW PSM TW TH TCC TFX
				if ((cur_context.TEX0.PSM & 0x7) >= 3)
					mask |= 0x1f78000000000000ull; // CPSM CSA

				if ((buffered_ctx.CTXT[ctx].TEX0.U64 ^ cur_context.TEX0.U64) & mask)
					continue;

				const u64 clamp_mask = 0xFULL | (buffered_ctx.CTXT[ctx].CLAMP.WMS > 1 ? (0xFFFFFULL << 4) : 0) | (buffered_ctx.CTXT[ctx].CLAMP.WMT > 1 ? (0xFFFFFULL << 24) : 0);
				if ((buffered_ctx.CTXT[ctx].CLAMP.U64 ^ cur_context.CLAMP.U64) & clamp_mask)
					continue;
				if (GSLocalMemory::m_psm[cur_context.TEX0.PSM].trbpp != 32 && buffered_ctx.TEXA.U64 ^ m_env.TEXA.U64)
					continue;
				if (buffered_ctx.CTXT[ctx].TEX1.U32[0] ^ cur_context.TEX1.U32[0])
					continue;
				if (buffered_ctx.CTXT[ctx].TEX1.MXL != cur_context.TEX1.MXL)
					continue;

				if (cur_context.TEX1.MXL)
				{
					if (buffered_ctx.CTXT[ctx].TEX1.U32[1] ^ cur_context.TEX1.U32[1])
						continue;
					if (buffered_ctx.CTXT[ctx].MIPTBP1.U64 ^ cur_context.MIPTBP1.U64)
						continue;
					if (cur_context.TEX1.MXL > 3 && buffered_ctx.CTXT[ctx].MIPTBP2.U64 ^ cur_context.MIPTBP2.U64)
						continue;
				}
			}
			if (buffered_ctx.CTXT[ctx].FRAME.U64 ^ cur_context.FRAME.U64)
				continue;
			if (buffered_ctx.CTXT[ctx].XYOFFSET.U64 ^ cur_context.XYOFFSET.U64)
				continue;
			if (buffered_ctx.CTXT[ctx].ZBUF.U64 ^ cur_context.ZBUF.U64)
				continue;
			if (buffered_ctx.PRIM.ABE && buffered_ctx.CTXT[ctx].ALPHA.U64 ^ cur_context.ALPHA.U64)
				continue;
			if (buffered_ctx.CTXT[ctx].FBA.FBA != cur_context.FBA.FBA)
				continue;
			if (buffered_ctx.CTXT[ctx].TEST.U32[0] ^ cur_context.TEST.U32[0])
				continue;

			if (buffered_ctx.DTHE.DTHE != m_env.DTHE.DTHE || (m_env.DTHE.DTHE && buffered_ctx.DIMX.U64 ^ m_env.DIMX.U64))
				continue;
			if (buffered_ctx.COLCLAMP.CLAMP != m_env.COLCLAMP.CLAMP)
				continue;

			if (i != m_current_buffer_idx)
			{
				FinishLayerPiece();
				if (!m_layers.exact && i != ((m_current_buffer_idx + 1) % m_used_buffers_idx))
				{
					if (i == 1 && !m_env_buffers[i].draw_rect.eq(m_env_buffers[0].draw_rect))
					{
						FlushWrite();
						const bool base_only = m_env_buffers[i].draw_rect.rintersect(m_env_buffers[0].draw_rect).rempty();
						FlushBuffers(base_only, false);
						ResetDrawBufferIdx();
						if (!base_only)
							break;
						else
						{
							i = -1;
							continue;
						}
					}
					else
						return false;
				}

				// We found a matching draw
				SelectDrawBuffer(i);

				const u32 copy_amt = m_vertex_buffers[m_current_buffer_idx].tail - m_vertex_buffers[m_current_buffer_idx].head;

				m_recent_buffer_switch = m_vertex.tail == m_vertex.head;
				if (m_index.tail)
					m_vertex.tail = m_index.buff[m_index.tail - 1] + 1;
				else
					m_vertex.tail = 0;

				if (copy_amt)
					memcpy(&m_vertex.buff[m_vertex.tail], &m_vertex_buffers[m_current_buffer_idx].buff[m_vertex_buffers[m_current_buffer_idx].head], sizeof(GSVertex) * copy_amt);

				m_vertex.head = m_vertex.tail;
				m_vertex.next = m_vertex.head;
				m_vertex.tail += copy_amt;
				m_backed_up_ctx = m_env_buffers[i].m_backed_up_ctx;
				temp_draw_rect = m_env_buffers[i].draw_rect;
				temp_native_draw_rect = m_env_buffers[i].native_draw_rect;
				m_env_buffers[i].m_dirty_regs = 0;
				std::memcpy(&m_prev_env, &m_env_buffers[i].m_env, 88);
				std::memcpy(&m_prev_env.CTXT[0], &m_env_buffers[i].m_env.CTXT[0], 96);
				std::memcpy(&m_prev_env.CTXT[1], &m_env_buffers[i].m_env.CTXT[1], 96);
				std::memcpy(&m_prev_env.CTXT[ctx].offset, &m_env_buffers[i].m_env.CTXT[ctx].offset, sizeof(m_env_buffers[i].m_env.CTXT[ctx].offset));
				std::memcpy(&m_prev_env.CTXT[ctx].scissor, &m_env_buffers[i].m_env.CTXT[ctx].scissor, sizeof(m_env_buffers[i].m_env.CTXT[ctx].scissor));

				UpdateContext();

				if (copy_amt)
				{
					for (u32 i = 0; i < copy_amt; i++)
					{
						const u32 src = ((m_vertex_buffers[m_current_buffer_idx].xy_tail - copy_amt) + i) & 3;
						m_vertex.xy[m_vertex.xy_tail & 3] = m_vertex_buffers[m_current_buffer_idx].xy[src];
						m_vertex.xy_tail++;

						if (i == 0)
							m_vertex.xyhead = m_vertex_buffers[m_current_buffer_idx].xyhead;
					}

					// The copied entries' outcodes were computed under the source
					// buffer's env; this buffer's env was just restored above.
					InvalidateNativeMirror();
				}
				else
					m_vertex.xy_tail = 0;

				m_current_buffer_idx = i;
				BeginLayerPiece();
			}

			m_dirty_gs_regs = 0;

			return true;
		}
	}

	// If we didn't find an existing one and we have no room, we need to flush.
	if (m_used_buffers_idx >= MAX_DRAW_BUFFERS)
		return false;

	if (m_env.PRIM.PRIM != m_env_buffers[0].m_env.PRIM.PRIM || GSUtil::GetPrimClass(m_env.PRIM.PRIM) != GS_TRIANGLE_CLASS) return false;

	// We've gone out of order.
	if (m_used_buffers_idx > 1 && m_current_buffer_idx != m_used_buffers_idx - 1)
		return false;

	if (m_env.PRIM.TME && m_env_buffers[0].m_env.PRIM.TME && cur_context.TEX0.TBP0 == base_context.TEX0.TBP0)
		return false;

	// This is really gross looking, I'm sorry.Trying to catch cases where Z testing isn't on an appropriate settting, or the draw is too opaque to be a buffered blend.
	if (!cur_context.TEST.ZTE || cur_context.TEST.ZTST != ZTST_GEQUAL || !m_env.PRIM.ABE ||
		(m_env.PRIM.ABE && ((cur_context.ALPHA.A == 0 && cur_context.ALPHA.B == 1 && cur_context.ALPHA.C == 0 && cur_context.ALPHA.D == 1 && (cur_context.TEX0.TFX != TFX_MODULATE || m_v.RGBAQ.A > 120)) ||
							 cur_context.ALPHA.IsOpaque() || (cur_context.ALPHA.C == 2 && cur_context.ALPHA.FIX > 120))))
		return false;

	FinishLayerPiece();
	PushBuffer();
	BeginLayerPiece();

	return true;
}

void GSState::SetDrawBufferEnv()
{
	GSDrawBufferEnv& buf = m_env_buffers[m_current_buffer_idx];

	if (GSConfig.UserHacks_DrawBuffering)
		memcpy(&buf.m_env, &m_env, sizeof(GSDrawingEnvironment));

	buf.m_backed_up_ctx = m_backed_up_ctx;
}

void GSState::SetDrawBuffDirty()
{
	if (GSConfig.UserHacks_DrawBuffering) m_env_buffers[m_current_buffer_idx].m_env=m_prev_env;
	m_env_buffers[m_current_buffer_idx].m_backed_up_ctx=m_backed_up_ctx;
	m_env_buffers[m_current_buffer_idx].m_dirty_regs = m_dirty_gs_regs;
	m_env_buffers[m_current_buffer_idx].draw_rect = temp_draw_rect;
	m_env_buffers[m_current_buffer_idx].native_draw_rect = temp_native_draw_rect;
}

void GSState::FlushDrawBuffered(GSFlushReason reason)
{
	FlushWrite();

	if (m_index.tail > 0)
	{
		// Unless Vsync really needs the pending draw, don't do it when VSync happens as it can really screw up our heuristics when looking ahead.
		if (reason == VSYNC)
		{
			GSDrawingContext* draw_ctx = &m_prev_env.CTXT[m_prev_env.PRIM.CTXT];
			const u32 start_bp = GSLocalMemory::GetStartBlockAddress(draw_ctx->FRAME.Block(), draw_ctx->FRAME.FBW, draw_ctx->FRAME.PSM, temp_draw_rect);
			const u32 end_bp = GSLocalMemory::GetEndBlockAddress(draw_ctx->FRAME.Block(), draw_ctx->FRAME.FBW, draw_ctx->FRAME.PSM, temp_draw_rect);
			bool needs_flush[2] = {PCRTCDisplays.PCRTCDisplays[0].enabled, PCRTCDisplays.PCRTCDisplays[1].enabled};

			if (PCRTCDisplays.PCRTCDisplays[1].enabled)
			{
				const u32 out_start_bp = GSLocalMemory::GetStartBlockAddress(PCRTCDisplays.PCRTCDisplays[1].Block(), PCRTCDisplays.PCRTCDisplays[1].FBW, PCRTCDisplays.PCRTCDisplays[1].PSM, PCRTCDisplays.PCRTCDisplays[1].framebufferRect);
				const u32 out_end_bp = GSLocalMemory::GetEndBlockAddress(PCRTCDisplays.PCRTCDisplays[1].Block(), PCRTCDisplays.PCRTCDisplays[1].FBW, PCRTCDisplays.PCRTCDisplays[1].PSM, PCRTCDisplays.PCRTCDisplays[1].framebufferRect);

				if (out_start_bp > end_bp || out_end_bp < start_bp)
					needs_flush[1] = false;
			}

			if (PCRTCDisplays.PCRTCDisplays[0].enabled)
			{
				const u32 out_start_bp = GSLocalMemory::GetStartBlockAddress(PCRTCDisplays.PCRTCDisplays[0].Block(), PCRTCDisplays.PCRTCDisplays[0].FBW, PCRTCDisplays.PCRTCDisplays[0].PSM, PCRTCDisplays.PCRTCDisplays[0].framebufferRect);
				const u32 out_end_bp = GSLocalMemory::GetEndBlockAddress(PCRTCDisplays.PCRTCDisplays[0].Block(), PCRTCDisplays.PCRTCDisplays[0].FBW, PCRTCDisplays.PCRTCDisplays[0].PSM, PCRTCDisplays.PCRTCDisplays[0].framebufferRect);

				if (out_start_bp > end_bp || out_end_bp < start_bp)
					needs_flush[0] = false;
			}

			if (!needs_flush[0] && !needs_flush[1])
			{
				return;
			}
		}
		m_state_flush_reason = reason;

		// Used to prompt the current draw that it's modifying its own CLUT.
		CheckCLUTValidity(m_prev_env.PRIM.PRIM);

		m_draw_env = &m_prev_env;
		PRIM = &m_prev_env.PRIM;
		UpdateContext();
		FlushPrim();
		m_draw_env = &m_env;
		PRIM = &m_env.PRIM;
		UpdateContext();
		m_backed_up_ctx = -1;
		m_dirty_gs_regs = 0;
		temp_draw_rect = GSVector4i::zero();
	}

	m_state_flush_reason = GSFlushReason::UNKNOWN;
}

__fi bool GSState::CheckOverlapVerts(u32 n)
{
	if (!m_recent_buffer_switch || !GSConfig.UserHacks_DrawBuffering)
		return false;

	return CheckOverlapVertsSlow(n);
}
__noinline bool GSState::CheckOverlapVertsSlow(u32 n)
{
	if (((m_vertex.tail + 1) - m_vertex.head) == n)
	{
		m_recent_buffer_switch = false;

		if (m_used_buffers_idx == 1 && m_layers.exact)
			LayerPieceFits(n);

		if (m_used_buffers_idx > 1)
		{
			if (m_layers.exact)
				return !LayerPieceFits(n);
			// Bases already went ahead of their repeats, so nothing may join them after one that is not a repeat.
			if (!m_layers.exact && m_layers.pieces > 1 && m_current_buffer_idx == 0)
				return true;

			const GSVertex* v = &m_vertex.buff[0];
			GSVector2i cur_verts[3];

			GSVector4i new_area = GSVector4i(m_v.XYZ.X - m_context->XYOFFSET.OFX, m_v.XYZ.Y - m_context->XYOFFSET.OFY).xyxy();
			cur_verts[0] = GSVector2i(new_area.x, new_area.y);

			for (u32 i = 0; i < (n - 1); i++)
			{
				const int pos = (m_vertex.tail - 1) - i;

				GSVector2i prev_vert;
				if (m_env.PRIM.PRIM == GS_TRIANGLEFAN && i == (n - 2))
					prev_vert = GSVector2i(v[m_vertex.head].XYZ.X - m_context->XYOFFSET.OFX, v[m_vertex.head].XYZ.Y - m_context->XYOFFSET.OFY);
				else
					prev_vert = GSVector2i(v[pos].XYZ.X - m_context->XYOFFSET.OFX, v[pos].XYZ.Y - m_context->XYOFFSET.OFY);

				cur_verts[i + 1] = prev_vert;

				new_area.x = std::min(new_area.x, prev_vert.x);
				new_area.z = std::max(new_area.z, prev_vert.x);
				new_area.y = std::min(new_area.y, prev_vert.y);
				new_area.w = std::max(new_area.w, prev_vert.y);
			}

			if (m_index.tail > 0)
			{
				u32 matching_verts = 0;
				for (u32 i = 0; i < n; i++)
				{
					const u32 pos = m_index.buff[(m_index.tail - n) + i];
					const GSVector2i prev_vert = GSVector2i(v[pos].XYZ.X - m_context->XYOFFSET.OFX, v[pos].XYZ.Y - m_context->XYOFFSET.OFY);

					for (u32 j = 0; j < n; j++)
					{
						if (cur_verts[j] == prev_vert)
						{
							matching_verts++;
							continue;
						}
					}
				}

				if (matching_verts == n - 1)
					return false;
			}

			new_area = new_area.sra32<4>();
			new_area = new_area.rintersect(m_context->scissor.in);

			// Both operands are native-pixel footprints of the same PS2 geometry, so
			// the answer cannot depend on the upscale. new_area already is one -- it
			// is built from the raw window coordinates and shifted, at every scale.
			// The buffered rect is native_draw_rect rather than draw_rect, which
			// above native keeps its raw sub-texel extent and takes every prim the
			// finer cull grid let through, including the ones that paint no native
			// pixel at all. See GSVertexKernels::PrimNativeDrawRect; at native
			// resolution the two rects are the same value, so the kick does not
			// spend anything keeping a second copy of it and this reads draw_rect.
			const GSDrawBufferEnv& cur_buf = m_env_buffers[m_current_buffer_idx];
			const GSVector4i cur_rect = m_track_native_draw_rect ? cur_buf.native_draw_rect : cur_buf.draw_rect;
			if (new_area.rintersect(cur_rect).eq(new_area))
				return true;

			if (m_current_buffer_idx < (m_used_buffers_idx - 1))
			{
				const GSDrawBufferEnv& next_buf = m_env_buffers[m_current_buffer_idx + 1];
				const GSDrawingEnvironment& next_env = next_buf.m_env;
				const GSVector4i next_rect = m_track_native_draw_rect ? next_buf.native_draw_rect : next_buf.draw_rect;
				if (next_env.CTXT[next_env.PRIM.CTXT].TEST.ATE && next_env.CTXT[next_env.PRIM.CTXT].TEST.ATST > ATST_ALWAYS && !new_area.rintersect(next_rect).rempty())
					return true;
			}
		}

		/*const GSVertex* v = &m_vertex.buff[0];

		GSVector4i new_area = GSVector4i(m_v.XYZ.X - m_context->XYOFFSET.OFX, m_v.XYZ.Y - m_context->XYOFFSET.OFY).xyxy();
		for (u32 i = 0; i < (n - 1); i++)
		{
			const int pos = m_index.buff[(m_index.tail - 1) - i];
			GSVector2i pre_vert = GSVector2i(v[pos].XYZ.X - m_context->XYOFFSET.OFX, v[pos].XYZ.Y - m_context->XYOFFSET.OFY);
			new_area.x = std::min(new_area.x, pre_vert.x);
			new_area.z = std::max(new_area.z, pre_vert.x);
			new_area.y = std::min(new_area.y, pre_vert.y);
			new_area.w = std::max(new_area.w, pre_vert.y);
		}
		new_area = new_area.sra32<4>();

		if (new_area.rintersect(temp_draw_rect).eq(new_area))
		{
			const int end_pos = m_index.tail - (n - 1);
			//Need to check if it's already drawn at this vector with this setup, if it has, it means one of the other draws might be drawing over it, which is a bad time for us, so best check.
			for (int j = 0; j < end_pos; j+=n)
			{
				if (v[m_index.buff[j]].XYZ.X == m_v.XYZ.X && v[m_index.buff[j]].XYZ.Y == m_v.XYZ.Y)
				{
					int min_point = std::max(j - 2, 0);
					int match = 0;

					for (int k = min_point; k < (min_point + 5); k++)
					{
						if (k == j)
							continue;

						if (v[m_index.buff[k]].XYZ.X == v[m_vertex.tail - 2].XYZ.X && v[m_index.buff[k]].XYZ.Y == v[m_vertex.tail - 2].XYZ.Y)
							match |= 1;
						if (v[m_index.buff[k]].XYZ.X == v[m_vertex.tail - 1].XYZ.X && v[m_index.buff[k]].XYZ.Y == v[m_vertex.tail - 1].XYZ.Y)
							match |= 2;
					}

					if (match)
						return true;
				}
			}
		}*/
	}
	return false;
}


template<u32 prim> void GSState::BeforeBufferedVertex()
{
    if constexpr(prim!=GS_INVALID)
        if(CheckOverlapVerts(NumIndicesForPrim(prim)))
        {
            Flush(GSFlushReason::AUTOFLUSH);
            CheckOverlapVerts(NumIndicesForPrim(prim)); // the same primitive now begins the first piece
        }
}
template<u32 prim> void GSState::FinishBufferedVertex(u32 previous_tail,u64 previous_serial)
{
    if(!m_track_native_draw_rect || prim==GS_INVALID)return;
    constexpr u32 n=NumIndicesForPrim(prim);
    constexpr int primclass=GSUtil::GetPrimClass(prim);
    if(m_index.tail<n || (m_index.tail==previous_tail && ParseDrawSerial()==previous_serial))return;
    // The window positions the primitive was accepted with, as chunks take them: XYOFFSET may have moved since.
    GSVector4i bbox=m_vertex.xy[(m_vertex.xy_tail-1)&3];
    for(u32 i=1;i<n;i++)
        bbox=bbox.runion(prim==GS_TRIANGLEFAN&&i==2?m_vertex.xyhead:m_vertex.xy[(m_vertex.xy_tail-1-i)&3]);
    const bool aa1=PRIM->AA1 && IsCoverageAlphaSupported();
    bbox=GSVertexKernels::RoundCullRect<primclass>(bbox,m_cull_grid,aa1);
    const auto rect=GSVertexKernels::PrimNativeDrawRectOrNone<primclass>(bbox);
    temp_native_draw_rect=(m_index.tail==n?rect:temp_native_draw_rect.runion(rect)).rintersect(m_context->scissor.in);
}
template<u32 prim,u32 adc,bool auto_flush,bool fog>
void GSState::BufferedPackedXYZ(const GIFPackedReg* r)
{
    const bool skip=adc||(fog?r->XYZF2.Skip():r->XYZ2.Skip());
    if(!skip || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM)!=GSUtil::GetPrimClass(m_env.PRIM.PRIM) ||
        (m_dirty_gs_regs&(1<<DIRTY_REG_XYOFFSET)))CheckFlushes();
    m_v.XYZ.X=r->XYZ2.X;m_v.XYZ.Y=r->XYZ2.Y;
    BeforeBufferedVertex<prim>();const auto previous_tail=m_index.tail;const auto previous_serial=ParseDrawSerial();
    if constexpr(fog)GIFPackedRegHandlerXYZF2<prim,adc,auto_flush>(r);
    else GIFPackedRegHandlerXYZ2<prim,adc,auto_flush>(r);
    FinishBufferedVertex<prim>(previous_tail,previous_serial);
}
template<u32 prim,u32 adc,bool auto_flush,bool fog>
void GSState::BufferedRegXYZ(const GIFReg* r)
{
    if(!adc || GSUtil::GetPrimClass(m_prev_env.PRIM.PRIM)!=GSUtil::GetPrimClass(m_env.PRIM.PRIM) ||
        (m_dirty_gs_regs&(1<<DIRTY_REG_XYOFFSET)))CheckFlushes();
    m_v.XYZ.X=r->XYZ.X;m_v.XYZ.Y=r->XYZ.Y;
    BeforeBufferedVertex<prim>();const auto previous_tail=m_index.tail;const auto previous_serial=ParseDrawSerial();
    if constexpr(fog)GIFRegHandlerXYZF2<prim,adc,auto_flush>(r);
    else GIFRegHandlerXYZ2<prim,adc,auto_flush>(r);
    FinishBufferedVertex<prim>(previous_tail,previous_serial);
}
template<u32 prim,GSVertexKernels::PackedLayout layout,bool auto_flush>
void GSState::BufferedPackedLayout(const GIFPackedReg* r,u32 size)
{
    CheckFlushes();
    const u32 stride=GSVertexKernels::LayoutStride<layout>(m_packed_layout);
    const u32 count=size/stride;
    if constexpr(prim==GS_TRIANGLESTRIP || prim==GS_TRIANGLELIST || prim==GS_SPRITE)
        KickPackedAllScale<prim,layout,auto_flush>(r,count);
    else
    {
        const auto depth=GetDepthClampMode();
        for(u32 i=0;i<count;i++)
        {
            u64 uvfog;std::memcpy(&uvfog,&m_v.UV,sizeof(uvfog));
            KickAllScaleOne<prim,layout,auto_flush>(r+i*stride,uvfog,depth);
        }
    }
    if constexpr(GSVertexKernels::LayoutIsContiguousTriple(layout)) m_q=r[size-3].STQ.Q;
    if constexpr(layout==GSVertexKernels::PackedLayout::PairUVXYZ2 || layout==GSVertexKernels::PackedLayout::UvTripleXYZF2)
        if(GSConfig.UserHacks_ForceEvenSpritePosition)m_isPackedUV_HackFlag=true;
}
template<u32 prim,GSCarryingVertex::Layout layout,bool auto_flush>
constexpr GSState::GIFPackedRegHandlerC GSState::BufferedCarryingHandlerOrNull()
{
    if constexpr(CarryingHandlerOrNull<prim,layout,auto_flush>()!=nullptr)
        return &GSState::BufferedPackedLayout<prim,GSCarryingVertex::KernelLayout(layout),auto_flush>;
    else return nullptr;
}
template<bool auto_flush,bool sprites_only> void GSState::SetBufferedPrimHandlers()
{
    constexpr bool non_sprite_af=auto_flush&&!sprites_only;
#define BUFFERED(P,AF) \
 m_fpGIFPackedRegHandlerXYZ[P][0]=&GSState::BufferedPackedXYZ<P,0,AF,true>; \
 m_fpGIFPackedRegHandlerXYZ[P][1]=&GSState::BufferedPackedXYZ<P,1,AF,true>; \
 m_fpGIFPackedRegHandlerXYZ[P][2]=&GSState::BufferedPackedXYZ<P,0,AF,false>; \
 m_fpGIFPackedRegHandlerXYZ[P][3]=&GSState::BufferedPackedXYZ<P,1,AF,false>; \
 m_fpGIFRegHandlerXYZ[P][0]=&GSState::BufferedRegXYZ<P,0,AF,true>; \
 m_fpGIFRegHandlerXYZ[P][1]=&GSState::BufferedRegXYZ<P,1,AF,true>; \
 m_fpGIFRegHandlerXYZ[P][2]=&GSState::BufferedRegXYZ<P,0,AF,false>; \
 m_fpGIFRegHandlerXYZ[P][3]=&GSState::BufferedRegXYZ<P,1,AF,false>; \
 m_fpGIFPackedRegHandlerSTQRGBAXYZF2[P]=&GSState::BufferedPackedLayout<P,GSVertexKernels::PackedLayout::TripleXYZF2,AF>; \
 m_fpGIFPackedRegHandlerSTQRGBAXYZ2[P]=&GSState::BufferedPackedLayout<P,GSVertexKernels::PackedLayout::TripleXYZ2,AF>; \
 m_fpGIFPackedCarrying[0][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::NopTriple,AF>(); \
 m_fpGIFPackedCarrying[1][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::STQPair,AF>(); \
 m_fpGIFPackedCarrying[2][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::UVPair,AF>(); \
 m_fpGIFPackedCarrying[3][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::RGBAPair,AF>(); \
 m_fpGIFPackedCarrying[4][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::UVTriple,AF>(); \
 m_fpGIFPackedCarrying[5][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::NopTripleXYZ2,AF>(); \
 m_fpGIFPackedCarrying[6][P]=BufferedCarryingHandlerOrNull<P,GSCarryingVertex::Layout::RGBAPairXYZF2,AF>();
    BUFFERED(GS_POINTLIST,true);BUFFERED(GS_LINELIST,non_sprite_af);BUFFERED(GS_LINESTRIP,non_sprite_af);
    BUFFERED(GS_TRIANGLELIST,non_sprite_af);BUFFERED(GS_TRIANGLESTRIP,non_sprite_af);BUFFERED(GS_TRIANGLEFAN,non_sprite_af);
    BUFFERED(GS_SPRITE,auto_flush);BUFFERED(GS_INVALID,non_sprite_af);
#undef BUFFERED
}
