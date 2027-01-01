/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The short form of a movement datagram (openrac/net_state.h). Big endian: a zero word, the form,
 * the acks' generation (u8), the acks, then each packet: its length (u16), seat, generation (u8),
 * sequence (u16), DME's flags, the channel and the message. */
#include <string.h>

#include "openrac/net_frame.h"
#include "openrac/net_state.h"

#define FORM_UP 0x81
#define FORM_DOWN 0x82
#define HEAD 6 /* the zero word, the form and a generation */
#define UP_HEAD (HEAD + 8)
#define DOWN_HEAD (HEAD + 3)
#define EVERYBODY 0xFF
#define PACKET_HEAD 6 /* the seat to the channel, after the length */
#define FULL_HEAD (OPENRAC_NET_STAMP + 2)
#define SHORTER (FULL_HEAD - PACKET_HEAD) /* so much less than its full stamp a packet takes, */
#define EXTRA (2 - SHORTER)               /* and its length in front */

/* The newest packet always fits beside every ack. */
_Static_assert(
    UP_HEAD + 2 * OPENRAC_NET_PLAYERS + 2 + OPENRAC_NET_SAMPLE - SHORTER <= OPENRAC_NET_STATE_BODY,
    "a datagram holds the largest packet"
);

static uint32_t word_at(const uint8_t* bytes) {
    openrac_net_reader r = {bytes, 4};

    return (uint32_t)openrac_net_read_i32(&r);
}

static uint16_t half_at(const uint8_t* bytes) {
    return (uint16_t)(bytes[0] << 8 | bytes[1]);
}

static void put_half(uint8_t* out, size_t* n, uint32_t v) {
    out[(*n)++] = (uint8_t)(v >> 8);
    out[(*n)++] = (uint8_t)v;
}

/* The number with these low bits that is nearest to a known one. */
static uint32_t near8(uint32_t known, uint8_t low) {
    return known + (uint32_t)(int8_t)(uint8_t)(low - known);
}

static uint32_t near16(uint32_t known, uint16_t low) {
    return known + (uint32_t)(int16_t)(uint16_t)(low - known);
}

void openrac_net_seat_set(
    struct openrac_net_seat* seat, int32_t session, const struct openrac_net_stream* stream
) {
    const int heard = session && stream->from == session && stream->seen;
    const uint32_t generation = heard ? stream->generation : 0, high = heard ? stream->high : 0;

    if (seat->session != session || seat->generation != generation || seat->high != high) {
        *seat = (struct openrac_net_seat){session, generation, high, 0};
    }
}

static int seat_of(const struct openrac_net_seat* seats, int count, uint32_t session) {
    for (int i = 0; i < count; i++) {
        if ((uint32_t)seats[i].session == session) {
            return i;
        }
    }

    return -1;
}

size_t openrac_net_compact_pack(
    struct openrac_net_repeat* t,
    struct openrac_net_seat* seats,
    int count,
    uint32_t generation,
    uint32_t wanted,
    uint8_t* out,
    size_t capacity,
    int64_t now
) {
    uint32_t acked = 0;
    size_t n = UP_HEAD;

    count = count < OPENRAC_NET_PLAYERS ? count : OPENRAC_NET_PLAYERS;
    memset(out, 0, UP_HEAD);
    out[4] = FORM_UP;
    out[5] = (uint8_t)generation;

    for (int i = 0; i < count; i++) {
        struct openrac_net_seat* seat = &seats[i];

        if (seat->session && seat->generation && seat->generation == generation
            && seat->acks < OPENRAC_NET_ACK_TWICE) {
            seat->acks++;
            acked |= 1u << i;
            put_half(out, &n, seat->high);
        }
    }

    size_t at = HEAD;

    openrac_net_put_i32(out, &at, (int32_t)wanted);
    openrac_net_put_i32(out, &at, (int32_t)acked);
    openrac_net_repeat_trim(t, capacity - n, EXTRA, now);

    for (unsigned i = 0; i < t->count; i++) {
        const uint8_t* full = t->sample[i].bytes;
        const size_t length = t->sample[i].length;
        const uint32_t target = word_at(full + 8);
        const int seat = target ? seat_of(seats, count, target) : EVERYBODY;

        if (length < FULL_HEAD || seat < 0) {
            continue;
        }

        put_half(out, &n, (uint32_t)(length - SHORTER));
        out[n++] = (uint8_t)seat;
        out[n++] = full[3];
        put_half(out, &n, word_at(full + 4));
        out[n++] = full[OPENRAC_NET_STAMP - 1];
        openrac_net_put_bytes(out, &n, full + FULL_HEAD - 1, length - FULL_HEAD + 1);
    }

    return n;
}

int openrac_net_compact(const uint8_t* body, size_t length) {
    return length > DOWN_HEAD && !word_at(body) && body[4] == FORM_DOWN;
}

/* The length of the packet at `offset`, 0 for none or one cut off. */
static size_t packet_at(const uint8_t* body, size_t length, size_t offset) {
    if (length - offset < 2) {
        return 0;
    }

    const size_t n = half_at(body + offset);

    return n < PACKET_HEAD || n > length - offset - 2 || n + SHORTER > OPENRAC_NET_SAMPLE ? 0 : n;
}

/* The own packet the server names: its numbers are whole in the list. One that is gone from there
 * counts from the last ack. */
static void confirm(
    struct openrac_net_repeat* t, uint32_t generation, uint16_t sequence, int64_t now
) {
    uint32_t known = t->ack_generation == generation ? t->ack_sequence : 0;

    for (unsigned i = t->count; i-- > 0;) {
        if (word_at(t->sample[i].bytes) == generation) {
            known = word_at(t->sample[i].bytes + 4);
            break;
        }
    }

    openrac_net_repeat_confirm(t, generation, near16(known, sequence), now);
}

size_t openrac_net_compact_open(
    struct openrac_net_repeat* t,
    uint32_t generation,
    const uint8_t* body,
    size_t length,
    int64_t now
) {
    if (!openrac_net_compact(body, length) || body[HEAD] > 1) {
        return 0;
    }

    size_t offset = DOWN_HEAD, n;

    /* Every packet is checked before the first one is used. */
    while ((n = packet_at(body, length, offset))) {
        offset += 2 + n;
    }

    if (offset != length) {
        return 0;
    }

    if (body[HEAD] && generation) {
        confirm(t, near8(generation, body[5]), half_at(body + HEAD + 1), now);
    }

    return DOWN_HEAD;
}

size_t openrac_net_compact_next(
    const struct openrac_net_seat* seats,
    int count,
    uint32_t generation,
    const uint8_t* body,
    size_t length,
    size_t* offset,
    uint8_t sample[OPENRAC_NET_SAMPLE]
) {
    const size_t size = packet_at(body, length, *offset);

    if (!size) {
        return 0;
    }

    const uint8_t* p = body + *offset + 2;

    const struct openrac_net_seat* seat = p[0] < count ? &seats[p[0]] : NULL;
    const uint32_t of = near8(generation, p[1]);
    const uint32_t known = seat && seat->generation == of ? seat->high : 0;
    size_t n = 0;

    *offset += 2 + size;
    openrac_net_put_i32(sample, &n, (int32_t)of);
    openrac_net_put_i32(sample, &n, (int32_t)near16(known, half_at(p + 2)));
    openrac_net_put_i32(sample, &n, seat ? seat->session : 0);
    openrac_net_put_u8(sample, &n, OPENRAC_NET_TYPED);
    openrac_net_put_u8(sample, &n, p[4]);
    openrac_net_put_u8(sample, &n, OPENRAC_NET_CLASS);
    openrac_net_put_bytes(sample, &n, p + 5, size - 5);

    return n;
}
