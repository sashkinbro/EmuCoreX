// SPDX-License-Identifier: BSD-2-Clause

#pragma once

#include <cstddef>
#include <cstdint>

/**
 * @brief Finds the target of the first BL in a short straight-line function
 * @param code First instruction; `count` instructions must be readable
 * @return The branch target, or nullptr when the function ends or leaves the straight line first
 */
inline const uint32_t *linkernsbypass_find_first_call(const uint32_t *code, size_t count) {
    for (size_t i{}; i < count; i++) {
        const uint32_t instr{code[i]};
        if ((instr >> 26) == 0x25) // BL imm26
            return code + i + (static_cast<int32_t>(instr << 6) >> 6);
        if ((instr >> 26) == 0x05 || // B imm26
            (instr & 0xfe000000) == 0xd6000000) // BR/BLR/RET and their authenticated forms
            return nullptr;
    }
    return nullptr;
}

using loader_dlopen_t = void *(*)(const char *, int, const void *);

/**
 * @brief Calls `target(filename, flags, caller)` where target has no BTI landing pad
 * @note The target is a function or PLT entry that is only ever reached by a direct BL. BLR to it
 *       faults in a page mapped with PROT_BTI. RET is exempt from that check, and x30 still holds
 *       the return address into our caller, so the target returns there.
 */
__attribute__((naked, noinline)) inline void *linkernsbypass_call_direct_target(const char * /*filename*/, int /*flags*/,
                                                                              const void * /*caller*/, loader_dlopen_t /*target*/) {
    __asm__("hint #34\n" // bti c
            "ret x3\n");
}
