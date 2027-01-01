/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The list of the mobys to update, in C: hand-written assembly in the original
 * (src/overlays/shared/L00_005E3940.c), Up Your Arsenal's func_L00_005E3940
 * (rac3-pal/hand/levels_moby_draw_list.c) with a second list of noted mobys, 32 bits of flags and a byte
 * that keeps a moby in while it takes damage. It links the mobys near a camera, ordered by class slot, and
 * notes the groups and chosen mobys in the scratchpad. */
#include "common.h"
#include "vu0.h"

/* A moby, 0x100 bytes: only what this routine reads. */
typedef struct {
    u8 pad00[0x10];
    vu0_f4 pos;
    s8 state;       /* 0x20: negative when dead, -1 ends the array */
    s8 group;       /* 0x21: negative when in none */
    u8 slot;        /* 0x22: the class's list */
    u8 pad23[5];
    u32 next;       /* 0x28: the list's link */
    s8 damage;      /* 0x2C: its damage record, negative for none */
    u8 pad2D[3];
    u8 drawDist;    /* 0x30: 255 for any distance */
    u8 always;      /* 0x31 */
    u8 pad32[2];
    u32 flags;      /* 0x34 */
    u8 pad38[0xC8];
} Moby;

typedef struct {
    u32 head, tail;
} List;

extern vu0_f4 D_L00_0022DC40[4]; /* the cameras' positions */
extern u32* D_0021DDA4;      /* points to the number of cameras */
extern u32 D_L00_00222454;       /* the moby array */
extern u32 D_L00_002224A0;       /* number of groups */
extern s16* D_L00_00269DA0[];    /* per group: its mobys, the last with bit 15 set */
extern u32 D_L00_0026A7E0[];     /* out: the mobys with NOTED, ended by 0 */
extern u32 D_L00_0026AFE0[];     /* out: those with NOTED_TOO */

#define SPR_LISTS ((List*)0x70000000)  /* one list per class slot */
#define SPR_NOTED ((u16*)0x70000800)   /* indices of the noted mobys */
#define SPR_GROUPS ((u8*)0x70000D00)   /* 1 for a group to add whole */
#define SPR_NOTED_TOO ((u16*)0x70000F00)
#define LIST_COUNT 0xF0

#define LEFT_OUT 2          /* flags: never in the list */
#define NOTED 0x1000
#define LEFT_OUT_NOTED 0x20000
#define NOTED_TOO 0x100000

static Moby* moby_at(u32 at) {
    return (Moby*)at;
}

/* The store ignores the low two bits of the address, as sw does. */
static void set_next(u32 moby, u32 next) {
    *(u32*)((moby + 0x28) & ~3u) = next;
}

/* Appends `moby` to its class slot's list. */
static void list_append(u32 slot, u32 moby) {
    List* list = &SPR_LISTS[slot];
    u32 tail = list->tail;

    list->tail = moby;
    if (tail != 0) {
        set_next(tail, moby);
    } else {
        list->head = moby;
    }
}

/* The squared distance from `pos` to `camera`. */
static f32 distance_squared(vu0_f4 pos, vu0_f4 camera, f32 one) {
    f32 x = pos.x - camera.x;
    f32 y = pos.y - camera.y;
    f32 z = pos.z - camera.z;

    x = x * x;
    y = y * y;
    z = z * z;
    return x + y + one * z;
}

/* Is `moby` within its draw distance of any camera? */
static s32 in_range(Moby* moby, const vu0_f4* cameras, s32 count) {
    f32 one = 0.0f + 1.0f;
    vu0_f4 pos = *(vu0_f4*)((u32)&moby->pos & ~15u);
    f32 nearest = distance_squared(pos, cameras[0], one);
    f32 reach = (f32)moby->drawDist;

    reach = reach * reach;
    if (count - 1 != 0) {
        f32 d1 = distance_squared(pos, cameras[1], one);
        f32 d2 = distance_squared(pos, cameras[2], one);
        f32 d3 = distance_squared(pos, cameras[3], one);

        nearest = fmin_asm(nearest, d1);
        if (count - 3 >= 0) {
            nearest = fmin_asm(nearest, d2);
            if (count - 3 != 0) {
                nearest = fmin_asm(nearest, d3);
            }
        }
    }

    reach = reach - nearest;

    /* The sign bit, as the routine tests it. */
    {
        union {
            f32 f;
            s32 i;
        } bits;

        bits.f = reach;
        return bits.i >= 0;
    }
}

/* Writes the addresses of the mobys whose indices are from `from` to `end`, and a 0. */
static void write_noted(u32* out, const u16* from, const u16* end, u32 base) {
    while (from != end) {
        *out++ = ((u32)*from++ << 8) + base;
    }
    *out = 0;
}

/* Builds the list of mobys to update and returns its head; *tail gets its last moby. */
u8* func_L00_005E3940(u32* tail_out) {
    vu0_f4 cameras[4];
    u32 base, at, head, tail;
    s32 count, index, i;
    u16* noted = SPR_NOTED;
    u16* noted_too = SPR_NOTED_TOO;

    for (i = 0; i < 4; i++) {
        cameras[i] = D_L00_0022DC40[i];
    }
    count = *D_0021DDA4;

    for (i = 0; i < 0x780 / 16; i++) {
        qzero((u32)SPR_LISTS + 16 * i);
    }
    for (i = 0; i < 0x400 / 16; i++) {
        qzero((u32)SPR_NOTED + 16 * i);
    }
    for (i = 0; i < 0x100 / 16; i++) {
        qzero((u32)SPR_GROUPS + 16 * i);
    }
    for (i = 0; i < 0x200 / 16; i++) {
        qzero((u32)SPR_NOTED_TOO + 16 * i);
    }

    /* Every moby of the array. */
    at = D_L00_00222454 - 0x100;
    index = -1;
    for (;;) {
        u32 linked = moby_at(at + 0x100)->next;
        Moby* moby;
        s32 state;
        u32 flags;

        at += 0x100;
        moby = moby_at(at);
        state = moby->state;
        index++;
        if (linked != 0) {
            moby->next = 0;
        }
        if (state < 0) {
            if (state != -1) {
                continue;
            }
            break;
        }

        flags = moby->flags;
        if (flags & LEFT_OUT) {
            /* The store is there either way; without the flag the next one is over it. */
            *noted = index;
            if (flags & LEFT_OUT_NOTED) {
                noted++;
            }
            continue;
        }

        if (moby->always == 0 && moby->drawDist != 255 && moby->damage < 0 &&
            !in_range(moby, cameras, count)) {
            continue;
        }

        SPR_GROUPS[moby->group] = 1;
        if (moby->group >= 0) {
            continue;
        }

        *noted = index;
        *noted_too = index;
        if (flags & NOTED) {
            noted++;
        }
        if (flags & NOTED_TOO) {
            noted_too++;
        }
        list_append(moby->slot, at);
    }

    /* The groups marked above, moby by moby. */
    base = D_L00_00222454;
    for (i = 0; (u32)SPR_GROUPS + i != (u32)SPR_GROUPS + D_L00_002224A0; i++) {
        s16* member;
        s32 entry = 0;

        if (SPR_GROUPS[i] == 0) {
            continue;
        }
        member = D_L00_00269DA0[i];
        while (entry >= 0) {
            u32 n, m, slot;
            Moby* moby;
            u32 flags;

            entry = *member++;
            n = entry & 0x7FFF;
            m = base + (n << 8);
            moby = moby_at(m);
            *noted = n;
            *noted_too = n;
            {
                s32 state = moby->state;

                flags = moby->flags;
                slot = moby->slot;
                if (state < 0 || (flags & LEFT_OUT)) {
                    continue;
                }
            }
            if (flags & NOTED) {
                noted++;
            }
            if (flags & NOTED_TOO) {
                noted_too++;
            }
            list_append(slot, m);
        }
    }

    /* The noted mobys' addresses. */
    write_noted(D_L00_0026A7E0, SPR_NOTED, noted, base);
    write_noted(D_L00_0026AFE0, SPR_NOTED_TOO, noted_too, base);

    /* The class lists, joined end to end. */
    head = 0;
    tail = 0;
    for (i = 0; i < LIST_COUNT; i++) {
        u32 first = SPR_LISTS[i].head;
        u32 last;

        if (first == 0) {
            continue;
        }
        last = SPR_LISTS[i].tail;
        if (head != 0) {
            set_next(tail, first);
            tail = last;
            set_next(last, 0);
        } else {
            head = first;
            tail = last;
            set_next(last, 0);
        }
    }

    *tail_out = tail;
    return (u8*)head;
}
