/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where Deadlocked's hero (0x31F0 bytes and its net fields to 0x3AA0) keeps what common/net/playback.c
 * works with. Read in the matched C of hero_net_remote_input_update, hero_net_remote_state_sync,
 * func_L00_006E8DC8 (the local player's packet) and func_L00_006F7218; the recorder of the packet at
 * hero + 0x2FEC is Up Your Arsenal's, field for field. */
#ifndef OPENRAC_RAC4_MP_LAYOUT_H
#define OPENRAC_RAC4_MP_LAYOUT_H

#include "openrac/net_playback.h"

#define RAC4_NET_LAYOUT                                                                            \
    .slot = 0x2F10, .net = 0x2F28, .vehicle = 0x2EF4, .place = 0xA0, .angles = 0xB0,               \
    .change_state = 0x2F2D, .change_packet = 0x2F2E, .change_tick = 0x2F2F,                        \
    .change_place = 0x2F30, .change_angles = 0x2F3C, .stick = 0x120, .stick_held = 0x384,          \
    .stick_rest = 0x380, .stick_length = 0x2E08, .stick_raw = 0x2E38, .sent_place = 0x3A20,        \
    .played_place = 0x3A30, .played_angles = 0x3A60, .played_packet = 0x3A7C,                      \
    .sent_state = 0x3A80, .correcting = 0x3A13, .error = 0x3A40, .correction = 0x1E60,             \
    .looks = 0x2CA8, .look_next = 0x2CC8, .look_count = 0x2CCC, .seat = 0x2FEA, .sticks = 0x2FF4,  \
    .changes = 0x3004, .buttons = 0x3005, .button_bits = 0x3028, .ticks = 0x31C4,                  \
    .warm_up = 0x31CC, .next_number = 0x31CD, .queue = 0xA98

#endif
