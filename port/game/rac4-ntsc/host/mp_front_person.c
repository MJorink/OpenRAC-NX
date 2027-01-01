/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * One player of the server on the online screens: what the server's roster, the staff's list and
 * the launcher say of them, and what this player may do to them. The launcher's own lists are
 * common/lib/mp_front_people.c's; a player there and one here with the same public key are one. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_talk.h"
#include "mp_front_live.h"
#include "mp_net.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/mp_front_people.h"
#include "openrac/mp_server.h"
#include "openrac/social.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define VOICE_ON 2

/* What a key of the state stands for. */
struct known {
    uint64_t key;
    int32_t session;
    char hex[65], name[33];
};

/* The players shown lately: the lists of a frame, with room for those that just left. */
static struct known g_known[256];
static int g_next;

static const struct known* known(uint64_t key) {
    for (int n = 0; key != 0 && n < COUNT(g_known); n++) {
        if (g_known[n].key == key) {
            return &g_known[n];
        }
    }

    return NULL;
}

static uint64_t remember(int32_t session, const char* hex, const char* name) {
    char text[24];

    snprintf(text, sizeof text, "session %d", (int)session);

    const uint64_t key = openrac_front_person_key(hex[0] != 0 ? hex : text);
    struct known* row = (struct known*)known(key);

    if (row == NULL) {
        row = &g_known[g_next];
        g_next = (g_next + 1) % COUNT(g_known);
    }

    *row = (struct known){.key = key, .session = session};
    snprintf(row->hex, sizeof row->hex, "%s", hex);
    snprintf(row->name, sizeof row->name, "%s", name);

    return key;
}

static const struct openrac_chat_member* member_of(int32_t session) {
    int count;

    for (int n = 0; n < openrac_online.count && n < COUNT(openrac_online.members); n++) {
        if (openrac_online.members[n].session == session) {
            return &openrac_online.members[n];
        }
    }

    const struct openrac_chat_member* players = mp_room_players(&count);

    for (int n = 0; n < count; n++) {
        if (players[n].session == session) {
            return &players[n];
        }
    }

    return NULL;
}

/* The public key a server or the launcher gave for a session, "" for a guest. */
static const char* hex_of(int32_t session) {
    const char* hex = openrac_staff_key(session);

    return hex[0] != 0 ? hex : openrac_social_key(session);
}

/* A name with an account ends with a space, a # and four digits. Returns where that begins. */
static size_t bare_length(const char* name) {
    const size_t length = strlen(name);

    return length > 6 && name[length - 6] == ' ' && name[length - 5] == '#' ? length - 6 : length;
}

void rac4_front_bare_name(char* out, size_t size, const char* name) {
    char bare[129];

    snprintf(bare, sizeof bare, "%.*s", (int)bare_length(name), name);
    /* Everybody without a name is "Player": there the tag tells them apart. */
    rac4_front_copy(out, size, strcmp(bare, "Player") == 0 ? name : bare);
}

static int is_friend(const openrac_social_profile* profile, const char* hex) {
    for (int n = 0; profile != NULL && hex[0] != 0 && n < profile->friend_count; n++) {
        if (strcmp(profile->friends[n].player.key, hex) == 0) {
            return 1;
        }
    }

    return 0;
}

static uint32_t staff_flags(int role) {
    return (openrac_staff_manages(role) ? OPENRAC_FRONT_ADMIN : 0u)
           | (role == OPENRAC_STAFF_OWNER ? OPENRAC_FRONT_HEAD_ADMIN : 0u)
           | (role == OPENRAC_STAFF_MODERATOR ? OPENRAC_FRONT_MODERATOR : 0u);
}

uint32_t rac4_front_person_flags(int32_t session) {
    const struct mp_client* c = rac4_mp_client();
    const char* hex = hex_of(session);
    uint32_t flags = OPENRAC_FRONT_ONLINE_NOW | staff_flags(openrac_staff_role(session));

    if (session == 0) {
        return 0;
    }
    if (c != NULL && session == c->session) {
        return flags | OPENRAC_FRONT_SELF;
    }

    flags |= is_friend(openrac_social_read(), hex) ? OPENRAC_FRONT_IS_FRIEND : 0u;
    flags |= openrac_staff_blocked(session) ? OPENRAC_FRONT_BLOCKED : 0u;
    flags |= hex[0] == 0 ? OPENRAC_FRONT_GUEST : 0u;

    return flags;
}

static uint32_t powers_of(int32_t session) {
    static const struct {
        int operation;
        uint32_t power;
    } POWERS[] = {
        {OPENRAC_STAFF_KICK, OPENRAC_FRONT_POWER_KICK},
        {OPENRAC_STAFF_MUTE_CHAT, OPENRAC_FRONT_POWER_MUTE_CHAT},
        {OPENRAC_STAFF_MUTE_VOICE, OPENRAC_FRONT_POWER_MUTE_VOICE},
        {OPENRAC_STAFF_BAN_KEY, OPENRAC_FRONT_POWER_BAN},
        {OPENRAC_STAFF_BAN_DEVICE, OPENRAC_FRONT_POWER_BAN},
        {OPENRAC_STAFF_TEAM, OPENRAC_FRONT_POWER_TEAM},
        {OPENRAC_STAFF_RENAME, OPENRAC_FRONT_POWER_RENAME},
    };
    const unsigned allowed = openrac_staff_powers(session);
    uint32_t powers = 0;

    for (int n = 0; n < COUNT(POWERS); n++) {
        powers |= allowed & 1u << POWERS[n].operation ? POWERS[n].power : 0u;
    }

    return powers;
}

static void show_card(openrac_front_person* out, const struct openrac_player_card* card) {
    static const char* const PLATFORMS[] = {"Windows", "Linux", "macOS", "Android"};

    out->platform = card->visibility == 2 ? card->platform
                    : card->visibility    ? OPENRAC_FRONT_HIDDEN_CARD
                                          : OPENRAC_FRONT_NO_CARD;

    if (card->visibility != 2) {
        return;
    }

    out->input = card->input;
    rac4_front_copy(
        out->platform_name,
        sizeof out->platform_name,
        card->platform >= 0 && card->platform < COUNT(PLATFORMS) ? PLATFORMS[card->platform]
                                                                 : card->other
    );

    if (card->version[0] != 0) {
        snprintf(
            out->version,
            sizeof out->version,
            "%.16s%s%.12s%s%s",
            card->version,
            card->build[0] != 0 ? " (" : "",
            card->build,
            card->build[0] != 0 ? ")" : "",
            card->official ? "" : openrac_say(" (custom)")
        );
    }
}

static void show_member(openrac_front_person* out, const struct openrac_chat_member* member) {
    show_card(out, &member->card);
    out->flags |= member->speaking ? OPENRAC_FRONT_TALKING : 0u;
    out->flags |= member->voice == VOICE_ON ? OPENRAC_FRONT_CAN_TALK : 0u;
    out->flags |=
        openrac_online.voice.mode != 0 && member->voice != VOICE_ON ? OPENRAC_FRONT_NO_VOICE : 0u;
    out->flags |= member->muted ? OPENRAC_FRONT_MUTED_CHAT : 0u;
    out->flags |= member->ping_muted & 1u ? OPENRAC_FRONT_MUTED_PINGS : 0u;

    if (openrac_online.voice_mute != NULL && member->voice == VOICE_ON
        && openrac_online.voice_mute(member, 0)) {
        out->flags |= OPENRAC_FRONT_MUTED_VOICE;
    }
}

void rac4_front_person(openrac_front_person* out, int32_t session, const char* name) {
    const openrac_social_profile* profile = openrac_social_read();
    const struct openrac_chat_member* member = member_of(session);
    const struct mp_client* c = rac4_mp_client();
    const char* hex = hex_of(session);
    const char* full = member != NULL ? member->name : name;
    const size_t bare = bare_length(full);

    *out = (openrac_front_person){.key = remember(session, hex, full),
                                  .session = session,
                                  .slot = -1,
                                  .flags = rac4_front_person_flags(session),
                                  .ping = openrac_server_ping(session),
                                  .platform = OPENRAC_FRONT_NO_CARD,
                                  .input = OPENRAC_FRONT_OTHER_PAD,
                                  .team = -1,
                                  .volume = 100,
                                  .games = -1,
                                  .wins = -1};
    rac4_front_bare_name(out->name, sizeof out->name, full);

    if (full[bare] != 0) {
        snprintf(out->tag, sizeof out->tag, "%.4s", full + bare + 2);
    }
    if (!(out->flags & OPENRAC_FRONT_SELF)) {
        out->powers = powers_of(session);
    }
    if (member != NULL) {
        show_member(out, member);
    }

    rac4_front_copy(
        out->where,
        sizeof out->where,
        openrac_say(c != NULL && c->room.in ? "In this game" : "Lobby")
    );

    const openrac_social_voice* voice = hex[0] != 0 ? openrac_social_settings(hex) : NULL;

    if (voice != NULL) {
        out->volume = voice->volume;
        out->flags |= voice->muted ? OPENRAC_FRONT_MUTED_VOICE : 0u;
    }

    for (int n = 0; profile != NULL && hex[0] != 0 && n < profile->player_count; n++) {
        const openrac_social_history* past = &profile->players[n];

        if (strcmp(past->key, hex) == 0) {
            out->games = (int)past->games;
            out->wins = (int)past->wins;
            rac4_front_copy(out->last_map, sizeof out->last_map, past->map);
        }
    }

    for (int n = 0; profile != NULL && hex[0] != 0 && n < profile->clan.member_count; n++) {
        if (strcmp(profile->clan.members[n].key, hex) == 0) {
            rac4_front_copy(out->clan, sizeof out->clan, profile->clan.tag);
        }
    }
}

/* ---- What the staff may do, and the reasons ---- */

void rac4_front_fill_staff(openrac_front_state* state) {
    static const char* reasons[8];
    int count = 0;

    while (count < COUNT(reasons) && openrac_staff_reason(count) != NULL) {
        reasons[count] = openrac_staff_reason(count);
        count++;
    }

    state->reasons = reasons;
    state->reason_count = count;
    state->game_mutes = openrac_staff_game_mutes();
    state->penalty_limit = openrac_staff_limit();
    rac4_front_copy(state->report_issuer, sizeof state->report_issuer, openrac_staff_issuer());
}

/* ---- The commands ---- */

static void check(int done, const char* title) {
    if (!done) {
        rac4_front_tell(title, "It was not taken. Try again in a moment.");
    }
}

/* The game's own mutes are switches: they are thrown only when they stand wrong. */
static void set_mute(const struct known* player, int kind, int on) {
    const struct openrac_chat_member* member = member_of(player->session);

    if (kind == OPENRAC_FRONT_DO_MUTE_VOICE && player->hex[0] != 0) {
        const openrac_social_voice* voice = openrac_social_settings(player->hex);

        openrac_social_set_voice(player->hex, voice != NULL ? voice->volume : 100, on);
    }
    if (member == NULL) {
        return;
    }

    if (kind == OPENRAC_FRONT_DO_MUTE_CHAT) {
        if (openrac_online.mute != NULL && (member->muted != 0) != on) {
            openrac_online.mute(member->session);
        }
    } else if (kind == OPENRAC_FRONT_DO_MUTE_VOICE) {
        if (openrac_online.voice_mute != NULL && member->voice == VOICE_ON
            && (openrac_online.voice_mute(member, 0) != 0) != on) {
            openrac_online.voice_mute(member, 1);
        }
    } else if (openrac_online.mute_ping != NULL && (int)(member->ping_muted & 1u) != on) {
        openrac_online.mute_ping(member->session, 0);
    }
}

/* Applies the chosen penalty or moves someone without accusing them of an offence. */
static void moderate(
    const struct known* player, int power, int minutes, const char* reason
) {
    static const struct {
        int power, operation;
    } ACTS[] = {
        {OPENRAC_FRONT_POWER_KICK, OPENRAC_STAFF_KICK},
        {OPENRAC_FRONT_POWER_MUTE_CHAT, OPENRAC_STAFF_MUTE_CHAT},
        {OPENRAC_FRONT_POWER_MUTE_VOICE, OPENRAC_STAFF_MUTE_VOICE},
        {OPENRAC_FRONT_POWER_BAN, OPENRAC_STAFF_BAN_KEY},
        {OPENRAC_FRONT_POWER_TEAM, OPENRAC_STAFF_TEAM},
        {OPENRAC_FRONT_POWER_RENAME, OPENRAC_STAFF_RENAME},
    };
    struct mp_client* c = rac4_mp_client();
    int done = 0;

    for (int n = 0; n < COUNT(ACTS); n++) {
        if (ACTS[n].power == power) {
            /* A guest has no key: the ban is for the console. */
            const int guest = power == OPENRAC_FRONT_POWER_BAN
                              && !(openrac_staff_powers(player->session)
                                   & 1u << OPENRAC_STAFF_BAN_KEY);
            /* The front end's other team is the next one of the game's. */
            const int team = power == OPENRAC_FRONT_POWER_TEAM
                                 ? rac4_front_next_team(player->session)
                                 : 0;

            /* Move Team has no reason picker. The server still needs a reason. */
            if (power == OPENRAC_FRONT_POWER_TEAM && reason[0] == 0) {
                reason = "Team change";
            }

            done = openrac_staff_act(
                player->session,
                guest ? OPENRAC_STAFF_BAN_DEVICE : ACTS[n].operation,
                minutes,
                team,
                reason[0] != 0 ? reason : openrac_staff_reason(0)
            );
        }
    }

    /* A server without staff still lets the host remove somebody. */
    if (!done && power == OPENRAC_FRONT_POWER_KICK && c != NULL && c->room.in) {
        const struct mp_member* member = mp_client_member(c, player->session);

        done = member != NULL && mp_client_kick(c, member->client);
    }

    check(done, "MODERATION");
}

static int is_about_a_player(int kind) {
    switch (kind) {
        case OPENRAC_FRONT_DO_WHISPER:
        case OPENRAC_FRONT_DO_INVITE:
        case OPENRAC_FRONT_DO_JOIN_PERSON:
        case OPENRAC_FRONT_DO_ADD_FRIEND:
        case OPENRAC_FRONT_DO_INVITE_CLAN:
        case OPENRAC_FRONT_DO_BLOCK:
        case OPENRAC_FRONT_DO_MUTE_CHAT:
        case OPENRAC_FRONT_DO_MUTE_VOICE:
        case OPENRAC_FRONT_DO_MUTE_PINGS:
        case OPENRAC_FRONT_DO_VOLUME:
        case OPENRAC_FRONT_DO_REPORT:
        case OPENRAC_FRONT_DO_ADMIN:
            return 1;
        default:
            return 0;
    }
}

/* Whether somebody known from the launcher is on this server now. */
static int32_t session_of(uint64_t key) {
    int count;
    const openrac_server_peer* peers = openrac_server_peers(&count);

    for (int n = 0; n < count; n++) {
        if (peers[n].key[0] != 0 && openrac_front_person_key(peers[n].key) == key) {
            return peers[n].session;
        }
    }

    return 0;
}

int rac4_front_person_command(const openrac_front_command* command) {
    const int on = command->value != 0;

    if (!is_about_a_player(command->kind)) {
        return 0;
    }

    const struct known* player = known(command->key);

    /* The second seat of a console has the next key (fill_seat): it is the same person. */
    if (player == NULL) {
        player = known(command->key - 1);
    }

    struct known peer = {.key = command->key, .session = session_of(command->key)};

    if (player == NULL && peer.session != 0) {
        snprintf(peer.hex, sizeof peer.hex, "%s", hex_of(peer.session));
        player = &peer;
    }
    if (player == NULL) {
        /* The launcher's own lists know the rest, and whom to add by name. */
        return 0;
    }

    switch (command->kind) {
        case OPENRAC_FRONT_DO_WHISPER:
            check(mp_whisper(player->session, command->text), "PRIVATE MESSAGE");
            return 1;
        case OPENRAC_FRONT_DO_INVITE:
            return openrac_server_invite(player->session);
        case OPENRAC_FRONT_DO_JOIN_PERSON:
            return rac4_front_follow(player->session);
        case OPENRAC_FRONT_DO_ADD_FRIEND:
            check(player->hex[0] != 0 && openrac_social_add(player->hex), "ADD FRIEND");
            return 1;
        case OPENRAC_FRONT_DO_INVITE_CLAN:
            check(
                player->hex[0] != 0 && openrac_social_clan_invite(player->hex), "INVITE TO CLAN"
            );
            return 1;
        case OPENRAC_FRONT_DO_BLOCK:
            check(
                player->hex[0] != 0
                    && (on ? openrac_social_block(player->hex) : openrac_social_unblock(player->hex)),
                on ? "BLOCK" : "UNBLOCK"
            );
            return 1;
        case OPENRAC_FRONT_DO_VOLUME: {
            const openrac_social_voice* voice = openrac_social_settings(player->hex);

            openrac_social_set_voice(player->hex, command->value, voice != NULL && voice->muted);
            return 1;
        }
        case OPENRAC_FRONT_DO_REPORT:
            if (openrac_staff_report(player->session, command->id, command->text, on)) {
                rac4_front_say_note("REPORT", "Thank you. The server's admins will look at it.");
            } else {
                check(0, "REPORT");
            }
            return 1;
        case OPENRAC_FRONT_DO_ADMIN:
            moderate(player, command->id, command->value, command->text);
            return 1;
        default:
            set_mute(player, command->kind, on);
            return 1;
    }
}
