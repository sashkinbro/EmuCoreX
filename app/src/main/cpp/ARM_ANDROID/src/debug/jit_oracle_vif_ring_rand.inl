// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Include after vif_rand. Suite vif-ring-rand: UNPACKs of every kind go through the ring to the thread of VU1 and are held against
// the same UNPACKs done at once by the thread that made them: memory, the row that modes add to, and the count of what was read.
void RunVifRingRandTests()
{
    using namespace VifRandOracle;
    cpuinfo_initialize();const auto config=EmuConfig;EmuConfig=EcxConfig();EmuConfig.Speedhacks.vuThread=false;
    if(!SysMemory::Allocate()){EmuConfig=config;Check(false,"allocate memory for unpacks through the ring");return;}
    const auto v1=vif1;const auto r1=vif1Regs;
    const ScopedGuard restore([&]{EmuConfig=config;vif1=v1;vif1Regs=r1;g_vifRecentRule=0;});
    VifUnpackSSE_Init();
    const auto knob=[](const char* name,u32 usual){const char* v=std::getenv(name);return v?static_cast<u32>(std::strtoul(v,nullptr,10)):usual;};
    const u32 seed=knob("VIF_SEED",1),programs=knob("VIF_COUNT",1500);
    struct Result{u32 wrong=0,row=0,count=0,runs=0,fills=0,rounds=0,longest=0;u64 bytes=0;};
    struct Packet{u32 kind;nVifBlock b;u32 address,at,size;Quad quad;}; // kind 0: UNPACK, 1: data, 2: row, 3: columns
    const auto run=[&](int rule,u32 first,u32 count,bool say){
        Result result;std::vector<u8> source(64*1024),before(0x4000),expected(0x4000);
        resetNewVif(1);std::memset(VU1.Mem,0,0x4000);
        Quad row{},col{};
        g_vifRecentRule=rule;EmuConfig.Speedhacks.vuThread=true;vu1Thread.Open();
        for(u32 program=0;program<count&&!(rule&&result.wrong+result.row+result.count);++program)
        {
            std::mt19937 rng(first+program);
            for(u32 i=0;i<source.size();i+=4){const u32 x=rng();std::memcpy(source.data()+i,&x,4);}
            std::vector<nVifBlock> pool(12);for(auto& b:pool)b=RandomBlock(rng);
            for(u32 i=1;i<pool.size();i+=3){pool[i]=pool[i-1];pool[i].upkType|=16;pool[i].mask=rng();} // only the mask differs
            std::vector<Packet> packets(60);
            for(Packet& p:packets)
            {
                const u32 kind=rng()%12;p.kind=kind<8?0:kind<10?1:kind-8;
                p.at=(rng()%4096)*4;for(u32& x:p.quad)x=rng();
                if(p.kind==0)
                {
                    p.b=pool[rng()%pool.size()];
                    p.address=(rng()%0x800)*16; // (the tag may have more bits than the memory)
                    const u32 format=p.b.upkType&15,width=format==15?2:((format>>2)+1)*(4u>>(format&3));
                    p.size=(width*(p.b.num?p.b.num:256)+4)&~3u; // as much as nVifUnpack() may send
                }
                else {p.address=(rng()%0x800)*4;p.size=(1+rng()%2048)*4;}
            }
            const auto prepare=[&](const Packet& p){
                const nVifBlock& b=p.b;
                vif1.cmd=(b.upkType&31)|0x60;vif1.usn=(b.upkType>>5)&1;vif1.cl=0;vif1.tag.addr=p.address;vif1.start_aligned=b.aligned;
                vif1Regs.num=b.num?b.num:256;vif1Regs.mode=b.mode;vif1Regs.mask=b.mask;vif1Regs.cycle.cl=b.cl;vif1Regs.cycle.wl=b.wl;
            };
            // At once, by this thread. The ring is empty and its thread sleeps.
            const u32 broken=g_vifRecentRule;g_vifRecentRule=0;EmuConfig.Speedhacks.vuThread=false;
            std::memcpy(before.data(),VU1.Mem,0x4000);
            std::memcpy(&vif1.MaskRow,row.data(),16);std::memcpy(&vif1.MaskCol,col.data(),16);
            for(const Packet& p:packets)
            {
                const u8* const data=source.data()+p.at;
                if(p.kind==1)std::memcpy(VU1.Mem+p.address,data,p.size);
                else if(p.kind==2)std::memcpy(&vif1.MaskRow,p.quad.data(),16);
                else if(p.kind==3)std::memcpy(&vif1.MaskCol,p.quad.data(),16);
                else
                {
                    prepare(p);const bool fill=p.b.cl<(p.b.wl?p.b.wl:256);
                    dVifUnpack<1>(data,fill);
                    ++result.runs;result.fills+=fill;
                }
            }
            std::memcpy(expected.data(),VU1.Mem,0x4000);std::memcpy(VU1.Mem,before.data(),0x4000);
            Quad row_after,col_after;std::memcpy(row_after.data(),&vif1.MaskRow,16);std::memcpy(col_after.data(),&vif1.MaskCol,16);
            // Through the ring.
            g_vifRecentRule=broken;EmuConfig.Speedhacks.vuThread=true;
            for(const Packet& p:packets)
            {
                const u8* const data=source.data()+p.at;result.bytes+=p.size;
                if(p.kind==1)vu1Thread.WriteDataMem(p.address,data,p.size);
                else if(p.kind==2){std::memcpy(&vif1.MaskRow,p.quad.data(),16);vu1Thread.WriteRow(vif1);}
                else if(p.kind==3){std::memcpy(&vif1.MaskCol,p.quad.data(),16);vu1Thread.WriteCol(vif1);}
                else {prepare(p);vu1Thread.VifUnpack(vif1,vif1Regs,data,p.size);}
            }
            vu1Thread.WaitVU(SYNCPROF_CALLER(Internal));
            const bool memory=!std::memcmp(expected.data(),VU1.Mem,0x4000);
            const bool rows=!std::memcmp(row_after.data(),&vu1Thread.vif.MaskRow,16)&&!std::memcmp(col_after.data(),&vu1Thread.vif.MaskCol,16);
            const bool counted=vu1Thread.IsDone();
            if(say&&(!memory||!rows||!counted)&&result.wrong+result.row+result.count<8)
                std::printf("VIFRING %u: memory %s, row and columns %s, words read %s\n",first+program,memory?"right":"WRONG",rows?"right":"WRONG",counted?"right":"WRONG");
            result.wrong+=!memory;result.row+=!rows;result.count+=!counted;
            std::memcpy(VU1.Mem,expected.data(),0x4000);std::memcpy(&vu1Thread.vif.MaskRow,row_after.data(),16);
            std::memcpy(&vu1Thread.vif.MaskCol,col_after.data(),16);row=row_after;col=col_after;
        }
        vu1Thread.Close();EmuConfig.Speedhacks.vuThread=false;g_vifRecentRule=0;resetNewVif(1);
        return result;
    };
    const Result good=run(0,seed,programs,true);
    std::printf("VIFRING programs=%u unpacks=%u, %u of them fill, %u MB: wrong memory %u, rows %u, counts %u\n",programs,good.runs,good.fills,
        static_cast<u32>(good.bytes>>20),good.wrong,good.row,good.count);
    Check(good.runs>programs*30&&good.fills>good.runs/50&&good.bytes>(40u<<20),"the unpacks through the ring are many, of all kinds and go round it");
    Check(good.wrong==0,"unpacks through the ring leave the memory that direct ones do");
    Check(good.row==0,"unpacks through the ring leave the row that direct ones do");
    Check(good.count==0,"all that was sent through the ring is counted as read");
    constexpr const char* what[]={"begin at the start of the memory if they go round its end","take their data right after the words",
        "do not count the end of the ring","lose the mask"};
    for(int rule=5;rule<=8;++rule)
    {
        const Result bad=run(rule,seed,programs,false);
        std::printf("VIFRING that %s: memory %u, rows %u, counts %u\n",what[rule-5],bad.wrong,bad.row,bad.count);
        Check(bad.wrong+bad.row+bad.count>0,"a broken ring is noticed");
    }
}
