/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The start of the online library's stream cipher, in C (hand-written assembly in the original). */
#include "common.h"

typedef struct {
    s32 count, x, y;
    u8 table[256];
} Cipher;

/* Fills the table with 255 down to 0 and mixes it with the 64 bytes of the key, in steps of three. */
void func_01EAE2C0(Cipher *cipher, const u8 *key) {
    u8 *table = cipher->table;
    u32 at = 0, other = 0, k = 0;
    s32 i;

    for (i = 0; i < 256; i++) {
        table[i] = 255 - i;
    }

    do {
        u8 a = table[at], b;

        other = (other + key[k] + a) & 0xFF;
        k = (k + 1) & 63;
        b = table[other];
        table[other] = a;
        table[at] = b;
        at = (at + 3) & 0xFF;
    } while (at != 0);

    cipher->count = 0;
    cipher->x = 0;
    cipher->y = 0;
}
