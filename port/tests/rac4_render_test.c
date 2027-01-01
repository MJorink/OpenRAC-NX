/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's hand-over of its world with no disc and no window (rac4-ntsc/host/render.c and
 * wide_view.c): the routines are called as DrawFrame calls them, on game memory laid out as the game
 * lays it, and what reaches the recorder, and what the game reads back, is checked.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/common/lib/strip_state.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The routines under test, by the game's names. */
int func_00470BF0(int list, int packets, int count, int flags);
void func_00490C50(void);
void func_004DF098(int shell);
void func_004DF468(void);
void func_004E2ED0(void);
void func_0044AD28(void);
void func_0044CE08(int count, gaddr at, gaddr colours, gaddr coordinates, int cut, int mode);
void func_00449448(gaddr list);
int func_00453CB0(gaddr sphere, float far);
int func_0047BDC0(__int128 centre, float radius, gaddr out);
__int128 func_L00_005AB750(__int128 point);

extern gaddr rac4_draw_owner, rac4_draw_callback;
extern int rac4_in_world_quad, rac4_in_corner_quad;

static uint8_t* memory;
uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 render check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)

/* The player's picture, and the game fixes, all on. */
static float picture_wider = 1.0f, view_opened = 1.0f, view_lens = 1.0f;
static unsigned char fix_on = 1;

float openrac_game_picture_wider(void) {
    return picture_wider;
}

float openrac_game_view_opened(void) {
    return view_opened;
}

float openrac_game_view_lens(void) {
    return view_lens;
}

const unsigned char* openrac_game_fix(const char* key) {
    (void)key;
    return &fix_on;
}

/* What reached the window last, and how often. */
static unsigned layers;
static int world_marks, moby_marks, world_views, shells, stars, particles, strips, poses;
static int hidden_count, listed_count;
static gaddr hidden_first, listed, posed;
static float shell_corner;
static uint32_t particle_pixels, particle_palette;
static int particle_side;
static openrac_frame_strip_desc strip;
static float strip_position[3];

void openrac_game_draw(unsigned drawn) {
    layers |= drawn;
}

void openrac_frame_world(unsigned drawn) {
    (void)drawn;
    ++world_marks;
}

void openrac_frame_world_mobys(void) {
    ++moby_marks;
}

void openrac_frame_world_hidden(const gaddr* mobys, int count) {
    hidden_count = count;
    hidden_first = count > 0 ? mobys[0] : 0;
}

int openrac_frame_mobys(gaddr list, int count) {
    listed = list;
    listed_count = count;
    return 1;
}

void openrac_game_world_view(void) {
    ++world_views;
}

void openrac_game_sky_shell(int shell, const float* matrix) {
    shells = shell + 1;
    shell_corner = matrix[15];
}

void openrac_game_sky_sprite(const uint8_t* record, uint64_t tex0) {
    CHECK(record[2] == 1 && tex0 == 0x1234u);
    ++stars;
}

void openrac_game_particle(
    const uint8_t* record, uint32_t pixels, uint32_t clut, int log2_side, uint32_t id
) {
    CHECK(record[0] == 7 && id != 0);
    particle_pixels = pixels;
    particle_palette = clut;
    particle_side = log2_side;
    ++particles;
}

int openrac_frame_strip(const openrac_frame_strip_desc* s) {
    strip = *s;
    memcpy(strip_position, s->position + (s->count - 1) * 3, sizeof strip_position);
    ++strips;
    return 1;
}

int rac4_strip_image(uint64_t texture, openrac_game_ui_image* out) {
    (void)texture;
    (void)out;
    return OPENRAC_STRIP_IMAGE;
}

static int panel_shown;
static int panels;
static gaddr panel_corners[3];

int rac4_corner_quad(gaddr positions, gaddr colours, gaddr coordinates) {
    panel_corners[0] = positions;
    panel_corners[1] = colours;
    panel_corners[2] = coordinates;
    panels += panel_shown;

    return panel_shown;
}

/* The game's own routines. */
void func_0046EDD8(gaddr moby) {
    posed = moby;
    ++poses;
}

void func_0044AD28__game(void) {
    const gaddr at = GREF(gaddr, 0x00221E20u);

    /* The strip program's view: a tag, and thirteen rows of which the first says what follows. */
    GREF(uint32_t, at) = 0x1000000Du;
    GREF(uint32_t, at + 0x1Cu) = OPENRAC_STRIP_VIEW_CODE;
    GREF(float, at + 0x20u + 8u * 16u + 12u) = 0.25f;
    GREF(gaddr, 0x00221E20u) = at + 14u * 16u;
}

static float seen_tangent;

int func_00453DA8__game(gaddr sphere, gaddr camera, float radius, gaddr out) {
    (void)sphere;
    (void)camera;
    (void)radius;
    (void)out;
    return -1;
}

int func_00453CB0__game(gaddr sphere, float far) {
    (void)sphere;
    (void)far;
    seen_tangent = GREF(float, 0x00237240u + 0x2C0u);
    return 1;
}

int func_0047BDC0__game(__int128 centre, float radius, gaddr out) {
    (void)centre;
    (void)out;
    return func_00453CB0(0, radius);
}

/* A moby `x` across and `z` into the picture, one unit in radius. */
static void put_moby(gaddr m, float x, float z) {
    const float sphere[4] = {x * 1024.0f, 0.0f, z * 1024.0f, 1024.0f};

    memset(G(m), 0, 0x100);
    memcpy(G(m), sphere, sizeof sphere);
    GREF(uint8_t, m + 0x20u) = 1;
    GREF(uint8_t, m + 0x23u) = 0x80;
    GREF(uint8_t, m + 0x2Eu) = 0x80;
    GREF(uint8_t, m + 0x2Fu) = 0x7F;
    GREF(int16_t, m + 0x32u) = 100;
}

#define TABLE 0x00800000u

/* The view at the origin, along z. */
static void set_view(void) {
    for (int i = 0; i < 3; ++i) {
        GREF(float, 0x00229A80u + (gaddr)i * 0x14u) = 1.0f;
    }

    GREF(float, 0x00237240u + 0xB0u) = 0.6f;
    GREF(float, 0x00237240u + 0xB4u) = 0.45f;
    GREF(float, 0x00237240u + 0x2C0u) = 0.6f;
    GREF(int, 0x00221434u) = 64;
    GREF(uint8_t, 0x0023A880u + 0x7Fu) = 0x80;
}

/* The drawn marks: near, too far, to the side of the game's view but not of a wide picture's, hidden,
 * freed, and the table's end. */
static void test_mobys(void) {
    put_moby(TABLE, 0.0f, 10.0f);
    put_moby(TABLE + 0x100u, 0.0f, 80.0f);
    put_moby(TABLE + 0x200u, 9.0f, 10.0f);
    put_moby(TABLE + 0x300u, 0.0f, 10.0f);
    GREF(uint16_t, TABLE + 0x334u) = 0x80;
    put_moby(TABLE + 0x400u, 0.0f, 10.0f);
    GREF(uint8_t, TABLE + 0x420u) = 0xFD;
    GREF(uint8_t, TABLE + 0x431u) = 9;
    put_moby(TABLE + 0x500u, 0.0f, 10.0f);
    GREF(uint8_t, TABLE + 0x520u) = 0xFF;

    /* The far one's joints are out of date. */
    GREF(uint32_t, TABLE + 0x158u) = 0x00900000u;
    GREF(uint8_t, TABLE + 0x155u) = 0x20;

    CHECK(func_00470BF0((int)TABLE, 0x1000, -1, 1) == 0x1010);
    CHECK(GREF(uint8_t, TABLE + 0x31u) == 1);
    CHECK(GREF(uint8_t, TABLE + 0x131u) == 0);
    CHECK(GREF(uint8_t, TABLE + 0x231u) == 0);
    CHECK(GREF(uint8_t, TABLE + 0x331u) == 0);
    CHECK(GREF(uint8_t, TABLE + 0x431u) == 9);
    CHECK(moby_marks == 1 && hidden_count == 1 && hidden_first == TABLE + 0x300u);
    CHECK(listed == TABLE && listed_count == -1 && (layers & OPENRAC_DRAW_MOBYS) != 0);
    CHECK(poses == 1 && posed == TABLE + 0x100u);

    /* A picture twice as wide sees the one at the side; so does a wider field of view. */
    picture_wider = 2.0f;
    func_00470BF0((int)TABLE, 0, -1, 1);
    CHECK(GREF(uint8_t, TABLE + 0x231u) == 1);
    picture_wider = 1.0f;
    view_opened = 2.0f;
    func_00470BF0((int)TABLE, 0, -1, 1);
    CHECK(GREF(uint8_t, TABLE + 0x231u) == 1);
    view_opened = 1.0f;

    /* The second view of a split screen adds to the first's marks; the next first one clears them. */
    func_00470BF0((int)TABLE, 0, -1, 1);
    GREF(uint8_t, TABLE + 0x231u) = 1;
    func_00470BF0((int)TABLE, 0, -1, 3);
    CHECK(GREF(uint8_t, TABLE + 0x31u) == 1 && GREF(uint8_t, TABLE + 0x231u) == 1);
    func_00470BF0((int)TABLE, 0, -1, 1);
    CHECK(GREF(uint8_t, TABLE + 0x31u) == 1 && GREF(uint8_t, TABLE + 0x231u) == 0);

    /* A preview's copies, outside the table, are handed as the mobys they are of. */
    GREF(gaddr, 0x0022140Cu) = TABLE;
    GREF(gaddr, 0x00221410u) = TABLE + 0x600u;
    memcpy(G(0x01FE0000u), G(TABLE + 0x100u), 0x100u);
    func_00470BF0(0x01FE0000, 0, 1, 0);
    CHECK(listed == TABLE + 0x100u && listed_count == 1);

    /* A menu's list is not the world's. */
    func_00470BF0((int)TABLE + 0x200, 0, 1, 0);
    CHECK(moby_marks == 6 && listed_count == 1 && GREF(uint8_t, TABLE + 0x231u) == 0);
}

/* The sky's shells and stars, and the terrain's place in the frame. */
static void test_scenery(void) {
    const gaddr sky = 0x00500000u;

    func_004DF098(0);
    CHECK(shells == 0 || world_views == 0);
    GREF(gaddr, 0x00221CF0u) = sky;
    GREF(int16_t, sky + 6u) = 2;
    GREF(uint16_t, sky + 8u) = 2;
    GREF(gaddr, sky + 0x10u) = 0x00501000u;
    GREF(gaddr, sky + 0x1Cu) = 0x00502000u;
    GREF(uint8_t, 0x00502002u) = 1;
    GREF(uint8_t, 0x00502022u) = 0xFF;
    GREF(uint64_t, 0x00501010u) = 0x1234u;
    GREF(float, 0x00323280u + 60u) = 1.0f;
    func_004DF098(1);
    CHECK(shells == 2 && world_views == 1 && shell_corner == 1.0f);
    func_004DF098(2);
    CHECK(world_views == 1);
    func_004DF468();
    CHECK(stars == 1);
    func_004E2ED0();
    CHECK(world_marks == 1 && (layers & OPENRAC_DRAW_TERRAIN) != 0);
}

/* The particles in use, with their pictures. */
static void test_particles(void) {
    func_00490C50();
    CHECK(particles == 0);
    GREF(gaddr, 0x002214E0u) = 0x00600000u;
    GREF(int, 0x002214E8u) = 1;
    GREF(uint8_t, 0x00600000u) = 7;
    GREF(uint8_t, 0x00600002u) = 3;
    GREF(uint8_t, 0x00600041u) = 0x80;
    GREF(uint32_t, 0x002702C0u + 24u) = 0x00700000u << 4;
    GREF(uint32_t, 0x002702C0u + 28u) = (0x00710000u << 4) | 6u;
    func_00490C50();
    CHECK(particles == 1 && particle_side == 6);
    CHECK(particle_pixels == 0x00710000u && particle_palette == 0x00700000u);
}

/* The strips: positions of four floats, fog from the program's setup, and shapes with no texture. */
static void test_strips(void) {
    const gaddr at = 0x00610000u;

    GREF(gaddr, 0x00221E20u) = 0x00620000u;
    func_0044AD28();

    /* Three vertices, the last at (1, 2, 3). */
    for (int i = 0; i < 3; ++i) {
        GREF(float, at + 32u + (gaddr)i * 4u) = (float)(i + 1);
    }

    rac4_draw_callback = 0x1234;
    rac4_draw_owner = 0x5678;
    func_0044CE08(3, at, at + 0x100u, at + 0x200u, 0, 1);
    CHECK(strip.owner == 0x123400005678ull);
    rac4_draw_callback = rac4_draw_owner = 0;
    CHECK(strips == 1 && NEAR(strip_position[0], 1.0f) && NEAR(strip_position[2], 3.0f));
    CHECK((strip.flags & OPENRAC_STRIP_FOG) != 0 && strip.fog[0] == 0.25f);
    CHECK((strip.material.flags & OPENRAC_MATERIAL_UNTEXTURED) == 0);
    func_0044CE08(3, at, at + 0x100u, at + 0x200u, 0, 0);
    CHECK(strips == 2 && (strip.flags & OPENRAC_STRIP_FOG) == 0);
    CHECK((strip.material.flags & OPENRAC_MATERIAL_UNTEXTURED) != 0);
    rac4_in_world_quad = 1;
    func_0044CE08(3, at, at + 0x100u, at + 0x200u, 0, 1);
    rac4_in_world_quad = 0;
    CHECK(strips == 2);

    /* Four textured corners of the routine for a quad that show a panel the game drew go to the window as a quad; a strip of
     * another count, one without a texture and one with a picture stay strips. */
    panel_shown = 1;
    rac4_in_corner_quad = 1;
    func_0044CE08(4, at, at + 0x100u, at + 0x200u, 0, 1);
    CHECK(strips == 2 && panels == 1);
    CHECK(panel_corners[0] == at && panel_corners[1] == at + 0x100u && panel_corners[2] == at + 0x200u);
    func_0044CE08(3, at, at + 0x100u, at + 0x200u, 0, 1);
    func_0044CE08(4, at, at + 0x100u, at + 0x200u, 0, 0);
    CHECK(strips == 4 && panels == 1);
    panel_shown = 0;
    func_0044CE08(4, at, at + 0x100u, at + 0x200u, 0, 1);
    CHECK(strips == 5 && panels == 1);

    /* Four corners of any other routine stay a strip: a piece of the lava. */
    panel_shown = 1;
    rac4_in_corner_quad = 0;
    func_0044CE08(4, at, at + 0x100u, at + 0x200u, 0, 1);
    CHECK(strips == 6 && panels == 1);
    panel_shown = 0;
}

/* Two callbacks: the first adds a node behind the last. */
#define LIST 0x002221D0u
#define NODES 0x00238540u

static int calls;
static gaddr owners[3];
static float tangents[3];

static void callback(int argument) {
    owners[calls] = rac4_draw_owner;
    func_00453CB0(0, 1.0f);
    tangents[calls] = seen_tangent;
    CHECK((gaddr)argument == rac4_draw_owner);

    /* One more, as a callback may add. */
    if (calls++ == 0) {
        GREF(gaddr, NODES + 0x10u + 8u) = NODES + 0x20u;
    }
}

openrac_host_fn openrac_guest_function(gaddr address) {
    CHECK(address == 0x00440000u);
    return (openrac_host_fn)callback;
}

/* The lists run in order, leave out what was freed, and see as far to the sides as the picture. */
static void test_callbacks(void) {
    for (gaddr i = 0; i < 3; ++i) {
        GREF(gaddr, NODES + i * 0x10u) = 0x00440000u;
        GREF(gaddr, NODES + i * 0x10u + 4u) = TABLE + i * 0x100u;
        put_moby(TABLE + i * 0x100u, 0.0f, 10.0f);
    }

    GREF(gaddr, LIST) = NODES;
    GREF(gaddr, NODES + 8u) = NODES + 0x10u;
    GREF(gaddr, NODES + 12u) = NODES + 0x10u;
    picture_wider = 1.5f;
    func_00449448(LIST);
    CHECK(calls == 3 && owners[0] == TABLE && owners[2] == TABLE + 0x200u);
    CHECK(NEAR(tangents[0], 0.9f) && NEAR(tangents[2], 0.9f));
    CHECK(GREF(float, 0x00237240u + 0x2C0u) == 0.6f && rac4_draw_owner == 0);

    calls = 0;
    GREF(uint8_t, TABLE + 0x120u) = 0xFD;
    func_00449448(LIST);
    CHECK(calls == 2 && owners[1] == TABLE + 0x200u);

    /* Outside the lists the game sees its own view, and an effect the picture's. */
    func_00453CB0(0, 1.0f);
    CHECK(seen_tangent == 0.6f);
    func_0047BDC0(0, 1.0f, 0);
    CHECK(NEAR(seen_tangent, 0.9f));
    picture_wider = 1.0f;
}

/* The game's place of a point: what the test gives as the point. */
__int128 func_L00_005AB750__game(__int128 point) {
    return point;
}

/* Whether a mark the game places at `x`, `y`, in pixels, comes to `to_x`, `to_y`, its depth kept. */
static int mark_comes_to(float x, float y, float to_x, float to_y) {
    const float from[4] = {x * 16.0f, y * 16.0f, 5.0f, 7.0f};
    float to[4];
    __int128 place;

    memcpy(&place, from, sizeof place);
    place = func_L00_005AB750(place);
    memcpy(to, &place, sizeof to);

    return NEAR(to[0], to_x * 16.0f) && NEAR(to[1], to_y * 16.0f) && to[2] == 5.0f && to[3] == 7.0f;
}

/* The marks on points of the world follow the player's field of view, about the view's middle. */
static void test_marks(void) {
    const gaddr middle = 0x00237240u + 0x1A0u;

    GREF(float, middle) = 2048.0f;
    GREF(float, middle + 4u) = 2000.0f;
    CHECK(mark_comes_to(2148.0f, 1950.0f, 2148.0f, 1950.0f));
    view_lens = 1.25f;
    CHECK(mark_comes_to(2148.0f, 1950.0f, 2128.0f, 1960.0f));
    CHECK(mark_comes_to(2048.0f, 2000.0f, 2048.0f, 2000.0f));
    view_lens = 0.8f;
    CHECK(mark_comes_to(2148.0f, 1950.0f, 2173.0f, 1937.5f));
    /* The console's behaviour. */
    fix_on = 0;
    CHECK(mark_comes_to(2148.0f, 1950.0f, 2148.0f, 1950.0f));
    fix_on = 1;
    view_lens = 1.0f;
}

int main(void) {
    /* The console's memory at its own addresses from one base. */
    memory = calloc(1, openrac_guest_ram_size);
    CHECK(memory != NULL);
    openrac_guest_base = memory;
    set_view();
    test_mobys();
    test_scenery();
    test_particles();
    test_strips();
    test_callbacks();
    test_marks();
    free(memory);
    return 0;
}
