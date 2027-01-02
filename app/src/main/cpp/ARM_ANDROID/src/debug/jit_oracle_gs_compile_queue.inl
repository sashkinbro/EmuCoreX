// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 2D oracle (gs-compile-queue): verifies GS-4 GSCompileQueue ownership,
// pending cancel, concurrent 500-job stress with zero handle leaks, symmetric
// on_start/on_exit with single is_last_worker, deadline cutoff,
// GSDeviceVK::ValidateLoadableTFXKey (incl. 11-bit stencil_counter fix), and
// GSCacheFile::Pack layout-stamped persistence round-trip.

#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
static void RunGsCompileQueueTests()
{
    auto makeKey = [](u32 id) {
        GSCompileQueue::Key k{};
        std::memcpy(k.bytes.data(), &id, sizeof(id));
        return k;
    };

    // 1. Basic batch completion + single-owner Take() + zero handle leaks
    {
        GSCompileQueue q;
        std::atomic<s64> live{0};
        std::atomic<u32> starts{0}, exits{0}, lasts{0};
        std::vector<GSCompileQueue::Key> keys;
        for (u32 i = 1; i <= 32; ++i)
            keys.push_back(makeKey(i));
        // Add a duplicate key to confirm deduplication.
        keys.push_back(makeKey(1));

        const auto ok = q.StartBatch(
            2, keys,
            [&](const GSCompileQueue::Key& k, void*) -> u64 {
                u32 id = 0;
                std::memcpy(&id, k.bytes.data(), sizeof(id));
                live.fetch_add(1, std::memory_order_relaxed);
                return static_cast<u64>(id) + 1000ull;
            },
            [&](u64 h) {
                if (h != 0)
                    live.fetch_sub(1, std::memory_order_relaxed);
            },
            [&]() -> void* {
                starts.fetch_add(1, std::memory_order_relaxed);
                return nullptr;
            },
            [&](void*, bool is_last) {
                exits.fetch_add(1, std::memory_order_relaxed);
                if (is_last)
                    lasts.fetch_add(1, std::memory_order_relaxed);
            },
            0);
        Check(ok, "gs-compile-queue basic StartBatch succeeds");

        // Wait for all 32 jobs to finish.
        for (int spin = 0; spin < 5000 && q.GetStats().active_workers != 0; ++spin)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));

        const auto st = q.GetStats();
        Check(st.queued == 32 && st.completed == 32 && st.active_workers == 0,
            "gs-compile-queue dedupes and completes all 32 jobs");
        Check(starts.load() == 2 && exits.load() == 2 && lasts.load() == 1,
            "gs-compile-queue pairs on_start/on_exit and fires is_last_worker once");

        const u64 h5 = q.Take(makeKey(5));
        const u64 h5_dup = q.Take(makeKey(5));
        Check(h5 == 1005ull && h5_dup == 0ull,
            "gs-compile-queue Take transfers ownership once");
        if (h5 != 0)
            live.fetch_sub(1, std::memory_order_relaxed);

        q.Stop();
        Check(live.load() == 0, "gs-compile-queue zero leaked handles after basic Stop");
    }

    // 2. Take() on a still-Pending job cancels it before worker compiles it
    {
        GSCompileQueue q;
        std::atomic<bool> gate{false};
        std::atomic<u32> compiled_target{0};
        std::atomic<s64> live{0};
        std::vector<GSCompileQueue::Key> keys = {makeKey(1), makeKey(2), makeKey(3)};

        q.StartBatch(
            1, keys,
            [&](const GSCompileQueue::Key& k, void*) -> u64 {
                u32 id = 0;
                std::memcpy(&id, k.bytes.data(), sizeof(id));
                if (id == 1)
                {
                    while (!gate.load(std::memory_order_acquire))
                        std::this_thread::yield();
                }
                if (id == 2)
                    compiled_target.fetch_add(1, std::memory_order_relaxed);
                live.fetch_add(1, std::memory_order_relaxed);
                return static_cast<u64>(id) + 2000ull;
            },
            [&](u64 h) {
                if (h != 0)
                    live.fetch_sub(1, std::memory_order_relaxed);
            },
            {}, {}, 0);

        // Give worker time to start job 1 and block on gate.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const u64 taken_pending = q.Take(makeKey(2));
        gate.store(true, std::memory_order_release);
        q.Stop();
        Check(taken_pending == 0 && compiled_target.load() == 0 && live.load() == 0,
            "gs-compile-queue Take on Pending cancels job without duplicate compile or leak");
    }

    // 3. Concurrent 500-job stress across 2 workers + interleaved Take() + CancelBatch() + Stop()
    {
        GSCompileQueue q;
        std::atomic<s64> live{0};
        std::atomic<u32> total_starts{0}, total_exits{0}, total_lasts{0};
        std::atomic<u64> taken_sum{0};
        constexpr u32 kJobs = 500;
        const auto dtor = [&](u64 h) {
            if (h != 0)
                live.fetch_sub(1, std::memory_order_relaxed);
        };
        const auto makeBatch = [&](u32 base) {
            std::vector<GSCompileQueue::Key> keys;
            keys.reserve(kJobs);
            for (u32 i = 0; i < kJobs; ++i)
                keys.push_back(makeKey(base + i));
            return keys;
        };
        const auto compile = [&](const GSCompileQueue::Key& k, void*) -> u64 {
            u32 id = 0;
            std::memcpy(&id, k.bytes.data(), sizeof(id));
            if ((id & 15u) == 0)
                std::this_thread::yield();
            live.fetch_add(1, std::memory_order_relaxed);
            return static_cast<u64>(id) + 10000ull;
        };
        const auto on_start = [&]() -> void* {
            total_starts.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        };
        const auto on_exit = [&](void*, bool is_last) {
            total_exits.fetch_add(1, std::memory_order_relaxed);
            if (is_last)
                total_lasts.fetch_add(1, std::memory_order_relaxed);
        };

        q.StartBatch(2, makeBatch(1), compile, dtor, on_start, on_exit, 0);
        for (u32 i = 0; i < 200; ++i)
        {
            const u64 h = q.Take(makeKey(1 + i));
            if (h != 0)
            {
                taken_sum.fetch_add(1, std::memory_order_relaxed);
                dtor(h);
            }
            if ((i & 31u) == 0)
                std::this_thread::yield();
        }
        // Supersede mid-flight with a second batch (tests non-blocking CancelBatch + retired workers).
        q.StartBatch(2, makeBatch(1000), compile, dtor, on_start, on_exit, 0);
        for (u32 i = 0; i < 150; ++i)
        {
            const u64 h = q.Take(makeKey(1000 + i));
            if (h != 0)
            {
                taken_sum.fetch_add(1, std::memory_order_relaxed);
                dtor(h);
            }
        }
        q.Stop(dtor);

        Check(live.load() == 0, "gs-compile-queue 500-job stress zero handle leaks");
        Check(total_starts.load() == total_exits.load() && total_lasts.load() == 2,
            "gs-compile-queue 500-job stress symmetric init/exit and 1 is_last per batch");
    }

    // 4. Deadline cutoff in the past stops work cleanly with zero leaks
    {
        GSCompileQueue q;
        std::atomic<s64> live{0};
        std::atomic<u32> compiled{0};
        std::vector<GSCompileQueue::Key> keys;
        for (u32 i = 1; i <= 50; ++i)
            keys.push_back(makeKey(i));
        const s64 past = std::chrono::duration_cast<std::chrono::nanoseconds>(
            (std::chrono::steady_clock::now() - std::chrono::seconds(5)).time_since_epoch()).count();
        q.StartBatch(
            2, keys,
            [&](const GSCompileQueue::Key&, void*) -> u64 {
                compiled.fetch_add(1, std::memory_order_relaxed);
                live.fetch_add(1, std::memory_order_relaxed);
                return 1;
            },
            [&](u64 h) {
                if (h != 0)
                    live.fetch_sub(1, std::memory_order_relaxed);
            },
            {}, {}, past);
        q.Stop();
        Check(compiled.load() == 0 && live.load() == 0,
            "gs-compile-queue past deadline compiles 0 jobs and leaks 0 handles");
    }

    // 5. GSDeviceVK::ValidateLoadableTFXKey (proves 11-bit stencil_counter fix!)
    {
        for (u32 sc = 0; sc <= 3; ++sc)
        {
            GSDeviceVK::PipelineSelector sel;
            sel.topology = static_cast<u32>(GSHWDrawConfig::Topology::Triangle);
            sel.rt = 1;
            sel.ds = 1;
            sel.stencil_counter = sc;
            Check(GSDeviceVK::ValidateLoadableTFXKey(sel),
                "gs-compile-queue ValidateLoadableTFXKey accepts stencil_counter 0..3");
        }

        GSDeviceVK::PipelineSelector bad;
        bad.key = 1u << 11;
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects key bit 11+");

        bad = {};
        bad.pad = 1;
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects nonzero pad");

        bad = {};
        u8 tailByte = 0x55;
        std::memcpy(reinterpret_cast<u8*>(&bad) + sizeof(bad) - 1, &tailByte, 1);
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects nonzero tail byte");

        bad = {};
        bad.bs.op = GSDevice::OP_REV_SUBTRACT + 1;
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects out-of-range bs.op");

        bad = {};
        bad.dss._free = 1;
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects nonzero dss._free");

        bad = {};
        bad.cms._free = 1;
        Check(!GSDeviceVK::ValidateLoadableTFXKey(bad),
            "gs-compile-queue ValidateLoadableTFXKey rejects nonzero cms._free");
    }

    // 6. GSCacheFile::Pack layout-stamped round-trip with stencil_counter = 2
    {
        const std::string dir = "/data/local/tmp/emucorex-gs4-keypack-oracle";
        const std::string path = dir + "/vk_keys_test.pak";
        FileSystem::DeleteFilePath(path.c_str());
        FileSystem::DeleteDirectory(dir.c_str());
        FileSystem::CreateDirectoryPath(dir.c_str(), false);
        GSCacheFile::Stamp stamp;
        stamp.Add("layout", "vk_key_layout_v1_sz32_bits11").Add("device", "oracle_dev");

        GSDeviceVK::PipelineSelector sel;
        sel.topology = static_cast<u32>(GSHWDrawConfig::Topology::Triangle);
        sel.rt = 1;
        sel.stencil_counter = 2;
        u32 session = 7;
        const u64 ramCap = GSCacheFile::GetDefaultPackRamCap();

        {
            GSCacheFile::Pack pack;
            pack.Open(path, GSCacheFile::KIND_VK_PIPELINE_KEYS, stamp, ramCap);
            Check(pack.IsOpen(), "gs-compile-queue key pack open for write");
            pack.Put(1, &sel, sizeof(sel), &session, sizeof(session));
            const auto wr = pack.Write();
            Check(!wr.failed && !wr.contended && wr.records == 1,
                "gs-compile-queue key pack write");
        }
        {
            GSCacheFile::Pack pack;
            pack.Open(path, GSCacheFile::KIND_VK_PIPELINE_KEYS, stamp, ramCap);
            Check(pack.IsOpen() && pack.GetLoadInfo().result == GSCacheFile::ReadResult::Ok,
                "gs-compile-queue key pack reopen with matching layout stamp");
            bool found = false;
            pack.ForEach(1, [&](const u8* k, u32 sz, const std::vector<u8>& v, u32) {
                if (sz == sizeof(sel) && v.size() == sizeof(u32))
                {
                    GSDeviceVK::PipelineSelector loaded;
                    u32 loaded_sess = 0;
                    std::memcpy(&loaded, k, sizeof(loaded));
                    std::memcpy(&loaded_sess, v.data(), sizeof(loaded_sess));
                    found = (loaded == sel && loaded_sess == 7 && GSDeviceVK::ValidateLoadableTFXKey(loaded));
                }
            });
            Check(found, "gs-compile-queue key pack round-trips valid stencil_counter=2 selector");
        }
        {
            GSCacheFile::Stamp wrong;
            wrong.Add("layout", "vk_key_layout_v999").Add("device", "oracle_dev");
            GSCacheFile::Pack pack;
            pack.Open(path, GSCacheFile::KIND_VK_PIPELINE_KEYS, wrong, ramCap);
            Check(pack.GetLoadInfo().result != GSCacheFile::ReadResult::Ok && pack.GetEntryCount() == 0,
                "gs-compile-queue key pack rejects mismatched layout stamp");
        }
        FileSystem::DeleteFilePath(path.c_str());
        FileSystem::DeleteDirectory(dir.c_str());
    }

    // 7. G-1: Take() on an in-flight Running job waits briefly and returns the finished handle.
    {
        GSCompileQueue q;
        std::atomic<bool> started{false};
        std::atomic<bool> release{false};
        std::atomic<s64> live{0};
        std::vector<GSCompileQueue::Key> keys = {makeKey(42)};
        q.StartBatch(
            1, keys,
            [&](const GSCompileQueue::Key&, void*) -> u64 {
                started.store(true, std::memory_order_release);
                while (!release.load(std::memory_order_acquire))
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                live.fetch_add(1, std::memory_order_relaxed);
                return 4242ull;
            },
            [&](u64 h) {
                if (h != 0)
                    live.fetch_sub(1, std::memory_order_relaxed);
            },
            {}, {}, 0);
        while (!started.load(std::memory_order_acquire))
            std::this_thread::yield();
        std::thread releaser([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            release.store(true, std::memory_order_release);
        });
        const u64 h = q.Take(makeKey(42));
        releaser.join();
        const auto st = q.GetStats();
        Check(h == 4242ull && st.taken_while_running == 1,
            "gs-compile-queue G-1 Take waits on Running job and avoids duplicate compile");
        if (h != 0)
            live.fetch_sub(1, std::memory_order_relaxed);
        q.Stop();
        Check(live.load() == 0, "gs-compile-queue G-1 Running handoff leaks 0 handles");
    }

    // 8. S-1: SurfaceOffsetKeyHash distributes distinct keys without XOR self-cancellation.
    {
        std::unordered_set<std::size_t> buckets;
        GSTextureCache::SurfaceOffsetKeyHash hasher;
        for (u32 bp = 0; bp < 16; ++bp)
        {
            for (u32 x = 0; x < 8; ++x)
            {
                GSTextureCache::SurfaceOffsetKey key;
                key.elems[0] = {bp * 32u, 10u, 0u, GSVector4i(x, x, x, x)};
                key.elems[1] = {bp * 32u, 10u, 0u, GSVector4i(x, x, x, x)};
                buckets.insert(hasher(key) & 255u);
            }
        }
        Check(buckets.size() >= 64, "gs-compile-queue S-1 SurfaceOffsetKeyHash distributes equal-field keys");
    }
}
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
