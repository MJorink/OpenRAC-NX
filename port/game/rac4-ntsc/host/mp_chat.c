/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The chat, the roster and the voice audience (common/lib/mp_talk.c) for this game: its link and
 * room (mp_client.h), its map, its letters and the places its voices come from. Up Your Arsenal's is
 * rac3-pal/host/mp_chat.c. */
#include "mp_chat.h"

#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_pings.h"
#include "../../common/lib/mp_talk.h"
#include "../../common/lib/mp_text.h"
#include "mp_front_parts.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/mp_server.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"
#include "rac4_game.h"

#ifndef OPENRAC_CARD_TARGET
#define OPENRAC_CARD_TARGET "Other"
#endif
#ifndef OPENRAC_CARD_OFFICIAL
#define OPENRAC_CARD_OFFICIAL 0
#endif

/* Multiplayer's maps; the split screen's programs follow twenty further on. */
#define MAP_FIRST 41
#define MAP_LAST 74

/* The camera's rows, forward, left and up, a quadword each; the eye is two before them. */
#define CAMERA_ROWS 0x00229BE0u
#define CAMERA_EYE (CAMERA_ROWS - 0x20u)

static struct {
    int parted; /* the client knows this part */
    int up;     /* a login's chat is open */
    unsigned logins;
    int32_t account; /* whose lines and mutes are kept */
    /* Who was away in the last frame. */
    int away;
    int32_t gone[MP_ROOM_MAX];
} t;

/* ---- The map ---- */

int rac4_match_started(void) {
    const struct mp_client* c = rac4_mp_client();

    /* The server's word for it (room.started) is the host's alone. */
    return c != NULL && c->room.in && (c->room.started || rac4_mp_match_phase() >= MATCH_STARTING);
}

int rac4_match_map(void) {
    const int level = GREF(int32_t, CURRENT_LEVEL);

    return level >= MAP_FIRST && level <= MAP_LAST && rac4_in_level();
}

/* In a match they are the program's own data, whose address lies past the console's memory. */
gaddr rac4_match_settings(void) {
    return GREF(gaddr, NET_SETTINGS);
}

gaddr rac4_match_hero(int slot) {
    if (slot < 0 || slot >= mp_wide_slots() || !rac4_match_map()) {
        return 0;
    }

    return mp_wide_hero(slot);
}

float rac4_match_distance_squared(gaddr hero) {
    const gaddr eye = OPENRAC_DATA(CAMERA_EYE);
    float distance = 0;

    /* Compare in world space even when two heads project to the same pixel. */
    for (gaddr axis = 0; axis < 3 * sizeof(float); axis += sizeof(float)) {
        const float delta = GREF(float, hero + HERO_POSITION + axis) - GREF(float, eye + axis);

        distance += delta * delta;
    }

    return distance;
}

gaddr rac4_local_hero(int local) {
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr hero = rac4_match_hero(slot);

        if (hero != 0 && GREF(uint8_t, hero + HERO_LOCAL) != 0
            && GREF(uint8_t, hero + 0x2FEAu) == local) {
            return hero;
        }
    }

    return 0;
}

/* Every slot of the settings has its hero. */
static int all_placed(const struct mp_client* c) {
    int seats = 0;

    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        if (c->slot_client[slot] == 0xFF) {
            continue;
        }

        if (rac4_match_hero(slot) == 0) {
            return 0;
        }

        seats++;
    }

    return seats != 0;
}

/* ---- What the talk asks ---- */

static int quick_mode(void) {
    const gaddr settings = openrac_online.match ? rac4_match_settings() : 0;

    switch (settings != 0 ? GREF(uint8_t, settings + SETTINGS_MODE) : -1) {
        case MODE_CONQUEST:
            return MP_QUICK_CONQUEST;
        case MODE_CAPTURE_THE_FLAG:
            return MP_QUICK_CTF;
        case MODE_KING_OF_THE_HILL:
            return MP_QUICK_HILL;
        case MODE_DEATHMATCH:
        case MODE_JUGGERNAUT:
            return MP_QUICK_DEATHMATCH;
        default:
            return MP_QUICK_LOBBY;
    }
}

static void talk_state(mp_talk_state* at) {
    const struct mp_client* c = rac4_mp_client();

    *at = (mp_talk_state){.locals = 1};

    if (c == NULL) {
        return;
    }

    const int map = rac4_match_map();

    *at = (mp_talk_state){
        .ready = c->phase == MP_READY && c->resume.until == 0,
        .extended = (c->offer & OFFER_CHAT) != 0,
        .rooms = (c->offer & OFFER_CHAT) != 0 && (c->offer & OFFER_ROOMS) != 0,
        .session = c->session,
        .in_room = c->room.in,
        .started = rac4_match_started(),
        .loading = rac4_match_started() && !map,
        .host = c->room.host,
        .menu = GREF(int32_t, CURRENT_LEVEL) == 0,
        .map = map,
        .placed = map && all_placed(c),
        .locals = c->locals,
        .quick = quick_mode(),
    };
}

static void talk_out(int packet, const uint8_t* body, size_t size) {
    struct mp_client* c = rac4_mp_client();

    if (c != NULL) {
        mp_client_packet(c, packet, body, size);
    }
}

static int logging(void) {
    return openrac_env_string("OPENRAC_RAC4_NET_LOG") != NULL;
}

static void talk_line(const char* event, int32_t session, int value) {
    fprintf(stderr, "[info] rac4: chat %s session=%d value=%d\n", event, session, value);
}

static int talk_member(int index, mp_talk_member* out) {
    const struct mp_client* c = rac4_mp_client();

    if (c == NULL || index < 0 || index >= c->room.count) {
        return 0;
    }

    const struct mp_member* m = &c->room.member[index];

    *out = (mp_talk_member){.session = m->session, .client = m->client, .name = m->name};

    return 1;
}

static int talk_blocked(int32_t session, uint64_t account) {
    (void)account;
    return openrac_staff_blocked(session);
}

/* What the player's friends see of him. A room is entered by invitation, not from there. */
static void talk_activity(int platform, int input, const char* label) {
    const struct mp_client* c = rac4_mp_client();
    const openrac_social_profile* profile = openrac_social_read();

    char address[sizeof c->host + sizeof c->port], status[OPENRAC_FRIEND_STATUS + 1];

    if (c == NULL || profile == NULL || profile->invisible) {
        return;
    }

    rac4_mp_status(status, sizeof status);

    snprintf(
        address,
        sizeof address,
        strchr(c->host, ':') != NULL ? "[%s]:%s" : "%s:%s",
        c->host,
        c->port
    );
    openrac_social_activity(status, address, !c->room.in, platform, input, label);
}

static int talk_ear(struct openrac_voice_scene* view) {
    const gaddr rows = OPENRAC_DATA(CAMERA_ROWS);

    memcpy(view->eye, G(OPENRAC_DATA(CAMERA_EYE)), sizeof view->eye);
    memcpy(view->left, G(rows + 0x10u), sizeof view->left);
    memcpy(view->front, G(rows), sizeof view->front);
    memcpy(view->up, G(rows + 0x20u), sizeof view->up);

    return 1;
}

static int talk_character(int slot, float position[3]) {
    const gaddr hero = rac4_match_hero(slot);

    if (hero == 0) {
        return 0;
    }

    memcpy(position, G(hero + HERO_POSITION), 3 * sizeof(float));

    return 1;
}

static const mp_talk_game GAME = {
    .teams = MP_CHAT_TEAMS,
    .version = MP_VERSION,
    .target = OPENRAC_CARD_TARGET,
    .official = OPENRAC_CARD_OFFICIAL,
    .state = talk_state,
    .now = openrac_net_ms,
    .send = talk_out,
    .logging = logging,
    .log = talk_line,
    .member = talk_member,
    .blocked = talk_blocked,
    .silenced = openrac_staff_blocked,
    .delivered = openrac_staff_delivered,
    .replayed = openrac_staff_replayed,
    .activity = talk_activity,
    .ear = talk_ear,
    .character = talk_character,
};

/* ---- The letters ---- */

/* The composer's keys, a page each: the rows have 12, 12, 11 and 10. The disc has no keyboard for a
 * match, so these are the port's, with letters the fonts have. */
static const char* const KEYS[] = {
    "1234567890-="
    "qwertyuiop[]"
    "asdfghjkl;'"
    "zxcvbnm,./",
    "!@#$%^&*()_+"
    "QWERTYUIOP{}"
    "ASDFGHJKL:\""
    "ZXCVBNM<>?",
    "àáâãäåæçèéêë"
    "ìíîïñòóôõöøù"
    "úûüßÿ¡¿«»°ª"
    "º©®|~`\\+=$",
    "ÀÁÂÃÄÅÆÇÈÉÊË"
    "ÌÍÎÏÑÒÓÔÕÖØÙ"
    "ÚÛÜßÿ¡¿«»°ª"
    "º©®|~`\\+=$",
};

/* Gives the chat the game's alphabet and the composer's keyboard pages. */
static void share_letters(void) {
    struct openrac_match_hud* hud = &openrac_online.hud;

    rac4_front_glyphs(hud->glyphs);

    hud->pages = (int)(sizeof KEYS / sizeof *KEYS);
    memset(hud->keys, 0, sizeof hud->keys);

    for (int page = 0; page < hud->pages; page++) {
        const char* from = KEYS[page];

        for (int key = 0; key < 45 && *from != 0; key++) {
            int n = 0;

            do {
                hud->keys[page][key][n++] = *from++;
            } while (n < 3 && ((unsigned char)*from & 0xC0u) == 0x80u);
        }
    }
}

/* ---- A member's lost link ---- */

/* The server holds the seat of a player whose link is lost, and the others see him stand still:
 * the chat says why, and when he is back. */
static void tell_away(const struct mp_client* c) {
    int32_t gone[MP_ROOM_MAX];
    int count = 0;

    for (int i = 0; c->room.in && i < c->room.count; i++) {
        if (c->room.member[i].away) {
            gone[count++] = c->room.member[i].session;
        }
    }

    for (int i = 0; i < openrac_online.count; i++) {
        const struct openrac_chat_member* member = &openrac_online.members[i];
        int before = 0, now = 0;

        for (int k = 0; k < t.away; k++) {
            before |= t.gone[k] == member->session;
        }

        for (int k = 0; k < count; k++) {
            now |= gone[k] == member->session;
        }

        if (now != before && member->session != c->session) {
            mp_talk_event(member, now ? "lost the connection" : "is back");
        }
    }

    memcpy(t.gone, gone, sizeof t.gone);
    t.away = count;
}

/* ---- The link's life ---- */

/* The login went through. Its first packets come in the same read. */
static void begin(void) {
    if (!t.up) {
        const struct mp_client* c = rac4_mp_client();

        /* A lost link keeps what was said; somebody else on this console does not see it. */
        if (t.logins++ != 0 && c->account != t.account) {
            mp_talk_logout();
        }

        t.account = c->account;
        t.up = 1;
        share_letters();
        mp_talk_open();
    }
}

static int packet(void* user, int kind, openrac_net_reader body) {
    const struct mp_client* c = rac4_mp_client();

    (void)user;

    if (c != NULL && c->phase == MP_READY) {
        begin();
    }

    switch (kind) {
        case PACKET_CHAT:
        case PACKET_CHAT2:
        case PACKET_CARD:
        case PACKET_ROSTER:
        case PACKET_VOICE_ROSTER:
        case PACKET_WHISPER:
        case PACKET_ROOMS:
            mp_talk_receive(kind, body);
            return 1;

        case PACKET_PING:
            mp_ping_take(body);
            return 1;

        case PACKET_PARTY:
            if (openrac_net_read_u8(&body) != PARTY_RULES) {
                return 0;
            }

            mp_talk_rules(body);
            return 1;

        default:
            return 0;
    }
}

void rac4_talk_open(void) {
    static const struct rac4_mp_part part =
        {.extensions = EXT_PING | EXT_VOICE | EXT_VOICE_MUTE | EXT_ROOM_RULES, .packet = packet};

    if (!t.parted) {
        t.parted = rac4_mp_part(&part);
    }

    mp_talk_use(&GAME);
    rac4_ping_use();
}

void rac4_talk_tick(void) {
    const struct mp_client* c = rac4_mp_client();

    /* The stream is closed between attempts to recover the same seat. */
    if (c == NULL || (c->phase == MP_CLOSED && c->resume.until == 0)) {
        rac4_talk_close();
        return;
    }

    if (c->phase != MP_READY) {
        /* The seat is being asked back: what was said and marked stays. */
        rac4_match_hud_tick();
        return;
    }

    begin();
    mp_talk_tick();
    /* A room outside a match has voices too, and so has a campaign online all along. */
    openrac_online.staging = c->room.in && !openrac_online.match;
    mp_ping_tick();
    tell_away(c);
    rac4_match_hud_tick();
    rac4_spectate_tick();
}

void rac4_talk_close(void) {
    if (!t.up) {
        return;
    }

    t.up = 0;
    t.away = 0;
    openrac_online.dpad = 0;
    mp_talk_end_feed();
    mp_ping_clear();
    mp_talk_close();
}
