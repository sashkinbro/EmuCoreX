// SPDX-FileCopyrightText: 2026 ARMSX2 Contributors
// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Adapted from GSVertexKickKernel.h at cb78946d6ed0678b82fa3e0409c10124265ec18d.
// Local native-grid triangle/sprite kernel. Buffer ownership and flushing stay in GSState.
#pragma once

#include "GS/Renderers/Common/GSVertex.h"
#include "Config.h"
#include "GS/GSFusedVertexTrace.h"

namespace GSStripKickKernel
{
    constexpr u32 kChunkVertices=128;
    // As many as the ring holds: a chunk writes all of it, and its last four vertices are one group for BuildMirrorQuad().
    constexpr u32 kMinVertices=4;
    constexpr u64 kBandX=0x0fffffffull,kBandY=kBandX<<28,kOutcode=0xfull<<56,kAdc=1ull<<60;
    struct Bounds {s32 l,t,r,b;};
    struct Entry {u64 xy,meta;};
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    // Native-only controls retain the old member path as a differential oracle.
    inline thread_local bool LocalFmmEnabled=true,LocalFmmObserve=false;
    inline thread_local u32 LocalFmmMutation=0;
    inline thread_local u64 LocalFmmStats[3]={}; // local chunks, initialized copies, touched commits
    inline thread_local u64 MemberFmmChunks=0;
#endif

    __forceinline_odr bool InDomain(s32 x,s32 y)
    {
        return x>=-65535&&x<=65535&&y>=-65535&&y<=65535;
    }
    __forceinline_odr Bounds BandedBounds(const GSVector4i& cull)
    {
        return {(cull.x+14)>>4,(cull.y+14)>>4,(cull.z-1)>>4,(cull.w-1)>>4};
    }
    __forceinline_odr bool ScissorInDomain(const GSVector4i& cull)
    {
        return cull.x>=-0x100000&&cull.x<=0x100000&&cull.y>=-0x100000&&cull.y<=0x100000&&
            cull.z>=-0x100000&&cull.z<=0x100000&&cull.w>=-0x100000&&cull.w<=0x100000;
    }
    __forceinline_odr Entry MakeEntry(s32 x,s32 y,const Bounds& bounds)
    {
        // Callers prove the coordinate domain first. Subtracting one and
        // packing the signed bands therefore never overflows a signed word.
        const s32 bx=(x-1)>>4,by=(y-1)>>4;
        const u32 oc=static_cast<u32>(bx<bounds.l)|(static_cast<u32>(bx>=bounds.r)<<1)|
            (static_cast<u32>(by<bounds.t)<<2)|(static_cast<u32>(by>=bounds.b)<<3);
        return {static_cast<u32>(x)|(static_cast<u64>(static_cast<u32>(y))<<32),
            (static_cast<u64>(static_cast<u32>(bx))&kBandX)|
            ((static_cast<u64>(static_cast<u32>(by))<<28)&kBandY)|(static_cast<u64>(oc)<<56)};
    }
    __forceinline_odr u32 Reject(u64 xy0,u64 meta0,u64 xy1,u64 meta1,u64 xy2,u64 meta2)
    {
        const u64 difference=(meta0^meta1)|(meta0^meta2);
        return ((meta0&meta1&meta2&kOutcode)!=0)||
            ((difference&kBandX)==0)||((difference&kBandY)==0)||
            xy0==xy1||xy0==xy2||xy1==xy2;
    }
    __forceinline_odr u32 RejectPair(u64 meta0,u64 meta1)
    {
        const u64 difference=meta0^meta1;
        return ((meta0&meta1&kOutcode)!=0)||
            ((difference&kBandX)==0)||((difference&kBandY)==0);
    }
    __forceinline_odr GSVector4i XY(u64 packed)
    {
        return GSVector4i(vreinterpretq_s32_u64(vdupq_n_u64(packed)));
    }

#if defined(ARCH_ARM64)
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
    inline thread_local bool MirrorObserve=false;
    inline thread_local u64 MirrorStats[3]={}; // actual quad calls, scalar entries, overlap-tail quads
#endif
    // Native-grid specialization of GSVertexKickKernel::BuildMirrorQuad.
    // Only provisional side arrays are written; last-register and primitive
    // state are not touched by an idempotent overlap-tail rebuild.
    struct MirrorBounds {int32x4_t ofx,ofy,l,t,r,b;};
    __forceinline_odr MirrorBounds MakeMirrorBounds(const Bounds& bounds,s32 ofx,s32 ofy)
    {
        return {vdupq_n_s32(ofx),vdupq_n_s32(ofy),vdupq_n_s32(bounds.l),
            vdupq_n_s32(bounds.t),vdupq_n_s32(bounds.r),vdupq_n_s32(bounds.b)};
    }
    template<bool observe=false>
    __forceinline_odr void BuildMirrorQuad(uint32x4_t v0,uint32x4_t v1,uint32x4_t v2,uint32x4_t v3,
        const MirrorBounds& k,u64* RESTRICT sideXY,u64* RESTRICT sideMeta)
    {
        const uint64x2_t a01=vreinterpretq_u64_u32(vzip1q_u32(v0,v1));
        const uint64x2_t a23=vreinterpretq_u64_u32(vzip1q_u32(v2,v3));
        const uint64x2_t b01=vreinterpretq_u64_u32(vzip2q_u32(v0,v1));
        const uint64x2_t b23=vreinterpretq_u64_u32(vzip2q_u32(v2,v3));
        const uint32x4_t X=vreinterpretq_u32_u64(vzip1q_u64(a01,a23));
        const uint32x4_t Y=vreinterpretq_u32_u64(vzip2q_u64(a01,a23));
        const uint32x4_t F=vreinterpretq_u32_u64(vzip2q_u64(b01,b23));
        const uint32x4_t mask16=vdupq_n_u32(65535);
        const int32x4_t wx=vsubq_s32(vreinterpretq_s32_u32(vandq_u32(X,mask16)),k.ofx);
        const int32x4_t wy=vsubq_s32(vreinterpretq_s32_u32(vandq_u32(Y,mask16)),k.ofy);
        const int32x4_t bx=vshrq_n_s32(vsubq_s32(wx,vdupq_n_s32(1)),4);
        const int32x4_t by=vshrq_n_s32(vsubq_s32(wy,vdupq_n_s32(1)),4);
        uint32x4_t oc=vandq_u32(vcltq_s32(bx,k.l),vdupq_n_u32(1));
        oc=vorrq_u32(oc,vandq_u32(vcgeq_s32(bx,k.r),vdupq_n_u32(2)));
        oc=vorrq_u32(oc,vandq_u32(vcltq_s32(by,k.t),vdupq_n_u32(4)));
        oc=vorrq_u32(oc,vandq_u32(vcgeq_s32(by,k.b),vdupq_n_u32(8)));
        oc=vorrq_u32(oc,vshrq_n_u32(vandq_u32(F,vdupq_n_u32(0x8000)),11));
        const uint32x4_t lo=vorrq_u32(vandq_u32(vreinterpretq_u32_s32(bx),vdupq_n_u32(0x0fffffff)),
            vshlq_n_u32(vreinterpretq_u32_s32(by),28));
        const uint32x4_t hi=vorrq_u32(vandq_u32(vshrq_n_u32(vreinterpretq_u32_s32(by),4),vdupq_n_u32(0x00ffffff)),
            vshlq_n_u32(oc,24));
        vst1q_u64(sideXY,vreinterpretq_u64_u32(vzip1q_u32(vreinterpretq_u32_s32(wx),vreinterpretq_u32_s32(wy))));
        vst1q_u64(sideXY+2,vreinterpretq_u64_u32(vzip2q_u32(vreinterpretq_u32_s32(wx),vreinterpretq_u32_s32(wy))));
        vst1q_u64(sideMeta,vreinterpretq_u64_u32(vzip1q_u32(lo,hi)));
        vst1q_u64(sideMeta+2,vreinterpretq_u64_u32(vzip2q_u32(lo,hi)));
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if constexpr(observe)++MirrorStats[0];
#endif
    }
    struct ParseConstants
    {
        uint8x16_t colourIndices={0,1,2,3,4,5,6,7,16,20,24,28,8,9,10,11};
        uint8x16_t fogIndices={0,1,4,5,24,25,26,255,255,255,255,255,28,255,255,255};
        uint8x16_t xyzIndices={0,1,4,5,8,9,10,11,16,17,18,19,20,21,22,23}; // the position, then UV and FOG
        uint32x4_t qMin={0,0,0x00800000,0};
        uint64x2_t uvfog;
    };
    template<bool fog,GSLimit24BitDepth depth>
    __forceinline_odr void Decode(const GIFPackedReg* RESTRICT packet,uint32x4_t xyz,GSVertex& output,
        const ParseConstants& k)
    {
        uint32x4_t stq=vld1q_u32(packet[0].U32);
        stq=vorrq_u32(stq,vandq_u32(vceqq_u32(stq,vdupq_n_u32(0)),k.qMin));
        const uint8x16x2_t colours={{vreinterpretq_u8_u32(stq),vreinterpretq_u8_u32(vld1q_u32(packet[1].U32))}};
        const GSVector4i m0(vreinterpretq_s32_u8(vqtbl2q_u8(colours,k.colourIndices)));
        GSVector4i m1;
        if constexpr(fog)
        {
            const uint8x16x2_t table={{vreinterpretq_u8_u32(xyz),vreinterpretq_u8_u32(vshrq_n_u32(xyz,4))}};
            m1=GSVector4i(vreinterpretq_s32_u32(vcopyq_laneq_u32(vreinterpretq_u32_u8(vqtbl2q_u8(table,k.fogIndices)),2,
                vreinterpretq_u32_u64(k.uvfog),0)));
        }
        else
        {
            const uint8x16x2_t table={{vreinterpretq_u8_u32(xyz),vreinterpretq_u8_u64(k.uvfog)}};
            m1=GSVector4i(vreinterpretq_s32_u8(vqtbl2q_u8(table,k.xyzIndices)));
        }
        if constexpr(depth==GSLimit24BitDepth::PrioritizeUpper)
            m1.U32[1]=((m1.U32[1]>>8)&~0xffu)|(m1.U32[1]&0xffu);
        else if constexpr(depth==GSLimit24BitDepth::PrioritizeLower)
            m1.U32[1]&=0x00ffffff;
        output.m[0]=m0;output.m[1]=m1;
    }
    // Parse each vertex once, but build its signed mirror in four-wide groups.
    template<bool fog,GSLimit24BitDepth depth,bool observe=false>
    __forceinline_odr void ParseRows(const GIFPackedReg* RESTRICT packet,u32 count,
        GSVertex* RESTRICT provisional,u64* RESTRICT sideXY,u64* RESTRICT sideMeta,
        const Bounds& bounds,s32 ofx,s32 ofy,u64 uvfog)
    {
        ParseConstants constants;
        constants.uvfog=vdupq_n_u64(uvfog);
        const MirrorBounds mirror=MakeMirrorBounds(bounds,ofx,ofy);
        u32 i=0;
        const GIFPackedReg* RESTRICT row=packet;
        for(const u32 quads=count&~3u;i<quads;i+=4,row+=4*3)
        {
            const uint32x4_t p0=vld1q_u32(row[2].U32),p1=vld1q_u32(row[5].U32),p2=vld1q_u32(row[8].U32),p3=vld1q_u32(row[11].U32);
            GSVertex* const out=provisional+i;
            Decode<fog,depth>(row,p0,out[0],constants);Decode<fog,depth>(row+3,p1,out[1],constants);
            Decode<fog,depth>(row+6,p2,out[2],constants);Decode<fog,depth>(row+9,p3,out[3],constants);
            BuildMirrorQuad<observe>(p0,p1,p2,p3,mirror,sideXY+i,sideMeta+i);
        }
        if(i<count&&count>=4)
        {
            // The final four real inputs cover the remainder without any
            // scalar metadata tail or read before/after this bounded packet.
            const u32 back=count-4;
            BuildMirrorQuad<observe>(vld1q_u32(packet[(back+0)*3+2].U32),
                vld1q_u32(packet[(back+1)*3+2].U32),vld1q_u32(packet[(back+2)*3+2].U32),
                vld1q_u32(packet[(back+3)*3+2].U32),mirror,sideXY+back,sideMeta+back);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if constexpr(observe)++MirrorStats[2];
#endif
            for(;i<count;++i,row+=3)Decode<fog,depth>(row,vld1q_u32(row[2].U32),provisional[i],constants);
            return;
        }
        for(;i<count;++i,row+=3)
        {
            Decode<fog,depth>(row,vld1q_u32(row[2].U32),provisional[i],constants);
            const Entry entry=MakeEntry(static_cast<s32>(row[2].XYZ2.X)-ofx,
                static_cast<s32>(row[2].XYZ2.Y)-ofy,bounds);
            sideXY[i]=entry.xy;sideMeta[i]=entry.meta|(static_cast<u64>(row[2].U32[3]&0x8000)<<45);
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if constexpr(observe)++MirrorStats[1];
#endif
        }
    }
    template<bool fog,GSLimit24BitDepth depth>
    __forceinline_odr void Parse(const GIFPackedReg* RESTRICT packet,u32 count,
        GSVertex* RESTRICT provisional,u64* RESTRICT sideXY,u64* RESTRICT sideMeta,
        const Bounds& bounds,s32 ofx,s32 ofy,u64 uvfog)
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(MirrorObserve)
        {
            ParseRows<fog,depth,true>(packet,count,provisional,sideXY,sideMeta,bounds,ofx,ofy,uvfog);
            return;
        }
#endif
        ParseRows<fog,depth,false>(packet,count,provisional,sideXY,sideMeta,bounds,ofx,ofy,uvfog);
    }
#endif

    // The only state-machine pass. No GSState helper can observe provisional
    // writes, grow a buffer or flush in this bounded chunk.
    template<u32 prim=GS_TRIANGLESTRIP,bool writeRing=true,bool observe=false,bool trackAcc=false,class Cursor>
    __forceinline_odr GSVector4i Emit(Cursor& cursor,GSVector4i* RESTRICT ring,
        const Entry* RESTRICT seed,const u64* RESTRICT sideXY,const u64* RESTRICT sideMeta,
        u32 count,u32& accState,u32& scalarCulls,GSFusedVertexTrace::State& trace,u32 traceKey,bool* accTouched=nullptr
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        ,u32 mutation=0
#endif
        ,bool spriteQFix=false)
    {
        static_assert(prim==GS_TRIANGLESTRIP||prim==GS_TRIANGLELIST||prim==GS_SPRITE);
        constexpr bool strip=prim==GS_TRIANGLESTRIP,sprite=prim==GS_SPRITE;
        constexpr u32 n=sprite?2u:3u;
        GSVertex* RESTRICT vertices=cursor.vb;
        u32 head=cursor.head,tail=cursor.tail,next=cursor.next,itail=cursor.itail;
        const u32 xyTail=cursor.xy_tail;
        const GSVertex* provisional=vertices+tail;
        u16* RESTRICT indices=cursor.ib+itail;
        u64 xy0=seed[(xyTail-1)&3].xy,meta0=seed[(xyTail-1)&3].meta;
        u64 xy1=seed[(xyTail-2)&3].xy,meta1=seed[(xyTail-2)&3].meta;
        u64 xy2=0,meta2=0;
        // The corners of all that is accepted, still in 1/16: rounding them to pixels keeps their order, so once at the end does it.
        int32x2_t low=vdup_n_s32(0x7fffffff),high=vdup_n_s32(-0x7fffffff-1);
        const u32 firstIndex=itail;
        for(u32 i=0;i<count;++i)
        {
            xy2=xy1;meta2=meta1;xy1=xy0;meta1=meta0;xy0=sideXY[i];meta0=sideMeta[i];
            vertices[tail]=*provisional++;
            if(++tail-head<n)continue;
            if(meta0&kAdc)
            {
                if constexpr(strip)++head;
                else
                {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                    if constexpr(observe)
                    {
                        if(mutation==3)++head; // wrong strip-style list rewind
                        else tail=head;
                    }
                    else
#endif
                        tail=head;
                }
                continue;
            }
            if constexpr(observe)++scalarCulls;
            if(sprite?RejectPair(meta0,meta1):Reject(xy0,meta0,xy1,meta1,xy2,meta2))
            {
                if constexpr(strip)++head;
                else
                {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                    if constexpr(observe)
                    {
                        if(mutation==3)++head; // wrong strip-style list rewind
                        else tail=head;
                    }
                    else
#endif
                        tail=head;
                }
                continue;
            }
            if constexpr(strip) if(next<head)
            {
                vertices[next]=vertices[head];vertices[next+1]=vertices[head+1];vertices[next+2]=vertices[head+2];
                trace.Rewind(next);
                head=next;
            }
            indices[0]=static_cast<u16>(head);indices[1]=static_cast<u16>(head+1);
            if constexpr(!sprite)indices[2]=static_cast<u16>(head+2);
            if constexpr(sprite)
            {
                // The accepted pair owns the second corner's Q under the
                // live environment FST rule; current/last parses stay raw.
                bool fixQ=spriteQFix;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                if constexpr(observe)if(mutation==4)fixQ=false;
#endif
                if(fixQ)vertices[head].RGBAQ.Q=vertices[head+1].RGBAQ.Q;
            }
            indices+=n;itail+=n;tail=head+n;next=tail;
            if constexpr(strip)++head;else head=tail;
            if constexpr(sprite)trace.valid=false;
            else
            {
                trace.Triangle(vertices,tail-3,itail,traceKey);
                if constexpr(trackAcc)if(trace.valid)*accTouched=true;
            }
            const int32x2_t a=vcreate_s32(xy0),b=vcreate_s32(xy1);
            low=vmin_s32(vmin_s32(low,a),b);high=vmax_s32(vmax_s32(high,a),b);
            if constexpr(!sprite)
            {
                const int32x2_t c=vcreate_s32(xy2);
                low=vmin_s32(low,c);high=vmax_s32(high,c);
            }
        }
        accState=itail==firstIndex?0:firstIndex==0?2:1;
        const GSVector4i rect=accState?(GSVector4i(vcombine_s32(low,high))+GSVector4i(15,15,-1,-1)).sra32<4>()+GSVector4i(0,0,1,1):
            GSVector4i::zero();
        if constexpr(writeRing)
            for(u32 i=count-4;i<count;++i)ring[(xyTail+i)&3]=XY(sideXY[i]);
        cursor.head=head;cursor.tail=tail;cursor.next=next;cursor.itail=itail;cursor.xy_tail=xyTail+count;
        return rect;
    }

    // Fixed per-chunk inputs. No GSState owner or callback can enter the pure
    // two-pass run; its caller owns every grow/flush/snapshot/publication seam.
    template<class Parser> struct ChunkInvariants
    {
        Parser parser;
        Bounds bounds;
        s32 ofx,ofy;
        const Entry* seed;
        GSVector4i* ring;
        u64* sideXY;
        u64* sideMeta;
        GSFusedVertexTrace::State* trace;
        u32 traceKey;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        u64* outlinedWork = nullptr;
        u32 mutation = 0;
#endif
        bool spriteQFix = false;
    };
    struct ChunkOutput
    {
        GSVector4i last0,last1,rect;
        u32 accState,scalarCulls;
    };
    // Keep both passes together, but prevent LTO from fusing them into every
    // handler and its legacy seam kick. Quad and parse helpers stay inline here.
    template<u32 prim=GS_TRIANGLESTRIP,bool writeRing=true,bool observe=false,class Parser,class Cursor>
    __noinline void RunChunk(const GIFPackedReg* RESTRICT packet,u32 count,
        Cursor& cursor,const ChunkInvariants<Parser>& inv,ChunkOutput& output)
    {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(inv.outlinedWork)
        {
            ++inv.outlinedWork[0];
            inv.outlinedWork[2]+=count;
        }
#endif
        GSVertex* const provisional=cursor.vb+cursor.tail;
        inv.parser(packet,count,provisional,inv.sideXY,inv.sideMeta,inv.bounds,inv.ofx,inv.ofy);
        // Capture the last original parse before compaction can overwrite it.
        output.last0=GSVector4i(provisional[count-1].m[0]);
        output.last1=GSVector4i(provisional[count-1].m[1]);
        output.accState=output.scalarCulls=0;
        if constexpr(prim==GS_SPRITE)
        {
            // Sprite accepts only invalidate the triangle cache. Neither
            // initialized nor stale accumulator bytes belong to this path.
            output.rect=Emit<prim,writeRing,observe>(cursor,inv.ring,inv.seed,inv.sideXY,
                inv.sideMeta,count,output.accState,output.scalarCulls,*inv.trace,inv.traceKey,nullptr
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                ,inv.mutation
#endif
                ,inv.spriteQFix);
        }
        else
        {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
        if(!LocalFmmEnabled)
        {
            if(LocalFmmObserve)++MemberFmmChunks;
            output.rect=Emit<prim,writeRing,observe>(cursor,inv.ring,inv.seed,inv.sideXY,
                inv.sideMeta,count,output.accState,output.scalarCulls,*inv.trace,inv.traceKey,nullptr,inv.mutation);
            return;
        }
        if(LocalFmmObserve)++LocalFmmStats[0];
#endif
        auto& owner=*inv.trace;
        GSFusedVertexTrace::State local;
        // Scalar metadata is initialized even when the cache is invalid. Its
        // accumulator is not: preserve those stale bytes unless real work
        // touches an initialized/reset accumulator during this chunk.
        local.watermark=owner.watermark;local.indices=owner.indices;
        local.vertexEnd=owner.vertexEnd;local.key=owner.key;local.valid=owner.valid;
        if(local.valid)
        {
            local.acc=owner.acc;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(LocalFmmObserve)++LocalFmmStats[1];
#endif
        }
        else local.acc.Reset(false,false);
        bool accTouched=false;
        output.rect=Emit<prim,writeRing,observe,true>(cursor,inv.ring,inv.seed,inv.sideXY,
            inv.sideMeta,count,output.accState,output.scalarCulls,local,inv.traceKey,&accTouched
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            ,inv.mutation
#endif
            );
        if(accTouched)
        {
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
            if(LocalFmmMutation!=1)
#endif
            {
                owner.acc=local.acc;
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS)
                if(LocalFmmObserve)++LocalFmmStats[2];
#endif
            }
        }
        owner.watermark=local.watermark;owner.indices=local.indices;
        owner.vertexEnd=local.vertexEnd;owner.key=local.key;owner.valid=local.valid;
        }
    }
}
