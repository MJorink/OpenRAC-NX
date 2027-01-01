// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// libnx has no <sys/utsname.h>: what there is to say of the console.

#pragma once

#include <string.h>

struct utsname {
    char sysname[32];
    char nodename[32];
    char release[32];
    char version[32];
    char machine[32];
};

static inline int uname(struct utsname* out) {
    memset(out, 0, sizeof *out);
    strcpy(out->sysname, "Nintendo Switch");
    strcpy(out->release, "(Horizon)");
    strcpy(out->machine, "aarch64");
    return 0;
}
