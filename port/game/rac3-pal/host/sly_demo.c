/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The hidden Sly 2 demo: L1, L2, R1 and R2 held on the main menu.
 *
 * The console writes "Congratulations! You have accessed the Sly 2 demo." for 151 frames and starts
 * SLY2.ELF with LoadExecPS2. That is another studio's PS2 program, which the port does not have. The
 * game never leaves that screen by itself, so it would ask for the program again every frame, for
 * ever. Here the screen says that the demo is not in the port, and the main menu comes back.
 *
 * The boot program and frontbin (the main menu after a level) each have their own copy.
 */
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac3_version.h"

/* The text the screen writes, which nothing else uses. */
#define TEXT_SLY_DEMO 0x1700
/* Not 0 while the front end runs its message screens in place of the menu, in both programs. */
#define MESSAGE_SCREEN_ON RAC3_ADDR(0x001D568Cu)

/* Ends the message screen: the menu under it goes on where it was. */
static void back_to_menu(void) {
    GREF(int32_t, MESSAGE_SCREEN_ON) = 0;
    openrac_game_note("rac3: the Sly 2 demo is not part of the port: back to the main menu");
}

/* What the message screen writes in place of the game's text. */
static gaddr demo_text(void) {
    return GSTR("The Sly 2 demo is not part of OpenRAC.");
}

/* Starts the demo on the console: the boot program's copy. */
void func_003824A8(void) {
    back_to_menu();
}

/* Starts the demo on the console: frontbin's copy. */
void func_003820C8__frontbin(void) {
    back_to_menu();
}

/* The front end's text of number `id`: the boot program's copy. */
int func_003823D0(int id) {
    return id == TEXT_SLY_DEMO ? (int)demo_text() : func_003823D0__game(id);
}

/* The front end's text of number `id`: frontbin's copy. */
int func_00381FF0__frontbin(int id) {
    return id == TEXT_SLY_DEMO ? (int)demo_text() : func_00381FF0__frontbin__game(id);
}
