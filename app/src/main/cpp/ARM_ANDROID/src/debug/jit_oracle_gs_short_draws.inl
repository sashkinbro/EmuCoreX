// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Include after jit_oracle_gs_all_scale.inl and jit_oracle_gs_draw_weave.inl.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
// Each write or run of vertices on its own.
static std::vector<std::vector<GIFPackedReg>> MakeShortDraws(std::mt19937& rng,u32 seed)
{
    std::vector<std::vector<GIFPackedReg>> script;
    const auto write=[&](u32 name,u64 value){GSLayerScript s;s.Regs({{name,value}});script.push_back(std::move(s.out));};
    const u64 rect=63ull<<16|63ull<<48;
    write(0x1a,1);write(0x18,0x0000800000008000ull);write(0x19,0x0000800000008000ull);write(0x40,rect);write(0x41,rect);
    write(0x4c,1ull<<16);write(0x4d,1ull<<16);write(0x4e,64);write(0x4f,64);
    for(u32 piece=0;piece<50;++piece)
    {
        const u32 context=rng()%4==0;
        if(rng()%3==0)write(0x06+context,0x2000ull+rng()%3*0x100|1ull<<14|6ull<<26|6ull<<30|1ull<<34);
        if(rng()%4==0)write(0x42+context,rng()%2?0x44:0x58);
        if(rng()%6==0)write(0x47+context,rng()%2?0x50000:0x5000b);
        if(rng()%9==0)write(0x18+context,0x0000800000008000ull+(rng()%2?0x0000001000000018ull:0));
        if(rng()%9==0)write(0x40+context,rng()%5==0?40ull|20ull<<16|63ull<<48:rng()%2?rect:8ull|40ull<<16|8ull<<32|50ull<<48);
        // Strips mostly, then lists and sprites, and at times a fan or lines, which have no chunks.
        static constexpr u32 prims[]={4,4,4,4,4,3,3,6,6,5,1,2};
        if(rng()%5)write(0x00,prims[rng()%std::size(prims)]|(rng()%4?8:0)|(rng()%4?16:0)|(rng()%3?0:32)|(rng()%2?64:0)|(rng()%5?0:256)|context<<9);
        const u32 runs=1+(rng()%4==0);
        for(u32 run=0;run<runs;++run)
        {
            const u32 count=rng()%12==0?130+rng()%30:1+rng()%9,cx=rng()%60,cy=rng()%60,out=rng()%6==0?90:0;
            GSLayerScript s;s.Tag(count,3,seed&1?0x512:0x412);
            for(u32 i=0;i<count;++i)
            {
                const float st[2]={(rng()%64)/32.0f,(rng()%64)/32.0f},q=rng()%40==0?0.0f:0.5f+(rng()%8)/4.0f;
                u32 bits[3];std::memcpy(bits,st,8);std::memcpy(bits+2,&q,4);
                s.out.push_back(GSLayerScript::Quad(bits[0]|u64(bits[1])<<32,bits[2]));
                s.out.push_back(GSLayerScript::Quad((rng()&255)|u64(rng()&255)<<32,(rng()&255)|u64(rng()&255)<<32));
                // Some meet the one before them, lie on one row, or are left out of the picture.
                const u32 x=0x8000+(cx+out+(rng()%3?rng()%20:0))*16+(rng()%2?rng()%16:0),y=0x8000+(cy+(rng()%3?rng()%20:0))*16;
                const u64 z=rng(),adc=rng()%9==0?1ull<<47:0;
                s.out.push_back(seed&1?GSLayerScript::Quad(x|u64(y)<<32,z|adc):
                    GSLayerScript::Quad(x|u64(y)<<32,(z&0xffffff)<<4|adc|u64(rng()&255)<<36));
            }
            script.push_back(std::move(s.out));
        }
    }
    return script;
}

// A script of layers cut at its tags. Those go through several draw buffers.
static std::vector<std::vector<GIFPackedReg>> CutAtTags(const std::vector<GIFPackedReg>& packet)
{
    std::vector<std::vector<GIFPackedReg>> script;
    for(size_t at=0;at<packet.size();)
    {
        const GIFTag& tag=reinterpret_cast<const GIFTag&>(packet[at]);
        const size_t size=1+(tag.FLG==GIF_FLG_PACKED?tag.NLOOP*(tag.NREG?tag.NREG:16):tag.NLOOP);
        script.emplace_back(packet.begin()+at,packet.begin()+std::min(at+size,packet.size()));at+=size;
    }
    return script;
}

// Tags of every layout after registers that change, that are written again as they were, and that wait for a first primitive.
static std::vector<std::vector<GIFPackedReg>> MakeTagPrefixes(std::mt19937& rng)
{
    static const std::vector<u8> layouts[]={{GIF_REG_XYZ2},{GIF_REG_XYZ2},{GIF_REG_XYZ2},{GIF_REG_NOP,GIF_REG_STQ,GIF_REG_RGBA,GIF_REG_XYZF2},{GIF_REG_STQ,GIF_REG_XYZ2},
        {GIF_REG_UV,GIF_REG_XYZ2},{GIF_REG_RGBA,GIF_REG_XYZ2},{GIF_REG_UV,GIF_REG_RGBA,GIF_REG_XYZF2},{GIF_REG_NOP,GIF_REG_STQ,GIF_REG_RGBA,GIF_REG_XYZ2},
        {GIF_REG_RGBA,GIF_REG_XYZF2},{GIF_REG_STQ,GIF_REG_RGBA,GIF_REG_XYZ2},{GIF_REG_XYZF2}};
    std::vector<std::vector<GIFPackedReg>> script;
    std::array<u64,0x80> last{};
    const auto write=[&](u32 name,u64 value){last[name]=value;GSLayerScript s;s.Regs({{name,value}});script.push_back(std::move(s.out));};
    const u64 rect=63ull<<16|63ull<<48;
    write(0x1a,1);write(0x18,0x0000800000008000ull);write(0x19,0x0000800000008000ull);write(0x40,rect);write(0x41,rect);
    write(0x4c,1ull<<16);write(0x4d,1ull<<16);write(0x4e,64);write(0x4f,64);write(0x06,0x2000ull|1ull<<14|6ull<<26|6ull<<30|1ull<<34);
    write(0x00,GS_TRIANGLESTRIP|8);
    for(u32 piece=0;piece<70;++piece)
    {
        static constexpr u32 again[]={0x18,0x40,0x4c,0x4e,0x06,0x00};
        if(rng()%2){const u32 name=again[rng()%std::size(again)];write(name,last[name]);}
        if(rng()%5==0)write(0x18,0x0000800000008000ull+(rng()%2?0x0000001000000018ull:0));
        if(rng()%6==0)write(0x40,rng()%6==0?40ull|20ull<<16|63ull<<48:rng()%2?rect:8ull|40ull<<16|8ull<<32|50ull<<48);
        if(rng()%5==0)write(0x42,rng()%2?0x44:0x58);
        if(rng()%6==0)write(0x47,rng()%2?0x50000:0x5000b);
        // At times a texture that is the frame, which the flushes on their own are about.
        if(rng()%6==0)write(0x06,(rng()%3?0x2000ull+rng()%3*0x100:0ull)|1ull<<14|6ull<<26|6ull<<30|1ull<<34);
        if(rng()%8==0)write(0x3f,0);
        static constexpr u32 prims[]={4,4,4,4,4,4,3,6,5,1};
        if(rng()%4==0)write(0x00,prims[rng()%std::size(prims)]|(rng()%4?8:0)|(rng()%2?16:0)|(rng()%4?0:32)|(rng()%2?64:0)|(rng()%5?0:256));
        for(u32 tags=1+rng()%2;tags;--tags)
        {
            const auto& regs=layouts[rng()%std::size(layouts)];
            const u32 count=rng()%14==0?130+rng()%30:rng()%4==0?10+rng()%30:1+rng()%9,cx=rng()%60,cy=rng()%60,out=rng()%7==0?90:0,adcs=rng()%4;
            std::vector<GIFPackedReg> packet;packet.push_back(GSCarryingLayoutOracle::Tag(regs,count));
            for(u32 i=0;i<count;++i)for(u8 reg:regs)
            {
                GIFPackedReg r;for(u32& lane:r.U32)lane=rng();
                if(reg==GIF_REG_STQ){const float stq[3]={(rng()%64)/32.0f,(rng()%64)/32.0f,rng()%40==0?0.0f:0.5f+(rng()%8)/4.0f};std::memcpy(r.U32,stq,12);}
                if(reg==GIF_REG_XYZ2||reg==GIF_REG_XYZF2)
                {
                    const u32 x=0x8000+(cx+out+(rng()%3?rng()%20:0))*16+(rng()%2?rng()%16:0),y=0x8000+(cy+(rng()%3?rng()%20:0))*16;
                    r.U32[0]=(r.U32[0]&0xffff0000)|(x&0xffff);r.U32[1]=(r.U32[1]&0xffff0000)|(y&0xffff);
                    // None, a few, the first two as the games do, or many.
                    const bool skip=adcs==1?rng()%9==0:adcs==2?i<2:adcs==3&&rng()%3==0;
                    r.U32[3]=(r.U32[3]&~0x8000u)|(skip?0x8000u:0u);
                }
                packet.push_back(r);
            }
            script.push_back(std::move(packet));
        }
    }
    return script;
}

static void GSTagPrefixTests()
{
    const auto saved=GSConfig;
    const ScopedGuard restore([&](){GSConfig=saved;EmuCoreXOracleSetGSCarryingLayouts(true,false);EmuCoreXOracleSetGSXYZ2Batch(true,false,0);EmuCoreXOracleSetGSAllScaleKernel(true);});
    auto state=std::make_unique<GSPackedBatchOracle>();
    GSConfig.UserHacks_ReadTCOnClose=false;GSConfig.UserHacks_ForceEvenSpritePosition=false;GSConfig.UserHacks_HalfPixelOffset=GSHalfPixelOffset::Native;
    u32 wrong=0,programs=0;u64 scalars=0,batches=0,batched=0,auto_flushes=0,drawn=0;
    for(const auto level:{GSHWAutoFlushLevel::Disabled,GSHWAutoFlushLevel::SpritesOnly,GSHWAutoFlushLevel::Enabled})
    for(const bool buffering:{false,true})
    for(const float scale:{1.0f,2.0f})
    for(u32 seed=1;seed<=250;++seed)
    {
        std::mt19937 rng(seed*6151+static_cast<u32>(level)*31+buffering+static_cast<u32>(StressSalt()>>32));
        GSConfig.UpscaleMultiplier=scale;GSConfig.UserHacks_Limit24BitDepth=static_cast<GSLimit24BitDepth>(seed%5<3?0:seed%5-2);
        const auto script=MakeTagPrefixes(rng);
        const u32 split=seed%6==0?1+seed%13:0;
        std::vector<std::vector<u8>> expected;std::vector<u8> expected_draws;
        for(const bool candidate:{false,true})
        {
            // Draw buffers have handlers of their own, which look at a tag as a whole: there it is chunks against vertices.
            EmuCoreXOracleSetGSCarryingLayouts(candidate||buffering,false);EmuCoreXOracleSetGSXYZ2Batch(candidate,true,0);
            EmuCoreXOracleSetGSAllScaleKernel(candidate||!buffering);
            state->BeginShortDraws(buffering,false);state->ForceEngineAutoFlush(level);
            u32 first=~0u;
            for(u32 i=0;i<script.size();++i)
            {
                state->Submit(script[i],split);
                auto now=state->CarryingSnapshot();
                if(!candidate)expected.push_back(std::move(now));
                else if(first==~0u&&now!=expected[i])first=i;
            }
            state->EndShortDraws();
            if(!candidate){expected_draws=state->draws;drawn+=state->drawCount;auto_flushes+=state->autoFlushes;continue;}
            ++programs;
            if(first!=~0u||state->draws!=expected_draws)
            {
                if(wrong++<8)std::printf("GS_TAG_PREFIX level=%u buffering=%d scale=%g seed=%u first=%d of %zu draws=%d\n",static_cast<u32>(level),buffering,scale,seed,
                    static_cast<int>(first),script.size(),state->draws==expected_draws);
            }
            if(level!=GSHWAutoFlushLevel::Enabled&&!buffering&&!split)
            {
                u64 stats[5]{};EmuCoreXOracleGSXYZ2BatchStats(stats);
                scalars+=stats[2];batches+=stats[3];batched+=stats[4];
            }
        }
    }
    std::printf("GS_TAG_PREFIX wrong=%u of %u, drawn=%llu flushed by themselves=%llu, tags of XYZ2: alone=%llu batches=%llu vertices=%llu\n",wrong,programs,
        (unsigned long long)drawn,(unsigned long long)auto_flushes,(unsigned long long)scalars,(unsigned long long)batches,(unsigned long long)batched);
    Check(wrong==0,"tags after changed registers leave the state of one register at a time after every write");
    Check(auto_flushes>1000&&drawn>20000,"the programs draw, and some draws flush themselves");
    Check(batches>10000&&scalars*20<batched,"changed registers cost a tag of XYZ2 one vertex on its own at most");
}

// Many draws of a few vertices: what waits for a first primitive, a first primitive that is rejected, and all that
// a state write in between moves. The state after every write has to be that of one vertex at a time.
static void GSShortDrawTests()
{
    const auto saved=GSConfig;
    const ScopedGuard restore([&](){GSConfig=saved;EmuCoreXOracleSetGSAllScaleKernel(true);});
    auto state=std::make_unique<GSPackedBatchOracle>();
    GSConfig.UserHacks_AutoFlush=GSHWAutoFlushLevel::Disabled;GSConfig.AutoFlushSW=false;
    GSConfig.UserHacks_ReadTCOnClose=false;GSConfig.UserHacks_ForceEvenSpritePosition=false;
    GSConfig.UserHacks_HalfPixelOffset=GSHalfPixelOffset::Native;
    constexpr u32 SEEDS=240;
    u32 wrong=0,wrong_draws=0,buffers=0;
    u64 kicked=0,by_chunks=0,drawn=0;
    for(u32 mode=0;mode<3;++mode)
    for(float scale:{1.0f,1.25f,2.0f,4.0f})
    for(u32 seed=1;seed<=SEEDS;++seed)
    {
        std::mt19937 rng(seed*7919+mode);
        GSConfig.UpscaleMultiplier=scale;
        GSConfig.UserHacks_Limit24BitDepth=static_cast<GSLimit24BitDepth>(seed%5<3?0:seed%5-2);
        const u32 kind=seed%(LAYERS_KINDS+WEAVE_KINDS);
        const auto script=seed<=SEEDS*2/3?MakeShortDraws(rng,seed):CutAtTags(kind<LAYERS_KINDS?
            MakeLayerScript(static_cast<GSLayerKind>(kind),seed,30):MakeWeaveScript(static_cast<GSWeaveKind>(kind-LAYERS_KINDS),seed,20));
        const u32 split=seed%4==0?1+seed%13:0;
        std::vector<std::vector<u8>> expected;std::vector<u8> expected_draws;
        for(bool candidate:{false,true})
        {
            EmuCoreXOracleSetGSAllScaleKernel(candidate);
            state->BeginShortDraws(mode!=0,mode==2);
            u32 first=~0u;
            for(u32 i=0;i<script.size();++i)
            {
                state->Submit(script[i],split);
                buffers=std::max(buffers,state->DrawBuffersInUse());
                auto now=state->CarryingSnapshot();
                if(!candidate)expected.push_back(std::move(now));
                else if(first==~0u&&now!=expected[i])
                {
                    first=i;
                    // m_v 0, m_q 32, head 36, tail 40, next 44, xy_tail 48, xy 52, xyhead 116, indices 132, areas 136, state after them.
                    std::printf("GS_SHORT_DRAWS at:");
                    for(u32 at=0,shown=0;at+4<=std::min(now.size(),expected[i].size())&&shown<8;at+=4)
                        if(std::memcmp(&now[at],&expected[i][at],4)!=0)
                        {
                            u32 is,was;std::memcpy(&is,&now[at],4);std::memcpy(&was,&expected[i][at],4);
                            std::printf(" %u=%x/%x",at,is,was);++shown;
                        }
                    std::printf(" size=%zu/%zu\n",now.size(),expected[i].size());
                }
            }
            state->EndShortDraws();
            if(!candidate){expected_draws=state->draws;drawn+=state->drawCount;continue;}
            wrong+=first!=~0u;wrong_draws+=state->draws!=expected_draws;
            if(state->draws!=expected_draws)
            {
                std::printf("GS_SHORT_DRAWS drawn (offset=now/expected):");
                for(u32 at=0,shown=0;at+4<=std::min(state->draws.size(),expected_draws.size())&&shown<16;at+=4)
                    if(std::memcmp(&state->draws[at],&expected_draws[at],4)!=0)
                    {
                        u32 is,was;std::memcpy(&is,&state->draws[at],4);std::memcpy(&was,&expected_draws[at],4);
                        std::printf(" %u=%x/%x",at,is,was);++shown;
                    }
                std::printf(" size=%zu/%zu\n",state->draws.size(),expected_draws.size());
            }
            if(first!=~0u||state->draws!=expected_draws)
                std::printf("GS_SHORT_DRAWS mode=%u scale=%g seed=%u first=%u of %zu draws=%u\n",mode,scale,seed,first,script.size(),state->draws==expected_draws);
            u64 stats[4]{};EmuCoreXOracleGSAllScaleKernelStats(stats);
            if(mode&&seed<=SEEDS*2/3)
            {
                by_chunks+=stats[1];
                for(const auto& run:script)if(run.size()>2)kicked+=run.size()/3;
            }
        }
    }
    std::printf("GS_SHORT_DRAWS wrong=%u draws=%u of %u, drawn=%llu, buffered vertices=%llu by chunks=%llu, buffers=%u\n",wrong,wrong_draws,3*4*SEEDS,
        (unsigned long long)drawn,(unsigned long long)kicked,(unsigned long long)by_chunks,buffers);
    Check(buffers>=2,"short draws go through several draw buffers");
    Check(wrong==0,"short draws leave the state of one vertex at a time after every write");
    Check(wrong_draws==0,"short draws reach the renderer as those of one vertex at a time");
    // Fans, lines, AA1 and a scissor of nothing have no chunks, and the vertices ahead of a buffer's first primitive neither.
    Check(by_chunks*100>kicked*45,"short draws go through chunks from their first primitive on");
    GSTagPrefixTests();
}
#endif
