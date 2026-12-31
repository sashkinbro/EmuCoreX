// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Device and Apply adapters are actual production seams, initially false/no-op.
#include "GS/Renderers/Common/GSBlendConstantPolicy.h"

namespace GSBlendConstantOracle
{
static thread_local VkPipelineColorBlendAttachmentState* captured = nullptr;
static VKAPI_ATTR VkResult VKAPI_CALL CaptureBlendPipeline(VkDevice, VkPipelineCache, u32 count,
    const VkGraphicsPipelineCreateInfo* infos, const VkAllocationCallbacks*, VkPipeline* result)
{
    if(count!=1 || !infos->pColorBlendState || infos->pColorBlendState->attachmentCount!=1)
        return VK_ERROR_UNKNOWN;
    *captured=infos->pColorBlendState->pAttachments[0];
    *result=reinterpret_cast<VkPipeline>(uintptr_t(0x76124000));
    return VK_SUCCESS;
}
}

void GSDeviceVK::TestBlendConstant(void (*check)(bool, const char*))
{
    using namespace GSBlendConstantPolicy;
    bool devices = true;
    for (bool vk : {false,true}) for (bool adreno : {false,true}) for (bool turnip : {false,true})
        devices &= DeviceDefect(vk,adreno,turnip) == (vk && adreno && turnip);
    check(devices, "AF route device defect is exact Vulkan Adreno Turnip only");
    const auto make = [] {
        GSHWDrawConfig c{};
        c.blend = GSHWDrawConfig::BlendState(true, GSDevice::CONST_COLOR, GSDevice::INV_CONST_COLOR,
            GSDevice::OP_ADD, GSDevice::CONST_ONE, GSDevice::CONST_ZERO, true, 64);
        c.ps.blend_c = 2; c.ps.no_color1 = true; c.cb_ps.TA_MaxDepth_Af.a = -99.0f;
        return c;
    };
    {
        const auto writes = [](bool zwe, bool discards, bool second, bool second_zwe) {
            GSHWDrawConfig c{};
            c.depth.zwe = zwe;
            c.ps.atst = discards ? GSShader::PS_ATST::GEQUAL : GSShader::PS_ATST::NONE;
            c.alpha_second_pass.enable = second;
            c.alpha_second_pass.depth.zwe = second_zwe;
            c.alpha_second_pass.ps = c.ps;
            c.WriteDepthFromDiscardingShaders();
            return c.ps.zwrite | c.alpha_second_pass.ps.zwrite << 1;
        };
        bool exact = true;
        for (u32 i = 0; i < 16; ++i)
        {
            const bool zwe = i & 1, discards = i & 2, second = i & 4, second_zwe = i & 8;
            exact &= writes(zwe, discards, second, second_zwe) == ((zwe && discards) | (second && second_zwe && discards) << 1);
        }
        check(exact, "Adreno 8xx: exactly the passes that write depth and may drop pixels write it from the shader");
    }
    const auto bytes = [](const GSHWDrawConfig& c) {
        std::array<u8,sizeof(c)> out; std::memcpy(out.data(), &c, out.size()); return out;
    };
    GSDevice::FeatureSupport features; features.broken_blend_constant = true; features.dual_source_blend = true;
    bool eligible = true, forbidden = true, untouched = true;
    u64 positive = 0, negative = 0;
    const auto exercise = [&](GSHWDrawConfig c, GSDevice::FeatureSupport f, bool expected) {
        const auto before = bytes(c);
        const auto old = c;
        const bool applied = ApplyFixedFactor(c,f);
        if (!expected)
        {
            forbidden &= !applied; untouched &= bytes(c) == before; ++negative;
            return;
        }
        ++positive;
        const auto factor = [](u8 value) -> u8 {
            if (value == GSDevice::CONST_COLOR) return GSDevice::SRC1_COLOR;
            if (value == GSDevice::INV_CONST_COLOR) return GSDevice::INV_SRC1_COLOR;
            return value;
        };
        eligible &= applied && c.blend.enable == old.blend.enable && c.blend.op == old.blend.op &&
            c.blend.src_factor == factor(old.blend.src_factor) && c.blend.dst_factor == factor(old.blend.dst_factor) &&
            c.blend.src_factor_alpha == factor(old.blend.src_factor_alpha) &&
            c.blend.dst_factor_alpha == factor(old.blend.dst_factor_alpha) &&
            !c.blend.constant_enable && c.blend.constant == 0 && c.ps.af_in_src1 && !c.ps.no_color1 &&
            c.cb_ps.TA_MaxDepth_Af.a == float(old.blend.constant)/128.0f;
        // Restore only the approved outputs; every other config byte must be unchanged.
        c.blend = old.blend; c.ps.af_in_src1 = old.ps.af_in_src1; c.ps.no_color1 = old.ps.no_color1;
        c.cb_ps.TA_MaxDepth_Af.a = old.cb_ps.TA_MaxDepth_Af.a;
        untouched &= bytes(c) == before;
    };
    for (u32 afix=0; afix<256; ++afix) for (u8 op : {GSDevice::OP_ADD,GSDevice::OP_SUBTRACT,GSDevice::OP_REV_SUBTRACT})
    {
        auto c=make(); c.blend.constant=afix; c.blend.op=op;
        exercise(c,features,afix<=128);
    }
    for (u32 slot=0;slot<4;++slot) for (u8 value=0;value<16;++value)
    {
        auto c=make(); c.blend.src_factor=c.blend.src_factor_alpha=GSDevice::CONST_ONE;
        c.blend.dst_factor=c.blend.dst_factor_alpha=GSDevice::CONST_ZERO;
        if(slot==0)c.blend.src_factor=value;if(slot==1)c.blend.dst_factor=value;
        if(slot==2)c.blend.src_factor_alpha=value;if(slot==3)c.blend.dst_factor_alpha=value;
        exercise(c,features,value==GSDevice::CONST_COLOR||value==GSDevice::INV_CONST_COLOR);
    }
    for(u32 guard=0;guard<9;++guard)
    {
        auto c=make(); auto f=features;
        if(guard==0)f.broken_blend_constant=false;
        if(guard==1)f.dual_source_blend=false;
        if(guard==2)c.ps.pabe=true;
        if(guard==3)c.ps.blend_c=0;
        if(guard==4)c.blend.enable=false;
        if(guard==5)c.blend.constant_enable=false;
        if(guard==6)c.ps.blend_c=1;
        if(guard==7){c.blend_multi_pass.enable=true;c.blend_multi_pass.blend.src_factor=GSDevice::SRC1_COLOR;}
        if(guard==8){c.blend.src_factor=GSDevice::CONST_ONE;c.blend.dst_factor=GSDevice::CONST_ZERO;}
        exercise(c,f,false);
    }
    for(u32 slot=0;slot<4;++slot)for(u8 factor:{GSDevice::SRC1_COLOR,GSDevice::INV_SRC1_COLOR,GSDevice::SRC1_ALPHA,GSDevice::INV_SRC1_ALPHA})
    {
        auto c=make();if(slot==0)c.blend.src_factor=factor;if(slot==1)c.blend.dst_factor=factor;
        if(slot==2)c.blend.src_factor_alpha=factor;if(slot==3)c.blend.dst_factor_alpha=factor;
        exercise(c,features,false);
    }
    for(u32 slot=0;slot<4;++slot)for(u8 factor:{GSDevice::SRC1_COLOR,GSDevice::INV_SRC1_COLOR,GSDevice::SRC1_ALPHA,GSDevice::INV_SRC1_ALPHA})
    {
        auto c=make();c.blend_multi_pass.enable=true;
        c.blend_multi_pass.blend=GSHWDrawConfig::BlendState(true,GSDevice::CONST_ONE,GSDevice::CONST_ZERO,GSDevice::OP_ADD,GSDevice::CONST_ONE,GSDevice::CONST_ZERO,false,0);
        if(slot==0)c.blend_multi_pass.blend.src_factor=factor;if(slot==1)c.blend_multi_pass.blend.dst_factor=factor;
        if(slot==2)c.blend_multi_pass.blend.src_factor_alpha=factor;if(slot==3)c.blend_multi_pass.blend.dst_factor_alpha=factor;
        exercise(c,features,false);
    }
    check(eligible && positive>0, "AF actual adapter maps eligible fixed factors outputs uniform and required source1 selector exactly");
    check(forbidden && negative>0, "AF actual adapter rejects absent dual source PABE output ownership limits and irrelevant blends");
    check(untouched, "AF route changes no config bytes on every Mali default or other rejected case");
    {
        // The pass that writes alpha picks it by the second output, the other leaves it alone, and a
        // pass that reads the second output has one. how: 0 no blend, 1 one pass, 2 the second of two
        // writes alpha, 3 the first of two does.
        bool picks=true,has_output=true,others=true;
        for(u32 how=0;how<4;++how)
        {
            GSHWDrawConfig c{};
            c.ps.no_color1=false;c.blend_multi_pass.no_color1=true;
            if(how)c.blend=GSHWDrawConfig::BlendState(true,GSDevice::DST_COLOR,GSDevice::CONST_ONE,GSDevice::OP_ADD,
                how==2?GSDevice::CONST_ZERO:GSDevice::CONST_ONE,how==2?GSDevice::CONST_ONE:GSDevice::CONST_ZERO,false,0);
            if(how>=2)
            {
                c.blend_multi_pass.enable=true;
                c.blend_multi_pass.blend=GSHWDrawConfig::BlendState(true,GSDevice::DST_COLOR,GSDevice::CONST_ONE,GSDevice::OP_ADD,
                    how==2?GSDevice::CONST_ONE:GSDevice::CONST_ZERO,how==2?GSDevice::CONST_ZERO:GSDevice::CONST_ONE,false,0);
            }
            const auto was=c;
            SelectAlphaBySecondOutput(c);
            const auto& writes=how==2?c.blend_multi_pass.blend:c.blend;
            const auto& other=how==2?c.blend:c.blend_multi_pass.blend;
            const auto& other_was=how==2?was.blend:was.blend_multi_pass.blend;
            picks&=writes.enable&&writes.src_factor_alpha==GSDevice::SRC1_ALPHA&&writes.dst_factor_alpha==GSDevice::INV_SRC1_ALPHA;
            others&=other.key==other_was.key&&(!how||(writes.src_factor==GSDevice::DST_COLOR&&writes.dst_factor==GSDevice::CONST_ONE));
            has_output&=!(ReadsSecondOutput(c.blend)&&c.ps.no_color1)&&
                !(ReadsSecondOutput(c.blend_multi_pass.blend)&&c.blend_multi_pass.no_color1);
        }
        // Two passes over the same pixels: both pass the same tests, and what the draw writes is written once.
        bool same_pixels=true,written=true;
        for(u32 key=0;key<128;++key)for(u32 own=1;own<4;++own)for(u32 there=0;there<4;++there)for(u32 stencil=0;stencil<2;++stencil)
        {
            GSHWDrawConfig::DepthStencilSelector dss(static_cast<u8>(key));
            u32 z=there,s=stencil;
            const auto draw=[&](GSHWDrawConfig::DepthStencilSelector d) {
                const bool passes=(d.ztst==ZTST_ALWAYS||(d.ztst==ZTST_GEQUAL&&own>=z)||(d.ztst==ZTST_GREATER&&own>z))&&(!d.date||s==1);
                if(passes&&d.zwe)z=own;
                if(passes&&d.date&&d.date_one)s=0;
                return passes;
            };
            const bool once=draw(dss);
            const u32 once_z=z,once_s=s;
            z=there;s=stencil;
            same_pixels&=draw(dss.BeforeAnotherPass())==once;
            same_pixels&=draw(dss)==once;
            written&=z==once_z&&s==once_s;
        }
        check(same_pixels,"a blend of two passes draws the same pixels in both");
        check(written,"a blend of two passes leaves the depth and the stencil of one");
        check(picks,"alpha test RGB_ONLY picks alpha by the second output in the pass that writes alpha");
        check(others,"alpha test RGB_ONLY leaves the colour factors and the other pass alone");
        check(has_output,"alpha test RGB_ONLY never blends by a second output the pass does not have");
    }
    DrawInputs input; input.broken_blend_constant=true; input.blend_c=2;
    input.blend_factor_in_alpha=true;
    check(!CanRouteFixedFactorToSecondOutput(make().blend,input), "AF pure policy rejects upstream alpha-output substitution even though local core does not implement it");
    GSHWDrawConfig::PSSelector selected; selected.af_in_src1=1;
    const auto generated=BuildTFXFragmentShaderSource(m_tfx_source,selected,{});
    check(generated.find("#define PS_AF_IN_SRC1 1")!=std::string::npos,
        "AF actual fragment source builder exports the new selector macro");
    check(m_tfx_source.find("#if PS_AF_IN_SRC1")!=std::string::npos &&
        m_tfx_source.find("vec4 alpha_blend = vec4(Af)")!=std::string::npos,
        "AF actual production shader contains the fixed-factor second-output branch");
    GSHWDrawConfig::PSSelector previous; previous.sprite_edge_clamp=1; previous.fst=1; previous.pabe=1;
    auto next=previous;next.af_in_src1=1;
    auto restored=next;restored.af_in_src1=0;
    check(sizeof(next)==16 && restored.key_lo==previous.key_lo && restored.key_hi==previous.key_hi &&
        next.key_lo==previous.key_lo && next.key_hi!=previous.key_hi,
        "AF selector appends a distinct shader-cache key without moving previous serialized fields");
    // Actual pipeline builder capture never forwards synthetic dual-source
    // support to the real driver. Fake handles are never cached or submitted.
    bool mapping=true;
    const auto saved_create=vkCreateGraphicsPipelines;
    VkPipelineColorBlendAttachmentState captured{};
    GSBlendConstantOracle::captured=&captured;
    vkCreateGraphicsPipelines=GSBlendConstantOracle::CaptureBlendPipeline;
    {
        ScopedGuard restore_builder=[&](){vkCreateGraphicsPipelines=saved_create;GSBlendConstantOracle::captured=nullptr;};
        for(u32 slot=0;slot<4;++slot)for(bool inverse:{false,true})
        {
            auto c=make();c.blend.src_factor=c.blend.src_factor_alpha=GSDevice::CONST_ONE;
            c.blend.dst_factor=c.blend.dst_factor_alpha=GSDevice::CONST_ZERO;
            const u8 factor=inverse?GSDevice::INV_CONST_COLOR:GSDevice::CONST_COLOR;
            if(slot==0)c.blend.src_factor=factor;if(slot==1)c.blend.dst_factor=factor;
            if(slot==2)c.blend.src_factor_alpha=factor;if(slot==3)c.blend.dst_factor_alpha=factor;
            mapping&=ApplyFixedFactor(c,features);
            PipelineSelector selected{};selected.bs=c.blend;selected.ps=c.ps;selected.cms.wrgba=15;
            Vulkan::GraphicsPipelineBuilder builder;
            ConfigureTFXBlendPipeline(builder,selected,c.blend);
            mapping&=builder.Create(m_device)!=VK_NULL_HANDLE && captured.blendEnable;
            const VkBlendFactor expected=inverse?VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR:VK_BLEND_FACTOR_SRC1_COLOR;
            if(slot==0)mapping&=captured.srcColorBlendFactor==expected;
            if(slot==1)mapping&=captured.dstColorBlendFactor==expected;
            if(slot==2)mapping&=captured.srcAlphaBlendFactor==expected;
            if(slot==3)mapping&=captured.dstAlphaBlendFactor==expected;
        }
    }
    check(mapping,"AF actual TFX pipeline builder maps source1 and inverse source1 in all four factor positions");
    bool compiled=true;
    for(bool active:{false,true})
    {
        GSHWDrawConfig::PSSelector selector;selector.af_in_src1=active;selector.no_color1=!active;
        const auto shader=g_vulkan_shader_cache->GetFragmentShader(BuildTFXFragmentShaderSource(m_tfx_source,selector,{}));
        compiled&=shader!=VK_NULL_HANDLE;
        if(shader)vkDestroyShaderModule(m_device,shader,nullptr);
    }
    check(compiled,"AF both actual full TFX fragment interfaces compile without claiming unsupported blend hardware");
    std::printf("GS_AF_ROUTE positives=%llu negatives=%llu\n", static_cast<unsigned long long>(positive), static_cast<unsigned long long>(negative));
}
