/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What came of each member's movement, and which events came by both ways (openrac/net_state.h).
 * Every number here wraps, so two are compared by their difference. */
#include "openrac/net_state.h"

#define TWIN_MS 5000        /* An event and its copy come within this time. */
#define LATE_TWIN_MS 150000 /* Or after 20 s of silence and the 120 s a reconnect may take. */
#define PACKET_MS 66        /* A movement packet has four ticks. */
#define COPY_LATE 30        /* Packets, 2 s: no copy comes later than that. */
#define NEXT_MATCH_MS 3000  /* The countdown to a match takes 4 s, and nobody moves in it. */

int openrac_net_match_turn(struct openrac_net_match* match, uint32_t generation) {
    const int turns = generation != match->generation && (!generation || !match->generation);

    if (turns) {
        match->first = generation;
    }

    match->generation = generation;

    return turns;
}

int openrac_net_match_over(const struct openrac_net_match* match, uint32_t generation) {
    return !match->generation || (int32_t)(generation - match->first) < 0;
}

int openrac_net_stream_counts(
    const struct openrac_net_stream* stream,
    const struct openrac_net_match* match,
    int32_t from,
    uint32_t generation,
    int64_t now
) {
    if (!generation || openrac_net_match_over(match, generation)) {
        return 0;
    }

    /* A join, a leave or a new host moves no member to another slot while a match runs, a joiner is
     * no member before TCP says so, and its sender was heard a moment ago: it is the same match. */
    return (int32_t)(match->generation - generation) >= 0
           || (stream->from == from && stream->seen && now - stream->heard_ms < NEXT_MATCH_MS);
}

int openrac_net_stream_known(
    const struct openrac_net_stream* stream, int32_t from, uint32_t generation, uint32_t sequence
) {
    if (!stream->seen || stream->from != from) {
        return 0;
    }

    const int32_t newer = (int32_t)(generation - stream->generation);
    const uint32_t age = stream->high - sequence;

    /* One that was passed on the way is still new: an older game's two players can swap places. */
    return newer < 0 || (!newer && (age < 64 ? stream->seen >> age & 1 : age <= INT32_MAX));
}

int openrac_net_stream_take(
    struct openrac_net_stream* stream,
    int32_t from,
    uint32_t generation,
    uint32_t sequence,
    int local,
    int64_t now
) {
    if (stream->from != from || (int32_t)(generation - stream->generation) > 0) {
        *stream = (struct openrac_net_stream){.from = from, .generation = generation};
    }

    const uint32_t ahead = sequence - stream->high;
    const uint32_t advance = sequence - stream->latest[local];

    if (stream->generation != generation
        || (stream->locals >> local & 1 && (!advance || advance > INT32_MAX))) {
        return 0;
    }

    if (!stream->seen || (ahead && ahead <= INT32_MAX)) {
        stream->seen = ahead >= 64 ? 1 : stream->seen << ahead | 1;
        stream->high = sequence;
    } else {
        const uint32_t age = stream->high - sequence;

        if (age >= 64 || stream->seen >> age & 1) {
            return 0;
        }

        stream->seen |= UINT64_C(1) << age;
    }

    stream->latest[local] = sequence;
    stream->locals |= 1u << local;
    stream->heard_ms = now;

    return 1;
}

/* Whether the other half of a note may still come. */
static int waits(const struct openrac_net_note* note, int64_t now) {
    return note->since && now - note->since < (note->generation ? LATE_TWIN_MS : TWIN_MS);
}

/* Whether `note` is of a copy that is newer than `event`, which comes over TCP only now. */
static int overtook(
    const struct openrac_net_note* note,
    const struct openrac_net_note* event,
    const struct openrac_net_match* match
) {
    if (!note->generation || openrac_net_match_over(match, note->generation) || !event->object
        || note->object != event->object || note->by_packet != event->by_packet) {
        return 0;
    }

    const uint32_t ahead = event->order - note->order;

    if (!event->by_packet) {
        return ahead > INT32_MAX;
    }

    /* The number of a packet is a byte, so it comes again after 17 s. The event is the newer one
     * only if its player could send that many packets since the copy came. */
    return (ahead >> 8 & 0xFF) > (event->since - note->since) / PACKET_MS + COPY_LATE;
}

enum openrac_net_twin openrac_net_notes_take(
    struct openrac_net_notes* notes,
    const struct openrac_net_match* match,
    int32_t from,
    struct openrac_net_note event,
    const uint8_t* data,
    size_t length,
    int64_t now
) {
    if (notes->from != from) {
        notes->from = from;
        notes->first = notes->count = 0;
    }

    while (notes->count && !waits(&notes->note[notes->first], now)) {
        notes->first = (notes->first + 1) % OPENRAC_NET_NOTES;
        notes->count--;
    }

    int overtaken = 0;

    event.since = now;
    event.hash = 2166136261u;

    for (size_t i = 0; i < length; i++) {
        event.hash = (event.hash ^ data[i]) * 16777619u;
    }

    for (unsigned i = 0; i < notes->count; i++) {
        struct openrac_net_note* note = &notes->note[(notes->first + i) % OPENRAC_NET_NOTES];

        /* Only what came the other way matters. */
        if (!waits(note, now) || !note->generation == !event.generation) {
            continue;
        }

        if (note->hash == event.hash) {
            note->since = 0;
            return OPENRAC_NET_TWIN;
        }

        overtaken |= overtook(note, &event, match);
    }

    if (overtaken) {
        return OPENRAC_NET_OVERTAKEN;
    }

    /* A full ring loses its oldest note. */
    if (notes->count == OPENRAC_NET_NOTES) {
        notes->first = (notes->first + 1) % OPENRAC_NET_NOTES;
        notes->count--;
    }

    notes->note[(notes->first + notes->count++) % OPENRAC_NET_NOTES] = event;

    return OPENRAC_NET_FIRST;
}
