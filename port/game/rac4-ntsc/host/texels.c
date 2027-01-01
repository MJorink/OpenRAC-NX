/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The textures of the object classes Deadlocked loads on top of a level's (0x004640A0). Its files
 * hold them in rows, while a level's own lie in the order the console's video memory keeps 8-bit
 * texels in, which uploads faster. The game turns one into the other by writing the rows as 8-bit
 * texels and reading the same memory back as 32-bit ones; here they are put in that order at once.
 * The port reads them as it does a level's (common/frontend/ui_images.cpp, untiled). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/guest.h"

int func_00461440(gaddr texels, int base, int width, int height);

/* Where texel (x, y) of a picture `width` texels wide is stored. A block of 16 by 16 texels takes
 * 32 bytes in each of 8 stored rows, which are 2 * width bytes long. Two stored rows hold four rows
 * of texels: the first the even two, the second the odd two, a byte of each in turn, and every
 * other half of a row starts four columns on. */
static size_t stored_at(size_t x, size_t y, size_t width) {
    const size_t block = (y & ~(size_t)15) * width + (x & ~(size_t)15) * 2;
    const size_t row = ((y & 15) >> 2) * 2 + (y & 1);
    const size_t turn = (((y + 2) >> 2) & 1) * 4;
    const size_t column = ((x + turn) & 7) * 4;

    return block + row * width * 2 + column + ((y >> 1) & 1) + ((x >> 2) & 2);
}

/* 0x00461440: puts the texels at `texels` in the stored order, in place. `base` is not read on the
 * disc either. The result is what the last library call leaves, which nothing reads. */
int func_00461440(gaddr texels, int base, int width, int height) {
    (void)base;

    /* A side shorter than a block (the half of a 16 texel picture) fills no block, and the console's
     * result has bytes of what was in its memory before. It stays as it is. */
    if (width < 16 || height < 16) {
        return 0;
    }

    const size_t across = (size_t)width, bytes = across * (size_t)height;
    uint8_t* rows = malloc(bytes);

    if (rows == NULL) {
        return 0;
    }

    memcpy(rows, G(texels), bytes);

    uint8_t* stored = G(texels);

    for (size_t y = 0; y < (size_t)height; ++y) {
        for (size_t x = 0; x < across; ++x) {
            const size_t at = stored_at(x, y, across);

            /* The sides are powers of two on the disc; another picture's last rows may fall outside. */
            if (at < bytes) {
                stored[at] = rows[y * across + x];
            }
        }
    }

    free(rows);
    return 0;
}
