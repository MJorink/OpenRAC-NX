/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop.h. The game's tick is a frame: the first reading of the pads after a blank is where it waits
 * until every player's pad for the tick is there.
 *
 * A level's load takes each computer its own time, so nobody waits for pads in it. At the level's first
 * reading of the pads all meet: each guest sends the sums of his memory's pages, the host sends back what
 * differs, and the ticks count from there. The same meeting puts right a game that went another way,
 * which the sums of all memory, gone through once in SPREAD ticks, tell the host. */
#include "coop.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir((p), 0755)
#endif

#include "coop_card.h"
#include "coop_heroes.h"
#include "coop_link.h"
#include "coop_look.h"
#include "coop_mouse.h"
#include "coop_online.h"
#include "coop_pipe.h"
#include "coop_state.h"
#include "coop_step.h"
#include "mp_net.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "openrac/net_frame.h"
#include "openrac/sound_engine.h"
#include "rac4_game.h"
#include "save_format.h"

/* Ticks in which the memory's sums go round once, and the rounds kept to compare a guest's with. */
#define SPREAD 30
#define ROUNDS 16
/* A packet goes again so often while the game waits: the server takes 90 of them a second. */
#define AGAIN_MS 25
/* What a long message's receiver answers after. */
#define ANSWER_BYTES 24576u
#define ANSWER_MS 100
/* A wait of a frame and more: the picture stood still. */
#define FELT_MS 17
/* A wait so long that the window needs its blanks. */
#define STANDS_MS 100
/* The pause in a tick that runs ahead of the others. */
#define AHEAD_MS 2
/* Ticks between finding a game that went another way and the meeting that puts it right. */
#define MEET_AHEAD 40
/* The words of a date: the second, minute, hour, day, month from 0 and year from 1900. */
#define DATE_WORDS 6
#define DIFFICULTY 0x0021DF64u
/* What the campaign's two heroes wear (player_one_skin, player_two_skin). */
#define FIRST_SKIN 0x00171B52u
#define SECOND_SKIN 0x00171B74u
#define ARMOUR 0x00171B76u /* the newest that the campaign has given */
#define ARMOURS 5          /* the looks below this are armours */
/* 1 while the loop of several views does the second of its two ticks (0x005962F8 of level 0). */
#define SECOND_TICK (0x00172160u + 0x1680u)
/* The page level 0's menus begin with: 2 is the network's. */
#define MENUS_BEGIN 0x0021DE80u
#define BEGIN_NETWORK 2
/* So long a game stands before it is taken to have gone another way than one that is at a meeting. */
#define STRAYED_MS 2000
/* A wait that is told on the screen. */
#define TELL_MS 700
/* What a guest at a meeting says he is there after, again and again. */
#define HERE_MS 1000
/* The words before a copy, less the handles of the sounds: SEND_COPY's. */
#define HEAD_WORDS (3 + DATE_WORDS)
/* The delay before the line is known. */
#define FIRST_DELAY 6
/* The frame from which a test's level may be asked for. */
#define TEST_FRAME 300

void func_0045CA60(int level, int save, int mission); /* level_change_request */
void func_004660F8(gaddr save);                       /* a whole save is unpacked */
void func_00468A78(gaddr save);                       /* and packed */
void func_004661D8(void);                             /* the disc's save of a new game is unpacked */
void func_004B7188__game(int yes);
int func_00498950(int player); /* the colour of his HUD */
int func_00505B20(void);       /* the player whose menu is open */
int func_00157F98(void);       /* the sound library's answers (sound.c) */

/* The messages of COOP_CONTROL, by their first byte. */
enum {
    SAY_LEVEL = 1, /* host: u8 seats, u8 delay, s16 level, s16 mission: everybody loads it */
    SAY_ANSWER,    /* u32 id, u32 have: a message of COOP_STATE is here up to there */
    SAY_SUMS,  /* u32 run, u32 tick, u32 sums[SPREAD]: the memory's in the ticks from `tick` on */
    SAY_MEET,  /* host: u32 run, u32 tick, u8 seats: at its first moment of play from there on */
    SAY_GONE,  /* host: u32 run, u32 tick, u8 seat: his last tick was the one before */
    SAY_APART, /* u32 run: this game has gone on without what another still had: a meeting */
    SAY_HERE, /* a guest at a meeting: u32 run, u32 who, s16 level: `who` is another in each game */
    SAY_AT,   /* host at a meeting: u32 run, s16 level */
    SAY_ASK,  /* a guest before his first level: u32 who: he wants the progress */
    SAY_BYE   /* this player leaves now: nobody waits until his room says so */
};

/* The messages of COOP_STATE, by their first word; the run is the second. */
enum {
    SEND_SUMS = 1, /* a guest at the meeting: his pages' sums */
    SEND_COPY, /* host: u32 tick, u32 date[], u32 handles, u32 card, the handles, his card, the copy */
    SEND_SAVE  /* host: s32 level, s32 mission, the progress as a save: a level loads by it */
};

enum phase {
    OFF,
    LOADING, /* the pads rest and nobody waits */
    RUNNING,
    LEAVING /* back to the menus: the pads rest until their program is there */
};

static struct {
    const struct coop_link* link;
    enum phase phase;
    int own, host, delay;
    unsigned seats;
    unsigned pads;    /* the controllers in the level, including a resting one for each absent hero */
    unsigned joining; /* the seats that play on from the next meeting; 0 for those of now */
    unsigned carded;  /* host: the guests who have his card */
    unsigned bye;     /* who said that he leaves, until he comes again */
    uint32_t run;     /* one more at each meeting */
    uint32_t loads;   /* rac4_program_loads as the load began */
    int fresh;        /* blanks since the pads were last taken */
    unsigned long blanks;
    struct coop_step step;
    struct coop_pad now[COOP_SEATS];
    int difficulty;
    int level, mission; /* to ask the game for, 0 for none */
    int dressed;        /* the skins the room had are to be put on */
    int look[COOP_SEATS];
    int save;      /* the host's: the saved game it begins with, -1 for a new one */
    int went[2];   /* the level and mission asked for last */
    int64_t asked; /* a guest's: when he last asked for the progress */
    uint8_t* progress; /* and what came: SEND_SAVE */
    int end;       /* enum rac4_coop_end, while LEAVING */
    uint32_t meet; /* a meeting at this tick or after, COOP_NO_END for none */

    /* The memory's sums: this round's, and for the host each round's here and there: whichever comes
     * first waits for the other. */
    uint32_t sums[SPREAD];

    struct round {
        uint32_t from, sums[SPREAD];
    } rounds[COOP_SEATS][ROUNDS];

    unsigned long same, other;

    struct coop_pipe_out out[COOP_SEATS];
    struct coop_pipe_in in[COOP_SEATS];

    struct {
        uint32_t id, have;
        int64_t at;
    } told[COOP_SEATS]; /* the last answer about it */

    uint32_t next_id;
    uint32_t* theirs[COOP_SEATS]; /* the page sums a guest sent for the meeting */
    uint8_t* copy;                /* what the host sent for it */
    uint32_t copy_size;

    uint32_t who[COOP_SEATS]; /* the game in each seat (SAY_HERE); in the own the word it says */
    uint32_t asker[COOP_SEATS]; /* and by SAY_ASK */
    unsigned left;            /* host at a meeting: the guests who have no copy yet */
    int meeting;              /* 1 during one */
    int again;                /* guest at a meeting: its run is another, the sums go once more */
    uint32_t at_run;          /* where the host met last (SAY_AT) */
    int at_level;
    int alone;                 /* this player's link is gone for good: he plays on with nobody */
    int answered;              /* the seat that pressed Cross last */
    int quitter;               /* whose pause menu is to be closed, -1 for none */
    unsigned down[COOP_SEATS]; /* the buttons of the last tick */
    int hush;         /* his pad rests until its buttons are up: the last press was an answer */
    unsigned pressed; /* his pad's buttons at the last tick, 1 for down */
    int64_t told_at;  /* the wait that stands on the screen */
    int64_t stands;   /* since when the game waits for a pad, 0 while it does not */

    int64_t said; /* when a packet last went */
    int64_t waited, waited_most;
    unsigned long waits, felt;
} s;

/* The link is a test's (OPENRAC_RAC4_COOP). */
static int s_test;

static uint32_t word_of(const uint8_t* p) {
    uint32_t v;

    memcpy(&v, p, 4);
    return v;
}

/* The seats that are somebody's. */
static unsigned seated(void) {
    return s.alone ? 1u << s.own : s.link->seated() & ~s.bye;
}

static int seat_count(void) {
    int count = 0;

    for (int i = 0; i < COOP_SEATS; i++) {
        count += (int)(s.seats >> i & 1u);
    }

    return count;
}

int rac4_coop_on(void) {
    return s.phase != OFF;
}

int rac4_coop_seats(void) {
    return seat_count();
}

int rac4_coop_own(void) {
    return s.own;
}

/* --- What goes out --- */

#define CONTROL_LEAST 4 /* the server drops a shorter message of this channel */

static void say(int to, const void* bytes, size_t size) {
    assert(size >= CONTROL_LEAST);
    s.link->send(to, COOP_CONTROL, bytes, size);
}

static void send_long(
    int to, uint32_t kind, const uint32_t* head, size_t words, const void* bytes, size_t size
) {
    const size_t before = 4 * (2 + words);
    uint8_t* all = malloc(before + size);

    if (all == NULL) {
        return;
    }

    memcpy(all, &kind, 4);
    memcpy(all + 4, &s.run, 4);

    if (words > 0) {
        memcpy(all + 8, head, words * 4);
    }

    memcpy(all + before, bytes, size);
    coop_pipe_send(&s.out[to], ++s.next_id, all, before + size, openrac_net_ms());
}

static void send_pads(void) {
    uint8_t packet[COOP_INPUT_MOST];
    const size_t size = coop_step_write(&s.step, packet, sizeof packet);

    if (size > 0) {
        s.link->send(COOP_ALL, COOP_INPUT, packet, size);
    }

    s.said = openrac_net_ms();
}

/* --- What comes in --- */

static void ask_to_meet(void) {
    uint8_t message[10] = {SAY_MEET};

    s.meet = s.step.tick + MEET_AHEAD;

    /* The outgoing host may still have a room slot. Leave that seat out of the meeting. */
    s.joining |= s.seats & seated();
    message[9] = (uint8_t)s.joining;
    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &s.meet, 4);
    say(COOP_ALL, message, sizeof message);
}

/* The host's: seat `seat`'s sums of a round, compared with those that are here. */
static void take_round(int seat, uint32_t from, const uint32_t sums[SPREAD]) {
    const unsigned at = from / SPREAD % ROUNDS;

    s.rounds[seat][at].from = from;
    memcpy(s.rounds[seat][at].sums, sums, sizeof s.rounds[seat][at].sums);

    for (int i = 0; i < COOP_SEATS; i++) {
        const struct round *here = &s.rounds[s.host][at], *there = &s.rounds[i][at];
        unsigned apart = 0;

        if (i == s.host || (seat != s.host && i != seat) || here->from != from
            || there->from != from) {
            continue;
        }

        for (int k = 0; k < SPREAD; k++) {
            if (here->sums[k] == there->sums[k]) {
                continue;
            }

            fprintf(
                stderr,
                "[warn] rac4: co-op: seat %d is apart at tick %u, share %d\n",
                i,
                from + (unsigned)k,
                k
            );
            apart++;
        }

        s.same += apart == 0;
        s.other += apart != 0;

        if (apart != 0 && s.meet == COOP_NO_END) {
            ask_to_meet();
        }
    }
}

/* `seat`'s player is gone from `tick` on. Whoever ran past it with his pads needs a copy. */
static void take_gone(int seat, uint32_t tick) {
    if (seat == s.own || !(s.seats >> seat & 1u)) {
        return;
    }

    fprintf(stderr, "[info] rac4: co-op: seat %d is gone from tick %u on\n", seat, tick);
    s.seats &= ~(1u << seat);

    if (!coop_step_leave(&s.step, seat, tick) && s.own != s.host) {
        uint8_t message[5] = {SAY_APART};

        memcpy(message + 1, &s.run, 4);
        say(s.host, message, sizeof message);
    }
}

/* The host's: the last of his pads that is here is his last. */
static void say_gone(int seat) {
    uint8_t message[10] = {SAY_GONE};
    const uint32_t tick = s.step.seat[seat].have;

    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &tick, 4);
    message[9] = (uint8_t)seat;
    say(COOP_ALL, message, sizeof message);
    take_gone(seat, tick);
}

/* Who left his seat for good: the host says from which tick on, and when it was the host the lowest seat
 * left takes over. */
static void follow_seats(void) {
    const unsigned left = seated() | 1u << s.own;
    const unsigned gone = s.seats & ~left;

    if (gone == 0) {
        return;
    }

    if (gone >> s.host & 1u) {
        for (s.host = 0; !(s.seats & left & 1u << s.host); s.host++) {
        }

        fprintf(stderr, "[info] rac4: co-op: seat %d hosts now\n", s.host);
        /* A meeting that the old one asked for may not have reached all. */
        s.meet = COOP_NO_END;
        s.joining = 0;

        if (s.host == s.own) {
            ask_to_meet();
        }
    }

    for (int i = 0; s.host == s.own && i < COOP_SEATS; i++) {
        if (!(gone >> i & 1u)) {
            continue;
        }

        say_gone(i);
    }

    if (seat_count() == 1 && rac4_coop.ask == RAC4_COOP_ASK_NONE) {
        rac4_coop.ask = RAC4_COOP_ASK_ALONE;
    }
}

/* Back to the menus, whose program is level 0's. */
static void end_as(int end) {
    if (s.phase == OFF || s.phase == LEAVING) {
        return;
    }

    fprintf(stderr, "[info] rac4: co-op: seat %d is out of the game (%d)\n", s.own, end);

    const uint8_t bye[CONTROL_LEAST] = {SAY_BYE};

    say(COOP_ALL, bye, sizeof bye);
    s.phase = LEAVING;
    s.level = 0;
    s.meet = COOP_NO_END;
    s.end = end;
    openrac_game_sound_by_ticks(0);
    openrac_game_swap_audio_field(0);
    rac4_coop.active = 0;
    rac4_coop.ask = RAC4_COOP_ASK_NONE;
    s.loads = rac4_program_loads();
    s.link->loads(0);

    for (int i = 0; i < COOP_SEATS; i++) {
        s.now[i] = coop_pad_rest();
    }

    /* The title's own campaign begins without what was won here. */
    RAC4_HERE(uint8_t, TITLE_RESETS) = 1;

    if (RAC4_HERE(int32_t, CHANGE_PENDING) == 0) {
        RAC4_HERE(int32_t, MENUS_BEGIN) = BEGIN_NETWORK;
        rac4_start_level(0);
    }
}

/* --- Leaving from the pause menu, and the saves --- */

/* The generated hooks.c: the calls of the game that a mod may take, func_0045CA60 among them. */
struct hook_point {
    const char *name, *function, *signature;
    void** hook;
    void* original;
};

extern const struct hook_point openrac_game_hook_points[];
extern const int openrac_game_hook_point_count;

static struct {
    void **at, *was;
    void (*original)(int level, int save, int mission);
} s_request;

/* The menus are asked for: this player quits. */
static void request_level(int level, int save, int mission) {
    if (s.phase != RUNNING || level > 0) {
        s_request.original(level, save, mission);
        return;
    }

    end_as(RAC4_COOP_LEFT_BY_CHOICE);
}

/* 0x004B7188, the answer to "quit to the title screen?": the game would start its program anew. Online he
 * who answered goes back to the menus alone. For the others the game goes on, and follow_menu closes the
 * menu he left. */
void func_004B7188(int yes) {
    if (yes == 0 || s.phase != RUNNING) {
        func_004B7188__game(yes);
    } else if (s.answered != s.own) {
        /* He may be gone already: his computer is some ticks ahead of this one. */
        fprintf(stderr, "[info] rac4: co-op: seat %d quits\n", s.answered);
        s.quitter = s.answered;
    } else {
        end_as(RAC4_COOP_LEFT_BY_CHOICE);
    }
}

static void take_requests(int on) {
    if (on && s_request.at == NULL) {
        for (int i = 0; i < openrac_game_hook_point_count; i++) {
            const struct hook_point* point = &openrac_game_hook_points[i];

            if (strcmp(point->function, "func_0045CA60") == 0) {
                s_request.at = point->hook;
                s_request.was = *point->hook;
                memcpy(&s_request.original, &point->original, sizeof point->original);
                *point->hook = (void*)request_level;
            }
        }
    } else if (!on && s_request.at != NULL) {
        *s_request.at = s_request.was;
        s_request.at = NULL;
    }
}

/* The game that is played is the host's, and he saves it. A guest's games stay as they are: what his
 * computer saves meanwhile goes to a card of its own beside his. */
static struct {
    char dir[1024];
    const char* was; /* the player's own card, while the other is in; NULL else */
} s_cards;

static void own_cards(int on) {
    if (on && s_cards.was == NULL && openrac_game_card_dir != NULL
        && snprintf(s_cards.dir, sizeof s_cards.dir, "%s-coop", openrac_game_card_dir)
               < (int)sizeof s_cards.dir) {
        s_cards.was = openrac_game_card_dir;
        make_dir(s_cards.dir);
        openrac_game_card_dir = s_cards.dir;
    } else if (!on && s_cards.was != NULL) {
        openrac_game_card_dir = s_cards.was;
        s_cards.was = NULL;
    }
}

/* --- Coming into a game that runs --- */

static int level_now(void) {
    return openrac_game_loaded_level();
}

/* A guest's at a meeting, again and again while he waits. */
static void say_here(void) {
    uint8_t message[11] = {SAY_HERE};
    const int level = level_now();

    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &s.who[s.own], 4);
    message[9] = (uint8_t)level;
    message[10] = (uint8_t)(level >> 8);
    say(s.host, message, sizeof message);
}

/* Another game sits in seat `from`: nothing of the one before counts. */
static void forget(int from) {
    s.bye &= ~(1u << from);
    s.carded &= ~(1u << from);
    free(s.in[from].bytes);
    free(s.out[from].bytes);
    memset(&s.in[from], 0, sizeof s.in[from]);
    memset(&s.out[from], 0, sizeof s.out[from]);
    memset(&s.told[from], 0, sizeof s.told[from]);
    free(s.theirs[from]);
    s.theirs[from] = NULL;
}

/* Room for a save in the game's memory. */
static gaddr save_room(void) {
    static gaddr room;

    if (room == 0) {
        room = openrac_guest_static(RAC4_SAVE_SIZE);
    }

    return room;
}

/* The host's progress for `to`. A level loads by it: whose weapons there are, and with them the sounds, is
 * settled before the first meeting. */
static void send_progress(int to) {
    const int here = level_now();
    const int32_t at[2] = {
        s.phase == OFF ? s.went[0] : here, s.phase == OFF || here == s.went[0] ? s.went[1] : -1
    };
    uint32_t head[2];

    memcpy(head, at, sizeof head);
    func_00468A78(save_room());
    send_long(to, SEND_SAVE, head, 2, G(save_room()), RAC4_SAVE_SIZE);
}

/* The host's: a guest asks for the progress. */
static void take_ask(int from, uint32_t who) {
    if (s.phase != RUNNING && !s.meeting) {
        return;
    }
    if (s.asker[from] != who) {
        s.asker[from] = who;
        forget(from);
    } else if (s.out[from].bytes != NULL) {
        return; /* it is on its way */
    }

    send_progress(from);
}

/* The host's: a guest waits at the meeting of `run`. When that is not where the game is, he came later,
 * or went another way: he gets the level and the next meeting. */
static void take_here(int from, uint32_t run, uint32_t who, int level) {
    /* Only the old host knew each guest's identifier. Learn it without dropping
     * the guest's pads or page sums. A game asking for the save is a new arrival. */
    if (s.phase == RUNNING && s.who[from] == 0 && (s.seats >> from & 1u)
        && s.asker[from] != who) {
        s.who[from] = who;
    }

    const int fresh = s.who[from] != who;

    if (fresh) {
        s.who[from] = who;
        forget(from);
    }

    const int stands = s.stands != 0 && openrac_net_ms() - s.stands >= STRAYED_MS;

    if (s.phase == RUNNING ? !fresh && (run == s.run || !stands) : !s.meeting || run == s.run) {
        return;
    }
    if (s.phase == RUNNING && s.seats >> from & 1u) {
        say_gone(from);
    }

    const int here = level_now();

    if (level != here) {
        const uint8_t message[7] =
            {SAY_LEVEL,
             (uint8_t)(s.seats | 1u << from),
             (uint8_t)s.delay,
             (uint8_t)here,
             (uint8_t)(here >> 8),
             0xFF,
             0xFF};

        fprintf(stderr, "[info] rac4: co-op: seat %d is sent to level %d\n", from, here);
        say(from, message, sizeof message);
        return;
    }
    if (s.meeting) {
        /* He comes to this one. */
        uint8_t message[10] = {SAY_MEET};
        const uint32_t before = s.run - 1;

        s.seats |= 1u << from;
        s.left |= 1u << from;
        memcpy(message + 1, &before, 4);
        message[9] = (uint8_t)s.seats;
        say(COOP_ALL, message, sizeof message);
        return;
    }
    if (s.meet == COOP_NO_END || !(s.joining >> from & 1u)) {
        fprintf(stderr, "[info] rac4: co-op: seat %d comes in\n", from);
        s.joining |= 1u << from;
        ask_to_meet();
    }
}

/* The host's meeting is another than this guest's: his is the one that counts. */
static void take_meet(uint32_t run, uint32_t tick, unsigned seats) {
    if (s.meeting) {
        s.joining = seats;

        if (run + 1 != s.run) {
            s.run = run + 1;
            s.again = 1;
        }
    } else if (s.phase == RUNNING && run == s.run) {
        s.meet = tick;
        s.joining = seats;
    }
}

static void take_control(int from, const uint8_t* p, size_t size) {
    if (size == 7 && p[0] == SAY_LEVEL && from == s.host) {
        s.seats = p[1];
        s.delay = p[2];
        s.level = (int16_t)(p[3] | p[4] << 8);
        s.mission = (int16_t)(p[5] | p[6] << 8);
    } else if (size == 9 && p[0] == SAY_ANSWER) {
        coop_pipe_answered(&s.out[from], word_of(p + 1), word_of(p + 5), openrac_net_ms());
    } else if (
        size == 9 + 4 * SPREAD && p[0] == SAY_SUMS && word_of(p + 1) == s.run && s.own == s.host
    ) {
        uint32_t sums[SPREAD];

        memcpy(sums, p + 9, sizeof sums);
        take_round(from, word_of(p + 5), sums);
    } else if (size == 10 && p[0] == SAY_MEET && from == s.host) {
        take_meet(word_of(p + 1), word_of(p + 5), p[9]);
    } else if (size == 11 && p[0] == SAY_HERE && s.own == s.host) {
        take_here(from, word_of(p + 1), word_of(p + 5), (int16_t)(p[9] | p[10] << 8));
    } else if (size == CONTROL_LEAST && p[0] == SAY_BYE) {
        s.bye |= 1u << from;

        /* The next message in this batch can be the new host's meeting or departure tick. */
        if (s.phase == RUNNING && from == s.host) {
            follow_seats();
        }
    } else if (size == 5 && p[0] == SAY_ASK && s.own == s.host) {
        take_ask(from, word_of(p + 1));
    } else if (size == 7 && p[0] == SAY_AT && from == s.host) {
        s.at_run = word_of(p + 1);
        s.at_level = (int16_t)(p[5] | p[6] << 8);
    } else if (
        size == 10 && p[0] == SAY_GONE && from == s.host && word_of(p + 1) == s.run
        && p[9] < COOP_SEATS
    ) {
        take_gone(p[9], word_of(p + 5));
    } else if (
        size == 5 && p[0] == SAY_APART && s.own == s.host && word_of(p + 1) == s.run
        && s.meet == COOP_NO_END
    ) {
        ask_to_meet();
    }
}

/* A long message that is whole; its bytes are ours. */
static void take_long(int from, uint8_t* bytes, uint32_t size) {
    const uint32_t kind = size >= 8 ? word_of(bytes) : 0;

    if (kind == SEND_SUMS && s.own == s.host && size == 8 + 4 * COOP_PAGES) {
        free(s.theirs[from]);
        s.theirs[from] = (uint32_t*)(void*)bytes;
    } else if (kind == SEND_COPY && from == s.host && size > 8 + 4 * HEAD_WORDS) {
        free(s.copy);
        s.copy = bytes;
        s.copy_size = size;
    } else if (kind == SEND_SAVE && s.phase == OFF && size == 16 + RAC4_SAVE_SIZE) {
        free(s.progress);
        s.progress = bytes;
    } else {
        free(bytes);
    }
}

static void take_state(int from, const uint8_t* piece, size_t size) {
    struct coop_pipe_in* in = &s.in[from];
    const int whole = coop_pipe_take(in, piece, size);
    uint8_t message[9] = {SAY_ANSWER};

    if (whole < 0) {
        return;
    }

    /* An answer for every few pieces: the server takes 30 messages of control a second. */
    if (whole || in->id != s.told[from].id || in->have - s.told[from].have >= ANSWER_BYTES
        || openrac_net_ms() - s.told[from].at >= ANSWER_MS) {
        s.told[from].id = in->id;
        s.told[from].have = in->have;
        s.told[from].at = openrac_net_ms();
        memcpy(message + 1, &in->id, 4);
        memcpy(message + 5, &in->have, 4);
        say(from, message, sizeof message);
    }

    if (whole) {
        uint8_t* bytes = in->bytes;

        in->bytes = NULL;
        take_long(from, bytes, in->size);
    }
}

/* Whether this player still plays. One who has lost his seat is alone from here on, and asked. */
static int still_in(void) {
    if (s.phase != LEAVING && !(seated() >> s.own & 1u)) {
        fprintf(stderr, "[info] rac4: co-op: seat %d has lost the others\n", s.own);
        s.alone = 1;
        rac4_coop.ask = RAC4_COOP_ASK_LOST;
    }

    return s.phase != LEAVING;
}

/* What this player sees of the others (coop_look.h). `waiting`: the seats the game stands still for. */
static void show_others(unsigned waiting) {
    const unsigned here = s.alone ? 1u << s.own : s.link->here(), taken = seated();

    /* Over the game itself: the pages and scenes are the same for all. */
    rac4_coop.active = (s.phase == RUNNING || s.meeting) && GREF(int32_t, GAME_MODE) == MODE_PLAY;
    rac4_coop.own = s.own;
    rac4_coop.waiting = waiting;
    rac4_coop.lost = !(here >> s.own & 1u);
    rac4_coop.seconds = -1;

    for (int i = 0; i < COOP_SEATS; i++) {
        struct rac4_coop_seat* seat = &rac4_coop.seats[i];
        const gaddr hero = rac4_coop.active ? mp_hero(i) : 0;
        const char* name = rac4_coop_name(i);

        seat->here = (int)(s.seats >> i & 1u);
        seat->seconds = -1;

        /* Who left keeps his name for the line that tells it. */
        if (name[0] != 0) {
            snprintf(seat->name, sizeof seat->name, "%s", name);
        }
        if (hero != 0) {
            seat->health = GREF(float, hero + HERO_HEALTH);
            seat->health_most = GREF(float, hero + HERO_MAX_HEALTH);
            seat->team = func_00498950(i);
        }

        seat->state = !(taken >> i & 1u)               ? RAC4_COOP_LEFT
                      : !(here >> i & 1u)              ? RAC4_COOP_RECONNECTING
                      : hero != 0 && seat->health <= 0 ? RAC4_COOP_DEAD
                                                       : RAC4_COOP_PLAYING;
    }
}

/* A pause in a wait for `seats` that began at `from`: until something comes, or, once it lasts, a blank with
 * the last picture, which keeps the window alive, and with the reason over it. A test counts its blanks: it
 * has none of these. */
static void rest(int64_t from, int ms, unsigned seats) {
    const int64_t took = openrac_net_ms() - from;

    if (s_test || took < STANDS_MS) {
        s.link->wait(ms);
        return;
    }
    if (took >= TELL_MS) {
        show_others(seats & ~(1u << s.own));
        rac4_coop_draw_standing(s.told_at != from);
        s.told_at = from;
    }

    /* Keep the window alive without advancing the sounds by a local frame. */
    const int64_t field = openrac_game_swap_audio_field(-1);

    openrac_game_vsync();
    openrac_game_swap_audio_field(field);
}

/* Everything that came, and the pieces that may go. */
static void pump(void) {
    static uint8_t bytes[COOP_STATE_MOST];
    int from, channel;
    size_t size;

    while ((size = s.link->receive(&from, &channel, bytes)) > 0) {
        if (from < 0 || from >= COOP_SEATS || from == s.own) {
            continue;
        }

        if (channel == COOP_INPUT) {
            coop_step_read(&s.step, from, bytes, size);
        } else if (channel == COOP_CONTROL) {
            take_control(from, bytes, size);
        } else if (channel == COOP_STATE) {
            take_state(from, bytes, size);
        }
    }

    if (s.phase == RUNNING) {
        follow_seats();
    }

    for (int i = 0; i < COOP_SEATS; i++) {
        while ((size = coop_pipe_piece(&s.out[i], bytes, openrac_net_ms())) > 0) {
            s.link->send(i, COOP_STATE, bytes, size);
        }
    }
}

/* --- The meeting --- */

static void start_ticks(uint32_t tick) {
    /* Each player's device would end the sounds at another tick. */
    openrac_game_sound_by_ticks(1);
    /* Start the fractional sample count together after loading the sound handles. */
    openrac_game_swap_audio_field(0);
    s.left = 0;
    coop_step_start(&s.step, s.run, s.seats, s.own, tick, s.delay);

    /* Losing a hero's controller pauses the campaign. Keep it connected across a host change.
     * coop_step_take rests every pad without a player. */
    s.pads = s.seats | ((1u << rac4_coop_heroes()) - 1u);
    s.meet = COOP_NO_END;
    memset(s.rounds, 0xFF, sizeof s.rounds);
    s.phase = RUNNING;
}

/* The most the handles of the sounds take (openrac_sound_handles_save). */
#define HANDLES_MOST 4096

/* The date the game reads until the next meeting (openrac_lib_clock): the host's at the last one. */
static uint32_t s_date[DATE_WORDS];

static int date_of_meeting(struct tm* out) {
    if (s.phase != RUNNING) {
        return 0;
    }

    memset(out, 0, sizeof *out);
    out->tm_sec = (int)s_date[0];
    out->tm_min = (int)s_date[1];
    out->tm_hour = (int)s_date[2];
    out->tm_mday = (int)s_date[3];
    out->tm_mon = (int)s_date[4];
    out->tm_year = (int)s_date[5];
    return 1;
}

static void take_date(void) {
    const time_t now = time(NULL);
    struct tm t;

#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    s_date[0] = (uint32_t)t.tm_sec;
    s_date[1] = (uint32_t)t.tm_min;
    s_date[2] = (uint32_t)t.tm_hour;
    s_date[3] = (uint32_t)t.tm_mday;
    s_date[4] = (uint32_t)t.tm_mon;
    s_date[5] = (uint32_t)t.tm_year;
}

/* The first copy a guest gets has the host's card before it. */
static void send_copy(int to, uint32_t* head, size_t words, const uint8_t* copy, size_t size) {
    size_t card_size = 0;
    uint8_t* card = NULL;

    if (!(s.carded >> to & 1u) && openrac_game_card_dir != NULL) {
        card = coop_card_pack(openrac_game_card_dir, &card_size);
    }

    uint8_t* both = card != NULL ? realloc(card, card_size + size) : NULL;

    if (both != NULL) {
        memcpy(both + card_size, copy, size);
        head[HEAD_WORDS - 1] = (uint32_t)card_size;
        send_long(to, SEND_COPY, head, words, both, card_size + size);
        free(both);
        s.carded |= 1u << to;
        return;
    }

    free(card);
    head[HEAD_WORDS - 1] = 0;
    send_long(to, SEND_COPY, head, words, copy, size);
}

/* Sends every guest what his memory lacks, and the handles of the sounds. */
static void meet_as_host(uint32_t tick, int64_t from) {
    /* The words before the copy: the tick, the date, the sizes of the handles and the card, the handles. */
    static uint32_t head[HEAD_WORDS + HANDLES_MOST / 4];
    uint32_t* const sounds = head + HEAD_WORDS;
    const uint32_t handles = (uint32_t)openrac_sound_handles_save(sounds, HANDLES_MOST);

    take_date();
    head[0] = tick;
    memcpy(head + 1, s_date, sizeof s_date);
    head[HEAD_WORDS - 2] = handles;

    const int level = level_now();
    uint8_t message[7] = {SAY_AT};

    memcpy(message + 1, &s.run, 4);
    message[5] = (uint8_t)level;
    message[6] = (uint8_t)(level >> 8);
    say(COOP_ALL, message, sizeof message);
    s.left = s.seats & ~(1u << s.host);

    while ((s.left &= seated()) != 0 && still_in()) {
        pump();

        for (int i = 0; i < COOP_SEATS; i++) {
            size_t size;

            if (!(s.left >> i & 1u) || s.theirs[i] == NULL || s.theirs[i][1] != s.run) {
                continue;
            }

            uint8_t* copy = coop_state_pack(s.theirs[i] + 2, &size);

            if (copy != NULL) {
                fprintf(stderr, "[info] rac4: co-op: seat %d gets %zu bytes\n", i, size);
                send_copy(i, head, HEAD_WORDS + (handles + 3) / 4, copy, size);
                free(copy);
            }

            free(s.theirs[i]);
            s.theirs[i] = NULL;
            s.left &= ~(1u << i);
        }

        if (s.left != 0) {
            rest(from, AGAIN_MS, s.left);
        }
    }

    /* The host's own sounds stop too: from here on every game hears of its sounds alike. */
    openrac_sound_handles_load(sounds, handles);
}

/* What a guest's meeting came to. */
enum met {
    MET,
    MET_NOT,  /* the game is over, or goes to another level */
    MET_ALONE /* the host left before he sent the copy: this one may be the next */
};

/* The two message words precede the tick, date and sizes written by meet_as_host. */
enum rac4_coop_end rac4_coop_restore(
    const uint8_t* copy, uint32_t size, const char* card_dir, uint32_t* tick
) {
    const size_t sounds = 8 + 4 * HEAD_WORDS;

    /* The memory copy must have at least one byte after the header. */
    if (size <= sounds) {
        return RAC4_COOP_NOT_ALIKE;
    }

    const uint32_t handles = word_of(copy + 4 * HEAD_WORDS);
    const uint32_t card = word_of(copy + 4 * HEAD_WORDS + 4);

    /* Bound the count before rounding it up to whole words. */
    if (handles > HANDLES_MOST) {
        return RAC4_COOP_NOT_ALIKE;
    }

    const size_t cards = sounds + (handles + 3u) / 4u * 4u;

    /* Subtract before adding the card size so a bad length cannot wrap. */
    if (cards >= size || card >= size - cards) {
        return RAC4_COOP_NOT_ALIKE;
    }

    /* Later copies can omit the card. Never write a received one to the player's own folder. */
    if (card != 0 && (card_dir == NULL || !coop_card_apply(card_dir, copy + cards, card))) {
        fprintf(stderr, "[error] rac4: co-op: cannot apply the host's card\n");
        return RAC4_COOP_CARD_FAILED;
    }

    const size_t before = cards + card;

    /* A partial restore cannot run the host's next tick. */
    if (!coop_state_apply(copy + before, size - before)) {
        fprintf(stderr, "[error] rac4: co-op: the host's copy does not fit this game\n");
        return RAC4_COOP_NOT_ALIKE;
    }

    /* The restored memory refers to the host's sound handles. */
    if (openrac_sound_handles_load(copy + sounds, handles) != 0) {
        fprintf(stderr, "[error] rac4: co-op: this game has not the host's sound banks\n");
        return RAC4_COOP_NOT_ALIKE;
    }

    *tick = word_of(copy + 8);
    memcpy(s_date, copy + 12, sizeof s_date);

    return RAC4_COOP_GOES_ON;
}

/* Takes the host's copy, and its tick. */
static enum met meet_as_guest(int64_t from, uint32_t* at) {
    static uint32_t sums[COOP_PAGES];
    int64_t said = openrac_net_ms();

    coop_state_sums(sums);
    say_here();
    send_long(s.host, SEND_SUMS, NULL, 0, sums, sizeof sums);

    for (;;) {
        pump();

        if (s.copy != NULL && word_of(s.copy + 4) == s.run) {
            break;
        }
        if (!still_in() || s.level != 0) {
            return MET_NOT;
        }
        if (!(seated() >> s.host & 1u)) {
            return MET_ALONE;
        }
        if (openrac_net_ms() - said >= HERE_MS) {
            said = openrac_net_ms();
            say_here();
        }
        if (s.again) {
            s.again = 0;
            send_long(s.host, SEND_SUMS, NULL, 0, sums, sizeof sums);
        }

        rest(from, AGAIN_MS, 1u << s.host);
    }

    const char* dir = s_cards.was != NULL ? s_cards.dir : NULL;
    const enum rac4_coop_end result = rac4_coop_restore(s.copy, s.copy_size, dir, at);

    free(s.copy);
    s.copy = NULL;

    /* Leave before meet can start the shared ticks with a different game. */
    if (result != RAC4_COOP_GOES_ON) {
        end_as(result);
        return MET_NOT;
    }

    return MET;
}

/* The host is gone: the lowest seat left takes over. */
static void next_host(void) {
    s.seats = (s.seats | 1u << s.own) & (seated() | 1u << s.own);

    for (s.host = 0; !(s.seats >> s.host & 1u); s.host++) {
    }

    fprintf(stderr, "[info] rac4: co-op: seat %d hosts now\n", s.host);
}

static void meet(uint32_t tick) {
    const int64_t from = openrac_net_ms();

    s.run++;
    /* What the sound library still owes the game comes first, in every game. */
    func_00157F98();

    if (s.joining != 0) {
        s.bye &= ~s.joining;
        s.seats = s.joining & (seated() | 1u << s.own);
        s.joining = 0;
    }

    enum met met = MET;

    s.meeting = 1;

    do {
        if (met == MET_ALONE) {
            next_host();
        }
        if (s.own == s.host) {
            meet_as_host(tick, from);
            met = MET;
        } else {
            met = meet_as_guest(from, &tick);
        }
    } while (met == MET_ALONE);

    s.meeting = 0;
    s.again = 0;

    if (s.phase == LEAVING) {
        return;
    }
    if (met == MET_NOT) {
        s.phase = LOADING;
        return;
    }
    if (s.joining != 0) {
        s.seats = s.joining;
        s.joining = 0;
    }

    start_ticks(tick);
    fprintf(
        stderr,
        "[info] rac4: co-op: seat %d starts run %u at tick %u, %lld ms at the meeting\n",
        s.own,
        s.run,
        tick,
        (long long)(openrac_net_ms() - from)
    );
}

/* --- The tick --- */

/* The buttons a question reads (a pad's bits are 0 while they are down). */
#define PAD_START 0x0008u
#define PAD_TRIANGLE 0x1000u
#define PAD_UP 0x0010u
#define PAD_DOWN 0x0040u
#define PAD_CROSS 0x4000u

/* This player's pad. While a question is up it answers that, and his hero stands. */
static struct coop_pad own_pad(void) {
    struct coop_pad pad = coop_pad_rest();

    openrac_game_pad(0, &pad.buttons, pad.analog);
    pad.speed = openrac_game_camera_speed;

    const unsigned down = ~(unsigned)pad.buttons & 0xFFFFu, fresh = down & ~s.pressed;

    s.pressed = down;

    if (rac4_coop.ask != RAC4_COOP_ASK_NONE && rac4_coop.active) {
        rac4_coop.presses |= ((fresh & PAD_UP) != 0 ? RAC4_COOP_PRESS_UP : 0u)
                             | ((fresh & PAD_DOWN) != 0 ? RAC4_COOP_PRESS_DOWN : 0u)
                             | ((fresh & PAD_CROSS) != 0 ? RAC4_COOP_PRESS_CHOOSE : 0u);
        s.hush = 1;
    } else if (down == 0) {
        s.hush = 0;
    }

    if (coop_step_wants(&s.step)) {
        rac4_coop_mouse_pad(&pad);
    }

    return s.hush ? coop_pad_rest() : pad;
}

/* The question is answered. */
static void take_answer(void) {
    const int answer = rac4_coop_take_answer();

    if (answer == RAC4_COOP_LEAVE) {
        end_as(
            rac4_coop.ask == RAC4_COOP_ASK_LOST ? RAC4_COOP_LINK_LOST : RAC4_COOP_LEFT_BY_CHOICE
        );
    } else if (answer == RAC4_COOP_GO_ON) {
        rac4_coop.ask = RAC4_COOP_ASK_NONE;
    }
}

static void wait_for_pads(void) {
    const int64_t from = openrac_net_ms();

    if (coop_step_missing(&s.step) == 0) {
        return;
    }

    s.stands = from;

    do {
        rest(from, 4, coop_step_missing(&s.step));
        pump();

        if (openrac_net_ms() - s.said >= AGAIN_MS) {
            send_pads();
        }
        if (openrac_net_ms() - from >= STRAYED_MS && s.own != s.host && s.at_run == s.run + 1
            && s.at_level != level_now()) {
            /* The host met at another level, to which this game did not go. */
            s.level = s.at_level;
            s.mission = -1;
            s.phase = LOADING;
            break;
        }
    } while (coop_step_missing(&s.step) != 0 && still_in());

    s.stands = 0;

    const int64_t took = openrac_net_ms() - from;

    s.waits++;
    s.felt += took >= FELT_MS;
    s.waited += took;
    s.waited_most = took > s.waited_most ? took : s.waited_most;
}

/* The sums of this tick's share of the memory; the guests tell the host each whole round. */
static void sum_memory(void) {
    const uint32_t tick = s.step.tick;
    const unsigned at = tick % SPREAD;
    const unsigned share = (COOP_PAGES + SPREAD - 1) / SPREAD;

    s.sums[at] = coop_state_check(at * share, (at + 1) * share);

    if (at != SPREAD - 1 || tick - s.step.seat[s.own].from < SPREAD) {
        return;
    }

    const uint32_t from = tick - at;

    if (s.own == s.host) {
        take_round(s.host, from, s.sums);
        return;
    }

    uint8_t message[9 + 4 * SPREAD] = {SAY_SUMS};

    memcpy(message + 1, &s.run, 4);
    memcpy(message + 5, &from, 4);
    memcpy(message + 9, s.sums, sizeof s.sums);
    say(s.host, message, sizeof message);
}

/* The pause menu hears every hero's pad, so it is the last to press who answered. When he quits, the menu
 * he leaves behind is closed by his pad, the same in every game. */
static void follow_menu(void) {
    const uint32_t tick = s.step.tick - 1;

    for (int i = 0; i < COOP_SEATS; i++) {
        const unsigned down = ~(unsigned)s.now[i].buttons;

        if ((down & ~s.down[i] & PAD_CROSS) != 0) {
            s.answered = i;
        }

        s.down[i] = down;
    }

    if (GREF(int32_t, GAME_MODE) != MODE_PAUSE) {
        s.quitter = -1;
    } else if (s.quitter >= 0 && tick >= s.step.seat[s.quitter].until && tick % 40 < 6) {
        s.now[s.quitter].buttons &= (uint16_t)~(tick / 40 % 2 == 0 ? PAD_START : PAD_TRIANGLE);
    }
}

static void run_tick(void) {
    /* A load takes everyone his own time. */
    if (GREF(int32_t, GAME_MODE) == MODE_LOADING || s.loads != rac4_program_loads()) {
        s.phase = LOADING;
        s.pads = s.seats;
        s.link->loads(1);
        return;
    }

    /* In the first of the two ticks between two pictures: who comes in begins with that one. */
    if (s.step.tick >= s.meet && GREF(int32_t, GAME_MODE) == MODE_PLAY
        && GREF(uint8_t, SECOND_TICK) == 0) {
        meet(s.step.tick);
    }
    if (s.phase != RUNNING) {
        return;
    }

    take_answer();

    if (s.phase != RUNNING) {
        return;
    }

    const struct coop_pad pad = own_pad();

    coop_step_sample(&s.step, &pad);
    send_pads();
    pump();
    wait_for_pads();

    if (s.phase != RUNNING) {
        return;
    }

    /* A blank's time is made up for in the next few: the others catch up a little in each. */
    if (coop_step_tune(&s.step)) {
        s.link->wait(AHEAD_MS);
        pump();
    }

    show_others(0);
    sum_memory();
    coop_step_take(&s.step, s.now);
    rac4_coop_mouse_tick(s.step.tick - 1, s.own, s.now);
    follow_menu();

    if (s.step.tick % 600 == 0) {
        fprintf(
            stderr,
            "[info] rac4: co-op: seat %d at tick %u, %lu blanks: %lu rounds alike, %lu apart; "
            "delay %d, waited %lu times, %lu felt, "
            "%lld ms, %lld at most\n",
            s.own,
            s.step.tick,
            s.blanks,
            s.same,
            s.other,
            s.step.delay,
            s.waits,
            s.felt,
            (long long)s.waited,
            (long long)s.waited_most
        );
        s.waits = s.felt = s.blanks = 0;
        s.waited = s.waited_most = 0;
    }
}

void rac4_coop_pads_read(void) {
    if (s.phase == OFF || !s.fresh) {
        return;
    }

    s.fresh = 0;

    if (s.phase == RUNNING) {
        run_tick();
    }

    if (s.phase != LOADING) {
        return;
    }

    for (int i = 0; i < COOP_SEATS; i++) {
        s.now[i] = coop_pad_rest();
    }

    /* The level is there: its first reading of the pads. */
    if (s.loads != rac4_program_loads() && rac4_in_level()
        && GREF(int32_t, GAME_MODE) != MODE_LOADING) {
        s.loads = rac4_program_loads();
        s.link->loads(0);
        meet(0);

        if (s.phase == RUNNING) {
            run_tick();
        }
    }
}

int rac4_coop_pad(int pad, uint16_t* buttons, uint8_t analog[4]) {
    if (!(s.pads >> pad & 1u)) {
        return 0;
    }

    *buttons = s.now[pad].buttons;
    memcpy(analog, s.now[pad].analog, 4);
    return 1;
}

int rac4_coop_motor(int pad) {
    return pad == s.own ? 0 : -1;
}

int rac4_coop_skin(int seat) {
    return s.phase != OFF && seat >= 0 && seat < COOP_SEATS ? s.look[seat] : -1;
}

uint32_t rac4_coop_ms(void) {
    /* A tick is 1/60 s: 50 ms are three. */
    return 1u + (uint32_t)((uint64_t)s.step.tick * 50u / 3u);
}

float rac4_coop_camera_speed(int player) {
    return player >= 0 && player < COOP_SEATS ? s.now[player].speed : 1.0f;
}

/* --- The way in --- */

static void (*s_previous)(unsigned frame);

/* The save in use (D_00171948): the card, and in the card's record the slot that autosaves go to. */
#define SAVE_JOB 0x00171948u
#define SAVE_JOB_CARD 0x1B0u
#define SAVE_JOB_SLOT 0x18u

/* The host's saved game in `slot` is unpacked, as the game's Load does it. */
static int load_save(int slot) {
    const gaddr room = save_room();
    char path[1200];
    uint32_t size = 0;

    if (openrac_game_card_dir == NULL || slot >= RAC4_SAVE_SLOTS) {
        return 0;
    }

    snprintf(path, sizeof path, "%s/%s/save%d.bin", openrac_game_card_dir, RAC4_SAVE_FOLDER, slot);

    FILE* file = fopen(path, "rb");

    if (file != NULL) {
        size = (uint32_t)fread(G(room), 1, RAC4_SAVE_SIZE, file);
        fclose(file);
    }
    if (!rac4_save_whole(G(room), size)) {
        return 0;
    }

    func_004660F8(room);
    GREF(int32_t, SAVE_JOB + SAVE_JOB_CARD) = 0;
    GREF(int16_t, SAVE_JOB + SAVE_JOB_SLOT) = (int16_t)slot;

    return 1;
}

/* A guest from the staging room, before he loads his first level: the host's progress. Returns 0 while it
 * is not there. */
static int take_progress(void) {
    if (s.progress == NULL) {
        pump();
    }
    if (s.progress == NULL) {
        const unsigned others = seated() & ~(1u << s.own);

        if (others == 0) {
            s.phase = RUNNING;
            end_as(RAC4_COOP_LINK_LOST);
            return 0;
        }
        for (; !(others >> s.host & 1u); s.host = (s.host + 1) % COOP_SEATS) {
        }

        if (openrac_net_ms() - s.asked >= HERE_MS) {
            uint8_t message[5] = {SAY_ASK};

            s.asked = openrac_net_ms();
            memcpy(message + 1, &s.who[s.own], 4);
            say(s.host, message, sizeof message);
        }

        return 0;
    }

    s.level = (int32_t)word_of(s.progress + 8);
    s.mission = (int32_t)word_of(s.progress + 12);
    memcpy(G(save_room()), s.progress + 16, RAC4_SAVE_SIZE);
    free(s.progress);
    s.progress = NULL;

    if (!rac4_coop_level_known(s.level)
        || !rac4_save_whole(G(save_room()), RAC4_SAVE_SIZE)) {
        fprintf(stderr, "[error] rac4: co-op: the host's progress cannot be read\n");
        s.phase = RUNNING;
        end_as(RAC4_COOP_NOT_ALIKE);
        return 0;
    }

    func_004660F8(save_room());
    return 1;
}

/* Asks the game for the level that was agreed on. */
static void go_to_level(void) {
    /* A test peer can supply a number inside the range with no program on disc. */
    if (!rac4_coop_level_known(s.level) || RAC4_HERE(int32_t, CHANGE_PENDING) != 0
        || (s.dressed && s.own != s.host && !take_progress())) {
        return;
    }

    fprintf(
        stderr,
        "[info] rac4: co-op: seat %d goes to level %d, mission %d\n",
        s.own,
        s.level,
        s.mission
    );
    /* The multiplayer menus' program loads a map as online games do, and would wait for its players. */
    RAC4_HERE(int32_t, MULTIPLAYER) = 0;
    s.went[0] = s.level;
    s.went[1] = s.mission;

    if (s.dressed && s.own == s.host) {
        if (s.save < 0) {
            /* A new campaign: nothing of one played before it. The game keeps its settings through this. */
            func_004661D8();
        } else if (!load_save(s.save)) {
            fprintf(stderr, "[error] rac4: co-op: the saved game %d cannot be read\n", s.save);
            s.phase = RUNNING;
            end_as(RAC4_COOP_NOT_ALIKE);
            return;
        }

        for (int i = 0; i < COOP_SEATS; i++) {
            if (i != s.own && s.seats >> i & 1u) {
                send_progress(i);
            }
        }

        pump();
    }

    s.phase = LOADING;
    s.pads = s.seats;
    s.loads = rac4_program_loads();
    s.link->loads(1);

    /* What the first two wear; the others' is only drawn (rac4_coop_skin). Who chose nothing wears the
     * campaign's newest armour, which it puts on by itself. */
    for (int i = 0; s.dressed && i < 2; i++) {
        const gaddr worn = i == 0 ? FIRST_SKIN : SECOND_SKIN;

        if (s.look[i] > 0) {
            GREF(int16_t, worn) = (int16_t)s.look[i];
        } else if (GREF(int16_t, worn) >= ARMOURS) {
            GREF(int16_t, worn) = GREF(int16_t, ARMOUR);
        }
    }

    s.save = -1;
    s.dressed = 0;
    RAC4_HERE(int32_t, DIFFICULTY) = s.difficulty;
    func_0045CA60(s.level, 0, s.mission);
    s.level = 0;
}

static int s_end; /* until it is taken */

static void begin(const struct coop_link* link, const struct rac4_coop_plan* plan) {
    for (int i = 0; i < COOP_SEATS; i++) {
        free(s.out[i].bytes);
        free(s.in[i].bytes);
        free(s.theirs[i]);
    }

    free(s.copy);
    free(s.progress);
    memset(&s, 0, sizeof s);
    rac4_coop_mouse_reset();
    s.link = link;
    s.own = plan->own;
    s.host = plan->host;
    s.seats = plan->seats;
    s.level = plan->level;
    s.mission = plan->mission;
    s.save = plan->slot;
    s.quitter = -1;
    s.dressed = 1;
    memcpy(s.look, plan->look, sizeof s.look);
    s.difficulty = plan->difficulty;
    s.delay = FIRST_DELAY;
    s.meet = COOP_NO_END;
    s.who[s.own] = (uint32_t)openrac_net_ms() * 2654435761u | 1u;
    s_end = RAC4_COOP_GOES_ON;
    take_requests(1);
    own_cards(s.own != s.host);
}

int rac4_coop_start(const struct rac4_coop_plan* plan) {
    const struct coop_link* link = coop_link_room();
    const unsigned every = (1u << COOP_SEATS) - 1u;

    /* Reject an unusable plan before taking the players' pads. */
    if (link == NULL || s.phase != OFF || !rac4_coop_level_known(plan->level) || plan->own < 0
        || plan->host < 0 || plan->seats > every || !(plan->seats >> plan->own & 1u)
        || !(plan->seats >> plan->host & 1u)) {
        return 0;
    }

    begin(link, plan);
    return 1;
}

void rac4_coop_leave(void) {
    end_as(RAC4_COOP_LEFT_BY_CHOICE);
}

int rac4_coop_take_end(void) {
    const int end = s_end;

    s_end = RAC4_COOP_GOES_ON;
    return end;
}

/* A test's room: all are there, so the host says the level. */
static struct {
    int level, mission, seats;
} s_plan;

static void start_test(void) {
    if (s_plan.seats == 0 || s.own != s.host || s.link->here() != (1u << s_plan.seats) - 1u) {
        return;
    }

    s.seats = (1u << s_plan.seats) - 1u;
    s.level = s_plan.level;
    s.mission = s_plan.mission;
    s_plan.seats = 0;

    const uint8_t message[7] =
        {SAY_LEVEL,
         (uint8_t)s.seats,
         (uint8_t)s.delay,
         (uint8_t)s.level,
         (uint8_t)(s.level >> 8),
         (uint8_t)s.mission,
         (uint8_t)(s.mission >> 8)};

    say(COOP_ALL, message, sizeof message);
}

static void on_frame(unsigned frame) {
    if (s_previous != NULL) {
        s_previous(frame);
    }

    s.fresh++;
    s.blanks++;

    if (s_plan.seats != 0 || (s_plan.level != 0 && s.phase == OFF && s.level == 0)) {
        if (frame >= TEST_FRAME) {
            pump();
            start_test();
        }
    }

    if (s.phase == LEAVING && s.loads != rac4_program_loads()) {
        s.phase = OFF;
        s_end = s.end;
        take_requests(0);
        own_cards(0);
    }

    go_to_level();
}

void rac4_coop_install(void) {
    const char* test = openrac_env_string("OPENRAC_RAC4_COOP");
    int port = 0, ms = 0, lost = 0;

    openrac_lib_clock = date_of_meeting;
    s_previous = openrac_game_on_frame;
    openrac_game_on_frame = on_frame;
    s.meet = COOP_NO_END;

    /* room: a test plays through a server, and counts its blanks. */
    s_test = test != NULL && strcmp(test, "room") == 0;

    /* PORT:SEAT:SEATS:LEVEL:MISSION:DELAY[:MS:LOST] */
    /* A local test needs a playable destination before it can wait for its peers. */
    if (test == NULL
        || sscanf(
               test,
               "%d:%d:%d:%d:%d:%d:%d:%d",
               &port,
               &s.own,
               &s_plan.seats,
               &s_plan.level,
               &s_plan.mission,
               &s.delay,
               &ms,
               &lost
           ) < 6
        || s.own < 0 || s.own >= COOP_SEATS || s_plan.seats < 1 || s_plan.seats > COOP_SEATS
        || !rac4_coop_level_known(s_plan.level)) {
        s_plan.seats = s_plan.level = 0;
        return;
    }

    s_test = 1;
    s.save = s.quitter = -1;
    rac4_coop_mouse_reset();
    s.link = coop_link_test(port, s.own, s_plan.seats, ms, lost);

    if (s.link == NULL) {
        fprintf(stderr, "[error] rac4: co-op: no test link\n");
        s_plan.seats = s_plan.level = 0;
    } else {
        own_cards(s.own != s.host);
    }
}
