/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * A crate the Suck Cannon or the Rift Inducer takes in (crate_deactivate, func_L01_0033D0E8).
 *
 * The game puts such a crate away for good with two bytes of its variables: "comes back once
 * broken" set, and a wait of 255, which never ends. When a battle mission ends, the crates of its
 * area are put back for the next one, and crate_remove clears the wait but not the mark. From then
 * on the crate comes back each time it is broken and out of view, until the level is loaded again.
 * It is the original game's bug: PCSX2 shows it on Aridia (NTSC-U).
 *
 * With the game fix fix_returning_crates on, a mission's crate keeps the mark it had. The wait
 * alone keeps it away for the rest of the mission. Off (the default), the game's own behaviour.
 */
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* A moby's class variables. */
#define MOBY_VARIABLES 0x68u
/* A crate's: not 0 when a mission puts it back, and whether it comes back once broken. */
#define CRATE_MISSION 0xB0u
#define CRATE_COMES_BACK 0xF8u

/* Puts the crate away, without marking a mission's crate as one that comes back. */
void func_L01_0033D0E8(gaddr crate) {
    static const unsigned char* fix;

    /* The flag's place stays the same, so it is asked for once. */
    if (fix == NULL) {
        fix = openrac_game_fix("fix_returning_crates");
    }

    const gaddr variables = GREF(gaddr, crate + MOBY_VARIABLES);
    const uint8_t comes_back = GREF(uint8_t, variables + CRATE_COMES_BACK);

    func_L01_0033D0E8__game(crate);

    /* Only a mission's crate is ever put back; any other stays away as the game has it. */
    if (*fix != 0 && GREF(int32_t, variables + CRATE_MISSION) != 0) {
        GREF(uint8_t, variables + CRATE_COMES_BACK) = comes_back;
    }
}
