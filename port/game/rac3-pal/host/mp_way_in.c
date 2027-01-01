/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Drives the disc's profile list while the player uses the online profile box. */
#include "mp_way_in.h"

#include "../../common/lib/mp_account.h"
#include "mp_menus.h"
#include "mp_net_internal.h"
#include "openrac/player_login.h"

/* The PROFILES screen: its id, the part that takes a choice, and its fields (seen in game code:
 * mp_profiles_screen_input). */
#define SCREEN_PROFILES 0
#define PART_LIST 3
#define SCREEN_ROW 0x290u
#define PROFILES_DISCONNECTING 0x2BAu
#define PROFILES_SIGNING_IN 0x2BBu
#define PROFILES_BUSY 0x338u
#define EVENT_BACK 5
#define EVENT_LOGIN 6

/* City Select starts with a waiting row (seen in game code: mp_city_select_open,
 * mp_city_select_refresh and mp_city_select_input). */
#define CITIES_REVISION 0x2B0u
#define CITIES_COUNT 0x2B4u

/* ONLINE or LOCAL PLAY, where every way out of online play ends. */
#define SCREEN_KIND_OF_PLAY 0x18

/* Only six rows have widgets (seen in game code: mp_profiles_screen_refresh). */
#define RECORDS 6
#define RECORD_BYTES 0x1F0u
#define RECORD_NAME 0x1Du
#define RECORD_NAME_BYTES 0x20
#define RECORD_PASSWORD 0x3Du
#define RECORD_PASSWORD_BYTES 0x13
#define RECORD_KEEPS_PASSWORD 0x50u
#define RECORD_USED 0xECu

/* Login may take many nested frames. Only idle updates after its return count as failure. */
#define FAILED_FRAMES 60

/* The game thread owns a visit from the first draw or update to the next menu. */
static struct {
    int visiting;  /* The list has opened. */
    int covers;    /* The front end owns this visit. */
    int checking;  /* This update began on the list. */
    int idle;      /* The card check let the last empty event reach the list. */
    int logged_in; /* LOGIN was sent. */
    int rests;     /* Idle updates since LOGIN. */
    int leaving;   /* BACK is due. */
    int arrived;   /* The online menu opened. */
    int again;     /* The profile changed. */
    int agrees;    /* BACK is asking for confirmation. */
} way;

int rac3_way_in_scripted(void) {
    const char* profile = openrac_env_string("OPENRAC_RAC3_PROFILE");

    return profile != NULL && *profile != 0;
}

/* Returns the address of visible row n, counted from zero. */
static gaddr record_at(int n) {
    return NET_PROFILES + RECORD_BYTES * (gaddr)n;
}

/* Returns the first record in use, -1 for none. */
static int first_record(void) {
    /* The first active slot supplies the character and camera. */
    for (int n = 0; n < RECORDS; n++) {
        if (GREF(uint8_t, record_at(n) + RECORD_USED) != 0) {
            return n;
        }
    }

    return -1;
}

void rac3_way_in_make_record(void) {
    /* Local play keeps its own records, including the empty list. */
    if (GREF(int32_t, NET_LOCAL_PLAY) != 0 || first_record() >= 0) {
        return;
    }

    const char* wanted = openrac_env_string("OPENRAC_RAC3_PROFILE");
    char name[RECORD_NAME_BYTES], password[RECORD_PASSWORD_BYTES] = "openrac";

    if (wanted == NULL || *wanted == 0) {
        wanted = openrac_env_string("OPENRAC_PLAYER_NAME");
    }

    snprintf(name, sizeof name, "%s", wanted != NULL && *wanted != 0 ? wanted : "Player");

    char* colon = strchr(name, ':');

    /* A script's NAME:PASSWORD. */
    if (colon != NULL) {
        *colon = 0;
        snprintf(password, sizeof password, "%s", colon + 1);
    }

    const gaddr record = record_at(0);

    put_text((uint8_t*)G(record + RECORD_NAME), name, RECORD_NAME_BYTES);
    put_text((uint8_t*)G(record + RECORD_PASSWORD), password, RECORD_PASSWORD_BYTES);
    GREF(uint8_t, record + RECORD_KEEPS_PASSWORD) = 1;
    GREF(uint8_t, record + RECORD_USED) = 1;

    static int told;

    /* The game clears the table in every frame while the card holds no save. */
    if (!told) {
        told = 1;
        rac3_mp_log("[info] rac3: online: created a local profile\n");
    }
}

/* Starts a visit to the screen. */
static void enter(void) {
    way.covers = GREF(int32_t, NET_LOCAL_PLAY) == 0 && !rac3_way_in_scripted();
    way.visiting = 1;
    way.idle = way.logged_in = way.rests = way.agrees = 0;

    /* A logout ends here: only a change of profile goes back in. */
    way.leaving = way.arrived && !way.again;
    way.arrived = way.again = 0;

    if (way.covers && !way.leaving) {
        mp_account_begin();
    }
}

/* Logs in with the first record. */
static int log_in(gaddr screen) {
    rac3_way_in_make_record();
    GREF(int32_t, screen + SCREEN_ROW) = first_record() + 1;
    way.logged_in = 1;
    way.rests = 0;

    return EVENT_LOGIN;
}

/* An idle return from state 3 means the card and its dialogs let input through
 * (seen in game code: mp_profiles_screen_input). */
void rac3_way_in_updated(int used) {
    way.idle = way.checking && !used && GREF(int32_t, PROFILES_SUBSTATE) == PART_LIST;
    way.agrees = 0;
}

int rac3_way_in_event(gaddr screen, int event) {
    /* Some visits update before the first draw. */
    if (!way.visiting) {
        enter();
    }

    /* State 2 can start the list without running its input (seen in game code:
     * mp_profiles_screen_step). */
    way.checking = GREF(int32_t, PROFILES_SUBSTATE) == PART_LIST;

    /* A local player chooses a disc profile in the usual way. */
    if (!way.covers && (!rac3_way_in_scripted() || GREF(int32_t, NET_LOCAL_PLAY) != 0)) {
        return event;
    }

    /* The list can open before Medius starts pumping the launcher's replies. */
    if (way.covers && !way.leaving && !way.logged_in) {
        openrac_player_pump();
        mp_account_tick(mp_net_host_ms());
    }

    /* The screen's own work goes on, or its next screen is about to open. */
    if (!way.idle || !way.checking || lobby.login_waiting
        || GREF(int32_t, screen + PROFILES_BUSY) != 0
        || GREF(uint8_t, screen + PROFILES_SIGNING_IN) != 0
        || GREF(uint8_t, screen + PROFILES_DISCONNECTING) != 0
        || GREF(int32_t, GREF(gaddr, SCREEN_MANAGER) + MGR_REQUESTS) != MGR_NO_REQUEST) {
        way.rests = 0;
        return way.covers ? 0 : event;
    }

    /* A script logs in once per run, leaving later events to the script. */
    if (!way.covers) {
        static int done;

        /* The script may have sent an event of its own. */
        if (!done && !event) {
            done = 1;
            return log_in(screen);
        }

        return event;
    }

    /* A login that led nowhere told the player why. */
    if (way.logged_in && ++way.rests > FAILED_FRAMES) {
        way.leaving = 1;
    }

    /* Back belongs to the choice before login, never to a login in progress. */
    if (way.leaving || (!way.logged_in && mp_account_cancelled())) {
        way.agrees = 1;
        return EVENT_BACK;
    }

    /* One login per visit, once the player has chosen. */
    if (way.logged_in || mp_account_waiting()) {
        return 0;
    }

    return log_in(screen);
}

int rac3_way_in_covers(void) {
    gaddr object = 0;
    const int screen = rac3_mp_ui_screen(&object);

    /* The list can be drawn before its first update. */
    if (screen == SCREEN_PROFILES && !way.visiting) {
        enter();
    }

    /* A disconnect may skip the list altogether. Keep a pending change of profile. */
    if (screen == SCREEN_KIND_OF_PLAY) {
        way.arrived = way.visiting = 0;
        return way.again;
    }

    return way.covers && way.visiting
           && (screen == SCREEN_PROFILES || screen == SCREEN_LICENCE || screen == SCREEN_NEWS);
}

int rac3_way_in_press(int screen, gaddr object) {
    /* Press ONLINE once after logout (seen in game code: mp_main_menu_input). */
    if (screen == SCREEN_KIND_OF_PLAY && way.again) {
        way.again = way.arrived = way.visiting = 0;
        GREF(int32_t, object + SCREEN_ROW) = 0;
        return GAME_CROSS;
    }

    if (way.covers && way.visiting) {
        /* First login waits inside PROFILES for a city (seen in game code:
         * mp_profiles_screen_input). Accept the selection when the waiting row is gone. */
        if (screen == SCREEN_CITIES && way.logged_in && GREF(int32_t, object + SCREEN_ROW) == 1
            && GREF(int32_t, object + CITIES_REVISION) != -1
            && GREF(int32_t, object + CITIES_COUNT) > 0) {
            return GAME_CROSS;
        }

        /* The server's own rules have their own box. The disc licence takes Square
         * (seen in game code: mp_license_input). */
        if (screen == SCREEN_LICENCE) {
            return LICENCE_ACCEPT;
        }

        /* The news takes Cross (seen in game code: mp_announcements_screen_input). */
        if (screen == SCREEN_NEWS) {
            return GAME_CROSS;
        }
    }

    return 0;
}

void rac3_way_in_arrived(void) {
    way.visiting = 0;
    way.arrived = 1;
}

void rac3_way_in_again(void) {
    way.again = 1;
}

int rac3_way_in_question(void) {
    /* BACK on PROFILES and Back on the hub ask different questions
     * (seen in game code: mp_profiles_screen_input and mp_online_input). */
    if (way.agrees) {
        return 0xF5F;
    }

    return way.again ? 0xF64 : 0;
}
