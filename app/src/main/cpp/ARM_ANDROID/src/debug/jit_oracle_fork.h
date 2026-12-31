// SPDX-FileCopyrightText: 2026 EmuCoreX Team
// SPDX-License-Identifier: GPL-3.0+
#pragma once

#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>

// Whether `test` holds, run in a process of its own: a crash or an endless loop there counts as a failure.
template <typename F>
static bool HoldsInChild(F&& test)
{
    std::fflush(stdout);
    const pid_t child = fork();
    if (child == 0)
    {
        alarm(10);
        _exit(test() ? 0 : 1);
    }
    int status = -1;
    return child > 0 && waitpid(child, &status, 0) == child && status == 0;
}
