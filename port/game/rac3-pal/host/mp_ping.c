/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The team's marks on the map (common/lib/mp_pings.c) with this game's maps, link and collision. */
#include "mp_ping.h"

#include <rac3_version.h>

#include "mp_hud_panel.h"
#include "mp_net_internal.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/social.h"

static int32_t ping_session(void) {
    return srv.session;
}

/* The split program for settings levels 40..45 can be the corresponding overlay ten higher. */
static int ping_shows(int map) {
    const int overlay = openrac_game_loaded_overlay();
    return overlay >= 40 && overlay <= 55 && overlay % 10 == map % 10;
}

static int ping_ready(int32_t host) {
    return room.in && !room.loading && host == room.host && room.started && dme.heroes_ready;
}

static int ping_out(const uint8_t* body, size_t size) {
    if (!mp_net_srv_room(size)) {
        return 0;
    }

    mp_net_srv_begin(PACKET_PING, -1);
    mp_net_srv_bytes(body, size);
    mp_net_srv_end();
    return 1;
}

static void ping_line(
    const char* event, int32_t session, int slot, int id, unsigned generation, int map
) {
    rac3_mp_log(
        "[info] rac3: ping %s session=%d slot=%d id=%d gen=%u map=%d\n",
        event,
        session,
        slot,
        id,
        generation,
        map
    );
}

static const mp_ping_game ping_game = {
    .first_map = 40,
    .last_map = 55,
    .shows = ping_shows,
    .program = openrac_game_loaded_overlay,
    .ready = ping_ready,
    .session = ping_session,
    .locals = mp_net_local_players,
    .now = mp_net_host_ms,
    .send = ping_out,
    .silenced = mp_filters_blocked,
    .logging = mp_net_log,
    .log = ping_line,
};

void rac3_ping_use(void) {
    mp_ping_use(&ping_game);
}

void mp_ping_receive(reader r) {
    rac3_ping_use();
    mp_ping_take(r);
}

/* The columns of MP_MAP after coll_line are the timing hook and the list's reset and swap. Use the
 * bounded public wrapper for exactly the active map, including NTSC-U 54/55. */
#define MP_MAP(                                                                                    \
    m,                                                                                             \
    vif0,                                                                                          \
    wad,                                                                                           \
    glow1,                                                                                         \
    glow2,                                                                                         \
    effect2,                                                                                       \
    tfrag,                                                                                         \
    ties,                                                                                          \
    shrubs,                                                                                        \
    mobys,                                                                                         \
    draw_side,                                                                                     \
    textures,                                                                                      \
    anim_chain,                                                                                    \
    tfrag_light,                                                                                   \
    tfrag_gifs,                                                                                    \
    tie_colours,                                                                                   \
    tie_gifs,                                                                                      \
    shrub_light,                                                                                   \
    shrub_gifs,                                                                                    \
    moby_gifs,                                                                                     \
    sky,                                                                                           \
    particles,                                                                                     \
    quad,                                                                                          \
    layout,                                                                                        \
    coll,                                                                                          \
    rate,                                                                                          \
    list_init,                                                                                     \
    list_swap,                                                                                     \
    split_tick                                                                                     \
)                                                                                                  \
    [m] = mp_func_L##m##_##coll,
static const rac3_coll_line_fn ping_lines[56] = {
#include "mp_maps.h"
};

rac3_coll_line_fn mp_ping_line(int map) {
    return map >= 0 && map < (int)(sizeof ping_lines / sizeof ping_lines[0]) ? ping_lines[map]
                                                                             : NULL;
}

/* func_L39_00588CE0 runs this after simulation and the retail reticle pass,
 * before changing the camera, scissor or player. No callback runs inside a ray. */
void mp_ping_view(int map, int local, const MpHud* hud) {
    int slot;
    const PingMarker* marks =
        map == openrac_game_loaded_overlay() ? mp_ping_marks(local, &slot) : NULL;
    if (!marks) {
        return;
    }
    const int choice = mp_ping_released(local);
    PingCamera camera;
    if (!mp_ping_camera(&camera)) {
        return;
    }
    if (choice) {
        const gaddr hero = rac3_mp_wide_player(slot);
        PingPoint point;

        if (rac3_mp_wide_readable(hero, 0x2528u) && ping_lines[map]
            && mp_ping_trace(&camera, ping_lines[map], GREF(int, hero + 0x2524u), &point)) {
            mp_ping_put(local, slot, choice - 1, point);
        } else {
            mp_ping_missed(slot);
        }
    }

    if (!openrac_online.hud.visible || openrac_online.hud.editor[local].open
        || openrac_online.hud.scores[local] || mp_panel_scores(local)) {
        return;
    }
    const MpHud calls = mp_hud_calls(hud);
    mp_ping_draw(
        &camera,
        marks,
        mp_net_host_ms(),
        openrac_online.ping.selection[local],
        local == 0 && openrac_online.ping.touch,
        rac3_ping_styles,
        &calls
    );
}
