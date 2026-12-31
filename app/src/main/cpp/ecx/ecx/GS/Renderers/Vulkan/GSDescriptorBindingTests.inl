// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Random changes of textures, layouts, sampler and uniform offsets go through ApplyTFXState with the descriptor
// calls captured: what is bound for a draw must be exactly the state it was asked for, whichever road binds it.
namespace GSBindingOracle
{
struct Contents
{
    std::array<VkImageView, 7> views{};
    std::array<VkImageLayout, 7> layouts{};
    VkSampler sampler = VK_NULL_HANDLE;
    u32 written = 0;
};
struct Model
{
    std::map<VkDescriptorSet, Contents> sets;
    Contents pushed;
    VkDescriptorSet uniform = VK_NULL_HANDLE, textures = VK_NULL_HANDLE;
    std::array<u32, 2> offsets{};
    std::set<VkDescriptorSet> bound; // since the command buffer started
    u64 next_set = 0x1000;
    size_t most_bound = 0;
    u32 binds = 0;
    bool fail_allocation = false, bad = false;
};
static Model* model = nullptr;

static void Write(Contents& to, const VkWriteDescriptorSet& write)
{
    if (write.dstBinding >= to.views.size() || !write.pImageInfo) { model->bad = true; return; }
    to.views[write.dstBinding] = write.pImageInfo->imageView;
    to.layouts[write.dstBinding] = write.pImageInfo->imageLayout;
    if (write.dstBinding == 0) to.sampler = write.pImageInfo->sampler;
    to.written |= 1u << write.dstBinding;
}
static VKAPI_ATTR VkResult VKAPI_CALL Allocate(VkDevice, const VkDescriptorSetAllocateInfo*, VkDescriptorSet* set)
{
    if (model->fail_allocation) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    *set = (VkDescriptorSet)model->next_set++;
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL Update(VkDevice, u32 count, const VkWriteDescriptorSet* writes, u32, const VkCopyDescriptorSet*)
{
    for (u32 i = 0; i < count; i++)
    {
        model->bad |= model->bound.count(writes[i].dstSet) != 0; // a draw before this one reads it
        Write(model->sets[writes[i].dstSet], writes[i]);
    }
}
static VKAPI_ATTR void VKAPI_CALL Push(VkCommandBuffer, VkPipelineBindPoint, VkPipelineLayout, u32 set, u32 count, const VkWriteDescriptorSet* writes)
{
    model->bad |= set != 1;
    for (u32 i = 0; i < count; i++) Write(model->pushed, writes[i]);
}
static VKAPI_ATTR void VKAPI_CALL Bind(VkCommandBuffer, VkPipelineBindPoint, VkPipelineLayout, u32 first, u32 count,
    const VkDescriptorSet* sets, u32 offset_count, const u32* offsets)
{
    model->binds++;
    model->bad |= first + count > 2 || offset_count != (first == 0 ? 2u : 0u);
    for (u32 i = 0; i < count; i++)
    {
        (first + i == 0 ? model->uniform : model->textures) = sets[i];
        if (first + i == 1) model->bound.insert(sets[i]);
    }
    model->most_bound = std::max(model->most_bound, model->bound.size());
    if (first == 0 && offset_count == 2) model->offsets = {offsets[0], offsets[1]};
}
}

#if defined(EMUCOREX_ENABLE_TFX_PREPARATION)
void GSDeviceVK::TestDescriptorBinding(void (*check)(bool, const char*))
{
    using namespace GSBindingOracle;
    {
        // The map alone against the standard one. Keys land on few places, so that they stand in each other's way,
        // and some differ in one field only.
        struct Crowded { size_t operator()(const TextureDescriptorKey& key) const { return TextureDescriptorKeyHash()(key) % 40 * 61; } };
        GSFrameHashCache<TextureDescriptorKey, u32, Crowded> map;
        std::vector<std::pair<TextureDescriptorKey, u32>> model;
        std::mt19937 rng(3);
        u32 wrong = 0, hits = 0, cleared = 0; size_t most = 0;
        for (u32 step = 0; step < 200000; step++)
        {
            if (rng() % 3000 == 0) { map.Clear(); model.clear(); cleared++; }
            TextureDescriptorKey key;
            key.sampler = (VkSampler)(u64)(rng() % 3);
            key.views[rng() % NUM_TFX_TEXTURES] = (VkImageView)(u64)(rng() % 12);
            key.layouts[rng() % NUM_TFX_TEXTURES] = (VkImageLayout)(rng() % 3);
            const auto it = std::find_if(model.begin(), model.end(), [&](const auto& item) { return item.first == key; });
            const u32* const found = map.Find(key);
            hits += found != nullptr;
            wrong += (found != nullptr) != (it != model.end()) || (found && *found != it->second);
            if (!found) { map.Insert(key, step); model.emplace_back(key, step); }
            wrong += map.Size() != model.size();
            most = std::max(most, model.size());
        }
        std::printf("GS_FRAME_HASH_CACHE wrong=%u hits=%u cleared=%u most=%zu\n", wrong, hits, cleared, most);
        check(wrong == 0 && hits > 50000 && cleared > 20 && most > 200, "GS frame hash cache finds what was put in since it was cleared, and only that");
    }
    {
        // The sets of a command buffer alone: none is given twice between two starts, none of another layout, and the
        // driver is asked only when there is no other. A layout's handle comes back for another layout after a while.
        using Sets = GSFrameDescriptorSets<u32, u32>;
        ScopedGuard whole = [&]() { Sets::s_mutation = 0; };
        for (int mutation = 0; mutation <= 4; mutation++)
        {
            Sets::s_mutation = mutation;
            Sets sets;
            std::array<u32, 5> generation{}, made{}, given{}, most{};
            std::map<u32, std::pair<u32, u32>> of; // set: its layout, and which one of that handle
            std::set<u32> out;
            std::mt19937 rng(17);
            u32 next = 1, wrong = 0;
            for (u32 step = 0; step < 100000; step++)
            {
                const u32 what = rng() % 1000, layout = 1 + rng() % 4;
                if (what < 10) { sets.Restart(); out.clear(); given = {}; }
                else if (what == 10)
                {
                    sets.Forget(layout);
                    std::erase_if(out, [&](u32 set) { return of[set].first == layout; });
                    generation[layout]++; made[layout] = given[layout] = most[layout] = 0;
                }
                else
                {
                    u32 set = sets.Take(layout);
                    if (!set)
                    {
                        set = next++;
                        of[set] = {layout, generation[layout]};
                        sets.Add(layout, set);
                        made[layout]++;
                    }
                    wrong += !out.insert(set).second || of[set] != std::pair{layout, generation[layout]};
                    most[layout] = std::max(most[layout], ++given[layout]);
                    wrong += made[layout] != most[layout];
                }
            }
            check(mutation == 0 ? wrong == 0 && next < 20000 : wrong != 0,
                mutation == 0 ? "GS frame descriptor sets: each is given once between two starts, for its own layout, and no more are made than were needed at once" :
                mutation == 1 ? "GS frame descriptor sets: one given twice is noticed" :
                mutation == 2 ? "GS frame descriptor sets: a start that goes unnoticed is noticed" :
                mutation == 3 ? "GS frame descriptor sets: one of another layout is noticed" :
                                "GS frame descriptor sets: one of a layout that is gone is noticed");
        }
    }
    check(m_null_texture && m_allocator, "GS descriptor binding uses the initialized restart fixture");
    if (!m_null_texture || !m_allocator) return;
    EndRenderPass();
    std::array<std::unique_ptr<GSTextureVK>, 5> pool;
    for (auto& texture : pool)
    {
        texture = GSTextureVK::Create(GSTexture::Texture, GSTexture::Format::Color, 4, 4, 1);
        check(texture != nullptr, "GS descriptor binding creates its textures");
        if (!texture) return;
    }

    auto& cache = m_frame_resources[m_current_frame].texture_descriptor_cache;
    auto& frame_sets = m_frame_resources[m_current_frame].descriptor_sets;
    const auto old = std::make_tuple(vkAllocateDescriptorSets, vkUpdateDescriptorSets, vkCmdPushDescriptorSetKHR, vkCmdBindDescriptorSets,
        m_tfx_textures, m_tfx_sampler, m_tfx_dynamic_offsets, m_tfx_ubo_descriptor_set, m_dirty_flags, m_current_pipeline_layout,
        m_use_push_descriptors, m_features);
    const auto old_cache = cache;
    const auto old_sets = frame_sets;
    std::array<GSTextureVK::Layout, 5> old_layouts;
    for (size_t i = 0; i < pool.size(); i++) old_layouts[i] = pool[i]->GetLayout();
    ScopedGuard restore = [&]() {
        std::tie(vkAllocateDescriptorSets, vkUpdateDescriptorSets, vkCmdPushDescriptorSetKHR, vkCmdBindDescriptorSets,
            m_tfx_textures, m_tfx_sampler, m_tfx_dynamic_offsets, m_tfx_ubo_descriptor_set, m_dirty_flags, m_current_pipeline_layout,
            m_use_push_descriptors, m_features) = old;
        cache = old_cache;
        frame_sets = old_sets;
        for (size_t i = 0; i < pool.size(); i++) pool[i]->OverrideImageLayout(old_layouts[i]);
        model = nullptr;
    };
    vkAllocateDescriptorSets = Allocate;
    vkUpdateDescriptorSets = Update;
    vkCmdPushDescriptorSetKHR = Push;
    vkCmdBindDescriptorSets = Bind;
    m_features.vs_expand = false;
    m_tfx_ubo_descriptor_set = (VkDescriptorSet)(u64)0x77;

    for (const bool push : {false, true})
    {
        Model state;
        model = &state;
        m_use_push_descriptors = push;
        cache.Clear();
        frame_sets = {};
        m_tfx_textures.fill(m_null_texture.get());
        m_tfx_sampler = (VkSampler)(u64)0x500;
        m_current_pipeline_layout = PipelineLayout::Undefined;
        m_dirty_flags = 0;
        for (auto& texture : pool) texture->OverrideImageLayout(GSTextureVK::Layout::ShaderReadOnly);
        std::mt19937 rng(push ? 11 : 7);
        u32 wrong = 0, extra_binds = 0, failures = 0, recovered = 0, joined = 0;
        for (u32 step = 0; step < 20000; step++)
        {
            for (u32 change = rng() % 4; change != 0; change--)
            {
                const u32 what = rng() % 16, slot = rng() % NUM_TFX_TEXTURES;
                if (what < 7)
                    PSSetShaderResource(slot, (rng() % 6) ? pool[rng() % pool.size()].get() : nullptr, false);
                else if (what < 12)
                {
                    m_tfx_dynamic_offsets[rng() % 2] = (rng() % 4096) * 256;
                    m_dirty_flags |= DIRTY_FLAG_TFX_UBO;
                }
                else if (what < 14)
                {
                    m_tfx_sampler = (VkSampler)(u64)(0x500 + rng() % 4);
                    m_dirty_flags |= DIRTY_FLAG_TFX_TEXTURE_TEX;
                }
                else if (what == 14)
                {
                    // The same view in another layout is another descriptor.
                    GSTextureVK* const texture = pool[rng() % pool.size()].get();
                    texture->OverrideImageLayout((rng() % 2) ? GSTextureVK::Layout::ShaderReadOnly : GSTextureVK::Layout::FeedbackLoop);
                    for (u32 i = 0; i < NUM_TFX_TEXTURES; i++)
                        if (m_tfx_textures[i] == texture) m_dirty_flags |= DIRTY_FLAG_TFX_TEXTURE_0 << i;
                }
                else if (rng() % 8)
                {
                    m_current_pipeline_layout = PipelineLayout::Utility; // its own sets take the place of ours
                    state.uniform = state.textures = VK_NULL_HANDLE;
                    state.pushed = Contents{};
                }
                else
                {
                    m_frame_resources[m_current_frame].RestartDescriptors(); // a new command buffer
                    for (auto& item : state.sets) item.second.written = 0; // what they hold is of another frame
                    state.bound.clear();
                    state.uniform = state.textures = VK_NULL_HANDLE;
                    state.pushed = Contents{};
                    m_dirty_flags |= DIRTY_FLAG_TFX_UBO | DIRTY_FLAG_TFX_TEXTURES;
                }
            }
            const u32 asked = m_dirty_flags;
            const bool both = (asked & DIRTY_FLAG_TFX_UBO) && (asked & DIRTY_FLAG_TFX_TEXTURES);
            state.binds = 0;
            state.fail_allocation = rng() % 50 == 0;
            bool applied = ApplyTFXState();
            if (!applied)
            {
                failures++;
                state.fail_allocation = false;
                state.binds = 0;
                applied = ApplyTFXState();
                recovered += applied;
            }
            else if (both && !push)
            {
                joined++;
                extra_binds += state.binds != 1;
            }
            const Contents& have = push ? state.pushed : state.sets[state.textures];
            bool same = applied && !state.bad && state.uniform == m_tfx_ubo_descriptor_set && state.offsets == m_tfx_dynamic_offsets &&
                have.written == (1u << NUM_TFX_TEXTURES) - 1 && have.sampler == m_tfx_sampler;
            for (u32 i = 0; same && i < NUM_TFX_TEXTURES; i++)
            {
                const bool input = UsesInputAttachmentFeedbackPath() && (i == TFX_TEXTURE_RT || i == TFX_TEXTURE_DEPTH);
                same = have.views[i] == m_tfx_textures[i]->GetView() &&
                    have.layouts[i] == (input ? VK_IMAGE_LAYOUT_GENERAL : m_tfx_textures[i]->GetVkLayout());
            }
            wrong += !same;
        }
        std::printf("GS_DESCRIPTORS push=%d wrong=%u of 20000 joined=%u extra=%u failures=%u recovered=%u\n", push, wrong, joined, extra_binds, failures, recovered);
        check(wrong == 0, push ? "GS pushed descriptors are the state each draw asked for" : "GS cached descriptor sets are the state each draw asked for");
        if (!push)
        {
            const u64 asked_for = state.next_set - 0x1000;
            std::printf("GS_DESCRIPTORS sets=%llu most in one frame=%zu\n", static_cast<unsigned long long>(asked_for), state.most_bound);
            check(asked_for > 50 && asked_for <= state.most_bound + 1, "GS descriptor sets are made once and used again by the next frame");
            check(joined > 1000 && extra_binds == 0, "GS textures and uniforms changed together are bound by one call");
            check(failures > 0 && recovered == failures, "GS a refused descriptor set loses nothing of the state");
        }
    }
}
#endif
