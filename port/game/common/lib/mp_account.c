/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Reads the profile's state from the launcher and sends it the player's steps. A step runs beside
 * the game: the state's serial grows when it ends (launcher/core/src/player/desk.rs). */
#include "mp_account.h"

#include <stdio.h>
#include <string.h>

#include "openrac/host_env.h"
#include "openrac/player_login.h"

/* How often the launcher is asked: while something goes on, and otherwise. */
#define BUSY_MS 100
#define CALM_MS 3000
/* Give a locked key store ten seconds before offering guest play. */
#define OPENING_MS 10000
/* Let the player leave a long registration without repeating a submitted change. */
#define STEP_MS 15000

/* How far the way into online play is. */
enum {
    ENTRY_FREE,
    ENTRY_WAITS,
    ENTRY_CANCELLED
};

static struct {
    openrac_front_account view;
    unsigned generation; /* A new visit or command retires the previous read. */
    int reading;         /* Only one poll at a time. */
    int sending;         /* A submitted step survives a change of screen. */
    int choosing_guest;  /* Wait for the launcher to accept guest play. */
    int64_t next;
    int entry;
    int guest;        /* the player chose to be one */
    int wanted;       /* Retry code reads until the launcher releases the profile. */
    int unseen;       /* A new code has not been acknowledged yet. */
    int confirming;   /* The launcher still needs the acknowledgement. */
    int64_t deadline; /* End of the first wait for the key store. */
    int64_t step_deadline;
    int delayed;        /* Back can leave a submitted step or a code read running. */
    int slow;           /* Guest play is available despite a stalled key store. */
    int heard;          /* The launcher answered during this visit. */
    int alone;          /* The game chose guest play without the launcher, until it ends. */
    char pending[1100]; /* A single encoded command waiting for refresh. */
    int chosen;         /* they made or brought back a profile, and look at it now */
    int asked;          /* the last step, 0 for none, else its id and one more */
    uint32_t was;       /* the launcher's serial before it */
    uint32_t ended;     /* the steps that ended, of which the launcher may never have heard */
    char result[16];
    enum mp_account_need need;
} account;

/* The worker owns the answer until the game pumps it. */
typedef struct {
    unsigned generation;                  /* The visit and command that requested this read. */
    int64_t now;                          /* Time of the poll in milliseconds. */
    char command[sizeof account.pending]; /* The worker owns a copy, including any typed text. */
    char answer[512];                     /* The launcher's state or a recovery code in hex. */
    int accepted;                         /* An acknowledgement can have an empty payload. */
} AccountRequest;

/* Overwrites the entire buffer, including any bytes past the terminator. */
static void wipe(volatile char* bytes, size_t size) {
    /* Keep these writes even after the last use. */
    for (size_t n = 0; n < size; n++) {
        bytes[n] = 0;
    }
}

/* Retires the displayed code and ignores a read still on its way. */
static void hide_code(void) {
    account.wanted = 0;
    wipe(account.view.code, sizeof account.view.code);
}

/* Prevents an earlier poll from completing a new command or releasing a new login. */
static void retire_read(void) {
    ++account.generation;
    account.reading = 0;
    account.choosing_guest = 0;
    account.next = 0;
}

/* Exchanges one request on the pipe worker without touching the live account. */
static void run_account(void* record) {
    AccountRequest* request = record;

    request->accepted =
        openrac_player_social(request->command, request->answer, sizeof request->answer);
    wipe(request->command, sizeof request->command);
}

/* Posts a copied request. A full queue leaves the original due for another try. */
static int ask_account(const char* command, int64_t now, void (*finish)(void*)) {
    AccountRequest request = {.generation = account.generation, .now = now};

    snprintf(request.command, sizeof request.command, "%s", command);

    /* A one-way acknowledgement must not release a step awaiting its reply. */
    if (finish) {
        account.reading = 1;
    }

    const int posted = openrac_player_post(run_account, finish, &request, sizeof request);

    wipe(request.command, sizeof request.command);

    /* An unavailable worker must not leave the poll marked as running. */
    if (!posted && finish) {
        account.reading = 0;
    }

    return posted;
}

/* Reads the hex of a text; "0" is an empty one. */
static void read_hex(char* out, size_t size, const char* hex) {
    size_t n = 0;

    for (unsigned byte; n + 1 < size && sscanf(hex, "%2x", &byte) == 1 && hex[1] != 0; hex += 2) {
        out[n++] = (char)byte;
    }

    out[n] = 0;
}

/* Writes `text` in hex behind a space. */
static void add_hex(char* command, size_t size, const char* text) {
    size_t used = strlen(command);

    used += (size_t)snprintf(command + used, size - used, text[0] ? " " : " 0");

    for (; *text != 0 && used + 3 < size; text++) {
        used += (size_t)snprintf(command + used, size - used, "%02x", (unsigned char)*text);
    }
}

static int phase_of(const char* word) {
    static const char* const WORDS[] = {"", "opening", "empty", "locked", "unnamed", "ready"};

    for (int n = OPENRAC_FRONT_ACCOUNT_OPENING; n <= OPENRAC_FRONT_ACCOUNT_READY; n++) {
        if (strcmp(word, WORDS[n]) == 0) {
            return n;
        }
    }

    return OPENRAC_FRONT_ACCOUNT_NONE;
}

/* Reads the launcher's answer. Returns 0 for one that is not a state. */
static int read_state(const char* answer, openrac_front_account* view) {
    char phase[12], result[16], name[80], tag[24], site[160], network[12];
    int busy, coded, others;
    unsigned step;

    if (sscanf(
            answer,
            "%11s %d %u %15s %79s %23s %d %d %159s %11s",
            phase,
            &busy,
            &step,
            result,
            name,
            tag,
            &coded,
            &others,
            site,
            network
        )
        != 10) {
        return 0;
    }

    const int parsed = phase_of(phase);

    /* An unknown phase is no evidence that the launcher is absent. */
    if (parsed == OPENRAC_FRONT_ACCOUNT_NONE) {
        return 0;
    }

    view->phase = parsed;
    view->busy = busy;
    view->step = step;
    snprintf(view->result, sizeof view->result, "%s", result);
    read_hex(view->name, sizeof view->name, name);
    read_hex(view->tag, sizeof view->tag, tag);
    view->coded = coded;
    view->others = others;
    read_hex(view->site, sizeof view->site, site);
    view->network = strcmp(network, "near") == 0 ? 1 : strcmp(network, "far") == 0 ? 2 : 0;

    return 1;
}

/* Keeps one command across the initial refresh. */
static void queue_step(int id, const char* first, const char* second) {
    static const char* const STEPS[] = {
        "create",
        "adopt",
        "restore",
        "unlock",
        "rename",
        "website",
        "approve",
        "decline",
        "others",
        "leave",
        "delete",
    };
    char* command = account.pending;

    snprintf(command, sizeof account.pending, "account %s", STEPS[id]);

    if (first != NULL) {
        add_hex(command, sizeof account.pending, first);
    }
    if (second != NULL) {
        add_hex(command, sizeof account.pending, second);
    }
}

/* Publishes a complete recovery code for the current visit. */
static void code_ready(void* record) {
    AccountRequest* request = record;

    /* A later visit may belong to another profile. */
    if (request->generation != account.generation) {
        wipe(request->answer, sizeof request->answer);
        return;
    }

    account.reading = 0;
    const char* answer = request->answer;

    /* Retry on the next busy tick. */
    if (account.wanted && request->accepted && *answer) {
        /* A short pipe reply must never stand in for the player's only copy. */
        const size_t length = sizeof "XXXX-XXXX-XXXX-XXXX" - 1;

        /* The launcher sends two hex digits per byte. */
        if (strlen(answer) == 2 * length
            && strspn(answer, "0123456789abcdefABCDEF") == 2 * length) {
            read_hex(account.view.code, sizeof account.view.code, answer);
            account.wanted = strlen(account.view.code) != length;

            /* An embedded zero also leaves the code incomplete. */
            if (account.wanted) {
                wipe(account.view.code, sizeof account.view.code);
            }
        }
    }

    wipe(request->answer, sizeof request->answer);
}

/* Takes the end of the step the player asked for: `result` is the launcher's word for it. */
static void end_step(const char* result) {
    const int id = account.asked - 1;
    const int done = strcmp(result, "ok") == 0;

    wipe(account.pending, sizeof account.pending);
    account.asked = 0;
    account.step_deadline = 0;
    account.ended++;
    snprintf(account.result, sizeof account.result, "%s", result);

    if (!done) {
        return;
    }

    switch (id) {
        case OPENRAC_FRONT_PROFILE_CREATE:
        case OPENRAC_FRONT_PROFILE_ADOPT:
        case OPENRAC_FRONT_PROFILE_RESTORE:
        case OPENRAC_FRONT_PROFILE_UNLOCK:
            hide_code();
            account.guest = 0;
            account.chosen = 1;
            /* Only a newly issued code must be seen before play. */
            account.unseen =
                account.view.coded
                && (id == OPENRAC_FRONT_PROFILE_CREATE || id == OPENRAC_FRONT_PROFILE_ADOPT);
            account.wanted = account.unseen;
            break;
        case OPENRAC_FRONT_PROFILE_RENAME:
        case OPENRAC_FRONT_PROFILE_LEAVE:
        case OPENRAC_FRONT_PROFILE_DELETE:
            account.need = MP_ACCOUNT_LOG_IN_AGAIN;
            break;
        default:
            break;
    }
}

/* Takes the acknowledgement before polling for the step's result. */
static void step_ready(void* record) {
    const AccountRequest* request = record;

    account.reading = account.sending = 0;
    account.next = 0;

    /* A lost answer gives no permission to repeat a mutation. Only an explicit busy retries. */
    if (!request->accepted) {
        end_step("failed");
    } else if (strcmp(request->answer, "busy") != 0) {
        wipe(account.pending, sizeof account.pending);
    }
}

/* Takes the serial only when the desk is free. A refresh has its own serial. */
static void submit(void) {
    /* A queued step must not count the refresh as its own completion. */
    if (account.view.busy || !account.pending[0]) {
        return;
    }

    account.was = account.view.step;
    account.sending = 1;

    /* A full queue did not send anything. Keep the command until the next idle state. */
    if (!ask_account(account.pending, 0, step_ready)) {
        account.sending = 0;
    }
}

/* Keeps the code across changes of stage and recovers an interrupted first display. */
static void follow_code(void) {
    /* A different profile cannot inherit this code. */
    if (account.view.phase != OPENRAC_FRONT_ACCOUNT_READY || !account.view.coded) {
        hide_code();
        account.unseen = account.confirming = 0;
        return;
    }

    /* The launcher keeps a reminder across restarts. */
    if (account.view.coded == OPENRAC_FRONT_CODE_UNSEEN) {
        /* DONE can precede the release of the profile lock. */
        if (account.confirming) {
            /* A failed acknowledgement is retried while the reminder is present. */
            ask_account("account seen", 0, NULL);
        } else {
            account.unseen = 1;
            account.wanted = !account.view.code[0];
        }
    } else {
        account.confirming = 0;
    }

    /* A friends update can hold the profile after the step has already finished. */
    if (account.wanted && !account.reading) {
        ask_account("account code", 0, code_ready);
    }
}

/* Allows guest play after a slow open, without changing the stored profile. */
static void follow_entry(int64_t now) {
    const int phase = account.view.phase;

    /* A timeout is a choice, never automatic consent to play as a guest. */
    if (phase == OPENRAC_FRONT_ACCOUNT_OPENING && !account.deadline) {
        account.deadline = now + OPENING_MS;
    }

    account.slow = phase == OPENRAC_FRONT_ACCOUNT_OPENING && now >= account.deadline;

    /* A missing launcher cannot finish a pending choice. */
    if (account.entry == ENTRY_WAITS && !account.asked
        && (phase == OPENRAC_FRONT_ACCOUNT_NONE
            || (phase == OPENRAC_FRONT_ACCOUNT_READY && !account.chosen && !account.unseen))) {
        account.entry = ENTRY_FREE;
    }
}

/* Allows Back after a long wait without discarding a submitted step or its first code. */
static void follow_delay(int64_t now) {
    /* A delayed first code must still be shown the next time the profile opens. */
    if (!account.asked && !(account.unseen && account.wanted)) {
        account.step_deadline = 0;
    } else if (!account.step_deadline) {
        account.step_deadline = now + STEP_MS;
    }

    account.delayed = account.step_deadline && now >= account.step_deadline;
}

/* Applies the launcher's state on the game thread before deciding whether login may proceed. */
static void state_ready(void* record) {
    const AccountRequest* request = record;
    const int64_t now = request->now;

    /* A stale serial must not acknowledge a later step. */
    if (request->generation != account.generation) {
        return;
    }

    account.reading = 0;
    account.heard |= request->accepted;

    /* A lost or incomplete reply cannot dismiss the box or complete a pending change. */
    if (!request->accepted || !read_state(request->answer, &account.view)) {
        follow_delay(now);
        account.next = now + BUSY_MS;
        return;
    }

    /* Drop an unsent command. A submitted one may still succeed, so keep following its serial. */
    if (account.pending[0] && account.step_deadline && now >= account.step_deadline) {
        end_step("timeout");
    } else if (account.pending[0]) {
        submit();
    } else if (account.asked && !account.view.busy && account.view.step != account.was) {
        end_step(account.view.result);
    }

    follow_code();
    follow_delay(now);
    follow_entry(now);

    const int goes_on = account.asked || account.view.busy || account.wanted || account.confirming
                        || account.view.phase == OPENRAC_FRONT_ACCOUNT_OPENING;

    account.next = now + (goes_on ? BUSY_MS : CALM_MS);
}

void mp_account_tick(int64_t now) {
    /* A silent launcher holds each read for seconds, so the wait is counted here as well. */
    if (account.view.phase == OPENRAC_FRONT_ACCOUNT_OPENING) {
        follow_entry(now);
    }

    /* Keep drawing while the worker waits for the launcher. */
    if (account.reading || now < account.next) {
        return;
    }

    /* Only a game without the launcher can skip the first reply. */
    if (account.alone || !openrac_env_string("OPENRAC_SIGNER")) {
        account.view = (openrac_front_account){0};
        follow_entry(now);
        account.next = now + CALM_MS;
        return;
    }

    ask_account("account state", now, state_ready);
}

void mp_account_begin(void) {
    /* A new visit can discard a poll, but must still collect an outstanding mutation once. */
    if (!account.sending) {
        retire_read();
    }

    /* Only an unconfirmed first display may return with the player. */
    if (!account.unseen) {
        hide_code();
    }

    account.entry = account.guest && !account.unseen && !account.asked ? ENTRY_FREE : ENTRY_WAITS;
    /* Hide the previous visit's choice until the first poll returns. */
    account.view.phase = OPENRAC_FRONT_ACCOUNT_OPENING;
    account.deadline = account.slow = account.heard = 0;
    account.chosen = 0;
    account.need = MP_ACCOUNT_STAY;
}

int mp_account_waiting(void) {
    return account.entry == ENTRY_WAITS;
}

int mp_account_cancelled(void) {
    return account.entry == ENTRY_CANCELLED;
}

const char* mp_account_login_name(const char* fallback) {
    return !account.guest && account.view.phase == OPENRAC_FRONT_ACCOUNT_READY
                   && account.view.name[0]
               ? account.view.name
               : fallback;
}

void mp_account_fill(openrac_front_account* out) {
    *out = account.view;
    out->busy = account.asked != 0 || account.delayed || account.choosing_guest;
    out->step = account.ended;
    snprintf(out->result, sizeof out->result, "%s", account.delayed ? "slow" : account.result);
    out->ask = account.entry == ENTRY_WAITS
               && (account.view.phase > OPENRAC_FRONT_ACCOUNT_OPENING || account.slow);

    /* A stage change can remove the popup while the launcher works. */
    if (account.unseen && !account.asked && (out->ask || !account.delayed)) {
        out->coded = OPENRAC_FRONT_CODE_UNSEEN;
    } else if (account.confirming || out->coded == OPENRAC_FRONT_CODE_UNSEEN) {
        out->coded = 1;
    }
}

/* Releases this visit only after the launcher has pinned guest play for the game. */
static void guest_ready(void* record) {
    const AccountRequest* request = record;

    /* Back can retire this visit while the reply travels. */
    if (request->generation != account.generation) {
        return;
    }

    account.reading = account.choosing_guest = 0;

    /* A refusal leaves the choice open. */
    if (request->accepted && account.entry == ENTRY_WAITS) {
        /* A launcher that starts again would not remember the choice. */
        openrac_player_guest();
        account.guest = 1;
        account.entry = ENTRY_FREE;
    }
}

void mp_account_command(const openrac_front_command* command) {
    const int id = command->id;
    const char* first = NULL;
    const char* second = NULL;

    switch (id) {
        case OPENRAC_FRONT_PROFILE_SHOW_CODE:
            account.wanted = account.view.coded && !account.view.code[0];
            account.next = 0;
            return;
        case OPENRAC_FRONT_PROFILE_HIDE_CODE:
            /* Closing a reminder cannot discard an unconfirmed first code. */
            if (!account.unseen) {
                hide_code();
            }

            return;
        case OPENRAC_FRONT_PROFILE_PLAY:
            /* A hidden or loading code is still the player's only way back. */
            if (account.asked || account.choosing_guest
                || (account.unseen && !account.view.code[0])) {
                return;
            }

            /* The signer must stay a guest even if the key store wakes up later. */
            if (account.slow) {
                retire_read();

                /* Nobody is there to accept the choice: the game keeps it by itself. */
                if (!account.heard) {
                    openrac_player_guest();
                    account.alone = account.guest = 1;
                    account.entry = ENTRY_FREE;
                    return;
                }

                account.choosing_guest = 1;

                /* A full queue leaves the choice available. */
                if (!ask_account("account guest", 0, guest_ready)) {
                    account.choosing_guest = 0;
                }

                return;
            }

            /* The launcher may still hold the profile, so acknowledge on the next tick. */
            if (account.unseen) {
                account.confirming = 1;
                account.unseen = 0;
                account.next = 0;
            }

            hide_code();
            account.guest = account.view.phase != OPENRAC_FRONT_ACCOUNT_READY;

            /* Made or brought back while the player was online as somebody else. */
            if (account.chosen && account.entry != ENTRY_WAITS) {
                account.need = MP_ACCOUNT_LOG_IN_AGAIN;
            }

            account.chosen = 0;
            account.entry = ENTRY_FREE;
            return;
        case OPENRAC_FRONT_PROFILE_CANCEL:
            /* Back after PLAY cannot cancel the login already in progress. */
            if (account.entry == ENTRY_WAITS
                && (account.delayed || (!account.asked && !account.unseen))) {
                account.entry = ENTRY_CANCELLED;
            }

            return;
        case OPENRAC_FRONT_PROFILE_CREATE:
        case OPENRAC_FRONT_PROFILE_RENAME:
            first = command->name;
            break;
        case OPENRAC_FRONT_PROFILE_ADOPT:
            first = command->name;
            second = command->text;
            break;
        case OPENRAC_FRONT_PROFILE_RESTORE:
        case OPENRAC_FRONT_PROFILE_UNLOCK:
        case OPENRAC_FRONT_PROFILE_WEBSITE:
            first = command->text;
            break;
        default:
            break;
    }

    if (id < 0 || id > OPENRAC_FRONT_PROFILE_DELETE || account.asked) {
        return;
    }

    retire_read();
    account.asked = id + 1;
    account.result[0] = 0;

    /* The website counts bytes, not the number of letters on screen. */
    if (id == OPENRAC_FRONT_PROFILE_ADOPT && strlen(second) > OPENRAC_FRONT_PASSWORD_BYTES) {
        end_step("length");
        return;
    }

    queue_step(id, first, second);
    submit();
}

enum mp_account_need mp_account_take_need(void) {
    const enum mp_account_need need = account.need;

    account.need = MP_ACCOUNT_STAY;

    return need;
}
