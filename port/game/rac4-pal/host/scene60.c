/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked (PAL) at 60 Hz (pal60.c): the scenes played in blocks (the front end's flights), which
 * PAL's disc holds at 50 frames a second and NTSC-U's at 60, as Up Your Arsenal's PAL scenes are
 * (rac3-pal/host/scene60.c, which says what a block is).
 *
 * The player (0x004F5DA8, NTSC-U's 0x004F4D28) steps one frame a tick and takes the next block
 * after 80 ticks on PAL and 96 on NTSC-U. PAL's port runs NTSC-U's, so a block has to last 96
 * ticks: once it is unpacked (0x00464648) its camera entries and its mobys' positions are spread
 * over them, in memory of the port's own. A moby's pose is a place among its poses
 * (0x004F5C08 sets +0x44 to half the frame), so while its matrices are made (0x0046F6B8) it is the
 * place this tick has among PAL's.
 *
 * Not seen in the game yet: the blocks' size and the two players were read from both discs' code.
 */
#include <stdint.h>
#include <stdio.h>

#include "../../common/lib/scene_spread.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The scene being played, in the program loaded. */
#define SCENE OPENRAC_DATA(0x00237100u)

#define SCENE_TICK 0x78u   /* in the block */
#define SCENE_BLOCK 0x7Cu  /* which block */
#define SCENE_LENGTH 0x80u /* halfword: the whole scene's frames */
#define SCENE_MOBYS 0x84u  /* halfword */
#define SCENE_CAMERA 0x94u
#define SCENE_MOBY_LIST 0x1F0u

#define MOBY_POSE 0x44u /* a float: a place among its poses */
#define MOBY_POSITIONS 0xACu

static gaddr s_scene;  /* the scene whose block was spread last, 0 for none */
static gaddr s_camera; /* its spread camera entries: the scene still points there while it plays */
static TickPlace s_places[BLOCK_TICKS + 1];

/* Spreads the block the game has just unpacked over 96 ticks. */
static void spread_block(gaddr scene) {
    static gaddr out;
    const gaddr camera = GREF(uint32_t, scene + SCENE_CAMERA);
    const int length = GREF(uint16_t, scene + SCENE_LENGTH);
    const int mobys = GREF(uint16_t, scene + SCENE_MOBYS);
    int frames = length - GREF(int32_t, scene + SCENE_BLOCK) * BLOCK_FRAMES;

    s_scene = 0;

    /* More mobys than the room has would run past it. */
    if ((gaddr)mobys * TICK_POSITIONS * POSITION > SPREAD_ROOM - BLOCK_TICKS * CAMERA_ENTRY) {
        fprintf(stderr, "rac4: a scene of %d mobys is too large to play at 60 Hz\n", mobys);
        return;
    }

    /* One scene plays at a time, so one room serves them all. */
    if (out == 0) {
        out = openrac_guest_static(SPREAD_ROOM);
    }

    gaddr positions = out + BLOCK_TICKS * CAMERA_ENTRY;

    frames = frames < 1 ? 1 : frames > BLOCK_FRAMES ? BLOCK_FRAMES : frames;
    place_ticks(s_places, camera, frames);
    spread_camera(s_places, camera, out, frames);
    GREF(uint32_t, scene + SCENE_CAMERA) = out;

    /* The player reads the position a frame is at and the next one, so a block has that many. */
    const int count = (frames - 1) / 2 + 2;

    for (int i = 0; i < mobys; i++) {
        const gaddr moby = GREF(uint32_t, scene + SCENE_MOBY_LIST + (gaddr)i * 4u);

        if (moby == 0) {
            continue;
        }

        spread_positions(s_places, GREF(uint32_t, moby + MOBY_POSITIONS), positions, count);
        GREF(uint32_t, moby + MOBY_POSITIONS) = positions;
        positions += TICK_POSITIONS * POSITION;
    }

    GREF(uint16_t, scene + SCENE_LENGTH) = (uint16_t)length_in_ticks(length);
    s_scene = scene;
    s_camera = out;
}

/* The tick of the playing scene that `moby` is drawn for, or -1 when it is not one of the scene's. */
static int scene_tick(gaddr moby) {
    /* No scene, or its memory is another's by now. */
    if (s_scene == 0 || moby == 0 || GREF(uint32_t, s_scene + SCENE_CAMERA) != s_camera) {
        return -1;
    }

    const int tick = GREF(int32_t, s_scene + SCENE_TICK);
    const int mobys = GREF(uint16_t, s_scene + SCENE_MOBYS);

    for (int i = 0; i < mobys && tick >= 0 && tick < BLOCK_TICKS; i++) {
        if (GREF(uint32_t, s_scene + SCENE_MOBY_LIST + (gaddr)i * 4u) == moby) {
            return tick;
        }
    }

    return -1;
}

void func_00464648__game(void);
void func_0046F6B8__game(unsigned int moby);

void func_00464648(void) {
    func_00464648__game();
    spread_block(SCENE);
}

/* The moby's place among its poses is this tick's only while they are read: the player puts the
 * moby between two of the spread positions by the one it set. */
void func_0046F6B8(unsigned int moby) {
    const int tick = scene_tick(moby);

    if (tick < 0) {
        func_0046F6B8__game(moby);
        return;
    }

    const float place = GREF(float, moby + MOBY_POSE);

    GREF(float, moby + MOBY_POSE) = (float)s_places[tick].pose + s_places[tick].pose_part;
    func_0046F6B8__game(moby);
    GREF(float, moby + MOBY_POSE) = place;
}
