// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// libnx has no <dlfcn.h>: a homebrew program is one file, and no library opens.

#pragma once

#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_LOCAL 0
#define RTLD_GLOBAL 0x100
#define RTLD_DEFAULT ((void*)0)

typedef struct {
    const char* dli_fname;
    void* dli_fbase;
    const char* dli_sname;
    void* dli_saddr;
} Dl_info;

static inline int dladdr(const void* address, Dl_info* info) {
    (void)address;
    (void)info;
    return 0;
}

static inline void* dlopen(const char* file, int mode) {
    (void)file;
    (void)mode;
    return 0;
}

static inline void* dlsym(void* library, const char* name) {
    (void)library;
    (void)name;
    return 0;
}

static inline int dlclose(void* library) {
    (void)library;
    return 0;
}

static inline const char* dlerror(void) {
    return "the Switch has no shared libraries";
}
