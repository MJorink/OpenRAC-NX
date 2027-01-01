/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Size Matters draws its meshes with. The game has one small graphics library that every drawing
 * function goes through: matrices, lights, a material, a vertex program. draw_state.c listens to it and keeps
 * the state here; draw_meshes.c, draw_particles.c, draw_projected.c and draw_waves.c take the
 * meshes where the game draws them, draw_2d.c the text, the pictures and the rectangles;
 * mesh_strips.cpp makes a frame of them for the window (openrac/frame.h). Nothing here reads the
 * lists that the game writes for the console's graphics chip.
 *
 * The executable's functions have their own names, a level's have the name of the first level that has them, mostly
 * LEVEL_01. The other levels have the same ones at other addresses, and run the same C. */
#ifndef OPENRAC_RAC5_DRAW_H
#define OPENRAC_RAC5_DRAW_H

#include <rac5_version.h>
#include <stdint.h>

#include "openrac/guest.h"
#include "openrac/material.h"
#include "openrac/ui_item.h"

#ifdef __cplusplus
extern "C" {
#endif

/* LEVEL_01's data in the level that is loaded: at the USA release's `offset` of its module, a number,
 * or at a `place` that this release has (RAC5_AT). */
#define RAC5_LEVEL_DATA(offset) RAC5_LEVEL_DATA_AT(RAC5_AT(01, offset))
#define RAC5_LEVEL_DATA_AT(place) OPENRAC_LDATA(1, RAC5_BASE_01 + (place))

/* The game's vertex programs that draw meshes, by its own numbers (PS2_MICROCODE), as families: which form
 * the mesh's data has. */
enum {
    RAC5_MESH_NONE = -1, /* no mesh: 2D, particles, or a program not known here */
    RAC5_MESH_STATIC,    /* the level and its fixed parts */
    RAC5_MESH_SKINNED,   /* characters */
    RAC5_MESH_SHRUB,     /* small plants */
    RAC5_MESH_TIE        /* props, crates and light models */
};

#define RAC5_BONES 6

/* The rows of rac5_draw_state::light. A static mesh has a point light, its colour and a tint where the others
 * have their second and third lights and the ambient colour. */
enum {
    RAC5_LIGHT_DIRECTIONS = 0, /* three rows: the x of each light, the y, the z */
    RAC5_LIGHT_COLOURS = 3,    /* three rows */
    RAC5_LIGHT_AMBIENT = 6,
    RAC5_LIGHT_POINT = 4,        /* its place and falloff */
    RAC5_LIGHT_POINT_COLOUR = 5, /* its colour, and the scale of the mesh's positions */
    RAC5_LIGHT_ROWS = 7
};

typedef struct rac5_bone {
    float matrix[4][4];
    float inverse_scale[4];
} rac5_bone;

/* What the next mesh is drawn with. Matrices are four columns. */
typedef struct rac5_draw_state {
    int mesh;         /* RAC5_MESH_* */
    int one_bone;     /* skinned: a vertex follows one bone */
    int projected;    /* the mesh is drawn again, with a texture projected on it */
    gaddr target;     /* the picture that is drawn to: the game's description of it */
    int target_width; /* its width in pixels */

    float world[4][4];
    float view[4][4];
    float projection[4][4];
    float screen[4][4];  /* onto the chip's coordinates: from the projection, or from 2D pixels */
    float texture[4][4]; /* from the mesh to the texture that is projected on it */
    float normal_scale[4];
    float uv[4]; /* scale, then offset */
    float light[RAC5_LIGHT_ROWS][4];
    float added[4];
    float tint[4];
    rac5_bone bones[RAC5_BONES];

    /* The part of the colour that fog leaves, in 255ths: `base` plus `slope` over the depth. */
    float fog_base;
    float fog_slope;
    uint32_t fog_colour;

    /* The blend's words are the game's own (rac5_draw_material); a picture without pixels is one that the game
     * drew itself. */
    uint64_t blend;
    int alpha_test; /* on */
    int alpha_reference;
    int alpha_compare;
    int depth_test; /* on */
    int depth_compare;
    int depth_write;
    int clamp_u;
    int clamp_v;
    int clipped;   /* 2D is cut to `clip` */
    float clip[4]; /* left, top, right, bottom, in pixels */
    openrac_game_ui_image image;
    gaddr drawn;         /* that picture's description, else 0 */
    uint32_t silhouette; /* the one colour of a body that is drawn for its shadow */
    int glows;
    gaddr copied; /* the picture that has a copy of the frame, else 0 */

    int sending_data; /* what the list takes now is a texture or a program, not a mesh */

    /* What the next particles are known again by in the next picture, so that they move from one to
     * the other: where their data is and which part of it they are... */
    gaddr particle_data; /* 0: they stay where they are until then */
    uint32_t particle_part;
    /* ...or, for those of a batch, the batch's record, its state, how many vertices each particle
     * has (0: not known here), and which vertex of the batch comes next. */
    gaddr batch; /* 0: they are of none */
    uint32_t batch_state;
    int batch_corners;
    int batch_first;
} rac5_draw_state;

/* The state, as the game has set it so far. */
extern rac5_draw_state rac5_draw;

/* Nonzero when the window takes meshes: they are drawn from the game's data, not by its own lists. */
int rac5_draw_native(void);

/* The material that the state makes, for a mesh that is `textured` and `blended`. */
openrac_material rac5_draw_material(const rac5_draw_state* state, int textured, int blended);

/* The number at `address` in the game's memory, and `count` of them, as the host can count with them. The console
 * has ordinary numbers where the host has its infinities and what is no number, and the game gets the largest of
 * them where it divides by zero: they become the host's largest. */
float rac5_float(gaddr address);
void rac5_copy_floats(float* out, gaddr from, int count);

/* Copies `count` rows of four numbers from the game, as rac5_copy_floats does. */
void rac5_copy_rows(float (*out)[4], gaddr from, int count);

/* Puts four numbers into a row. */
void rac5_set_row(float out[4], float x, float y, float z, float w);

/* The four numbers of colour `word`, its lowest byte first, each times `scale`. */
void rac5_unpack_colour(float out[4], uint32_t word, float scale);

/* Forgets everything of the loaded module, when the game has given its memory back. Called between
 * two frames. What the window already has, a picture and its camera, stays. */
void rac5_draw_module_left(void);

/* What a function that draws by itself sets in place of the game's library. */
void rac5_take_lights(gaddr block);
void rac5_take_prepared_matrix(gaddr packet);

/* The width and the height of the picture that the player sees, in pixels. The pictures that the game draws for its
 * own use (shadows, glow) are smaller. */
#define RAC5_SCREEN_WIDTH 512
#define RAC5_SCREEN_HEIGHT 416

/* mesh_strips.cpp */

/* Draws the block of geometry at `data`, `bytes` long, with the state as it is. */
void rac5_draw_mesh(gaddr data, uint32_t bytes);

/* A vertex of a particle, as the game keeps it. */
typedef struct rac5_particle_vertex {
    float uv[4];
    float colour[4]; /* 0 to 255, 0x80 the full colour */
    float position[4];
} rac5_particle_vertex;

/* How the vertices of a batch of particles make triangles. */
enum {
    RAC5_TRIANGLES,
    RAC5_STRIP,
    RAC5_FAN,
    RAC5_SPRITES /* every two are the corners of an upright rectangle, in 2D pixels only */
};

/* How a batch is drawn, a bit each. */
enum {
    RAC5_SMOOTH = 1, /* without it a triangle has the colour of its last vertex */
    RAC5_TEXTURED = 2,
    RAC5_BLENDED = 4,
    RAC5_FOGGED = 8 /* by the depth of each vertex */
};

/* Draws `count` particle vertices with the state's world matrix, texture coordinates and material, each colour
 * times `colour`. `how`: RAC5_SMOOTH and the bits after it. */
void rac5_draw_particles(
    const rac5_particle_vertex* vertices, int count, int shape, const float colour[4], unsigned how
);

/* Whether the frame has a view with the state's camera in the part of the picture that matrix
 * `screen` fills. */
int rac5_draw_in_view(float screen[4][4]);

/* Draws a quad of the 2D layer: over the meshes drawn so far, or under all of them when it is `behind`. */
void rac5_draw_item(const openrac_game_ui_item* item, int behind);

/* Makes the depth in the rectangle `rect` (left, top, right, bottom, in 2D pixels) `depth`, of the
 * chip's 24 bits, for what is drawn over the world. */
void rac5_draw_depth(const float rect[4], uint32_t depth);

/* Fills the whole picture with `colour`, by `blend` (OPENRAC_BLEND_*), over what is drawn so far.
 * */
void rac5_draw_fill(uint32_t colour, int blend);

/* The port picture that has the frame as it was when the game copied it (rac5_draw_copy_frame). */
#define RAC5_FRAME_COPY 0x434F5059u

/* Takes that picture: the frame as it is drawn so far. */
void rac5_draw_copy_frame(void);

/* Makes port picture `picture` the last frame (openrac_frame_previous) for what is drawn after it.
 * */
void rac5_draw_previous(uint32_t picture, uint32_t run);

/* Draws a strip of the port picture `picture` with the state's material: positions in 2D pixels,
 * texture coordinates from 0 to 1. */
void rac5_draw_picture_strip(const rac5_particle_vertex* vertices, int count, uint32_t picture);

/* Adds the glow of what was drawn with rac5_draw_state::glows to the frame, or of everything when
 * `whole`. */
void rac5_draw_glow(int whole);

/* Hands the frame to the window: the game has drawn everything. */
void rac5_draw_frame_done(void);

/* Forgets what was drawn since the last frame: the game starts its frame again. */
void rac5_draw_frame_dropped(void);

/* Forgets the meshes that were read and what was drawn since the last frame. */
void rac5_draw_forget_meshes(void);

/* The camera of the last frame handed over. 0 when there was none. */
int rac5_draw_camera(float view[4][4], float projection[4][4]);

/* Whether that camera cut to another shot from the frame before. */
int rac5_draw_new_shot(void);

/* shadows.cpp */

/* The game draws to the picture `target` next. A shadow that was there is gone. */
void rac5_shadow_begin(gaddr target);

/* The four copies of itself, `pixels` to each side, that the game puts over a shadow's picture. */
void rac5_shadow_spread(gaddr target, int pixels);

/* The shadow in the picture `target`, as a texture. 0 when there is none. */
int rac5_shadow_image(gaddr target, openrac_game_ui_image* image);

/* The frame is handed over: the pictures of its shadows are not changed any more. */
void rac5_shadow_frame_done(void);

/* frame_mix.c */

/* Mixes what is seen of the frame before into this one, as the last thing that is drawn. */
void rac5_mix_frame(void);

/* draw_film.c */

/* Starts the frame with the film's picture, when one was decoded since the last frame: 1 then, 0 without. */
int rac5_film_begin(void);

/* Puts a quad of the 2D layer where it is seen over a film. */
void rac5_film_place(openrac_game_ui_item* item);

/* Darkens the frame as much as the game does. */
void rac5_film_end(void);

/* Forgets the picture that waits for the next frame, and how bright films are shown. */
void rac5_film_forget(void);

/* draw_2d.c */

/* Draws `count` particle vertices that are in 2D pixels, their texture coordinates in texels, as
 * quads of the 2D layer. Not for RAC5_SPRITES. */
void rac5_draw_flat_items(const rac5_particle_vertex* vertices, int count, int shape, unsigned how);

/* draw_projected.c */

/* The same vertices. Those that the game itself has projected from the world, with their depth,
 * are put back there; the others are quads of the 2D layer. */
void rac5_draw_flat_particles(
    const rac5_particle_vertex* vertices, int count, int shape, unsigned how
);

/* projection.c */

/* The way from the world to the chip's picture, and back. */
typedef struct rac5_projection {
    float screen[4][4]; /* from the camera's cube onto the chip's coordinates */
    double forth[4][4]; /* from the world onto the chip's coordinates, before the division */
    double back[4][4];  /* the way back */
} rac5_projection;

/* Takes the way that the game's meshes go now. 0 when there is none back. */
int rac5_take_projection(rac5_projection* out);

/* Puts the point `world` onto the chip's picture: across, down, and its depth. 0 when it is behind
 * the camera. */
int rac5_project(const rac5_projection* projection, const float world[3], float chip[3]);

/* Puts the point `chip` of the chip's picture back into the world. 0 when its depth is not one
 * that the camera sees. */
int rac5_unproject(const rac5_projection* projection, const float chip[3], float world[3]);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_RAC5_DRAW_H */
