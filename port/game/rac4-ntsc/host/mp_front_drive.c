/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Carries out what the player chooses on the online screens: into a server and out of it, its rules,
 * the game list and Quick Match, a new game, the staging room, and the people of the launcher. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_account.h"
#include "../../common/lib/mp_filter_rows.h"
#include "../../common/lib/mp_known.h"
#include "../../common/lib/mp_rules.h"
#include "../../common/lib/mp_talk.h"
#include "coop_online.h"
#include "mp_front_live.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/mp_front_people.h"
#include "openrac/mp_front_settings.h"
#include "openrac/mp_hub.h"
#include "openrac/mp_server.h"
#include "openrac/net_frame.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"
#include "rac4_game.h"
#include "rac4_version.h"

#define LIST_MS 5000
#define RETRY_MS 250
#define QUICK_MS 10000 /* until Quick Match makes a game itself */
#define WISH_MS 1500
#define ROOM_CODE 7
/* Other pending requests join an existing room. */
#define CREATING_GAME 2
/* The bits of CREATE2's flags (port/game/rac3-pal/docs/MP_PROTOCOL.md, "Room policy"). */
#define ROOM_VOICE 4
#define ROOM_HIDDEN 8
#define ROOM_TRUSTED 16

/* The title joins a game server. A player who types a hub browses its list. */
enum {
    LOOK_FIRST = 1,
    LOOK_ADDRESS
};

static struct {
    char address[262];      /* the server the player is on or on the way to */
    char fallback[262];     /* the game port when no port was typed */
    char follow[ROOM_CODE]; /* the room to enter there */
    int online;             /* the player wants to be on a server */
    int told;               /* the end of the last link was said */
    int64_t listed;
    int counted;         /* the server said its players since the link came up */
    int64_t quick;       /* Quick Match looks since then, 0 while it does not */
    int entering;        /* a room was asked for */
    int in_coop;         /* a co-op screen was up in the frame before */
    int looking;         /* LOOK_FIRST or LOOK_ADDRESS while waiting for the hub */
    int asked;           /* an act of the staff is on its way */
    uint32_t password;   /* the notice that asks for the server's password */
    uint32_t message;    /* the notice that shows a message of the server's, */
    unsigned message_of; /* and its number there */
    uint32_t id;
    openrac_front_notice notice;
    int skin;

    struct {
        int64_t until;
        int slot, team, skin, ready;
    } wish[2]; /* what each player here asked for last, until the host's answer had its time */

    int asks; /* the way online waits for the choice of a profile */
} g_drive = {.skin = -1};

const char* rac4_front_here(void) {
    return g_drive.address;
}

/* The last address remains useful for a retry even after the lobby is gone. */
int rac4_front_connected(void) {
    const struct mp_client* c = rac4_mp_client();

    return c != NULL && c->phase == MP_READY && !c->resume.until && !mp_rules_waiting()
           && openrac_server_locked() == OPENRAC_LOCK_OPEN;
}

static void copy_words(char* out, size_t size, const char* english) {
    rac4_front_copy(out, size, openrac_say(english));
}

static void say(
    int kind, const char* title, const char* text, const char* accept, const char* cancel
) {
    openrac_front_notice* out = &g_drive.notice;

    *out = (openrac_front_notice){.id = ++g_drive.id, .kind = kind};
    copy_words(out->title, sizeof out->title, title);
    copy_words(out->text, sizeof out->text, text);
    copy_words(out->accept, sizeof out->accept, accept);
    copy_words(out->cancel, sizeof out->cancel, cancel);
}

static void tell(const char* title, const char* text) {
    say(OPENRAC_FRONT_NOTICE_ERROR, title, text, "OK", "");
}

void rac4_front_tell(const char* title, const char* text) {
    tell(title, text);
}

void rac4_front_say_note(const char* title, const char* text) {
    say(OPENRAC_FRONT_NOTICE_INFO, title, text, "OK", "");
}

static void wait_box(const char* title, const char* text) {
    say(OPENRAC_FRONT_NOTICE_BUSY, title, text, "", "CANCEL");
}

/* Off this server, to choose another. */
static void go_offline(void) {
    rac4_mp_close();
    g_drive.online = g_drive.entering = g_drive.looking = 0;
    g_drive.follow[0] = 0;
    g_drive.quick = 0;
    g_drive.notice.id = 0;
}

static void end_waiting(void) {
    if (g_drive.notice.kind == OPENRAC_FRONT_NOTICE_BUSY) {
        g_drive.notice.id = 0;
    }
}

/* ---- Into a server and out of it ---- */

static void change(int seat, int team, int skin, int ready);

const char* rac4_front_player_name(void) {
    const openrac_social_profile* profile = openrac_social_read();

    return mp_account_login_name(
        profile != NULL && profile->name[0] != 0 ? profile->name : "Player"
    );
}

/* The client asks whether the player took the rules a server names. Those not yet taken are shown. */
static int rules_accepted(void* user, const char* key, const char* policy) {
    char host[254];

    (void)user;

    if (mp_known_accepted(key, policy)) {
        return 1;
    }

    const int port = rac4_front_split(g_drive.address, host);

    if (port != 0) {
        mp_rules_ask(host, port, key);
    }

    return 0;
}

/* Start a new login without carrying a failed room request across sessions. */
static void connect_to(const char* address) {
    (void)rac4_mp_match_trouble();
    rac4_front_mark_filter(-1);
    rac4_mp_rules(rules_accepted, NULL);
    mp_rules_close();
    mp_rules_forget_answer();
    /* It is often the last one again, and a text is not copied over itself. */
    if (address != g_drive.address) {
        snprintf(g_drive.address, sizeof g_drive.address, "%s", address);
    }

    g_drive.online = 1;
    g_drive.told = 0;
    g_drive.listed = g_drive.quick = 0;
    g_drive.counted = 0;
    g_drive.entering = g_drive.looking = 0;
    rac4_front_link_opening();
    rac4_front_tab_open();

    if (!rac4_mp_open(g_drive.address, rac4_front_player_name(), rac4_front_seats())) {
        g_drive.online = 0;
        tell("SERVERS", "No connection to the server.");
        return;
    }

    wait_box("SERVERS", "Connecting to the server...");
}

/* Explains a failed lookup without displaying arbitrary text from the network. */
static const char* hub_error(void) {
    const char* words;

    /* A signed-in hub has had time to send its first listings. */
    if (openrac_hub_state() == OPENRAC_HUB_READY) {
        return "The hub lists no available server for this game.";
    }

    /* Neither a failed open nor a lost connection carries a refusal. */
    if (openrac_hub_state() != OPENRAC_HUB_REFUSED) {
        return "Cannot reach the hub.";
    }

    /* Only a version or family refusal calls for another build. */
    switch (openrac_hub_reason(&words)) {
        case ERROR_INCOMPATIBLE: /* relay protocol */
        case ERROR_OTHER_GAME:   /* game family */
            return "The hub does not accept this version of the game.";
        case ERROR_MODS: /* local or remote mod check */
            return "Switch off the mods that change the game to play here.";
        case ERROR_HUB_FULL:      /* service limit */
        case ERROR_ADDRESS_LIMIT: /* connection limit */
            return "The server is full.";
        case ERROR_TRY_LATER: /* request limit */
            return "Try again in a moment.";
        default: /* The service answered but sign-in did not finish. */
            return "Cannot sign in to the hub.";
    }
}

/* Uses the offer to distinguish a standalone game server from a directory. */
static void look_for_server(void) {
    char address[262];
    const int typed = g_drive.looking == LOOK_ADDRESS;

    /* Once connected, a sign-in failure belongs to that endpoint. */
    if (typed && g_drive.fallback[0] && openrac_hub_state() != OPENRAC_HUB_CONNECTING) {
        /* A standalone server may listen only on the game port. */
        if (openrac_hub_state() == OPENRAC_HUB_LOST) {
            rac4_front_hub_open(g_drive.fallback, NULL);
        }

        g_drive.fallback[0] = 0;
    }

    rac4_front_first_server(address);

    /* Listings can arrive separately, and an empty list has no end marker. */
    if (!address[0] && openrac_hub_waits()) {
        return;
    }

    g_drive.looking = 0;
    end_waiting();

    /* The wait ended without a server the player can join. */
    if (!address[0]) {
        tell("SERVERS", hub_error());
        return;
    }

    /* A typed hub leaves the player on SERVERS to choose a row. */
    if (typed && openrac_hub_state() == OPENRAC_HUB_READY) {
        return;
    }

    /* Keep a typed game server only in the saved list so the player can remove it. */
    if (typed) {
        openrac_hub_close();

        /* The address already passed validation before the greeting. */
        if (!rac4_front_add_server(address, address)) {
            tell("SERVERS", "Your list of servers is full. Remove one you added first.");
            return;
        }
    }

    connect_to(address);
}

/* Starts discovery for the title (NULL) or a choice on the servers page. */
static void open_address(const char* text) {
    /* An invalid entry leaves the current lobby intact. */
    if (!rac4_front_hub_open(text, g_drive.fallback)) {
        tell("SERVERS", "This is not the address of a server.");
        return;
    }

    go_offline();

    /* The title also refreshes the status of the saved servers. */
    if (text == NULL) {
        rac4_front_ask_servers();
        g_drive.looking = LOOK_FIRST;
    } else {
        g_drive.looking = LOOK_ADDRESS;
    }

    wait_box("SERVERS", "Looking for servers...");
    look_for_server();
}

static void leave_online(void);

/* Goes on once the player has a profile or is a guest, and logs in again when that changes. Returns
 * 0 while the way in waits. */
static int follow_profile(void) {
    mp_account_tick(openrac_net_ms());

    const int again = mp_account_take_need() == MP_ACCOUNT_LOG_IN_AGAIN;

    if (g_drive.asks) {
        if (mp_account_waiting()) {
            return 0;
        }

        g_drive.asks = 0;

        if (mp_account_cancelled()) {
            leave_online();
            return 0;
        }

        open_address(NULL);
    } else if (again) {
        /* The server and the hub know the player as somebody else. */
        go_offline();
        rac4_front_link_close();
        openrac_social_clear();
        open_address(NULL);
    }

    return 1;
}

void rac4_front_go_online(void) {
    const struct mp_client* c = rac4_mp_client();

    /* The room of a match that just ended is still there. */
    if (c != NULL && (c->phase != MP_CLOSED || c->resume.until)) {
        g_drive.online = 1;
        return;
    }

    /* The player chooses a profile first, unless there is one. */
    mp_account_begin();
    g_drive.asks = 1;
    follow_profile();
}

static void leave_online(void) {
    mp_rules_close();
    rac4_mp_close();
    rac4_front_link_close();
    openrac_social_clear();
    g_drive.online = g_drive.entering = g_drive.looking = 0;
    g_drive.quick = 0;
    g_drive.notice.id = 0;
    rac4_front_close();
}

/* What the end of a link means to the player. */
static const char* why_ended(int reason) {
    switch (reason) {
        case ERROR_INCOMPATIBLE:
        case ERROR_OTHER_GAME:
            return "This server takes another version of the game.";
        case ERROR_ALREADY_PLAYING:
            return "You are already playing on this server.";
        case ERROR_MODS:
            return "Switch off the mods that change the game to play here.";
        case ERROR_GAME_DATA: /* The server rejected the integrity check. */
            return "Your game data does not match this server's.";
        case ERROR_HUB_FULL:
        case ERROR_ADDRESS_LIMIT:
            return "The server is full.";
        default:
            return "No connection to the server.";
    }
}

/* ---- Into a game ---- */

static void put_u8(uint8_t* out, size_t* at, int v) {
    openrac_net_put_u8(out, at, v);
}

/* What every packet of a room with a policy begins with, after its opcode. */
static void put_policy_head(uint8_t* out, size_t* at) {
    put_u8(out, at, RAC4_FRONT_POLICY);
    openrac_net_put_text(out, at, MP_FAMILY);
    put_u8(out, at, rac4_front_seats());
}

/* The keys of the players this one blocked: they may not come in. */
void rac4_front_put_blocks(uint8_t* out, size_t* at) {
    const openrac_social_profile* profile = openrac_social_read();
    const int count =
        profile != NULL && mp_filter_choice(1, MP_FILTER_BLOCKS) ? profile->block_count : 0;

    put_u8(out, at, count);

    for (int n = 0; n < count; n++) {
        openrac_net_put_text(out, at, profile->blocks[n].key);
    }
}

static int has_policies(const struct mp_client* c) {
    return c != NULL && (c->offer & OFFER_FILTERS) != 0;
}

static struct mp_match_player player(void) {
    /* Ratchet, until he picks another. */
    return (struct mp_match_player){.skin = g_drive.skin >= 0 ? g_drive.skin : 0, .team = -1};
}

void rac4_front_entering(const char* title, const char* text, int asked) {
    /* A slot in the next room can have a different team while the old request still waits. */
    if (asked) {
        memset(g_drive.wish, 0, sizeof g_drive.wish);
        g_drive.entering = 1;
        wait_box(title, text);
    } else {
        tell(title, "Try again in a moment.");
    }
}

/* The defaults of a mode, as the create screen's options want them. */
static void rules_of(int mode, uint8_t rules[RULE_BYTES]) {
    rac4_mp_match_rules(mode, rules);
}

/* Each player of this console needs something to play with. */
static int players_ready(struct mp_client* c, const char* title) {
    /* A command queued just before the link ended has nowhere to go. */
    if (c == NULL || !rac4_front_connected()) {
        return 0;
    }

    if (rac4_front_seats() > 1 && !openrac_game_player_input(1, NULL, 0)) {
        tell(title, "Connect a second controller.");
        return 0;
    }

    /* Once admitted, the server has already assigned the local seats. */
    if (!c->room.in) {
        c->locals = rac4_front_seats();
    }

    return 1;
}

/* A server applies the room's rules to its creator too. */
static const char* host_rule(int row) {
    rac4_front_mark_filter(row);

    /* The host can keep the device in use. */
    if (row == MP_FILTER_INPUT) {
        return "Change Input to All in Players.";
    }

    /* A higher limit lets this connection in. */
    if (row == MP_FILTER_PING) {
        return "Raise Highest ping in Players.";
    }

    /* Only the server knows an account's score. */
    if (row == MP_FILTER_TRUST) {
        return "Turn off Trusted only in Players.";
    }

    /* Name the platform exactly as it appears on the form. */
    static char message[128];
    const char* values[] = {openrac_say(mp_filter_name(1, row)), NULL};

    openrac_say_with(message, sizeof message, "Turn on {0} in Players.", values);

    return message;
}

/* Check only what the console knows about its own player card. */
static const char* excludes_host(const struct mp_client* c) {
    const int platform = openrac_online.filters.platform;
    const int input = openrac_online.input;

    /* The platform switches follow the card's platform numbers. */
    if ((unsigned)platform <= OPENRAC_FRONT_OTHER_PLATFORM
        && !(mp_filter_platforms(1) & (1 << platform))) {
        return host_rule(MP_FILTER_WINDOWS + platform);
    }

    /* Input choices are sets of card devices. */
    if ((unsigned)input <= OPENRAC_FRONT_TOUCH
        && !(mp_filter_inputs(mp_filter_choice(1, MP_FILTER_INPUT)) & (1 << input))) {
        return host_rule(MP_FILTER_INPUT);
    }

    /* A guest has no account with a trust score. */
    if (c->account <= 0 && mp_filter_choice(1, MP_FILTER_TRUST)) {
        return host_rule(MP_FILTER_TRUST);
    }

    return NULL;
}

/* Remember the operation until the server answers, even if the wait box changes. */
static void creating(int asked) {
    rac4_front_entering("CREATE GAME", "Making your game...", asked);

    /* A failure to send has already been shown. */
    if (asked) {
        g_drive.entering = CREATING_GAME;
    }
}

/* Ask for a game with the rules shown on the form. */
static void create_game(void) {
    static const int LEVELS[MP_MAPS] = {41, 42, 44, 45, 46, 47, 48, 50, 51, 53, 54};
    struct mp_client* c = rac4_mp_client();
    struct rac4_front_new game;
    struct mp_advert advert = {0};
    const struct mp_match_player me = player();

    if (!players_ready(c, "CREATE GAME")) {
        return;
    }

    rac4_front_mark_filter(-1);
    rac4_front_new_game(&game, rules_of);
    advert.mode = game.mode;
    advert.level = LEVELS[game.map];
    advert.players = rac4_front_seats();
    advert.capacity = game.most < MP_ROOM_LIMIT ? game.most : MP_ROOM_LIMIT;
    /* The server may have named the player itself, as it does a guest. */
    snprintf(
        advert.name,
        sizeof advert.name,
        "%s",
        game.name[0] != 0 ? game.name
        : c->name[0] != 0 ? c->name
                          : rac4_front_player_name()
    );
    memcpy(advert.rules, game.rules, sizeof advert.rules);

    if (!has_policies(c)) {
        /* A password must never turn into an open game. */
        if (game.locked) {
            tell("CREATE GAME", "This server takes no games with a password.");
            return;
        }

        creating(rac4_mp_match_create(&advert, &me));
        return;
    }

    const char* conflict = excludes_host(c);

    /* Leave the form and its selections intact for the correction. */
    if (conflict != NULL) {
        tell("CREATE GAME", conflict);
        return;
    }

    uint8_t rest[6144];
    size_t at = 0;
    const int flags = (mp_filter_choice(1, MP_FILTER_VOICE) ? ROOM_VOICE : 0)
                      | (mp_filter_choice(1, MP_FILTER_LOCKED) ? ROOM_HIDDEN : 0)
                      | (mp_filter_choice(1, MP_FILTER_TRUST) ? ROOM_TRUSTED : 0);

    put_policy_head(rest, &at);
    put_u8(rest, &at, advert.capacity);
    openrac_net_put_text(rest, &at, advert.name);
    put_u8(rest, &at, flags);
    put_u8(rest, &at, mp_filter_platforms(1));
    put_u8(rest, &at, mp_filter_inputs(mp_filter_choice(1, MP_FILTER_INPUT)));
    rac4_front_put_blocks(rest, &at);
    put_u8(rest, &at, 0); /* nobody named: everybody else may come */

    if (c->admin) {
        const int ping = mp_filter_ping(1), voice = mp_filter_choice(1, MP_FILTER_VOICE);

        put_u8(rest, &at, ping >> 8);
        put_u8(rest, &at, ping & 0xFF);
        put_u8(rest, &at, voice > 0 ? voice : 0);
        put_u8(rest, &at, mp_filter_choice(1, MP_FILTER_FULL) > 0);
    }

    openrac_net_put_text(rest, &at, game.password);
    creating(rac4_mp_match_create2(&advert, &me, rest, at));
}

/* `route` 2 is an invitation the player opened, 0 a game of the list. */
static void join_game(const char* code, const char* password, int route) {
    struct mp_client* c = rac4_mp_client();
    const struct mp_match_player me = player();

    if (!players_ready(c, "JOIN GAME")) {
        return;
    }

    if (!has_policies(c)) {
        rac4_front_entering("JOIN GAME", "Joining the game...", rac4_mp_match_join(code, &me));
        return;
    }

    uint8_t rest[256];
    size_t at = 0;

    put_policy_head(rest, &at);
    put_u8(rest, &at, route);
    openrac_net_put_text(rest, &at, code);
    openrac_net_put_i32(rest, &at, 0);
    openrac_net_put_text(rest, &at, password);
    rac4_front_entering("JOIN GAME", "Joining the game...", rac4_mp_match_join2(&me, rest, at));
}

static void join_listed(uint64_t key, const char* password) {
    int count;
    const struct rac4_front_listed* listed = rac4_front_listed(&count);

    for (int n = 0; n < count; n++) {
        if (rac4_front_game_key(listed[n].game.code) == key) {
            join_game(listed[n].game.code, password, 0);
            return;
        }
    }

    tell("JOIN GAME", "This game is no longer open.");
}

/* An invitation gives a seat without the code: the server lets this console in by itself. */
static int wait_for_seat(int asked) {
    const struct mp_match_player me = player();

    /* Only an accepted invitation starts a new room request. */
    if (asked && rac4_mp_match_invited(&me)) {
        rac4_front_entering("JOIN GAME", "Joining the game...", 1);
        return 1;
    }

    tell("JOIN GAME", "This invitation is no longer open.");

    return 0;
}

int rac4_front_answer_invitation(uint64_t id, int accept) {
    if (!accept) {
        return openrac_server_answer(id, 0);
    }

    return players_ready(rac4_mp_client(), "JOIN GAME")
           && wait_for_seat(openrac_server_answer(id, 1));
}

int rac4_front_follow(int32_t session) {
    if (!players_ready(rac4_mp_client(), "JOIN GAME")) {
        return 1; /* and was told */
    }

    return openrac_server_follow(session) && wait_for_seat(1);
}

/* Explain a refusal in terms of the options available to this player. */
static const char* why_filtered(void) {
    static const struct {
        const char *word, *reason;
        int row; /* the matching Players rule, or -1 while the server measures */
    } REASONS[] =
        {{"MEASURING", "Measuring ping. Try again in a moment.", -1},
         {"PING", "Ping too high.", MP_FILTER_PING},
         {"INPUT", "Switch input devices.", MP_FILTER_INPUT},
         {"PLATFORM", "Platform not allowed.", MP_FILTER_WINDOWS},
         {"TRUST", "Trusted players only.", MP_FILTER_TRUST}};
    const struct mp_client* c = rac4_mp_client();
    char refusal[sizeof c->refusal];

    rac4_front_copy(refusal, sizeof refusal, c != NULL ? c->refusal : "");
    openrac_to_capitals(refusal);

    /* The specific wait for a first measurement comes before the general ping rule. */
    for (int n = 0; n < (int)(sizeof REASONS / sizeof REASONS[0]); n++) {
        /* Servers can include more than the name of the rule. */
        if (!strstr(refusal, REASONS[n].word)) {
            continue;
        }

        int row = REASONS[n].row;

        /* Only creators can change the rule. */
        if (g_drive.entering != CREATING_GAME || row < 0) {
            return REASONS[n].reason;
        }

        /* The platform switches are consecutive in card order. */
        if (row == MP_FILTER_WINDOWS) {
            const int platform = openrac_online.filters.platform;

            /* An unknown card has no platform switch to mark. */
            if ((unsigned)platform > OPENRAC_FRONT_OTHER_PLATFORM) {
                break;
            }

            row += platform;
        }

        return host_rule(row);
    }

    /* Older servers can send just the error number. */
    if (g_drive.entering == CREATING_GAME) {
        return "Check who can join in Players.";
    }

    return "The host's rules do not let you into this game.";
}

/* Returns the notice for a refused seat or a match this player could not enter. */
static const char* why_not_in(int trouble) {
    switch (trouble) {
        case TROUBLE_FULL:
            return "The game is full.";
        case TROUBLE_STARTED:
            return "Match already started.";
        case TROUBLE_REFUSED:
        case TROUBLE_THERE:
            return "The host did not let you in. Try again in a moment.";
        case TROUBLE_KICKED:
            return "The host removed you from the game.";
        case TROUBLE_START: { /* The room closed or the console never reached play. */
            const int reason = rac4_mp_match_reason();

            /* A version or integrity error tells the player what to change. */
            if (reason == ERROR_INCOMPATIBLE || reason == ERROR_OTHER_GAME || reason == ERROR_MODS
                || reason == ERROR_GAME_DATA) {
                return why_ended(reason);
            }

            return "The match could not start on your side. Please try again.";
        }
        case TROUBLE_REQUEST:
            break;
        default:
            return "No connection to the server.";
    }

    switch (rac4_mp_match_reason()) {
        case ERROR_PARTY_FULL:
            return "The game is full.";
        case ERROR_ROOM_PASSWORD:
            return "The password is wrong.";
        case ERROR_FILTERED:
            return why_filtered();
        case ERROR_MATCH_STARTED:
            return "Match already started.";
        case ERROR_TRY_LATER:
            /* This player's seat waits for him, as after a crash. */
            return "You may still have a place in your last game. Try again in two minutes.";
        default:
            return "This game is no longer open.";
    }
}

/* ---- Each frame ---- */

/* Quick Match: the fullest open game, or one of its own when none came up. */
static void look_for_game(int64_t now) {
    const struct rac4_front_listed* best = NULL;
    int count, best_suits = 0;
    const struct rac4_front_listed* listed = rac4_front_listed(&count);

    for (int n = 0; n < count; n++) {
        const struct mp_game* game = &listed[n].game;
        const int suits = (listed[n].rules.flags & OPENRAC_LISTING_SUITS) != 0;

        if (game->advert.started || game->players + rac4_front_seats() > game->capacity
            || rac4_front_map_of(game->advert.level) < 0
            || (listed[n].rules.flags & (OPENRAC_LISTING_LOCKED | OPENRAC_LISTING_HIDDEN))
            || openrac_listing_denial(&listed[n].rules)[0] != 0
            || openrac_listing_hidden(&listed[n].rules)) {
            continue;
        }

        /* Those the server would choose for this player come first, then the fullest. */
        if (best == NULL || suits > best_suits
            || (suits == best_suits && game->players > best->game.players)) {
            best = &listed[n];
            best_suits = suits;
        }
    }

    if (best != NULL) {
        g_drive.quick = 0;
        join_game(best->game.code, "", 0);
    } else if (now - g_drive.quick >= QUICK_MS) {
        g_drive.quick = 0;
        create_game();
    }
}

/* Why a room of the campaign was not entered or is gone. */
static const char* why_no_coop(int trouble, int reason) {
    const struct mp_client* c = rac4_mp_client();

    switch (trouble) {
        case RAC4_COOP_KICKED:
            return "The host removed you from the game.";
        case RAC4_COOP_LINK_OVER:
            return "No connection to the server.";
        case RAC4_COOP_CARD_ERROR:
            return "Could not copy the host's card. Check write access to your card folder.";
        case RAC4_COOP_NO_START:
        case RAC4_COOP_UNLIKE:
            return "Try again in a moment.";
        default:
            break;
    }

    switch (reason) {
        case ERROR_PARTY_FULL:
            return "The game is full.";
        case ERROR_FILTERED:
            return why_filtered();
        case ERROR_INCOMPATIBLE:
            return c != NULL && strstr(c->refusal, "disc") != NULL
                       ? (RAC4_DISC == 1 ? "Needs the American game" : "Needs the European game")
                       : "Other version of OpenRAC";
        case ERROR_TRY_LATER:
            /* This player's seat waits for him, as after a crash. */
            return "You may still have a place in your last game. Try again in two minutes.";
        default:
            return "This game is no longer open.";
    }
}

static void look_after_coop(void) {
    int reason;
    const enum rac4_coop_trouble trouble = rac4_coop_take_trouble(&reason);

    /* A match was asked for: its own words say why it was not entered. */
    if (trouble == RAC4_COOP_REFUSED && !g_drive.entering) {
        return;
    }
    if (trouble != RAC4_COOP_FINE) {
        end_waiting();
        g_drive.entering = 0;
        tell("COOPERATIVE PLAY", why_no_coop(trouble, reason));
    } else if (g_drive.entering && rac4_coop_room()->in) {
        end_waiting();
        g_drive.entering = 0;
    }
}

/* Report the answer under the title of the operation that asked for a seat. */
static void look_after_room(int sanctioned) {
    const int trouble = rac4_mp_match_trouble();
    const enum mp_match_phase phase = rac4_mp_match_phase();

    if (trouble != TROUBLE_NONE) {
        const char* title = g_drive.entering == CREATING_GAME ? "CREATE GAME" : "JOIN GAME";

        end_waiting();

        /* Discard the game list under the loading page so the player can choose again from home. */
        if (trouble == TROUBLE_START
            || (trouble == TROUBLE_KICKED && openrac_front_screen() == OPENRAC_FRONT_MAP_LOADS)) {
            openrac_front_open(OPENRAC_FRONT_ONLINE);
            g_drive.listed = 0;
        }

        /* A sanction shown this frame explains the removal. */
        if (!sanctioned) {
            tell(title, why_not_in(trouble));
        }

        g_drive.entering = 0;
    } else if (g_drive.entering && phase >= MATCH_STAGING) {
        end_waiting();
        g_drive.entering = 0;
    }
}

/* The end of a link. One that the staff ended says why. */
static void tell_end(int trouble) {
    char text[512];
    int closing;

    if (openrac_staff_sanctioned(text, sizeof text, &closing) && closing) {
        tell("MODERATION", text);
    } else if (rac4_mp_ended() <= 0 && (trouble == TROUBLE_START || trouble == TROUBLE_KICKED)) {
        /* The link ended without a more specific reason. */
        tell("JOIN GAME", why_not_in(trouble));
    } else {
        tell("SERVERS", why_ended(rac4_mp_ended()));
    }
}

/* The server's messages, one after the other, while nothing else is asked. */
static void show_server_word(void) {
    const openrac_server_notice* first = openrac_server_first_notice();

    if (first == NULL || g_drive.notice.id != 0) {
        return;
    }

    say(first->kind == 1   ? OPENRAC_FRONT_NOTICE_WARNING
        : first->action[0] ? OPENRAC_FRONT_NOTICE_QUESTION
                           : OPENRAC_FRONT_NOTICE_INFO,
        "SERVER",
        first->text,
        "OK",
        first->action[0] ? "CANCEL" : "");
    g_drive.message = g_drive.notice.id;
    g_drive.message_of = first->id;
}

/* Returns 1 while the server's lobby is closed to this player. */
static int ask_password(void) {
    switch (openrac_server_locked()) {
        case OPENRAC_LOCK_OPEN:
            if (g_drive.notice.id == g_drive.password) {
                g_drive.notice.id = 0;
            }

            return 0;
        case OPENRAC_LOCK_WRONG:
        case OPENRAC_LOCK_ASKS:
            if (g_drive.password == 0 || g_drive.notice.id != g_drive.password) {
                say(OPENRAC_FRONT_NOTICE_PASSWORD,
                    "SERVER PASSWORD",
                    openrac_server_locked() == OPENRAC_LOCK_WRONG
                        ? "The password is wrong."
                        : "This server asks for a password.",
                    "ENTER",
                    "CANCEL");
                g_drive.password = g_drive.notice.id;
            }

            return 1;
        case OPENRAC_LOCK_WAITS:
            if (g_drive.notice.kind != OPENRAC_FRONT_NOTICE_BUSY || g_drive.notice.id == 0) {
                wait_box("SERVER PASSWORD", "Connecting to the server...");
            }

            return 1;
        default:
            go_offline();
            tell("SERVER PASSWORD", "The server takes no more passwords from you now.");
            return 1;
    }
}

/* Shows staff actions and replies. Returns whether a sanction explains a lost seat. */
static int follow_staff(void) {
    const int team = openrac_staff_team();
    const int answer = openrac_staff_answer();
    char text[512];
    int closing;

    if (team >= 0) {
        change(0, team, -1, -1);
        change(1, team, -1, -1);
    }
    if (answer != 0 && g_drive.asked) {
        g_drive.asked = 0;

        if (answer < 0) {
            tell("MODERATION", "It was not taken. Try again in a moment.");
        }
    }
    if (g_drive.notice.id == 0 && openrac_staff_sanctioned(text, sizeof text, &closing)) {
        tell("MODERATION", text);
        return 1;
    }

    return 0;
}

/* Advance login and room requests once per menu frame. */
void rac4_front_tick(void) {
    if (!follow_profile()) {
        return;
    }

    const int64_t now = openrac_net_ms();
    const int rules = mp_rules_tick();
    struct mp_client* c;

    if (rules > 0) {
        connect_to(g_drive.address);
    } else if (rules < 0) {
        go_offline();
    }

    rac4_mp_pump();
    rac4_front_link_tick();
    c = rac4_mp_client();

    /* Whom the staff sent away gets no seat back: they are told now, not after the tries. */
    if (c != NULL && c->resume.until != 0) {
        const openrac_staff_sanction* last = openrac_staff_sanction_at(0);

        if (last != NULL && last->closing) {
            rac4_mp_close();
            c = NULL;
        } else {
            /* A failed attempt is not the end of the room while a seat is reserved. */
            return;
        }
    }

    show_server_word();

    if (g_drive.looking) {
        look_for_server();
        return;
    }
    if (!g_drive.online) {
        return;
    }

    if (c == NULL || c->phase == MP_CLOSED) {
        /* The disconnect notice covers the lost room too. */
        const int trouble = rac4_mp_match_trouble();

        /* The rules on show are why the link ended. */
        if (!g_drive.told && !mp_rules_waiting()) {
            g_drive.told = 1;
            g_drive.follow[0] = 0;
            end_waiting();
            tell_end(trouble);
        } else if (mp_rules_waiting()) {
            end_waiting();
        }

        g_drive.quick = 0;
        g_drive.entering = 0;
        return;
    }

    if (c->phase != MP_READY) {
        return;
    }

    if (!g_drive.entering) {
        end_waiting();
    }

    /* Nothing goes on in a server's lobby before its password. */
    if (ask_password()) {
        return;
    }

    const int sanctioned = follow_staff();

    if (g_drive.listed == 0) {
        openrac_social_recent(g_drive.address);
    }
    /* The other kind of game is asked for as soon as its screens come up. */
    if (g_drive.in_coop != rac4_front_in_coop()) {
        g_drive.in_coop = !g_drive.in_coop;
        g_drive.listed = 1;
    }
    if (rac4_mp_match_phase() == MATCH_NONE && !c->room.in && now - g_drive.listed >= LIST_MS) {
        g_drive.listed = rac4_front_ask_games() ? now : now - LIST_MS + RETRY_MS;
    }

    const int screen = openrac_front_screen();

    if (!c->room.in && (screen == OPENRAC_FRONT_ONLINE || screen == OPENRAC_FRONT_COOP)) {
        rac4_front_ask_here(rac4_front_here(), !g_drive.counted);
        g_drive.counted = 1;
    }

    if (g_drive.follow[0] != 0) {
        char code[ROOM_CODE];

        memcpy(code, g_drive.follow, sizeof code);
        g_drive.follow[0] = 0;
        join_game(code, "", 2);
    } else if (g_drive.quick != 0 && !g_drive.entering) {
        look_for_game(now);
    }

    look_after_room(sanctioned);
    look_after_coop();
}

/* Uses the operator shown in the directory even for a review before joining. */
static void fill_rules(openrac_front_state* state) {
    const mp_rules_view* view = mp_rules();
    openrac_front_rules* out = &state->rules;

    if (view->id == 0) {
        return;
    }

    out->id = view->id;
    out->state = view->loading  ? OPENRAC_FRONT_RULES_LOADING
                 : view->failed ? OPENRAC_FRONT_RULES_FAILED
                                : OPENRAC_FRONT_RULES_READY;
    out->official = rac4_front_official(view->host, view->port);
    out->review = view->review;
    out->changed = view->changed;
    out->locked = view->locked;
    out->rules = view->rules;
    out->privacy = view->privacy;
    rac4_front_copy(out->server, sizeof out->server, view->name[0] != 0 ? view->name : view->host);
    snprintf(out->address, sizeof out->address, "%s:%d", view->host, view->port);
}

/* A reserved seat keeps the room on show behind a cancellable reconnect message. */
void rac4_front_fill_messages(openrac_front_state* state) {
    const struct mp_client* c = rac4_mp_client();

    /* Keep the reply for the HUD during loading, or until the current notice is gone. */
    if (state->stage != OPENRAC_FRONT_STAGE_LOADING && !g_drive.notice.id
        && (c == NULL || !c->resume.until)
        && openrac_social_take_outcome() == OPENRAC_SOCIAL_REFUSED) {
        tell("PLAYER", "It was not taken. Try again in a moment.");
    }

    state->notice = g_drive.notice;
    state->quick_search = g_drive.quick != 0;
    state->searching = g_drive.online && rac4_front_connected() && !rac4_front_is_listed();

    if (c != NULL && c->resume.until != 0) {
        openrac_front_notice* out = &state->notice;

        *out = (openrac_front_notice){.id = UINT32_MAX, .kind = OPENRAC_FRONT_NOTICE_BUSY};
        copy_words(out->title, sizeof out->title, "PLEASE WAIT");
        copy_words(out->text, sizeof out->text, "The connection was lost. Trying to come back...");
        copy_words(out->cancel, sizeof out->cancel, "LEAVE GAME");
    }

    fill_rules(state);
    mp_account_fill(&state->account);

    /* While the profile opens, Back belongs to the way in, not the server list. */
    if (g_drive.asks) {
        state->account.cover = 1;
        state->stage = OPENRAC_FRONT_STAGE_NONE;
    }
}

/* ---- The commands ---- */

/* Changes this console's player `seat`: -1 leaves a field as it is. */
static void change(int seat, int team, int skin, int ready) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);
    const int slot = rac4_front_own_slot(rac4_mp_client(), seat);

    if (s == 0 || slot < 0) {
        return;
    }

    const int64_t now = openrac_net_ms();
    const int waits = g_drive.wish[seat].until > now && g_drive.wish[seat].slot == slot;

    if (!waits) {
        g_drive.wish[seat].slot = slot;
        g_drive.wish[seat].team = GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, slot));
        g_drive.wish[seat].skin = GREF(uint8_t, mp_wide_at(WIDE_GS_SKINS, slot));
        g_drive.wish[seat].ready = GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, slot)) == SLOT_READY;
    }

    g_drive.skin = skin >= 0 && seat == 0 ? skin : g_drive.skin;
    g_drive.wish[seat].until = now + WISH_MS;
    g_drive.wish[seat].team = team >= 0 ? team : g_drive.wish[seat].team;
    g_drive.wish[seat].skin = skin >= 0 ? skin : g_drive.wish[seat].skin;
    g_drive.wish[seat].ready = ready >= 0 ? ready : g_drive.wish[seat].ready;
    rac4_mp_match_change(
        slot, g_drive.wish[seat].team, g_drive.wish[seat].skin, g_drive.wish[seat].ready
    );
}

static void toggle_ready(void) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);
    const int slot = rac4_front_own_slot(rac4_mp_client(), 0);

    if (s == 0 || slot < 0) {
        return;
    }

    const int ready = GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, slot)) != SLOT_READY;

    change(0, -1, -1, ready);
    change(1, -1, -1, ready);
}

/* From the results back to the room, ready for the next match. Without a room it is the menu. */
static void play_again(void) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);
    const int slot = rac4_front_own_slot(rac4_mp_client(), 0);

    rac4_front_results_seen();

    if (s != 0 && slot >= 0 && GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, slot)) != SLOT_READY) {
        toggle_ready();
    }
}

/* Cancel the request that owns the wait box. */
static void cancel(void) {
    g_drive.quick = 0;
    g_drive.notice.id = 0;

    if (g_drive.looking) {
        g_drive.looking = 0;
    } else if (g_drive.entering || rac4_mp_match_phase() != MATCH_NONE) {
        g_drive.entering = 0;
        rac4_mp_match_leave();
        rac4_coop_room_leave();
    } else if (rac4_mp_client() == NULL || rac4_mp_client()->phase != MP_READY
               || openrac_server_locked() != OPENRAC_LOCK_OPEN) {
        go_offline();
    }
}

/* "host:port CODE": to the server, then into the room. */
static void follow(const char* where) {
    char address[262];
    const char* code = strchr(where, ' ');
    const size_t length = code != NULL ? (size_t)(code - where) : strlen(where);

    if (length == 0 || length >= sizeof address) {
        tell("JOIN GAME", "This game is no longer open.");
        return;
    }

    memcpy(address, where, length);
    address[length] = 0;
    snprintf(g_drive.follow, sizeof g_drive.follow, "%.6s", code != NULL ? code + 1 : "");

    /* Even a matching address needs a new login after disconnect. */
    if (!rac4_front_connected() || strcmp(address, g_drive.address) != 0) {
        connect_to(address);
    }
}

static int people_command(const openrac_front_command* command) {
    const struct mp_client* c = rac4_mp_client();
    char here[270] = "", where[270];

    if (c != NULL && c->room.in) {
        snprintf(here, sizeof here, "%s %s", g_drive.address, c->room.code);
    }

    switch (openrac_front_people_command(command, here, where)) {
        case OPENRAC_FRONT_PEOPLE_NOT_MINE:
            return 0;
        case OPENRAC_FRONT_PEOPLE_REFUSED:
            tell("FRIENDS", "Try again in a moment.");
            break;
        case OPENRAC_FRONT_PEOPLE_BAD_CLAN_NAME:
            tell(
                "CREATE CLAN", "Use 1 to 16 letters, numbers, spaces, - and _ in the clan's name."
            );
            break;
        case OPENRAC_FRONT_PEOPLE_FOLLOW:
            follow(where);
            break;
        default:
            break;
    }

    return 1;
}

/* Handles choices on a server row and returns whether this was one. */
static int server_command(const openrac_front_command* command) {
    char address[262], host[254];

    const int added = rac4_front_server_address(command->key, address);

    switch (command->kind) {
        case OPENRAC_FRONT_DO_CONNECT: /* selected row */

            /* A saved address may itself name a hub. */
            if (added) {
                open_address(address);
            } else if (address[0] != 0) {
                /* A listed game server can take a game login directly. */
                connect_to(address);
            }

            return 1;
        case OPENRAC_FRONT_DO_ADD_SERVER: /* new address */
            open_address(command->text);
            return 1;
        case OPENRAC_FRONT_DO_REMOVE_SERVER:
            rac4_front_remove_server(command->key);
            return 1;
        case OPENRAC_FRONT_DO_FAVOURITE: {
            const openrac_social_profile* profile = openrac_social_read();

            /* Stars belong to the launcher's account. */
            if (profile == NULL || profile->key[0] == 0) {
                tell("FAVOURITES", "Make a profile to save favourites.");
            } else if (!(command->value ? openrac_social_favourite(address)
                                        : openrac_social_unfavourite(address))) {
                tell("FAVOURITES", "Could not save your favourites. Try again.");
            }

            return 1;
        }
        case OPENRAC_FRONT_DO_SHOW_RULES: {
            const int port = rac4_front_split(address, host);

            if (port != 0) {
                mp_rules_review(host, port);
            }
            return 1;
        }
        case OPENRAC_FRONT_DO_ANSWER_RULES:
            mp_rules_answer((uint32_t)command->id, command->value);
            return 1;
        default:
            return 0;
    }
}

static int room_command(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_READY:
            if (rac4_mp_match_played(0)) {
                play_again();
            } else {
                toggle_ready();
            }

            return 1;
        case OPENRAC_FRONT_DO_START:
            rac4_mp_match_start();
            return 1;
        case OPENRAC_FRONT_DO_LEAVE_GAME:
            rac4_front_results_seen();
            rac4_mp_match_leave();
            g_drive.listed = 0;
            return 1;
        case OPENRAC_FRONT_DO_TEAM:
            change(command->id, command->value, -1, -1);
            return 1;
        case OPENRAC_FRONT_DO_SKIN:
            change(command->id, -1, command->value, -1);
            return 1;
        default:
            return 0;
    }
}

/* An invitation of another player here comes before the launcher's. */
static int answer_player(const openrac_front_command* command) {
    int count;
    const openrac_server_invitation* list = openrac_server_invitations(&count);

    if (command->kind != OPENRAC_FRONT_DO_ANSWER_INVITE) {
        return 0;
    }

    for (int n = 0; n < count; n++) {
        if (rac4_front_invitation_id(list[n].id) == (uint32_t)command->id) {
            rac4_front_answer_invitation(list[n].id, command->value);
            return 1;
        }
    }

    return 0;
}

/* The answer to a message on show: `accept` and what was typed. */
/* A resume notice covers any notice that was up when the link dropped. */
static void answer_notice(int accept, const char* text) {
    const struct mp_client* c = rac4_mp_client();
    const uint32_t id = g_drive.notice.id;

    /* Leaving during reconnect gives up the seat and ends the login attempt. */
    if (c != NULL && c->resume.until) {
        cancel();
        go_offline();
    } else if (g_drive.notice.kind == OPENRAC_FRONT_NOTICE_BUSY) {
        cancel();
    } else if (id != 0 && id == g_drive.password) {
        g_drive.notice.id = 0;

        if (!accept) {
            cancel();
        } else {
            openrac_server_unlock(text);
        }
    } else if (id != 0 && id == g_drive.message) {
        const openrac_server_notice* first = openrac_server_first_notice();

        g_drive.notice.id = 0;

        if (first != NULL && first->id == g_drive.message_of) {
            if (accept && first->action[0] != 0) {
                openrac_server_action(first->action, 0, NULL);
            }

            openrac_server_drop_notice(first->id);
        }
    } else {
        g_drive.notice.id = 0;
    }
}

/* Apply a command from the last picture of the menu. */
void rac4_front_command(const openrac_front_command* command) {
    if (command->kind == OPENRAC_FRONT_DO_ADMIN) {
        g_drive.asked = 1;
    }

    openrac_ladder_command(command);

    if (server_command(command) || rac4_front_coop_command(command) || room_command(command)
        || rac4_front_person_command(command) || answer_player(command) || people_command(command)
        || openrac_front_settings_command(command)) {
        return;
    }

    switch (command->kind) {
        case OPENRAC_FRONT_DO_ACCOUNT:
            mp_account_command(command);
            break;
        case OPENRAC_FRONT_DO_LEAVE_ONLINE:
            leave_online();
            break;
        case OPENRAC_FRONT_DO_OPENED:
        case OPENRAC_FRONT_DO_REFRESH:
            if (command->id == OPENRAC_FRONT_SERVERS) {
                rac4_front_ask_servers();
            } else if (command->id == OPENRAC_FRONT_FIND || command->id == OPENRAC_FRONT_COOP) {
                g_drive.listed = g_drive.listed != 0 ? 1 : 0;
            } else if (command->id == OPENRAC_FRONT_FRIENDS) {
                openrac_server_ask_peers();
            }
            break;
        case OPENRAC_FRONT_DO_QUICK_MATCH:
            /* Only a live lobby can answer the search. */
            if (rac4_front_connected()) {
                g_drive.quick = openrac_net_ms();
                g_drive.listed = 1;
            }

            break;
        case OPENRAC_FRONT_DO_CANCEL:
            cancel();
            break;
        case OPENRAC_FRONT_DO_FILTER:
            rac4_front_filter(command->id, command->value);
            break;
        case OPENRAC_FRONT_DO_JOIN_GAME:
            join_listed(command->key, command->text);
            break;
        case OPENRAC_FRONT_DO_CREATE_STEP:
            rac4_front_create_step(command->id, command->value);
            break;
        case OPENRAC_FRONT_DO_CREATE_TEXT:
            rac4_front_create_text(command->id, command->text);
            break;
        case OPENRAC_FRONT_DO_CREATE_GAME:
            create_game();
            break;
        case OPENRAC_FRONT_DO_SHOW_MAP:
            rac4_front_show_game(command->key);
            break;
        case OPENRAC_FRONT_DO_SAY:
            if (openrac_online.send != NULL) {
                openrac_online.send(command->id, -1, command->text);
            }
            break;
        case OPENRAC_FRONT_DO_ROOM:
            mp_room_join(command->id);
            break;
        case OPENRAC_FRONT_DO_TALK:
            openrac_online.voice.push = command->value != 0;
            break;
        case OPENRAC_FRONT_DO_SERVER:
            openrac_server_action(command->name, command->value, command->text);
            break;
        case OPENRAC_FRONT_DO_SAY_QUICK:
            if (openrac_online.send != NULL) {
                openrac_online.send(0, command->id, NULL);
            }
            break;
        case OPENRAC_FRONT_DO_ANSWER_NOTICE:
            answer_notice(command->value != 0, command->text);
            break;
        default:
            break;
    }
}
