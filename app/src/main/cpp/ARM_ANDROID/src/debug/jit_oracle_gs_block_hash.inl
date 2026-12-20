// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// Wave 3C GS-8 oracle: runtime HWCAP backend dispatch, unaligned safety,
// 2048-bit single-bit avalanche, 16,384 structured+random block collision test,
// masked-hash parity across 8 PSM/FMSK masks, and AES vs CRC32 vs XXH3 throughput.
// Included from jit_oracle.cpp's anonymous namespace.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)

#include <chrono>
#include <unordered_set>

namespace
{
static u64 BlockHashSplitMix(u64& state)
{
    u64 z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static void RunGsBlockHashTests()
{
    const bool has_aes = GSBlockHashHasHardwareAES();
    const bool has_crc = GSBlockHashHasHardwareCRC32();
    const GSBlockHashBackend active = GSBlockHashGetActiveBackend();
    std::printf("GS-BLOCK-HASH hwcap aes=%d crc32=%d active=%s\n",
        has_aes ? 1 : 0, has_crc ? 1 : 0, GSBlockHashBackendName(active));

    const GSBlockHashBackend expected_active =
        has_aes ? GSBlockHashBackend::AES : (has_crc ? GSBlockHashBackend::CRC32 : GSBlockHashBackend::XXH3);
    Check(active == expected_active, "gs-block-hash active backend matches HWCAP priority");

    struct BackendSpec
    {
        const char* name;
        GSBlockHashBackend id;
        u64 (*hash_fn)(const u8*);
        u64 (*masked_fn)(const u8*, u32);
    };

    std::vector<BackendSpec> backends;
    backends.push_back({"XXH3", GSBlockHashBackend::XXH3, &GSBlockHash256_XXH3, &GSBlockHash256Masked_XXH3});
    if (has_crc)
        backends.push_back({"CRC32", GSBlockHashBackend::CRC32, &GSBlockHash256_CRC32, &GSBlockHash256Masked_CRC32});
    if (has_aes)
        backends.push_back({"AES", GSBlockHashBackend::AES, &GSBlockHash256_AES, &GSBlockHash256Masked_AES});

    // Build deterministic non-trivial base 256-byte block.
    alignas(16) u8 base_block[256];
    u64 rng = 0x51C39E72A4D8B601ull;
    for (size_t i = 0; i < 256; ++i)
        base_block[i] = static_cast<u8>((BlockHashSplitMix(rng) >> 32) & 0xFFu);

    // Test 2: Determinism & unaligned pointer safety (offsets 0..15).
    {
        alignas(16) u8 buf[256 + 16]{};
        bool unaligned_ok = true;
        for (const auto& b : backends)
        {
            const u64 ref = b.hash_fn(base_block);
            for (size_t off = 0; off < 16; ++off)
            {
                std::memcpy(buf + off, base_block, 256);
                if (b.hash_fn(buf + off) != ref)
                {
                    std::printf("DIFF gs-block-hash unaligned %s off=%zu\n", b.name, off);
                    unaligned_ok = false;
                }
            }
        }
        // Dispatch must match active backend exactly.
        const u64 disp_ref = GSBlockHash256(base_block);
        u64 active_ref = 0;
        for (const auto& b : backends)
            if (b.id == active)
                active_ref = b.hash_fn(base_block);
        Check(unaligned_ok && disp_ref == active_ref, "gs-block-hash determinism & unaligned offsets 0..15");
    }

    // Test 3: Full 2048-bit single-bit avalanche across all available backends.
    for (const auto& b : backends)
    {
        alignas(16) u8 mutated[256];
        std::memcpy(mutated, base_block, 256);
        const u64 h0 = b.hash_fn(base_block);
        int collisions = 0;
        int min_dist = 64;
        double sum_dist = 0.0;
        for (int bit = 0; bit < 2048; ++bit)
        {
            mutated[bit >> 3] ^= static_cast<u8>(1u << (bit & 7));
            const u64 h = b.hash_fn(mutated);
            mutated[bit >> 3] ^= static_cast<u8>(1u << (bit & 7));
            if (h == h0)
                ++collisions;
            const int dist = __builtin_popcountll(h ^ h0);
            if (dist < min_dist)
                min_dist = dist;
            sum_dist += static_cast<double>(dist);
        }
        const double mean_dist = sum_dist / 2048.0;
        std::printf("GS-BLOCK-HASH avalanche %s collisions=%d min=%d mean=%.2f\n",
            b.name, collisions, min_dist, mean_dist);
        char lbl[96];
        std::snprintf(lbl, sizeof(lbl), "gs-block-hash avalanche %s", b.name);
        Check(collisions == 0 && mean_dist >= 28.0 && mean_dist <= 36.0 && min_dist >= 12, lbl);
    }

    // Test 4: Collision resistance across 16,384 structured + random 256B PS2 blocks.
    {
        constexpr size_t kBlocks = 16384;
        std::vector<u8> pool(kBlocks * 256, 0);
        u64 seed = 0xD1B54A32D192ED03ull;
        for (size_t i = 0; i < kBlocks; ++i)
        {
            u8* dst = pool.data() + i * 256;
            if (i == 0)
            {
                // All zeros
            }
            else if (i <= 256)
            {
                // Single-byte deltas
                dst[i - 1] = 0x01u;
            }
            else if (i < 2048)
            {
                // 4bpp/8bpp CLUT-like stripes
                const u8 pat = static_cast<u8>(i & 0xFFu);
                const u8 stride = static_cast<u8>(((i >> 8) & 7u) + 1u);
                for (size_t j = 0; j < 256; ++j)
                    dst[j] = static_cast<u8>(pat + (j / stride) * 17u);
            }
            else
            {
                for (size_t j = 0; j < 256; j += 8)
                {
                    const u64 v = BlockHashSplitMix(seed);
                    std::memcpy(dst + j, &v, 8);
                }
            }
        }
        for (const auto& b : backends)
        {
            std::unordered_set<u64> seen;
            seen.reserve(kBlocks * 2);
            size_t col = 0;
            for (size_t i = 0; i < kBlocks; ++i)
            {
                if (!seen.insert(b.hash_fn(pool.data() + i * 256)).second)
                    ++col;
            }
            char lbl[96];
            std::snprintf(lbl, sizeof(lbl), "gs-block-hash 16384-block collisions %s", b.name);
            Check(col == 0, lbl);
        }
    }

    // Test 5: Masked parity across 8 masks (including dispatch).
    {
        const u32 masks[] = {
            0xFFFFFFFFu, 0x00FFFFFFu, 0xFF000000u, 0x0F0F0F0Fu,
            0x0000FFFFu, 0xFFFF0000u, 0x12345678u, 0x00000000u,
        };
        alignas(16) u8 manual[256];
        u32 src_words[64];
        std::memcpy(src_words, base_block, 256);

        bool masked_ok = true;
        for (u32 fmsk : masks)
        {
            u32 dst_words[64];
            for (size_t i = 0; i < 64; ++i)
                dst_words[i] = src_words[i] & fmsk;
            std::memcpy(manual, dst_words, 256);

            for (const auto& b : backends)
            {
                const u64 got = b.masked_fn(base_block, fmsk);
                const u64 exp = b.hash_fn(manual);
                if (got != exp)
                {
                    std::printf("DIFF gs-block-hash masked %s fmsk=%08x got=%016llx exp=%016llx\n",
                        b.name, fmsk, static_cast<unsigned long long>(got), static_cast<unsigned long long>(exp));
                    masked_ok = false;
                }
            }
            if (GSBlockHash256Masked(base_block, fmsk) != GSBlockHash256(manual))
            {
                std::printf("DIFF gs-block-hash masked DISPATCH fmsk=%08x\n", fmsk);
                masked_ok = false;
            }
        }
        Check(masked_ok, "gs-block-hash masked parity (8 masks + dispatch)");
    }

    // Test 6: Throughput microbenchmark (200,000 x 256B blocks).
    {
        constexpr size_t kIters = 200000;
        alignas(16) u8 ring[64][256];
        u64 s = 0xCAFEBABE12345678ull;
        for (size_t k = 0; k < 64; ++k)
            for (size_t j = 0; j < 256; j += 8)
            {
                const u64 v = BlockHashSplitMix(s);
                std::memcpy(ring[k] + j, &v, 8);
            }

        double xxh3_ns = 0.0;
        double aes_ns = 0.0;
        for (const auto& b : backends)
        {
            volatile u64 sink = 0;
            u64 acc = 0;
            const auto t0 = std::chrono::steady_clock::now();
            for (size_t i = 0; i < kIters; ++i)
                acc ^= b.hash_fn(ring[i & 63]);
            const auto t1 = std::chrono::steady_clock::now();
            sink = acc;
            (void)sink;
            const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(kIters);
            const double mbs = (256.0 * 1e9) / (ns * 1024.0 * 1024.0);
            std::printf("GS-BLOCK-HASH bench %s: %.2f ns/block (%.1f MB/s)\n", b.name, ns, mbs);
            if (b.id == GSBlockHashBackend::XXH3) xxh3_ns = ns;
            if (b.id == GSBlockHashBackend::AES) aes_ns = ns;
        }
        if (has_aes)
            Check(aes_ns < xxh3_ns, "gs-block-hash AES faster than XXH3");
        else
            Check(true, "gs-block-hash AES unavailable (fallback active)");
    }
}
} // namespace
#endif // EMUCOREX_ENABLE_NATIVE_SELF_TESTS && !NDEBUG
