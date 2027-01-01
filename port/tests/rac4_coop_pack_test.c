/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The packing of the campaign's copies (coop_pack.h): what goes in comes out, and broken bytes are refused
 * without a read or write outside. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/coop_pack.h"

#define CHECK(x) ((x) ? (void)0 : (printf("%s:%d: %s\n", __FILE__, __LINE__, #x), exit(1)))

static unsigned seed = 5;

static unsigned next(void) {
    seed = seed * 1103515245u + 12345u;
    return seed >> 16;
}

/* `size` bytes, each new with a chance of one in `fresh`, else as `far` bytes before. */
static size_t round_trip(size_t size, unsigned fresh, size_t far) {
    uint8_t* in = malloc(size + 1);
    uint8_t* packed = malloc(coop_pack_room(size));
    uint8_t* out = malloc(size + 1);

    for (size_t i = 0; i < size; i++) {
        in[i] = i < far || next() % fresh == 0 ? (uint8_t)next() : in[i - far];
    }

    const size_t small = coop_pack(in, size, packed);

    CHECK(small <= coop_pack_room(size));
    CHECK(coop_unpack(packed, small, out, size));
    CHECK(memcmp(in, out, size) == 0);

    /* Another size than the one packed. */
    CHECK(!coop_unpack(packed, small, out, size + 1));
    CHECK(size == 0 || !coop_unpack(packed, small, out, size - 1));

    /* Cut short, and with a byte changed: refused or wrong, but never outside. */
    for (int i = 0; i < 200 && small > 1; i++) {
        uint8_t* bad = malloc(small);

        memcpy(bad, packed, small);
        bad[next() % small] ^= (uint8_t)(1u << next() % 8);
        (void)coop_unpack(bad, small, out, size);
        (void)coop_unpack(bad, next() % small, out, size);
        free(bad);
    }

    free(in);
    free(packed);
    free(out);
    return small;
}

int main(void) {
    for (size_t size = 0; size < 40; size++) {
        round_trip(size, 2, 1);
        round_trip(size, 1000, 1);
    }

    CHECK(round_trip(1000000, 1000000, 1) < 5000);
    CHECK(round_trip(1000000, 50, 68) < 400000);
    round_trip(300000, 1, 1);
    round_trip(300000, 100, 70000);
    puts("ok");
    return 0;
}
