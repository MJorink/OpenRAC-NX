/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The campaign online, step by step: every computer runs the same level from the same pads, so a tick
 * runs only once every player's pad for it is there. A pad is played `delay` ticks after it was read, the
 * time it needs to reach the others. Each packet repeats every tick of the sender's that somebody has not
 * answered yet, so a lost packet costs nothing but time.
 *
 * No game memory and no network here: the caller reads the pads, carries the packets and runs the game.
 * One thread. */
#ifndef OPENRAC_RAC4_COOP_STEP_H
#define OPENRAC_RAC4_COOP_STEP_H

#include <stddef.h>
#include <stdint.h>

#define COOP_SEATS 4
/* Ticks kept of each pad: 17 seconds, for a player who catches up from a copy of the game. */
#define COOP_KEPT 1024u
/* The ticks one packet carries at most, and its bytes. */
#define COOP_SENT 24
#define COOP_PAD_BYTES 16
#define COOP_HEAD_BYTES 32
#define COOP_INPUT_MOST (COOP_HEAD_BYTES + COOP_SENT * COOP_PAD_BYTES)
#define COOP_DELAY_MOST 20
/* The end of a seat that is still played. */
#define COOP_NO_END 0xFFFFFFFFu

/* What one player holds for one tick. */
struct coop_pad {
    uint16_t buttons;  /* active low, as the pad reports them */
    uint8_t analog[4]; /* right x, y, left x, y; 0x80 at rest */
    float speed;       /* the camera's speed for the right stick, 1 the game's own */
    int16_t look[2];   /* the mouse's turn, in the caller's own unit */
    uint16_t flags;
};

struct coop_step {
    uint32_t session; /* packets of another one are dropped */
    int own;          /* this computer's seat */
    int delay;
    uint32_t tick;  /* the next one to run */
    int calm, rest; /* coop_step_tune's: looks with pads to spare, and ticks until the next look */

    struct coop_seat {
        /* The ticks it plays: from `from`, before `until`. Outside its pad rests and nobody waits for it. */
        uint32_t from, until;
        uint32_t have;     /* its pads before this tick are here */
        uint32_t answered; /* our pads before this tick are there */
        int margin;        /* of them, those it had not played yet, in its last packet */
        int low[2];        /* the two lowest margins since coop_step_tune last looked */
        struct coop_pad pads[COOP_KEPT];
    } seat[COOP_SEATS];
};

/* A pad nobody touches. */
struct coop_pad coop_pad_rest(void);

/* A new run from tick `tick`, played by the seats of `seats` (a bit each). Their first `delay` ticks rest. */
void coop_step_start(
    struct coop_step* s, uint32_t session, unsigned seats, int own, uint32_t tick, int delay
);

/* Ticks between reading a pad and playing it. Every player has his own: the others need not know. */
void coop_step_delay(struct coop_step* s, int delay);

/* Reads this player's pad for the tick `delay` ahead of the next one. Ticks left out before it hold the
 * same pad without the mouse's turn; a tick that has its pad already keeps it. */
void coop_step_sample(struct coop_step* s, const struct coop_pad* pad);

/* Whether that tick has no pad yet: when it has, a turn of the mouse waits for the next one. */
int coop_step_wants(const struct coop_step* s);

/* The seats whose pads for the next tick are missing, a bit each; 0 when it can run. */
unsigned coop_step_missing(const struct coop_step* s);

/* The next tick's pads, and goes on to the one after it. Only when none is missing. */
void coop_step_take(struct coop_step* s, struct coop_pad pads[COOP_SEATS]);

/* `seat` plays no more from `tick` on. Returns 0 when this computer has run ticks past it with that pad
 * already, so that it needs a copy of the game. */
int coop_step_leave(struct coop_step* s, int seat, uint32_t tick);

/* `seat` plays from `tick` on, which must not have run yet: returns 0 when it has. */
int coop_step_join(struct coop_step* s, int seat, uint32_t tick);

/* Once a tick: makes the delay as short as the line allows. Longer when this player's pads come too late
 * twice in half a second, shorter when five seconds went with two to spare. Returns 1 when this
 * computer runs ahead of the others, who then wait for it less when it pauses a moment. */
int coop_step_tune(struct coop_step* s);

/* Writes the packet for the others. Returns its size, 0 when `room` is too small. */
size_t coop_step_write(const struct coop_step* s, uint8_t* out, size_t room);

/* Takes a packet of `seat`. Returns 0 for one that is broken, of another run or a stranger's. */
int coop_step_read(struct coop_step* s, int seat, const uint8_t* in, size_t size);

#endif
