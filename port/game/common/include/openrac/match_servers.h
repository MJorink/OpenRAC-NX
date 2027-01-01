/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game servers behind an address that a player names: a hub answers with those it lists, a game
 * server stands for itself. For a game with no online play of its own, that only wants a party
 * (openrac/coop_link_party.h). Every call waits for the network: a thread of the caller's. */
#ifndef OPENRAC_MATCH_SERVERS_H
#define OPENRAC_MATCH_SERVERS_H

#include <stdatomic.h>

/* The most servers that a hub lists. */
#define OPENRAC_MATCH_SERVERS 32

struct openrac_match_server {
    char address[272]; /* HOST:PORT or [IPV6]:PORT */
};

/* Who asks: what the hello says (coop_link_party.h). */
struct openrac_match_asker {
    const char* family;
    const char* name;
    const char* build;
};

/* Finds the servers behind `address`; without a port, a game server's own is tried before a hub's.
 * Returns how many, 0 when the hub lists none, -1 when nobody answers there. `stop` ends it early
 * once it is not zero. */
int openrac_match_servers(
    const char* address,
    const struct openrac_match_asker* who,
    const atomic_int* stop,
    struct openrac_match_server out[OPENRAC_MATCH_SERVERS]
);

/* Puts the ones that answer soonest first; those that do not answer go last. */
void openrac_match_servers_by_distance(
    struct openrac_match_server* servers, int count, const atomic_int* stop
);

/* Writes the hello of `who` as the first frame at `out`, at most 256 bytes. Returns its length. */
unsigned openrac_match_hello(unsigned char* out, const struct openrac_match_asker* who);

/* Reads a hub's list, the bytes after the packet's number. `hub` stands for a server without a
 * host. Returns how many. */
int openrac_match_read_list(
    const unsigned char* bytes,
    unsigned size,
    const char* hub,
    struct openrac_match_server out[OPENRAC_MATCH_SERVERS]
);

#endif
