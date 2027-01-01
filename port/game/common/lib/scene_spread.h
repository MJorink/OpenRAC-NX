/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * A scene's block of 50 Hz frames played at 60 Hz, as Up Your Arsenal's and Deadlocked's PAL discs
 * hold them: 80 frames, which have to last the 96 ticks NTSC-U's blocks do (rac3-pal/host/scene60.c
 * says what a block is, rac4-pal/host/scene60.c where Deadlocked's differs).
 */
#ifndef OPENRAC_LIB_SCENE_SPREAD_H
#define OPENRAC_LIB_SCENE_SPREAD_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "openrac/guest.h"

#define BLOCK_FRAMES 80
#define BLOCK_TICKS 96

#define CAMERA_ENTRY 0x20u
#define CAMERA_CUT 0x0Cu
#define CAMERA_ANGLES 0x10u
#define POSITION 0x10u
#define TICK_POSITIONS (BLOCK_TICKS / 2 + 1)

/* Room for a spread block: its camera entries and 22 mobys' positions (Up Your Arsenal's scenes
 * have 10 at most). */
#define SPREAD_ROOM 0x5000u

/* Where a tick of the block falls. */
typedef struct {
    int frame, next_frame; /* the camera's */
    float frame_part;
    int pose;
    float pose_part;
} TickPlace;

/* The tick a cut at a frame of PAL's comes on: the odd one nearest to its time. */
static inline int cut_tick(int frame) {
    return 2 * (frame * 6 / 10) + 1;
}

/* Whether the picture cuts to another view at a frame. A cut on the block's first has nothing before it. */
static inline int is_cut(gaddr camera, int frame, int frames) {
    return frame > 0 && frame < frames
           && GREF(uint8_t, camera + (gaddr)frame * CAMERA_ENTRY + CAMERA_CUT) == 1;
}

/* Where a tick falls among the block's frames and poses, on its own side of every cut. */
static inline TickPlace place_of(int tick, gaddr camera, int frames) {
    int first = 0;
    int last = frames - 1;
    TickPlace place;

    for (int frame = 1; frame < frames; frame++) {
        if (!is_cut(camera, frame, frames)) {
            continue;
        }

        /* A cut still ahead ends the view shown. */
        if (tick < cut_tick(frame)) {
            last = frame - 1;
            break;
        }

        first = frame;
    }

    float at = (float)tick * BLOCK_FRAMES / BLOCK_TICKS;

    at = fminf(fmaxf(at, (float)first), (float)last);
    place.frame = (int)at;
    place.frame_part = at - (float)place.frame;
    place.next_frame = place.frame < last ? place.frame + 1 : place.frame;

    place.pose = place.frame / 2;
    place.pose_part = at / 2.0f - (float)place.pose;

    /* A cut between two poses: one or the other. */
    for (int frame = 2 * place.pose + 1; frame <= 2 * place.pose + 2; frame++) {
        if (is_cut(camera, frame, frames)) {
            place.pose_part = tick >= cut_tick(frame) ? 1.0f : 0.0f;
            break;
        }
    }

    return place;
}

/* An angle part of the way to another, the short way round. */
static inline float blend_angle(float from, float to, float part) {
    return from + remainderf(to - from, 6.2831855f) * part;
}

static inline float blend(float from, float to, float part) {
    return from + (to - from) * part;
}

/* Writes the block's camera entries for each tick. */
static inline void spread_camera(const TickPlace* places, gaddr camera, gaddr out, int frames) {
    for (int tick = 0; tick < BLOCK_TICKS; tick++) {
        const TickPlace* place = &places[tick];
        const gaddr from = camera + (gaddr)place->frame * CAMERA_ENTRY;
        const gaddr to = camera + (gaddr)place->next_frame * CAMERA_ENTRY;
        const gaddr entry = out + (gaddr)tick * CAMERA_ENTRY;

        memcpy(G(entry), G(from), CAMERA_ENTRY);
        GREF(uint8_t, entry + CAMERA_CUT) = 0;

        for (unsigned i = 0; i < 3; i++) {
            const gaddr angle = CAMERA_ANGLES + i * 4u;

            GREF(float, entry + i * 4u) =
                blend(GREF(float, from + i * 4u), GREF(float, to + i * 4u), place->frame_part);
            GREF(float, entry + angle) =
                blend_angle(GREF(float, from + angle), GREF(float, to + angle), place->frame_part);
        }

        GREF(float, entry + 0x1Cu) =
            blend(GREF(float, from + 0x1Cu), GREF(float, to + 0x1Cu), place->frame_part);
    }

    for (int frame = 1; frame < frames; frame++) {
        if (is_cut(camera, frame, frames)) {
            GREF(uint8_t, out + (gaddr)cut_tick(frame) * CAMERA_ENTRY + CAMERA_CUT) = 1;
        }
    }
}

/* Writes a moby's positions, one every two ticks. */
static inline void spread_positions(const TickPlace* places, gaddr positions, gaddr out, int count) {
    for (int i = 0; i < TICK_POSITIONS; i++) {
        const TickPlace* place = &places[i * 2];
        const int pose = place->pose < count ? place->pose : count - 1;
        const int next = pose + 1 < count ? pose + 1 : pose;
        const gaddr from = positions + (gaddr)pose * POSITION;
        const gaddr to = positions + (gaddr)next * POSITION;
        const gaddr entry = out + (gaddr)i * POSITION;

        memcpy(G(entry), G(from), POSITION);

        for (unsigned axis = 0; axis < 12u; axis += 4u) {
            GREF(float, entry + axis) =
                blend(GREF(float, from + axis), GREF(float, to + axis), place->pose_part);
        }
    }
}

/* Fills `places` (BLOCK_TICKS + 1) for a block of `frames`, with its camera's entries at `camera`. */
static inline void place_ticks(TickPlace* places, gaddr camera, int frames) {
    for (int tick = 0; tick <= BLOCK_TICKS; tick++) {
        places[tick] = place_of(tick, camera, frames);
    }

    /* The tick after the block's last: its last pose, which is the next block's first. */
    if (frames == BLOCK_FRAMES) {
        places[BLOCK_TICKS].pose = BLOCK_FRAMES / 2;
        places[BLOCK_TICKS].pose_part = 0.0f;
    }
}

/* A scene's length in ticks, from PAL's frames: NTSC-U's own for nearly every scene, and never
 * past the last block's 96 ticks. */
static inline int length_in_ticks(int frames) {
    const int ticks = 2 * (6 * (frames / 2) / 5 + 1);
    const int room = (frames + BLOCK_FRAMES - 1) / BLOCK_FRAMES * BLOCK_TICKS;

    return ticks < room ? ticks : room;
}

#endif /* OPENRAC_LIB_SCENE_SPREAD_H */
