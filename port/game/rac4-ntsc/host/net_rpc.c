/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The network library's own remote calls (sceSifM*Rpc, 0x00155AE0 to 0x00156120), which wait for a
 * reply of the console's I/O processor. The port has none, and its online play does not go through
 * them (mp_dme.c): the start and the binding are done at once, as Up Your Arsenal's
 * (rac3-pal/host/mp_standins.c), and a call made all the same fails instead of waiting. */
#include <stdint.h>

#include "openrac/guest.h"

/* The client's word that holds its server once it is bound. */
#define CLIENT_SERVER 0x24
#define NO_REPLY (-2)
/* Whether the console has a network adaptor: ONLINE PLAY opens only then. */
#define ADAPTOR_PRESENT 0x001723C4u

void func_00155AE0(int mode);
int func_00460180(void);
int func_00155E10(gaddr client, int service, int mode, int capacity, int option_a, int option_b);
int func_00155FE0(gaddr client, int mode);
int func_00156120(
    gaddr client,
    int procedure,
    int mode,
    gaddr send,
    int send_bytes,
    gaddr reply,
    int reply_bytes,
    gaddr end,
    gaddr context
);

void func_00155AE0(int mode) {
    (void)mode;
}

int func_00155E10(gaddr client, int service, int mode, int capacity, int option_a, int option_b) {
    (void)service;
    (void)mode;
    (void)capacity;
    (void)option_a;
    (void)option_b;
    GREF(int32_t, client + CLIENT_SERVER) = 1;

    return 0;
}

/* The unbinding: the I/O processor's answer when it knew the client. */
int func_00155FE0(gaddr client, int mode) {
    (void)mode;
    GREF(int32_t, client + CLIENT_SERVER) = 0;

    return 1;
}

int func_00156120(
    gaddr client,
    int procedure,
    int mode,
    gaddr send,
    int send_bytes,
    gaddr reply,
    int reply_bytes,
    gaddr end,
    gaddr context
) {
    (void)client;
    (void)procedure;
    (void)mode;
    (void)send;
    (void)send_bytes;
    (void)reply;
    (void)reply_bytes;
    (void)end;
    (void)context;

    return NO_REPLY;
}

/* 0x00460180, a step of the program's start: looks for the adaptor's module on the I/O processor. A
 * computer is always connected, and the module's thread has nothing to run. */
int func_00460180(void) {
    GREF(uint8_t, ADAPTOR_PRESENT) = 1;

    return 1;
}
