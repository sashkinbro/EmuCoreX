// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Draws of a group wait while the renderer makes the next one. What it does to a target meanwhile would be seen by them
// in the wrong order, so the group has to be given up; what does not concern them must not end it.

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
void GSDeviceVK::TestWeaveCapture(void (*check)(bool, const char*))
{
    if (!m_null_texture || !m_allocator) return; // said by the test before
    EndRenderPass();
    std::unique_ptr<GSTextureVK> rt = GSTextureVK::Create(GSTexture::RenderTarget, GSTexture::Format::Color, 16, 16, 1);
    std::unique_ptr<GSTextureVK> other = GSTextureVK::Create(GSTexture::RenderTarget, GSTexture::Format::Color, 16, 16, 1);
    std::unique_ptr<GSTextureVK> read = GSTextureVK::Create(GSTexture::Texture, GSTexture::Format::Color, 4, 4, 1);
    std::unique_ptr<GSTextureVK> unread = GSTextureVK::Create(GSTexture::Texture, GSTexture::Format::Color, 4, 4, 1);
    check(rt && other && read && unread, "GS grouped draws: the test creates its textures");
    if (!rt || !other || !read || !unread) return;

    GSVertex vertices[3] = {};
    const u16 indices[3] = {0, 1, 2};
    GSHWDrawConfig config{};
    config.rt = rt.get();
    config.tex = read.get();
    config.topology = GSHWDrawConfig::Topology::Triangle;
    config.indices_per_prim = 3;
    config.verts = vertices;
    config.nverts = 3;
    config.indices = indices;
    config.nindices = 3;

    const auto capture = [&](u32 draw, const std::function<void()>& meanwhile, bool before) {
        BeginWeaveCapture(draw);
        if (before) meanwhile();
        RenderHW(config);
        if (!before) meanwhile();
        return EndWeaveCapture(vertices, 3, indices, indices, 3);
    };
    const struct { const char* what; std::function<void()> act; bool ends; } cases[] = {
        {"GS grouped draws: with nothing in between they stay together", [] {}, false},
        {"GS grouped draws: work that needs all earlier draws made ends the group", [&] { FlushDeferredDraws(); }, true},
        {"GS grouped draws: a change of their target ends the group", [&] { FlushDeferredDrawsFor(rt.get()); }, true},
        {"GS grouped draws: a change of another target ends the group", [&] { FlushDeferredDrawsFor(other.get()); }, true},
        {"GS grouped draws: a change of the texture they read ends the group", [&] { FlushDeferredDrawsFor(read.get()); }, true},
        {"GS grouped draws: a change of a texture none of them reads does not end the group", [&] { FlushDeferredDrawsFor(unread.get()); }, false},
    };
    for (const auto& item : cases)
    {
        bool right = true;
        for (const bool before : {false, true})
        {
            // The first draw may still do as it likes, nothing waits for it.
            right &= capture(0, item.act, before);
            right &= capture(1, [] {}, before);
            right &= capture(2, item.act, before) == !item.ends;
            RenderWeave(nullptr, 0); // forgets them
        }
        check(right, item.what);
    }

    // Only a draw that was all the renderer did may be expected to be so again.
    bool right = true;
    for (const auto& item : {std::pair<std::function<void()>, bool>{[] {}, true}, {[&] { FlushDeferredDraws(); }, false},
             {[&] { FlushDeferredDrawsFor(rt.get()); }, false}, {[&] { FlushDeferredDrawsFor(other.get()); }, false},
             {[&] { FlushDeferredDrawsFor(unread.get()); }, true}, {[&] { RenderHW(config); }, false},
             {[&] { config.require_one_barrier = true; }, false}})
    {
        WeaveSawOnePlainDraw();
        capture(0, item.first, true);
        right &= WeaveSawOnePlainDraw() == item.second;
        config.require_one_barrier = false;
        RenderWeave(nullptr, 0);
    }
    check(right, "GS grouped draws: only one plain draw with nothing beside it counts as such");

    // Neither does no draw at all, unless the renderer has said that there was one and why it is not seen.
    WeaveSawOnePlainDraw();
    right = !WeaveSawOnePlainDraw();
    NoteUnseenDraw();
    right &= WeaveSawOnePlainDraw() && !WeaveSawOnePlainDraw();
    NoteUnseenDraw();
    FlushDeferredDraws();
    right &= !WeaveSawOnePlainDraw();
    config.require_one_barrier = true;
    NoteUnseenDraw();
    capture(0, [] {}, true);
    right &= !WeaveSawOnePlainDraw();
    config.require_one_barrier = false;
    RenderWeave(nullptr, 0);
    check(right, "GS grouped draws: a draw that nobody sees counts as a plain one, no draw does not");
}
#endif
