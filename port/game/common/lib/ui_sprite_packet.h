/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The map screen's two pictures (its tiled backdrop and the map), recorded as quads of the 2D layer
 * (ui_quad.h). draw_map_overlay has no routine for them: it writes each sprite into the display list
 * itself and sets a GS register right after, so the wrap of that register's routine records the
 * sprite the list ends with (rac1/host/ui_rects.c, rac2/host/strips.c).
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include "openrac/frame.h"
#include "openrac/guest.h"
#include "ui_quad.h"

/* A textured sprite's packet, in bytes from its start. */
enum {
    OPENRAC_SPRITE_PACKET_TEXTURE = 0x20,
    OPENRAC_SPRITE_PACKET_COLOUR = 0x30,
    OPENRAC_SPRITE_PACKET_CORNERS = 0x38, /* a texel (UV), then a position; twice */
    OPENRAC_SPRITE_PACKET_BYTES = 0x60
};

/* Whether `packet` is a sprite as draw_map_overlay writes it: a DMA tag and its VIF code of five
 * quadwords, the GIF tag and the registers it names, and PRIM. */
static inline int openrac_ui_is_sprite_packet(gaddr packet) {
    return GREF(uint32_t, packet) == 0x10000005u && GREF(uint32_t, packet + 12u) == 0x50000005u
           && GREF(uint64_t, packet + 16u) == 0x7400000000008001ull
           && GREF(uint64_t, packet + 24u) == 0x5353106ull
           && GREF(uint64_t, packet + 40u) == 0x156ull;
}

/* Records the sprite that ends where the display list, whose cursor is the word at `cursor`, has got
 * to. Nothing when the list ends with something else. */
static inline void openrac_ui_sprite_packet_record(gaddr cursor) {
    const gaddr end = GREF(gaddr, cursor);
    const gaddr packet = end - OPENRAC_SPRITE_PACKET_BYTES;

    /* The list's last packet is another one. */
    if (openrac_frame_ram_cursor(end) == UINT32_MAX || !openrac_ui_is_sprite_packet(packet)) {
        return;
    }

    openrac_game_ui_rect q;

    int x[2], y[2], u[2], v[2];

    memset(&q, 0, sizeof(q));

    /* The first and the last corner. */
    for (uint32_t i = 0; i < 2; ++i) {
        const gaddr at = packet + OPENRAC_SPRITE_PACKET_CORNERS + 16u * i;
        const uint32_t texel = GREF(uint32_t, at);
        const uint64_t place = GREF(uint64_t, at + 8u);

        u[i] = (int)(texel & 0x3FFFu);
        v[i] = (int)(texel >> 16 & 0x3FFFu);
        x[i] = (int)(place & 0xFFFFu);
        y[i] = (int)(place >> 16 & 0xFFFFu);
        q.z = (uint32_t)(place >> 32) & 0xFFFFFFu;
    }

    openrac_ui_rect(&q, x[0], y[0], x[1], y[1], u[0], v[0], u[1], v[1]);
    q.rgba = GREF(uint32_t, packet + OPENRAC_SPRITE_PACKET_COLOUR);
    q.tex0 = GREF(uint64_t, packet + OPENRAC_SPRITE_PACKET_TEXTURE);
    q.flags = 2; /* a sprite */
    openrac_ui_record(&q, cursor);
}
