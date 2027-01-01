/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Size Matters draws in the world with four corners: textured quads (the blob under an enemy,
 * the planet of a flight), and the particles whose corners it has projected itself (fire, smoke,
 * shots). */
#include <math.h>
#include <string.h>

#include "draw.h"
#include "game_protos.h"

/* The originals (libraries.tsv). */
void game_UTIL_Draw3DTexturedQuad__FP4VEC3P4VEC2T0T1T0T1T0T1Ui__game(
    gaddr place0,
    gaddr texel0,
    gaddr place1,
    gaddr texel1,
    gaddr place3,
    gaddr texel3,
    gaddr place2,
    gaddr texel2,
    unsigned int colour
);
void func_L01_00DED9B0__game(
    gaddr place0,
    gaddr texel0,
    gaddr place1,
    gaddr texel1,
    gaddr place3,
    gaddr texel3,
    gaddr place2,
    gaddr texel2,
    unsigned int colour
);
void func_L01_00DCAF00__game(gaddr centre, gaddr direction, int texture, float size);

/* The chip's coordinates of the picture's top left: its middle is at 2048, 2048. */
#define ORIGIN_X (2048.0f - RAC5_SCREEN_WIDTH / 2.0f)
#define ORIGIN_Y (2048.0f - RAC5_SCREEN_HEIGHT / 2.0f)

/* The vertices of a rectangle as a strip. */
enum {
    CORNERS = 4
};

/* What is added to the place of a quad's corners on the chip's picture: how far a mark on the
 * ground is drawn before the ground. */
static float quad_lift[3];

/* Draws vertices that are in the world as they are, their texture coordinates 0 to 1. */
static void draw_in_world(
    const rac5_projection* projection,
    const rac5_particle_vertex* vertices,
    int count,
    int shape,
    unsigned how
) {
    static const float full[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const rac5_draw_state before = rac5_draw;

    memset(rac5_draw.world, 0, sizeof(rac5_draw.world));

    for (int i = 0; i < 4; ++i) {
        rac5_draw.world[i][i] = 1.0f;
    }

    rac5_set_row(rac5_draw.uv, 1.0f, 1.0f, 0.0f, 0.0f);
    memcpy(rac5_draw.screen, projection->screen, sizeof(rac5_draw.screen));
    rac5_draw_particles(vertices, count, shape, full, how);
    rac5_draw = before;
}

/* ---- Particles in 2D pixels ---- */

/* Puts vertex `from`, which is in 2D pixels and texels, into the world. 0 when it has no place
 * there. */
static int vertex_in_world(
    rac5_particle_vertex* out, const rac5_projection* projection, const rac5_particle_vertex* from
) {
    float (*m)[4] = rac5_draw.screen;
    float chip[3];

    for (int r = 0; r < 3; ++r) {
        chip[r] = m[0][r] * from->position[0] + m[1][r] * from->position[1]
                  + m[2][r] * from->position[2] + m[3][r];
    }

    *out = *from;
    out->position[3] = 1.0f;

    if (rac5_draw.image.width != 0) {
        out->uv[0] /= (float)rac5_draw.image.width;
        out->uv[1] /= (float)rac5_draw.image.height;
    }

    return rac5_unproject(projection, chip, out->position);
}

/* Draws the rectangle between two vertices. The second one has its colour and its depth. */
static void draw_sprite(const rac5_particle_vertex corners[2], unsigned how) {
    rac5_particle_vertex strip[CORNERS];

    for (int i = 0; i < CORNERS; ++i) {
        const rac5_particle_vertex* across = &corners[i & 1];
        const rac5_particle_vertex* down = &corners[i >> 1];

        strip[i] = corners[1];
        strip[i].position[0] = across->position[0];
        strip[i].uv[0] = across->uv[0];
        strip[i].position[1] = down->position[1];
        strip[i].uv[1] = down->uv[1];
    }

    rac5_draw_flat_particles(strip, CORNERS, RAC5_STRIP, how);
}

void rac5_draw_flat_particles(
    const rac5_particle_vertex* vertices, int count, int shape, unsigned how
) {
    /* The game sends no more at a time (draw_particles.c). */
    enum {
        MOST = 40
    };

    rac5_projection projection;
    rac5_particle_vertex placed[MOST];

    if (shape == RAC5_SPRITES) {
        const int first = rac5_draw.batch_first;

        rac5_draw.batch_corners = CORNERS;

        for (int i = 0; i + 1 < count; i += 2) {
            rac5_draw.batch_first = (first + i) / 2 * CORNERS;
            draw_sprite(&vertices[i], how);
        }

        rac5_draw.batch_corners = 0;

        return;
    }

    /* What has no depth to test, and what the frame has no camera for, is of the 2D layer. */
    int in_world = count <= MOST && rac5_draw.depth_test && rac5_take_projection(&projection)
                   && rac5_draw_in_view(projection.screen);

    for (int i = 0; in_world && i < count; ++i) {
        in_world = vertex_in_world(&placed[i], &projection, &vertices[i]);
    }

    if (in_world) {
        draw_in_world(&projection, placed, count, shape, how);
    } else {
        rac5_draw_flat_items(vertices, count, shape, how);
    }
}

/* ---- Textured quads ---- */

/* Moves the point `world` by quad_lift on the chip's picture, as far as the camera sees. */
static void lift(const rac5_projection* projection, float world[3]) {
    const float nearest = projection->screen[3][2] + fabsf(projection->screen[2][2]);
    float chip[3];

    if (!rac5_project(projection, world, chip)) {
        return;
    }

    for (int r = 0; r < 3; ++r) {
        chip[r] += quad_lift[r];
    }

    chip[2] = fminf(chip[2], nearest);
    (void)rac5_unproject(projection, chip, world);
}

/* UTIL_Draw3DTexturedQuad: four corners in the order of a strip. */
static void draw_quad(const gaddr places[4], const gaddr texels[4], uint32_t colour) {
    float (*m)[4] = rac5_draw.world;
    rac5_particle_vertex corners[4];
    rac5_projection projection;

    const openrac_game_ui_image texture = rac5_draw.image;

    /* A picture without pixels is one that the game drew itself: the shadow of an enemy. */
    if ((texture.pixels == 0 && !rac5_shadow_image(rac5_draw.drawn, &rac5_draw.image))
        || !rac5_take_projection(&projection)) {
        return;
    }

    memset(corners, 0, sizeof(corners));

    for (int i = 0; i < 4; ++i) {
        const float x = rac5_float(places[i]);
        const float y = rac5_float(places[i] + 4);
        const float z = rac5_float(places[i] + 8);

        for (int r = 0; r < 3; ++r) {
            corners[i].position[r] = m[0][r] * x + m[1][r] * y + m[2][r] * z + m[3][r];
        }

        lift(&projection, corners[i].position);
        corners[i].position[3] = 1.0f;
        corners[i].uv[0] = rac5_float(texels[i]);
        corners[i].uv[1] = rac5_float(texels[i] + 4);
        /* The colour's alpha is 0xFF for the whole, the chip's 0x80. */
        rac5_unpack_colour(
            corners[i].colour, (colour >> 1 & 0x7F000000u) | (colour & 0xFFFFFFu), 1.0f
        );
    }

    /* The game gives no more of it than its picture. */
    rac5_draw.particle_data = texture.pixels != 0 ? texture.pixels : rac5_draw.drawn;
    rac5_draw.particle_part = 0;
    draw_in_world(
        &projection,
        corners,
        4,
        RAC5_STRIP,
        RAC5_SMOOTH | RAC5_TEXTURED | RAC5_BLENDED | RAC5_FOGGED
    );
    rac5_draw.particle_data = 0;
    rac5_draw.image = texture;
}

/* Draws a quad in place of the game. `call` has the corners as the game's function is given them: place
 * and texel of the first, the second, the fourth and the third. `activate` selects the vertex
 * program. 0 when the game draws. */
static int replace_quad(int (*activate)(int program), const gaddr call[8], uint32_t colour) {
    enum {
        PROGRAM_QUAD = 3 /* for a textured quad in the world */
    };

    if (!rac5_draw_native()) {
        return 0;
    }

    const gaddr places[4] = {call[0], call[2], call[6], call[4]};
    const gaddr texels[4] = {call[1], call[3], call[7], call[5]};

    (void)activate(PROGRAM_QUAD);
    draw_quad(places, texels, colour);

    return 1;
}

void game_UTIL_Draw3DTexturedQuad__FP4VEC3P4VEC2T0T1T0T1T0T1Ui(
    gaddr place0,
    gaddr texel0,
    gaddr place1,
    gaddr texel1,
    gaddr place3,
    gaddr texel3,
    gaddr place2,
    gaddr texel2,
    unsigned int colour
) {
    if (replace_quad(
            game_SYSTEM_ActivateMicrocode__F13PS2_MICROCODE,
            (const gaddr[]){place0, texel0, place1, texel1, place3, texel3, place2, texel2},
            colour
        )) {
        return;
    }

    game_UTIL_Draw3DTexturedQuad__FP4VEC3P4VEC2T0T1T0T1T0T1Ui__game(
        place0, texel0, place1, texel1, place3, texel3, place2, texel2, colour
    );
}

/* The level's copy (LEVEL_01:0x0A2630). */
void func_L01_00DED9B0(
    gaddr place0,
    gaddr texel0,
    gaddr place1,
    gaddr texel1,
    gaddr place3,
    gaddr texel3,
    gaddr place2,
    gaddr texel2,
    unsigned int colour
) {
    if (replace_quad(
            func_L01_00DED088,
            (const gaddr[]){place0, texel0, place1, texel1, place3, texel3, place2, texel2},
            colour
        )) {
        return;
    }

    func_L01_00DED9B0__game(place0, texel0, place1, texel1, place3, texel3, place2, texel2, colour);
}

/* DrawGroundSprite (LEVEL_01:0x07FB80): a mark on the ground, a little before it. */
void func_L01_00DCAF00(gaddr centre, gaddr direction, int texture, float size) {
    memcpy(quad_lift, G(RAC5_LEVEL_DATA(0x001F61C0u)), sizeof(quad_lift));
    func_L01_00DCAF00__game(centre, direction, texture, size);
    memset(quad_lift, 0, sizeof(quad_lift));
}
