/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando's world strips (the levels' water, sea sheets, glints and beams), recorded where the
 * game draws them (common/lib/strip_state.h, docs/port/FRAME_RECORDER.md 3.2). Two routines of the
 * game send strips to its strip program; each is wrapped here, and so is the pools' draw, which sends
 * its tiles' settings itself. Without a window the game's own runs.
 */
#include "strips.h"

#include <stdint.h>
#include <string.h>

#include "draw_owner.h"
#include "game/common/lib/effect_texture.h"
#include "game/common/lib/strip_state.h"
#include "game/common/lib/ui_sprite_packet.h"
#include "game/common/lib/ui_state.h"
#include "game_protos.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "rac2.h"

/* The effect textures' uploads this frame: their count and the records GetEffectTex writes
 * (render.c's). */
#define TEXTURE_UPLOADS RAC2_ADDR(0x001B15FCu)
#define TEXTURE_RECORDS RAC2_ADDR(0x001B9340u)

/* The lists of wide_view.c's runners that run before the world's mobys: 3 and 4 (func_0027CEE0 and
 * func_0027CF58, which render.c's MobyProc follows). */
#define LIST_BEFORE_MOBYS(list) ((list) == 3u || (list) == 4u)

int rac2_strip_image(uint64_t texture, openrac_game_ui_image* image) {
    uint32_t pixels = 0, palette = 0;

    /* The game's copy of the frame: the window's own picture. */
    if (openrac_effect_frame_copy(texture)) {
        return OPENRAC_STRIP_PICTURE;
    }

    /* The effect table has none of that name. */
    if (openrac_effect_texture(
            texture,
            GREF(int, OPENRAC_DATA(TEXTURE_UPLOADS)),
            OPENRAC_DATA(TEXTURE_RECORDS),
            &pixels,
            &palette
        )
        == 0) {
        return OPENRAC_STRIP_NO_IMAGE;
    }

    return openrac_strip_paletted_image(texture, pixels, palette, image);
}

/* VU1_addGSregister: a setting for what is drawn next. The map screen (func_00295F60) writes its
 * two pictures into the list itself and sets one right after each: the picture is recorded first. */
void func_002FC560(unsigned int name, unsigned long long word) {
    openrac_ui_sprite_packet_record(RAC2_LIST_CURSOR);
    func_002FC560__game(name, word);
    openrac_ui_state_set(name, word);
}

/* font_queue_vu_state: the view the strip program fogs and cuts with. */
OPENRAC_SETTINGS_ROUTINE(RAC2_LIST_CURSOR, func_00280328, func_00280328__game, (void), ())

/* part_draw_glint_effect: one strip. */
void func_00281810(int count, int positions, int colours, gaddr coordinates, int flag) {
    const openrac_strip strip =
        {.count = count,
         .positions = (gaddr)positions,
         .colours = (gaddr)colours,
         .coordinates = coordinates,
         .cut = flag & 1,
         /* A level's water, whatever its blend. */
         .flags = LIST_BEFORE_MOBYS(rac2_draw_list) ? OPENRAC_STRIP_LIQUID : 0u,
         .image = rac2_strip_image};

    rac2_anchor();

    /* The window took it, or the game draws it. */
    if (!openrac_strip_draw(&strip)) {
        func_00281810__game(count, positions, colours, coordinates, flag);
    }
}

/* The strip program's entry that cuts what it draws; the other one is 0xC. */
#define CUTTING_ENTRY 0xE

/* ripple_emit_sub_block: a tile of a rippling liquid, two strips over the same vertices, which the
 * routine picks from its grid. It runs, and the strips are recorded from the packets it made. The
 * console shows the second one, which adds, under the first (measured in PCSX2). */
void func_L04_0032F994(int entry, int first) {
    rac2_anchor();
    const gaddr packet = GREF(gaddr, RAC2_LIST_CURSOR);

    /* The pool's settings, sent since its last tile or the pool before it. */
    openrac_ui_state_catch_up(packet);
    func_L04_0032F994__game(entry, first);
    (void)openrac_strip_draw_sent(
        openrac_strip_next_packet(packet), packet, entry == CUTTING_ENTRY, rac2_strip_image
    );
    (void)openrac_strip_draw_sent(packet, packet, entry == CUTTING_ENTRY, rac2_strip_image);
}

/* A pool of a level's rippling liquid (WaterGrid in render_water_grids.c): its middle, x first and y
 * next, and the numbers of the pools beside it at lower y and at lower x, which
 * water_link_neighbor_patches gives to pools whose middles are within 0.1 of a pool's side apart. */
#define POOL_SIZE 0x1190u
#define POOL_BELOW_Y 0xCu
#define POOL_BELOW_X 0xDu
#define POOL_NONE 0xFF
#define POOL_SIDE 16.0f

/* The most pools whose places are kept (a level has 6 or fewer where it was looked at). */
#define MOST_POOLS 32

/* Puts each pool right beside its neighbour at lower `axis` (0 x, 1 y), whose number is at `beside`. */
static void close_gaps(gaddr pools, int count, unsigned axis, gaddr beside) {
    /* A pool's neighbour may move first, so a row of `count` pools is right after as many rounds. */
    for (int round = 1; round < count; ++round) {
        for (int i = 0; i < count; ++i) {
            const gaddr pool = pools + (gaddr)i * POOL_SIZE;
            const int neighbour = GREF(uint8_t, pool + beside);

            /* The first of a row stays where the level has it. */
            if (neighbour != POOL_NONE && neighbour < count) {
                GREF(float, pool + axis * 4u) =
                    GREF(float, pools + (gaddr)neighbour * POOL_SIZE + axis * 4u) + POOL_SIDE;
            }
        }
    }
}

/* The rippling pools' draw: it puts each pool's textures and blends in the list itself, between the
 * pools' tiles, so they are taken as the tiles are drawn. The levels place some pools a little apart
 * (Yeedil's ice: 0.03), which the console shows as a thin dark line; with the game fix
 * fix_liquid_gaps they are drawn side by side. Only the draw sees them moved. */
void func_L04_003A21F8(gaddr pools, int count) {
    static const unsigned char* fix; /* fix_liquid_gaps' switch, looked up on first use */
    float places[MOST_POOLS][2];

    /* The switch is looked up once. */
    if (!fix) {
        fix = openrac_game_fix("fix_liquid_gaps");
    }

    const int closed = *fix && count > 1 && count <= MOST_POOLS ? count : 0;

    /* Where the game has each pool, for after the draw. */
    for (int i = 0; i < closed; ++i) {
        memcpy(places[i], G(pools + (gaddr)i * POOL_SIZE), sizeof places[i]);
    }

    close_gaps(pools, closed, 0, POOL_BELOW_X);
    close_gaps(pools, closed, 1, POOL_BELOW_Y);
    openrac_ui_state_follow(GREF(gaddr, RAC2_LIST_CURSOR));
    func_L04_003A21F8__game(pools, count);
    openrac_ui_state_followed(GREF(gaddr, RAC2_LIST_CURSOR));

    /* The game's own places again. */
    for (int i = 0; i < closed; ++i) {
        memcpy(G(pools + (gaddr)i * POOL_SIZE), places[i], sizeof places[i]);
    }
}
