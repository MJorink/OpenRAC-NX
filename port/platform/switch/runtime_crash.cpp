// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// runtime/crash.cpp's part of openrac/memory.h on the Switch. libnx has no signals: a fault ends the
// program with Horizon's own report, and no page can be guarded.

#include "openrac/memory.h"

namespace openrac::runtime {

void install_crash_handler() {}

void guard_writes(gaddr, std::uint32_t, std::uint32_t) {}

void rearm_soft_faults() {}

const SoftFault* soft_fault_at(unsigned) {
    return nullptr;
}

void add_own_library(const void*) {}

void remove_own_library(const void*) {}

}  // namespace openrac::runtime
