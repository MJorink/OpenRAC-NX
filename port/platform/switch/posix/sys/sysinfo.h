// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// libnx has no <sys/sysinfo.h>: the memory the system gives this process. About 3.2 GB for an
// application (a title's override), far less in applet mode (from the album): the usual cause of
// running out of memory, which a player's log must show.

#pragma once

#include <switch.h>

struct sysinfo {
    unsigned long totalram;
    unsigned int mem_unit;
};

static inline int sysinfo(struct sysinfo* out) {
    u64 total = 0;
    if (R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0))) {
        return -1;
    }
    out->totalram = total;
    out->mem_unit = 1;
    return 0;
}
