// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Include after vif_narrow_load. Suite vif-rand: unpacks of every format, mask, mode and cycle the way games send them, one after
// another from a pool that repeats, through the real dispatch, held against a model that knows nothing of the recompiler.
namespace VifRandOracle
{
    using Quad = std::array<u32,4>;
    constexpr std::array<u32,13> kFormats{0,1,2,4,5,6,8,9,10,12,13,14,15};
    constexpr const char* kNames[16]={"S-32","S-16","S-8","","V2-32","V2-16","V2-8","","V3-32","V3-16","V3-8","","V4-32","V4-16","V4-8","V4-5"};
    u32 Element(const u8* p,u32 width,bool usn)
    {
        if(width==4){u32 v;std::memcpy(&v,p,4);return v;}
        if(width==2){u16 v;std::memcpy(&v,p,2);return usn?v:u32(s32(s16(v)));}
        return usn?*p:u32(s32(s8(*p)));
    }
    // Returns the number of bytes from `address` to the end of the last row, or 0 if it would not fit `size` (nothing is written then).
    u32 Model(const nVifBlock& b,const u8* source,u8* dest,u32 address,u32 size,Quad& row,const Quad& col)
    {
        const u32 format=b.upkType&15,n=(format>>2)+1,width=format==15?2:4u>>(format&3);
        const bool usn=b.upkType&32,masked=b.upkType&16;
        const u32 mode=format==15?0:b.mode,count=b.num?b.num:256,wl=b.wl?b.wl:256;
        const bool fill=b.cl<wl;const u32 cycleSize=fill?b.cl:wl,blockSize=fill?wl:b.cl;
        {
            u32 at=address,cycle=0;
            for(u32 i=0;i<count;++i){at+=16;if(at>size)return 0;if(++cycle==blockSize)cycle=0;else if(!fill&&cycle==cycleSize){at+=(blockSize-cycleSize)*16;cycle=0;}}
        }
        const u32 begin=address;u32 end=address,src=0,cycle=0,row_number=0;Quad pair{};
        for(u32 i=0;i<count;++i)
        {
            const bool consumed=cycle<cycleSize;
            if(consumed&&(format==9||format==10))++row_number;
            Quad v{};
            const u8* p=source+src;
            if(n==1)v.fill(Element(p,width,usn));
            else if(n==2)
            {
                if(row_number==0)for(u32 k=0;k<4;++k)pair[k]=Element(p+k*width,width,usn);
                for(u32 k=0;k<4;++k)v[k]=pair[(row_number?2:0)+(k&1)];
                if(width==4&&b.aligned)v[3]=0;
            }
            else if(format==15)
            {
                const u32 c=Element(p,2,true);
                v={(c&31)<<3,((c>>5)&31)<<3,((c>>10)&31)<<3,(c>>15)<<7};
            }
            else
            {
                for(u32 k=0;k<4;++k)v[k]=Element(p+k*width,width,usn);
                if(n==3&&width!=2&&row_number!=b.aligned)v[3]=0;
                if(n==3&&width==2&&!(row_number&1)&&(((row_number/4)+5-b.aligned)&3)==0)v[3]=0;
            }
            for(u32 k=0;k<4;++k)
            {
                const u32 m=masked?(b.mask>>(std::min(cycle,3u)*8+k*2))&3:0;
                if(m==3)continue;
                u32 x=v[k];
                if(m==1)x=row[k];
                else if(m==2)x=col[std::min(cycle,3u)];
                else
                {
                    if(mode==1||mode==2)x+=row[k];
                    if(mode>=2)row[k]=x;
                }
                std::memcpy(dest+address+k*4,&x,4);
            }
            address+=16;end=address;
            if(consumed)
            {
                src+=format==15?2:n*width;
                if(n==2||format==8)row_number^=1;
            }
            if(++cycle==blockSize)cycle=0;
            else if(!fill&&cycle==cycleSize){address+=(blockSize-cycleSize)*16;cycle=0;}
        }
        return end-begin;
    }
    nVifBlock RandomBlock(std::mt19937& rng)
    {
        nVifBlock b{};
        const u32 format=kFormats[rng()%kFormats.size()];
        const bool mask=rng()%3==0;
        b.upkType=format|(rng()&32)|(mask?16:0);
        b.num=static_cast<u8>(rng()%8==0?rng():1+rng()%24);
        b.mode=rng()%3?0:rng()&3;
        const u32 shape=rng()%8; // most games: every row, then every second or third one
        if(shape<4)b.cl=b.wl=static_cast<u8>(1+rng()%4);
        else if(shape<6){b.wl=static_cast<u8>(1+rng()%4);b.cl=static_cast<u8>(b.wl+rng()%5);}
        else if(shape==6){b.cl=static_cast<u8>(1+rng()%3);b.wl=static_cast<u8>(b.cl+1+rng()%4);}
        else {b.cl=static_cast<u8>(rng()%7);b.wl=static_cast<u8>(rng()%7);}
        if(b.cl==0&&b.wl!=0&&!mask)b.cl=b.wl; // nothing is ever read: only filling with a mask makes sense there
        if(rng()%2)b.mask=rng();
        else {constexpr std::array<u32,6> usual{0xffffff00,0xc0c0c0c0,0x40404040,0x80808080,0x3f3f3f3f,0x55aa00ff};b.mask=usual[rng()%usual.size()];}
        b.aligned=static_cast<u8>(format==9?rng()&3:rng()&1);
        return b;
    }
}
void RunVifRandTests()
{
    using namespace VifRandOracle;
    cpuinfo_initialize();const auto config=EmuConfig;EmuConfig=EcxConfig();EmuConfig.Speedhacks.vuThread=false;
    if(!SysMemory::Allocate()){EmuConfig=config;Check(false,"allocate memory for random unpacks");return;}
    const auto v0=vif0,v1=vif1;const auto r0=vif0Regs,r1=vif1Regs;
    const ScopedGuard restore([&]{EmuConfig=config;vif0=v0;vif1=v1;vif0Regs=r0;vif1Regs=r1;g_vifRecentRule=0;});
    VifUnpackSSE_Init();
    const auto knob=[](const char* name,u32 usual){const char* v=std::getenv(name);return v?static_cast<u32>(std::strtoul(v,nullptr,10)):usual;};
    const u32 seed=knob("VIF_SEED",1),programs=knob("VIF_COUNT",400);
    struct Result{u32 wrong=0,runs=0;};
    const auto run=[&](int rule,u32 first,u32 count,bool say){
        Result result;std::vector<u8> source(256*16+64),expected(0x4000);
        for(u32 program=0;program<count;++program)
        {
            std::mt19937 rng(first+program);g_vifRecentRule=rule;
            const u32 index=rng()&1,size=index?0x4000:0x1000;
            auto& vif=index?vif1:vif0;auto& regs=index?vif1Regs:vif0Regs;auto& vu=index?VU1:VU0;
            resetNewVif(index);
            for(u8& x:source)x=static_cast<u8>(rng());
            for(u32 i=0;i<size;i+=4){const u32 x=rng();std::memcpy(expected.data()+i,&x,4);}
            std::memcpy(vu.Mem,expected.data(),size);
            Quad row,col;for(u32 k=0;k<4;++k){row[k]=rng();col[k]=rng();}
            std::memcpy(&vif.MaskRow,row.data(),16);std::memcpy(&vif.MaskCol,col.data(),16);
            std::vector<nVifBlock> pool(12);for(auto& b:pool)b=RandomBlock(rng);
            for(u32 i=1;i<pool.size();i+=3){pool[i]=pool[i-1];pool[i].upkType|=16;pool[i].mask=rng();} // only the mask differs
            for(u32 step=0;step<60;++step)
            {
                if(rng()%40==0)resetNewVif(index);
                if(rng()%6==0)pool[rng()%pool.size()]=RandomBlock(rng);
                const nVifBlock& b=pool[rng()%pool.size()];
                const u32 address=(rng()%(size/16))*16&(rng()&1?~0u:size/2-16),at=(rng()&15);
                Quad row_before=row;
                if(!Model(b,source.data()+at,expected.data(),address,size,row,col)){row=row_before;continue;}
                vif.cmd=b.upkType&31;vif.usn=(b.upkType>>5)&1;vif.cl=0;vif.tag.addr=address;vif.start_aligned=b.aligned;
                regs.num=b.num?b.num:256;regs.mode=b.mode;regs.mask=b.mask;regs.cycle.cl=b.cl;regs.cycle.wl=b.wl;
                const bool fill=b.cl<(b.wl?b.wl:256);
                if(index)dVifUnpack<1>(source.data()+at,fill);else dVifUnpack<0>(source.data()+at,fill);
                ++result.runs;
                Quad got_row;std::memcpy(got_row.data(),&vif.MaskRow,16);
                if(std::memcmp(vu.Mem,expected.data(),size)||got_row!=row||std::memcmp(&vif.MaskCol,col.data(),16))
                {
                    u32 where=0;while(where<size&&vu.Mem[where]==expected[where])++where;
                    if(say&&result.wrong<12)
                        std::printf("VIFRAND %u.%u vif%u %s%s%s mode=%u num=%u cl=%u wl=%u mask=%08x aligned=%u address=%x differs at %x%s\n",first+program,step,index,
                            kNames[b.upkType&15],b.upkType&32?" u":"",b.upkType&16?" masked":"",b.mode,b.num,b.cl,b.wl,b.mask,b.aligned,address,where,got_row!=row?" and the row":"");
                    ++result.wrong;break;
                }
            }
        }
        g_vifRecentRule=0;return result;
    };
    const Result good=run(0,seed,programs,true);
    std::printf("VIFRAND programs=%u unpacks=%u wrong=%u\n",programs,good.runs,good.wrong);
    Check(good.runs>programs*30&&good.wrong==0,"random unpacks leave the memory and the row the model says");
    const Result bad=run(2,seed,programs,false);
    std::printf("VIFRAND told apart without the mask: wrong=%u\n",bad.wrong);
    Check(bad.wrong>0,"recent routines told apart without the mask are noticed");
    const Result same=run(4,seed,programs,false);
    std::printf("VIFRAND expanded rows in one set of registers: wrong=%u\n",same.wrong);
    Check(same.wrong>0,"a row that is lost before it is stored is noticed");
    // A routine that outlives a reset is not run here to see it: its code is gone and anything may be in its place.
    for(int rule=0;rule<=1;++rule)
    {
        u32 before=0,after=0;
        const auto used=[]{u32 n=0;for(const auto& e:nVif[1].recent.entries)n+=e.hash_key!=~0u;return n;};
        run(0,seed,20,false);before=used();
        g_vifRecentRule=rule;resetNewVif(1);g_vifRecentRule=0;after=used();nVif[1].recent.Reset();
        std::printf("VIFRAND recent routines %u, after a reset%s %u\n",before,rule?" that leaves them":"",after);
        Check(before>0&&(rule?after==before:after==0),rule?"recent routines that outlive a reset are noticed":"a reset forgets the recent routines");
    }
    // The map: instructions a row takes, over all blocks of a format as they come here.
    struct Cost{u64 rows=0,insns=0;};std::array<std::array<Cost,3>,16> map{};
    std::mt19937 rng(7);u8* code=SysMemory::GetEERec()+0x2300000;
    for(u32 i=0;i<6000;++i)
    {
        const nVifBlock b=RandomBlock(rng);const u32 bytes=EmuCoreXOracleCompileVifPairCopy(1,&b,code,0x10000,true);
        Cost& c=map[b.upkType&15][b.upkType&16?2:b.mode?1:0];c.rows+=b.num?b.num:256;c.insns+=bytes/4;
    }
    for(u32 f:kFormats)
        std::printf("VIFCOST %-6s instructions a row: plain %.2f, mode %.2f, masked %.2f\n",kNames[f],
            double(map[f][0].insns)/map[f][0].rows,double(map[f][1].insns)/map[f][1].rows,double(map[f][2].insns)/map[f][2].rows);
}
