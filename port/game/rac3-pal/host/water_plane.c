/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Up Your Arsenal's open water: the rivers and pools of Florana, Marcadia, Daxx and the other
 * levels whose water is a plane at one height, and the sea round the multiplayer maps (class 2871
 * on Florana, rac3-decomp src/levels/shared/gameplay/water_surface_update.c). Its update
 * (func_L02_0030FA80) adds the draw callback func_L02_00310838 to DrawFrame's third list. What the
 * callback draws is worked out in ../../common/lib/water_plane.c; here is where its numbers are, in
 * the levels and in the multiplayer maps.
 */
#include "game/common/lib/water_plane.h"

#include <stdint.h>
#include <string.h>

#include "game/common/lib/strip_state.h"
#include "game_protos.h"
#include "openrac/frame.h"
#include "openrac/game_copy.h"
#include "openrac/guest.h"
#include "rac3_screen.h"
#include "rac3_version.h"
#include "textures.h"

/* render.c: the recorder's place is the levels' display list cursor. */
void rac3_anchor_levels(int multiplayer);

/* The strip routine (func_003D3A24, hand-written: count, positions, colours, ST, 1), translated from
 * its instructions. */
void func_L01_00408AAC__game(int count, int positions, int colours, int uvs, int flag);
/* The VU1 upload (func_003A9390: VU address, source, quadwords). */
#define VU_UPLOAD func_L01_004C5A98

/* Florana's globals, the ones the callback reads, in the loaded level: the view block (+0x140 the
 * eye, +0x160.. its axes), the view context (+0xB0, +0xB4 the half-angle tangents), the frame
 * count, the mirrored view (the block's +0x170 negated), the row step, func_L02_003102A8's slope
 * factor, the waves' amplitudes summed (func_L02_0030FC68), func_L02_00310368's fog (F at +0x40,
 * F at +0x44, F per unit of the view's w, its offset) and the wave table. */
#define WATER_VIEW water_data(RAC3_LADDR(2, 0x001E1140u))
#define WATER_CONTEXT water_data(RAC3_LADDR(2, 0x001E5E40u))
#define WATER_FRAME water_data(RAC3_LADDR(2, 0x001DE4C0u))
#define WATER_MIRROR water_data(RAC3_LADDR(2, 0x001D5477u))
#define WATER_ROW_STEP water_data(RAC3_LADDR(2, 0x001DC568u))
#define WATER_SHADE water_data(RAC3_LADDR(2, 0x001E00D4u))
#define WATER_WAVE_REACH water_data(RAC3_LADDR(2, 0x001E00DCu))
#define WATER_FOG_NEAR water_data(RAC3_LADDR(2, 0x001E00E0u))
#define WATER_FOG_FAR water_data(RAC3_LADDR(2, 0x001E00E4u))
#define WATER_FOG_SLOPE water_data(RAC3_LADDR(2, 0x001E00E8u))
#define WATER_FOG_OFFSET water_data(RAC3_LADDR(2, 0x001E00ECu))
#define WATER_WAVES water_data(RAC3_LADDR(2, 0x0026EB80u))

/* Where Florana's callback is in its program, and its size in bytes on both discs. */
#ifdef RAC3_PAL
#define WATER_CALLBACK 0x00310838u
#else
#define WATER_CALLBACK 0x00310500u /* NTSC-U's func_L02_00310500 */
#endif
#define WATER_CALLBACK_SIZE 3612u

/* The multiplayer map's copy of the callback that draws now (rac3_water_plane_map); 0 for the
 * single-player levels' own. On the game's thread. */
static gaddr s_map_copy;

/* Returns Florana's global `address` in the program loaded. A single-player level's is found by
 * pairing the two programs. The multiplayer executable has no table of Florana's functions to pair
 * a map's with, so a map's is read from the map's copy of the callback, which forms each of these
 * at the instruction Florana's does. */
static gaddr water_data(gaddr address) {
    /* A multiplayer map: from its own copy's instructions. */
    if (s_map_copy != 0) {
        return openrac_data_in_copy(2, WATER_CALLBACK, WATER_CALLBACK_SIZE, s_map_copy, address);
    }

    return OPENRAC_LDATA(2, address);
}

/* Reads the float at `at` in guest memory. */
static float f32_at(gaddr at) {
    float v;

    memcpy(&v, G(at), sizeof v);
    return v;
}

/* Returns the units between the grid's near rows: a constant beside $gp, 1 in every program. The
 * maps' $gp is not the single-player levels', so theirs is not read. */
static float row_step_units(void) {
    return s_map_copy != 0 ? 1.0f : f32_at(WATER_ROW_STEP);
}

/* The callback's textures, the strip program's fog line, which its setup unpacks (func_0038C750), and
 * the vertices of one of its strips. */
enum {
    WHITE_TEXTURE = 0x16,
    EFFECT_BASE = 0x64, /* the callback's index base for GetEffectTex (func_00389598) */
    FOG_LINE = 0x3AC,
};

/* DrawFrame's TEST between callbacks, which the callback leaves too. */
static const uint64_t kTestRestore = 0x5360Bu;

/* Where the callback being run keeps its fog line. */
static gaddr s_fog_block;

/* Sets register `reg` for the strips after this: through the single-player levels' list, or on a
 * multiplayer map, whose copies of the game's routines have other names, only for the window. */
static void set_state(int reg, uint64_t value) {
    /* A map's strips are only the window's. */
    if (s_map_copy != 0) {
        openrac_strip_state_set((uint32_t)reg, value);
    } else {
        func_L01_004C5B90(reg, value);
    }
}

/* The strip program's fog line (VU 0x3AC..0x3AF) as its set-up unpacks it, with the given F
 * line: 0x3AC is a GIF tag with the slope in w, 0x3AD the view's screen scale, 0x3AE its offset
 * with the F offset in w, 0x3AF the two F bounds. */
static void upload_fog_line(
    gaddr block, gaddr context, float slope, float offset, float bound0, float bound1
) {
    static const uint32_t tag[3] = {0x8000u, 0x303EC000u, 0x412u};

    memcpy(G(block), tag, sizeof tag);
    memcpy(G(block + 0x0C), &slope, 4);
    memcpy(G(block + 0x10), G(context + 0x190), 16);
    memcpy(G(block + 0x20), G(context + 0x1A0), 12);
    memcpy(G(block + 0x2C), &offset, 4);
    const float bounds[4] = {bound0, bound1, 0.0f, 0.0f};

    memcpy(G(block + 0x30), bounds, 16);
    VU_UPLOAD(FOG_LINE, (int)block, 4);
}

/* Gives the strips after this the given F line. */
static void set_water_fog(
    gaddr block, gaddr context, float slope, float offset, float bound0, float bound1
) {
    /* Only a single-player level's list has the strip program's set-up to follow. */
    if (s_map_copy == 0) {
        upload_fog_line(block, context, slope, offset, bound0, bound1);
    }

    rac3_anchor_levels(s_map_copy != 0);
    openrac_strip_state_fog((const float[4]){slope, offset, bound0, bound1});
}

/* Returns the texture word of effect texture `n`; on a multiplayer map `n` itself, which
 * map_strip_image reads (EffectTex0 also pages the image into the list; the window needs none). */
static uint64_t effect_handle(int n) {
    return s_map_copy != 0 ? (uint64_t)(uint32_t)n : (uint64_t)func_L01_00404040(n);
}

/* The image of effect texture `n` of the map loaded: an openrac_strip_image. */
static int map_strip_image(uint64_t n, openrac_game_ui_image* image) {
    return rac3_effect_image_of_map((int)n, image) ? OPENRAC_STRIP_IMAGE : OPENRAC_STRIP_NO_IMAGE;
}

/* The strip routine's setup: its program, the view and the level's fog. The water's own fog goes over
 * the level's. */
static void begin(void) {
    /* Only a single-player level's list has the strip program. */
    if (s_map_copy == 0) {
        func_L01_00407588();
    }

    set_water_fog(
        s_fog_block,
        WATER_CONTEXT,
        f32_at(WATER_FOG_SLOPE),
        f32_at(WATER_FOG_OFFSET),
        f32_at(WATER_FOG_FAR),
        f32_at(WATER_FOG_NEAR)
    );
}

/* The window takes the strip with the world's liquids, or the game's routine draws it. */
static void draw_strip(const openrac_strip* strip) {
    rac3_anchor_levels(s_map_copy != 0);

    if (!openrac_strip_draw(strip) && s_map_copy == 0) {
        func_L01_00408AAC__game(
            strip->count, (int)strip->positions, (int)strip->colours, (int)strip->coordinates, 1
        );
    }
}

/* Draws the water plane of `moby` (its pvar at +0x68) in the view drawn now. */
static void draw_water_plane(int moby) {
    const gaddr context = WATER_CONTEXT;
    const openrac_water_plane water =
        {.view = WATER_VIEW,
         .context = context,
         .vars = GREF(gaddr, (gaddr)moby + 0x68u),
         .waves = WATER_WAVES,
         .mirrored = GREF(uint8_t, WATER_MIRROR) != 0,
         .frame = GREF(int32_t, WATER_FRAME),
         .row_unit = row_step_units(),
         .reach = f32_at(WATER_WAVE_REACH),
         .shade = f32_at(WATER_SHADE),
         .picture_wider = rac3_view_wider(),
         .texture_base = EFFECT_BASE,
         .white_texture = WHITE_TEXTURE,
         .tests_after = kTestRestore,
         .set = set_state,
         .texture = effect_handle,
         .begin = begin,
         .strip = draw_strip,
         .image = s_map_copy != 0 ? map_strip_image : rac3_strip_image};

    GFRAME(frame, 0x40);
    s_fog_block = frame;

    /* Nothing was drawn, so the level's fog line still holds. */
    if (!openrac_water_plane_draw(&water)) {
        return;
    }

    /* the level's fog line back for the strips after this */
    set_water_fog(
        frame,
        context,
        f32_at(context + 0x220),
        f32_at(context + 0x1AC),
        f32_at(context + 0x23C),
        f32_at(context + 0x238)
    );
}

/* The water plane's draw callback (class 2871's on Florana, the same routine in twelve
 * single-player levels): its argument the moby. */
void func_L02_00310838(int moby) {
    draw_water_plane(moby);
}

/* The same callback on a multiplayer map (mp_maps.c), whose copy of it is at `copy`: ten of the
 * maps have the sea or a river round them. */
void rac3_water_plane_map(int moby, gaddr copy) {
    /* A bot's own game has no picture. */
    if (openrac_game_unseen) {
        return;
    }

    s_map_copy = copy;
    draw_water_plane(moby);
    s_map_copy = 0;
}
