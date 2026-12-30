/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The rules of mp_late.h: when a match is open, which team a newcomer gets, and the exchange of the
 * match between host and newcomer. */
#include "mp_late.h"

#include "mp_bot.h"
#include "mp_filters.h"
#include "mp_menus.h"
#include "mp_wide.h"
#include "mp_world.h"
#include "openrac/game_host.h"

/* ---- Game facts ---- */

/* The settings (seen in game code: net_handle_join_request). */
#define SETTINGS_TEAM 0xD0u
#define SETTINGS_CLIENT 0xE0u
#define SETTINGS_STATE 0xF0u
#define SETTINGS_ACCOUNT 0x150u
#define SETTINGS_MODE 0x180u
#define SETTINGS_TEAM_PLAY 0x19Du

/* The host's release time (seen in game code: level_main_loop_mp). */
enum {
    kReleaseOffset = 0x170u,
    /* The room time for leaving staging (seen in game code: net_handle_join_request). */
    kCountdownOffset = 0x174u
};

/* The match's modes (seen in game code: mp_match_update). */
enum {
    RULES_SIEGE = 0,
    RULES_CTF = 1
};

/* The network block (seen in game code: net_handle_join_request). */
#define NET_TIME (NET_BLOCK + 0x128u)
#define NET_MAX_PLAYERS (NET_BLOCK + 0x134u)
#define NET_MODE (NET_BLOCK + 0x5F8u)

/* The match's state (seen in game code: mp_match_update). */
#define MATCH_LIMIT 0x000u    /* The time limit in milliseconds, -1 for none. */
#define MATCH_SCORE 0x018u    /* Kills and deaths, two s16 a slot. */
#define MATCH_SUICIDES 0x198u /* An s16 a slot. */
#define MATCH_TEAMS 0x20Cu    /* Points at the nodes' owners. */
#define MATCH_CAPTURES 0x210u /* Points at the flag captures of each team. */
#define TEAMS_OWNERS 0xA8u
#define CAPTURES_FIRST 0x8u
#define NODES 8

/* The join request behind its class and channel (seen in game code: net_handle_join_request). */
#define REQUEST_COUNT 2u
#define REQUEST_TEAMS (2u + 0x28u)

/* ---- Limits ---- */

/* Nobody joins in the first seconds, while consoles of the start may still load. */
#define OPEN_AFTER_MS 3000

/* A newcomer needs some of this time to load the map, and then wants to play. */
#define CLOSE_BEFORE_END_MS 60000

/* Network updates the map gets to set its objects up before the match is put into it. */
#define SETTLE_FRAMES 15

/* The wait before a request without a full answer goes again, and before the second request. That one
 * mends what changed while the first answer was on its way. */
#define ASK_AGAIN_MS 3000
#define SNAPSHOTS 2

/* The data of one part, and the most parts: more than twice the fullest map (assumed). */
#define PART_DATA (MP_LATE_PART - MP_LATE_HEADER)
#define PARTS 32

/* A client number no console has, for a slot the game must leave alone. */
#define CLIENT_NOBODY (-2)

/* ---- State ---- */

static struct {
    int admitting; /* The game's join handler runs with the values below changed. */
    int mode;      /* The mode before that. */
    int keep_slot; /* The first slot was empty and has CLIENT_NOBODY for now. */
} door;

static struct {
    int joined;      /* This console joined a match that already ran. */
    int frames;      /* The network updates since its map runs. */
    int snapshots;   /* The matches it has received in full. */
    uint32_t number; /* The request now waiting for its answer. */
    int64_t ask_ms;  /* When to ask next. */
    uint32_t parts;  /* The parts here, a bit each. */
    size_t length;   /* The match's bytes, known once its last part is here. */
    uint8_t data[PARTS * PART_DATA];
} late;

/* Returns the settings in the game's memory, 0 outside a room. */
static gaddr settings(void) {
    return GREF(gaddr, SETTINGS);
}

/* Returns the s16 of settings slot `slot` in the array at `offset`. */
static int16_t* slot_value(uint32_t offset, int slot) {
    return &GREF(int16_t, rac3_mp_wide_settings(offset, slot));
}

/* ---- The host's door ---- */

int mp_late_open(void) {
    const gaddr gs = settings();
    const gaddr match = rac3_mp_wide_mode();

    /* The match must run here, with everything this console could tell a newcomer. */
    if (room.host != srv.session || !gs || !match || !dme.playing || mp_late_waiting()
        || GREF(int16_t, gs + SETTINGS_STATE) != kMapInGame) {
        return 0;
    }

    /* The host's own choice, and a match that is over takes nobody. */
    if (!mp_filter_choice(1, MP_FILTER_LATE) || GREF(int32_t, match + MATCH_OVER) != 0) {
        return 0;
    }

    const int32_t start = GREF(int32_t, match + MATCH_START);
    const int32_t limit = GREF(int32_t, match + MATCH_LIMIT);
    const int32_t played = GREF(int32_t, NET_TIME) - start;

    return start != -1 && played >= OPEN_AFTER_MS
           && (limit == -1 || played < limit - CLOSE_BEFORE_END_MS);
}

/* Returns how `team` does in the match, higher for better. */
static int team_score(int team) {
    const gaddr match = rac3_mp_wide_mode();
    const int mode = GREF(int32_t, settings() + SETTINGS_MODE);
    int score = 0;

    /* The captures count in a flag match. */
    if (mode == RULES_CTF) {
        const gaddr captures = GREF(gaddr, match + MATCH_CAPTURES);

        return captures && team < 2 ? GREF(int32_t, captures + CAPTURES_FIRST + 4u * team) : 0;
    }

    /* In Siege the team with fewer nodes is behind. */
    if (mode == RULES_SIEGE) {
        const gaddr teams = GREF(gaddr, match + MATCH_TEAMS);

        /* In Siege the nodes a team holds are its score. */
        for (unsigned node = 0; teams && node < NODES; node++) {
            score += GREF(int32_t, teams + TEAMS_OWNERS + 4u * node) == team;
        }

        return score;
    }

    /* A deathmatch adds up its players' kills, less their suicides. */
    for (int slot = 0; slot < GAME_CLIENTS; slot++) {
        int16_t kills[2] = {0}, suicides = 0;

        /* Only the players of this team count. */
        if (*slot_value(SETTINGS_CLIENT, slot) < 0 || *slot_value(SETTINGS_TEAM, slot) != team) {
            continue;
        }

        rac3_mp_wide_mode_copy(MATCH_SCORE, slot, 1, (uint8_t*)kills, 1);
        rac3_mp_wide_mode_copy(MATCH_SUICIDES, slot, 1, (uint8_t*)&suicides, 1);
        score += kills[0] - suicides;
    }

    return score;
}

/* Returns the smallest active team, or -1 if the console cannot load the match. */
static int pick_team(int wanted, int wide_teams) {
    const gaddr gs = settings();
    const int mode = GREF(int32_t, gs + SETTINGS_MODE);
    const int limit = rac3_team_count(mode, room.capacity);
    const int team_play = mode == kRac3Deathmatch && GREF(uint8_t, gs + SETTINGS_TEAM_PLAY);
    int players[kRac3MaxTeams] = {0};
    int teams = 0;

    /* Count the players of each team. */
    for (int slot = 0; slot < GAME_CLIENTS; slot++) {
        /* A free seat can still contain its previous colour. */
        if (*slot_value(SETTINGS_CLIENT, slot) < 0) {
            continue;
        }

        const int team = *slot_value(SETTINGS_TEAM, slot);

        /* Older clients reject the whole match if any player has an extra colour. */
        if (team_play && !wide_teams && team >= kRac3DiscTeams) {
            return -1;
        }

        /* Individual players can have slot numbers past the last team. */
        if ((unsigned)team < (unsigned)limit) {
            teams += players[team]++ == 0;
        }
    }

    /* A deathmatch has the teams its players chose, the other modes and a lone team two. */
    const int fixed = mode != kRac3Deathmatch || teams < 2;
    int best = -1;

    /* Compare the teams that are in the match. */
    for (int team = 0; team < limit; team++) {
        /* A mode with two teams has no others, and in Deathmatch an empty team is none to join. */
        if (fixed ? team > 1 : players[team] == 0) {
            continue;
        }

        const int less = best < 0 ? -1 : players[team] - players[best];
        const int behind = best < 0 ? 0 : team_score(team) - team_score(best);

        /* The team with fewer players comes first, then the one that is behind, then the one
         * asked for. */
        if (less < 0 || (less == 0 && (behind < 0 || (behind == 0 && team == wanted)))) {
            best = team;
        }
    }

    return best;
}

/* Returns how many settings slots are free. */
static int free_slots(void) {
    int count = 0;

    /* A free slot has no client. */
    for (int slot = 0; slot < GAME_CLIENTS && slot < GREF(int32_t, NET_MAX_PLAYERS); slot++) {
        count += *slot_value(SETTINGS_CLIENT, slot) == -1;
    }

    return count;
}

int mp_late_begin(uint8_t* message, size_t length, int client) {
    const gaddr gs = settings();
    const int seats = length > REQUEST_TEAMS + 4 ? get32(message + REQUEST_COUNT) : 0;
    const int empty = gs ? free_slots() : 0;

    /* The match may have ended or filled up while the request was on its way. */
    if (door.admitting || !mp_late_open() || seats < 1 || seats > 2 || seats > empty) {
        return 0;
    }

    const member* peer = mp_net_room_member_at(client);
    const int team = pick_team(message[REQUEST_TEAMS], peer && peer->wide_teams);

    /* Never renumber a running team to admit a newcomer. */
    if (team < 0) {
        return 0;
    }

    /* All players of one console join the same team. */
    for (int seat = 0; seat < seats; seat++) {
        put16(message + REQUEST_TEAMS + 2 * seat, (int16_t)team);
    }

    /* The game refuses an account that has a slot, also in a slot that is free again. */
    for (int slot = 0; slot < GAME_CLIENTS; slot++) {
        /* Only a free slot forgets its account. */
        if (*slot_value(SETTINGS_CLIENT, slot) == -1) {
            GREF(int32_t, rac3_mp_wide_settings(SETTINGS_ACCOUNT, slot)) = -1;
        }
    }

    /* The state of the first slot is also the state of the match, so a newcomer sits elsewhere if
     * there is another place. */
    door.keep_slot = empty > seats && *slot_value(SETTINGS_CLIENT, 0) == -1;

    /* The game takes the first free slot, so the kept one is made to look used. */
    if (door.keep_slot) {
        *slot_value(SETTINGS_CLIENT, 0) = CLIENT_NOBODY;
    }

    /* The handler refuses everybody in a started match, and counts the second team wrong when it
     * checks the teams' sizes (seen in game code: net_handle_join_request). */
    door.admitting = 1;
    door.mode = GREF(int32_t, NET_MODE);
    GREF(int32_t, NET_MODE) = RULES_SIEGE;
    GREF(int16_t, gs + SETTINGS_STATE) = 0;

    rac3_mp_log("[info] rac3: late join client=%d seats=%d team=%d\n", client, seats, team);

    return 1;
}

void mp_late_end(void) {
    /* Both the settings and the caller of mp_late_begin end it. */
    if (!door.admitting) {
        return;
    }

    door.admitting = 0;
    GREF(int32_t, NET_MODE) = door.mode;
    GREF(int16_t, settings() + SETTINGS_STATE) = kMapInGame;

    /* The slot is free again. */
    if (door.keep_slot) {
        *slot_value(SETTINGS_CLIENT, 0) = -1;
    }
}

/* ---- Starting the map ---- */

/* Returns this match's staging deadline. It stays the same across a host change. */
static int32_t countdown(void) {
    return GREF(int32_t, settings() + kCountdownOffset);
}

/* Converts a steady reading to the same room clock as the staging countdown. */
static int64_t room_ms(int64_t now) {
    return now + server_clock.offset - room.origin;
}

/* Keeps the first report's time even if the host itself was still in the loader. */
static void note_loaded(member* sender, int32_t loaded_ms, int64_t now) {
    /* A retry or a report from before this match cannot start another wait. */
    if (sender->loaded || sender->away || loaded_ms < countdown()
        || loaded_ms > room_ms(now) + CLOCK_MAX_RTT_MS) {
        return;
    }

    sender->loaded = 1;
    const int64_t elapsed = room_ms(now) - loaded_ms;

    /* Allow for the time a report spent queued during a blocking load. */
    const int64_t deadline = now + kMapWaitMs - (elapsed > 0 ? elapsed : 0);

    /* Reports from different sessions can arrive out of order. */
    if (!dme.start.deadline_ms || deadline < dme.start.deadline_ms) {
        dme.start.deadline_ms = deadline;
    }
}

/* Sends the same decision to a console that missed it, or to the whole room at the start. */
static void send_start(int32_t target) {
    /* Three little-endian words, as in RELAY_MAP_START. */
    uint8_t message[12];

    put32(message, countdown());
    put32(message + 4, dme.start.release_ms);
    put32(message + 8, (int32_t)dme.start.starters);
    rac3_mp_net_room_send(target, RELAY_MAP_START, message, sizeof message);
}

/* Applies the host's decision once. A console that already picked its pads keeps them. */
static void accept_start(uint32_t starters, int32_t release_ms) {
    dme.start.starters = starters;
    dme.start.release_ms = release_ms;

    /* A split-screen console keeps both seats and catches up in one world request. */
    for (int n = 0; n < room.count; n++) {
        member* peer = &room.m[n];

        /* Staging already assigned the team, skin and identity of every reserved seat. */
        if (!peer->excluded && !(starters & (1u << peer->index))) {
            peer->late = 1;
            late.joined |= peer->id == srv.session;
        }
    }

    mp_net_party_successors();
}

void mp_late_start_message(member* sender, int kind, const uint8_t* bytes, size_t length) {
    /* Support lasts for this session, including a resume. */
    sender->map_start = 1;

    /* Announcements have no match. A replay from a previous countdown has no vote. */
    if (length == 1 || !settings() || !room.started || get32(bytes) != countdown()) {
        return;
    }

    /* The staging deadline and the first load time are the two words in a report. */
    if (kind == RELAY_MAP_READY) {
        note_loaded(sender, get32(bytes + 4), mp_net_host_ms());

        /* Reports repeat until this client has the decision, even if the host already plays. */
        if (room.host == srv.session && dme.start.starters) {
            send_start(sender->id);
        }

        return;
    }

    /* The release word follows the countdown. A replay may arrive long after that time. */
    const int32_t release_ms = get32(bytes + 4);

    /* The sender was checked against the current election at delivery. Never rewind a live map. */
    if (!dme.playing && !dme.start.starters && !late.joined && release_ms >= countdown()
        && release_ms <= room_ms(mp_net_host_ms()) + kMapReleaseLeadMs + CLOCK_MAX_RTT_MS) {
        /* The last word lists the consoles that were in at release. */
        accept_start((uint32_t)get32(bytes + 8), release_ms);
    }
}

/* Reports the console's own load independently of the disc's all-hero notification. */
static void report_loaded(member* self, int64_t now) {
    /* Reuse the original time on retries and after an election. */
    if (!self->loaded) {
        dme.start.loaded_ms = (int32_t)room_ms(now);
        note_loaded(self, dme.start.loaded_ms, now);
    }

    /* Every potential successor needs the same first load time. */
    if (self->loaded && now >= dme.start.retry_ms) {
        /* The staging deadline and load time, in room milliseconds. */
        uint8_t message[8];

        put32(message, countdown());
        put32(message + 4, dme.start.loaded_ms);
        rac3_mp_net_room_send(0, RELAY_MAP_READY, message, sizeof message);
        dme.start.retry_ms = now + kMapRetryMs;

        /* A host on the original handshake can replay the settings but has no starting list. */
        if (!late.joined && room.host != srv.session && now >= dme.start.deadline_ms
            && !dme.held_start) {
            rac3_mp_net_room_send(room.host, RELAY_REPLAY, (const uint8_t*)"", 0);
        }
    }
}

int mp_late_supports_start(void) {
    /* A missing announcement leaves this room on its original handshake. */
    for (int n = 0; n < room.count; n++) {
        const member* peer = &room.m[n];

        /* A held reservation outside the match has no settings slots. */
        if (peer->id != srv.session && !peer->excluded && !peer->map_start) {
            return 0;
        }
    }

    return 1;
}

/* Counts one report per console even when a remote hero needs a replay here. */
static void host_start(uint32_t attached, int64_t now) {
    uint32_t starters = 0;
    int loaded = 0;
    int expected = 0;

    /* A party member can own two nonadjacent settings slots. */
    for (int n = 0; n < room.count; n++) {
        const member* peer = &room.m[n];

        /* A held reservation outside the match cannot join this round. */
        if (peer->excluded) {
            continue;
        }

        expected++;
        const uint32_t bit = 1u << peer->index;

        /* A reconnect has a reservation until it reports again. */
        if (!peer->away && peer->loaded) {
            starters |= bit;
            loaded++;
        }
    }

    /* Before the deadline wait for every hero. Afterwards only a lone member can start solo. */
    const int complete = loaded == expected && (attached & starters) == starters;

    /* A lost remote object must not veto the report from its own console. */
    if (!complete && (loaded < 2 || now < dme.start.deadline_ms)) {
        return;
    }

    /* Keep the disc's camera lead and publish the list before the settings release. */
    accept_start(starters, (int32_t)(room_ms(now) + kMapReleaseLeadMs));
    send_start(0);

    /* Future late joins learn who plays from the settings. Slot zero signals release separately. */
    for (int slot = 1; slot < GAME_CLIENTS; slot++) {
        const int client = *slot_value(SETTINGS_CLIENT, slot);

        /* A reserved seat stays in the settings even while its owner loads. */
        if (client >= 0 && client < room.capacity) {
            const int starts = (starters & (1u << client)) != 0;

            /* The remaining players keep the loading state until their map arrives. */
            *slot_value(SETTINGS_STATE, slot) = starts ? kMapInGame : kMapLoading;
        }
    }
}

MapRelease mp_late_start(uint32_t attached, int local_ready, int checked, int64_t now) {
    member* self = mp_net_room_member(srv.session);

    /* Repeat through the second snapshot in case the first report from a late player was lost. */
    if (self && local_ready && late.joined && late.snapshots < SNAPSHOTS) {
        report_loaded(self, now);
    }

    /* The list can reach a slow loader before its own constructor runs. */
    if (dme.start.starters) {
        return kHostStart;
    }

    /* A player admitted mid-match follows the ordinary settings into the map. */
    if (!self || !room.started || dme.playing || late.joined) {
        return kDiscStart;
    }

    /* A load report is independent of the server's initial game data vote. */
    if (local_ready) {
        report_loaded(self, now);
    }

    /* No partial starts with a client that would never request the running world. */
    if (!mp_late_supports_start()) {
        return kDiscStart;
    }

    /* The host released the settings but every copy of the list was lost. Recover the running
     * world instead of guessing which of the other consoles started. */
    if (checked && room.host != srv.session && dme.start.held_ms && now >= dme.start.held_ms) {
        late.joined = 1;
        return kDiscStart;
    }

    /* Finish this poll's reports, departures and elections before fixing the starting list. */
    if (checked && self->loaded && srv.session == room.host && !dme.delivering) {
        host_start(attached, now);
    }

    /* A lost list must be replayed even if all the heroes arrived in the meantime. */
    return dme.start.starters ? kHostStart : kAwaitStart;
}

/* ---- A start that cannot finish ---- */

/* The long wait covers the server's full loading window and the initial data check. */
enum {
    kStartTimeoutMs = 30000,
    kLoadTimeoutMs = 150000,
    kMaxFrameMs = 250
};

/* The mode's frame count, the online menu entry and level_request_mp (seen in game code:
 * level_main_loop_mp, mp_quit_to_menu and mp_menu_start, NTSC-U mp/release_names.json). */
enum {
    kOnlineMenu = 9,
#ifdef RAC3_PAL
    kModeFrames = 0x0024BB44u,
    kMenuEntry = 0x00241440u,
    kRequestLevel = 0x0059A578u
#else
    kModeFrames = 0x0024BC44u,
    kMenuEntry = 0x002415C0u,
    kRequestLevel = 0x005992A8u
#endif
};

/* Returns whether the local simulation has run with its world at least once this match. */
static int entered_match(void) {
    /* Neither a respawn nor a change of host starts another wait. */
    if (dme.running && dme.playing && !mp_late_waiting()) {
        dme.start.entered = 1;
    }

    return dme.start.entered;
}

/* Returns whether this console is still trying to enter its own online match. */
static int starting_match(void) {
    /* A finished map can still have its release time in the settings during teardown. */
    if (!room.in || !dme.joined || !room.started || entered_match()) {
        return 0;
    }

    /* The results can still carry the start of the previous map. */
    if (openrac_game_loaded_overlay() == MENU_PROGRAM && (room.played || !settings())) {
        return 0;
    }

    /* The local count at +12 and offline word at +0x170 distinguish a single online player
     * (seen in game code: level_main_loop_mp). */
    const member* self = mp_net_room_member(srv.session);

    return self && !self->excluded && !self->away && GREF(int32_t, NET_BLOCK + 12) == 1
           && !GREF(int32_t, NET_LOCAL_PLAY) && !GREF(int32_t, NET_BLOCK + 0x170u) && !mp_bot()
           && !mp_bots_watch();
}

int mp_late_abort(const char* reason, int explained) {
    /* A held seat still belongs to the reconnect. */
    if (mp_resume_active() || (!dme.start.failure && !starting_match())) {
        return 0;
    }

    /* A data error can precede both KICKED and a closed link. Keep the first reason. */
    if (!dme.start.failure) {
        dme.start.failure = reason;
    }

    dme.start.explained |= explained;

    return 1;
}

/* Returns whether a host has released this countdown, including a release held locally. */
static int match_released(void) {
    /* A negotiated start survives missing settings and a change of host. */
    if (dme.start.starters) {
        return 1;
    }

    const gaddr gs = settings();

    /* Without the countdown a stale release cannot be ruled out. */
    if (!gs) {
        return 0;
    }

    const gaddr match = rac3_mp_wide_mode();
    const int32_t now = GREF(int32_t, NET_TIME);

    /* A late join may have the running world's clock before its settings catch up. */
    if (match) {
        const int32_t start = GREF(int32_t, match + MATCH_START);

        /* Zeroed memory and the previous map's clock say nothing about this countdown. */
        if (start > 0 && start >= countdown() && now >= start) {
            return 1;
        }
    }

    /* Slot zero can be held at loading for missing players or the server's vote. */
    const int32_t release = GREF(int32_t, gs + kReleaseOffset);

    return release >= 0 && release >= countdown() && now >= release
           && (dme.held_start || GREF(int16_t, gs + SETTINGS_STATE) == kMapInGame);
}

void mp_late_leave(void) {
    const int explained = dme.start.explained || srv.refusal_text || srv.failure;
    const char* text = "The match could not start on your side. Please try again.";

    rac3_mp_log(
        "[warning] rac3: match could not start: %s, local wait=%d ms\n",
        dme.start.failure,
        dme.start.elapsed_ms
    );

    mp_net_party_leave();

    /* A kick, refusal or sanction already has a notice in the lobby's queue. */
    rac3_mp_ui_start_failed(explained ? NULL : text);
}

void mp_late_check_start(int64_t now) {
    MapStart* start = &dme.start;

    /* The loader also waits for vertical blanks. Only the map loop increments this counter
     * after loading resources and updating the network (seen in game code: level_main_loop_mp). */
    if (!dme.joined || start->entered || !mp_net_map_players()
        || !GREF(int32_t, OPENRAC_LDATA(MENU_PROGRAM, kModeFrames))) {
        return;
    }

    const int64_t previous = start->frame_ms;

    start->frame_ms = now;

    /* The reconnect owns its timeout and can restore the same map. */
    if (mp_resume_active() || (!start->failure && !starting_match())) {
        return;
    }

    /* Even two checks in the same millisecond must see a pending removal. */
    if (previous && now > previous) {
        const int64_t step = now - previous;

        /* Charge at most one slow frame after a long pause. */
        start->elapsed_ms += step > kMaxFrameMs ? kMaxFrameMs : (int)step;
    }

    /* The short deadline runs from this map's first frame, even if the decision came later. */
    if (!start->failure && !start->timeout_ms && match_released()) {
        start->timeout_ms = kStartTimeoutMs;

        const int ready_ms = start->elapsed_ms + kMapWaitMs + kMapReleaseLeadMs;

        /* A ready console on an older server still needs its replay and camera interval. */
        if ((dme.heroes_ready || start->held_ms) && ready_ms > kStartTimeoutMs) {
            start->timeout_ms = ready_ms;
        }
    }

    /* No release at all can strand even a ready host. */
    if (start->elapsed_ms >= kLoadTimeoutMs) {
        mp_late_abort("no local play after loading", 0);
    } else if (start->timeout_ms && start->elapsed_ms >= start->timeout_ms) {
        /* A missing snapshot can hold a map even after the first unit update. */
        mp_late_abort("match released but local play did not start", 0);
    }

    /* Use the online exit of mp_quit_to_menu without touching a missing hero's pad. Mode nine
     * runs net_reset_room_data and mp_game_leave (seen in game code: mp_menu_start). */
    if (start->failure) {
        GREF(int32_t, kMenuEntry) = kOnlineMenu;
        GFN(void (*)(int), OPENRAC_LCODE(MENU_PROGRAM, kRequestLevel))(MENU_PROGRAM);
        mp_late_leave();
    }
}

/* ---- Late players on every console ---- */

int mp_late_loading(int slot, const member* m) {
    /* This console joined late itself, and does not know who else did. Who plays is in state 8. */
    const int state = *slot_value(SETTINGS_STATE, slot);

    /* The state of the first slot is also that of the match, and this console may hold its start. */
    const int held = slot == 0 && dme.held_start;

    /* The starting list also covers a late player in the release slot. */
    if (m->late) {
        return dme.start.starters || state != kMapInGame || slot == 0;
    }

    return late.joined && state != kMapInGame && !held;
}

void mp_late_arrived(member* m) {
    /* Every array of the match with a value a slot, and its bytes (mp_wide.c). */
    static const uint32_t scores[] = {0x18, 0x198, 0x38, 0x40, 0x48, 0x50, 0x58, 0x78};
    uint8_t none[0x24] = {0};

    m->late = 0;

    /* A world snapshot may have supplied the scores before the remote heroes arrived. */
    for (int slot = 0; dme.playing && !m->has_scores && slot < GAME_CLIENTS; slot++) {
        /* The two slots need not be adjacent. */
        if (*slot_value(SETTINGS_CLIENT, slot) != m->index) {
            continue;
        }

        /* Clear all modes' columns before either player can score. */
        for (size_t i = 0; i < sizeof scores / sizeof scores[0]; i++) {
            rac3_mp_wide_mode_copy(scores[i], slot, 1, none, 0);
        }
    }

    /* From now on this player can take over the match too. */
    mp_net_party_successors();
}

/* ---- The newcomer ---- */

void mp_late_settings(int started) {
    late.joined = started;
    late.frames = late.snapshots = 0;
    late.parts = 0;
    late.ask_ms = 0;

    /* The way into a running match leaves out the room's page, which gives the pads out. */
    if (started) {
        rac3_mp_ui_share_pads();
    }
}

int mp_late_outside(void) {
    return late.joined && openrac_game_loaded_overlay() == MENU_PROGRAM;
}

int mp_late_waiting(void) {
    return late.joined && late.snapshots == 0;
}

/* Asks the host for the match. */
static void ask(int64_t now) {
    uint8_t number[4];

    late.parts = 0;
    late.length = 0;
    late.ask_ms = now + ASK_AGAIN_MS;
    put32(number, (int32_t)++late.number);
    rac3_mp_net_room_send(room.host, RELAY_WORLD_REQUEST, number, sizeof number);
}

void mp_late_frame(void) {
    /* Only a late player on its map has anything to do. */
    if (!late.joined || !dme.playing) {
        return;
    }

    /* The host left and everybody else with it: this console's match is the match now. */
    if (room.host == srv.session) {
        late.snapshots = SNAPSHOTS;
    }

    /* Until the match is known the world stands. */
    if (mp_late_waiting()) {
        mp_world_hold();
    }

    /* The map's objects set themselves up in their first updates. */
    if (++late.frames < SETTLE_FRAMES) {
        return;
    }

    mp_world_settle();

    const int64_t now = mp_net_host_ms();

    /* An answer can get lost, so it is asked for again, a few times. */
    if (late.snapshots < SNAPSHOTS && now >= late.ask_ms) {
        ask(now);
    }
}

void mp_late_receive(const uint8_t* part, size_t length) {
    const int index = part[4], count = part[5];
    const size_t bytes = length - MP_LATE_HEADER;
    const int last = index == count - 1;

    /* An answer to an earlier request, or one too long. Only the last part may be short. */
    if (!late.joined || (uint32_t)get32(part) != late.number || count > PARTS
        || late.snapshots >= SNAPSHOTS || (!last && bytes != PART_DATA)) {
        return;
    }

    memcpy(late.data + (size_t)index * PART_DATA, part + MP_LATE_HEADER, bytes);
    late.parts |= UINT32_C(1) << index;

    /* The last part tells how long the whole is. */
    if (last) {
        late.length = (size_t)index * PART_DATA + bytes;
    }

    const uint32_t all = count == PARTS ? UINT32_MAX : (UINT32_C(1) << count) - 1;

    /* The parts come in order over TCP, but one of an earlier host may be missing. */
    if (late.parts != all) {
        return;
    }

    mp_world_apply(late.data, late.length);

    /* A snapshot includes every occupied remote row, even for a hero still missing here. */
    for (int n = 0; n < room.count; n++) {
        member* peer = &room.m[n];

        peer->has_scores = peer->late && peer->id != srv.session;
    }

    late.snapshots++;
    late.number++;
    late.ask_ms = mp_net_host_ms() + ASK_AGAIN_MS;
    rac3_mp_log(
        "[info] rac3: late join has the match, bytes=%zu snapshot=%d\n", late.length, late.snapshots
    );
}

/* ---- The host's answer ---- */

void mp_late_request(int32_t from, const uint8_t* number) {
    static uint8_t match[PARTS * PART_DATA];

    const size_t length =
        dme.playing && !mp_late_waiting() ? mp_world_write(match, sizeof match) : 0;
    const int count = (int)((length + PART_DATA - 1) / PART_DATA);

    /* The newcomer asks again when nothing comes. */
    for (int i = 0; i < count; i++) {
        uint8_t part[MP_LATE_PART];
        const size_t at = (size_t)i * PART_DATA;
        const size_t bytes = length - at < PART_DATA ? length - at : PART_DATA;

        memcpy(part, number, 4);
        part[4] = (uint8_t)i;
        part[5] = (uint8_t)count;
        memcpy(part + MP_LATE_HEADER, match + at, bytes);
        rac3_mp_net_room_send(from, RELAY_WORLD, part, (int)(MP_LATE_HEADER + bytes));
    }

    rac3_mp_log("[info] rac3: sent the match to session=%d bytes=%zu\n", from, length);
}

void mp_late_reset(void) {
    memset(&door, 0, sizeof door);
    mp_world_reset();

    /* Each new countdown needs its own reports and release. */
    if (!room.started) {
        dme.start = (MapStart){0};
        dme.held_start = 0;
        mp_late_settings(0);
    }
}
