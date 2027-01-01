/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_front_people.h. */
#include "openrac/mp_front_people.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "mpui/words.h"
#include "openrac/net_frame.h"
#include "openrac/social.h"

#define FRIENDS (16 + 32 + 16) /* requests, friends, asked */
#define CLAN 32
#define BLOCKED 64
#define RECENT 32

static struct {
    openrac_front_person friends[FRIENDS], clan[CLAN], blocked[BLOCKED], recent[RECENT];
    int64_t read;
} people;

uint64_t openrac_front_person_key(const char* key) {
    uint64_t hash = 0xCBF29CE484222325u;

    if (key[0] == 0) {
        return 0;
    }

    for (; *key != 0; key++) {
        hash = (hash ^ (uint8_t)*key) * 0x100000001B3u;
    }

    return hash != 0 ? hash : 1;
}

/* Writes how long before `now` (Unix seconds) `then` was, "" when either is not known. */
static void write_ago(char* out, size_t size, uint64_t now, uint64_t then) {
    static const struct {
        uint64_t seconds;
        const char *one, *many;
    } UNITS[] = {
        {604800, "{0} week ago", "{0} weeks ago"},
        {86400, "{0} day ago", "{0} days ago"},
        {3600, "{0} hour ago", "{0} hours ago"},
        {60, "{0} minute ago", "{0} minutes ago"},
    };

    out[0] = 0;

    for (int n = 0; then != 0 && now >= then && n < 4; n++) {
        const uint64_t count = (now - then) / UNITS[n].seconds;

        if (count > 0) {
            char text[24];

            snprintf(text, sizeof text, "%llu", (unsigned long long)count);
            openrac_say_with(
                out, size, count == 1 ? UNITS[n].one : UNITS[n].many, (const char* const[]){text, NULL}
            );
            return;
        }
    }
}

static int is_friend(const openrac_social_profile* profile, const char* key) {
    for (int n = 0; n < profile->friend_count; n++) {
        if (strcmp(profile->friends[n].player.key, key) == 0) {
            return 1;
        }
    }

    return 0;
}

static openrac_front_person person_of(
    const openrac_social_profile* profile, const openrac_social_person* from
) {
    openrac_front_person out = {
        .key = openrac_front_person_key(from->key),
        .slot = -1,
        .ping = -1,
        .platform = OPENRAC_FRONT_NO_CARD,
        .input = OPENRAC_FRONT_OTHER_PAD,
        .team = -1,
        .volume = 100,
        .games = -1,
        .wins = -1,
    };

    snprintf(out.name, sizeof out.name, "%s", from->name);
    snprintf(out.tag, sizeof out.tag, "%s", from->tag);
    out.flags |= is_friend(profile, from->key) ? OPENRAC_FRONT_IS_FRIEND : 0;
    out.flags |= openrac_social_blocked(from->key) ? OPENRAC_FRONT_BLOCKED : 0;
    out.flags |= strcmp(profile->key, from->key) == 0 ? OPENRAC_FRONT_SELF : 0;

    for (int n = 0; n < profile->player_count; n++) {
        const openrac_social_history* past = &profile->players[n];

        if (strcmp(past->key, from->key) == 0) {
            out.games = (int)past->games;
            out.wins = (int)past->wins;
            snprintf(out.last_map, sizeof out.last_map, "%.*s", (int)sizeof out.last_map - 1, past->map);
        }
    }

    for (int n = 0; n < profile->friend_count; n++) {
        const openrac_social_friend* friend = &profile->friends[n];

        if (strcmp(friend->player.key, from->key) != 0) {
            continue;
        }

        out.flags |= friend->online ? OPENRAC_FRONT_ONLINE_NOW : 0;
        out.flags |= friend->online && friend->joinable ? OPENRAC_FRONT_JOINABLE : 0;
        out.platform = friend->platform >= 0 ? friend->platform : OPENRAC_FRONT_HIDDEN_CARD;
        out.input = friend->input >= 0 ? friend->input : OPENRAC_FRONT_OTHER_PAD;
        snprintf(out.where, sizeof out.where, "%s", friend->presence);
        write_ago(out.seen, sizeof out.seen, profile->now, friend->seen);
    }

    return out;
}

static void fill_friends(openrac_front_state* state, const openrac_social_profile* profile) {
    int count = 0;

    /* Requests come first: they wait for an answer. */
    for (int n = 0; n < profile->inbox_count && count < FRIENDS; n++) {
        const openrac_social_note* note = &profile->inbox[n];

        if (note->kind == OPENRAC_SOCIAL_FRIEND) {
            people.friends[count] = person_of(profile, &note->from);
            people.friends[count++].flags |= OPENRAC_FRONT_REQUESTED;
        }
    }
    for (int n = 0; n < profile->friend_count && count < FRIENDS; n++) {
        people.friends[count++] = person_of(profile, &profile->friends[n].player);
    }
    for (int n = 0; n < profile->outgoing_count && count < FRIENDS; n++) {
        people.friends[count] = person_of(profile, &profile->outgoing[n]);
        people.friends[count++].flags |= OPENRAC_FRONT_INVITED;
    }

    state->friends = people.friends;
    state->friend_count = count;
}

static void fill_clan(openrac_front_state* state, const openrac_social_profile* profile) {
    const openrac_social_clan* clan = &profile->clan;
    int count = 0;

    for (int n = 0; n < clan->member_count && count < CLAN; n++) {
        people.clan[count] = person_of(profile, &clan->members[n]);
        people.clan[count++].flags |=
            strcmp(clan->members[n].key, clan->leader) == 0 ? OPENRAC_FRONT_LEADER : 0;
    }
    for (int n = 0; n < clan->invited_count && count < CLAN; n++) {
        people.clan[count] = person_of(profile, &clan->invited[n]);
        people.clan[count++].flags |= OPENRAC_FRONT_INVITED;
    }

    state->clan = people.clan;
    state->clan_count = count;
    state->clan_leader = clan->name[0] != 0 && strcmp(clan->leader, profile->key) == 0;
    snprintf(state->clan_name, sizeof state->clan_name, "%s", clan->name);
    snprintf(state->clan_tag, sizeof state->clan_tag, "%s", clan->tag);
    snprintf(state->clan_message, sizeof state->clan_message, "%s", clan->message);
}

/* The newest invitation to a game or a clan. */
static void fill_invitation(openrac_front_state* state, const openrac_social_profile* profile) {
    for (int n = 0; n < profile->inbox_count; n++) {
        const openrac_social_note* note = &profile->inbox[n];

        if (note->kind == OPENRAC_SOCIAL_FRIEND || (note->expires != 0 && note->expires <= profile->now)) {
            continue;
        }

        openrac_front_invitation* out = &state->invitation;

        out->id = (uint32_t)openrac_front_person_key(note->id) | 1u;
        out->clan = note->kind == OPENRAC_SOCIAL_CLAN;
        snprintf(out->from, sizeof out->from, "%s", note->from.name);
        snprintf(out->text, sizeof out->text, "%.*s", (int)sizeof out->text - 1, note->target);
        return;
    }
}

void openrac_front_fill_people(openrac_front_state* state, int ms) {
    const int64_t now = openrac_net_ms();

    if (people.read == 0 || now - people.read >= ms) {
        people.read = now;
        openrac_social_refresh();
    }

    const openrac_social_profile* profile = openrac_social_read();

    state->social = profile != NULL && profile->key[0] != 0;

    if (!state->social) {
        return;
    }

    if (profile->name[0] != 0) {
        snprintf(state->me.name, sizeof state->me.name, "%s", profile->name);
    }

    snprintf(state->me.tag, sizeof state->me.tag, "%s", profile->tag);
    snprintf(state->me.clan, sizeof state->me.clan, "%s", profile->clan.tag);
    state->me.key = openrac_front_person_key(profile->key);
    fill_friends(state, profile);
    fill_clan(state, profile);
    fill_invitation(state, profile);

    for (int n = 0; n < profile->block_count && n < BLOCKED; n++) {
        people.blocked[n] = person_of(profile, &profile->blocks[n]);
        people.blocked[n].flags |= OPENRAC_FRONT_BLOCKED;
        state->blocked_count = n + 1;
    }

    for (int n = 0; n < profile->player_count && n < RECENT; n++) {
        const openrac_social_history* past = &profile->players[n];
        openrac_social_person player = {0};

        snprintf(player.key, sizeof player.key, "%s", past->key);
        snprintf(player.name, sizeof player.name, "%.*s", (int)sizeof player.name - 1, past->name);
        people.recent[n] = person_of(profile, &player);
        write_ago(people.recent[n].seen, sizeof people.recent[n].seen, profile->now, past->played);
        state->recent_count = n + 1;
    }

    state->blocked = people.blocked;
    state->recent = people.recent;
}

/* ---- The commands ---- */

/* Finds the public key a state named `key`: "" for nobody. */
static const char* key_of(const openrac_social_profile* profile, uint64_t key) {
    if (profile == NULL || key == 0) {
        return "";
    }

#define LOOK(list, count, field)                                                                   \
    for (int n = 0; n < (count); n++) {                                                            \
        if (openrac_front_person_key((list)[n].field) == key) {                                    \
            return (list)[n].field;                                                                \
        }                                                                                          \
    }

    LOOK(profile->friends, profile->friend_count, player.key)
    LOOK(profile->inbox, profile->inbox_count, from.key)
    LOOK(profile->outgoing, profile->outgoing_count, key)
    LOOK(profile->clan.members, profile->clan.member_count, key)
    LOOK(profile->clan.invited, profile->clan.invited_count, key)
    LOOK(profile->blocks, profile->block_count, key)
    LOOK(profile->players, profile->player_count, key)
#undef LOOK

    return "";
}

static enum openrac_front_people_result result(int done) {
    return done ? OPENRAC_FRONT_PEOPLE_DONE : OPENRAC_FRONT_PEOPLE_REFUSED;
}

/* The first letters of a clan's words, or of its only one, as its tag. */
static void make_tag(char tag[6], const char* name) {
    size_t used = 0;
    const int words = strchr(name, ' ') != NULL;

    for (const char* at = name; *at != 0 && used < 5; at++) {
        if (isalnum((unsigned char)*at) && (!words || at == name || at[-1] == ' ')) {
            tag[used++] = (char)toupper((unsigned char)*at);
        }
    }

    tag[used] = 0;
}

static int clan_name_is_valid(const char* name) {
    const size_t length = strlen(name);

    for (size_t n = 0; n < length; n++) {
        if (!isalnum((unsigned char)name[n]) && strchr(" -_", name[n]) == NULL) {
            return 0;
        }
    }

    return length >= 1 && length <= 16 && name[0] != ' ' && name[length - 1] != ' ';
}

static enum openrac_front_people_result clan_command(
    const openrac_social_profile* profile, const openrac_front_command* command, const char* key
) {
    char tag[6];

    switch (command->id) {
        case OPENRAC_FRONT_CLAN_CREATE:
            if (!clan_name_is_valid(command->text)) {
                return OPENRAC_FRONT_PEOPLE_BAD_CLAN_NAME;
            }
            make_tag(tag, command->text);
            return result(openrac_social_clan_create(command->text, tag));
        case OPENRAC_FRONT_CLAN_LEAVE:
            return result(openrac_social_clan_leave());
        case OPENRAC_FRONT_CLAN_REMOVE:
            return result(openrac_social_clan_remove(key));
        case OPENRAC_FRONT_CLAN_PROMOTE:
            return result(openrac_social_clan_promote(key));
        case OPENRAC_FRONT_CLAN_WITHDRAW:
            return result(openrac_social_clan_withdraw(key));
        case OPENRAC_FRONT_CLAN_MESSAGE:
            return result(
                profile != NULL
                && openrac_social_clan_message(command->text, profile->clan.message_id)
            );
        case OPENRAC_FRONT_CLAN_DISBAND:
            return result(openrac_social_clan_disband());
        default:
            return OPENRAC_FRONT_PEOPLE_REFUSED;
    }
}

static enum openrac_front_people_result answer_friend(
    const openrac_social_profile* profile, const char* key, int accept
) {
    for (int n = 0; profile != NULL && n < profile->inbox_count; n++) {
        const openrac_social_note* note = &profile->inbox[n];

        if (note->kind == OPENRAC_SOCIAL_FRIEND && strcmp(note->from.key, key) == 0) {
            return result(accept ? openrac_social_accept(note->id) : openrac_social_decline(note->id));
        }
    }

    return OPENRAC_FRONT_PEOPLE_REFUSED;
}

static enum openrac_front_people_result answer_invitation(
    const openrac_social_profile* profile, uint32_t id, int accept, char where[270]
) {
    for (int n = 0; profile != NULL && n < profile->inbox_count; n++) {
        const openrac_social_note* note = &profile->inbox[n];

        if (((uint32_t)openrac_front_person_key(note->id) | 1u) != id) {
            continue;
        }
        if (!accept) {
            return result(openrac_social_decline(note->id));
        }
        if (note->kind == OPENRAC_SOCIAL_CLAN) {
            return result(openrac_social_accept(note->id));
        }

        /* The launcher answers for the invitation when the server asks about it. */
        if (!openrac_social_open(note->id)) {
            return OPENRAC_FRONT_PEOPLE_REFUSED;
        }

        snprintf(where, 270, "%s %s", note->target, note->code);

        return OPENRAC_FRONT_PEOPLE_FOLLOW;
    }

    return OPENRAC_FRONT_PEOPLE_REFUSED;
}

static enum openrac_front_people_result follow(
    const openrac_social_profile* profile, const char* key, char where[270]
) {
    for (int n = 0; profile != NULL && n < profile->friend_count; n++) {
        const openrac_social_friend* friend = &profile->friends[n];

        if (strcmp(friend->player.key, key) == 0 && friend->online && friend->server[0] != 0) {
            snprintf(where, 270, "%s", friend->server);
            return OPENRAC_FRONT_PEOPLE_FOLLOW;
        }
    }

    return OPENRAC_FRONT_PEOPLE_REFUSED;
}

enum openrac_front_people_result openrac_front_people_command(
    const openrac_front_command* command, const char* here, char where[270]
) {
    const openrac_social_profile* profile = openrac_social_read();
    const char* key = key_of(profile, command->key);

    where[0] = 0;

    switch (command->kind) {
        case OPENRAC_FRONT_DO_ADD_FRIEND:
            return result(openrac_social_add(command->text[0] != 0 ? command->text : key));
        case OPENRAC_FRONT_DO_ANSWER_FRIEND:
            return answer_friend(profile, key, command->value);
        case OPENRAC_FRONT_DO_REMOVE_FRIEND:
            return result(openrac_social_remove(key));
        case OPENRAC_FRONT_DO_BLOCK:
            return result(command->value ? openrac_social_block(key) : openrac_social_unblock(key));
        case OPENRAC_FRONT_DO_INVITE:
            return result(here[0] != 0 && openrac_social_invite(key, here));
        case OPENRAC_FRONT_DO_JOIN_PERSON:
            return follow(profile, key, where);
        case OPENRAC_FRONT_DO_INVITE_CLAN:
            return result(openrac_social_clan_invite(key));
        case OPENRAC_FRONT_DO_CLAN:
            return clan_command(profile, command, key);
        case OPENRAC_FRONT_DO_ANSWER_INVITE:
            return answer_invitation(profile, (uint32_t)command->id, command->value, where);
        default:
            return OPENRAC_FRONT_PEOPLE_NOT_MINE;
    }
}
