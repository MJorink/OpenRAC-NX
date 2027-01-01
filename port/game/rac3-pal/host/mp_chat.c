/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The chat, the roster and the voice audience (common/lib/mp_talk.c) for this game: its link and
 * room, the lobby's own chat lines, and the places its voices come from. */
#include "../../common/lib/mp_text.h"
#include "mp_chat_feed.h"
#include "mp_hud_panel.h"
#include "mp_menus.h"
#include "mp_net_internal.h"
#include "mp_ping.h"
#include "mp_rooms.h"
#include "mp_wide.h"
#include "openrac/game_host.h"

#ifndef OPENRAC_CARD_TARGET
#define OPENRAC_CARD_TARGET "Other"
#endif
#ifndef OPENRAC_CARD_OFFICIAL
#define OPENRAC_CARD_OFFICIAL 0
#endif

/* The match settings' game mode (rac3_mp_ui_settings) and its values. */
#define SETTINGS_MODE 0x180u
#define MODE_SIEGE 0
#define MODE_CTF 1
#define MODE_DEATHMATCH 2

static void talk_line(const char* event, int32_t session, int value) {
    rac3_mp_log("[info] rac3: chat %s session=%d value=%d\n", event, session, value);
}

void mp_chat_name(char* dest, size_t size, const char* name) {
    char clean[129];
    if (!mp_text_clean(
            clean, (const uint8_t*)name, strlen(name), openrac_game_option("game_chat_filter", 1)
        )) {
        strcpy(clean, "?");
    }

    mp_text_game(dest, size, clean);
    mp_text_label(dest, size, dest);
}

static int32_t game_id(int32_t id) {
    const member m = {.id = id};

    return mp_net_member_game_id(&m);
}

/* The quick set: the match's mode on a map, the lobby set everywhere else. */
static int quick_mode(void) {
    const gaddr settings = openrac_online.match ? rac3_mp_ui_settings() : 0;
    switch (settings ? GREF(int32_t, settings + SETTINGS_MODE) : -1) {
        case MODE_SIEGE:
            return MP_QUICK_SIEGE;
        case MODE_CTF:
            return MP_QUICK_CTF;
        case MODE_DEATHMATCH:
            return MP_QUICK_DEATHMATCH;
        default:
            return MP_QUICK_LOBBY;
    }
}

static void talk_state(mp_talk_state* at) {
    const int overlay = openrac_game_loaded_overlay();
    *at = (mp_talk_state){.ready = srv.stream && srv.login == LOGIN_READY,
                          .extended = srv.chat,
                          .rooms = srv.rooms,
                          .session = srv.session,
                          .in_room = room.in,
                          .started = room.started,
                          .loading = room.loading,
                          .host = room.host,
                          .menu = overlay == 39,
                          .map = overlay >= 40 && overlay <= 55,
                          .placed = dme.heroes_ready,
                          .locals = mp_net_local_players(),
                          .quick = quick_mode()};
}

static void talk_out(int packet, const uint8_t* body, size_t size) {
    mp_net_srv_begin(packet, -1);
    mp_net_srv_bytes(body, size);
    mp_net_srv_end();
}

/* A server older than ROSTER already stamps CHAT with the session from PARTY_INFO. */
static int talk_member(int index, mp_talk_member* out) {
    if (index < 0 || index >= room.count) {
        return 0;
    }
    const member* m = room.m + index;
    *out = (mp_talk_member){.session = m->id, .client = m->index, .name = m->name};
    return 1;
}

static void talk_settled(void) {
    mp_resume_complete(0);
}

/* func_L39_0067F210 treats a type 1 N/R line as a lobby command. Build a new zeroed
 * 1/0x3C notice, including type 0 at +0x3C. The keyboard already echoed our line. */
static void talk_said(const struct openrac_chat_member* player, int channel, const char* text) {
    if (lobby.connected && openrac_game_loaded_overlay() == 39 && player->session != srv.session
        && channel != MP_TALK_TEAM) {
        uint8_t notice[0x80] = {0};
        put32(notice + 0x18, game_id(player->session));
        mp_text_game((char*)notice + 0x1c, 32, player->name);
        mp_text_game((char*)notice + 0x40, 64, text);
        mp_net_lobby_push(1, 0x3c, notice, sizeof notice);
    }
}

/* BuildViewMatrices leaves the actual eye and left axis here even for a spectator.
 * func_L39_00575CC8 looks up each character through the wide players table. Never
 * follow a character pointer while the next program is replacing the overlay. */
static int talk_ear(struct openrac_voice_scene* view) {
    const gaddr rows = OPENRAC_LDATA(39, RAC3_LADDR(39, 0x0024DE20u));

    if (rows < 0x20u || rows > GUEST_RAM_SIZE - 0x30u) {
        return 0;
    }

    memcpy(view->eye, G(rows - 0x20u), sizeof view->eye);
    memcpy(view->left, G(rows + 0x10u), sizeof view->left);
    memcpy(view->front, G(rows), sizeof view->front);
    memcpy(view->up, G(rows + 0x20u), sizeof view->up);

    return 1;
}

static int talk_character(int slot, float position[3]) {
    const gaddr hero = rac3_mp_wide_player(slot);
    if (!rac3_mp_wide_readable(hero, 0xB0u)) {
        return 0;
    }
    memcpy(position, G(hero + 0xA0u), 3 * sizeof(float));
    return 1;
}

/* The game thread sets the map's colour limit before reading a roster. */
static mp_talk_game talk_game = {
    .teams = kRac3DiscTeams,
    .version = NET_VERSION,
    .target = OPENRAC_CARD_TARGET,
    .official = OPENRAC_CARD_OFFICIAL,
    .state = talk_state,
    .now = mp_net_host_ms,
    .send = talk_out,
    .logging = mp_net_log,
    .log = talk_line,
    .game_id = game_id,
    .member = talk_member,
    .blocked = mp_contacts_blocked,
    .silenced = mp_filters_blocked,
    .delivered = mp_filters_delivered,
    .replayed = mp_filters_replayed,
    .named = mp_net_player_label,
    .settled = talk_settled,
    .said = talk_said,
    .frame = mp_panel_tick,
    .activity = mp_filters_activity,
    .ear = talk_ear,
    .character = talk_character,
};

int mp_chat_population(void) {
    return openrac_online.count ? openrac_online.count : 1;
}

void mp_chat_channel_player(int index, char name[32], int32_t* id) {
    if (index >= 0 && index < openrac_online.count) {
        const struct openrac_chat_member* player = openrac_online.members + index;
        mp_text_game(name, 32, player->name);
        *id = player->game_id;
        return;
    }

    mp_chat_name(name, 32, lobby.name);
    *id = mp_net_login_id();
}

/* The Medius fields have 64 bytes including the terminator. The keyboard
 * func_L39_006BBD80 explicitly limits public text to 0x3E characters. */
int mp_chat_check(const uint8_t* field, char text[129]) {
    const uint8_t* end = memchr(field, 0, 64);

    if (!end) {
        return 0;
    }

    const size_t n = (size_t)(end - field);
    const int count = mp_text_clean(text, field, n, 0);

    return count && count <= 62 && strlen(text) == n && !memcmp(text, field, n);
}

/* func_0017EC38 also carries hidden control whispers. Never rebroadcast
 * them, or a private message, to the public room. */
void mp_chat_request(const uint8_t* req, size_t size) {
    char text[129];

    if (size != 0x70 || get32(req + 0x28) || get32(req + 0x2c) != -1
        || !mp_chat_check(req + 0x30, text)) {
        if (mp_net_log()) {
            talk_line("drop=medius", srv.session, (int)size);
        }
        return;
    }
    if (!mp_talk_send(0, -1, text)) {
        rac3_mp_ui_game_notice(0x184F); /* Message Send Failed */
    }
}

void mp_chat_receive(int packet, reader body) {
    /* The HUD passes the roster's team to the active map's colour table. */
    talk_game.teams = rac3_team_count(kRac3Deathmatch, room.capacity);
    mp_talk_use(&talk_game);
    mp_talk_receive(packet, body);
}

void mp_chat_tick(void) {
    mp_talk_use(&talk_game);
    mp_talk_tick();
}

void mp_chat_open(void) {
    mp_talk_use(&talk_game);
    mp_talk_open();
    openrac_online.filters.available = !!openrac_game_option("game_list_available", 0);
    openrac_online.filters.voice = !!openrac_game_option("game_list_voice", 0);
    openrac_online.filters.hidden = !!openrac_game_option("game_host_hidden", 0);
    openrac_online.filters.same_platform = !!openrac_game_option("game_host_platform", 0);
    openrac_online.filters.same_input = !!openrac_game_option("game_host_input", 0);
    openrac_online.filters.trusted = !!openrac_game_option("game_host_trusted", 0);
    openrac_online.filters.actions = mp_filters_count();
    openrac_online.filters.label = srv.filters ? mp_filters_label : NULL;
    openrac_online.filters.run = mp_filters_secure() ? mp_filters_action : NULL;
    mp_room_refresh();
    mp_talk_tick();
}

void mp_chat_close(void) {
    mp_talk_end_feed();
    mp_match_close();
    mp_filters_reset();
    mp_contacts_close();
    openrac_online.filters.label = NULL;
    openrac_online.filters.run = NULL;
    mp_talk_close();
}

void mp_chat_logout(void) {
    mp_filters_logout();
    mp_talk_logout();
}
