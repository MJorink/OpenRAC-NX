/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's big numbers of the online log-in, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/net/01EAD714.c, 01EADA00.c, 01EADE5C.c and 01EADFBC.c). A number is 128 words, the least significant first. */
#include "common.h"

#define WORDS 128

extern u32 func_01EAD5D8(void *);         /* the bits in use */
extern s32 func_01EAD64C(void *, void *); /* a > b */

static u32 used_words(void *number) {
    return (func_01EAD5D8(number) + 31) >> 5;
}

static void copy_number(u32 *to, const u32 *from) {
    s32 i;

    for (i = 0; i < WORDS; i++) {
        to[i] = from[i];
    }
}

/* Adds one word and carries as far as it goes. */
static void add_word(u32 *at, u32 word) {
    do {
        *at += word;
        word = *at < word;
        at++;
    } while (word != 0);
}

/* The low word of a * b + add; its high word goes to *high. */
static u32 multiply_add(u32 a, u32 b, u32 add, u32 *high) {
    u64 product = (u64)a * b + add;

    *high = product >> 32;
    return (u32)product;
}

/* number >>= bits */
void func_01EAD714(u32 *number, u32 bits) {
    u32 words = bits >> 5;
    u32 shift = bits & 31;
    u32 left = WORDS;
    u32 word = number[words];
    u32 *from = number + words + 1;

    while (left > words + 1 && number[left - 1] == 0) {
        left--;
    }
    for (left--; left != words; left--) {
        u32 next = *from++;

        *number++ = (u32)((((u64)next << 32) | word) >> shift);
        word = next;
    }
    *number = word >> shift;
    for (; left != 0; left--) {
        *++number = 0;
    }
}

/* a -= b */
void func_01EADA00(u32 *a, const u32 *b) {
    s64 difference = 0;
    s32 i;

    for (i = 0; i < WORDS; i++) {
        difference += (s64)a[i] - b[i];
        a[i] = (u32)difference;
        difference >>= 32;
    }
}

/* product = a * b, for factors of up to 64 words */
void func_01EADE5C(u32 *product, u32 *a, u32 *b) {
    u32 a_words = used_words(a);
    u32 b_words = used_words(b);
    u32 sum[WORDS] = {0};
    u32 i, j;

    for (i = 0; i < a_words; i++) {
        for (j = 0; j < b_words; j++) {
            u32 high;

            sum[i + j] = multiply_add(a[i], b[j], sum[i + j], &high);
            add_word(&sum[i + j + 1], high);
        }
    }
    copy_number(product, sum);
}

/* The Montgomery product: out = a * b / 2^(32 * the modulus's words) mod modulus. inverse is -1 / modulus mod 2^32. */
void func_01EADFBC(u32 *out, const u32 *a, const u32 *b, u32 *modulus, u32 inverse) {
    u32 words = used_words(modulus);
    u32 sum[WORDS] = {0};
    u32 i, j;

    for (i = 0; i < words; i++) {
        u32 factor;

        for (j = 0; j < words; j++) {
            u32 high;

            sum[j] = multiply_add(a[j], b[i], sum[j], &high);
            add_word(&sum[j + 1], high);
        }

        /* Adding this multiple of the modulus makes the lowest word zero: the sum moves down by it. */
        factor = sum[0] * inverse;
        for (j = 0; j < words; j++) {
            u32 high;
            u32 low = multiply_add(modulus[j], factor, sum[j], &high);

            if (j != 0) {
                sum[j - 1] = low;
            }
            add_word(&sum[j + 1], high);
        }
        if (words != 0) {
            sum[words - 1] = sum[words];
        }
        sum[words] = sum[words + 1];
        sum[words + 1] = 0;
    }
    if (func_01EAD64C(sum, modulus)) {
        func_01EADA00(sum, modulus);
    }
    copy_number(out, sum);
}
