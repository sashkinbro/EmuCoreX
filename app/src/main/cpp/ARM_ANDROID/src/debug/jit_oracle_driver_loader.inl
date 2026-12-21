// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
// The custom driver loader finds __loader_dlopen from libdl's dlopen wrapper and calls it although it
// has no BTI landing pad.
#if defined(EMUCOREX_ENABLE_NATIVE_SELF_TESTS) && !defined(NDEBUG)
#include "../../third_party/libadrenotools/lib/linkernsbypass/android_linker_ns.h"
#include "../../third_party/libadrenotools/lib/linkernsbypass/loader_call.h"
#include <android/api-level.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/wait.h>

static void DriverLoaderTests()
{
    constexpr u32 nop = 0xd503201fu, ret = 0xd65f03c0u, paciasp = 0xd503233fu;
    const u32 forward[] = {paciasp, nop, 0x94000005u, ret};
    const u32 backward[] = {paciasp, nop, 0x97fffffeu, ret};
    const u32 none[] = {paciasp, nop, ret, 0x94000005u};
    const u32 tail[] = {nop, 0x14000004u, 0x94000005u, ret};
    const u32 late[] = {nop, nop, nop, 0x94000005u};
    Check(linkernsbypass_find_first_call(forward, 4) == forward + 7, "driver-loader decodes a forward BL");
    Check(linkernsbypass_find_first_call(backward, 4) == backward, "driver-loader decodes a backward BL");
    Check(linkernsbypass_find_first_call(none, 4) == nullptr, "driver-loader stops at RET");
    Check(linkernsbypass_find_first_call(tail, 4) == nullptr, "driver-loader stops at B");
    Check(linkernsbypass_find_first_call(late, 3) == nullptr, "driver-loader stays inside its bound");

    // A guarded page whose code starts without a landing pad, like libdl's PLT.
    constexpr int kProtBti = 0x10;
    constexpr unsigned long kHwcap2Bti = 1ul << 17;
    const bool bti = (getauxval(AT_HWCAP2) & kHwcap2Bti) != 0;
    const size_t page = static_cast<size_t>(getpagesize());
    auto* const code = static_cast<u32*>(mmap(nullptr, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    Check(code != MAP_FAILED, "driver-loader maps a code page");
    if (code != MAP_FAILED)
    {
        code[0] = 0x8b21c040u; // add x0, x2, w1, sxtw
        code[1] = ret;
        __builtin___clear_cache(reinterpret_cast<char*>(code), reinterpret_cast<char*>(code + 2));
        const bool executable = mprotect(code, page, PROT_READ | PROT_EXEC | (bti ? kProtBti : 0)) == 0;
        Check(executable, "driver-loader makes the page executable");
        if (executable)
        {
            const auto target = reinterpret_cast<loader_dlopen_t>(code);
            const auto call = [&](bool direct) {
                const pid_t child = fork();
                if (child == 0)
                {
                    signal(SIGILL, SIG_DFL);
                    signal(SIGSEGV, SIG_DFL);
                    const void* const caller = reinterpret_cast<const void*>(uptr{0x1000});
                    void* const result = direct ? linkernsbypass_call_direct_target(nullptr, 0x23, caller, target) :
                                                  target(nullptr, 0x23, caller);
                    _exit(result == reinterpret_cast<void*>(uptr{0x1023}) ? 0 : 1);
                }
                int status = -1;
                waitpid(child, &status, 0);
                return status;
            };
            const int direct = call(true), indirect = call(false);
            std::printf("DRIVER_LOADER bti=%d direct_status=%x indirect_status=%x\n", bti, direct, indirect);
            Check(direct == 0, "driver-loader calls a target without a landing pad");
            if (bti)
                Check(WIFSIGNALED(indirect), "driver-loader an ordinary indirect call faults there");
        }
        munmap(code, page);
    }
    if (android_get_device_api_level() >= 28)
        Check(linkernsbypass_load_status(), "driver-loader resolves the linker functions on this device");
}
#endif
