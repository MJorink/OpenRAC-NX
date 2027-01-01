/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's open water, in 31 of its levels: Up Your Arsenal's (rac3-pal/host/water_plane.c). Its
 * update (0x003C56E8 of level 2) queues the draw callback 0x003C6480 with the moby, whose own values
 * (+0xAC) have Up Your Arsenal's places. What the callback draws is worked out in
 * ../../common/lib/water_plane.c. What differs: the effect textures begin at 0x62, a layer with no
 * texture is drawn as its colours alone, and its program (0x00116210 of the boot program) was seen
 * to stop at the far plane and to drop the fraction of a colour.
 */
#include "../../common/lib/water_plane.h"

#include <stdint.h>
#include <string.h>

#include "../../common/lib/strip_state.h"
#include "coop.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "textures.h"
#include "views.h"

/* Level 2's words, in the loaded level: the view block (the matrix to the clip space, 0x0022CD00, is
 * at +0x100, the eye, 0x0022CD40, at +0x140), the view context, the frame count, the mirrored view,
 * the near rows' step, the slope factor (0x003C5F10), the waves' amplitudes summed and the wave table
 * (0x003C58D8), the fog (0x003C5FD0: near, far, slope, offset) and what the game knows of its
 * settings. */
#define WATER(a) OPENRAC_LDATA(2, a)
#define WATER_VIEW WATER(0x0022CC00u)
#define WATER_CONTEXT WATER(0x0023C9C0u)
#define WATER_FRAME WATER(0x0021DDB8u)
#define WATER_MIRROR WATER(0x0021DE31u)
#define WATER_ROW_STEP WATER(0x00220A48u)
#define WATER_SHADE WATER(0x0022358Cu)
#define WATER_WAVE_REACH WATER(0x00223594u)
#define WATER_FOG_NEAR WATER(0x00223598u)
#define WATER_FOG_FAR WATER(0x0022359Cu)
#define WATER_FOG_SLOPE WATER(0x002235A0u)
#define WATER_FOG_OFFSET WATER(0x002235A4u)
#define WATER_WAVES WATER(0x0038CED0u)
#define SETTINGS WATER(0x00222590u)

enum {
    MOBY_VARS = 0xAC,
    TEXTURES = 0x62,
};

/* The surface's test, which the callback leaves set. */
#define TESTS_AFTER 0x50000u

/* The game's: a setting (world_quad.c), an effect texture's word, the strip program's set-up. */
void func_0044DE80(int list, int name, unsigned long long word, int always);
unsigned long long func_00448F98(int n);
void func_0044AD28(void);

/* The float at `at`. */
static float f32_at(gaddr at) {
    return GREF(float, at);
}

static void set(int name, uint64_t word) {
    func_0044DE80((int)SETTINGS, name, word, 0);
}

static uint64_t texture(int n) {
    return func_00448F98(n);
}

/* The view for the strips, then the water's own fog over the level's. */
static void begin(void) {
    func_0044AD28();
    openrac_strip_state_fog((const float[4]){
        f32_at(WATER_FOG_SLOPE),
        f32_at(WATER_FOG_OFFSET),
        f32_at(WATER_FOG_FAR),
        f32_at(WATER_FOG_NEAR),
    });
}

static void draw_strip(const openrac_strip* strip) {
    (void)openrac_strip_draw(strip);
}

/* 0x003C6480 of level 2, water_surface_draw: the draw callback, its argument the moby. */
void func_L02_003C6480(int argument) {
    const gaddr moby = (gaddr)argument;
    const gaddr context = WATER_CONTEXT;
    const openrac_water_plane water =
        {.view = WATER_VIEW,
         .context = context,
         .vars = GREF(gaddr, moby + MOBY_VARS),
         .waves = WATER_WAVES,
         .to_clip = WATER_VIEW + 0x100u,
         .mirrored = GREF(uint8_t, WATER_MIRROR) != 0,
         .cut_colours = 1,
         .frame = GREF(int32_t, WATER_FRAME),
         .row_unit = f32_at(WATER_ROW_STEP),
         .reach = f32_at(WATER_WAVE_REACH),
         .shade = f32_at(WATER_SHADE),
         .picture_wider = rac4_coop_on() ? openrac_game_picture_wider() : rac4_view_wider(),
         .texture_base = TEXTURES,
         .white_texture = -1,
         .tests_after = TESTS_AFTER,
         .set = set,
         .texture = texture,
         .begin = begin,
         .strip = draw_strip,
         .image = rac4_strip_image};

    /* The level's fog again for the strips after the water. */
    if (openrac_water_plane_draw(&water)) {
        openrac_strip_state_fog((const float[4]){
            f32_at(context + 0x220u),
            f32_at(context + 0x1ACu),
            f32_at(context + 0x23Cu),
            f32_at(context + 0x238u),
        });
    }
}
