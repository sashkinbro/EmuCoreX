// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite kick-semaphore: MTVU's word to the GS thread that a program has ended. One thread posts, one takes, both with pauses of
// every length, so that the taker is ahead for a while, behind for a while, and about to sleep just when a post comes. No post may be
// lost or counted twice, what was written before a post has to be there after it is taken, and nobody may sleep on. Then the same
// with a rule broken, which has to show.
#include "KickSemaphore.h"

struct KickSemaphoreOracle
{
    struct Result { bool stuck = false; u32 wrong = 0, waits = 0; u64 barriers = 0; u32 quiet = 0; };

    static Result Round(u32 seed, u32 posts, int mutation, bool withBarrier)
    {
        auto sem = std::make_unique<KickSemaphore>();
        if (!withBarrier)
        {
            sem->m_barrier = false;
            sem->m_watched = true;
        }
        KickSemaphore::s_mutation = mutation;
        KickSemaphore::s_spin = !mutation && seed % 3 != 1; // (without: it sleeps wherever it waits, however fast the posts come)
        Result out;
        std::vector<u32> data(1024);
        std::atomic<u32> taken{0};
        std::atomic<bool> stop{false}, done{false};
        const auto pause = [](u32& state, u32 mode) {
            state = state * 1664525u + 1013904223u;
            const u32 n = mode == 0 ? 0 : mode == 1 ? (state >> 24) : mode == 2 ? (state >> 20) : ((state >> 28) ? 0 : 20000);
            for (u32 i = 0; i < n; ++i)
                __asm__ __volatile__("");
        };
        std::thread poster([&] {
            u32 state = seed | 1;
            for (u32 i = 0; i < posts && !stop; ++i)
            {
                while (static_cast<s32>(i - taken.load(std::memory_order_acquire)) >= static_cast<s32>(data.size()) && !stop)
                    std::this_thread::yield();
                pause(state, seed % 3 == 2 ? 0 : (i / 1500 + seed) % 4);
                data[i % data.size()] = i * 7 + 3;
                sem->Post();
            }
        });
        std::thread taker([&] {
            u32 state = seed * 77 | 1, have = 0;
            for (u32 i = 0; i < posts && !stop; ++i)
            {
                if (!have)
                    have = sem->TryTakeAll();
                if (have)
                    --have;
                else
                {
                    ++out.waits;
                    sem->Wait();
                }
                if (stop)
                    break;
                out.wrong += data[i % data.size()] != i * 7 + 3;
                taken.store(i + 1, std::memory_order_release);
                pause(state, seed % 3 == 2 ? 2 : (i / 2500) % 4);
                out.quiet += sem->m_barrier && !sem->m_watched.load(std::memory_order_relaxed);
            }
            done = true;
        });
        const auto begin = std::chrono::steady_clock::now();
        u32 last = 0;
        auto since = std::chrono::steady_clock::now();
        while (!done)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            const u32 now = taken;
            if (std::getenv("KICK_TELL") && std::chrono::steady_clock::now() - begin > std::chrono::seconds(9))
                std::printf("KICK at %u posted %u taken %u watched %d sleeping %d stop %d\n", now, sem->m_posted.load(), sem->m_taken, sem->m_watched.load(), sem->m_sleeping.load(), stop.load());
            if (now != last)
            {
                last = now;
                since = std::chrono::steady_clock::now();
            }
            else if (std::chrono::steady_clock::now() - since > std::chrono::milliseconds(mutation ? 300 : 3000))
            {
                out.stuck = true;
                stop = true;
                sem->m_sema.Post();
            }
        }
        poster.join();
        taker.join();
        out.barriers = sem->m_barriers;
        if (std::getenv("KICK_TELL"))
            std::printf("KICK round %u: waits=%u barriers=%llu stuck=%d wrong=%u at %u, %lld ms\n", seed, out.waits, static_cast<unsigned long long>(out.barriers), out.stuck, out.wrong,
                taken.load(), static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count()));
        KickSemaphore::s_mutation = 0;
        KickSemaphore::s_spin = true;
        if (!out.stuck)
            out.wrong += sem->TryTakeAll() != 0 || sem->m_sema.TryWait();
        return out;
    }

    // The post comes, and its poster has already looked for a sleeper, when the taker is about to sleep. Does the taker come back?
    static bool InBetween(int mutation, bool watched)
    {
        auto sem = std::make_unique<KickSemaphore>();
        sem->m_watched = watched;
        KickSemaphore::s_mutation = mutation;
        KickSemaphore::s_between = [](KickSemaphore& s) { s.Post(); };
        std::atomic<bool> done{false};
        std::thread taker([&] {
            for (int i = 0; i < 50; ++i)
                sem->Wait();
            done = true;
        });
        bool rescued = false;
        for (const auto begin = std::chrono::steady_clock::now(); !done; std::this_thread::sleep_for(std::chrono::milliseconds(1)))
            if (std::chrono::steady_clock::now() - begin > std::chrono::seconds(1))
            {
                rescued = true;
                sem->m_sema.Post();
            }
        taker.join();
        KickSemaphore::s_between = nullptr;
        KickSemaphore::s_mutation = 0;
        return !rescued && sem->m_taken == 50 && sem->m_posted == 50;
    }

    // The poster of a post that has long been taken comes to look for a sleeper now, and wakes one. Does the taker sleep on?
    static bool LateWake(int mutation)
    {
        auto sem = std::make_unique<KickSemaphore>();
        KickSemaphore::s_mutation = mutation;
        std::atomic<bool> done{false};
        std::thread taker([&] {
            sem->Wait();
            done = true;
        });
        bool early = false;
        for (int i = 0; i < 5; ++i)
        {
            while (!sem->m_sleeping && !done)
                std::this_thread::yield();
            if (sem->m_sleeping.exchange(false))
                sem->m_sema.Post();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            early |= done;
        }
        KickSemaphore::s_mutation = 0;
        sem->Post();
        taker.join();
        return !early && sem->m_taken == 1;
    }

    // Posts that follow each other soon: how many of `count` does the taker sleep for?
    static u64 Soon(u32 count, u32 us)
    {
        auto sem = std::make_unique<KickSemaphore>();
        std::thread taker([&] {
            for (u32 i = 0; i < count; ++i)
                sem->Wait();
        });
        for (u32 i = 0; i < count; ++i)
        {
            for (const auto from = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - from < std::chrono::microseconds(us);) {}
            sem->Post();
        }
        taker.join();
        return sem->m_taken == count ? sem->m_sleeps : ~0ull;
    }

    // `rounds` times `quick` takes without a sleep and one with: how many calls of membarrier() is that?
    static u64 Barriers(u32 rounds, u32 quick)
    {
        auto sem = std::make_unique<KickSemaphore>();
        std::atomic<u32> round{0};
        std::thread poster([&] {
            for (u32 i = 0; i < rounds; ++i)
            {
                while (round.load() == i)
                    std::this_thread::yield();
                while (!sem->m_sleeping.load()) {} // (cleared by the post)
                sem->Post();
            }
        });
        for (u32 i = 0; i < rounds; ++i)
        {
            for (u32 k = 0; k < quick; ++k)
            {
                sem->Post(); // (no other thread posts now)
                sem->Wait();
            }
            round = i + 1;
            sem->Wait();
        }
        poster.join();
        return sem->m_taken == rounds * (quick + 1) ? sem->m_barriers : ~0ull;
    }

    static void Run(void (*Check)(bool, const char*))
    {
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        std::printf("KICK membarrier=%d\n", KickSemaphore::Register());
        for (const bool barrier : {true, false})
        {
            if (barrier && !KickSemaphore::Register())
                continue;
            u32 waits = 0, wrong = 0, stuck = 0, quiet = 0;
            u64 barriers = 0;
            for (u32 seed = 0; seed < 12; ++seed)
            {
                const Result r = Round(seed, 40000, 0, barrier);
                waits += r.waits;
                wrong += r.wrong;
                stuck += r.stuck;
                quiet += r.quiet;
                barriers += r.barriers;
            }
            std::printf("KICK barrier of the %s: 480000 posts, waits=%u membarriers=%llu taken while nobody watched=%u wrong=%u stuck=%u\n", barrier ? "taker" : "poster",
                waits, static_cast<unsigned long long>(barriers), quiet, wrong, stuck);
            Check(!wrong && !stuck, "every post is taken once, with what was written before it");
            Check(waits > 1000, "the taker waits often enough to try it");
            if (barrier)
            {
                Check(barriers && barriers < 480000 / 100, "a taker that waits again and again pays for its barrier once");
                Check(quiet > 20000, "the poster has no barrier while the taker is behind");
            }
        }
        Check(InBetween(0, false) && InBetween(0, true), "a post just before the sleep is not slept over");
        Check(!InBetween(3, false) && !InBetween(3, true), "without the last look before the sleep it is");
        Check(LateWake(0), "a late wake is no post");
        Check(!LateWake(4), "without the look at the count after a wake it is one");
        const u64 soon = Soon(4000, 15), late = Soon(200, 2000);
        std::printf("KICK sleeps for 4000 posts every 15 us: %llu, for 200 posts every 2 ms: %llu\n", static_cast<unsigned long long>(soon), static_cast<unsigned long long>(late));
        Check(soon < 1000, "a post that comes soon is waited for without a sleep");
        Check(late >= 150 && late <= 260, "one that takes long is slept for");
        const u64 often = Barriers(300, 40), seldom = Barriers(12, 9000);
        std::printf("KICK membarrier for 300 sleeps with 40 takes between them: %llu, for 12 with 9000: %llu\n", static_cast<unsigned long long>(often), static_cast<unsigned long long>(seldom));
        Check(often <= 12, "the poster keeps its own barrier where sleeps are frequent");
        Check(!KickSemaphore::Register() || seldom == 12, "and is rid of it where they are not");
        static constexpr const char* kBroken[] = {"poster that looks for a sleeper", "barrier of the taker", "last look before the sleep", "look at the count after a wake"};
        for (int mutation = 1; mutation <= 4; ++mutation)
        {
            bool noticed = false;
            u32 rounds = 0;
            while (!noticed && rounds < 30)
            {
                const Result r = Round(rounds, 20000, mutation, KickSemaphore::Register());
                noticed = r.stuck || r.wrong;
                ++rounds;
            }
            std::printf("KICK without the %s: %s after %u rounds\n", kBroken[mutation - 1], noticed ? "noticed" : "not noticed", rounds);
            if (mutation == 1) // (the others are windows of a few instructions: this says what it saw; 3 and 4 have their own tests above)
                Check(noticed, "a broken rule shows");
        }
    }
};
