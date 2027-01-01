/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Movement over secure UDP and what a broken link lost, for every game whose room runs on DME.
 *
 * A movement packet is a piece of the pad's history that no other packet has. So a datagram repeats
 * every packet the server has not confirmed (EXT_STATE_REPEAT), and copies of shots, hits and the
 * like travel the same way, so that a lost TCP segment does not hold them up. A stamped packet, a
 * sample, is: generation, sequence and target or source session (three big-endian words), the relay
 * kind, DME's flags, then the message with its class and channel in front.
 *
 * All of it belongs to the game's thread. */
#ifndef OPENRAC_NET_STATE_H
#define OPENRAC_NET_STATE_H

#include <stddef.h>
#include <stdint.h>

/* A datagram's body: the secure datagram without its header and tag. */
#define OPENRAC_NET_STATE_BODY (1200 - 22 - 16)
/* The stamp, relay kind and flags before a sample's message, and the largest sample. */
#define OPENRAC_NET_STAMP 14
#define OPENRAC_NET_SAMPLE (OPENRAC_NET_STAMP + 2 + 511)
/* Rows of what is kept for each player or member: the server's largest room, whatever a game's own
 * limit is. */
#define OPENRAC_NET_PLAYERS 24
/* The channel of the movement packets, the same in both games. */
#define OPENRAC_NET_MOVEMENT 9
/* The relay kind and DME class of every sample. */
#define OPENRAC_NET_TYPED 10
#define OPENRAC_NET_CLASS 2

/* ---- What this console sends ---- */

#define OPENRAC_NET_REPEATS 32 /* Half a second of two local players and their events. */

/* "Everything of `source` up to this packet has arrived." Source 0 is the reader itself. */
struct openrac_net_ack {
    uint32_t source, generation, sequence;
};

struct openrac_net_repeat {
    struct {
        int64_t since;
        size_t length;
        uint8_t bytes[OPENRAC_NET_SAMPLE];
    } sample[OPENRAC_NET_REPEATS]; /* the oldest is first */

    unsigned count;
    unsigned over_tcp; /* so many of the oldest went over TCP too */

    uint32_t ack_generation, ack_sequence; /* the newest ack */
    int answered;                          /* an ack moved on since the last packet, */
    int64_t answer_ms;                     /* and this is the first packet after that */

    int64_t best_ms, late_ms;           /* the fastest answer, and since when they are late */
    int64_t crowded_until, crowded_for; /* for openrac_net_repeat_crowded */
};

/* Forgets the unconfirmed packets: a new match, or a new connection. */
void openrac_net_repeat_reset(struct openrac_net_repeat* repeat);

/* Keeps a sample until it is confirmed or too old. It takes the place of earlier parts of the same
 * movement packet. */
void openrac_net_repeat_add(
    struct openrac_net_repeat* repeat, const uint8_t* sample, size_t length, int64_t now
);

/* Writes the acks and the unconfirmed packets, oldest first, into `out`. Returns the bytes used. */
size_t openrac_net_repeat_pack(
    struct openrac_net_repeat* repeat,
    const struct openrac_net_ack* acks,
    int count,
    uint8_t* out,
    size_t capacity,
    int64_t now
);

/* Drops the packets that are too old, and the oldest of those that do not fit into `room` bytes when
 * each takes `extra` more than its length. Returns the bytes the rest take. */
size_t openrac_net_repeat_trim(
    struct openrac_net_repeat* repeat, size_t room, int extra, int64_t now
);

/* Whether no ack has moved on for a while. The UDP path may be gone then, which its probes notice
 * only after two seconds, so the packets should go over TCP too. */
int openrac_net_repeat_unanswered(const struct openrac_net_repeat* repeat, int64_t now);

/* Whether answers came much later than usual a moment ago, so the line should get fewer packets. */
int openrac_net_repeat_crowded(const struct openrac_net_repeat* repeat, int64_t now);

/* Finds the oldest movement TCP has not had. Returns its bytes, or 0 when TCP has it all. Copies of
 * events are passed over, as the events go over TCP anyway. It stays for the next bundle: when UDP
 * is back, that overtakes what TCP still holds up. */
size_t openrac_net_repeat_take(struct openrac_net_repeat* repeat, const uint8_t** sample);

/* The server has this packet of ours and all before it. */
void openrac_net_repeat_confirm(
    struct openrac_net_repeat* repeat, uint32_t generation, uint32_t sequence, int64_t now
);

/* ---- Reading a bundle ---- */

/* Whether a datagram holds a bundle. A single packet starts with a generation, never 0. */
int openrac_net_bundle(const uint8_t* body, size_t length);

/* Checks a whole bundle and applies its acks. Returns the offset of its first packet, or 0. */
size_t openrac_net_bundle_open(
    struct openrac_net_repeat* repeat, const uint8_t* body, size_t length, int64_t now
);

/* The server has the packets of `source`, which is not the reader, up to this one. */
typedef void (*openrac_net_bundle_ack)(int32_t source, uint32_t generation, uint32_t sequence);

/* Gives `take` the acks for others in a checked bundle whose first packet is at `first`. */
void openrac_net_bundle_acks(const uint8_t* body, size_t first, openrac_net_bundle_ack take);

/* Reads the packet at `*offset` of a checked bundle and moves on. Returns its bytes, or 0. */
size_t openrac_net_bundle_next(
    const uint8_t* body, size_t length, size_t* offset, const uint8_t** sample
);

/* ---- What came from one member ---- */

#define OPENRAC_NET_EVENT_SEAT 2 /* the "local player" of an event's copy */

/* One sender spans both paths and both its local players. Its packets of an older generation are
 * taken until its first of a newer one, so a join or a leave loses nothing in flight. */
struct openrac_net_stream {
    int32_t from; /* the session it belongs to */
    uint32_t generation;
    int64_t heard_ms; /* when its last new packet came */
    uint64_t seen;
    uint32_t high, latest[3]; /* the two local players and the events between them */
    unsigned locals;
};

/* The match's generations: the present one, 0 outside a match, and the one it began with. */
struct openrac_net_match {
    uint32_t generation, first;
};

/* Takes the generation the server told. Returns whether a match starts or ends with it, so that the
 * streams and the unconfirmed packets are to be forgotten. */
int openrac_net_match_turn(struct openrac_net_match* match, uint32_t generation);

/* Whether `generation` belongs to a match that is over, or no match runs. */
int openrac_net_match_over(const struct openrac_net_match* match, uint32_t generation);

/* Whether a packet of `generation` counts in this match. The number of a new generation comes over
 * TCP, so it can be late: until then a newer one counts too, if its source was heard lately. */
int openrac_net_stream_counts(
    const struct openrac_net_stream* stream,
    const struct openrac_net_match* match,
    int32_t from,
    uint32_t generation,
    int64_t now
);

/* Whether the packet came before, or is too old. */
int openrac_net_stream_known(
    const struct openrac_net_stream* stream, int32_t from, uint32_t generation, uint32_t sequence
);

/* Takes a packet of local player `local` (or OPENRAC_NET_EVENT_SEAT). Returns whether it is new. */
int openrac_net_stream_take(
    struct openrac_net_stream* stream,
    int32_t from,
    uint32_t generation,
    uint32_t sequence,
    int local,
    int64_t now
);

/* ---- An event and its copy ---- */

#define OPENRAC_NET_NOTES 2048 /* 20 s of silence with 100 events a second of two local players */

/* An event that came by one way and is still to come by the other. */
struct openrac_net_note {
    int64_t since; /* 0 once it came */
    uint32_t hash;
    uint32_t generation;    /* the copy's, 0 for the event itself */
    uint32_t object, order; /* what it sets until the next of its kind, 0 for an event that counts
                             * by itself, and which of two is newer */
    int by_packet;          /* `order` is a movement packet's byte and a tick, else a time */
};

/* The notes of one member, oldest first. */
struct openrac_net_notes {
    int32_t from;
    unsigned first, count;
    struct openrac_net_note note[OPENRAC_NET_NOTES];
};

enum openrac_net_twin {
    OPENRAC_NET_FIRST,    /* the event is to be handed over */
    OPENRAC_NET_TWIN,     /* its bytes came the other way already */
    OPENRAC_NET_OVERTAKEN /* a newer copy set the same thing */
};

/* Whether an event has anything left to do. `event` holds its object, order, generation and form. */
enum openrac_net_twin openrac_net_notes_take(
    struct openrac_net_notes* notes,
    const struct openrac_net_match* match,
    int32_t from,
    struct openrac_net_note event,
    const uint8_t* data,
    size_t length,
    int64_t now
);

/* ---- The short form (EXT_STATE_COMPACT) ----
 *
 * In a room of 24 the stamps and acks were most of a datagram. Here a player is his seat, a generation
 * a byte and a sequence two: the reader knows the rest. Both games' docs/MP_PROTOCOL.md refer to the
 * bytes in Deadlocked's, section 12. */

/* A member as the reader and the writer know him: the row is the seat, of which a room has as many as
 * it was made for. */
struct openrac_net_seat {
    int32_t session;           /* 0 for a free seat */
    uint32_t generation, high; /* the newest packet of his that is here, as in his stream */
    int acks;                  /* uploads that carried this ack already */
};

#define OPENRAC_NET_ACK_TWICE 2

/* Takes what came of a seat's player. Call before each pack and each read. */
void openrac_net_seat_set(
    struct openrac_net_seat* seat, int32_t session, const struct openrac_net_stream* stream
);

/* Writes an upload for the server: which seats' movement is wanted at the full rate, the acks that
 * are due, and the unconfirmed packets. Packets for a member who left are not sent. */
size_t openrac_net_compact_pack(
    struct openrac_net_repeat* repeat,
    struct openrac_net_seat* seats,
    int count,
    uint32_t generation, /* the match's */
    uint32_t wanted,
    uint8_t* out,
    size_t capacity,
    int64_t now
);

/* Whether a datagram has the short form of the server. */
int openrac_net_compact(const uint8_t* body, size_t length);

/* Checks a whole datagram and applies its ack. Returns the offset of its first packet, or 0. */
size_t openrac_net_compact_open(
    struct openrac_net_repeat* repeat,
    uint32_t generation,
    const uint8_t* body,
    size_t length,
    int64_t now
);

/* Writes the packet at `*offset` with its full stamp and moves on. Returns its bytes, 0 at the end. One
 * of a free seat has session 0, which nobody is. */
size_t openrac_net_compact_next(
    const struct openrac_net_seat* seats,
    int count,
    uint32_t generation,
    const uint8_t* body,
    size_t length,
    size_t* offset,
    uint8_t sample[OPENRAC_NET_SAMPLE]
);

/* ---- Whose movement is wanted at the full rate ---- */

/* So many players come at the full rate in any room, so a large one costs no more than one of 8. */
#define OPENRAC_NET_WANTED 8

/* What this console knows of a seat's player now. */
struct openrac_net_interest {
    int there;      /* in the match, and of another console */
    int urgent;     /* carries a flag, shot at or was shot by this console, is watched, just came */
    int seen;       /* in view */
    float distance; /* to the nearest player of this console */
};

struct openrac_net_wanted {
    uint32_t mask;
    int64_t urgent_until[OPENRAC_NET_PLAYERS];
    uint32_t there;
};

/* Returns the seats that are wanted, a bit each. `players` counts everybody in the match, the second
 * players of a console too. With OPENRAC_NET_WANTED or fewer it is every seat. */
uint32_t openrac_net_wanted_update(
    struct openrac_net_wanted* wanted,
    const struct openrac_net_interest* seats,
    int count,
    int players,
    int64_t now
);

/* ---- What a broken link lost ----
 *
 * TCP takes with it what was on the way, and nothing is sent until the player is back, so an object
 * made meanwhile would stay unseen for the whole match. Both ends count the PACKET_RELAY frames they
 * send and receive. After a resume each says how many it got and gets the rest again, except what is
 * of no use later (movement, shots). */

#define OPENRAC_NET_REPLAYS 1024
#define OPENRAC_NET_REPLAY_BYTES 0x20000u /* a minute of a busy match */

struct openrac_net_replay {
    uint32_t momentary; /* a bit for each game channel whose messages are of no use later */
    uint32_t sent, received;

    struct {
        uint32_t number, length;
    } frame[OPENRAC_NET_REPLAYS]; /* the oldest is first, here and in `bytes` */

    unsigned count;
    size_t used;
    uint8_t bytes[OPENRAC_NET_REPLAY_BYTES];
};

/* A new session: both counts start at 0. */
void openrac_net_replay_reset(struct openrac_net_replay* replay);

/* The player left the room: its frames are of no use in the next one. */
void openrac_net_replay_forget(struct openrac_net_replay* replay);

/* Notes a frame written for the server, from its packet id on. With `lost` the link is down: a frame
 * that matters later is kept for the resume. */
void openrac_net_replay_sent(
    struct openrac_net_replay* replay, const uint8_t* frame, size_t length, int lost
);

/* The server has `count` of the frames sent. The rest are handed to `send`, oldest first, which
 * notes them again. */
void openrac_net_replay_resend(
    struct openrac_net_replay* replay,
    uint32_t count,
    void (*send)(void* user, const uint8_t* frame, size_t length),
    void* user
);

#endif
