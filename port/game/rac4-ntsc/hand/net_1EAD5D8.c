/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The online library's hand-written loops, in C: part of its big numbers' arithmetic (the RSA keys'), its stream
 * cipher's encryption, and the byte order of its hashes' blocks. */
#include "common.h"

#define WORDS 128 /* 4096 bits, the lowest word first */

extern void func_01EADE5C(u32 *out, const u32 *a, const u32 *b); /* out = a * b */

/* How many bits a number has; of 0 it says 32. */
s32 func_01EAD5D8(const u32 *number) {
    s32 top = WORDS - 1;
    s32 bits = 32;

    while (number[top] == 0) {
        if (--top < 0) {
            return 32;
        }
    }
    while (number[top] >> (bits - 1) == 0) {
        bits--;
    }
    return top * 32 + bits;
}

/* Whether a > b. */
s32 func_01EAD64C(const u32 *a, const u32 *b) {
    s32 i;

    for (i = WORDS - 1; i >= 0; i--) {
        if (a[i] != b[i]) {
            return a[i] > b[i];
        }
    }
    return 0;
}

/* a += b; what leaves the highest word is lost. */
void func_01EAD988(u32 *a, const u32 *b) {
    u64 carry = 0;
    s32 i;

    for (i = 0; i < WORDS; i++) {
        carry += (u64)a[i] + b[i];
        a[i] = (u32)carry;
        carry >>= 32;
    }
}

/* Whether a >= b, of the lowest count words of both. */
static s32 not_less(const u32 *a, const u32 *b, s32 count) {
    s32 i;

    for (i = count - 1; i >= 0; i--) {
        if (a[i] != b[i]) {
            return a[i] > b[i];
        }
    }
    return 1;
}

/* a -= b over count words. */
static void subtract(u32 *a, const u32 *b, s32 count) {
    s64 borrow = 0;
    s32 i;

    for (i = 0; i < count; i++) {
        borrow += (s64)a[i] - b[i];
        a[i] = (u32)borrow;
        borrow >>= 32;
    }
}

/* to = from << shift, which fits. */
static void shift_left(u32 *to, const u32 *from, s32 shift) {
    s32 skip = shift >> 5;
    s32 i;

    for (i = WORDS - 1; i >= 0; i--) {
        u64 high = i >= skip ? from[i - skip] : 0;
        u64 low = i > skip ? from[i - skip - 1] : 0;

        to[i] = (u32)((high << 32 | low) << (shift & 31) >> 32);
    }
}

/* number >>= 1 */
static void halve(u32 *number) {
    s32 i;

    for (i = 0; i < WORDS; i++) {
        number[i] = number[i] >> 1 | (i + 1 < WORDS ? number[i + 1] << 31 : 0);
    }
}

/* number %= modulus, which is not 0: takes off the modulus times each power of two that fits, the highest first.
 * Retail shifts by all the bits a subtraction took off at once. When those are several words, which keys and texts
 * do not have, it loses the top of the shifted modulus and mostly never ends; this rest is right (as Up Your
 * Arsenal's func_0015C688, which has 32 words). */
void func_01EADA78(u32 *number, const u32 *modulus) {
    u32 shifted[WORDS];
    s32 bits = func_01EAD5D8(number);
    s32 over = bits - func_01EAD5D8(modulus);
    s32 count = (bits + 31) >> 5;

    if (over < 0) {
        return;
    }
    shift_left(shifted, modulus, over);
    for (; over >= 0; over--) {
        if (not_less(number, shifted, count)) {
            subtract(number, shifted, count);
        }
        halve(shifted);
    }
}

/* out = a * b % modulus */
void func_01EADF8C(u32 *out, const u32 *a, const u32 *b, const u32 *modulus) {
    func_01EADE5C(out, a, b);
    func_01EADA78(out, modulus);
}

/* The cipher's state: bytes done so far, two indexes and the table of all bytes (net_1EAD6AC.c has the decryption). */
typedef struct {
    s32 done;
    u8 i;
    u8 pad05[3];
    u8 j;
    u8 pad09[3];
    u8 table[256];
} Cipher;

/* Encrypts count bytes (at least one) in place. The first index goes five a byte, and what each byte was moves the
 * second on. */
void func_01EAE460(Cipher *cipher, u8 *data, s32 count) {
    u8 i = cipher->i;
    u8 j = cipher->j;

    cipher->done += count;
    do {
        u8 plain = *data;
        u8 a, b;

        i += 5;
        a = cipher->table[i];
        j += a;
        b = cipher->table[j];
        cipher->table[j] = a;
        cipher->table[i] = b;
        *data = plain ^ cipher->table[(u8)(a + b)];
        j += cipher->table[plain];
        data++;
    } while (--count != 0);
    cipher->i = i;
    cipher->j = j;
}

/* Turns round the bytes of each word of a block, eight bytes at a time and at least eight. */
void func_01EB0C70(u32 *words, s32 bytes) {
    do {
        s32 k;

        for (k = 0; k < 2; k++) {
            u32 word = *words;

            *words++ = word >> 24 | (word >> 8 & 0xFF00) | (word << 8 & 0xFF0000) | word << 24;
        }
        bytes -= 8;
    } while (bytes > 0);
}
