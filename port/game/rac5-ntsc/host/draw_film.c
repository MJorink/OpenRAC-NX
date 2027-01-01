/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' films for the window. The game's own player decodes each picture in bands and sends
 * every band straight to the chip, under the text that it then draws. The bands are put together
 * here, and the picture goes to the window as a port picture (openrac/frame.h), as the movies of
 * the other games do.
 *
 * The films are 16:9, squeezed across. The console shows them so on the whole of a 16:9
 * television, and between black bars on a 4:3 one. In the window's picture they are 16:9
 * wherever it is wider than 4:3, as large as fits. */
#include <string.h>

#include "draw.h"
#include "game_protos.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"

/* The originals (libraries.tsv). The menu has another one that shows the frame. */
void func_L00_00F9E6E8__game(unsigned int colour);
void func_L01_00D70930__game(
    gaddr packet,
    unsigned int place,
    int band,
    unsigned int pixels,
    unsigned int width,
    unsigned int height
);
void func_L01_00DEC7C8__game(unsigned int colour);

/* The port picture that a film is drawn from. */
#define FILM_PICTURE 0x464D5635u /* 'FMV5' */

/* The picture that the game shows while a film plays. It has more lines than the game's others. */
enum {
    FILM_WIDTH = RAC5_SCREEN_WIDTH,
    FILM_HEIGHT = 448,
    BAND_HEIGHT = 56,
    PIXEL_BYTES = 4,
    LINE_BYTES = FILM_WIDTH * PIXEL_BYTES,
    ALPHA_OPAQUE = 0x80
};

/* On a 4:3 screen the game leaves so many lines black over a film, and under it. */
#define FILM_BORDER 64.0f

/* How many times wider than the game's 4:3 a film is. */
#define FILM_WIDER (4.0f / 3.0f)

static uint8_t s_pixels[FILM_HEIGHT * LINE_BYTES];

/* Whether a picture was decoded since the last frame. */
static int s_waiting;

/* How bright the frame is shown: ALPHA_OPAQUE for all of it. */
static uint32_t s_brightness = ALPHA_OPAQUE;

/* Keeps band `band` of the film's picture: `width` by `height` pixels at `pixels`. */
static void take_band(int band, gaddr pixels, unsigned int width, unsigned int height) {
    const unsigned int first = (unsigned int)band * BAND_HEIGHT;
    const unsigned int columns = width < FILM_WIDTH ? width : FILM_WIDTH;

    /* The band's lines, as far as the picture has them. */
    for (unsigned int y = 0; y < height && first + y < FILM_HEIGHT; ++y) {
        uint8_t* line = s_pixels + (first + y) * LINE_BYTES;

        memcpy(line, G(pixels + y * width * PIXEL_BYTES), (size_t)columns * PIXEL_BYTES);

        /* The decoder writes no alpha. */
        for (unsigned int x = 0; x < columns; ++x) {
            line[x * PIXEL_BYTES + 3] = ALPHA_OPAQUE;
        }
    }

    s_waiting = 1;
}

/* Keeps the grey `colour` that the finished frame is shown in: a film fades to black with it. */
static void take_brightness(unsigned int colour) {
    const uint32_t half = colour >> 1 & 0x7F;

    s_brightness = half == 0x7F ? ALPHA_OPAQUE : half;
}

/* The lines that stay black over the film, and under it. */
static float border(void) {
    const float wider = openrac_game_picture_wider();

    /* The game's own shape has the game's own bars. */
    if (wider <= 1.0f) {
        return FILM_BORDER;
    }

    /* A picture as wide as the film or wider has none. */
    return wider < FILM_WIDER ? FILM_HEIGHT * 0.5f * (1.0f - wider / FILM_WIDER) : 0.0f;
}

/* The columns that stay black at each side of the film, of a picture wider than it. */
static float side(void) {
    const float wider = openrac_game_picture_wider();

    return wider > FILM_WIDER ? FILM_WIDTH * 0.5f * (1.0f - FILM_WIDER / wider) : 0.0f;
}

int rac5_film_begin(void) {
    const float left = side();
    const float top = border();
    /* Of the whole picture, however wide, 512 by 448. */
    const float rect[4] = {left, top, FILM_WIDTH - left, FILM_HEIGHT - top};

    if (!s_waiting) {
        return 0;
    }

    s_waiting = 0;
    openrac_frame_screen(FILM_WIDTH, FILM_HEIGHT);
    openrac_frame_fill(NULL, 0x80000000u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE);
    openrac_frame_picture_set(FILM_PICTURE, s_pixels, FILM_WIDTH, FILM_HEIGHT);
    openrac_frame_picture(
        FILM_PICTURE, rect, 0x80808080u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE
    );

    return 1;
}

void rac5_film_place(openrac_game_ui_item* item) {
    const float top = border();
    const float scale = (FILM_HEIGHT - 2.0f * top) / FILM_HEIGHT;
    /* The game's 2D keeps to the middle of the picture, and this one has more lines. */
    const float lower = (FILM_HEIGHT - RAC5_SCREEN_HEIGHT) / 2.0f;

    item->screen_height = FILM_HEIGHT;

    for (int i = 0; i < 4; ++i) {
        item->y[i] = top + (item->y[i] + lower) * scale;
    }
}

void rac5_film_end(void) {
    if (s_brightness < ALPHA_OPAQUE) {
        openrac_frame_fill(
            NULL, (ALPHA_OPAQUE - s_brightness) << 24, OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE
        );
    }
}

void rac5_film_forget(void) {
    s_waiting = 0;
    s_brightness = ALPHA_OPAQUE;
}

/* Appends the transfer of one band to a packet. */
void func_L01_00D70930(
    gaddr packet,
    unsigned int place,
    int band,
    unsigned int pixels,
    unsigned int width,
    unsigned int height
) {
    take_band(band, pixels, width, height);
    func_L01_00D70930__game(packet, place, band, pixels, width, height);
}

/* Sends a film's frame and shows it in `colour`. */
void func_L00_00F9E6E8(unsigned int colour) {
    take_brightness(colour);
    func_L00_00F9E6E8__game(colour);
}

void func_L01_00DEC7C8(unsigned int colour) {
    take_brightness(colour);
    func_L01_00DEC7C8__game(colour);
}
