/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pad, keyboard, mouse and touch as the online front end reads them (lib/mp_front_input.c),
 * for a game's binding. The game's thread alone calls these. */
#ifndef OPENRAC_MP_FRONT_INPUT_H
#define OPENRAC_MP_FRONT_INPUT_H

#include <stdint.h>

#include "openrac/mp_front.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A press, a bit each, as mpui/front/input.h's Press. The names are shared with the bindings. */
enum {
    OPENRAC_FRONT_PRESS_UP = 1 << 0,
    OPENRAC_FRONT_PRESS_DOWN = 1 << 1,
    OPENRAC_FRONT_PRESS_LEFT = 1 << 2,
    OPENRAC_FRONT_PRESS_RIGHT = 1 << 3,
    OPENRAC_FRONT_PRESS_ACCEPT = 1 << 4,
    OPENRAC_FRONT_PRESS_BACK = 1 << 5,
    OPENRAC_FRONT_PRESS_SQUARE = 1 << 6,
    OPENRAC_FRONT_PRESS_CIRCLE = 1 << 7,
    OPENRAC_FRONT_PRESS_L1 = 1 << 8,
    OPENRAC_FRONT_PRESS_R1 = 1 << 9,
    OPENRAC_FRONT_PRESS_L2 = 1 << 10,
    OPENRAC_FRONT_PRESS_R2 = 1 << 11,
    OPENRAC_FRONT_PRESS_START = 1 << 12,
    OPENRAC_FRONT_PRESS_SELECT = 1 << 13,
    OPENRAC_FRONT_PRESS_PAGE_UP = 1 << 14,
    OPENRAC_FRONT_PRESS_PAGE_DOWN = 1 << 15,
    OPENRAC_FRONT_PRESS_HOME = 1 << 16,
    OPENRAC_FRONT_PRESS_END = 1 << 17,
    OPENRAC_FRONT_PRESS_NEXT = 1 << 18,
    OPENRAC_FRONT_PRESS_PREVIOUS = 1 << 19,
    OPENRAC_FRONT_PRESS_CHAT = 1 << 20,
};

/* A pad's buttons as the console has them (Cross 0x40, up 0x1000), its stick's directions among them:
 * those held, and those that went down this tick. */
typedef struct openrac_front_pad {
    uint32_t held, pressed;
} openrac_front_pad;

/* Collects a frame's input. `overlay` is the game's program with the menus, `pad` reads the first
 * player's pad once a tick (0: there is none). `keys_taken` is 1 while the keyboard is another
 * player's: its keys are no menu presses then. */
openrac_front_input openrac_front_read_input(
    int overlay, int (*pad)(openrac_front_pad* out), int keys_taken
);

/* For a game that reads its pad itself: a press of its menus, and whether the button to talk is held.
 * The pad is not read in a tick with one. */
void openrac_front_input_event(uint32_t press, int talk);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_MP_FRONT_INPUT_H */
