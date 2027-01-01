// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* What the routine keeps in VU0's memory is nothing the port has. */
#define AFTER_DISC(ram, vf) memcpy(disc.vu_data.data(), mem(kVu0Memory), kVu0Bytes)
