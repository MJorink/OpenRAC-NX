/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The team's marks on the map (common/lib/mp_pings.c) with this game's link, camera, collision and
 * reticle pictures. Up Your Arsenal's are rac3-pal/host/mp_ping.c and mp_ping_hud.c. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_pings.h"
#include "draw_state.h"
#include "mp_chat.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/mp_server.h"
#include "openrac/net_wire.h"
#include "rac4_game.h"
#include "views.h"

/* The maps as the settings number them, and how much further on their split-screen programs are. */
#define MAP_FIRST 41
#define MAP_LAST 54
#define SPLIT_LEVELS 20

/* The camera's rows, forward, left and up, a quadword each; the eye is two before them. */
#define CAMERA_ROWS 0x00229BE0u
#define CAMERA_EYE (CAMERA_ROWS - 0x20u)
/* The view context: the tangents of half the view (views.c). */
#define VIEW_CONTEXT 0x00237240u
#define VIEW_TAN_X 0xB0u
#define VIEW_TAN_Y 0xB4u

/* The collision query, the moby table it reads and its record of the hit (coll_line.c). */
int func_00441088(int from, int to, int flags, int moby, int x);
#define LINE_HIT 0x00239740u
#define MOBY_FIRST 0x0022140Cu
#define MOBY_END 0x00221410u
#define MOBY_BYTES 0x100u

/* Short words of the disc, and pictures every map has: the ring, the crosshair, the call for help and
 * the brackets of an item. */
static const PingStyle STYLES[PING_KINDS] = {
    {0x26, 0x66CCFF, 0x10FC, "Go here"},
    {0x27, 0x0F0FFF, 0x0117, "Enemy here"},
    {0x24, 0xFF0000, 0x0106, "Need help"},
    {0x23, 0x0FFF0F, 0x0105, "Item here"},
};

static int shows(int map) {
    const int level = GREF(int32_t, CURRENT_LEVEL);

    return rac4_match_map() && (level == map || level == map + SPLIT_LEVELS);
}

static int program(void) {
    return rac4_match_map() ? GREF(int32_t, CURRENT_LEVEL) : 0;
}

static int32_t session(void) {
    const struct mp_client* c = rac4_mp_client();

    return c != NULL ? c->session : 0;
}

static int locals(void) {
    const struct mp_client* c = rac4_mp_client();

    return c != NULL ? c->locals : 1;
}

static int ready(int32_t host) {
    const struct mp_client* c = rac4_mp_client();

    if (c == NULL || c->phase != MP_READY || !c->room.in || c->room.campaign
        || !rac4_match_started() || host != c->room.host) {
        return 0;
    }

    /* Until every hero stands on the map, the seats can still change. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        if (c->slot_client[slot] != 0xFF && rac4_match_hero(slot) == 0) {
            return 0;
        }
    }

    return 1;
}

static int send_ping(const uint8_t* body, size_t size) {
    struct mp_client* c = rac4_mp_client();

    return c != NULL && mp_client_packet(c, PACKET_PING, body, size);
}

static int logging(void) {
    return openrac_env_string("OPENRAC_RAC4_NET_LOG") != NULL;
}

static void line(const char* event, int32_t by, int slot, int id, unsigned generation, int map) {
    fprintf(
        stderr,
        "[info] rac4: ping %s session=%d slot=%d id=%d gen=%u map=%d\n",
        event,
        by,
        slot,
        id,
        generation,
        map
    );
}

void rac4_ping_use(void) {
    static const mp_ping_game GAME = {
        .first_map = MAP_FIRST,
        .last_map = MAP_LAST,
        .shows = shows,
        .program = program,
        .ready = ready,
        .session = session,
        .locals = locals,
        .now = openrac_net_ms,
        .send = send_ping,
        .silenced = openrac_staff_blocked,
        .logging = logging,
        .log = line,
    };

    mp_ping_use(&GAME);
}

static int is_unit(const float v[3]) {
    const float length = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];

    return length > 0.98f && length < 1.02f;
}

/* The view being drawn. The next one replaces all of it. */
static int camera_now(PingCamera* c) {
    const gaddr rows = OPENRAC_DATA(CAMERA_ROWS), context = OPENRAC_DATA(VIEW_CONTEXT);
    int width, height;
    rac4_view_canvas canvas;

    memset(c, 0, sizeof *c);
    memcpy(c->eye, G(OPENRAC_DATA(CAMERA_EYE)), sizeof c->eye);
    memcpy(c->forward, G(rows), sizeof c->forward);
    memcpy(c->left, G(rows + 0x10u), sizeof c->left);
    memcpy(c->up, G(rows + 0x20u), sizeof c->up);

    for (int i = 0; i < 3; i++) {
        if (!(c->eye[i] >= 0 && c->eye[i] < 1024)) {
            return 0;
        }
    }

    rac4_screen_size(&width, &height);
    c->ty = GREF(float, context + VIEW_TAN_Y);

    if (rac4_split_canvas(&canvas)) {
        c->split = 1;
        c->width = canvas.width;
        c->height = canvas.height;
        c->corner_x = canvas.left;
        c->corner_y = canvas.top;
        /* A view keeps the game's angle up and down and opens to its own shape. */
        c->tx =
            c->ty * (4.0f / 3.0f) * (canvas.width / (float)width) / (canvas.height / (float)height);
    } else {
        const float opened = openrac_game_view_opened();

        c->width = (float)width;
        c->height = (float)height;
        c->side = c->out = (float)openrac_game_hud_side();
        c->tx = GREF(float, context + VIEW_TAN_X) * opened;
        c->ty *= opened;
    }

    return is_unit(c->forward) && is_unit(c->left) && is_unit(c->up) && c->tx > 0.01f && c->tx < 20
           && c->ty > 0.01f && c->ty < 20;
}

/* Marks what stands in the middle of the view, or takes the own mark there away. */
static void put(const PingCamera* camera, int local, int slot, int kind) {
    const gaddr hero = rac4_match_hero(slot);
    const gaddr first = RAC4_HERE(gaddr, MOBY_FIRST), end = RAC4_HERE(gaddr, MOBY_END);
    PingPoint point;

    if (hero != 0 && first != 0 && end > first && (end - first) % MOBY_BYTES == 0) {
        const PingLook look =
            {func_00441088, OPENRAC_DATA(LINE_HIT), first, (end - first) / MOBY_BYTES, 1};

        if (mp_ping_look(camera, &look, GREF(int32_t, hero + HERO_MOBY), &point)) {
            mp_ping_put(local, slot, kind, point);
            return;
        }
    }

    mp_ping_missed(slot);
}

void rac4_ping_view(int local, const MpHud* hud) {
    const struct openrac_match_hud* over = &openrac_online.hud;
    PingCamera camera;
    int slot;
    const PingMarker* marks = mp_ping_marks(local, &slot);

    if (marks == NULL) {
        return;
    }

    const int choice = mp_ping_released(local);

    if (!camera_now(&camera)) {
        return;
    }
    if (choice != 0) {
        put(&camera, local, slot, choice - 1);
    }
    if (!over->visible || over->editor[local].open || over->scores[local]) {
        return;
    }

    mp_ping_draw(
        &camera,
        marks,
        openrac_net_ms(),
        openrac_online.ping.selection[local],
        local == 0 && openrac_online.ping.touch,
        STYLES,
        hud
    );
}
