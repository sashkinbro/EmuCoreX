// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// The draw staging arrays must keep the capacity that EnsureDrawStaging recorded for them, also when
// a draw buffer grows or a new one is selected in between.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
#include <malloc.h>

namespace
{
struct GSDrawStagingOracle final : GSState
{
    GSPrivRegSet regs{};
    void Draw() override {}
    GSDrawStagingOracle() { SetRegsMem(reinterpret_cast<u8*>(&regs)); }

    bool Holds(u32 vertices, u32 indices) const
    {
        return malloc_usable_size(m_draw_vertex.buff) >= vertices * sizeof(GSVertex) &&
            malloc_usable_size(m_draw_index.buff) >= indices * sizeof(u16);
    }
    void Run()
    {
        constexpr u32 vertices = 30000, indices = 180000;
        EnsureDrawStaging(vertices, indices);
        Check(Holds(vertices, indices), "gs-draw-staging allocates the requested capacity");
        SelectDrawBuffer(1); // allocates that buffer at its minimum size
        EnsureDrawStaging(vertices, indices);
        Check(Holds(vertices, indices), "gs-draw-staging keeps its capacity when a new draw buffer is selected");
        GrowVertexBuffer();
        EnsureDrawStaging(vertices, indices);
        Check(Holds(vertices, indices), "gs-draw-staging keeps its capacity when a draw buffer grows");
        SelectDrawBuffer(0);
    }
};
} // namespace

static void GSDrawStagingTests()
{
    auto state = std::make_unique<GSDrawStagingOracle>();
    state->Reset(true);
    state->Run();
}
#endif
