/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The colours of Bink's films: a brightness for each pixel and two colour differences for each
 * square of four become red, green and blue. The console's routines are written by hand with
 * operations on 128 bits, so the decompilation has no C for them. A call does two lines of the
 * picture, in groups of four pixels. */
#include "ee_helpers.h"

/* Where the picture being converted is (Bink's `S`). */
typedef struct {
    unsigned char* line;
    unsigned char* next_line;
    const unsigned char* light;
    const unsigned char* next_light;
    const unsigned char* blue;
    const unsigned char* red;
    const unsigned char* alpha;
    const unsigned char* next_alpha;
} Picture;

extern Picture S;

/* The routines' numbers in the executable: the darkest light and the scale of the light, in
 * 1/16384; then what each colour difference, in 1/8192, gives a colour. The differences count
 * from 128. */
extern const unsigned char D_01F21E60[8];
extern const short D_01F21E68[4];
extern const short D_01F21E78[4];

enum {
    GREEN_OF_BLUE,
    GREEN_OF_RED,
    BLUE_OF_BLUE,
    RED_OF_RED,
    MIDDLE = 128
};

static __inline__ int Clamp(int colour) {
    return colour < 0 ? 0 : colour > 255 ? 255 : colour;
}

/* A pixel as red, green and blue from the lowest byte up. */
static __inline__ unsigned int Pixel(int light, int blue, int red) {
    const int above = light - D_01F21E60[0];
    const int scaled = above > 0 ? above * D_01F21E68[0] >> 14 : 0;
    const int green =
        (blue * D_01F21E78[GREEN_OF_BLUE] >> 13) + (red * D_01F21E78[GREEN_OF_RED] >> 13);

    return Clamp(scaled + (red * D_01F21E78[RED_OF_RED] >> 13)) | Clamp(scaled + green) << 8
           | Clamp(scaled + (blue * D_01F21E78[BLUE_OF_BLUE] >> 13)) << 16;
}

/* How many groups a call does: the last one is done whatever the number says. */
static __inline__ int Groups(int groups) {
    return groups > 1 ? groups : 1;
}

/* What a routine writes for a pixel. */
enum {
    PLAIN,      /* 32 bits, the highest 8 of them 0 */
    WITH_ALPHA, /* 32 bits, the highest 8 of them the picture's own alpha */
    PACKED      /* 16 bits: 5 for each colour, the highest bit 0 */
};

/* Writes pixel `at` of a line. */
static __inline__ void Put(
    unsigned char* line, int at, unsigned int pixel, const unsigned char* alpha, int kind
) {
    if (kind == PACKED) {
        ((unsigned short*)line)[at] =
            (pixel >> 3 & 0x1F) | (pixel >> 6 & 0x3E0) | (pixel >> 9 & 0x7C00);
    } else {
        ((unsigned int*)line)[at] = kind == WITH_ALPHA ? pixel | alpha[at] << 24 : pixel;
    }
}

/* Does the next groups of the two lines. */
static __inline__ void Convert(int groups, int kind) {
    unsigned char *line = S.line, *next_line = S.next_line;
    const unsigned char *light = S.light, *next_light = S.next_light;
    const unsigned char *blues = S.blue, *reds = S.red;
    const unsigned char *alpha = S.alpha, *next_alpha = S.next_alpha;
    const int pixels = Groups(groups) * 4;
    const int bytes = kind == PACKED ? pixels * 2 : pixels * 4;
    int i;

    for (i = 0; i < pixels; i++) {
        const int blue = blues[i / 2] - MIDDLE;
        const int red = reds[i / 2] - MIDDLE;

        Put(line, i, Pixel(light[i], blue, red), alpha, kind);
        Put(next_line, i, Pixel(next_light[i], blue, red), next_alpha, kind);
    }

    S.line += bytes;
    S.next_line += bytes;
    S.light += pixels;
    S.next_light += pixels;
    S.blue += pixels / 2;
    S.red += pixels / 2;

    /* Only one routine reads the alpha. */
    if (kind == WITH_ALPHA) {
        S.alpha += pixels;
        S.next_alpha += pixels;
    }
}

/* 0x01EB1AB0. */
void YUV_32_4x2_even(int groups) {
    Convert(groups, PLAIN);
}

/* 0x01EB1E20. */
void YUV_32a_4x2_even(int groups) {
    Convert(groups, WITH_ALPHA);
}

/* 0x01EB2250. */
void YUV_16_4x2_even(int groups) {
    Convert(groups, PACKED);
}
