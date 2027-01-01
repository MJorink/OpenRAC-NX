/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A case of discgate.py: one function of the game as hostgen wrote it, in a shared object with this
 * description of it, which discdiff.cpp (built once, with DISCDIFF_LINKED) loads and runs beside the
 * disc's instructions. discdiff.py compiles its test program anew for each function; the whole of a
 * game needs this. C and C++ read it. */
#ifndef DISCDIFF_LINKED_H
#define DISCDIFF_LINKED_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A function outside the tested code: its address, its parameters' kinds and its result's: f float,
 * d double, q 64-bit, o 128-bit, v void, w a word, B b H h a byte or halfword (unsigned, signed);
 * x, y (a float) and z (128-bit) one the callee does not read, whose value is not compared. */
typedef struct discdiff_callee {
    uint32_t at;
    const char* kinds;
    char result;
} discdiff_callee;

typedef struct discdiff_case {
    const char* name;
    uint32_t entry, size;
    const char *kinds, *narrow, *args;
    char result;
    const uint32_t (*run)[2]; /* the functions that run for real, the compiler's from `own` on */
    uint32_t runs, own;
    const discdiff_callee* callees;
    uint32_t callee_count;
    const uint32_t* constants;
    uint32_t constant_count;
    const uint32_t* globals;
    uint32_t global_count;
    const uint32_t* formed; /* every address its code forms, functions' too, sorted */
    uint32_t formed_count;
    const uint32_t* pointers; /* the functions it calls that return one, sorted */
    uint32_t pointer_count;
    /* Calls the function with a word for each argument; its result goes to `result`, by words. */
    void (*call)(const uint32_t* arguments, uint32_t* result);
    void* function;
} discdiff_case;

/* A stub's call: `words` of `count` arguments, by the callee's kinds; the result's in `result`. */
void discdiff_call_words(uint32_t at, char result, int count, const uint32_t* words, uint32_t* back);

/* The words a trial's one word stands for in an argument or a result of a kind; returns how many. */
static inline int discdiff_words(char kind, uint32_t word, uint32_t* out) {
    uint32_t mix = word * 0x9E3779B1u;

    out[0] = word;

    switch (kind) {
        case 'B': out[0] = (uint8_t)word; return 1;
        case 'b': out[0] = (uint32_t)(int8_t)word; return 1;
        case 'H': out[0] = (uint16_t)word; return 1;
        case 'h': out[0] = (uint32_t)(int16_t)word; return 1;
        default: break;
    }

    if (kind == 'q') {
        /* Mostly a word as a register holds it, sign-extended, else one that fills all 64 bits. */
        out[1] = (mix >> 30) != 0 ? (uint32_t)((int32_t)word >> 31) : mix ^ (mix >> 15);
        return 2;
    }

    if (kind == 'd') {
        /* The double of the single those bits are, never a denormal. */
        float single;
        double number;
        word &= (word & 0x7F800000u) != 0 ? ~0u : 0x80000000u;
        memcpy(&single, &word, 4);
        number = single;
        memcpy(out, &number, 8);
        return 2;
    }

    if (kind == 'o') {
        for (int i = 0; i < 4; ++i) {
            mix = mix * 0x2545F491u + 0x9E3779B9u;
            const uint32_t bits = mix ^ (mix >> 13);
            const float lane = (float)(int32_t)(bits % 40961u) / 256.0f - 80.0f; /* exact in any rounding */

            if ((word & 3u) == 3u) {
                out[i] = bits;
            } else if ((bits >> 28) == 0) {
                out[i] = 0;
            } else {
                memcpy(&out[i], &lane, 4);
            }
        }

        return 4;
    }

    return 1;
}

#ifdef __cplusplus
}
#endif

#endif
