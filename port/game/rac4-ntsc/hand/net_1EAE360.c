/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's cipher and hash of the online log-in, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/net/01EAE360.c and 01EAED20.c). Both are published algorithms: a cipher of RC4's kind and SHA-1 (FIPS 180-1). */
#include "common.h"

typedef struct {
    u32 count[3];
    u8 box[256];
} Cipher;

/* One pass over the box: entry after entry in steps of `step`, each changes places with the one the key leads to. The
 * key's size is a power of two. */
static void mix_box(u8 *box, const u8 *key, u32 key_size, u32 step) {
    u32 at = 0, other = 0, k = 0;

    do {
        u8 held = box[at];

        other = (other + key[k] + held) & 0xFF;
        box[at] = box[other];
        box[other] = held;
        k = (k + 1) & (key_size - 1);
        at = (at + step) & 0xFF;
    } while (at != 0);
}

/* Sets up the cipher with a word and a key of 64 bytes. */
void func_01EAE360(Cipher *cipher, const u8 *key, u32 word) {
    s32 i;

    for (i = 0; i < 256; i++) {
        cipher->box[i] = 255 - i;
    }
    mix_box(cipher->box, (const u8 *)&word, 4, 5);
    mix_box(cipher->box, key, 64, 3);
    cipher->count[0] = 0;
    cipher->count[1] = 0;
    cipher->count[2] = 0;
}

typedef struct {
    u32 block[16];
    u32 hash[5];
} Sha1;

static u32 rotate_left(u32 x, s32 bits) {
    return x << bits | x >> (32 - bits);
}

/* Adds the block to the hash. The block's words are used up: they end as the last sixteen of the schedule. */
void func_01EAED20(Sha1 *sha) {
    u32 *w = sha->block;
    u32 a = sha->hash[0], b = sha->hash[1], c = sha->hash[2], d = sha->hash[3], e = sha->hash[4];
    s32 i;

    for (i = 0; i < 80; i++) {
        u32 mixed, next;

        if (i >= 16) {
            w[i & 15] = rotate_left(w[i & 15] ^ w[(i + 2) & 15] ^ w[(i + 8) & 15] ^ w[(i + 13) & 15], 1);
        }
        if (i < 20) {
            mixed = ((b & c) | (~b & d)) + 0x5A827999;
        } else if (i < 40) {
            mixed = (b ^ c ^ d) + 0x6ED9EBA1;
        } else if (i < 60) {
            mixed = ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC;
        } else {
            mixed = (b ^ c ^ d) + 0xCA62C1D6;
        }
        next = rotate_left(a, 5) + mixed + e + w[i & 15];
        e = d;
        d = c;
        c = rotate_left(b, 30);
        b = a;
        a = next;
    }
    sha->hash[0] += a;
    sha->hash[1] += b;
    sha->hash[2] += c;
    sha->hash[3] += d;
    sha->hash[4] += e;
}
