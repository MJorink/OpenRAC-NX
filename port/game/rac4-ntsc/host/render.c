/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the world handed to the native renderers (libraries.tsv), as Up Your Arsenal's
 * rac3-pal/host/render.c does it, whose twins these routines are. DrawFrame (level 0's 0x005AECE8)
 * runs as the game's: each pass of it says here what the window draws in its place (the sky,
 * terrain, ties, shrubs, mobys, particles and strips). No list is sent, so the recorder's order is the
 * order of the calls and nothing is anchored.
 *
 * The main program's addresses serve every program (OPENRAC_DATA); a routine that only the levels
 * have is named by level 0's.
 */
#include "render.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../../common/lib/strip_state.h"
#include "../../common/lib/ui_state.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "textures.h"
#include "views.h"

/* The view block (its rows at +0x160, the eye at +0x140) and the view context (+0xB0 and +0xB4 the
 * tangents of half the view), camera_build_view_matrices (0x00446E90). */
#define VIEW_BLOCK 0x00229A80u
#define VIEW_CONTEXT 0x00237240u
/* MobyProc's inputs: its cap on a draw distance and the occlusion mask. */
#define MOBY_CAP 0x00221434u
#define OCCLUSION 0x0023A880u
/* The moby table's first moby in use and its end. */
#define MOBY_TABLE 0x0022140Cu
#define MOBY_TABLE_END 0x00221410u
/* The sky: its header, and the matrix the shell drawn next takes (sky_rotate_shell, 0x004DEBA0). */
#define SKY_HEADER 0x00221CF0u
#define SKY_MATRIX 0x00323280u
/* The particles: the pool, its highest slot in use, and the table of their textures. */
#define PARTICLE_POOL 0x002214E0u
#define PARTICLE_HIGHEST 0x002214E8u
#define PARTICLE_TEXTURES 0x002702C0u

/* A moby's fields, as MobyProc (0x00470BF0) reads them. */
enum {
    MOBY_SIZE = 0x100,
    MOBY_MOST = 4096,
    MOBY_STATE = 0x20,
    MOBY_ALPHA = 0x23,
    MOBY_CELLS = 0x2E, /* the bits of its byte of the occlusion mask, and that byte's number */
    MOBY_DRAWN = 0x31,
    MOBY_DISTANCE = 0x32,
    MOBY_MODE = 0x34,
    MOBY_POSE = 0x55, /* 0x20: its joints are out of date */
    MOBY_JOINTS = 0x58,
    MODE_HIDDEN = 0x81,
    POSE_STALE = 0x20,
    STATE_END = -1
};

int rac4_in_world_quad;
int rac4_in_corner_quad;

/* The word at the main program's address `a`, in the loaded program. */
#define WORD(T, a) GREF(T, OPENRAC_DATA(a))

void func_0046EDD8(gaddr moby); /* moby_update_pose */

/* ---- The scenery ---- */

/* tfrag_draw (0x004E2ED0): the terrain, and the world's place in the frame, as the first of its
 * native passes after the sky. */
void func_004E2ED0(void) {
    openrac_game_draw(OPENRAC_DRAW_TERRAIN);
    openrac_frame_world(OPENRAC_DRAW_TERRAIN);
}

/* The tie pass (level 0's 0x006703A0). */
void func_L00_006703A0(void) {
    openrac_game_draw(OPENRAC_DRAW_TIES);
}

/* The shrub pass (level 0's 0x00666EF8). */
void func_L00_00666EF8(void) {
    openrac_game_draw(OPENRAC_DRAW_SHRUBS);
}

/* What the console's renderers needed after a frame, and at a level's load: the baked lights of
 * terrain, ties and shrubs, which the export carries, and the textures' places in the packets. */
void func_004E4000(gaddr terrain) {
    (void)terrain;
}

/* tfrag_patch_gif_tags. */
void func_004E2E30(void) {}

/* The ties' lights. */
void func_L00_00674160(void) {}

/* The ties' packets. */
void func_L00_006702E0(void) {}

/* The shrubs' lights. */
void func_L00_00668B80(gaddr shrubs) {
    (void)shrubs;
}

/* shrub_patch_gifs. */
void func_L00_00666DF0(void) {}

/* moby_patch_gifs. */
void func_0046CBD8(void) {}

/* ---- The sky ---- */

/* The sky's header, 0 when it is not in the game's memory. */
static gaddr sky_header(void) {
    const gaddr sky = WORD(gaddr, SKY_HEADER);

    return sky < openrac_guest_ram_size - 0x100u ? sky : 0;
}

/* sky_draw_shell (0x004DF098): the shell with the matrix made for it. The sky is the world's first
 * pass, so its camera is the world's. */
void func_004DF098(int shell) {
    const gaddr sky = sky_header();
    float m[16];

    /* Only the shells the sky has. */
    if (sky == 0 || shell < 0 || shell >= GREF(int16_t, sky + 6u)) {
        return;
    }

    openrac_game_world_view();
    memcpy(m, G(OPENRAC_DATA(SKY_MATRIX)), sizeof m);
    openrac_game_sky_shell(shell, m);
    openrac_game_draw(OPENRAC_DRAW_SKY);
}

/* The stars between the shells (0x004DF468): Ratchet & Clank's records and fields
 * (rac1/host/render_native.c, SkySpriteProc). */
void func_004DF468(void) {
    const gaddr sky = sky_header();

    openrac_game_draw(OPENRAC_DRAW_SKY);

    /* No sky, no stars. */
    if (sky == 0) {
        return;
    }

    const gaddr stars = GREF(gaddr, sky + 0x1Cu), textures = GREF(gaddr, sky + 0x10u);
    const uint32_t count = GREF(uint16_t, sky + 8u);

    /* Both tables must be in the game's memory; a star's texture is one of 128. */
    if (stars == 0 || stars > openrac_guest_ram_size - count * 0x20u || textures == 0
        || textures > openrac_guest_ram_size - 0x80u * 16u) {
        return;
    }

    /* Each star, but those with no texture. */
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* star = G(stars + i * 0x20u);

        /* A negative texture is none. */
        if ((int8_t)star[2] >= 0) {
            openrac_game_sky_sprite(star, GREF(uint64_t, textures + star[2] * 16u));
        }
    }
}

/* ---- The mobys ---- */

/* What a moby must pass to be drawn (MobyProc's tests), read once a list. */
typedef struct {
    float eye[3];
    float depth[3], across[3], up[3];
    float tan_x, tan_y, sec_x, sec_y;
    int cap;
    const uint8_t* cells;
} moby_tests;

/* A tangent of the view context, or `other` while the game has not set it. */
static float tangent(gaddr at, float other) {
    const float value = GREF(float, at);

    return value > 0.05f && value < 10.0f ? value : other;
}

/* Reads the tests as the game has them now, its view opened to the picture's sides and by the
 * player's Field of View while the fix fix_wide_moby_effects is on (rac3-pal/host/render.c). */
static moby_tests read_tests(void) {
    static const unsigned char* fix;
    const gaddr view = OPENRAC_DATA(VIEW_BLOCK), context = OPENRAC_DATA(VIEW_CONTEXT);
    const float* rows = (const float*)G(view);
    moby_tests t;

    /* Looked up once, read on every call. */
    if (!fix) {
        fix = openrac_game_fix("fix_wide_moby_effects");
    }

    memcpy(t.eye, G(view + 0x140u), sizeof t.eye);

    /* The view matrix's columns are the directions across, down and into the picture. */
    for (int i = 0; i < 3; ++i) {
        t.across[i] = rows[i * 4 + 0];
        t.up[i] = rows[i * 4 + 1];
        t.depth[i] = rows[i * 4 + 2];
    }

    const float opened = *fix ? rac4_view_opened() : 1.0f;

    t.tan_x = tangent(context + 0xB0u, 0.63f);
    t.tan_y = tangent(context + 0xB4u, t.tan_x * 0.756f) * opened;
    t.tan_x *= *fix ? rac4_view_wider() * opened : 1.0f;
    t.sec_x = sqrtf(1.0f + t.tan_x * t.tan_x);
    t.sec_y = sqrtf(1.0f + t.tan_y * t.tan_y);
    t.cap = WORD(int, MOBY_CAP);
    t.cells = G(OPENRAC_DATA(OCCLUSION));

    return t;
}

/* The sum of the products of `a` and `b`. */
static float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* Whether MobyProc draws the moby at `b`: seen from the camera's cell, not hidden, not clear, near
 * enough and in view. It is game logic too: the loop that updates mobys leaves out the pose of one
 * not drawn, and what aims leaves the moby out. */
static int passes(const moby_tests* t, const uint8_t* b) {
    float sphere[4], away[3];
    int16_t distance;
    uint16_t mode;

    memcpy(&mode, b + MOBY_MODE, sizeof mode);

    /* Its cell, its mode and its alpha. */
    if ((b[MOBY_CELLS] & t->cells[b[MOBY_CELLS + 1] & 0x7F]) == 0 || (mode & MODE_HIDDEN) != 0
        || b[MOBY_ALPHA] < 8) {
        return 0;
    }

    memcpy(sphere, b, sizeof sphere);
    memcpy(&distance, b + MOBY_DISTANCE, sizeof distance);

    /* From the eye, in world units. */
    for (int i = 0; i < 3; ++i) {
        away[i] = sphere[i] / 1024.0f - t->eye[i];
    }

    const float radius = sphere[3] / 1024.0f, z = dot(away, t->depth);
    const int limit = distance > t->cap ? t->cap : distance;

    return z <= (float)limit && z + radius > 32.0f / 1024.0f
           && fabsf(dot(away, t->across)) - radius * t->sec_x <= t->tan_x * z
           && fabsf(dot(away, t->up)) - radius * t->sec_y <= t->tan_y * z;
}

/* Whether a moby whose mode is `b`'s has joints the game has not made since it moved on: they are
 * made for the window, which draws further than the game (its draw distance setting). */
static int needs_pose(const uint8_t* b) {
    uint32_t joints;
    uint16_t mode;

    memcpy(&joints, b + MOBY_JOINTS, sizeof joints);
    memcpy(&mode, b + MOBY_MODE, sizeof mode);

    return joints != 0 && (b[MOBY_POSE] & POSE_STALE) != 0 && (mode & MODE_HIDDEN) == 0
           && b[MOBY_ALPHA] >= 8;
}

/* The moby whose copy is at `copy`. A preview (level 0's 0x005AE498 and 0x005ADE50) draws copies of its
 * mobys, made on the stack and gone by the frame's end, when the window reads them: the moby itself has
 * the same joints. */
static gaddr original(gaddr copy) {
    const gaddr first = WORD(gaddr, MOBY_TABLE), end = WORD(gaddr, MOBY_TABLE_END);

    /* One of the table's own, or no table yet. */
    if (first == 0 || end <= first || end > openrac_guest_ram_size
        || (copy >= first && copy < end)) {
        return copy;
    }

    /* The joints' buffer is each moby's own. */
    const gaddr joints = GREF(gaddr, copy + MOBY_JOINTS);

    for (gaddr m = first; joints != 0 && m + MOBY_SIZE <= end; m += MOBY_SIZE) {
        if ((int8_t)GREF(uint8_t, m + MOBY_STATE) >= 0 && GREF(gaddr, m + MOBY_JOINTS) == joints) {
            return m;
        }
    }

    return copy;
}

/* Hands the window the `count` mobys of a list of its own. */
static void hand_list(gaddr list, int count) {
    /* Copies are handed as the mobys they are of. */
    if (count > 0 && original(list) != list) {
        for (int i = 0; i < count; ++i) {
            openrac_frame_mobys(original(list + (gaddr)i * MOBY_SIZE), 1);
        }

        return;
    }

    openrac_frame_mobys(list, count);
}

/* What asked for the frame's glow (screen.c), a bit each. */
#define GLOW_FLAGS 0x002209B8u
#define GLOW_BY_MOBY 8u
/* A moby whose textures' alpha is what glows, not how clear it is. */
#define MOBY_LIGHTS 0x36u
#define LIGHTS_GLOW 8u

/* Set in the flags for every view of the screen but the first: a moby that an earlier one drew stays
 * marked. A player's sights find what is marked alone, so his own view must count whichever is last. */
#define KEEP_MARKS 2

/* MobyProc (0x00470BF0, hand-written; rac3 func_003CB798): `count` mobys from `list`, or, for -1, all
 * of the world's up to the table's end. Marks each as drawn or not, as the console does, and hands
 * them to the window. `packets`, where its jobs would have gone, comes back a row on, as from a pass
 * with none: its caller takes that row off again. */
int func_00470BF0(int first, int packets, int count, int flags) {
    const gaddr list = (gaddr)first;

    static gaddr hidden[MOBY_MOST];
    const moby_tests tests = read_tests();
    int hides = 0;

    /* Each moby in play, up to the end's mark. */
    for (int i = 0; i < MOBY_MOST && (count < 0 || i < count); ++i) {
        const gaddr m = list + (gaddr)i * MOBY_SIZE;

        /* A list outside the game's memory has no mobys. */
        if (list == 0 || m > openrac_guest_ram_size - MOBY_SIZE) {
            break;
        }

        uint8_t* b = G(m);
        const int state = (int8_t)b[MOBY_STATE];

        /* The table's end. */
        if (state == STATE_END) {
            break;
        }

        /* Freed: its mark stays as it was. */
        if (state < 0) {
            continue;
        }

        const int drawn = passes(&tests, b);

        /* As the console's: set by every view, cleared by the first alone. */
        if (drawn) {
            b[MOBY_DRAWN] = 1;
        } else if ((flags & KEEP_MARKS) == 0) {
            b[MOBY_DRAWN] = 0;
        }

        /* Its lights glow, and with them all that does this frame. */
        if (drawn && (GREF(uint16_t, m + MOBY_LIGHTS) & LIGHTS_GLOW) != 0) {
            WORD(uint32_t, GLOW_FLAGS) |= GLOW_BY_MOBY;
        }

        /* What the world's pass hides stays hidden, though shown again by the frame's end. */
        if (count < 0 && (GREF(uint16_t, m + MOBY_MODE) & MODE_HIDDEN) != 0) {
            hidden[hides++] = m;
        }

        /* Its joints, as the game makes them for one it draws. */
        if (needs_pose(b)) {
            func_0046EDD8(m);
        }
    }

    /* The world's own pass. */
    if (count < 0) {
        openrac_frame_world_hidden(hidden, hides);
        openrac_frame_world_mobys();
    }

    openrac_game_draw(OPENRAC_DRAW_MOBYS);
    hand_list(list, count);

    return packets + 16;
}

/* moby_draw_finish (0x0046D340): the mobys' textures, shadow volumes and palettes sent. The window
 * has the first and last from the export, and casts each moby's shadow itself. */
void func_0046D340(void) {}

/* ---- The particles ---- */

/* PartProc (0x00490C50, hand-written; rac3 func_003CD3D8): each live record of the pool, 64 bytes
 * each, to the window. */
void func_00490C50(void) {
    const gaddr pool = WORD(gaddr, PARTICLE_POOL), textures = OPENRAC_DATA(PARTICLE_TEXTURES);
    const int highest = WORD(int, PARTICLE_HIGHEST);

    /* No pool yet, or one outside the game's memory. */
    if (pool == 0 || pool > openrac_guest_ram_size - 2048u * 0x40u) {
        return;
    }

    /* Each slot up to the highest in use. */
    for (int i = 0; i <= highest && i < 2048; ++i) {
        const gaddr at = pool + (gaddr)i * 0x40u;
        const uint8_t* r = G(at);

        /* A free slot. */
        if ((r[1] & 0x80) != 0) {
            continue;
        }

        /* Its texture: the palette's place in the low word, the pixels' and the side in the high. */
        const uint32_t palette = GREF(uint32_t, textures + r[2] * 8u);
        const uint32_t pixels = GREF(uint32_t, textures + r[2] * 8u + 4u);

        openrac_game_particle(
            r,
            pixels >> 4,
            palette >> 4,
            (int)(pixels & 0xFu),
            0x80000000u | ((at >> 6) & 0x7FFFFu) << 8 | r[0]
        );
    }
}

/* ---- The strips ---- */

/* Where the game's list goes on. */
#define LIST_CURSOR 0x00221E20u

void func_0044AD28__game(void);

/* The strip program's setup (0x0044AD28): it runs, and the view it sent is taken, which the program
 * fogs and cuts with. */
void func_0044AD28(void) {
    const gaddr before = WORD(gaddr, LIST_CURSOR);

    func_0044AD28__game();
    openrac_ui_state_sent(before, WORD(gaddr, LIST_CURSOR));
}

/* The strip routine (0x0044CC28; rac3 func_003D3A24, rac2 func_00281810): beams, bands of spheres,
 * flames. Drawn the game's way, its list goes nowhere. */
void func_0044CC28(int count, gaddr positions, gaddr colours, gaddr coordinates, int cut) {
    const openrac_strip strip =
        {.count = count,
         .positions = positions,
         .colours = colours,
         .coordinates = coordinates,
         .cut = cut & 1,
         .image = rac4_strip_image,
         .owner = ((uint64_t)rac4_draw_callback << 32) | rac4_draw_owner};

    (void)openrac_strip_draw(&strip);
}

/* The light a vehicle comes in with (vehicle_arrival, IDENTIFIED.tsv): a disc on its pad, then a
 * cylinder round it. The disc's settings make both solid (blend 4: the colour alone, whatever its
 * alpha). Here they are a light see-through field, as thin as the pad's own rings: a choice of the
 * port's. */
#define ARRIVAL_CLASS 0x276E
#define OWNER_CLASS 0xBCu
#define MOBY_VARS 0xACu
#define ARRIVAL_OPENS 3    /* the cylinder's foot rises, and the vehicle is there */
#define ARRIVAL_PART 0x08u /* how far a state is, 0 to 1 */
#define VEHICLES 0x00345CC0u
#define VEHICLE_COUNT 0x00220DA0u
#define VEHICLE_BYTES 0x340u
#define VEHICLES_MOST 64
#define VEHICLE_MOBY 0x2B0u
#define VEHICLE_LIGHT 0x330u /* its arrival's moby, until the light goes */
#define BLEND 0x42u
#define TESTS 0x47u
#define MARK_ONLY 0x6Au      /* blend 8: what follows only marks the glow */
#define FIELD_ADDED 0x68u    /* colour x a constant, added */
#define FIELD_TESTS 0x53001u /* colour alone: no alpha for the glow, no depth */
#define FIELD_LIGHT 0x10u    /* of 0x80, where the disc has it solid */

static int of_an_arrival(void) {
    const gaddr moby = rac4_draw_owner;

    return moby >= 0x100000u && moby < openrac_guest_ram_size - 0x100u
           && GREF(int16_t, moby + OWNER_CLASS) == ARRIVAL_CLASS;
}

/* A vehicle appears at once as the cylinder's foot rises. The disc's solid cylinder hides that; through
 * the light field it is seen, so the vehicle fades in with it. */
int rac4_arrival_fade(const uint8_t* record) {
    const int count = WORD(int32_t, VEHICLE_COUNT);

    for (int i = 0; i < count && i < VEHICLES_MOST; i++) {
        const gaddr vehicle = OPENRAC_DATA(VEHICLES) + (gaddr)i * VEHICLE_BYTES;
        const gaddr light = GREF(gaddr, vehicle + VEHICLE_LIGHT);

        if (light == 0 || GREF(int16_t, light + OWNER_CLASS) != ARRIVAL_CLASS
            || GREF(uint8_t, light + MOBY_STATE) != ARRIVAL_OPENS) {
            continue;
        }

        const gaddr moby = GREF(gaddr, vehicle + VEHICLE_MOBY);

        /* Each has variables of its own. */
        if (moby != 0 && memcmp(record + MOBY_VARS, &GREF(uint8_t, moby + MOBY_VARS), 4) == 0) {
            const float part = GREF(float, GREF(gaddr, light + MOBY_VARS) + ARRIVAL_PART);

            return part > 0.0f && part < 1.0f ? (int)(part * 0x80) : part > 0.0f ? 0x80 : 0;
        }
    }

    return 0x80;
}

/* Draws `strip` as thin as the field is, by the alpha of its first corner. */
static void draw_field(const openrac_strip* strip) {
    const openrac_strip_settings game = openrac_strip_state_now();
    const uint32_t alpha = GREF(uint32_t, strip->colours) >> 24;
    const uint64_t light = FIELD_LIGHT * (alpha < 0x80u ? alpha : 0x80u) / 0x80u;

    if ((game.blend & 0xFFu) == MARK_ONLY) {
        return;
    }

    openrac_strip_state_set(BLEND, FIELD_ADDED | light << 32);
    openrac_strip_state_set(TESTS, FIELD_TESTS);
    (void)openrac_strip_draw(strip);
    openrac_strip_state_set(BLEND, game.blend);
    openrac_strip_state_set(TESTS, game.tests);
}

/* The strip routine of the engine's shapes (0x0044CE08): positions of four floats, and with `mode`'s
 * lowest bit clear no texture. The liquids of class 6576 are drawn through it. The world's quad is
 * recorded where it is made (world_quad.c). */
void func_0044CE08(
    int count, gaddr positions, gaddr colours, gaddr coordinates, int cut, int mode
) {
    const openrac_strip strip =
        {.count = count,
         .positions = positions,
         .colours = colours,
         .coordinates = coordinates,
         .cut = cut & 1,
         .vectors = 1,
         .plain = (mode & 1) == 0,
         .image = rac4_strip_image,
         .owner = ((uint64_t)rac4_draw_callback << 32) | rac4_draw_owner};

    /* Already recorded. */
    if (rac4_in_world_quad > 0) {
        return;
    }

    /* The world's quad without a matrix: the monitors' and the screens'. Other strips of four corners
     * keep their place among the strips: the lava's layers are weighed by the alpha of the one before. */
    if (rac4_in_corner_quad > 0 && count == 4 && !strip.plain
        && rac4_corner_quad(positions, colours, coordinates)) {
        return;
    }

    if (of_an_arrival()) {
        draw_field(&strip);
        return;
    }

    /* A panel the game drew, which a strip cannot sample, is a quad whoever draws it. */
    if (!openrac_strip_draw(&strip) && count == 4 && !strip.plain) {
        (void)rac4_corner_quad(positions, colours, coordinates);
    }
}
