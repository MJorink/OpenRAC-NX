/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_step.h. A packet, little-endian:
 *
 *   u32 session, u32 first tick, u32 ticks (the pads that follow), u32 the sender's next tick to run,
 *   u32 answered[4]: the pads of each seat before this tick are here,
 *   then 16 bytes a tick: buttons u16, analog 4 u8, look 2 s16, flags u16, speed f32 */
#include "coop_step.h"

#include <string.h>

/* No packet came since the last look. */
#define MARGIN_NONE 1000
/* Ticks between two looks at the margins, and the calm ones before a shorter delay. */
#define LOOK_TICKS 30
#define LOOKS_CALM 10
/* One look adds so much at the most. */
#define DELAY_STEP 4

static void put(uint8_t** p, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) {
        *(*p)++ = (uint8_t)(v >> (8 * i));
    }
}

static uint32_t get(const uint8_t** p, int bytes) {
    uint32_t v = 0;

    for (int i = 0; i < bytes; i++) {
        v |= (uint32_t)*(*p)++ << (8 * i);
    }

    return v;
}

struct coop_pad coop_pad_rest(void) {
    return (struct coop_pad){.buttons = 0xFFFF, .analog = {0x80, 0x80, 0x80, 0x80}, .speed = 1.0f};
}

/* Whether `seat` plays `tick`. */
static int plays(const struct coop_seat* seat, uint32_t tick) {
    return tick >= seat->from && tick < seat->until;
}

void coop_step_start(
    struct coop_step* s, uint32_t session, unsigned seats, int own, uint32_t tick, int delay
) {
    memset(s, 0, sizeof *s);
    s->session = session;
    s->own = own;
    s->tick = tick;
    coop_step_delay(s, delay);

    for (int i = 0; i < COOP_SEATS; i++) {
        struct coop_seat* seat = &s->seat[i];
        const int in = seats >> i & 1;

        seat->from = in ? tick : COOP_NO_END;
        seat->until = COOP_NO_END;
        seat->have = seat->answered = tick;
        seat->low[0] = seat->low[1] = MARGIN_NONE;
    }
}

void coop_step_delay(struct coop_step* s, int delay) {
    s->delay = delay < 0 ? 0 : delay > COOP_DELAY_MOST ? COOP_DELAY_MOST : delay;
}

void coop_step_sample(struct coop_step* s, const struct coop_pad* pad) {
    struct coop_seat* own = &s->seat[s->own];
    const uint32_t last = s->tick + (uint32_t)s->delay;

    struct coop_pad held = *pad;

    /* The pad is the newest tick's; the mouse turned once, however many ticks hold the rest of it. */
    held.look[0] = held.look[1] = 0;

    for (; own->have <= last; own->have++) {
        own->pads[own->have % COOP_KEPT] = own->have == last ? *pad : held;
    }
}

int coop_step_wants(const struct coop_step* s) {
    return s->seat[s->own].have <= s->tick + (uint32_t)s->delay;
}

unsigned coop_step_missing(const struct coop_step* s) {
    unsigned missing = 0;

    for (int i = 0; i < COOP_SEATS; i++) {
        if (plays(&s->seat[i], s->tick) && s->seat[i].have <= s->tick) {
            missing |= 1u << i;
        }
    }

    return missing;
}

void coop_step_take(struct coop_step* s, struct coop_pad pads[COOP_SEATS]) {
    for (int i = 0; i < COOP_SEATS; i++) {
        const struct coop_seat* seat = &s->seat[i];

        pads[i] = plays(seat, s->tick) ? seat->pads[s->tick % COOP_KEPT] : coop_pad_rest();
    }

    s->tick++;
}

int coop_step_leave(struct coop_step* s, int seat, uint32_t tick) {
    const int late = s->tick > tick && s->seat[seat].from < s->tick && s->seat[seat].until > tick;

    s->seat[seat].until = tick;
    return !late;
}

int coop_step_join(struct coop_step* s, int seat, uint32_t tick) {
    if (tick < s->tick) {
        return 0;
    }

    s->seat[seat].from = tick;
    s->seat[seat].until = COOP_NO_END;
    s->seat[seat].have = tick;
    s->seat[seat].answered = s->seat[s->own].have;
    return 1;
}

int coop_step_tune(struct coop_step* s) {
    int low = MARGIN_NONE, theirs = MARGIN_NONE, ours = MARGIN_NONE;

    for (int i = 0; i < COOP_SEATS; i++) {
        struct coop_seat* seat = &s->seat[i];

        if (i == s->own || !plays(seat, s->tick)) {
            continue;
        }

        low = seat->low[1] < low ? seat->low[1] : low;
        ours = seat->margin < ours ? seat->margin : ours;

        const int spare = (int)(seat->have - s->tick);

        theirs = spare < theirs ? spare : theirs;
    }

    if (s->rest > 0) {
        s->rest--;
    } else {
        s->rest = LOOK_TICKS;

        for (int i = 0; i < COOP_SEATS; i++) {
            s->seat[i].low[0] = s->seat[i].low[1] = MARGIN_NONE;
        }

        s->calm = low >= 3 && low != MARGIN_NONE ? s->calm + 1 : 0;

        if (low < 1) {
            coop_step_delay(s, s->delay + (1 - low < DELAY_STEP ? 1 - low : DELAY_STEP));
            /* What is under way still says the old delay. */
            s->rest = 2 * LOOK_TICKS;
        } else if (s->calm >= LOOKS_CALM) {
            coop_step_delay(s, s->delay - (low - 1) / 2);
            s->calm = 0;
        }
    }

    return ours != MARGIN_NONE && theirs != MARGIN_NONE && ours - theirs >= 3;
}

size_t coop_step_write(const struct coop_step* s, uint8_t* out, size_t room) {
    const struct coop_seat* own = &s->seat[s->own];
    uint32_t first = own->have;

    /* From the oldest tick that a player still in the game has not answered. */
    for (int i = 0; i < COOP_SEATS; i++) {
        const struct coop_seat* seat = &s->seat[i];

        if (i != s->own && seat->from != COOP_NO_END && seat->until > s->tick
            && seat->answered < first) {
            first = seat->answered;
        }
    }

    /* What is no longer kept cannot be sent. */
    if (own->have - first > COOP_KEPT) {
        first = own->have - COOP_KEPT;
    }

    const uint32_t count = own->have - first > COOP_SENT ? COOP_SENT : own->have - first;
    const size_t size = COOP_HEAD_BYTES + (size_t)count * COOP_PAD_BYTES;
    uint8_t* p = out;

    if (room < size) {
        return 0;
    }

    put(&p, s->session, 4);
    put(&p, first, 4);
    put(&p, count, 4);
    put(&p, s->tick, 4);

    for (int i = 0; i < COOP_SEATS; i++) {
        put(&p, s->seat[i].have, 4);
    }

    for (uint32_t t = first; t != first + count; t++) {
        const struct coop_pad* pad = &own->pads[t % COOP_KEPT];
        uint32_t speed;

        memcpy(&speed, &pad->speed, 4);
        put(&p, pad->buttons, 2);

        for (int i = 0; i < 4; i++) {
            put(&p, pad->analog[i], 1);
        }

        put(&p, (uint16_t)pad->look[0], 2);
        put(&p, (uint16_t)pad->look[1], 2);
        put(&p, pad->flags, 2);
        put(&p, speed, 4);
    }

    return size;
}

int coop_step_read(struct coop_step* s, int seat, const uint8_t* in, size_t size) {
    const uint8_t* p = in;

    if (seat < 0 || seat >= COOP_SEATS || seat == s->own || size < COOP_HEAD_BYTES
        || get(&p, 4) != s->session) {
        return 0;
    }

    struct coop_seat* from = &s->seat[seat];
    const uint32_t first = get(&p, 4), count = get(&p, 4), tick = get(&p, 4);

    if (count > COOP_SENT || size != COOP_HEAD_BYTES + (size_t)count * COOP_PAD_BYTES) {
        return 0;
    }

    for (int i = 0; i < COOP_SEATS; i++) {
        const uint32_t answered = get(&p, 4);

        /* Never more than was sent, and never back: packets overtake each other. */
        if (i != s->own || answered > s->seat[i].have || answered < from->answered) {
            continue;
        }

        const int margin = (int)(answered - tick);

        from->answered = answered;
        from->margin = margin;

        if (margin < from->low[0]) {
            from->low[1] = from->low[0];
            from->low[0] = margin;
        } else if (margin < from->low[1]) {
            from->low[1] = margin;
        }
    }

    for (uint32_t t = first; t != first + count; t++) {
        struct coop_pad pad;

        pad.buttons = (uint16_t)get(&p, 2);

        for (int i = 0; i < 4; i++) {
            pad.analog[i] = (uint8_t)get(&p, 1);
        }

        pad.look[0] = (int16_t)get(&p, 2);
        pad.look[1] = (int16_t)get(&p, 2);
        pad.flags = (uint16_t)get(&p, 2);

        const uint32_t speed = get(&p, 4);

        memcpy(&pad.speed, &speed, 4);

        /* A number that is none would end up in the camera of every game. */
        if (!(pad.speed >= 0.0f && pad.speed <= 100.0f)) {
            return 0;
        }

        /* In order, and not over ticks that have not run yet. */
        if (t == from->have && t - s->tick < COOP_KEPT) {
            from->pads[t % COOP_KEPT] = pad;
            from->have++;
        }
    }

    return 1;
}
