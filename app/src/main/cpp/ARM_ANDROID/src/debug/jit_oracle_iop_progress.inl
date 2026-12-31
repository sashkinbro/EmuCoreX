// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite iop-progress: the IOP tells the EE how far it has got within a slice. Real recompiled code runs in slices of all
// lengths with events at random cycles. A position that is told never covers an event that has not run, nor the slice's
// target, whose item is applied after the slice, never goes back, and lets the EE go on before a long slice has ended.

namespace iop_progress
{
static u64 s_from, s_target, s_last;
static u32 s_start, s_told, s_due, s_wrong, s_ran;
static u32 s_event; // the cycle of the event, 0 when it has run
static sound_stretch::Rand s_rand;
static std::atomic<bool> s_long;

static void Arm()
{
    psxRegs.sCycle[IopEvt_USB] = psxRegs.cycle;
    psxRegs.eCycle[IopEvt_USB] = 1 + s_rand(s_rand(3) ? 400 : 3000);
    psxRegs.interrupt |= 1u << IopEvt_USB;
    s_event = psxRegs.cycle + psxRegs.eCycle[IopEvt_USB];
    psxSetNextBranch(psxRegs.sCycle[IopEvt_USB], psxRegs.eCycle[IopEvt_USB]);
}

static void Seen(u64 pos)
{
    s_told++;
    if (!(psxRegs.interrupt & (1u << IopEvt_USB)))
        s_ran++, s_event = 0;
    // By the cycles the IOP has run since the slice began, each eight of the EE.
    const u64 now = s_from + static_cast<u64>(psxRegs.cycle - s_start) * 8;
    bool bad = static_cast<s64>(pos - now) > 0 || pos >= s_target;
    if (s_event != 0)
    {
        const u64 event = s_from + static_cast<s64>(static_cast<s32>(s_event - s_start)) * 8;
        s_due += event <= now;
        bad |= static_cast<s64>(pos - event) >= 0;
    }
    bad |= g_iopProgressThread->PublishedPos() < s_last;
    s_last = g_iopProgressThread->PublishedPos();
    if (bad && s_wrong++ < 4)
        std::printf("IOPPROGRESS wrong: told %lld of %lld, target %lld, event %d cycles\n", static_cast<long long>(pos - s_from),
            static_cast<long long>(now - s_from), static_cast<long long>(s_target - s_from), s_event ? static_cast<s32>(s_event - s_start) : 0);
    if (s_event == 0 && s_rand(4))
        Arm();
}

struct Result { u32 told, due, wrong, ran, early, slices, behind; };

static Result Run(u32 seed, u32 rounds, int rule)
{
    s_told = s_due = s_wrong = s_ran = s_event = 0;
    s_last = 0;
    s_rand.state = seed * 2654435761u | 1u;
    g_iopProgressRule = rule;
    // A loop that never ends, of a random length.
    std::vector<u32> code;
    const u32 body = 3 + s_rand(40);
    for (u32 i = 0; i < body; i++) code.push_back(MipsI(9, 8 + i % 8, 8 + (i * 5) % 8, i));
    RunIOPProgram(true, code, 8);
    const u32 end = IOP_TEST_PC + body * 4;
    iopMemWrite32(end, 0x08000000u | ((IOP_TEST_PC >> 2) & 0x3ffffff)); // j
    psxCpu->Clear(IOP_TEST_PC, body + 2);
    psxRegs.pc = IOP_TEST_PC;
    psxRegs.iopNextEventCycle = psxRegs.cycle + 384;
    psxRegs.interrupt = 0;
    psxNextStartCounter = psxRegs.cycle;
    psxNextDeltaCounter = 0x7fffffff;
    EmuCoreXOracleSetSkipEvents(0);

    Result result{};
    IopThread::Thread worker;
    IopThread::Params params;
    params.mode = IopThreadMode::Threaded;
    params.lag = 24576;
    params.min_slice = 4096;
    params.run_slice = [&](u64 from, u64 target) {
        s_from = from, s_target = target, s_start = psxRegs.cycle;
        const u64 told = s_told;
        const u64 reached = IopThread::OracleRunSlice(from, target);
        result.slices++;
        // What it has told is not more than where it really is.
        result.behind += worker.PublishedPos() > reached || (target - from > 8192 * 8 && s_told == told && rule != 1);
        psxNextStartCounter = psxRegs.cycle; // no counter comes due
        return reached;
    };
    g_iopProgressThread = &worker;
    g_iopProgressSeen = Seen;
    if (worker.Start(std::move(params)))
    {
        sound_stretch::Rand r{seed * 97u | 1u};
        u64 cycle = 0;
        for (u32 i = 0; i < rounds; i++)
        {
            // Mostly event tests a few thousand cycles apart, at times a leap which leaves the IOP a long slice.
            const bool leap = r(8) == 0;
            cycle += leap ? 30000 + r(2000000) : 512 + r(8000);
            worker.PublishWatermark(cycle);
            const bool reached = worker.CheckLag(cycle);
            const u64 pos = worker.PublishedPos();
            if (!reached || static_cast<s64>(cycle - pos) > 24576) result.wrong++;
            // On although the slice towards `cycle` has not come to its end.
            if (leap && pos < cycle) result.early++;
        }
        worker.Stop();
    }
    g_iopProgressThread = nullptr;
    g_iopProgressSeen = nullptr;
    g_iopProgressRule = 0;
    EmuCoreXOracleSetSkipEvents(1);
    result.told = s_told, result.due = s_due, result.wrong += s_wrong, result.ran = s_ran;
    return result;
}
} // namespace iop_progress

static void IopProgressTests()
{
    using namespace iop_progress;
    EmuCoreXOracleSetSkipEvents(1);
    cpuinfo_initialize();
    EmuConfig = EcxConfig();
    EmuConfig.Speedhacks.WaitLoop = false;
    if (!SysMemory::Allocate())
    {
        Check(false, "iop-progress: memory");
        return;
    }
    SysMemory::Reset();
    psxCpu = &psxRec;
    psxCpu->Reserve();
    const u32 seed = x86p::envKnob("IOP_PROGRESS_SEED", 1), runs = x86p::envKnob("IOP_PROGRESS_RUNS", 40), rounds = x86p::envKnob("IOP_PROGRESS_ROUNDS", 500);
    const auto all = [&](int rule, u32 n) {
        Result sum{};
        for (u32 i = 0; i < n; i++)
        {
            const Result r = Run(seed + i, rounds, rule);
            sum.told += r.told, sum.due += r.due, sum.wrong += r.wrong, sum.ran += r.ran, sum.early += r.early, sum.slices += r.slices, sum.behind += r.behind;
        }
        std::printf("IOPPROGRESS rule %d: %u slices, told %u times, %u with an event due, %u events ran, the EE went on early %u times, wrong %u, behind %u\n", rule,
            sum.slices, sum.told, sum.due, sum.ran, sum.early, sum.wrong, sum.behind);
        return sum;
    };
    const Result good = all(0, runs);
    Check(good.wrong == 0 && good.behind == 0, "iop-progress: what is told is done, and before the target");
    Check(good.told > runs * rounds / 4 && good.due > runs * 20 && good.ran > runs * 20, "iop-progress: positions are told, with events due");
    Check(good.early > runs * 10, "iop-progress: the EE does not wait for the end of a long slice");
    const Result silent = all(1, 4);
    Check(silent.early == 0 && silent.told == 0, "iop-progress: without it the EE waits for the end");
    Check(all(2, 4).wrong > 0, "iop-progress: the test notices a position that covers an event which is due");
    psxCpu->Shutdown();
}
