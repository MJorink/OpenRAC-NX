/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The bundle of movement packets on secure UDP (openrac/net_state.h), big endian: a zero word, the
 * number of acks (u8), the acks (three words each), then each packet with its length (u16) in
 * front. */
#include <string.h>

#include "openrac/net_frame.h"
#include "openrac/net_state.h"

#define OLDEST_MS 500     /* Older input is worth less than the room it takes. */
#define UNANSWERED_MS 250 /* This long without a newer ack, TCP takes the packets too. */
#define BUNDLE_ACKS 24    /* The server's largest room. */
#define BUNDLE_HEADER 5
#define ACK_BYTES 12
#define STAMP_BYTES 12
#define CHANNEL_BYTE 15 /* After the stamp, the relay kind, the flags and the class. */
#define NUMBER_BYTE 38  /* A movement packet's number, */
#define FLAGS_BYTE 39   /* and what it holds (playback.c): */
#define FLAGS_FULL 0x01
#define FLAGS_SEAT 0x02
#define FLAGS_VIEW 0x0C
#define FLAGS_PART 0x08
/* Not one answer for a second within 100 ms of the best one: the line fills up. A shorter time or
 * less delay also catches lines with nothing but jitter and loss, whose answers come 30 a second. */
#define CROWDED_MS 100
#define CROWDED_LATE_MS 1000
#define CROWDED_FIRST_MS 60000 /* So long it gets less then, */
#define CROWDED_MOST_MS 600000 /* and four times as long each time, up to this. */
#define CROWDED_REPEAT_MS 160  /* Older packets are not repeated then. */

/* The newest packet always fits beside every ack. */
_Static_assert(
    BUNDLE_HEADER + BUNDLE_ACKS * ACK_BYTES + 2 + OPENRAC_NET_SAMPLE <= OPENRAC_NET_STATE_BODY,
    "a bundle holds the largest packet"
);

static uint32_t word_at(const uint8_t* bytes) {
    openrac_net_reader r = {bytes, 4};

    return (uint32_t)openrac_net_read_i32(&r);
}

/* Drops the `n` oldest packets. */
static void drop_oldest(struct openrac_net_repeat* t, unsigned n) {
    t->count -= n;
    t->over_tcp -= n < t->over_tcp ? n : t->over_tcp;
    memmove(t->sample, t->sample + n, t->count * sizeof *t->sample);
}

/* Drops the parts of a packet that `sample` has all ticks of. One that ends with a state stays, as
 * no other has that. */
static void drop_parts(struct openrac_net_repeat* t, const uint8_t* sample, size_t length) {
    if (length <= FLAGS_BYTE || sample[CHANNEL_BYTE] != OPENRAC_NET_MOVEMENT) {
        return;
    }

    for (unsigned i = t->count; i-- > 0;) {
        const uint8_t* old = t->sample[i].bytes;

        if (old[CHANNEL_BYTE] != OPENRAC_NET_MOVEMENT
            || (old[FLAGS_BYTE] ^ sample[FLAGS_BYTE]) & FLAGS_SEAT) {
            continue;
        }

        if (old[NUMBER_BYTE] != sample[NUMBER_BYTE]
            || (old[FLAGS_BYTE] & (FLAGS_VIEW | FLAGS_FULL)) != FLAGS_PART) {
            return;
        }

        t->over_tcp -= i < t->over_tcp;
        t->count--;
        memmove(t->sample + i, t->sample + i + 1, (t->count - i) * sizeof *t->sample);
    }
}

void openrac_net_repeat_reset(struct openrac_net_repeat* t) {
    memset(t, 0, sizeof *t);
}

void openrac_net_repeat_add(
    struct openrac_net_repeat* t, const uint8_t* sample, size_t length, int64_t now
) {
    if (length <= STAMP_BYTES || length > OPENRAC_NET_SAMPLE) {
        return;
    }

    /* With nothing to confirm the server has no answer to give. */
    if (t->answered || !t->count) {
        t->answer_ms = now;
    }

    t->answered = 0;
    drop_parts(t, sample, length);

    /* A full list loses its oldest packet. */
    if (t->count == OPENRAC_NET_REPEATS) {
        drop_oldest(t, 1);
    }

    t->sample[t->count].since = now;
    t->sample[t->count].length = length;
    memcpy(t->sample[t->count].bytes, sample, length);
    t->count++;
}

size_t openrac_net_repeat_trim(struct openrac_net_repeat* t, size_t room, int extra, int64_t now) {
    unsigned first = t->count;
    size_t total = 0;

    const int64_t oldest =
        now - (openrac_net_repeat_crowded(t, now) ? CROWDED_REPEAT_MS : OLDEST_MS);

    /* The newest packets go first into the room there is, the rest is dropped. */
    while (first && t->sample[first - 1].since > oldest) {
        const size_t next = (size_t)((ptrdiff_t)t->sample[first - 1].length + extra);

        if (total + next > room) {
            break;
        }

        total += next;
        first--;
    }

    drop_oldest(t, first);

    return total;
}

size_t openrac_net_repeat_pack(
    struct openrac_net_repeat* t,
    const struct openrac_net_ack* acks,
    int count,
    uint8_t* out,
    size_t capacity,
    int64_t now
) {
    size_t n = BUNDLE_HEADER;

    openrac_net_repeat_trim(t, capacity - n - (size_t)count * ACK_BYTES, 2, now);
    memset(out, 0, 4);
    out[4] = (uint8_t)count;

    for (int i = 0; i < count; i++) {
        openrac_net_put_i32(out, &n, (int32_t)acks[i].source);
        openrac_net_put_i32(out, &n, (int32_t)acks[i].generation);
        openrac_net_put_i32(out, &n, (int32_t)acks[i].sequence);
    }

    for (unsigned i = 0; i < t->count; i++) {
        const size_t length = t->sample[i].length;

        out[n++] = (uint8_t)(length >> 8);
        out[n++] = (uint8_t)length;
        openrac_net_put_bytes(out, &n, t->sample[i].bytes, length);
    }

    return n;
}

int openrac_net_repeat_unanswered(const struct openrac_net_repeat* t, int64_t now) {
    return now - t->answer_ms >= UNANSWERED_MS;
}

int openrac_net_repeat_crowded(const struct openrac_net_repeat* t, int64_t now) {
    return now < t->crowded_until;
}

/* Notes how long the answer to a packet took. */
static void note_answer(struct openrac_net_repeat* t, int64_t took, int64_t now) {
    if (!t->best_ms || took < t->best_ms) {
        t->best_ms = took > 0 ? took : 1;
    }

    if (took <= t->best_ms + CROWDED_MS || now < t->crowded_until) {
        t->late_ms = 0;
        return;
    }

    if (!t->late_ms) {
        t->late_ms = now;
    }

    /* Late answers for a moment are only a spike. */
    if (now - t->late_ms >= CROWDED_LATE_MS) {
        t->crowded_for = t->crowded_for ? 4 * t->crowded_for : CROWDED_FIRST_MS;

        if (t->crowded_for > CROWDED_MOST_MS) {
            t->crowded_for = CROWDED_MOST_MS;
        }

        t->crowded_until = now + t->crowded_for;
        t->best_ms = t->late_ms = 0; /* The line may have become longer for good. */
    }
}

size_t openrac_net_repeat_take(struct openrac_net_repeat* t, const uint8_t** sample) {
    while (t->over_tcp < t->count) {
        const unsigned i = t->over_tcp++;

        if (t->sample[i].bytes[CHANNEL_BYTE] == OPENRAC_NET_MOVEMENT) {
            *sample = t->sample[i].bytes;
            return t->sample[i].length;
        }
    }

    return 0;
}

void openrac_net_repeat_confirm(
    struct openrac_net_repeat* t, uint32_t generation, uint32_t sequence, int64_t now
) {
    /* On a long way the packet it names can be gone already. */
    t->answered |= generation != t->ack_generation || sequence != t->ack_sequence;
    t->ack_generation = generation;
    t->ack_sequence = sequence;

    /* The packet itself can be gone, but all before it have arrived too. */
    for (unsigned i = t->count; i-- > 0;) {
        const uint32_t later = sequence - word_at(t->sample[i].bytes + 4);

        if (word_at(t->sample[i].bytes) == generation && later <= INT32_MAX) {
            if (!later) {
                note_answer(t, now - t->sample[i].since, now);
            }

            drop_oldest(t, i + 1);
            return;
        }
    }

    /* The packet was dropped before its answer came: it took longer than the oldest one still
     * kept is old. Without this a line that is full enough would never be judged. */
    if (t->count && t->best_ms && word_at(t->sample[0].bytes) == generation) {
        const int64_t took = now - t->sample[0].since;

        if (took > t->best_ms + CROWDED_MS) {
            note_answer(t, took, now);
        }
    }
}

int openrac_net_bundle(const uint8_t* body, size_t length) {
    return length >= BUNDLE_HEADER && !word_at(body);
}

size_t openrac_net_bundle_next(
    const uint8_t* body, size_t length, size_t* offset, const uint8_t** sample
) {
    /* The bundle ends here, or in the middle of a length. */
    if (length - *offset < 2) {
        return 0;
    }

    const size_t n = (size_t)body[*offset] << 8 | body[*offset + 1];

    /* A packet is its stamp and at least one byte. */
    if (n <= STAMP_BYTES || n > length - *offset - 2) {
        return 0;
    }

    *sample = body + *offset + 2;
    *offset += 2 + n;

    return n;
}

size_t openrac_net_bundle_open(
    struct openrac_net_repeat* t, const uint8_t* body, size_t length, int64_t now
) {
    if (!openrac_net_bundle(body, length)) {
        return 0;
    }

    const unsigned acks = body[4];
    const size_t first = BUNDLE_HEADER + (size_t)acks * ACK_BYTES;

    /* Acks alone are for the movement of this console's bots. */
    if (acks > BUNDLE_ACKS || first > length || (first == length && !acks)) {
        return 0;
    }

    size_t offset = first;
    const uint8_t* sample = NULL;

    /* Every packet is checked before the first one is used. */
    while (openrac_net_bundle_next(body, length, &offset, &sample)) {
    }

    /* Bytes are left that are no packet. */
    if (offset != length) {
        return 0;
    }

    /* The server confirms this console's own packets under source 0. */
    for (unsigned i = 0; i < acks; i++) {
        const uint8_t* ack = body + BUNDLE_HEADER + i * ACK_BYTES;

        if (!word_at(ack)) {
            openrac_net_repeat_confirm(t, word_at(ack + 4), word_at(ack + 8), now);
        }
    }

    return first;
}

void openrac_net_bundle_acks(const uint8_t* body, size_t first, openrac_net_bundle_ack take) {
    for (size_t at = BUNDLE_HEADER; at < first; at += ACK_BYTES) {
        if (word_at(body + at)) {
            take((int32_t)word_at(body + at), word_at(body + at + 4), word_at(body + at + 8));
        }
    }
}
