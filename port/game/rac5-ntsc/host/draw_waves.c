/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' surfaces that move in waves (a shield, a pool of energy). The game moves their
 * vertices and works out their normals; its vertex program takes the place in the texture from the
 * normal, as if the surface mirrored what is around it. Both functions write the vertices into the
 * display list one by one, so that they are written again here. Without a window the game's own
 * run. */
#include <math.h>
#include <string.h>

#include "draw.h"
#include "game_protos.h"

/* The originals (libraries.tsv). */
void func_L01_00EF4488__game(unsigned short count, gaddr indices, gaddr vertices, gaddr colours);
void func_L04_00EE08D8__game(unsigned short count, gaddr indices, gaddr vertices);

/* The game's vertex program for such a surface. */
#define PROGRAM_WAVES 22

/* A vertex of a surface: its colour, then its place and its normal, in one order or the other. */
enum {
    VERTEX_BYTES = 28,
    VERTEX_FIRST = 4,
    VERTEX_SECOND = 16
};

/* The normal at `address`, as the camera sees it. */
static void seen_normal(float out[3], gaddr address) {
    float normal[3];
    float turned[3];

    rac5_copy_floats(normal, address, 3);

    for (int r = 0; r < 3; ++r) {
        turned[r] = rac5_draw.world[0][r] * normal[0] + rac5_draw.world[1][r] * normal[1]
                    + rac5_draw.world[2][r] * normal[2];
    }

    for (int r = 0; r < 3; ++r) {
        out[r] = rac5_draw.view[0][r] * turned[0] + rac5_draw.view[1][r] * turned[1]
                 + rac5_draw.view[2][r] * turned[2];
    }
}

/* The vertex at `place` with the normal at `normal`; `colour` is times how far it is turned to the
 * camera. */
static rac5_particle_vertex wave_vertex(gaddr place, gaddr normal, const float colour[4]) {
    rac5_particle_vertex out;
    float seen[3];

    seen_normal(seen, normal);

    /* All of the colour from a quarter on. */
    const float facing = fminf(fmaxf(4.0f * seen[2], 0.0f), 1.0f);

    memset(&out, 0, sizeof(out));
    rac5_copy_floats(out.position, place, 3);
    out.position[3] = 1.0f;
    out.uv[0] = seen[0] + 1.0f;
    out.uv[1] = seen[1] + 1.0f;

    for (int c = 0; c < 4; ++c) {
        out.colour[c] = colour[c] * facing;
    }

    return out;
}

/* Draws the strip of the vertices that `indices` names; with `colours` a vertex has the number of
 * its colour, a row there, and its place last. */
static void draw_wave_strip(int count, gaddr indices, gaddr vertices, gaddr colours) {
    enum {
        /* Vertices of a piece, and those that two pieces share. */
        PIECE = 64,
        SHARED = 2
    };

    static const float full[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const gaddr place = colours != 0 ? VERTEX_SECOND : VERTEX_FIRST;
    const gaddr normal = colours != 0 ? VERTEX_FIRST : VERTEX_SECOND;
    const float offset[2] = {rac5_draw.uv[2], rac5_draw.uv[3]};
    rac5_particle_vertex strip[PIECE];

    /* The vertex program leaves out the texture's offset. */
    rac5_draw.uv[2] = rac5_draw.uv[3] = 0.0f;

    for (int first = 0; first + SHARED < count; first += PIECE - SHARED) {
        const int piece = count - first < PIECE ? count - first : PIECE;

        for (int i = 0; i < piece; ++i) {
            const gaddr vertex =
                vertices + GREF(uint16_t, indices + (gaddr)(first + i) * 2) * (gaddr)VERTEX_BYTES;
            const uint32_t word = GREF(uint32_t, vertex);
            float colour[4];

            if (colours != 0) {
                rac5_copy_floats(colour, colours + word * (gaddr)sizeof(colour), 4);
            } else {
                rac5_unpack_colour(colour, word, 1.0f);
            }

            strip[i] = wave_vertex(vertex + place, vertex + normal, colour);
        }

        rac5_draw.particle_data = indices;
        rac5_draw.particle_part = (uint32_t)first;
        rac5_draw_particles(
            strip, piece, RAC5_STRIP, full, RAC5_SMOOTH | RAC5_TEXTURED | RAC5_BLENDED
        );
    }

    rac5_draw.particle_data = 0;
    rac5_draw.uv[2] = offset[0];
    rac5_draw.uv[3] = offset[1];
}

/* QueueIndexedVertexStrip (LEVEL_01:0x1A9108): a strip whose vertices have their colours in a
 * table. */
void func_L01_00EF4488(unsigned short count, gaddr indices, gaddr vertices, gaddr colours) {
    if (rac5_draw_native()) {
        func_L01_00DED088(PROGRAM_WAVES);

        if (vertices != 0) {
            draw_wave_strip(count, indices, vertices, colours);
        }

        return;
    }

    func_L01_00EF4488__game(count, indices, vertices, colours);
}

/* QueueColoredVertexStrip (LEVEL_04:0x1B1558): one whose vertices have their own. */
void func_L04_00EE08D8(unsigned short count, gaddr indices, gaddr vertices) {
    if (rac5_draw_native()) {
        func_L01_00DED088(PROGRAM_WAVES);

        if (vertices != 0) {
            draw_wave_strip(count, indices, vertices, 0);
        }

        return;
    }

    func_L04_00EE08D8__game(count, indices, vertices);
}
