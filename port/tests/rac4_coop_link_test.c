/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * One seat of the co-op test link (coop_link_test.c), which keeps its state per program:
 * rac4_coop_link.py starts a program for each seat. Arguments: PORT SEAT SEATS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_link.h"
#include "coop_step.h"
#include "openrac/host_env.h"
#include "openrac/net_frame.h"

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "coop_link:%d: seat %d: %s\n", __LINE__, s_seat, #x);                  \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

enum {
    PIECES = 200,
    LIMIT_MS = 20000
};

static const struct coop_link* s_link;
static int s_seat, s_seats, s_done;
static int s_next[COOP_SEATS], s_private[COOP_SEATS];

const char* openrac_env_string(const char* name) {
    (void)name;
    return NULL;
}

static uint8_t pattern(int from, int piece, size_t at) {
    return (uint8_t)(from * 71 + piece * 13 + (int)(at % 251));
}

/* Takes all that is here and checks its order and its bytes. */
static void take(void) {
    static uint8_t bytes[COOP_STATE_MOST];

    int from, channel;
    size_t size;

    while ((size = s_link->receive(&from, &channel, bytes)) > 0) {
        CHECK(from >= 0 && from < s_seats && from != s_seat);

        if (channel == COOP_STATE) {
            CHECK(size == COOP_STATE_MOST);

            for (size_t i = 0; i < size; i++) {
                CHECK(bytes[i] == pattern(from, s_next[from], i));
            }

            s_next[from]++;
        } else if (channel == COOP_CONTROL && size == 2) {
            CHECK(bytes[0] == from && bytes[1] == s_seat);
            s_private[from]++;
        } else {
            CHECK(channel == COOP_CONTROL && size == 1 && (s_seat == 0 || from == 0));
            s_done++;
        }
    }
}

static int all_came(void) {
    for (int i = 0; i < s_seats; i++) {
        if (i != s_seat && (s_next[i] < PIECES || s_private[i] < 1)) {
            return 0;
        }
    }

    return 1;
}

int main(int argc, char** argv) {
    static uint8_t bytes[COOP_STATE_MOST];

    if (argc != 4) {
        return 2;
    }

    const int port = atoi(argv[1]);

    s_seat = atoi(argv[2]);
    s_seats = atoi(argv[3]);
    s_link = coop_link_test(port, s_seat, s_seats, 0, 0);
    CHECK(s_link != NULL);

    /* Nobody is here yet: a guest's call must not hold the game, and a wait must wait. */
    int64_t began = openrac_net_ms();

    take();
    CHECK(openrac_net_ms() - began < 1000);

    if (s_link->here() == 1u << s_seat) {
        began = openrac_net_ms();
        s_link->wait(100);
        CHECK(openrac_net_ms() - began >= 80);
    }

    /* The driver starts the host only after this line of the guests. */
    puts("ready");
    fflush(stdout);
    began = openrac_net_ms();

    const unsigned wanted = s_seat == 0 ? (1u << s_seats) - 1u : 1u << s_seat | 1u;

    while (s_link->here() != wanted) {
        CHECK(openrac_net_ms() - began < LIMIT_MS);
        s_link->wait(5);
        take();
    }

    /* The host's first piece says that every guest is linked. */
    while (s_seat != 0 && s_next[0] == 0) {
        CHECK(openrac_net_ms() - began < LIMIT_MS);
        s_link->wait(5);
        take();
    }

    for (int piece = 0; piece < PIECES; piece++) {
        for (size_t i = 0; i < sizeof bytes; i++) {
            bytes[i] = pattern(s_seat, piece, i);
        }

        CHECK(s_link->send(COOP_ALL, COOP_STATE, bytes, sizeof bytes));
        take();
    }

    for (int i = 0; i < s_seats; i++) {
        if (i != s_seat) {
            CHECK(s_link->send(i, COOP_CONTROL, (uint8_t[]){(uint8_t)s_seat, (uint8_t)i}, 2));
        }
    }

    while (!all_came() || (s_seat == 0 && s_done < s_seats - 1)) {
        CHECK(openrac_net_ms() - began < LIMIT_MS);
        s_link->wait(5);
        take();
    }

    if (s_seat != 0) {
        CHECK(s_link->send(0, COOP_CONTROL, bytes, 1));
    } else {
        /* The last guest may leave: all he sent is read. */
        CHECK(s_link->send(s_seats - 1, COOP_CONTROL, bytes, 1));
    }

    /* The last guest leaves first: the host sees his seat go. The host leaves next: the others see it. */
    if (s_seat != s_seats - 1) {
        const unsigned gone = s_seat == 0 ? 1u << (s_seats - 1) : 1u;

        while (s_link->here() & gone) {
            CHECK(openrac_net_ms() - began < LIMIT_MS);
            s_link->wait(5);
            take();
        }

        CHECK(s_seat != 0 || !(s_link->seated() & gone));
    } else {
        /* This program's end cuts the line, and what the host has not read is lost with it. */
        while (s_done == 0) {
            CHECK(openrac_net_ms() - began < LIMIT_MS);
            s_link->wait(5);
            take();
        }
    }

    CHECK(all_came());

    for (int i = 0; i < s_seats; i++) {
        CHECK(i == s_seat || (s_next[i] == PIECES && s_private[i] == 1));
    }

    printf("seat %d: ok\n", s_seat);

    return 0;
}
