/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The lobby and the network adaptor for Deadlocked (mp_net.h). The accounts, channels and game lists
 * of Medius are the OpenRAC server's, and the port's own screens show them, so Medius is never
 * started: its requests refuse by the game's own code, and here are the calls that would open a
 * socket or wait for the console's network hardware. */
#include <string.h>

#include "mp_net.h"

#define MEDIUS_FAILED (-1)
#define ADAPTOR_STATUS_BYTES 0x38

int func_01E9A000(void);
int func_01E9A0F0(void);
int func_01E9A4A0(void);
int func_01E9A590(int flags);
int func_01E9A7C8(void);
int func_01E9A858(gaddr status, gaddr text, int size);
int func_01ED5B90(gaddr settings, gaddr error);
int func_01ED5DD0(int class, int type, int size, gaddr data);
int func_01ED5E08(gaddr request, gaddr result, int user);
int func_01ED6098(void);
int func_01ED6120(void);
int func_01ED6218(void);
int func_01ED7948(gaddr request, gaddr callback, int user);

/* The adaptor: nothing to set up, and no cable to watch. */
int func_01E9A000(void) {
    return 0;
}

int func_01E9A0F0(void) {
    return 0;
}

int func_01E9A4A0(void) {
    return 0;
}

int func_01E9A590(int flags) {
    (void)flags;
    return 0;
}

int func_01E9A7C8(void) {
    return 0;
}

int func_01E9A858(gaddr status, gaddr text, int size) {
    if (status) {
        memset(G(status), 0, ADAPTOR_STATUS_BYTES);
    }

    if (text && size > 0) {
        GREF(uint8_t, text) = 0;
    }

    return 0;
}

/* net_start, net_connect and net_send_message. */
int func_01ED5B90(gaddr settings, gaddr error) {
    (void)settings, (void)error;
    return MEDIUS_FAILED;
}

int func_01ED5E08(gaddr request, gaddr result, int user) {
    (void)request, (void)result, (void)user;
    return MEDIUS_FAILED;
}

int func_01ED5DD0(int class, int type, int size, gaddr data) {
    (void)class, (void)type, (void)size, (void)data;
    return MEDIUS_FAILED;
}

/* The three updates. */
int func_01ED6098(void) {
    return 0;
}

int func_01ED6120(void) {
    return 0;
}

int func_01ED6218(void) {
    return 0;
}

/* 0x01ED7948, the time asked of the lobby every second in a match (0x0015ADA8). Its callback
 * (0x0015CAF8) only notes when the answer came, and flags the lobby lost without one; the server's
 * own clock is dme_get_time's. */
int func_01ED7948(gaddr request, gaddr callback, int user) {
    (void)request, (void)user;

    if (!mp_net_client()) {
        return MEDIUS_FAILED;
    }

    if (callback) {
        GFN(void (*)(gaddr), callback)(mp_net_words(0, 0, 0));
    }

    return 0;
}
