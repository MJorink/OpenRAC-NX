/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop.h. The game's tick is its first reading of the pads after a vertical blank: it waits
 * there until both players' pads for the tick are here (openrac/coop_step.h). The scheduler's
 * clock stands still while it waits and while a level loads, so the two games count the same
 * blanks however long either takes.
 *
 * The two programs meet at the start or at the main menu (coop_room.c). They agree on what a
 * player's own computer would say otherwise (the date, the language), and the port answers the
 * front end by itself, the same way in both, until the menu before the two-player levels is
 * there. At its first tick the second player gets a copy of what differs in the first one's
 * memory, which is much when one of them has played before; from there on the players' pads count. The checksums of the memory, gone through once in
 * SPREAD ticks, tell the first player's game when the other went another way; both then meet at
 * one tick, and the other gets a copy of what differs (openrac/coop_state.h). The way of it is
 * Deadlocked's co-op campaign online. */
#include "coop.h"

#include <rac5_version.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "coop_room.h"
#include "coop_start.h"
#include "look.h"
#include "openrac/coop_link.h"
#include "openrac/coop_link_party.h"
#include "openrac/coop_pipe.h"
#include "openrac/coop_state.h"
#include "openrac/coop_step.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "openrac/in_step.h"
#include "openrac/net_frame.h"
#include "openrac/sound_engine.h"
#include "threads.h"

/* The two players: the first hosts. */
#define PLAYERS 2
#define HOST 0
#define BOTH 3u
/* Ticks in which the memory's sums go round once, and the rounds kept to compare the other's
 * with. */
#define SPREAD 30
#define ROUNDS 16
/* A packet goes again so often while the game waits. */
#define AGAIN_MS 25
/* What a long message's receiver answers after. */
#define ANSWER_BYTES 24576u
#define ANSWER_MS 100
/* A wait that is felt: longer than a tick of a level. */
#define FELT_MS (1000 / RAC5_STEPS_A_SECOND + 1)
/* A wait so long that the window needs its blanks. */
#define STANDS_MS 100
/* The pause in a tick that runs ahead of the other. */
#define AHEAD_MS 2
/* Ticks between finding a game that went another way and the meeting that puts it right. */
#define MEET_AHEAD 40
/* The meetings after which two games that still part are taken to be unlike. */
#define MEETINGS_MOST 5
/* The delay before the line is known: 100 ms in a level. */
#define FIRST_DELAY 3
/* The report in the log, in ticks. */
#define REPORT_TICKS 600

/* The messages of COOP_CONTROL, by their first byte. */
enum {
    SAY_HELLO = 1, /* struct rac5_coop_hello */
    SAY_ANSWER,    /* u32 id, u32 have: a message of COOP_STATE is here up to there */
    SAY_SUMS, /* u32 run, u32 tick, u32 sums[SPREAD]: the memory's in the ticks from `tick` on */
    SAY_MEET, /* host: u32 run, u32 tick: at the first tick from there on */
    SAY_PART  /* host: the games cannot be brought together: each goes on by himself */
};

/* The messages of COOP_STATE, by their first word; the run is the second. */
enum {
    SEND_SUMS =
        1,    /* the second player at the meeting: u32 the sum of his sounds' handles, his pages' */
    SEND_COPY /* the host: u32 tick, u32 size of the sounds' handles, they, the copy */
};

/* The words before the page sums, and before the sounds' handles of the copy. */
#define SUMS_HEAD 3
#define COPY_HEAD 16

/* The most that the handles of the sounds take (openrac_sound_handles_save). */
#define HANDLES_MOST 4096

static struct {
    const struct coop_link* link; /* NULL: no such game */
    int own;
    int on;      /* the game for two has begun: its pads are both players' */
    int started; /* the players' pads count */
    int alone;   /* the other player is gone */
    int delay;
    uint32_t run;      /* one more at each meeting */
    uint64_t field;    /* the blank of the last tick */
    uint32_t meet;     /* a meeting at this tick, COOP_NO_END for none */
    uint32_t meetings; /* those that a difference asked for, since the last round alike */
    struct coop_step step;
    struct coop_pad now[COOP_SEATS];

    /* The memory's sums: this round's, and for the host each round's here and there: whichever
     * comes first waits for the other. */
    uint32_t sums[SPREAD];

    struct round {
        uint32_t from, sums[SPREAD];
    } rounds[PLAYERS][ROUNDS];

    unsigned long same, other;

    struct coop_pipe_out out;
    struct coop_pipe_in in;

    struct {
        uint32_t id, have;
        int64_t at;
    } told; /* the last answer about it */

    struct rac5_coop_hello hello; /* what this program says of itself */
    int known;                    /* the other's has come, and was answered */

    uint32_t next_id;
    uint32_t* theirs; /* the page sums the second player sent for the meeting */
    uint8_t* copy;    /* what the host sent for it */
    uint32_t copy_size;

    int64_t said; /* when a packet last went, the hello before all others */
    int64_t waited, waited_most;
    unsigned long waits, felt;
} s;

/* Kept from one game to the next: why the last one ended, and whether there was a card. */
static char ended[160];
static enum openrac_match_room_reason ended_by;
static int no_card;

int rac5_coop_on(void) {
    return s.on;
}

enum rac5_coop_phase rac5_coop_phase(void) {
    /* Not even a link. */
    if (s.link == NULL) {
        return RAC5_COOP_OFF;
    }

    /* Before the first tick. */
    if (!s.started) {
        return s.on ? RAC5_COOP_STARTING : RAC5_COOP_MEETING;
    }

    return s.alone ? RAC5_COOP_ALONE : RAC5_COOP_PLAYING;
}

const char* rac5_coop_ended(void) {
    return ended;
}

enum openrac_match_room_reason rac5_coop_ended_by(void) {
    return ended_by;
}

int rac5_coop_delay_ms(void) {
    return s.step.delay * 1000 / RAC5_STEPS_A_SECOND;
}

int rac5_coop_own(void) {
    return s.own;
}

static uint32_t word_of(const uint8_t* p) {
    uint32_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

/* --- What goes out --- */

static void say(const void* bytes, size_t size) {
    s.link->send(1 - s.own, COOP_CONTROL, bytes, size);
}

/* Sends `kind`, the run, `head` and `bytes` as one long message. */
static void send_long(uint32_t kind, uint32_t head, const void* bytes, size_t size) {
    uint8_t* all = malloc(12 + size);

    /* Out of memory: the meeting waits, and ends with the link. */
    if (all == NULL) {
        return;
    }

    memcpy(all, &kind, 4);
    memcpy(all + 4, &s.run, 4);
    memcpy(all + 8, &head, 4);
    memcpy(all + 12, bytes, size);
    coop_pipe_send(&s.out, ++s.next_id, all, 12 + size, openrac_net_ms());
}

static void send_pads(void) {
    uint8_t packet[COOP_INPUT_MOST];
    const size_t size = coop_step_write(&s.step, packet, sizeof packet);

    /* Nothing to say before this computer has a tick. */
    if (size > 0) {
        s.link->send(COOP_ALL, COOP_INPUT, packet, size);
    }

    s.said = openrac_net_ms();
}

/* --- What comes in --- */

/* The host's: both games meet some ticks from now. */
static void ask_to_meet(void) {
    uint8_t message[9] = {SAY_MEET};

    s.meet = s.step.tick + MEET_AHEAD;
    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &s.meet, 4);
    say(message, sizeof message);
}

/* The host's: player `player`'s sums of a round, compared once both are here. */
static void take_round(int player, uint32_t from, const uint32_t sums[SPREAD]) {
    const unsigned at = from / SPREAD % ROUNDS;
    struct round *here = &s.rounds[HOST][at], *there = &s.rounds[1 - HOST][at];
    unsigned apart = 0;

    s.rounds[player][at].from = from;
    memcpy(s.rounds[player][at].sums, sums, sizeof s.rounds[player][at].sums);

    /* The other half has not come yet. */
    if (here->from != from || there->from != from) {
        return;
    }

    /* Each tick of the round summed its own share. */
    for (unsigned k = 0; k < SPREAD; k++) {
        /* A share of the memory that is not the same in both. */
        if (here->sums[k] != there->sums[k]) {
            fprintf(stderr, "[warn] co-op: apart at tick %u, share %u\n", from + k, k);
            apart++;
        }
    }

    s.same += apart == 0;
    s.other += apart != 0;
    s.meetings = apart == 0 ? 0 : s.meetings;

    /* One meeting puts all of it right. */
    if (apart != 0 && s.meet == COOP_NO_END) {
        s.meetings++;
        ask_to_meet();
    }
}

/* From here on this computer plays by itself: the other's pad rests, and nobody waits for it. */
static void go_alone(enum openrac_match_room_reason reason, const char* why) {
    /* Once is enough. */
    if (s.alone) {
        return;
    }

    fprintf(stderr, "[info] co-op: alone from tick %u on: %s\n", s.step.tick, why);
    snprintf(ended, sizeof ended, "%s", why);
    ended_by = reason;
    s.alone = 1;
    s.meet = COOP_NO_END;
    coop_step_leave(&s.step, 1 - s.own, s.step.seat[1 - s.own].have);
}

static void take_control(const uint8_t* p, size_t size) {
    /* Each kind has its size; anything else is dropped. */
    if (size == sizeof(struct rac5_coop_hello) + 1 && p[0] == SAY_HELLO) {
        rac5_coop_take_hello(p + 1);
    } else if (size == 9 && p[0] == SAY_ANSWER) {
        coop_pipe_answered(&s.out, word_of(p + 1), word_of(p + 5), openrac_net_ms());
    } else if (size == 9 + 4 * SPREAD && p[0] == SAY_SUMS && word_of(p + 1) == s.run
               && s.own == HOST) {
        uint32_t sums[SPREAD];

        memcpy(sums, p + 9, sizeof sums);
        take_round(1 - HOST, word_of(p + 5), sums);
    } else if (size == 9 && p[0] == SAY_MEET && s.own != HOST && word_of(p + 1) == s.run) {
        s.meet = word_of(p + 5);
    } else if (size == 1 && p[0] == SAY_PART && s.own != HOST) {
        go_alone(OPENRAC_MATCH_ROOM_UNLIKE, "the two games are not alike");
    }
}

/* A long message that is whole; its bytes are ours. */
static void take_long(uint8_t* bytes, uint32_t size) {
    const uint32_t kind = size >= 12 ? word_of(bytes) : 0;

    /* Each player takes the one that is for him. */
    if (kind == SEND_SUMS && s.own == HOST && size == 4 * (SUMS_HEAD + COOP_PAGES)) {
        free(s.theirs);
        s.theirs = (uint32_t*)(void*)bytes;
    } else if (kind == SEND_COPY && s.own != HOST && size > COPY_HEAD
               && word_of(bytes + 12) < size - COPY_HEAD) {
        free(s.copy);
        s.copy = bytes;
        s.copy_size = size;
    } else {
        free(bytes);
    }
}

static void take_state(const uint8_t* piece, size_t size) {
    const int whole = coop_pipe_take(&s.in, piece, size);
    uint8_t message[9] = {SAY_ANSWER};

    /* A piece of an older message. */
    if (whole < 0) {
        return;
    }

    /* An answer for every few pieces: a server takes so many messages of control a second. */
    if (whole || s.in.id != s.told.id || s.in.have - s.told.have >= ANSWER_BYTES
        || openrac_net_ms() - s.told.at >= ANSWER_MS) {
        s.told.id = s.in.id;
        s.told.have = s.in.have;
        s.told.at = openrac_net_ms();
        memcpy(message + 1, &s.in.id, 4);
        memcpy(message + 5, &s.in.have, 4);
        say(message, sizeof message);
    }

    /* The buffer is handed on, not copied. */
    if (whole) {
        uint8_t* bytes = s.in.bytes;

        s.in.bytes = NULL;
        take_long(bytes, s.in.size);
    }
}

/* Everything that came, and the pieces that may go. */
static void pump(void) {
    static uint8_t bytes[COOP_STATE_MOST];
    int from, channel;
    size_t size;

    /* Until the link has nothing more. */
    while ((size = s.link->receive(&from, &channel, bytes)) > 0) {
        /* Only the other player speaks here. */
        if (from != 1 - s.own) {
            continue;
        }

        /* Each channel has its reader. */
        if (channel == COOP_INPUT) {
            coop_step_read(&s.step, from, bytes, size);
        } else if (channel == COOP_CONTROL) {
            take_control(bytes, size);
        } else if (channel == COOP_STATE) {
            take_state(bytes, size);
        }
    }

    /* As many pieces as may go now. */
    while ((size = coop_pipe_piece(&s.out, bytes, openrac_net_ms())) > 0) {
        s.link->send(1 - s.own, COOP_STATE, bytes, size);
    }
}

/* Whether the other still plays. */
static int other_plays(void) {
    /* He has given up his seat, or lost it. */
    if ((s.link->seated() & BOTH) != BOTH) {
        go_alone(OPENRAC_MATCH_ROOM_LEFT, "the other player is gone");
    }

    return !s.alone;
}

/* --- Waiting --- */

/* A pause in a wait that began at `from`: until something comes, or, once it lasts, a blank
 * with the last picture, which keeps the window alive. */
static void rest(int64_t from, int ms) {
    /* A short wait passes unseen. */
    if (openrac_net_ms() - from < STANDS_MS) {
        s.link->wait(ms);
    } else {
        rac5_threads_outside(openrac_in_step_wait);
    }
}

/* One turn of a wait that began at `from`. The pads go again now and then: the other may have got
 * none of those before, and would wait for them while this computer waits for him. */
static void wait_on(int64_t from, int ms) {
    rest(from, ms);
    pump();

    /* The first meeting comes before the first tick, and has no pads. */
    if (s.step.session != 0 && openrac_net_ms() - s.said >= AGAIN_MS) {
        send_pads();
    }
}

/* Waits for the other player's pad of the next tick. */
static void wait_for_pads(void) {
    const int64_t from = openrac_net_ms();

    /* It is here already. */
    if (coop_step_missing(&s.step) == 0) {
        return;
    }

    /* Until it comes, or he is gone. */
    do {
        wait_on(from, 4);
    } while (coop_step_missing(&s.step) != 0 && other_plays());

    const int64_t took = openrac_net_ms() - from;

    s.waits++;
    s.felt += took >= FELT_MS;
    s.waited += took;
    s.waited_most = took > s.waited_most ? took : s.waited_most;
}

/* --- The meeting --- */

static void start_ticks(uint32_t tick) {
    coop_step_start(&s.step, s.run, BOTH, s.own, tick, s.delay);
    s.meet = COOP_NO_END;
    memset(s.rounds, 0xFF, sizeof s.rounds);
}

/* The sounds of this program as numbers that the game holds, and their sum. */
struct sounds {
    uint32_t size, sum;
    uint8_t handles[HANDLES_MOST];
};

static void look_at_sounds(struct sounds* out) {
    out->size = (uint32_t)openrac_sound_handles_save(out->handles, HANDLES_MOST);
    out->sum = 2166136261u; /* FNV-1a's start */

    /* Each byte of them. */
    for (uint32_t i = 0; i < out->size; i++) {
        out->sum = (out->sum ^ out->handles[i]) * 16777619u; /* its prime */
    }
}

/* Sends the other what his memory lacks, and the sounds' handles when his are others: both programs
 * then begin their sounds anew. */
static void send_copy(uint32_t tick, const struct sounds* sounds) {
    const uint32_t handles = s.theirs[2] != sounds->sum ? sounds->size : 0;
    uint32_t length;
    size_t size;

    rac5_threads_copy(&length);
    uint8_t* copy = coop_state_pack(s.theirs + SUMS_HEAD, &size);
    uint8_t* all = copy != NULL ? malloc(4 + handles + size) : NULL;

    /* Without memory for it he waits for the next one. */
    if (all != NULL) {
        memcpy(all, &handles, 4);
        memcpy(all + 4, sounds->handles, handles);
        memcpy(all + 4 + handles, copy, size);
        fprintf(stderr, "[info] co-op: the other gets %zu bytes, sounds %u\n", size, handles);
        send_long(SEND_COPY, tick, all, 4 + handles + size);
    }

    /* What this computer sent holds here too. */
    if (handles != 0) {
        openrac_sound_handles_load(sounds->handles, handles);
    }

    free(all);
    free(copy);
}

static void meet_as_host(uint32_t tick, int64_t from) {
    static struct sounds sounds;

    /* His sums say what he lacks. */
    while (s.theirs == NULL || s.theirs[1] != s.run) {
        /* Nobody to send it to. */
        if (!other_plays()) {
            return;
        }

        wait_on(from, AGAIN_MS);
    }

    look_at_sounds(&sounds);
    send_copy(tick, &sounds);
    free(s.theirs);
    s.theirs = NULL;
}

/* Puts the host's copy in place of what is here. Returns 0 when it is another game's. */
static int apply_copy(void) {
    const uint32_t handles = word_of(s.copy + 12);
    const uint8_t* state = s.copy + COPY_HEAD + handles;
    uint32_t length;

    /* The places of the threads here, in case the copy's are others. */
    rac5_threads_copy(&length);

    /* Another number of banks: the two are not at the same place of the game. */
    if (handles != 0 && openrac_sound_handles_load(s.copy + COPY_HEAD, handles) != 0) {
        return 0;
    }

    return coop_state_apply(state, s.copy_size - COPY_HEAD - handles) && rac5_threads_take_copy();
}

/* Takes the host's copy and his tick. */
static void meet_as_guest(uint32_t* tick, int64_t from) {
    static uint32_t sums[COOP_PAGES];
    static struct sounds sounds;

    coop_state_sums(sums);
    look_at_sounds(&sounds);
    send_long(SEND_SUMS, sounds.sum, sums, sizeof sums);

    /* The host's answer to these sums. */
    while (s.copy == NULL || word_of(s.copy + 4) != s.run) {
        /* It will not come. */
        if (!other_plays()) {
            return;
        }

        wait_on(from, AGAIN_MS);
    }

    *tick = word_of(s.copy + 8);

    /* A copy of another game: the next round of checksums says so again. */
    if (!apply_copy()) {
        fprintf(stderr, "[error] co-op: the host's copy does not fit this game\n");
    }

    free(s.copy);
    s.copy = NULL;
}

static void meet(uint32_t tick) {
    const int64_t from = openrac_net_ms();

    s.run++;

    /* The host gives, the other takes. */
    if (s.own == HOST) {
        meet_as_host(tick, from);
    } else {
        meet_as_guest(&tick, from);
    }

    start_ticks(tick);
    /* The copy counts the blanks as the host does: the rest of this frame's reads are this tick's
     * all the same. */
    s.field = rac5_threads_fields();

    /* He left at the meeting: the ticks go on without him. */
    if (s.alone) {
        coop_step_leave(&s.step, 1 - s.own, tick);
        return;
    }

    fprintf(
        stderr,
        "[info] co-op: player %d starts run %u at tick %u, %lld ms at the meeting\n",
        s.own + 1,
        s.run,
        tick,
        (long long)(openrac_net_ms() - from)
    );
}

/* --- The tick --- */

/* This player's devices now, as his game's pad takes them. */
static struct coop_pad own_pad(void) {
    struct coop_pad pad = coop_pad_rest();
    uint8_t report[OPENRAC_PAD_REPORT];

    openrac_pad_report(0, report);
    pad.buttons = (uint16_t)(report[0] | report[1] << 8);
    memcpy(pad.analog, report + 2, sizeof pad.analog);

    /* What his mouse and gyro turned since the last tick goes with it. */
    rac5_look look;

    rac5_look_of_devices(0, &look);
    pad.speed = (float)look.speed / RAC5_LOOK_SPEED;
    pad.look[0] = look.left;
    pad.look[1] = look.down;

    return pad;
}

/* What player `player` does to his camera in this tick, on either computer. */
static void look_of(int player, rac5_look* look) {
    const struct coop_pad* pad = &s.now[player == 1];

    look->speed = (uint16_t)(pad->speed * RAC5_LOOK_SPEED + 0.5f);
    look->left = pad->look[0];
    look->down = pad->look[1];
}

/* The sums of this tick's share of the memory; the second player tells the host each whole
 * round. */
static void sum_memory(void) {
    const uint32_t tick = s.step.tick;
    const unsigned at = tick % SPREAD;
    const unsigned share = (COOP_PAGES + SPREAD - 1) / SPREAD;
    uint32_t length;

    rac5_threads_copy(&length);
    s.sums[at] = coop_state_check(at * share, (at + 1) * share);

    /* A round counts when all of it was played since the meeting. */
    if (at != SPREAD - 1 || tick - s.step.seat[s.own].from < SPREAD) {
        return;
    }

    const uint32_t from = tick - at;

    /* The host compares; the other tells him. */
    if (s.own == HOST) {
        take_round(HOST, from, s.sums);
        return;
    }

    uint8_t message[9 + 4 * SPREAD] = {SAY_SUMS};

    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &from, 4);
    memcpy(message + 9, s.sums, sizeof s.sums);
    say(message, sizeof message);
}

static void tell(void) {
    fprintf(
        stderr,
        "[info] co-op: player %d at tick %u, blank %llu: %lu rounds alike, %lu apart; delay %d, "
        "waited %lu times, %lu felt, %lld ms, %lld at most\n",
        s.own + 1,
        s.step.tick,
        (unsigned long long)rac5_threads_fields(),
        s.same,
        s.other,
        s.step.delay,
        s.waits,
        s.felt,
        (long long)s.waited,
        (long long)s.waited_most
    );
    s.waits = s.felt = 0;
    s.waited = s.waited_most = 0;
}

static void run_tick(void) {
    /* A game that parts again and again is another game. */
    if (s.meetings > MEETINGS_MOST) {
        const uint8_t message = SAY_PART;

        say(&message, 1);
        go_alone(OPENRAC_MATCH_ROOM_UNLIKE, "the two games are not alike");
        s.meetings = 0;
    }

    /* The tick that both agreed on. */
    if (other_plays() && s.step.tick >= s.meet) {
        meet(s.step.tick);
    }

    const struct coop_pad pad = own_pad();

    coop_step_sample(&s.step, &pad);

    /* Alone, nobody waits. */
    if (other_plays()) {
        send_pads();
        pump();
        wait_for_pads();
    }

    /* A blank's time is made up for in the next few: the other catches up a little in each. */
    if (!s.alone && coop_step_tune(&s.step)) {
        s.link->wait(AHEAD_MS);
        pump();
    }

    /* Alone, there is nothing to compare with. */
    if (!s.alone) {
        sum_memory();
    }

    coop_step_take(&s.step, s.now);

    /* A line now and then. */
    if (s.step.tick % REPORT_TICKS == 0) {
        tell();
    }
}

/* --- The beginning and the end --- */

/* The date the game reads: the host's as the game began. */
static int date_of_start(struct tm* out) {
    *out = rac5_coop_date();
    return 1;
}

/* Both programs know each other: from here on the game is for two. */
static void begin(void) {
    static int handed_over;
    uint32_t size;
    void* threads = rac5_threads_copy(&size);

    openrac_lib_clock = date_of_start;
    rac5_look_set_override(look_of);
    /* Two cards would be two games. */
    no_card = openrac_game_no_card;
    openrac_game_no_card = 1;
    openrac_in_step_begin();

    /* What belongs to the game's state besides its memory: said once. */
    if (!handed_over) {
        handed_over = 1;
        coop_state_add(threads, size);
        coop_state_add(&rac5_time_calls, sizeof rac5_time_calls);
    }

    s.on = 1;
    s.field = rac5_threads_fields();
    ended[0] = 0;
    ended_by = OPENRAC_MATCH_ROOM_NO_REASON;
    fprintf(stderr, "[info] co-op: player %d plays with the other\n", s.own + 1);
}

/* The game is this player's own again. */
static void end(void) {
    /* It had begun: what was the match's goes back. */
    if (s.on) {
        openrac_lib_clock = NULL;
        rac5_look_set_override(NULL);
        openrac_game_no_card = no_card;
        openrac_in_step_end();
    }

    free(s.theirs);
    free(s.copy);
    free(s.in.bytes);
    free(s.out.bytes);
    memset(&s, 0, sizeof s);
    rac5_coop_forget_hello();
    coop_link_party_close();
}

void rac5_coop_leave(enum openrac_match_room_reason reason, const char* why) {
    /* In a match: it goes on, and the other hears of it from the link. */
    if (s.started) {
        go_alone(reason, why != NULL ? why : "you left");
        coop_link_party_close();
        return;
    }

    snprintf(ended, sizeof ended, "%s", why != NULL ? why : "");
    ended_by = reason;

    /* A link that was never used is the room's (coop_room.c). */
    if (s.link != NULL) {
        end();
    }
}

void rac5_coop_meet(const struct coop_link* link, int own) {
    const int delay = s.delay != 0 ? s.delay : FIRST_DELAY;

    memset(&s, 0, sizeof s);
    s.link = link;
    s.own = own;
    s.delay = delay;
    s.meet = COOP_NO_END;
    s.now[0] = s.now[1] = coop_pad_rest();
    s.hello = rac5_coop_hello_here(own == HOST);
    ended[0] = 0;
    ended_by = OPENRAC_MATCH_ROOM_NO_REASON;
}

/* Says who this is, now and then until the other has said it too. Returns 1 once both know each
 * other, -1 when they cannot play together, 0 before. */
static int greet(void) {
    uint8_t message[1 + sizeof(struct rac5_coop_hello)] = {SAY_HELLO};

    pump();

    const int met = rac5_coop_met();

    /* The way to the other is gone. */
    if (s.link->here() == 0) {
        return -1;
    }

    memcpy(message + 1, &s.hello, sizeof s.hello);

    /* At once when he has come, as he may still wait for it, and now and then. */
    if ((met != 0 && !s.known) || openrac_net_ms() - s.said >= AGAIN_MS * 10) {
        s.said = openrac_net_ms();
        s.known = met != 0;
        say(message, sizeof message);
    }

    return met;
}

/* In the front end, with the link there: the match begins once the other is known and this player
 * is at the title. */
static void meet_at_menu(void) {
    const int met = greet();

    /* Two unlike programs would part at once. */
    if (met < 0) {
        fprintf(stderr, "[error] co-op: no game for two: %s\n", rac5_coop_why());
        rac5_coop_leave(OPENRAC_MATCH_ROOM_UNLIKE, rac5_coop_why());
    } else if (met > 0 && rac5_coop_at_title()) {
        begin();
    }
}

void rac5_coop_pads_read(void) {
    /* One tick a blank: the game asks for each port's state, and again for its motors. */
    if (s.field == rac5_threads_fields()) {
        return;
    }

    s.field = rac5_threads_fields();
    rac5_coop_room_tick();

    /* A link that has no game yet. */
    if (s.link != NULL && !s.on) {
        meet_at_menu();
    }

    /* The game is one player's. */
    if (!s.on) {
        return;
    }

    /* Back at the title: from here on each plays by himself. */
    if (s.started && rac5_coop_in_front_end()) {
        fprintf(stderr, "[info] co-op: the game for two is over at tick %u\n", s.step.tick);
        end();
        return;
    }

    /* Not in the match menu yet. */
    if (!s.started) {
        /* The server and the other must hear of this one meanwhile. */
        pump();

        /* He has left before the match: this player is back in his own game. */
        if ((s.link->seated() & BOTH) != BOTH) {
            rac5_coop_leave(OPENRAC_MATCH_ROOM_LEFT, "the other player left before the match");
            return;
        }

        /* The front end is answered the same way in both games. */
        if (!rac5_coop_menu_is_there()) {
            const struct coop_pad pilot = rac5_coop_pilot();

            s.now[0] = s.now[1] = pilot;
            s.now[1].buttons = coop_pad_rest().buttons;
            return;
        }

        s.started = 1;
        meet(0);
    }

    run_tick();
}

void rac5_coop_blank(void) {
    /* The sounds move on with the game, not with the device. */
    if (s.on) {
        openrac_in_step_sound();
    }
}

int rac5_coop_report(int port, uint8_t report[OPENRAC_PAD_REPORT]) {
    const struct coop_pad pad = port >= 0 && port < PLAYERS ? s.now[port] : coop_pad_rest();

    memset(report, 0, OPENRAC_PAD_REPORT); /* the pressures, which this game does not read */
    report[0] = (uint8_t)pad.buttons;
    report[1] = (uint8_t)(pad.buttons >> 8);
    memcpy(report + 2, pad.analog, sizeof pad.analog);

    return 1;
}

int rac5_coop_motor(int port) {
    /* This player's controller is the first here, whichever player he is. */
    return port == s.own ? 0 : -1;
}

/* --- The way in --- */

/* Waits for the other player before the game's first step. Returns 0 when there is no playing with
 * him. */
static int wait_for_other(void) {
    const int64_t from = openrac_net_ms();

    /* Until both know each other. */
    for (;;) {
        const int met = greet();

        /* Known, or never to be. */
        if (met != 0) {
            return met > 0;
        }

        /* The window must not seem to hang. */
        if (openrac_net_ms() - from >= STANDS_MS) {
            openrac_in_step_wait();
        } else {
            s.link->wait(AGAIN_MS);
        }
    }
}

/* PORT:SEAT:SEATS[:DELAY[:MS:LOST]]: the other player is a program of this machine. */
static const struct coop_link* link_of_test(const char* test, int* own) {
    int port = 0, seats = 0, ms = 0, lost = 0;

    /* The first three are needed. */
    if (sscanf(test, "%d:%d:%d:%d:%d:%d", &port, own, &seats, &s.delay, &ms, &lost) < 3
        || seats != PLAYERS || *own < 0 || *own >= PLAYERS) {
        fprintf(stderr, "[error] co-op: OPENRAC_COOP_TEST=%s names no game for two\n", test);
        return NULL;
    }

    return coop_link_test(port, *own, seats, ms, lost);
}

/* SERVER[:PORT][/CODE]: the other player is somewhere else. Without a code this one opens the
 * party and waits. */
static const struct coop_link* link_of_room(const char* room, int* own) {
    static char server[256];
    static char code[COOP_PARTY_CODE];
    const char* at = strchr(room, '/');

    snprintf(server, sizeof server, "%.*s", (int)strcspn(room, "/"), room);
    snprintf(code, sizeof code, "%s", at != NULL ? at + 1 : "");
    *own = at != NULL ? 1 - HOST : HOST;

    const struct coop_party party = rac5_coop_party(server, at != NULL ? code : NULL);

    /* A mod changes the game at one computer only. */
    if (openrac_game_online_mod(0).id != NULL) {
        fprintf(stderr, "[error] co-op: turn the mods off to play with another computer\n");
        return NULL;
    }

    return coop_link_party(&party);
}

void rac5_coop_install(void) {
    const char* test = openrac_env_string("OPENRAC_COOP_TEST");
    const char* room = openrac_env_string("OPENRAC_COOP_ROOM");
    int own = HOST;

    rac5_coop_note_disc();
    rac5_coop_room_install();

    const struct coop_link* link = test != NULL   ? link_of_test(test, &own)
                                   : room != NULL ? link_of_room(room, &own)
                                                  : NULL;

    /* A game for one, or for two at this computer. */
    if (link == NULL) {
        return;
    }

    rac5_coop_meet(link, own);

    /* Two unlike programs would part at once. */
    if (!wait_for_other()) {
        fprintf(stderr, "[error] co-op: no game for two: %s\n", rac5_coop_why());
        rac5_coop_leave(OPENRAC_MATCH_ROOM_UNLIKE, rac5_coop_why());
        return;
    }

    begin();
}
