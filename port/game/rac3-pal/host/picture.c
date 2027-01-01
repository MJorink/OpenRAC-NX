/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's full-screen pictures, drawn by the port. func_003A9BE8 (pixels, the frame's
 * address in bytes, width, height) puts a picture from EE memory straight into the frame buffer as
 * 512x32 image transfers and returns its TEX0; the main menu calls it each frame with its
 * background (512x416 at 0x00EA5010, unpacked once at boot from the front end's data: a still
 * picture, not a video) before it draws the menu over it. Here the picture is the game's own data:
 * it goes to the window through the frame recorder (openrac_frame_picture_image, decoded once per
 * content into a texture), over the whole picture, placed where the list has got to; nothing is
 * written into the list or the frame buffer. The game's darkening and boxes are drawn over it as
 * before.
 *
 * In a picture wider than 4:3 (the player's Picture setting) the window's sides are filled as Going
 * Commando's are behind its title (rac2/host/picture.c): the picture shrunk, blurred and darkened
 * (the backdrop, openrac_frame_picture_set), over the whole window under the picture.
 */
#include <stdint.h>
#include <string.h>

#include "../../common/lib/picture_sides.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac3_version.h"
#include "ui2d.h"

/* The game's own routines, run when the port does not draw the picture. */
long long func_003A9BE8__game(int pixels, int frame, int width, int height);
long long func_L01_004C61A0__game(int pixels, int frame, int width, int height);
long long func_003A9830__frontbin__game(int pixels, int frame, int width, int height);

/* The display list's cursor the boot program's routine writes its transfers at (a level's copy
 * writes the level's: ui2d.h). */
#define LIST_CURSOR RAC3_ADDR(0x001DA050u)
/* The TEX0 the routine returns: the frame's block, the width in 64-pixel units, PSMCT32, and the
 * picture's size as powers of two (rounded up). */
static uint64_t picture_tex0(uint32_t frame, int width, int height) {
    uint64_t tw = 0, th = 0;

    /* The smallest power of two that holds the width, as TEX0's TW field asks. */
    while ((1 << tw) < width) {
        tw++;
    }

    /* The smallest power of two that holds the height, as TEX0's TH field asks. */
    while ((1 << th) < height) {
        th++;
    }

    return (uint64_t)((frame >> 8) & 0x3FFFu) | ((uint64_t)((width >> 6) & 0x3F) << 14) | (tw << 26)
           | (th << 30) | (1ull << 34);
}

/* A picture's backdrop for a window wider than the picture: the port's picture id it is kept at. */
#define BACKDROP_PICTURE 0x52330002u

/* A picture straight from game memory (`pixels`: 32-bit RGBA rows, `width` x `height`) drawn through
 * the frame recorder as the game's own data (openrac_frame_picture_image), over the whole picture
 * (as the console stretched it over its frame's lines), placed where the list at `cursor` has got
 * to; in a picture wider than 4:3 the window's sides first get its backdrop (the picture shrunk,
 * blurred and darkened), over the whole window. Nothing is written into the list. Its TEX0, the
 * routine's result, in *tex0_out. */
static int draw_picture(
    gaddr cursor, int pixels, int frame, int width, int height, uint64_t* tex0_out
) {
    /* A picture larger than the GS's 1024 x 1024 texture limit is left to the game's routine. */
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024) {
        return 0;
    }

    const gaddr at = GREF(gaddr, cursor);

    openrac_frame_anchor(at < 0x02000000u ? at : 0);

    /* Only a full-width picture has sides for a backdrop. */
    if (width == 512) {
        openrac_picture_sides(BACKDROP_PICTURE, G((gaddr)pixels & 0x01FFFFFFu), width, height);
    }

    const openrac_game_ui_image image =
        {(uint32_t)pixels & 0x01FFFFFFu, 0, (uint16_t)width, (uint16_t)height, 32, 0, {0, 0}};
    openrac_frame_picture_image(&image, NULL, 0x80808080u, OPENRAC_BLEND_OPAQUE);
    *tex0_out = picture_tex0((uint32_t)frame, width, height);

    return 1;
}

/* The boot program's picture routine (described in the file comment): the port draws it, or the
 * game's routine runs. Returns its TEX0. */
uint64_t func_003A9BE8(int pixels, int frame, int width, int height) {
    uint64_t tex0;

    /* A picture the port does not draw goes through the game's own transfers. */
    if (!draw_picture(LIST_CURSOR, pixels, frame, width, height, &tex0)) {
        return (uint64_t)func_003A9BE8__game(pixels, frame, width, height);
    }

    return tex0;
}

/* The levels' copy (Veldin's 0x004C61A0, frontbin's row func_003A9830: the same instructions but for
 * the list's cursor): a picture a level puts in its frame, the video screens of Holostar's studio
 * (levels 13 and 14) among them, which drew as solid blue boxes from the game's transfers. */
long long func_L01_004C61A0(int pixels, int frame, int width, int height) {
    uint64_t tex0;

    /* A picture the port does not draw goes through the game's own transfers. */
    if (!draw_picture(rac3_ui2d_level().cursor, pixels, frame, width, height, &tex0)) {
        return func_L01_004C61A0__game(pixels, frame, width, height);
    }

    return (long long)tex0;
}

/* frontbin's copy (0x003A9830, the catalogue's row of the levels' copy): the main menu's background
 * after a level (Quit Game), on the boot program's list cursor, which frontbin shares. */
long long func_003A9830__frontbin(int pixels, int frame, int width, int height) {
    uint64_t tex0;

    /* A picture the port does not draw goes through the game's own transfers. */
    if (!draw_picture(LIST_CURSOR, pixels, frame, width, height, &tex0)) {
        return func_003A9830__frontbin__game(pixels, frame, width, height);
    }

    return (long long)tex0;
}

/* The frame under a level's pause menu, as Going Commando's (rac2/host/picture.c, func_002FC8D0 and
 * func_002FC990, whose instructions Veldin's func_L01_004C5F70 and func_L01_004C6030 are). When
 * the pause menu opens, the game draws the world once more and reads the frame buffer back to main
 * memory (`to`), 64 x 64 tiles of PSMCT24 from its pages (`frame`: the buffer's address in the
 * chip's words, `bytes` its size, the lines times 2048); every frame after it writes those tiles
 * back over the buffer as image transfers in the display list (func_L01_00403C88), darkens them
 * (func_L01_004059C8) and draws the menu over them. The game reads nothing of the tiles but to
 * write them back, so the window keeps its own frame instead: the read is the last frame it drew
 * with its world in, kept as a port picture (openrac_frame_snapshot_world), and the write is that
 * picture drawn over the whole window where the tiles would have landed, so the world under the
 * menu is as sharp and as wide as it was. No frame-buffer address is read or written. */
#define PAUSE_PICTURE 0x52330003u

/* Keeps the last frame drawn with the world in as the pause picture, in place of the game's
 * frame read. */
void func_L01_004C5F70(int to, int frame, int bytes) {
    (void)to;
    (void)frame;
    (void)bytes;
    openrac_frame_snapshot_world(PAUSE_PICTURE);
}

/* Draws the kept pause picture over the whole window, where the game's tile transfers would have
 * landed. */
void func_L01_004C6030(int from, int frame, int bytes) {
    (void)from;
    (void)frame;
    (void)bytes;
    const gaddr at = GREF(gaddr, rac3_ui2d_level().cursor);

    openrac_frame_anchor(at < 0x02000000u ? at : 0);
    openrac_frame_picture(
        PAUSE_PICTURE, NULL, 0x80808080u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE
    );
}
