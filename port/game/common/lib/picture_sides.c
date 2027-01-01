/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The window's sides beside a game's full-screen picture (picture_sides.h). */
#include "picture_sides.h"

#include <stddef.h>
#include <string.h>

#include "openrac/frame.h"
#include "openrac/game_host.h"

/* The backdrop: the picture an eighth the size each way, blurred and darkened (BACKDROP_LIGHT of
 * 256). */
#define BACKDROP_SHRINK 8
#define BACKDROP_WIDTH (512 / BACKDROP_SHRINK)
#define BACKDROP_HEIGHT (512 / BACKDROP_SHRINK)
#define BACKDROP_LIGHT 224

/* The backdrop the window holds: its picture's id and hash, and its rows. */
static uint32_t s_backdrop_id;
static int s_backdrop_rows;
static uint32_t s_backdrop_hash;
static uint8_t s_backdrop[BACKDROP_WIDTH * BACKDROP_HEIGHT * 4];

/* Returns an FNV-1a hash of every 61st word of `bytes` bytes at `p`, enough to tell pictures
 * apart. */
static uint32_t picture_hash(const uint8_t* p, uint32_t bytes) {
    uint32_t h = 2166136261u;

    /* Every 61st word stands for the picture, so the hash stays cheap each frame. */
    for (uint32_t k = 0; k < bytes; k += 4u * 61u) {
        uint32_t w;

        memcpy(&w, p + k, sizeof w);
        h = (h ^ w) * 16777619u;
    }

    return h;
}

/* The backdrop from a picture's `lines` rows of `width` pixels, as Going Commando's (rac2/host/picture.c,
 * make_backdrop): each 8 x 8 square averaged, then three passes of a 3-tap box blur each way (about
 * a Gaussian over the picture's 50 pixels), darkened. Its rows. */
static int make_backdrop(const uint8_t* from, int width, int lines) {
    static int sums[BACKDROP_HEIGHT][BACKDROP_WIDTH][3];
    static int pass[BACKDROP_HEIGHT][BACKDROP_WIDTH][3];
    const int across = width / BACKDROP_SHRINK;
    const int rows = (lines + BACKDROP_SHRINK - 1) / BACKDROP_SHRINK;

    /* Each row of backdrop squares, as far as the picture's lines reach. */
    for (int y = 0; y < rows; ++y) {
        /* Each square across the picture's columns. */
        for (int x = 0; x < across; ++x) {
            int r = 0, g = 0, b = 0, n = 0;

            /* Each line of the picture inside this square. */
            for (int py = y * BACKDROP_SHRINK; py < (y + 1) * BACKDROP_SHRINK && py < lines; ++py) {
                const uint8_t* p =
                    from + ((size_t)py * (size_t)width + (size_t)x * BACKDROP_SHRINK) * 4u;

                /* Each pixel of the line inside this square, summed per channel. */
                for (int px = 0; px < BACKDROP_SHRINK; ++px, p += 4, ++n) {
                    r += p[0];
                    g += p[1];
                    b += p[2];
                }
            }

            sums[y][x][0] = r / n;
            sums[y][x][1] = g / n;
            sums[y][x][2] = b / n;
        }
    }

    /* Three passes of the small blur soften the squares into a smooth backdrop. */
    for (int round = 0; round < 3; ++round) {
        /* The horizontal pass over every row. */
        for (int y = 0; y < rows; ++y) {
            /* Each square, mixed with its left and right neighbours, edges repeated. */
            for (int x = 0; x < across; ++x) {
                const int l = x > 0 ? x - 1 : x, r = x + 1 < across ? x + 1 : x;

                /* Each colour channel, weighted 1, 2, 1. */
                for (int c = 0; c < 3; ++c) {
                    pass[y][x][c] = (sums[y][l][c] + sums[y][x][c] * 2 + sums[y][r][c]) / 4;
                }
            }
        }

        /* The vertical pass over every row, edges repeated. */
        for (int y = 0; y < rows; ++y) {
            const int u = y > 0 ? y - 1 : y, d = y + 1 < rows ? y + 1 : y;

            /* Each square of the row. */
            for (int x = 0; x < across; ++x) {
                /* Each colour channel, weighted 1, 2, 1, mixed with the rows above and below. */
                for (int c = 0; c < 3; ++c) {
                    sums[y][x][c] = (pass[u][x][c] + pass[y][x][c] * 2 + pass[d][x][c]) / 4;
                }
            }
        }
    }

    /* The blurred squares are darkened into the backdrop's pixels. */
    for (int y = 0; y < rows; ++y) {
        /* Each square of the row. */
        for (int x = 0; x < across; ++x) {
            uint8_t* p = s_backdrop + ((size_t)y * (size_t)across + (size_t)x) * 4u;

            /* Each colour channel, scaled by BACKDROP_LIGHT out of 256. */
            for (int c = 0; c < 3; ++c) {
                p[c] = (uint8_t)(sums[y][x][c] * BACKDROP_LIGHT / 256);
            }

            p[3] = 0x80;
        }
    }

    return rows;
}

void openrac_picture_sides(uint32_t id, const uint8_t* rgba, int width, int height) {
    /* No sides, or a picture this is not made for. */
    if (openrac_game_picture_wider() <= 1.001f || width < BACKDROP_SHRINK || width > 512
        || width % BACKDROP_SHRINK != 0 || height <= 0
        || height > BACKDROP_HEIGHT * BACKDROP_SHRINK) {
        return;
    }

    const uint32_t hash = picture_hash(rgba, (uint32_t)width * (uint32_t)height * 4u);

    /* The backdrop is made again only when the picture's pixels change. */
    if (s_backdrop_rows == 0 || s_backdrop_id != id || s_backdrop_hash != hash) {
        s_backdrop_rows = make_backdrop(rgba, width, height);
        s_backdrop_id = id;
        s_backdrop_hash = hash;
    }

    openrac_frame_picture_set(id, s_backdrop, width / BACKDROP_SHRINK, s_backdrop_rows);
    openrac_frame_picture(id, NULL, 0x80808080u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE);
}

/* ---- Sides that go on from the picture ---- */

/* How far from the picture's edge, in its pixels, the sides are sharp no more, and what light of 256
 * is left at the edge of a window twice as wide as the picture. */
#define SEAM_SOFT 56
#define SEAM_FAR_LIGHT 112
/* The widest and tallest: 32:9 round a 4:3 picture of 512 by 512. */
#define SEAM_WIDTH_MOST 1408
#define SEAM_HEIGHT_MOST 512

/* The sides made last: their picture's id and hash, and their width. */
static uint32_t s_seam_id, s_seam_hash;
static int s_seam_width;
static uint8_t s_seam[SEAM_WIDTH_MOST * SEAM_HEIGHT_MOST * 4];

/* Channel `c` of the backdrop, `across` squares wide and `rows` high, at (x, y) of its picture,
 * between its squares. */
static int soft_at(int across, int rows, int x, int y, int c) {
    int sx = x - BACKDROP_SHRINK / 2, sy = y - BACKDROP_SHRINK / 2;

    sx = sx < 0 ? 0 : sx;
    sy = sy < 0 ? 0 : sy;

    const int x0 = sx / BACKDROP_SHRINK, y0 = sy / BACKDROP_SHRINK;
    const int x1 = x0 + 1 < across ? x0 + 1 : x0, y1 = y0 + 1 < rows ? y0 + 1 : y0;
    const int fx = sx % BACKDROP_SHRINK, fy = sy % BACKDROP_SHRINK;

    const uint8_t* const top = s_backdrop + (size_t)y0 * (size_t)across * 4u + c;
    const uint8_t* const low = s_backdrop + (size_t)y1 * (size_t)across * 4u + c;
    const int a = top[x0 * 4] * (BACKDROP_SHRINK - fx) + top[x1 * 4] * fx;
    const int b = low[x0 * 4] * (BACKDROP_SHRINK - fx) + low[x1 * 4] * fx;

    return (a * (BACKDROP_SHRINK - fy) + b * fy) / (BACKDROP_SHRINK * BACKDROP_SHRINK);
}

/* The window's whole width of pixels round the picture: past each edge the picture mirrored, softer
 * and darker the further out. */
static void make_seam(const uint8_t* from, int width, int height, int whole) {
    const int rows = make_backdrop(from, width, height), across = width / BACKDROP_SHRINK;
    const int left = (whole - width) / 2;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < whole; ++x) {
            uint8_t* const to = s_seam + ((size_t)y * (size_t)whole + (size_t)x) * 4u;
            const int past = x < left ? left - x : x - (left + width - 1);

            /* The picture itself is drawn over this, but its edge is filtered with it. */
            if (past <= 0) {
                memcpy(to, from + ((size_t)y * (size_t)width + (size_t)(x - left)) * 4u, 3);
                to[3] = 0x80;
                continue;
            }

            int at = x < left ? past - 1 : width - past;

            at = at < 0 ? 0 : at >= width ? width - 1 : at;

            const uint8_t* const p = from + ((size_t)y * (size_t)width + (size_t)at) * 4u;
            const int soft = past < SEAM_SOFT ? past * 256 / SEAM_SOFT : 256;
            const int dark = past * (256 - SEAM_FAR_LIGHT) / (width / 2);
            const int light = dark < 256 - SEAM_FAR_LIGHT ? 256 - dark : SEAM_FAR_LIGHT;

            for (int c = 0; c < 3; ++c) {
                const int blurred = soft_at(across, rows, at, y, c) * 256 / BACKDROP_LIGHT;

                to[c] = (uint8_t)((p[c] * (256 - soft) + blurred * soft) / 256 * light / 256);
            }

            to[3] = 0x80;
        }
    }
}

void openrac_picture_sides_joined(uint32_t id, const uint8_t* rgba, int width, int height) {
    const int whole = (int)((float)width * openrac_game_picture_wider() + 0.5f);

    if (whole <= width) {
        return;
    }

    if (whole > SEAM_WIDTH_MOST || width < BACKDROP_SHRINK || width > 512
        || width % BACKDROP_SHRINK != 0 || height <= 0 || height > SEAM_HEIGHT_MOST) {
        openrac_picture_sides(id, rgba, width, height);
        return;
    }

    const uint32_t hash = picture_hash(rgba, (uint32_t)width * (uint32_t)height * 4u);

    if (s_seam_width != whole || s_seam_id != id || s_seam_hash != hash) {
        make_seam(rgba, width, height, whole);
        s_seam_width = whole;
        s_seam_id = id;
        s_seam_hash = hash;
        /* The backdrop's place was used. */
        s_backdrop_rows = 0;
        openrac_frame_picture_set(id, s_seam, whole, height);
    }

    openrac_frame_picture(id, NULL, 0x80808080u, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE);
}
