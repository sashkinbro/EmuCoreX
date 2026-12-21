// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// microVU compiles the successors of a conditional branch recursively, so the stack needed grows
// with the number of linked blocks. Measures that on a stack large enough for any frame size.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
#include "emucorex/emu_thread.h"
#include "VMManager.h"
#include <pthread.h>
#include <sys/mman.h>

// Runs fn on a fresh thread and returns the deepest stack use in bytes, 0 if it could not run.
static size_t MeasureStackUse(size_t stack_size, const std::function<void()>& fn)
{
    // Fresh anonymous memory reads as zero, so the first non-zero byte is the deepest write.
    void* const stack = mmap(nullptr, stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (stack == MAP_FAILED)
        return 0;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, stack, stack_size);
    pthread_t thread;
    const bool started = pthread_create(&thread, &attributes, +[](void* param) -> void* {
        (*static_cast<const std::function<void()>*>(param))();
        return nullptr;
    }, const_cast<std::function<void()>*>(&fn)) == 0;
    pthread_attr_destroy(&attributes);
    size_t used = 0;
    if (started)
    {
        pthread_join(thread, nullptr);
        const u64* const words = static_cast<const u64*>(stack);
        size_t first = 0;
        while (first < stack_size / sizeof(u64) && words[first] == 0)
            ++first;
        used = stack_size - first * sizeof(u64);
    }
    munmap(stack, stack_size);
    return used;
}

static void RunVuCompileDepthTests()
{
    GapEnv env(false);
    if (!env.ok)
        return;
    const auto savedCache = EmuFolders::Cache;
    EmuFolders::Cache.clear();
    EmuConfig.Cpu.Recompiler.EnableVUAot = true;
    const ScopedGuard cleanup([&] {
        mvu_aot::WaitWorker();
        EmuConfig.Cpu.Recompiler.EnableVUAot = false;
        CpuMicroVU1.Reset();
        EmuFolders::Cache = savedCache;
    });

    // Each block is a branch that is never taken (vi0 == vi1, vi1 is 1) with a counter in its delay
    // slot. The branch target is two blocks further on, so every block links to two others.
    const auto measure = [](u32 blocks) {
        std::vector<u32> code;
        for (u32 i = 0; i < blocks; ++i)
            code.insert(code.end(), {(0x28u << 25) | (1u << 16) | 3u, NOP_U,
                (8u << 25) | (2u << 16) | (2u << 11) | 1u, NOP_U}); // IADDIU vi2, vi2, 1
        for (u32 i = 0; i < 4; ++i)
            code.insert(code.end(), {NOP_L, NOP_U | 0x40000000u, NOP_L, NOP_U});
        std::array<u32, 12> rings{};
        u32 counted = 0;
        const size_t used = MeasureStackUse(32 * 1024 * 1024, [&] {
            counted = RunPersistedVU(1, code, 0, 4096, true, rings).regs.VI[2].UL;
        });
        Check(counted == 2 + blocks, "vu-compile-depth branch chain runs every block");
        return used;
    };
    // The flag lookahead makes long chains slow to compile, so extrapolate from two short ones.
    constexpr u32 shorter = 16, longer = 80, pairs = 0x4000 / 8;
    const size_t base = measure(shorter), deep = measure(longer);
    Check(base != 0 && deep > base, "vu-compile-depth stack use grows with the chain");
    const size_t per_block = (deep - base) / (longer - shorter);
    std::printf("VU_COMPILE_DEPTH stack=%zu/%zu per_block=%zu all_pairs=%zu\n", base, deep, per_block,
        base + per_block * pairs);
    Check(base + per_block * pairs <= VMManager::EMU_THREAD_STACK_SIZE,
        "vu-compile-depth one block per instruction of VU1 memory fits an emulation thread's stack");

    size_t thread_stack = 0;
    emucorex::android::EmuThread thread;
    const bool started = thread.Start(VMManager::EMU_THREAD_STACK_SIZE, [&] {
        pthread_attr_t attributes;
        if (pthread_getattr_np(pthread_self(), &attributes) == 0)
        {
            pthread_attr_getstacksize(&attributes, &thread_stack);
            pthread_attr_destroy(&attributes);
        }
    });
    Check(started && thread.joinable() && !thread.IsCurrent(), "vu-compile-depth emulation thread starts");
    if (started)
    {
        emucorex::android::EmuThread moved = std::move(thread);
        Check(!thread.joinable() && moved.joinable(), "vu-compile-depth emulation thread moves ownership");
        moved.join();
        Check(!moved.joinable(), "vu-compile-depth emulation thread joins");
    }
    Check(thread_stack >= VMManager::EMU_THREAD_STACK_SIZE - 64 * 1024,
        "vu-compile-depth emulation thread has the requested stack");
}
#endif
