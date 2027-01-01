/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Tabora sends a hero who arrives below the desert to its spawn point only once the stage's wrench
 * upgrade is his ("tabora-arrival", port/game/rac2/differences.json).
 *
 * The level's controller (tabora_progress_update, func_L08_003F6E18) begins, in its state 0, by
 * moving a hero who arrives under the height that splits the level in two (100) to the desert's
 * spawn point (its private value at +4, moby 157) when that point has saved progress. It then loads
 * half of the level: with the stage complete (the OmniWrench 10000: the wrench at level 1, or 4 in
 * challenge mode), the half the hero now stands in; without it, after the intro, the lower half,
 * the mines, where the upgrade waits. A save in challenge mode can hold the spawn point's progress
 * and the wrench at its challenge start (level 3): the hero is put in the desert over the mines
 * and falls through empty space back to that point, without end. The three discs have this code,
 * and the PAL disc in PCSX2 drops such a save the same way.
 *
 * Before the stage is complete the port hides the spawn point from state 0 (its "none", -1, as a
 * level without one has) for that one call: the hero stays where he arrives, in the mines the
 * controller loads, and its next states give the upgrade as they do on a first visit.
 */
#include <stdint.h>

#include "game_protos.h"
#define RAC2_MOBY_TARGET_RECORD func_002AB1F0
#include "moby_checks.h"
#include "openrac/game_host.h"
#include "rac2.h"

#define CONTROLLER_STATE 0x20u /* u8; 0 its first update, which places the hero */
#define SPAWN_POINT 0x04u   /* s32 of the private values: the desert's spawn point, a moby index */
#define NO_SPAWN_POINT (-1) /* the controller's "no spawn point" */
#define WRENCH 10u          /* the wrench's item number */
#define ITEM_SIZE 0xE0u     /* bytes of an item's record in g_weaponTable */
#define ITEM_LEVEL 0x04u    /* u8 of an item's record: its upgrade level */
#define CHALLENGE 0x12u /* u8 after the bolts (g_player_bolts.f12): the challenge modes started */
#define UPGRADED 1      /* the wrench's level once Tabora gives it */
#define UPGRADED_IN_CHALLENGE 4 /* the same in challenge mode, whose wrench starts at level 3 */

/* Returns whether the wrench has Tabora's upgrade, the controller's own test (TaboraStageComplete
 * of tabora_progress_update.c: flag_is_byte_set picks the level). */
static int stage_complete(void) {
    const unsigned record = GREF(uint8_t, RAC2_g_itemEquippedSlot + WRENCH);
    const gaddr item = OPENRAC_DATA(RAC2_g_weaponTable) + ITEM_SIZE * record;

    /* Challenge mode counts from its own starting wrench. */
    const int needed =
        GREF(uint8_t, RAC2_g_boltCount + CHALLENGE) != 0 ? UPGRADED_IN_CHALLENGE : UPGRADED;

    return GREF(uint8_t, item + ITEM_LEVEL) >= needed;
}

/* tabora_progress_update; a mod's replacement (rac2.moby.tabora_wrench.update) runs under the
 * wrap, as func_L08_003F6E18__hooked. */
void func_L08_003F6E18(gaddr moby) {
    /* Only the first update places the hero, and a complete stage keeps the game's placement. */
    const gaddr vars = GREF(uint8_t, moby + CONTROLLER_STATE) == 0 && !stage_complete()
                           ? rac2_moby_pvars(moby, 1)
                           : 0;

    /* Private values outside memory have no spawn point to hide. */
    if (vars != 0) {
        const int32_t point = GREF(int32_t, vars + SPAWN_POINT);

        GREF(int32_t, vars + SPAWN_POINT) = NO_SPAWN_POINT;
        func_L08_003F6E18__hooked(moby);
        GREF(int32_t, vars + SPAWN_POINT) = point;
        return;
    }

    func_L08_003F6E18__hooked(moby);
}
