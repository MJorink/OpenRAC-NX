/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_pack.h. The packed form is a row of steps. Each: a byte with the number of plain
 * bytes in its upper half and the run's length less four in its lower, 15 meaning that bytes
 * follow which add up to the rest, the last of them below 255; the plain bytes; the run's
 * distance, 2 bytes, and what is left of its length. The last step has plain bytes only. */
#include "openrac/coop_pack.h"

#include <string.h>

#define SHORTEST 4
#define FARTHEST 0xFFFF
#define TABLE_BITS 14

size_t coop_pack_room(size_t size) {
    return size + size / 255 + 16;
}

static uint32_t word_at(const uint8_t* p) {
    uint32_t v;

    memcpy(&v, p, 4);
    return v;
}

static uint8_t* put_rest(uint8_t* out, size_t rest) {
    for (; rest >= 255; rest -= 255) {
        *out++ = 255;
    }

    *out++ = (uint8_t)rest;
    return out;
}

/* One step: `plain` bytes at `from`, then a run of `length` from `distance` before; a length of
 * 0 for the last. */
static uint8_t* put_step(
    uint8_t* out, const uint8_t* from, size_t plain, size_t distance, size_t length
) {
    const size_t run = length ? length - SHORTEST : 0;

    *out++ = (uint8_t)((plain < 15 ? plain : 15) << 4 | (run < 15 ? run : 15));

    if (plain >= 15) {
        out = put_rest(out, plain - 15);
    }

    memcpy(out, from, plain);
    out += plain;

    if (length) {
        *out++ = (uint8_t)distance;
        *out++ = (uint8_t)(distance >> 8);

        if (run >= 15) {
            out = put_rest(out, run - 15);
        }
    }

    return out;
}

size_t coop_pack(const uint8_t* in, size_t size, uint8_t* out) {
    static uint32_t table[1 << TABLE_BITS]; /* a place + 1 for each hash of four bytes */
    uint8_t* const start = out;
    size_t plain = 0, at = 0;

    memset(table, 0, sizeof table);

    while (size >= SHORTEST && at <= size - SHORTEST) {
        uint32_t* const slot = &table[word_at(in + at) * 2654435761u >> (32 - TABLE_BITS)];
        const size_t before = *slot;

        *slot = (uint32_t)at + 1;

        if (before == 0 || at + 1 - before > FARTHEST
            || word_at(in + before - 1) != word_at(in + at)) {
            at++;
            continue;
        }

        const size_t distance = at + 1 - before;
        size_t length = SHORTEST;

        while (at + length < size && in[at + length] == in[at + length - distance]) {
            length++;
        }

        out = put_step(out, in + plain, at - plain, distance, length);
        at += length;
        plain = at;
    }

    return (size_t)(put_step(out, in + plain, size - plain, 0, 0) - start);
}

/* The rest of a length whose half byte was full. Returns 0 when the bytes end in it. */
static int get_rest(const uint8_t** in, const uint8_t* end, size_t* length) {
    uint8_t v;

    do {
        if (*in == end) {
            return 0;
        }

        v = *(*in)++;
        *length += v;
    } while (v == 255);

    return 1;
}

int coop_unpack(const uint8_t* in, size_t size, uint8_t* out, size_t room) {
    const uint8_t* const end = in + size;
    size_t at = 0;

    while (in != end) {
        const uint8_t head = *in++;
        size_t plain = head >> 4, length = (head & 15) + (size_t)SHORTEST;

        if ((plain == 15 && !get_rest(&in, end, &plain)) || plain > (size_t)(end - in)
            || plain > room - at) {
            return 0;
        }

        memcpy(out + at, in, plain);
        in += plain;
        at += plain;

        /* The last step ends with its plain bytes. */
        if (in == end) {
            return at == room;
        }

        if (end - in < 2) {
            return 0;
        }

        const size_t distance = in[0] | (size_t)in[1] << 8;

        in += 2;

        if (((head & 15) == 15 && !get_rest(&in, end, &length)) || distance == 0 || distance > at
            || length > room - at) {
            return 0;
        }

        for (size_t i = 0; i < length; i++, at++) {
            out[at] = out[at - distance];
        }
    }

    return 0;
}
