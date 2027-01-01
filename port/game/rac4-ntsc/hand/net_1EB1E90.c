/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The online library's MD5 step (hand-written assembly), in C, from RFC 1321. */
#include "common.h"

/* The digest's state so far, and at 0x18 the block to add. */
typedef struct {
    u32 state[4];
    u32 pad10[2];
    u32 block[16];
} Digest;

/* The four rounds' ways to mix three words. */
#define F(x, y, z) (((x) & (y)) | (~(x) & (z)))
#define G(x, y, z) (((x) & (z)) | ((y) & ~(z)))
#define H(x, y, z) ((x) ^ (y) ^ (z))
#define I(x, y, z) ((y) ^ ((x) | ~(z)))

/* One step: the word of the block, the step's number (from the sines) and how far the sum turns. */
#define STEP(mix, a, b, c, d, word, sine, turn)                                                    \
    a += mix(b, c, d) + digest->block[word] + sine;                                                \
    a = (a << turn | a >> (32 - turn)) + b;

/* Mixes the block into the state. */
void func_01EB1E90(Digest *digest) {
    u32 a = digest->state[0];
    u32 b = digest->state[1];
    u32 c = digest->state[2];
    u32 d = digest->state[3];

    STEP(F, a, b, c, d, 0, 0xD76AA478, 7)
    STEP(F, d, a, b, c, 1, 0xE8C7B756, 12)
    STEP(F, c, d, a, b, 2, 0x242070DB, 17)
    STEP(F, b, c, d, a, 3, 0xC1BDCEEE, 22)
    STEP(F, a, b, c, d, 4, 0xF57C0FAF, 7)
    STEP(F, d, a, b, c, 5, 0x4787C62A, 12)
    STEP(F, c, d, a, b, 6, 0xA8304613, 17)
    STEP(F, b, c, d, a, 7, 0xFD469501, 22)
    STEP(F, a, b, c, d, 8, 0x698098D8, 7)
    STEP(F, d, a, b, c, 9, 0x8B44F7AF, 12)
    STEP(F, c, d, a, b, 10, 0xFFFF5BB1, 17)
    STEP(F, b, c, d, a, 11, 0x895CD7BE, 22)
    STEP(F, a, b, c, d, 12, 0x6B901122, 7)
    STEP(F, d, a, b, c, 13, 0xFD987193, 12)
    STEP(F, c, d, a, b, 14, 0xA679438E, 17)
    STEP(F, b, c, d, a, 15, 0x49B40821, 22)

    STEP(G, a, b, c, d, 1, 0xF61E2562, 5)
    STEP(G, d, a, b, c, 6, 0xC040B340, 9)
    STEP(G, c, d, a, b, 11, 0x265E5A51, 14)
    STEP(G, b, c, d, a, 0, 0xE9B6C7AA, 20)
    STEP(G, a, b, c, d, 5, 0xD62F105D, 5)
    STEP(G, d, a, b, c, 10, 0x02441453, 9)
    STEP(G, c, d, a, b, 15, 0xD8A1E681, 14)
    STEP(G, b, c, d, a, 4, 0xE7D3FBC8, 20)
    STEP(G, a, b, c, d, 9, 0x21E1CDE6, 5)
    STEP(G, d, a, b, c, 14, 0xC33707D6, 9)
    STEP(G, c, d, a, b, 3, 0xF4D50D87, 14)
    STEP(G, b, c, d, a, 8, 0x455A14ED, 20)
    STEP(G, a, b, c, d, 13, 0xA9E3E905, 5)
    STEP(G, d, a, b, c, 2, 0xFCEFA3F8, 9)
    STEP(G, c, d, a, b, 7, 0x676F02D9, 14)
    STEP(G, b, c, d, a, 12, 0x8D2A4C8A, 20)

    STEP(H, a, b, c, d, 5, 0xFFFA3942, 4)
    STEP(H, d, a, b, c, 8, 0x8771F681, 11)
    STEP(H, c, d, a, b, 11, 0x6D9D6122, 16)
    STEP(H, b, c, d, a, 14, 0xFDE5380C, 23)
    STEP(H, a, b, c, d, 1, 0xA4BEEA44, 4)
    STEP(H, d, a, b, c, 4, 0x4BDECFA9, 11)
    STEP(H, c, d, a, b, 7, 0xF6BB4B60, 16)
    STEP(H, b, c, d, a, 10, 0xBEBFBC70, 23)
    STEP(H, a, b, c, d, 13, 0x289B7EC6, 4)
    STEP(H, d, a, b, c, 0, 0xEAA127FA, 11)
    STEP(H, c, d, a, b, 3, 0xD4EF3085, 16)
    STEP(H, b, c, d, a, 6, 0x04881D05, 23)
    STEP(H, a, b, c, d, 9, 0xD9D4D039, 4)
    STEP(H, d, a, b, c, 12, 0xE6DB99E5, 11)
    STEP(H, c, d, a, b, 15, 0x1FA27CF8, 16)
    STEP(H, b, c, d, a, 2, 0xC4AC5665, 23)

    STEP(I, a, b, c, d, 0, 0xF4292244, 6)
    STEP(I, d, a, b, c, 7, 0x432AFF97, 10)
    STEP(I, c, d, a, b, 14, 0xAB9423A7, 15)
    STEP(I, b, c, d, a, 5, 0xFC93A039, 21)
    STEP(I, a, b, c, d, 12, 0x655B59C3, 6)
    STEP(I, d, a, b, c, 3, 0x8F0CCC92, 10)
    STEP(I, c, d, a, b, 10, 0xFFEFF47D, 15)
    STEP(I, b, c, d, a, 1, 0x85845DD1, 21)
    STEP(I, a, b, c, d, 8, 0x6FA87E4F, 6)
    STEP(I, d, a, b, c, 15, 0xFE2CE6E0, 10)
    STEP(I, c, d, a, b, 6, 0xA3014314, 15)
    STEP(I, b, c, d, a, 13, 0x4E0811A1, 21)
    STEP(I, a, b, c, d, 4, 0xF7537E82, 6)
    STEP(I, d, a, b, c, 11, 0xBD3AF235, 10)
    STEP(I, c, d, a, b, 2, 0x2AD7D2BB, 15)
    STEP(I, b, c, d, a, 9, 0xEB86D391, 21)

    digest->state[0] += a;
    digest->state[1] += b;
    digest->state[2] += c;
    digest->state[3] += d;
}
