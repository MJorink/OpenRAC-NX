/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a hub's list of servers is read as (openrac/match_servers.h). */
#include <stdio.h>
#include <string.h>

#include "openrac/host_env.h"
#include "openrac/match_servers.h"
#include "openrac/net_frame.h"
#include "openrac/pins.h"

static int failures;

/* The program's part of a connection, which nothing here makes. */
const char* openrac_env_string(const char* name) {
    (void)name;
    return NULL;
}

const char* openrac_check_pin(const char* endpoint, const char* fingerprint, int self_signed) {
    (void)endpoint;
    (void)fingerprint;
    (void)self_signed;
    return NULL;
}

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* Adds a server to the list at `out`. */
static void put_server(uint8_t* out, size_t* n, const char* host, int port) {
    openrac_net_put_text(out, n, "US");
    openrac_net_put_text(out, n, host);
    openrac_net_put_i32(out, n, port);
    openrac_net_put_i32(out, n, 3);
}

/* A server without a host is at the hub's, one without a port is nowhere, and names may follow. */
static void test_a_list(void) {
    struct openrac_match_server servers[OPENRAC_MATCH_SERVERS];
    uint8_t list[512];
    size_t n = 0;

    openrac_net_put_u8(list, &n, 4);
    put_server(list, &n, "one.example", 7770);
    put_server(list, &n, "", 7771);
    put_server(list, &n, "nowhere.example", 0);
    put_server(list, &n, "2001:db8::1", 7772);
    const size_t without_names = n;

    openrac_net_put_text(list, &n, "Name");
    CHECK(openrac_match_read_list(list, (unsigned)n, "hub.example", servers) == 3);
    CHECK(strcmp(servers[0].address, "one.example:7770") == 0);
    CHECK(strcmp(servers[1].address, "hub.example:7771") == 0);
    CHECK(strcmp(servers[2].address, "[2001:db8::1]:7772") == 0);
    CHECK(openrac_match_read_list(list, (unsigned)without_names, "hub.example", servers) == 3);
}

/* A list that is cut short gives what was whole. */
static void test_a_short_list(void) {
    struct openrac_match_server servers[OPENRAC_MATCH_SERVERS];
    uint8_t list[128];
    size_t n = 0;

    CHECK(openrac_match_read_list(list, 0, "hub.example", servers) == 0);
    openrac_net_put_u8(list, &n, 9);
    CHECK(openrac_match_read_list(list, (unsigned)n, "hub.example", servers) == 0);
    put_server(list, &n, "one.example", 7770);
    const size_t one = n;

    put_server(list, &n, "two.example", 7770);

    /* Wherever it ends inside the second. */
    for (size_t size = one; size < n; size++) {
        CHECK(openrac_match_read_list(list, (unsigned)size, "hub.example", servers) == 1);
    }
}

int main(void) {
    test_a_list();
    test_a_short_list();

    return failures != 0;
}
