/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Two hand-written loops of the network library, in C: the comparison its RSA needs and its stream
 * cipher's decryption. */
#include "common.h"

/* Whether one number of 128 words, the lowest first, is at least another. */
s32 func_01EAD6AC(const u32 *a, const u32 *b) {
    s32 k;

    for (k = 127; k >= 0; k--) {
        if (a[k] != b[k]) {
            return a[k] > b[k];
        }
    }

    return 1;
}

/* The cipher's state: bytes done so far, two indexes and the table of all bytes. */
typedef struct {
    s32 done;
    u8 i;
    u8 pad05[3];
    u8 j;
    u8 pad09[3];
    u8 table[256];
} Cipher;

/* Decrypts `count` bytes (at least one) in place. The first index goes five a byte, and what each
 * byte becomes moves the second on. */
void func_01EAE4F0(Cipher *cipher, u8 *data, s32 count) {
    u8 i = cipher->i;
    u8 j = cipher->j;

    cipher->done += count;

    do {
        u8 a, b;

        i += 5;
        a = cipher->table[i];
        j += a;
        b = cipher->table[j];
        cipher->table[j] = a;
        cipher->table[i] = b;
        *data ^= cipher->table[(u8)(a + b)];
        j += cipher->table[*data];
        data++;
    } while (--count != 0);

    cipher->i = i;
    cipher->j = j;
}
