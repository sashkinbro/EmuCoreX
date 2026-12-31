// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Suite sound-stretch: the search for the overlap which leaves out the positions that cannot win, against the search of the
// whole window: random sound (tones, noise, silence, sudden loudness) at changing tempos gives the same samples bit for bit.

namespace sound_stretch
{
struct Rand
{
    uint32_t state;
    uint32_t operator()(uint32_t n)
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return state % n;
    }
    float unit() { return static_cast<float>((*this)(1 << 20)) / (1 << 20); }
};

static std::vector<float> Run(uint32_t seed, int rule, unsigned& looked, double& ns)
{
    Rand r{seed * 2654435761u | 1u};
    for (int i = 0; i < 8; i++) r(2);
    const int channels = r(4) ? 2 : r(2) ? 1 : 6;
    soundtouch::SoundTouch st;
    st.setSampleRate(48000);
    st.setChannels(channels);
    st.setSetting(SETTING_USE_QUICKSEEK, 0);
    st.setSetting(SETTING_USE_AA_FILTER, 0);
    st.setSetting(SETTING_SEQUENCE_MS, r(3) ? 30 : 20 + r(60));
    st.setSetting(SETTING_SEEKWINDOW_MS, r(3) ? 20 : 10 + r(20));
    st.setSetting(SETTING_OVERLAP_MS, r(3) ? 10 : 5 + r(10));
    st.setTempo(1.0);
    soundtouch::g_seekRule = rule;
    soundtouch::g_seekCount = 0;
    std::vector<float> out, block(64 * channels), got(4096 * channels);
    float phase[4] = {}, step[4] = {0.01f, 0.03f, 0.1f, 0.2f}, loud = 0.3f, noise = 0.1f;
    const auto begin = std::chrono::steady_clock::now();
    for (int n = 0; n < 1500; n++)
    {
        if (r(60) == 0) for (float& s : step) s = r.unit() * r.unit() * 0.5f;
        if (r(80) == 0) loud = r(4) == 0 ? 0.0f : r(4) == 0 ? 1e-5f : r.unit();
        if (r(80) == 0) noise = r(3) == 0 ? 0.0f : r.unit() * r.unit();
        if (r(40) == 0) st.setTempo(r(2) ? 1.0 : r(2) ? 0.95 + r.unit() * 0.1 : 0.4 + r.unit() * 2.0);
        for (int i = 0; i < 64; i++)
        {
            float v = 0;
            for (int t = 0; t < 4; t++) v += std::sin(phase[t] += step[t]);
            for (int c = 0; c < channels; c++) block[i * channels + c] = loud * (v * (c & 1 ? 0.2f : 0.25f) + noise * (r.unit() - 0.5f));
        }
        st.putSamples(block.data(), 64);
        while (const unsigned count = st.receiveSamples(got.data(), 4096)) out.insert(out.end(), got.begin(), got.begin() + count * channels);
    }
    ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
    looked = soundtouch::g_seekCount;
    soundtouch::g_seekRule = 0;
    return out;
}
} // namespace sound_stretch

static void SoundStretchTests()
{
    using namespace sound_stretch;
    const auto env = [](const char* name, int other) { const char* v = std::getenv(name); return v ? std::atoi(v) : other; };
    const uint32_t from = env("STRETCH_SEED", 1), count = env("STRETCH_COUNT", 200);
    const auto same = [](const std::vector<float>& a, const std::vector<float>& b) {
        return a.size() == b.size() && !std::memcmp(a.data(), b.data(), a.size() * sizeof(float));
    };
    uint32_t wrong = 0;
    uint64_t looked[2] = {}, samples = 0;
    double time[2] = {};
    for (uint32_t seed = from; seed < from + count; seed++)
    {
        unsigned l;
        double ns;
        const std::vector<float> all = Run(seed, 1, l, ns);
        looked[0] += l; time[0] += ns; samples += all.size();
        const std::vector<float> less = Run(seed, 0, l, ns);
        looked[1] += l; time[1] += ns;
        if (!same(all, less) && wrong++ < 8)
        {
            size_t at = 0;
            while (at < all.size() && at < less.size() && all[at] == less[at]) at++;
            std::printf("STRETCH seed %u differs from %zu of %zu/%zu\n", seed, at, all.size(), less.size());
        }
    }
    std::printf("STRETCH programs=%u wrong=%u samples=%llu positions %llu -> %llu, time %.1f -> %.1f ms\n", count, wrong, (unsigned long long)samples,
        (unsigned long long)looked[0], (unsigned long long)looked[1], time[0] / 1e6, time[1] / 1e6);
    Check(wrong == 0, "the shorter search finds the same positions");
    Check(looked[1] < looked[0] / 2, "the search is shorter");
    for (int rule = 2; rule <= 3; rule++)
    {
        uint32_t seen = 0;
        for (uint32_t seed = from; seed < from + count && !seen; seed++)
        {
            unsigned l;
            double ns;
            if (!same(Run(seed, 1, l, ns), Run(seed, rule, l, ns))) seen = seed;
        }
        std::printf("STRETCH without rule %d: noticed by program %u\n", rule, seen);
        Check(seen != 0, "the programs notice the rule left out");
    }
}
