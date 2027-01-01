/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * One console's part in Deadlocked's online play on an OpenRAC game server: the link and its login,
 * the games listed, the room with its host and seats, and the messages between its players. Up Your
 * Arsenal's mp_link.c, mp_packets.c, mp_party.c and mp_resume.c do the same work around their game's
 * Medius screens; here there is no guest memory at all, so two clients run in one test. The game's
 * side is in struct mp_events. Everything runs on the game's thread. */
#ifndef OPENRAC_RAC4_MP_CLIENT_H
#define OPENRAC_RAC4_MP_CLIENT_H

#include <stddef.h>
#include <stdint.h>

#include "mp_protocol.h"
#include "mp_validate.h"
#include "openrac/net_frame.h"
#include "openrac/net_state.h"
#include "openrac/net_wire.h"

#define MP_IN_BYTES 0x20000
#define MP_OUT_BYTES 0x80000
#define MP_FRAME_MAX 65536
/* The most a frame of this client carries, checked before it is written. */
#define MP_FRAME_SEND 8192
#define MP_QUEUE_BYTES 0x100000
#define MP_GAMES 32
#define MP_NAME 33
#define MP_CODE 8

/* What the list shows of a game: the port's own, opaque to the server. */
struct mp_advert {
    int mode, level, players, capacity, started;
    char name[32];
    uint8_t rules[0x58]; /* the game's settings block, net_game_settings */
};

#define MP_ADVERT_VERSION 1
#define MP_ADVERT_BYTES (6 + 32 + 0x58)

/* What the list shows of a campaign. The server reads it too: with a broken one nobody gets in. */
struct mp_coop_advert {
    int level, difficulty; /* 21 to 35, 0 to 4 */
    int mission;           /* its place in the level's list */
};

#define MP_COOP_ADVERT_VERSION 1
#define MP_COOP_ADVERT_BYTES 5

struct mp_game {
    char code[MP_CODE], host[MP_NAME];
    int players, capacity;
    struct mp_advert advert;
};

struct mp_member {
    int32_t session;
    char name[MP_NAME];
    int client; /* the DME client every console gives it, -1 before the server's seats came */
    int away;   /* its link is lost and its seat is held */
    int typed;  /* it reads RELAY_TYPED */
};

struct mp_room {
    int in, count, capacity, started;
    int campaign; /* it plays the campaign: no match, no settings, no objects, only mp_events.coop */
    char code[MP_CODE];
    int32_t host, epoch;
    struct mp_member member[MP_ROOM_MAX];
};

enum mp_phase {
    MP_CLOSED,
    MP_GREETING,  /* HELLO is out */
    MP_OFFER,     /* a session, no offer yet */
    MP_CHALLENGE, /* a challenge is asked for */
    MP_PROOF,     /* the answer is out */
    MP_RESUMING,  /* the seat is asked back */
    MP_READY
};

/* The secure datagrams of this link (openrac_online's voice_setup, state_send, state_receive). */
struct mp_datagrams {
    void (*setup)(void* user, openrac_transport* link, const uint8_t* offer, size_t size);
    /* Returns whether the datagram went out. */
    int (*send)(void* user, const uint8_t* body, size_t size);
    /* Returns the bytes of the next one, 0 for none. */
    size_t (*receive)(void* user, uint8_t* body, size_t capacity);
    /* The same for the pads of a campaign (openrac_online's input_send, input_receive). Sending returns 0
     * when TCP has to carry them, too or alone. May be NULL. */
    int (*send_input)(void* user, const uint8_t* body, size_t size);
    size_t (*receive_input)(void* user, uint8_t* body, size_t capacity);
};

/* Whether the game can take a message now. */
enum mp_takes {
    MP_TAKES_NEVER = -1, /* it belongs to a map that is over */
    MP_TAKES_LATER, /* the map is loading: it waits, and so does what this member sent after it */
    MP_TAKES_NOW
};

/* What the client tells the game. Any may be NULL. */
struct mp_events {
    void* user;
    void (*ready)(void* user);
    /* The link or the login ended for good: a reason of enum openrac_net_error, -1 for a lost link. */
    void (*closed)(void* user, int reason);
    /* A request was refused. */
    void (*refused)(void* user, int reason);
    void (*listed)(void* user);
    /* The room is entered, changed (members, away, seats), or gone; `kicked` by the host or server. */
    void (*entered)(void* user);
    void (*changed)(void* user);
    void (*left)(void* user, int kicked);
    /* A member is gone from the room. Told before `changed`. */
    void (*departed)(void* user, int32_t session, int client);
    void (*host)(void* user, int before, int now);
    /* A checked message of the game's from the member `client`. */
    void (*message)(void* user, int client, int channel, const uint8_t* body, size_t size);
    /* Asked before a message of the game's is handed over. NULL: always now. */
    enum mp_takes (*takes)(void* user, int client, int channel);
    /* The loaded map, asked for each message, as a message changes it. NULL or NULL's: none. */
    const struct mp_world* (*world)(void* user);
    /* A message of a campaign's room, of a size the channel takes: enum mp_coop_channel. */
    void (*coop)(void* user, int client, int channel, const uint8_t* body, size_t size);
    /* A net object's record (mp_objects.c) or its end. */
    void (*object)(void* user, int32_t session, int kind, openrac_net_reader body);
    /* The rules of a server, by the digest it offers and its TLS key. Returns whether the player
     * accepted them. NULL accepts none that a server names. */
    int (*rules)(void* user, const char* key, const char* policy);
    /* A packet this client does not know, once logged in: chat, friends, a list with filters. One of
     * the room comes with its opcode first. The bytes are the server's own words, unchecked. A
     * sanction can come before the login. Returns whether somebody took it. */
    int (*packet)(void* user, int packet, openrac_net_reader body);
    /* NULL functions: everything goes over TCP. */
    struct mp_datagrams datagrams;
};

struct mp_queued {
    struct mp_queued* next;
    int packet; /* PACKET_RELAY or PACKET_PARTY */
    int32_t from;
    int stream;          /* a player's movement, 1 + its local number, 0 for anything else */
    int channel;         /* of a game message, else -1 */
    uint32_t generation; /* of a sample, else 0 */
    size_t size;
    uint8_t bytes[];
};

/* Bytes and datagrams of the link since it opened, without the headers of the network. */
struct mp_traffic {
    uint64_t stream_out, stream_in, datagrams_out, datagrams_in; /* bytes */
    uint32_t sent, received;                                     /* datagrams */
};

struct mp_client {
    struct mp_events events;
    enum mp_phase phase;
    openrac_transport* stream;
    openrac_ticket* ticket;
    openrac_net_pulse pulse;
    struct mp_traffic traffic;
    char host[254], port[8], name[17];
    int locals; /* this console's players, 1 or 2 */
    /* EXT_ bits beside this file's own. Set between mp_client_init and mp_client_open: a seat is
     * given back to a client that says the same ones. */
    int32_t extensions;
    int integrity; /* the game answers PACKET_INTEGRITY's checks (as above) */
    int32_t session, account;
    int features, offer; /* the server's FEATURE_ and OFFER_ bits */
    int admin;           /* HELLO's answer took EXT_ADMIN: longer policies, rosters with roles */
    int protocol_min, protocol_max; /* the relay protocols the server takes, 0 when it said none */
    int campaigns;                  /* the server has rooms that play the campaign */
    int asked;                      /* the room that is asked for plays it */
    char refusal[64]; /* what came with the last PACKET_ERROR, "" for its number alone */
    int64_t opened, heard, pumped, alive;

    struct openrac_net_clock clock;

    /* Movement and copies of events beside TCP (openrac/net_state.h). */
    struct {
        /* The server's offer: samples at all, their bundles, and the bundles' short form. */
        int granted, repeats, compact;
        struct openrac_net_seat seat[MP_ROOM_MAX];
        uint32_t wanted; /* seats whose movement matters most here */
        int one_way;     /* the last went over UDP that is answered, or over TCP only */
        uint32_t sequence;
        struct openrac_net_match match;
        struct openrac_net_repeat repeat;
        struct openrac_net_stream from[MP_ROOM_MAX];  /* by DME client */
        struct openrac_net_notes* notes[MP_ROOM_MAX]; /* made with the first event */
        unsigned doubles, twins, overtaken;
    } state;

    struct openrac_net_replay replay;

    struct {
        int armed; /* a token to come back with */
        uint8_t token[OFFER_RESUME_BYTES];
        char key[65];
        int32_t session;
        int64_t until, retry; /* `until` nonzero: the seat is being asked back */
        int sent;
        int repeats;        /* the server counts frames too */
        uint32_t delivered; /* so many of ours it had */
    } resume;

    struct mp_game games[MP_GAMES];
    int game_count;
    int64_t listed;

    struct mp_room room;
    struct mp_room pending; /* PARTY_INFO, waiting for its seats */
    int entering;           /* a create or join is out */

    /* The room joined by its code, asked again when it changed under the server's answer. */
    struct {
        char code[MP_CODE];
        int tries;
        int64_t at; /* 0: no other try is due */
    } join;
    struct mp_advert advert;          /* of the room this console is in */
    struct mp_coop_advert campaign;   /* or of its campaign */
    uint8_t slot_client[MP_ROOM_MAX]; /* the settings object's clients: who speaks for a slot */

    struct mp_queued *first, *last;
    size_t queued;
    unsigned edits;   /* rows left it outside of mp_client_deliver */
    unsigned dropped; /* messages refused or without a sender */

    uint8_t in[MP_IN_BYTES];
    size_t in_len;
    uint8_t out[MP_OUT_BYTES];
    size_t out_len, frame;
};

/* Prepares a zeroed or used client. The caller owns it. */
void mp_client_init(struct mp_client* c, const struct mp_events* events);

/* Starts connecting to `address` ("host", "host:port", "[v6]:port") as `name`.
 * Returns 0 if it cannot start. Pump for the result. */
int mp_client_open(struct mp_client* c, const char* address, const char* name, int locals);

/* Leaves and closes on purpose, and frees what the client keeps. No event is told. */
void mp_client_close(struct mp_client* c);

/* Reads and sends what the link takes. Call every frame. */
void mp_client_pump(struct mp_client* c);

/* Hands the game the room's messages that came, in order. Call where the game runs dme_update. */
void mp_client_deliver(struct mp_client* c);

/* Requests; 0 when the client's state has no place for one. */
int mp_client_list(struct mp_client* c);
int mp_client_create(struct mp_client* c, const struct mp_advert* advert);
int mp_client_join(struct mp_client* c, const char* code);
/* The same with a room's filters and password: `rest` is all that PARTY_CREATE2, JOIN2 or LIST2
 * carry after their opcode. The answer to a list goes to the `packet` event. */
int mp_client_create2(
    struct mp_client* c, const struct mp_advert* advert, const uint8_t* rest, size_t size
);
int mp_client_join2(struct mp_client* c, const uint8_t* rest, size_t size);
/* A room for the campaign. `rest` names MP_COOP_FAMILY, as it does to join or to list one: the family
 * says what a room plays. */
int mp_client_create_coop(
    struct mp_client* c, const struct mp_coop_advert* advert, const uint8_t* rest, size_t size
);
/* The host plays something else now, or this console has become the host. */
int mp_client_coop_advert(struct mp_client* c, const struct mp_coop_advert* advert);
/* The server gives this console a seat it did not ask for by a code: an invitation was accepted. */
int mp_client_invited(struct mp_client* c);
int mp_client_list2(struct mp_client* c, const uint8_t* rest, size_t size);
int mp_client_leave(struct mp_client* c);
int mp_client_kick(struct mp_client* c, int client);

/* Sends a packet this client has no function for. One it does have is refused, as is one that is too
 * long or comes before the login. */
int mp_client_packet(struct mp_client* c, int packet, const uint8_t* body, size_t size);

/* The host's word on the match: the server then admits nobody. */
int mp_client_started(struct mp_client* c, int started);

/* Around a map's load, up to `seconds` long; 0 ends it. */
void mp_client_loading(struct mp_client* c, int seconds);

/* Sends one message of the game's to the DME client `to`, -1 for everybody else. */
int mp_client_send(
    struct mp_client* c, int flags, int to, int channel, const uint8_t* body, size_t size
);

/* Sends a message of a campaign's room to the member `to`, -1 for everybody else. Returns 0 for one
 * the channel does not take, and for input and memory while the seat is asked back. */
int mp_client_coop_send(struct mp_client* c, int to, int channel, const uint8_t* body, size_t size);

/* Sends the first ticks of a movement packet to everyone who can use them (openrac_net_layout's
 * send_part). Returns whether it went out. */
int mp_client_send_part(struct mp_client* c, const uint8_t* packet, size_t size, int spare);

/* Whose movement is to come at the full rate, a bit for each DME client. */
void mp_client_wanted(struct mp_client* c, uint32_t clients);

/* What the link has carried (struct mp_client's traffic). */
const struct mp_traffic* mp_client_traffic(const struct mp_client* c);

/* Everybody in the room, the second players of a console too. */
int mp_client_players(const struct mp_client* c);

/* Sends a relay of a net object: `head` big-endian words, then `size` bytes. */
int mp_client_relay(
    struct mp_client* c,
    int32_t session,
    int kind,
    const int32_t* head,
    int words,
    const void* data,
    size_t size
);

/* Takes the clients of the settings object's first `count` slots, 0xFF for a free one. */
void mp_client_slots(struct mp_client* c, const uint8_t* clients, int count);

const struct mp_member* mp_client_member(const struct mp_client* c, int32_t session);
const struct mp_member* mp_client_member_at(const struct mp_client* c, int client);

/* This console's DME client and the host's, -1 outside a room. */
int mp_client_index(const struct mp_client* c);
int mp_client_host(const struct mp_client* c);
struct mp_sender mp_client_sender(const struct mp_client* c, int32_t session);

/* The room's clock in milliseconds: the server's once known. */
int64_t mp_client_time(const struct mp_client* c);

/* Reads or writes a game's advert. Reading returns 0 for a broken one. */
int mp_advert_read(struct mp_advert* a, const uint8_t* bytes, size_t size);
void mp_advert_write(const struct mp_advert* a, uint8_t bytes[MP_ADVERT_BYTES]);
int mp_coop_advert_read(struct mp_coop_advert* a, const uint8_t* bytes, size_t size);
void mp_coop_advert_write(const struct mp_coop_advert* a, uint8_t bytes[MP_COOP_ADVERT_BYTES]);

#endif
