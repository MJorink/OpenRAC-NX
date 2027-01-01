// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Joints in the scratchpad, what was sent there at 0x2000, and a count that fits. */
inline void joints(uint32_t* a, int count_at) {
    for (uint32_t at = 0; at < 0x2000; at += 4) {
        WF(0x70000000u + at, rnd(8) ? rndf(-2, 2) * 65536.0f * 4096.0f : 0);
    }
    for (uint32_t at = 0; at < 0x800; at += 4) {
        W32(0x70002000u + at, static_cast<uint32_t>(next64()));
    }
    a[count_at] = 1 + rnd(20);
}

/* The console marks the joints in VU0's memory too, which no program of the port reads. */
#define VU0_MARKS_APART(ram, vf) memcpy(disc.vu_data.data(), mem(kVu0Memory), kVu0Bytes)
