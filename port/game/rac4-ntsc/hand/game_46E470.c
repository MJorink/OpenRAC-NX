/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The step of a moby's animations, in C (hand-written assembly in the original; its work is part of
 * Up Your Arsenal's func_003C6FE0). In tables/ps2_float.tsv. */
#include "common.h"

/* A playing sequence. The moby holds the first one itself, at +0x40. */
typedef struct Playing {
    u8 *sequence;         /* 0x00: its frame count at +0x10, a word per frame from +0x20 */
    f32 time;             /* 0x04: the frame and how far through it */
    f32 speed;            /* 0x08: in ticks; no step when its bits are 0 */
    s16 ticks;            /* 0x0C: how long the frame lasts */
    u8 pad0E[2];
    struct Playing *next; /* 0x10 */
    u8 pad14;
    u8 flags;             /* 0x15: 2 went past an end, 0x10 stops there, 0x20 stepped */
} Playing;

/* A layer that is mixed over them. */
typedef struct Layer {
    u8 pad00[0x10];
    struct Layer *next; /* 0x10 */
    u8 pad14[4];
    f32 weight;         /* 0x18 */
    f32 fade;           /* 0x1C: taken from the weight each step; negative while it comes in */
} Layer;

typedef struct {
    u8 pad00[0x20];
    s8 state;       /* 0x20 */
    u8 pad21[0x10];
    s8 held;        /* 0x31 */
    u8 pad32[0xE];
    Playing first;  /* 0x40, whose next is the list of layers' place too */
} Moby;

extern void func_0046F448(void *moby); /* drops the layers */
extern void func_0046F068(void *layer); /* gives a layer back */

#define WENT_PAST 2
#define STOPS 0x10
#define STEPPED 0x20

static s32 bits(f32 f) {
    union {
        f32 f;
        s32 i;
    } u;

    u.f = f;
    return u.i;
}

/* What is behind the point: 1.5 * 2^23 less x has no room for it. */
static f32 fraction(f32 x) {
    f32 whole = (-12582912.0f - x) - -12582912.0f * 1.0f;

    return whole + x * 1.0f;
}

/* Moves one sequence on by its speed. */
static void step(Playing *p) {
    f32 time = p->time;
    f32 length = (f32)p->ticks;
    u16(*first)[2] = (u16(*)[2])(p->sequence + 0x20);
    u16(*last)[2] = first + (p->sequence[0x10] - 1);
    u16(*frame)[2] = first + (s32)time;
    u32 flags = (p->flags & ~WENT_PAST) | STEPPED;
    u32 ticks = (*frame)[0];
    f32 now = p->speed * 1.0f + fraction(time) * length;
    f32 rest = fraction(now);
    s32 left = (s32)now;
    s32 at_wrap = 0;

    if (bits(p->speed) >= 0) {
        for (;;) {
            if ((flags & STOPS) && frame == last) {
                goto at_end;
            }
            if (left - (s32)ticks < 0) {
                break;
            }
            left -= ticks;
            if (frame != last) {
                frame++;
            } else {
                /* A saturated speed can take billions of steps. Two visits to the same end
                 * measure a full cycle. Skip only whole cycles, keeping the fractional tick.
                 * An all-zero loop would never advance, so leave that sequence as it was. */
                if (flags & WENT_PAST) {
                    s32 period = at_wrap - left;
                    if (period == 0) {
                        return;
                    }
                    left %= period;
                }
                at_wrap = left;
                flags |= WENT_PAST;
                frame = first;
            }
            ticks = (*frame)[0];
        }
    } else {
        if (bits(rest) < 0) {
            left--;
            rest = rest + 1.0f;
        }
        while (left < 0) {
            if (flags & STOPS) {
                if (frame == first) {
                    goto at_end;
                }
                /* The length of the frame it leaves, not of the one it enters. */
                left += ticks;
                frame--;
                ticks = (*frame)[0];
            } else {
                if (frame != first) {
                    frame--;
                } else {
                    if (flags & WENT_PAST) {
                        s32 period = left - at_wrap;
                        if (period == 0) {
                            return;
                        }
                        /* We still owe the step into the last frame. Keep -period..-1
                         * even for an exact multiple, without negating INT_MIN. */
                        left = (left + 1) % period - 1;
                    }
                    at_wrap = left;
                    flags |= WENT_PAST;
                    frame = last;
                }
                ticks = (*frame)[0];
                left += ticks;
            }
        }
    }
    goto set;

at_end:
    flags |= WENT_PAST;
    left = 0;
    rest = 0.0f;

set:
    p->flags = flags;
    p->ticks = ticks;
    p->time = (f32)(s32)((u32)((u8 *)frame - (u8 *)first) >> 2) + ((f32)left + rest) / (f32)(s32)ticks;
}

/* Moves a moby's sequences on, then fades its layers: one that is through is given back, one that came in
 * whole stays. */
void func_0046E470(u8 *object) {
    Moby *moby = (Moby *)object;
    Playing *p;
    Layer **link;
    Layer *layer;

    if (moby->first.next != 0 && (moby->state < 0 || moby->held == 0)) {
        func_0046F448(moby);
    }

    for (p = &moby->first; p != 0; p = p->next) {
        if (bits(p->speed) != 0) {
            step(p);
        }
    }

    link = (Layer **)&moby->first.next;
    layer = *link;
    while (layer != 0) {
        f32 fade = layer->fade;
        f32 weight = layer->weight - fade;
        Layer *next = layer->next;

        if (bits(fade) > 0) {
            layer->weight = weight;
            if (bits(weight) <= 0) {
                *link = next;
                func_0046F068(layer);
                layer = *link;
                continue;
            }
        } else if (bits(fade) != 0) {
            layer->weight = weight;
            if (bits(weight - 1.0f) >= 0) {
                layer->weight = 1.0f;
                layer->fade = 0.0f;
            }
        }
        link = &layer->next;
        layer = next;
    }
}
