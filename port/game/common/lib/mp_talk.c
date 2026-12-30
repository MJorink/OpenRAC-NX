/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The server stamps CHAT2 with a session, never a name. ROSTER is independent
 * of the room's message queue so a slow map load cannot lose the chat audience.
 * Only the game thread pumps these frames and the window's input. */
#include "mp_talk.h"

#include <stdio.h>
#include <string.h>

#include "mp_pings.h"
#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/host_env.h"
#include "openrac/net_wire.h"
#include "openrac/openrac_mod.h"
#include "openrac/social.h"

/* CHAT2's channel when the server answers the sender why its line went nowhere. */
#define CHAT_REFUSED 3
/* The longest body of a packet written here: a line of 128 bytes or a card. */
#define TALK_BODY 512
/* A bit for each device a card can name (PACKET_CARD). */
#define MP_EVERY_DEVICE 63

static const mp_talk_game* talk;

void mp_talk_use(const mp_talk_game* use) {
    talk = use;
}

/* Never kept across a call: the link, the room and the program change under it. */
static mp_talk_state here(void) {
    mp_talk_state state = {0};
    /* The menus ask before the first link too. */
    if (talk) {
        talk->state(&state);
    }
    return state;
}

/* A packet being written. */
typedef struct {
    uint8_t bytes[TALK_BODY];
    size_t length;
} talk_body;

static void body_u8(talk_body* body, int v) {
    openrac_net_put_u8(body->bytes, &body->length, v);
}

static void body_i32(talk_body* body, int32_t v) {
    openrac_net_put_i32(body->bytes, &body->length, v);
}

static void body_bytes(talk_body* body, const void* p, size_t n) {
    openrac_net_put_bytes(body->bytes, &body->length, p, n);
}

static void body_text(talk_body* body, const char* text) {
    openrac_net_put_text(body->bytes, &body->length, text);
}

static void talk_send(int packet, const talk_body* body) {
    talk->send(packet, body->bytes, body->length);
}

typedef openrac_net_reader reader;
typedef struct openrac_chat_member chat_member;
typedef struct openrac_player_card chat_card;
typedef struct openrac_chat_line chat_line;

/* Private lines stay separate from public scrollback across room changes. */
static mp_room_list city_rooms;
static int same_history;

static struct chat_lines {
    int count;
    chat_line lines[64];
} city_chat, private_chat;

static struct chat_roster {
    int32_t host;
    int count;
    chat_member members[64];
    int32_t last_message[64];
    struct openrac_online_seat seats[24];
} roster;

/* Fold arrivals and departures for one account within ten seconds. */
static struct {
    int32_t session[64];
    uint64_t account[64];
    int64_t changed[64];
    unsigned next;
} announced;

/* Only membership changes use this switch. Host changes and mute feedback stay visible. */
static int announce(const chat_member* player) {
    if (!openrac_game_option("game_chat_events", 1)) {
        return 0;
    }

    const int64_t now = talk->now();
    for (int i = 0; i < 64; i++) {
        if (player->account ? announced.account[i] == player->account
                            : announced.session[i] == player->session) {
            int quiet = now - announced.changed[i] < 10000;
            announced.changed[i] = now;
            return !quiet;
        }
    }
    const unsigned index = announced.next++ % 64;
    announced.session[index] = player->session;
    announced.account[index] = player->account;
    announced.changed[index] = now;
    return 1;
}

static struct {
    int64_t card_at, credit_at, credit;
    int input, visible;
    int64_t social_at;
    char label[17];
    unsigned next, cursor;

    struct {
        char text[129];
        int64_t time;
        int quick;
    } sent[10];
} sending;

/* An account survives a reconnect. Guests are scoped to this connection. */
static struct {
    uint64_t account;
    int32_t session;
    int text;
    unsigned pings;
} muted[64];

static void chat_log(const char* event, int32_t session, int value) {
    if (talk->logging()) {
        talk->log(event, session, value);
    }
}

static chat_member* chat_lookup(chat_member* members, int count, int32_t id) {
    for (int i = 0; i < count; i++) {
        if (members[i].session == id) {
            return members + i;
        }
    }
    return NULL;
}

static chat_member* sender_of(int32_t id) {
    return chat_lookup(roster.members, roster.count, id);
}

static int filtering(void) {
    return openrac_game_option("game_chat_filter", 1);
}

static int blocked(int32_t session, uint64_t account) {
    return (talk->blocked && talk->blocked(session, account))
           || (talk->silenced && talk->silenced(session));
}

static int silenced(int32_t session) {
    return talk->silenced && talk->silenced(session);
}

static void delivered(int32_t sender, int32_t message) {
    if (talk->delivered) {
        talk->delivered(sender, message);
    }
}

static int available(int64_t now, const char* text, int quick) {
    const int64_t credit = sending.credit + now - sending.credit_at;
    sending.credit_at = now;
    sending.credit = credit > 4500 ? 4500 : credit;
    for (int i = 0; i < 10; i++) {
        if (sending.sent[i].text[0] && now - sending.sent[i].time < 10000
            && sending.sent[i].quick == quick && !strcmp(text, sending.sent[i].text)) {
            chat_log("drop=duplicate", here().session, quick);
            return 0;
        }
    }
    if (sending.credit < 1500) {
        chat_log("drop=rate", here().session, quick);
        return 0;
    }
    return 1;
}

static int spend(int64_t now, const char* text, int quick) {
    if (!available(now, text, quick)) {
        return 0;
    }
    sending.credit -= 1500;
    const unsigned i = sending.cursor++ % 10;
    sending.sent[i].time = now;
    sending.sent[i].quick = quick;
    snprintf(sending.sent[i].text, sizeof sending.sent[i].text, "%s", text);
    return 1;
}

int mp_talk_send(int team, int quick, const char* text) {
    const mp_talk_state at = here();
    const int channel = team ? MP_TALK_TEAM : at.in_room ? MP_TALK_PARTY : MP_TALK_LOBBY;
    char clean[129];
    if (!openrac_online.active || !at.ready || !openrac_game_option("game_chat", 1) || quick < -1
        || quick > 7 || (!at.extended && (channel != MP_TALK_PARTY || quick >= 0))
        || (at.extended && (!sender_of(at.session) || !!roster.host != !!at.in_room))
        || (team && (!at.in_room || sender_of(at.session)->team < 0))) {
        chat_log("drop=audience", at.session, channel);
        return 0;
    }
    /* Custom phrases are ordinary chat. Presets 0 to 7 travel as quick ids, the rest as their
     * exact English text (servers before the preset list refuse it from quick-only keys). */
    if (quick >= 0 && !openrac_game_option("game_quick_only", 0)
        && openrac_online.hud.phrases[quick][0]) {
        text = openrac_online.hud.phrases[quick];
        quick = -1;
    } else if (quick >= 0) {
        quick = mp_text_quick_slot(at.quick, quick);
        text = mp_text_quick(0, quick);
        if (quick >= 8) {
            quick = -1;
        }
    }
    if (quick < 0) {
        if (!text || !mp_text_clean(clean, (const uint8_t*)text, strlen(text), 0)
            || (openrac_game_option("game_quick_only", 0) && mp_text_quick_find(clean) < 0)) {
            chat_log("drop=text", at.session, channel);
            return 0;
        }
        text = clean;
    }
    if (!spend(talk->now(), text, quick)) {
        return 0;
    }
    talk_body body = {.length = 0};
    if (at.extended) {
        if (!++sending.next) {
            sending.next++;
        }
        body_u8(&body, channel);
        body_u8(&body, quick >= 0);
        body_i32(&body, (int32_t)sending.next);
        if (quick >= 0) {
            body_u8(&body, quick);
        } else {
            body_bytes(&body, text, strlen(text));
        }
        talk_send(PACKET_CHAT2, &body);
    } else {
        body_text(&body, text);
        talk_send(PACKET_CHAT, &body);
    }
    chat_log("send", at.session, channel);
    return 1;
}

/* Append to the bounded view used by the lobby. */
static void keep_line(struct chat_lines* lines, chat_line line) {
    if (lines->count == 64) {
        memmove(lines->lines, lines->lines + 1, 63 * sizeof line);
        --lines->count;
    }
    lines->lines[lines->count++] = line;
}

/* Start the display clock only when the map actually reaches the chat pass. */
int mp_talk_present(int64_t now) {
    if (!openrac_online.match || !openrac_online.hud.visible || here().loading) {
        return 0;
    }
    for (int i = openrac_online.lines - 1; i >= 0; --i) {
        chat_line* line = &openrac_online.history[i];
        if (line->shown < 0) {
            line->shown = now;
        }
    }
    return 1;
}

void mp_talk_end_feed(void) {
    for (int i = 0; i < openrac_online.lines; ++i) {
        chat_line* line = &openrac_online.history[i];
        if (line->shown < 0) {
            line->shown = line->time;
        }
    }
}

/* Queue match messages even when the game is between maps and has no HUD. */
static void history(chat_line line) {
    line.time = talk->now();
    const mp_talk_state at = here();
    line.shown = at.in_room && (at.started || at.loading || openrac_online.match) ? -1 : line.time;
    if (line.channel == MP_TALK_WHISPER) {
        keep_line(&private_chat, line);
        return;
    }
    if (openrac_online.lines == 64) {
        memmove(openrac_online.history, openrac_online.history + 1, 63 * sizeof line);
        openrac_online.lines--;
    }
    openrac_online.history[openrac_online.lines++] = line;
    if (!roster.host && line.channel == MP_TALK_LOBBY) {
        keep_line(&city_chat, line);
    }
}

/* Adds what a player did to the chat: `english` follows the name, in the game's language. */
static void system_line(const chat_member* player, const char* english) {
    if (player && !openrac_social_blocked(openrac_social_key(player->session))
        && openrac_game_option("game_chat", 1)) {
        chat_line line = {.team = -1, .quick = -1};
        const char* const action = openrac_say(english);
        size_t end = sizeof line.text - strlen(action) - 2;
        while (end && ((unsigned char)player->name[end] & 0xc0) == 0x80) {
            end--;
        }
        snprintf(line.text, sizeof line.text, "%.*s %s", (int)end, player->name, action);
        history(line);
    }
}

void mp_talk_event(const chat_member* player, const char* english) {
    if (player) {
        system_line(player, english);
    } else if (openrac_game_option("game_chat", 1)) {
        chat_line line = {.team = -1, .quick = -1};
        snprintf(line.text, sizeof line.text, "%s", openrac_say(english));
        history(line);
    }
}

/* How long the same refusal stays quiet after it was shown. */
#define REFUSAL_QUIET_MS 5000

/* The server passed the player's line to nobody. Says why, at most once per reason in
 * REFUSAL_QUIET_MS. Reasons: 0 muted, 1 quick chat only; anything else, or a body, is bad. */
static int refused(int reason, reader r) {
    static int64_t said[2];
    static const char* const why[2] =
        {"Your chat is muted on this server.", "Finish a few games to type. Quick chat works."};
    const int64_t now = talk->now();
    if (r.n || (unsigned)reason > 1) {
        return 0;
    }
    if (!said[reason] || now - said[reason] > REFUSAL_QUIET_MS) {
        said[reason] = now;
        chat_line line =
            {.team = -1, .quick = -1, .channel = here().in_room ? MP_TALK_PARTY : MP_TALK_LOBBY};
        snprintf(line.text, sizeof line.text, "%s", openrac_say(why[reason]));
        history(line);
    }
    return 1;
}

static int mute_index(const chat_member* player) {
    for (int i = 0; i < 64; i++) {
        if (player->account ? muted[i].account == player->account
                            : !muted[i].account && muted[i].session == player->session) {
            return i;
        }
    }
    return -1;
}

/* Guests have no lasting identity. The low bit mutes text and the next two mute each seat. */
static void mute_key(char key[48], uint64_t account) {
    snprintf(key, 48, "game_quiet_%llu", (unsigned long long)account);
}

static void read_mutes(chat_member* player) {
    if (player->account) {
        char key[48];
        mute_key(key, player->account);
        const unsigned saved = (unsigned)openrac_game_option(key, 0);
        player->muted = saved & 1;
        player->ping_muted = (saved >> 1) & 3;
        return;
    }
    const int i = mute_index(player);
    player->muted = i >= 0 && muted[i].text;
    player->ping_muted = i >= 0 ? muted[i].pings : 0;
}

/* Text belongs to a session. A split pair can be muted separately for pings. */
static void change_mute(int32_t id, int local) {
    chat_member* player = sender_of(id);
    if (!player || id == here().session) {
        return;
    }
    if (player->account) {
        char key[48];
        mute_key(key, player->account);
        const int bit = 1 << (local + 1);
        const int mask = openrac_game_option(key, 0) & 7;
        openrac_game_set_option(key, mask ^ bit);
        if (local >= 0) {
            mp_ping_forget(id, local);
        }
    } else {
        int at = mute_index(player);
        if (at < 0) {
            for (int i = 0; i < 64; i++) {
                if (!muted[i].session) {
                    at = i;
                    muted[i].session = id;
                    muted[i].account = player->account;
                    break;
                }
            }
        }
        if (at < 0) {
            return;
        }
        if (local < 0) {
            muted[at].text ^= 1;
        } else {
            muted[at].pings ^= 1u << local;
            mp_ping_forget(id, local);
        }
        if (!muted[at].text && !muted[at].pings) {
            memset(&muted[at], 0, sizeof muted[at]);
        }
    }
    read_mutes(player);
    chat_member* visible = openrac_online.members + (player - roster.members);
    visible->muted = player->muted;
    visible->ping_muted = player->ping_muted;
    if (local < 0) {
        chat_log("mute", id, player->muted);
        system_line(player, player->muted ? "muted" : "unmuted");
    } else {
        chat_log("ping-mute", id, (int)player->ping_muted);
    }
}

static void toggle_mute(int32_t id) {
    change_mute(id, -1);
}

static void toggle_ping(int32_t id, int local) {
    if (local >= 0 && local < 2) {
        change_mute(id, local);
    }
}

static int ascii_field(reader* r, char* out, size_t capacity, int required) {
    if (!openrac_net_read_field(r, out, capacity)) {
        return 0;
    }
    int visible = 0;
    for (; *out; out++) {
        if (*out < 32 || *out > 126) {
            return 0;
        }
        visible |= *out != ' ';
    }
    return visible || !required;
}

static int read_card(reader* r, chat_card* card) {
    if (!r->n) {
        return 0;
    }
    *card = (chat_card){.visibility = openrac_net_read_u8(r)};
    if (card->visibility < 2) {
        return 1;
    }
    if (card->visibility != 2 || !r->n || (card->platform = openrac_net_read_u8(r)) > 4
        || !ascii_field(r, card->other, sizeof card->other, card->platform == 4)
        || (card->platform != 4 && *card->other) || !r->n
        || (card->input = openrac_net_read_u8(r)) > 5
        || !ascii_field(r, card->version, sizeof card->version, 1)
        || !ascii_field(r, card->build, sizeof card->build, 1) || !r->n
        || (card->official = openrac_net_read_u8(r)) > 1) {
        return 0;
    }
    return openrac_net_read_field(r, card->mods, sizeof card->mods) && !strcmp(card->mods, "none");
}

static int read_player(reader* r, chat_member* player, int party) {
    char name[129];
    player->session = openrac_net_read_i32(r);
    if (player->session <= 0 || !openrac_net_read_field(r, name, sizeof name) || r->n < 10
        || !mp_text_clean(player->name, (const uint8_t*)name, strlen(name), filtering())) {
        return 0;
    }
    mp_text_label(player->name, sizeof player->name, player->name);
    player->game_id = talk->game_id ? talk->game_id(player->session) : 0;
    player->account = (uint64_t)(uint32_t)openrac_net_read_i32(r) << 32;
    player->account |= (uint32_t)openrac_net_read_i32(r);
    player->client = openrac_net_read_u8(r);
    read_mutes(player);
    player->team = -1;
    return (party ? player->client < 24 : player->client == 255) && read_card(r, &player->card);
}

/* Game Over sorts slot numbers. Capture who played in each slot while the
 * map is loaded, before returning to a room can reassign the seats. Keep
 * the team and identity so hiding a public card takes effect immediately. */
static void match_seats(void) {
    for (int slot = 0; slot < 24; ++slot) {
        const struct openrac_online_seat* seat = &openrac_online.seats[slot];
        const chat_member* p = sender_of(seat->session);
        if (p) {
            openrac_online.results[slot].session = p->session;
            openrac_online.results[slot].local = seat->local;
            openrac_online.results[slot].team = seat->team;
            openrac_online.results[slot].account = p->account;
        }
    }
}

/* A full roster can carry the same privacy change as a single card update. */
static void hide_history(const chat_member* player) {
    if (player->card.visibility < 2) {
        for (int i = 0; i < openrac_online.lines; ++i) {
            if (openrac_online.history[i].sender == player->session) {
                openrac_online.history[i].card = player->card;
            }
        }
    }
}

/* Who came to and left the lobby says nothing about the game just entered, nor the other way. */
static void forget_events(void) {
    int kept = 0;

    for (int i = 0; i < openrac_online.lines; ++i) {
        if (openrac_online.history[i].sender != 0) {
            openrac_online.history[kept++] = openrac_online.history[i];
        }
    }
    openrac_online.lines = kept;
}

/* Membership, host and seat updates come from one snapshot. Roster events
 * are generated locally so users cannot send a system notification. */
static void publish_roster(struct chat_roster* next) {
    if (roster.count && !!roster.host == !!next->host) {
        for (int i = 0; i < roster.count; i++) {
            if (!chat_lookup(next->members, next->count, roster.members[i].session)) {
                chat_log("leave", roster.members[i].session, roster.members[i].client);
                /* In a match the map prints its own departure line (text 0x1877):
                 * "<name> has left the game.". */
                if (!openrac_online.match && announce(roster.members + i)) {
                    system_line(roster.members + i, "left");
                }
            }
        }
        for (int i = 0; i < next->count; i++) {
            const chat_member* previous = sender_of(next->members[i].session);
            if (previous && previous->account == next->members[i].account) {
                const int old = (int)(previous - roster.members);
                next->last_message[i] = roster.last_message[old];
                next->members[i].ping_ms_plus_one = openrac_online.members[old].ping_ms_plus_one;
            } else {
                chat_log("join", next->members[i].session, next->members[i].client);
                if (announce(next->members + i)) {
                    system_line(next->members + i, "joined");
                }
            }
        }
        if (roster.host != next->host) {
            system_line(chat_lookup(next->members, next->count, next->host), "is now host");
        }
    } else if (roster.count) {
        forget_events();
    }
    openrac_online.voice.revision = 0; /* Await the corresponding voice audience. */
    if (roster.host != next->host || memcmp(roster.seats, next->seats, sizeof roster.seats)) {
        mp_ping_clear();
    }
    for (int i = 0; i < next->count; ++i) {
        hide_history(&next->members[i]);
        if (talk->named) {
            talk->named(next->members[i].session, next->members[i].name);
        }
    }
    roster = *next;
    openrac_online.host = next->host;
    openrac_online.count = next->count;
    memcpy(openrac_online.members, next->members, sizeof next->members);
    memcpy(openrac_online.seats, next->seats, sizeof next->seats);
    if (openrac_online.match && next->host) {
        match_seats();
    }
    chat_log("roster", next->host, next->count);
}

/* A pre-extension server already stamps CHAT with the session from PARTY_INFO.
 * Keep mute and display available, without inventing teams or public cards. */
static void legacy_roster(void) {
    struct chat_roster next = {.host = here().host};
    mp_talk_member member;
    int same = 1;
    while (talk->member && next.count < 64 && talk->member(next.count, &member)) {
        same &= next.count < roster.count && member.session == roster.members[next.count].session;
        chat_member* player = next.members + next.count++;
        player->session = member.session;
        player->game_id = talk->game_id ? talk->game_id(player->session) : 0;
        player->client = member.client;
        player->team = -1;
        read_mutes(player);
        snprintf(player->name, sizeof player->name, "%s", member.name);
    }
    if (roster.host == next.host && roster.count == next.count && same) {
        return;
    }
    publish_roster(&next);
}

/* Validate every member and local ordinal before replacing the previous snapshot.
 * A malformed update must never assign a message or card to a recycled slot. */
static int read_roster(reader r) {
    struct chat_roster next = {0};
    next.host = openrac_net_read_i32(&r);
    next.count = openrac_net_read_u8(&r);
    const mp_talk_state at = here();
    const int limit = next.host ? 24 : (at.rooms ? 64 : 32);
    if (!next.count || next.count > limit) {
        return 0;
    }
    unsigned clients = 0;
    for (int i = 0; i < next.count; i++) {
        chat_member* player = next.members + i;
        if (!read_player(&r, player, next.host) || chat_lookup(next.members, i, player->session)) {
            return 0;
        }
        if (next.host) {
            const unsigned bit = 1u << player->client;
            if (clients & bit) {
                return 0;
            }
            clients |= bit;
        }
    }
    if (!r.n || !chat_lookup(next.members, next.count, at.session)
        || (next.host && !chat_lookup(next.members, next.count, next.host))) {
        return 0;
    }
    const int seats = openrac_net_read_u8(&r);
    if (seats > (next.host ? 24 : 0) || r.n != (size_t)seats * 7) {
        return 0;
    }
    int locals[24] = {0};
    for (int i = 0; i < seats; i++) {
        const int32_t id = openrac_net_read_i32(&r);
        chat_member* player = chat_lookup(next.members, next.count, id);
        const int local = openrac_net_read_u8(&r);
        const int slot = openrac_net_read_u8(&r);
        const int team = openrac_net_read_u8(&r);
        if (!player || slot >= 24 || next.seats[slot].session || local >= 4
            || locals[player->client]++ != local || (team >= talk->teams && team != 255)) {
            return 0;
        }
        next.seats[slot].session = id;
        next.seats[slot].local = local;
        next.seats[slot].team = team == 255 ? -1 : team;
        player->team = team == 255 || (local && player->team != team) ? -1 : team;
    }
    publish_roster(&next);
    if (!next.host && talk->settled) {
        talk->settled();
    }
    return 1;
}

static void deliver(const chat_member* player, int channel, int quick, const char* text) {
    chat_line line =
        {.sender = player->session,
         .team = player->team,
         .channel = channel,
         .quick = quick,
         .card = player->card};
    snprintf(line.name, sizeof line.name, "%s", player->name);
    snprintf(line.text, sizeof line.text, "%s", text);
    history(line);
    if (talk->said) {
        talk->said(player, channel, text);
    }
    chat_log("receive", player->session, channel);
}

static int read_line(int packet, reader r, int32_t id) {
    char text[129];
    int channel = MP_TALK_PARTY, format = 0;
    int32_t message = 0;
    const mp_talk_state at = here();
    const chat_member* player = sender_of(id);
    chat_member legacy = {.session = id, .team = -1};
    if (packet == PACKET_CHAT) {
        mp_talk_member old;
        int known = 0;
        for (int i = 0; !known && talk->member && talk->member(i, &old); i++) {
            known = old.session == id;
        }
        const size_t length = r.n >= 2 ? (size_t)openrac_net_read_u16(&r) : 0;
        if (!known || !at.in_room || !length || length != r.n) {
            return 0;
        }
        if (!player) {
            snprintf(legacy.name, sizeof legacy.name, "%s", old.name);
            read_mutes(&legacy);
            player = &legacy;
        }
    } else {
        if (r.n < 6) {
            return 0;
        }
        channel = openrac_net_read_u8(&r);
        format = openrac_net_read_u8(&r);
        message = openrac_net_read_i32(&r);
        /* A refusal of the player's own line carries no text. */
        if (channel == CHAT_REFUSED) {
            return id == at.session && message && refused(format, r);
        }
        if (!r.n || !player) {
            return 0;
        }
        if ((!message && (format || channel != MP_TALK_PARTY))
            || (message && roster.last_message[player - roster.members] == message)) {
            return 0;
        }
        if (channel > MP_TALK_TEAM || format > 1 || !!roster.host != (channel != MP_TALK_LOBBY)) {
            return 0;
        }
        const chat_member* self = sender_of(at.session);
        if (channel == MP_TALK_TEAM && (!self || self->team < 0 || player->team != self->team)) {
            return 0;
        }
    }
    if (player->muted || blocked(id, player->account) || !openrac_game_option("game_chat", 1)) {
        return 0;
    }
    if (format) {
        if (r.n != 1 || r.p[0] >= 8) {
            return 0;
        }
        deliver(player, channel, r.p[0], mp_text_quick(0, r.p[0]));
    } else {
        /* Quick chat only still shows the presets that travel as text. */
        if (!mp_text_clean(text, r.p, r.n, filtering())
            || (openrac_game_option("game_quick_only", 0) && mp_text_quick_find(text) < 0)) {
            return 0;
        }
        deliver(player, channel, mp_text_quick_find(text), text);
    }
    if (packet == PACKET_CHAT2) {
        delivered(id, message);
    }
    if (message) {
        roster.last_message[player - roster.members] = message;
    }
    return 1;
}

/* Never infer eligibility from a missing team. Packet 21 is also sent on a phase
 * change when the same seats become private, before any new speech can play. */
static int voice_roster(reader r) {
    int states[64] = {0};
    if (r.n < 6 || (!roster.host && !here().rooms)) {
        return 0;
    }
    const int32_t revision = openrac_net_read_i32(&r);
    const int mode = openrac_net_read_u8(&r);
    const int count = openrac_net_read_u8(&r);
    if (revision <= 0 || mode > 2 || (!roster.host && mode) || count > roster.count
        || r.n != 5u * count) {
        return 0;
    }
    for (int i = 0; i < count; i++) {
        const chat_member* peer = sender_of(openrac_net_read_i32(&r));
        const int allowed = openrac_net_read_u8(&r);
        if (!peer || allowed > 1 || states[peer - roster.members]) {
            return 0;
        }
        states[peer - roster.members] = 1 + allowed;
    }
    for (int i = 0; i < roster.count; i++) {
        roster.members[i].voice = states[i];
        openrac_online.members[i].voice = silenced(roster.members[i].session) ? 0 : states[i];
    }
    openrac_online.voice.revision = (uint32_t)revision;
    openrac_online.voice.mode = mode;
    chat_log("voice-roster", here().session, revision);
    return 1;
}

const mp_room_list* mp_rooms(void) {
    return &city_rooms;
}

int mp_room_join(int index) {
    const mp_talk_state at = here();
    if (!at.rooms || !at.ready || at.in_room || index < 0 || index >= city_rooms.count
        || city_rooms.rows[index].players >= 64) {
        return 0;
    }
    city_rooms.notice = NULL;
    talk_body body = {.length = 0};
    body_u8(&body, 0);
    body_u8(&body, index);
    talk_send(PACKET_ROOMS, &body);
    return 1;
}

const chat_member* mp_room_players(int* count) {
    *count = roster.host ? 0 : roster.count;
    return openrac_online.members;
}

const chat_line* mp_room_lines(int* count) {
    *count = city_chat.count;
    return city_chat.lines;
}

const chat_line* mp_whispers(int* count) {
    *count = private_chat.count;
    return private_chat.lines;
}

void mp_room_talk(int held) {
    openrac_online.voice.push = openrac_online.voice.lobby && held;
}

int mp_whisper(int32_t session, const char* text) {
    char clean[129];
    const chat_member* peer = sender_of(session);
    const mp_talk_state at = here();
    if (!at.rooms || !at.ready || session <= 0 || session == at.session || !text
        || !openrac_game_option("game_chat", 1) || openrac_game_option("game_quick_only", 0)
        || (talk->blocked && talk->blocked(session, peer ? peer->account : 0))
        || !mp_text_clean(clean, (const uint8_t*)text, strlen(text), 0)
        || !spend(talk->now(), clean, -1)) {
        return 0;
    }
    if (!++sending.next) {
        ++sending.next;
    }
    city_rooms.notice = NULL;
    talk_body body = {.length = 0};
    body_i32(&body, session);
    body_i32(&body, (int32_t)sending.next);
    body_bytes(&body, clean, strlen(clean));
    talk_send(PACKET_WHISPER, &body);
    return 1;
}

/* A room change starts a fresh public scrollback. Keep private messages and mutes. */
static int city_list(reader r) {
    mp_room_list next = {0};
    if (r.n < 2) {
        return 0;
    }
    next.selected = openrac_net_read_u8(&r);
    next.count = openrac_net_read_u8(&r);
    if (next.count > 32 || next.selected >= next.count) {
        return 0;
    }
    for (int i = 0; i < next.count; ++i) {
        char name[49], clean[129];
        if (!openrac_net_read_field(&r, name, sizeof name) || !r.n
            || !mp_text_clean(clean, (const uint8_t*)name, strlen(name), filtering())
            || strlen(clean) >= sizeof name) {
            return 0;
        }
        strcpy(next.rows[i].name, clean);
        next.rows[i].players = openrac_net_read_u8(&r);
        if (next.rows[i].players > 64) {
            return 0;
        }
    }
    if (r.n) {
        return 0;
    }
    same_history = city_rooms.count && next.selected == city_rooms.selected && !roster.host;
    if (!same_history) {
        memset(&city_chat, 0, sizeof city_chat);
        memset(&roster, 0, sizeof roster);
        memset(&announced, 0, sizeof announced);
        openrac_online.count = 0;
        openrac_online.voice.revision = 0;
        openrac_online.voice.push = 0;
    }
    city_rooms = next;
    return 1;
}

/* Unknown indices or duplicate updates reject the whole frame. */
static int city_delta(reader r) {
    mp_room_list next = city_rooms;
    uint32_t seen = 0;
    if (!r.n || (r.n & 1)) {
        return 0;
    }
    while (r.n) {
        const int index = openrac_net_read_u8(&r);
        const int players = openrac_net_read_u8(&r);
        if (index >= next.count || players > 64 || (seen & (1u << index))) {
            return 0;
        }
        seen |= 1u << index;
        next.rows[index].players = players;
    }
    city_rooms = next;
    return 1;
}

/* The relay stamps senders outside the live roster. */
static int city_line(reader r, int whisper) {
    chat_member peer = {.team = -1};
    char name[129];
    peer.session = openrac_net_read_i32(&r);
    if (peer.session <= 0 || !openrac_net_read_field(&r, name, sizeof name)
        || r.n < (whisper ? 17u : 14u)
        || !mp_text_clean(peer.name, (const uint8_t*)name, strlen(name), filtering())) {
        return 0;
    }
    mp_text_label(peer.name, sizeof peer.name, peer.name);
    peer.account = (uint64_t)(uint32_t)openrac_net_read_i32(&r) << 32;
    peer.account |= (uint32_t)openrac_net_read_i32(&r);
    const int32_t to = whisper ? openrac_net_read_i32(&r) : 0;
    const int32_t message = openrac_net_read_i32(&r);
    const int32_t self = here().session;
    const int format = whisper ? 0 : openrac_net_read_u8(&r);
    read_mutes(&peer);
    if (!message || format > 1
        || (whisper && (to <= 0 || to == peer.session || (to != self && peer.session != self)))
        || peer.muted || (talk->blocked && talk->blocked(peer.session, peer.account))
        || !openrac_game_option("game_chat", 1)
        || (whisper && openrac_game_option("game_quick_only", 0))) {
        return 0;
    }
    chat_line line =
        {.sender = peer.session,
         .destination = to,
         .team = -1,
         .quick = -1,
         .channel = whisper ? MP_TALK_WHISPER : MP_TALK_LOBBY};
    strcpy(line.name, peer.name);
    if (format) {
        if (r.n != 1 || *r.p >= 8) {
            return 0;
        }
        line.quick = *r.p;
        snprintf(line.text, sizeof line.text, "%s", mp_text_quick(0, *r.p));
    } else {
        /* Quick chat only still shows the presets that travel as text. */
        if (!mp_text_clean(line.text, r.p, r.n, filtering())
            || (openrac_game_option("game_quick_only", 0) && mp_text_quick_find(line.text) < 0)) {
            return 0;
        }
        line.quick = mp_text_quick_find(line.text);
    }
    if (!whisper && same_history && talk->replayed && talk->replayed(peer.session, message)) {
        return 1;
    }
    history(line);
    delivered(peer.session, message);
    return 1;
}

/* All lobby and direct message operations have an exact envelope. */
static int city_frame(int packet, reader r) {
    if (!r.n) {
        return 0;
    }
    const int op = openrac_net_read_u8(&r);
    if (packet == PACKET_WHISPER) {
        if (!op && r.n == 4 && openrac_net_read_i32(&r) > 0) {
            city_rooms.notice = "Player unavailable";
            return 1;
        }
        return op == 1 && city_line(r, 1);
    }
    switch (op) {
        case 0:
            return city_list(r);
        case 1:
            return city_delta(r);
        case 2:
            return r.n && city_rooms.count && !roster.host
                   && openrac_net_read_u8(&r) == city_rooms.selected && city_line(r, 0);
        case 3:
            if (!r.n) {
                city_rooms.notice = "Can't join this room";
                return 1;
            }
            return 0;
        default:
            return 0;
    }
}

void mp_talk_receive(int packet, reader body) {
    const mp_talk_state at = here();
    if (!openrac_online.active || (packet != PACKET_CHAT && !at.extended)) {
        return;
    }
    if (packet == PACKET_ROOMS || packet == PACKET_WHISPER) {
        if (at.rooms && !city_frame(packet, body)) {
            delivered(0, 0);
            chat_log("drop=room", 0, packet);
        }
        return;
    }
    if (packet == PACKET_VOICE_ROSTER) {
        if (!voice_roster(body)) {
            openrac_online.voice.revision = 0;
            chat_log("drop=voice-roster", here().session, (int)body.n);
        }
        return;
    }
    if (packet == PACKET_ROSTER) {
        if (!read_roster(body)) {
            chat_log("drop=roster", here().session, (int)body.n);
        }
        return;
    }
    const int32_t id = openrac_net_read_i32(&body);
    if (packet == PACKET_CARD) {
        chat_member* player = sender_of(id);
        chat_card card;
        if (!player || !read_card(&body, &card) || body.n) {
            chat_log("drop=card", id, (int)body.n);
            return;
        }
        player->card = card;
        openrac_online.members[player - roster.members].card = card;
        hide_history(player);
    } else if (!read_line(packet, body, id)) {
        if (packet == PACKET_CHAT2) {
            delivered(0, 0);
        }
        chat_log("drop=line", id, packet);
    }
}

/* What the room said of itself (PARTY_RULES), which comes before the game has the room. */
static struct {
    unsigned inputs; /* the devices it takes, 0 for a server that does not say */
    int in;          /* the room was there at the last look */
    unsigned told;   /* the devices the player was told of in this match */
} device_rules;

void mp_talk_rules(openrac_net_reader body) {
    const unsigned inputs = body.n ? (unsigned)openrac_net_read_u8(&body) : 0;

    /* A server that knows more devices than this port is not understood. */
    if (!inputs || inputs > MP_EVERY_DEVICE) {
        chat_log("drop=rules", here().session, (int)inputs);
        return;
    }

    device_rules.inputs = inputs;
}

/* Tells the player once a match that device `input` does nothing in it. */
static void tell_refused(int input, const char* english) {
    const unsigned bit = 1u << input;

    if (openrac_online.room.refused & ~device_rules.told & bit) {
        device_rules.told |= bit;
        mp_talk_event(NULL, english);
    }
}

/* Publishes the rules of the room `at` tells of, and ends them with it. */
static void follow_rules(const mp_talk_state* at) {
    if (device_rules.in && !at->in_room) {
        device_rules.inputs = 0;
    }

    device_rules.in = at->in_room;
    openrac_online.room.inputs = at->in_room ? device_rules.inputs : 0;
    openrac_online.room.play = at->in_room && at->map;

    if (!openrac_online.room.play) {
        openrac_online.room.refused = device_rules.told = 0;
        /* A key pressed on the way in must not reach the card: the one sent let the player in. */
        const int input = openrac_online.input;

        if ((input == OPENRAC_INPUT_KEYS || input == OPENRAC_INPUT_TOUCH)
            && !openrac_room_takes(input) && sending.input >= 0) {
            openrac_online.input = sending.input;
        }

        return;
    }

    tell_refused(OPENRAC_INPUT_KEYS, "Keyboard and mouse are off in this game.");
    tell_refused(OPENRAC_INPUT_TOUCH, "Touch controls are off in this game.");
}

/* Publish only the last device in the debounce interval. Mod admission has
 * already refused every nonempty inventory before opening the game link. */
static void send_card(int input, int visible) {
    const char* label = "";
#if defined(__ANDROID__)
    const int platform = 3;
#elif defined(_WIN32)
    const int platform = 0;
#elif defined(__APPLE__) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
    const int platform = 2;
#elif defined(__linux__)
    const int platform = 1;
#else
    const int platform = 4;
    char target[17];
    snprintf(target, sizeof target, "%.16s", talk->target);
    label = target;
#endif
    openrac_online.filters.platform = platform;
    snprintf(sending.label, sizeof sending.label, "%s", label);
    talk_body body = {.length = 0};
    body_u8(&body, platform);
    body_text(&body, label);
    body_u8(&body, input);
    body_text(&body, openrac_online.version ? openrac_online.version : talk->version);
    body_text(&body, openrac_build_commit());
    body_u8(&body, talk->official);
    body_text(&body, "none");
    body_u8(&body, visible);
    talk_send(PACKET_CARD, &body);
    chat_log("card", here().session, visible);
}

/* Voices have a place only with one player on this console. In a split screen no direction is right
 * for both players, so they sound the same for both. */
static void voice_tick(void) {
    struct openrac_voice_scene* view = &openrac_online.voice;
    const mp_talk_state at = here();
    if (!at.in_room) {
        view->game_muted = 0;
    }
    if (!openrac_online.voice_tick) {
        return;
    }
    /* PARTY_INFO waits for the room's turn and can trail the roster in the same TLS read. */
    view->lobby = at.rooms && !at.in_room && !roster.host && city_rooms.count && view->revision
                  && view->mode == 0;
    view->admitted = view->lobby || (at.in_room && at.host == roster.host && roster.host != 0);
    view->spatial = 0;
    view->team_places = 0;

    if (view->admitted && view->revision && (view->mode == 1 || view->mode == 2)
        && openrac_online.match && !at.loading && at.placed && at.locals == 1
        && openrac_game_option("game_voice", 0)) {
        if (talk->ear && talk->ear(view)) {
            /* Team voices stay centred. The player's radio effect still needs their places. */
            view->spatial = view->mode == 1;
            view->team_places = view->mode == 2;
        }

        for (int slot = 0; slot < 24; slot++) {
            view->heroes[slot].valid =
                talk->character && talk->character(slot, view->heroes[slot].position);
        }
    }
    for (int i = 0; i < roster.count; i++) {
        openrac_online.members[i].voice =
            silenced(roster.members[i].session) ? 0 : roster.members[i].voice;
    }
    openrac_online.voice_tick(talk->logging());
}

void mp_talk_tick(void) {
    const mp_talk_state at = here();

    follow_rules(&at);

    if (!openrac_online.active || !at.ready) {
        return;
    }
    const int match = at.in_room && at.map;
    if (match && !openrac_online.match) {
        memset(openrac_online.results, 0, sizeof openrac_online.results);
        match_seats();
    }
    openrac_online.match = match;
    if (talk->frame) {
        talk->frame();
    }
    const int only = openrac_game_option("game_quick_only", 0);
    const int set = here().quick;
    for (int i = 0; i < 8; ++i) {
        const char* custom = openrac_online.hud.phrases[i];
        openrac_online.quick[i] =
            !only && *custom ? custom : mp_text_quick(0, mp_text_quick_slot(set, i));
    }
    if (!at.menu || !at.in_room) {
        openrac_online.staging = 0;
    }
    if (!at.extended) {
        legacy_roster();
        return;
    }
    mp_ping_tick();
    voice_tick();
    const int input = openrac_online.input;
    const int visible = !!openrac_game_option("game_card_visible", 1);
    if (sending.input != input || sending.visible != visible) {
        const int64_t now = talk->now();
        if (sending.input < 0 || now - sending.card_at >= 2100) {
            sending.input = input;
            sending.visible = visible;
            sending.card_at = now;
            send_card(input, visible);
            sending.social_at = 0;
        }
    }
    /* Refresh local profile changes twice a minute without a hub round trip. */
    if (talk->now() >= sending.social_at) {
        sending.social_at = talk->now() + 30000;
        (void)openrac_social_refresh();
        if (talk->activity) {
            talk->activity(
                visible ? openrac_online.filters.platform : -1,
                visible ? input : -1,
                visible ? sending.label : ""
            );
        }
    }
}

void mp_talk_open(void) {
    const mp_talk_state at = here();
    (void)openrac_social_refresh();
    openrac_online.active = 1;
    openrac_online.extended = at.extended;
    openrac_online.session = at.session;
    openrac_online.send = mp_talk_send;
    openrac_online.mute = toggle_mute;
    openrac_online.mute_ping = toggle_ping;
    openrac_online.now = talk->now;
    for (int i = 0; i < 8; i++) {
        openrac_online.quick[i] = mp_text_quick(0, mp_text_quick_slot(MP_QUICK_LOBBY, i));
    }
    memset(&sending, 0, sizeof sending);
    sending.input = -1;
    sending.social_at = talk->now() + 30000;
    sending.credit = 4500;
    sending.credit_at = talk->now();
}

void mp_talk_close(void) {
    const mp_talk_state at = here();

    follow_rules(&at);
    mp_talk_end_feed();
    memset(&city_rooms, 0, sizeof city_rooms);
    memset(&city_chat, 0, sizeof city_chat);
    memset(&private_chat, 0, sizeof private_chat);
    if (openrac_online.voice_close) {
        openrac_online.voice_close(0);
    }
    memset(&openrac_online.hud, 0, sizeof openrac_online.hud);
    memset(&openrac_online.voice, 0, sizeof openrac_online.voice);
    openrac_online.active = openrac_online.match = openrac_online.extended = 0;
    openrac_online.staging = 0;
    openrac_online.count = 0;
    openrac_online.session = openrac_online.host = 0;
    mp_ping_clear();
    memset(&roster, 0, sizeof roster);
    memset(&announced, 0, sizeof announced);
    memset(openrac_online.seats, 0, sizeof openrac_online.seats);
    memset(openrac_online.results, 0, sizeof openrac_online.results);
    for (int i = 0; i < 64; i++) {
        if (!muted[i].account) {
            memset(muted + i, 0, sizeof muted[i]);
        }
    }
}

/* A dropped link retains scrollback. An explicit logout may switch users. */
void mp_talk_logout(void) {
    if (openrac_online.voice_close) {
        openrac_online.voice_close(1);
    }
    openrac_online.lines = 0;
    memset(openrac_online.history, 0, sizeof openrac_online.history);
    memset(muted, 0, sizeof muted);
}
