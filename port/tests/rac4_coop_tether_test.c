/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Link with coop_place.c and coop_heroes.c, discarding unused sections.
 * The tether borrows a pair of slots for the duration of the call. A snapshot between
 * ticks must see the original roster, even when neither endpoint is the first hero. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_heroes.h"
#include "rac4_game.h"

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
gaddr openrac_relocate_low, openrac_relocate_high;

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "tether:%d: %s\n", __LINE__, #x); exit(1); } } while (0)

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

int func_0053F550(gaddr hero) {
    (void)hero;
    return 0;
}

void func_L01_00492D40(gaddr moby);

static int calls, first, last;

/* L01_00492D40:199-202 indexes the two locals by roster position. */
void func_L01_00492D40__game(gaddr moby) {
    struct {
        uint32_t left;
        gaddr players[2];
        uint32_t right;
    } frame = {0xABCD, {0, 0}, 0x1234};
    CHECK(moby == 0x350000);
    ++calls;
    for (unsigned i = 0; i < 10; ++i) {
        gaddr p = GREF(gaddr, HERO_POINTERS + i * 4);
        if (p) {
            CHECK(i < 2);
            frame.players[i] = p;
        }
    }
    CHECK(frame.players[0] == rac4_coop_hero(first));
    CHECK(frame.players[1] == (last < 0 ? 0 : rac4_coop_hero(last)));
    CHECK(frame.left == 0xABCD && frame.right == 0x1234);
}

int main(void) {
    openrac_guest_base = calloc(1, GUEST_RAM_SIZE);
    CHECK(openrac_guest_base);
    for (int n = 1; n <= 4; ++n) {
        unsigned char checkpoint[48];
        GREF(gaddr, 0x21DDA4) = 0x210000;
        GREF(int, 0x210000) = n;
        GREF(int, COOPERATIVE) = n > 1;
        memset(G(HERO_POINTERS - 4), 0xAB, sizeof checkpoint);
        memset(G(HERO_POINTERS), 0, 40);
        for (int i = 0; i < n; ++i) {
            const gaddr p = rac4_coop_hero(i);
            GREF(gaddr, HERO_POINTERS + 4 * i) = p;
            GREF(float, p + HERO_POSITION) = i == 1 ? -10.0f : (float)i;
            GREF(float, p + HERO_HEALTH) = 10.0f;
        }
        memcpy(checkpoint, G(HERO_POINTERS - 4), sizeof checkpoint);
        first = n <= 2 ? 0 : 1;
        last = n == 1 ? -1 : n - 1;
        func_L01_00492D40(0x350000);
        CHECK(!memcmp(checkpoint, G(HERO_POINTERS - 4), sizeof checkpoint));
        memset(G(HERO_POINTERS), 0, 40);
        CHECK(GREF(uint8_t, HERO_POINTERS - 1) == 0xAB && GREF(uint8_t, HERO_POINTERS + 40) == 0xAB);
        memcpy(G(HERO_POINTERS), checkpoint + 4, 40);
        func_L01_00492D40(0x350000);
        CHECK(!memcmp(checkpoint, G(HERO_POINTERS - 4), sizeof checkpoint));
    }
    CHECK(calls == 8);
    free(openrac_guest_base);
    puts("rac4 coop tether ok");
    return 0;
}
