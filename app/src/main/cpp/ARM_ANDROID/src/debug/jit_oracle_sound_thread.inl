// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite sound-thread: the stream that stretches its sound on a thread of its own gives the listener the same samples, bit for
// bit, as the one that stretches in WriteChunk: random runs of chunks, up to more than the queue holds, with the settings
// changed, the buffer emptied and the stretching switched off and on between them. And the thread is never left asleep with
// chunks that ask for it, nor does it keep the one that writes waiting.

static void SoundThreadTests()
{
    const auto check = [](bool ok, const char* what, auto... values) {
        std::string text = what;
        ((text += " " + std::to_string(values)), ...);
        Check(ok, text.c_str());
    };
    using O = AudioStreamOracle;
    const auto env = [](const char* name, int other) { const char* v = std::getenv(name); return v ? std::atoi(v) : other; };
    const uint32_t from = env("SOUND_SEED", 1), count = env("SOUND_COUNT", 60);
    const auto wait = [](const auto& what) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!what()) { if (std::chrono::steady_clock::now() > end) return false; std::this_thread::sleep_for(std::chrono::microseconds(50)); }
        return true;
    };
    // The listener's numbers are compared with the same rounding on both sides.
    const FPControlRegisterBackup fpcr(FPControlRegister::GetDefault().SetDenormalsAreZero(true).SetFlushToZero(true));

    uint32_t wrong = 0, left = 0, chunks = 0, full = 0;
    uint64_t samples = 0, sound = 0;
    for (uint32_t seed = from; seed < from + count; seed++)
    {
        sound_stretch::Rand r{seed * 2654435761u | 1u};
        for (int i = 0; i < 8; i++) r(2);
        const bool wide = r(4) == 0;
        AudioStreamParameters p;
        p.expansion_mode = wide ? AudioExpansionMode::Surround51 : AudioExpansionMode::Disabled;
        p.expand_block_size = 256;
        p.buffer_ms = 20 + r(60);
        O::Stream here(p, true, O::Stream::Reader(wide)), there(p, false, O::Stream::Reader(wide));
        check(!O::Threaded(here) && O::Threaded(there), "sound-thread: one stream has the thread, the other has not");
        const uint32_t channels = wide ? 6 : 2;
        float block[128], phase = 0, step = 0.02f, loud = 0.4f;
        std::vector<float> a, b;
        bool same = true;
        for (int round = 0; round < 60 && same; round++)
        {
            const uint32_t n = r(6) == 0 ? O::kQueue + r(80) : r(24);
            // The thread does not get to run: the queue fills up and the one that writes goes on by itself, in the same order.
            const bool held = n > O::kQueue && there.IsStretchEnabled() && r(4) && wait([&] { return O::Asleep(there); }) && O::Hold(there);
            for (uint32_t c = 0; c < n; c++, chunks++)
            {
                if (r(40) == 0) step = 0.005f + r.unit() * 0.2f, loud = r(5) ? r.unit() : 0.0f;
                for (int i = 0; i < 64; i++) phase += step, block[2 * i] = loud * std::sin(phase), block[2 * i + 1] = loud * std::cos(phase * 0.7f);
                here.WriteChunk(block);
                full += held && O::Queued(there) == O::kQueue;
                there.WriteChunk(block);
            }
            if (held) O::Wake(there);
            if (!there.IsStretchEnabled()) {}
            else if (!wait([&] { return O::Queued(there) < O::kWake; })) { left++; same = false; std::printf("sound-thread: %u chunks left, seed %u round %d\n", O::Queued(there), seed, round); break; }
            O::Finish(there);
            if (r(25) == 0) here.EmptyBuffer(), there.EmptyBuffer();
            if (r(25) == 0) { const float t = 0.9f + r.unit() * 0.2f; here.SetNominalRate(t); there.SetNominalRate(t); }
            if (r(25) == 0) { const float t = 0.5f + r.unit(); here.UpdateTargetTempo(t); there.UpdateTargetTempo(t); }
            if (r(40) == 0) { const bool on = !here.IsStretchEnabled(); here.SetStretchEnabled(on); there.SetStretchEnabled(on); check(O::Threaded(there) == on, "sound-thread: the thread lives with the stretching"); }
            const uint32_t frames = 1 + r(2 * 64 * 12);
            a.assign(frames * channels, 0.0f), b.assign(frames * channels, 0.0f);
            here.ReadFrames(a.data(), frames), there.ReadFrames(b.data(), frames);
            samples += a.size();
            for (const float v : a) sound += v != 0.0f;
            same = here.GetBufferedFramesForConsumer() == there.GetBufferedFramesForConsumer() && !std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
            if (!same && wrong++ < 5) std::printf("sound-thread: seed %u round %d differs, %u and %u frames wait\n", seed, round, here.GetBufferedFramesForConsumer(), there.GetBufferedFramesForConsumer());
        }
    }
    check(wrong == 0, "sound-thread: the same samples as without the thread; wrong, all:", wrong, count);
    check(full > 0 && sound * 4 > samples, "sound-thread: times the queue was full, samples that are sound, samples:", full,
        static_cast<unsigned long long>(sound), static_cast<unsigned long long>(samples));

    // An emptied buffer keeps nothing of what waits in the queue.
    {
        AudioStreamParameters p;
        O::Stream s(p, false, O::Stream::Reader(false));
        const bool held = wait([&] { return O::Asleep(s); }) && O::Hold(s);
        float block[128] = {};
        for (int c = 0; c < 20; c++) s.WriteChunk(block);
        const uint32_t before = O::Queued(s);
        s.EmptyBuffer();
        check(held && before == 20 && O::Queued(s) == 0 && s.GetBufferedFramesForConsumer() == 0, "sound-thread: nothing waits after EmptyBuffer; before:", before);
        O::Wake(s);
    }

    // The way to sleep: a pair of chunks at every moment of the thread's work has to be taken without another one.
    {
        AudioStreamParameters p;
        p.buffer_ms = 50;
        O::Stream s(p, false, O::Stream::Reader(false));
        sound_stretch::Rand r{from * 97u | 1u};
        float block[128] = {}, out[2 * 64 * 2];
        const int pairs = env("SOUND_PAIRS", 20000);
        int asleep = 0;
        for (int i = 0; i < pairs && !left; i++)
        {
            for (uint32_t c = 0; c < O::kWake; c++) s.WriteChunk(block);
            s.ReadFrames(out, 128);
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (O::Queued(s) >= O::kWake)
                if (std::chrono::steady_clock::now() > end) { left++; break; }
            if (r(8) == 0) std::this_thread::sleep_for(std::chrono::microseconds(r(200)));
            else for (volatile uint32_t w = r(2000); w; w = w - 1) {}
            asleep += O::Asleep(s);
        }
        check(asleep > pairs / 100, "sound-thread: it did go to sleep; times, pairs:", asleep, pairs);
    }
    check(left == 0, "sound-thread: no chunk is left while the thread sleeps");
    // Streams that end at any moment of the thread's work.
    for (int i = 0; i < env("SOUND_ENDS", 300); i++)
    {
        AudioStreamParameters p;
        O::Stream s(p, false, O::Stream::Reader(false));
        float block[128] = {};
        for (int c = 0; c < i % 7; c++) s.WriteChunk(block);
        for (volatile uint32_t w = (i * 7919u) % 30000; w; w = w - 1) {}
    }
    std::printf("sound-thread: %u runs, %u chunks, %llu samples\n", count, chunks, static_cast<unsigned long long>(samples));
}
