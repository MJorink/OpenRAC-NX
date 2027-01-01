/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' blasts told to the effects on the sound (openrac_game_sound_blast), as the first
 * games' are. What blows up makes one effect of sparks, smoke, debris and a light by the settings
 * of a table (seen in game code: LEVEL_01 0x0EF800), and so do a shot's hit and a muzzle. The
 * smoke tells them apart: a blast's is half a unit wide, any other's a third at most. */
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The original (libraries.tsv). */
void func_L01_00E3AB80__game(gaddr effect, gaddr position);

/* An effect's settings, and in them how wide its largest spark is, and its smoke. */
#define EFFECT_SETTINGS 0x2Cu
#define SETTINGS_SPARK 0x0Cu
#define SETTINGS_SMOKE 0x40u

/* The narrowest smoke of a blast. */
#define BLAST_SMOKE 0.45f
/* How far a blast reaches for the width of its sparks: 0.4 for the ordinary bomb, whose reach is
 * 5 units for the effects. */
#define REACH 12.5f

/* Makes the effect `effect` at `position`: a blast told, then the game's own. */
void func_L01_00E3AB80(gaddr effect, gaddr position) {
    const gaddr settings = GREF(gaddr, effect + EFFECT_SETTINGS);

    /* Smoke enough for one. */
    if (GREF(float, settings + SETTINGS_SMOKE) >= BLAST_SMOKE) {
        openrac_game_sound_blast(position, REACH * GREF(float, settings + SETTINGS_SPARK));
    }

    func_L01_00E3AB80__game(effect, position);
}
