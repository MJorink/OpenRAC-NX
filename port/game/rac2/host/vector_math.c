/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The game's small vector and matrix functions, VU0 macro mode on the console: a tenth of the
 * Switch's game thread where many mobys and particles move, one float at a time in the
 * decompilation's C. openrac/ps2vectors.h computes them four lanes at a time, the same bits; what it
 * leaves (operands near the top of the range) is the game's C's (libraries.tsv, port = wrap).
 *
 * Each also leaves the game stack below its caller as the game's C does, its locals' last values in
 * their places: without them Aranos' recorded route goes another way from tick 10710 on.
 */
#define OPENRAC_PS2_FLOAT_INLINE
#include "openrac/ps2vectors.h"

#include "game_protos.h"

/* dst = a + b, a's w. */
void func_00282CC0(gaddr dst, gaddr a, gaddr b) {
    if (!openrac_ps2_vector_sum(G(dst), G(a), G(b))) func_00282CC0__game(dst, a, b);
}

/* dst = a * s, a's w. */
void func_00282D30(gaddr dst, gaddr a, float s) {
    if (!openrac_ps2_vector_scaled(G(dst), G(a), s)) func_00282D30__game(dst, a, s);
}

/* Leaves `size` bytes where the game's C has its frame. */
static inline void leave(const void* locals, uint32_t size) {
    GFRAME(frame, size);
    memcpy(GFRAMEP(frame), locals, size);
}

/* dst = v through m, as a direction. */
void func_00283098(gaddr dst, gaddr v, gaddr m) {
    if (!openrac_ps2_direction_turned(G(dst), G(v), G(m))) {
        func_00283098__game(dst, v, m);
        return;
    }
    leave(G(dst), 16);
}

/* dst = v through m. */
void func_002830C0(gaddr dst, gaddr v, gaddr m) {
    if (!openrac_ps2_vectors_turned(G(dst), G(v), 1, G(m))) {
        func_002830C0__game(dst, v, m);
        return;
    }
    leave(G(dst), 16);
}

/* The frame of the two functions below: each local in a 16-byte slot (OPENRAC_FRAME_ALIGN). */
typedef struct {
    float angle, unused[3];
    float constants[7], unused_too;
    openrac_ps2_angle_steps steps;
    float unused_last[2];
} angles_frame;
_Static_assert(sizeof(angles_frame) == 176, "the frame of func_002833F0");

/* 0 when the game's C has to do it. */
static int angles_rotation(float* out, const float* angles) {
    static const uint32_t constants[7] = {0x3FC90FDAu, 0x40490FDAu, 0xC0490FDAu, 0xBE2AAAA4u,
                                          0x3C08873Eu, 0xB94FB21Du, 0x362E9C14u};
    const float last = angles[2];
    GFRAME(frame, sizeof(angles_frame));
    angles_frame* locals = GFRAMEP(frame);
    if (!openrac_ps2_angles_rotation(out, angles, &locals->steps)) return 0;
    locals->angle = last;
    memcpy(locals->constants, constants, sizeof constants);
    return 1;
}

/* dst = the rows of the turn by three angles (3 rows). */
void func_002833F0(gaddr dst, gaddr angles) {
    if (!angles_rotation(G(dst), G(angles))) func_002833F0__game(dst, angles);
}

/* The same with a fourth row, (0, 0, 0, 1). */
void func_00283410(gaddr dst, gaddr angles) {
    static const float last[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float* out = G(dst);
    if (!angles_rotation(out, G(angles))) {
        func_00283410__game(dst, angles);
        return;
    }
    memcpy(out + 12, last, sizeof last);
}

/* dst = b's rows through a (3 rows each). */
void func_00283738(gaddr dst, gaddr a, gaddr b) {
    if (!openrac_ps2_rotation_product(G(dst), G(a), G(b))) {
        func_00283738__game(dst, a, b);
        return;
    }
    leave(G(dst), 48);
}

/* dst = b's rows through a (4 rows each). */
void func_00283788(gaddr dst, gaddr a, gaddr b) {
    struct { float a[16], b_row[4], row[4]; } locals;
    float* out = G(dst);
    memcpy(locals.a, G(a), sizeof locals.a);
    memcpy(locals.b_row, (const float*)G(b) + 12, sizeof locals.b_row);
    if (!openrac_ps2_vectors_turned(out, G(b), 4, G(a))) {
        func_00283788__game(dst, a, b);
        return;
    }
    memcpy(locals.row, out + 12, sizeof locals.row);
    leave(&locals, sizeof locals);
}
