/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_online.h. */
#include "coop_online.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "mp_front_live.h"
#include "mp_net.h"
#include "openrac/net_frame.h"
#include "skin_model.h"

/* The longest load of a level, in seconds: so long the server waits for an answer. */
#define LOAD_SECONDS 120

static struct {
    int ready; /* the room below is made */
    struct coop_room room;
    int unwanted; /* the player gave up the room that is on its way */
    int loading;  /* the server was told of a load */
    int back;
    enum rac4_coop_trouble trouble;
    int reason;
} g;

static void trouble(enum rac4_coop_trouble what, int reason) {
    g.trouble = what;
    g.reason = reason;
}

/* ---- The client's word ---- */

static void message(int client, int channel, const uint8_t* body, size_t size) {
    coop_room_message(&g.room, client, channel, body, size, openrac_net_ms());
}

static void refused(int reason) {
    const struct mp_client* c = rac4_mp_client();

    if (c != NULL && !c->room.in) {
        trouble(RAC4_COOP_REFUSED, reason);
    }
}

static void left(int kicked) {
    if (kicked && g.room.in) {
        trouble(RAC4_COOP_KICKED, 0);
    }
}

struct coop_room* rac4_coop_room(void) {
    if (!g.ready) {
        g.ready = 1;
        coop_room_init(&g.room);
    }

    return &g.room;
}

const char* rac4_coop_name(int seat) {
    static char names[COOP_ROOM_SEATS][MP_NAME];
    const struct mp_client* c = rac4_mp_client();
    const struct mp_member* member =
        c != NULL && g.room.in && seat >= 0 && seat < COOP_ROOM_SEATS ? mp_client_member_at(c, seat)
                                                                      : NULL;

    if (member == NULL) {
        return "";
    }

    rac4_front_bare_name(names[seat], sizeof names[seat], member->name);

    return names[seat];
}

void rac4_coop_online_open(void) {
    static const struct rac4_mp_campaign HANDLER = {message, refused, left};

    coop_room_use(rac4_coop_room(), NULL);
    g.unwanted = 0;
    trouble(RAC4_COOP_FINE, 0);
    rac4_mp_campaign(&HANDLER);
}

enum rac4_coop_trouble rac4_coop_take_trouble(int* reason) {
    const enum rac4_coop_trouble what = g.trouble;

    *reason = g.reason;
    trouble(RAC4_COOP_FINE, 0);

    return what;
}

/* ---- Into the campaign and out of it ---- */

static void loading(int seconds) {
    struct mp_client* c = rac4_mp_client();

    g.loading = seconds != 0;

    if (c != NULL) {
        mp_client_loading(c, seconds);
    }
}

static void start(const struct rac4_coop_plan* plan) {
    /* The models of the menus are the menus' program's. */
    rac4_skin_close();

    if (rac4_coop_start(plan)) {
        rac4_front_close();
        /* The menus open them again after it. */
        rac4_front_want_coop();
        return;
    }

    coop_room_ended(&g.room);
    trouble(RAC4_COOP_NO_START, 0);
}

static void follow_end(void) {
    const int end = rac4_coop_take_end();

    if (end == RAC4_COOP_GOES_ON) {
        return;
    }

    g.back = 1;

    if (g.loading) {
        loading(0);
    }
    if (end == RAC4_COOP_LEFT_BY_CHOICE) {
        rac4_coop_room_leave();
        return;
    }

    coop_room_ended(&g.room);

    /* Retrying will not help until the guest can write the temporary card. */
    if (end == RAC4_COOP_CARD_FAILED) {
        trouble(RAC4_COOP_CARD_ERROR, 0);
    } else {
        trouble(end == RAC4_COOP_LINK_LOST ? RAC4_COOP_LINK_OVER : RAC4_COOP_UNLIKE, 0);
    }
}

void rac4_coop_online_tick(void) {
    struct coop_room* const room = rac4_coop_room();
    struct rac4_coop_plan plan;

    coop_room_use(room, rac4_mp_client());
    coop_room_tick(room, openrac_net_ms());
    follow_end();

    if (g.unwanted && room->in) {
        rac4_coop_room_leave();
    } else if (g.unwanted && (room->client == NULL || !room->client->entering)) {
        g.unwanted = 0;
    }
    if (coop_room_take_start(room, &plan)) {
        start(&plan);
    }
}

void rac4_coop_room_leave(void) {
    struct mp_client* c = rac4_mp_client();

    g.unwanted = c != NULL && !c->room.in && c->entering;

    if (c != NULL && c->room.in && c->room.campaign) {
        mp_client_leave(c);
        coop_room_tick(&g.room, openrac_net_ms());
    }
}

int rac4_coop_take_return(void) {
    const int back = g.back;

    g.back = 0;

    return back;
}

/* ---- The campaign's link ---- */

/* The net's own turn, which hands the room's messages over too. */
static void pump(void) {
    rac4_mp_pump();
    coop_room_use(&g.room, rac4_mp_client());
    coop_room_tick(&g.room, openrac_net_ms());
}

static int link_send(int to, int channel, const uint8_t* bytes, size_t size) {
    struct mp_client* c = rac4_mp_client();

    if (c == NULL || !g.room.in) {
        return 0;
    }

    const int sent = mp_client_coop_send(c, to, channel, bytes, size);

    /* A tick's pads go at once, not with the next frame; so does what is said before a load. */
    if (sent && channel != COOP_STATE) {
        mp_client_pump(c);
    }

    return sent;
}

static size_t link_receive(int* from, int* channel, uint8_t bytes[COOP_STATE_MOST]) {
    /* What is here comes first: a turn of the net for each message would cost more than they do. */
    if (g.room.first == NULL) {
        pump();
    }

    return coop_room_receive(&g.room, from, channel, bytes);
}

static void link_wait(int ms) {
    const int64_t until = openrac_net_ms() + ms;

    for (;;) {
        pump();

        if (g.room.first != NULL || openrac_net_ms() >= until) {
            return;
        }

#ifdef _WIN32
        Sleep(1);
#else
        nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
#endif
    }
}

static unsigned link_here(void) {
    return coop_room_here(&g.room);
}

static unsigned link_seated(void) {
    return coop_room_seated(&g.room);
}

static void link_loads(int on) {
    loading(on ? LOAD_SECONDS : 0);
}

const struct coop_link* coop_link_room(void) {
    static const struct coop_link LINK =
        {link_send, link_receive, link_wait, link_here, link_seated, link_loads};

    return g.room.in ? &LINK : NULL;
}
