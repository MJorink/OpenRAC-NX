/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's startup and pad tests reach the frame and network hooks in coop.c. Neither
 * starts a campaign, so all input and vibration must go through the local controllers. The sound
 * test alone says for a while that a campaign is on. */
#include <stdio.h>
#include <stdlib.h>

#include "game/rac4-ntsc/host/coop.h"

/* Leaves the frame callback alone during the startup check. */
void rac4_coop_install(void) {}

/* Whether a campaign online is on, for the sound test. */
int rac4_test_coop_on;

/* Keeps the pad reader on its local path. */
int rac4_coop_on(void) {
    return rac4_test_coop_on;
}

/* The first pad polls even when there are no other machines to wait for. */
void rac4_coop_pads_read(void) {}

/* Rejects a read that bypasses the fixture's local pad. */
int rac4_coop_pad(int pad, uint16_t* buttons, uint8_t analog[4]) {
    (void)buttons;
    (void)analog;
    fprintf(stderr, "unexpected online read of local pad %d\n", pad);
    exit(1);
}

/* Rejects a vibration sent to another machine. */
int rac4_coop_motor(int pad) {
    fprintf(stderr, "unexpected online motor for local pad %d\n", pad);
    exit(1);
}
