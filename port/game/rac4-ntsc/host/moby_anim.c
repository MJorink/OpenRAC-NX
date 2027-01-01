/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's joints: the hand-written routines that decode a sequence's frames, put the joints on
 * top of their parents and place a moby (libraries.tsv).
 *
 * The game works the joints of every moby out itself, in the scratchpad (docs/engine/formats/
 * LATER_GAMES.md 2.8 has the data's layout), with programs of VU0 that these routines start: 0x160
 * and 0x330 (decode, and decode over what is there), 0x620 (the sparse lists), 0x738 and 0x858
 * (joints to matrices) and 0xB58 (a moby's rows from its angles). Here each routine is a function
 * with the same results in the same places; the C around them runs as it is. */
#include <string.h>

#include "game/common/lib/ee_number.h"
#include "game/common/lib/vu0_sine.h"
#include "openrac/ee.h"
#include "openrac/guest.h"
#include "openrac/ps2float.h"

#define SCRATCH(offset) (0x70000000u + (gaddr)(offset))
#define HEAD SCRATCH(0x2000)   /* the channel data's head: counts, constant rows, orders, kinds */
#define FRAME SCRATCH(0x3000)  /* the frame it starts from; the next one is 0x800 behind */
#define CHAINED SCRATCH(0x2000) /* the chain's matrices, for the children */
#define JOINT_SIZE 0x40u
#define NO_PARENT 0x7F

/* A joint in the scratchpad: its rotation, scale and translation, and the rest translation, whose
 * last word has the parent and whether the joint is left alone. */
enum { ROTATION = 0x00, SCALE = 0x10, TRANSLATION = 0x20, REST = 0x30, PARENT = 0x3C, SKIPPED = 0x3D };

/* A scale of 1 as the joints hold it: values are 16 bits in a word's upper half, 0x1000 the one. */
#define SCALE_ONE 0x1p28f

void func_00470410(gaddr moby, int cells); /* moves a moby between the grid's cells */
void func_0046EDD8(gaddr moby);            /* moby_anim_eval: its joints' matrices */

/* Four numbers of the game's: a word that is a NaN to the host is large on the console. */
static void load(float to[4], gaddr from) {
    memcpy(to, G(from), 16);

    for (int i = 0; i < 4; ++i) {
        to[i] = openrac_ee_number(to[i]);
    }
}

/* `count` rows of four. */
static void load_rows(float (*to)[4], gaddr from, int count) {
    for (int i = 0; i < count; ++i) {
        load(to[i], from + 16u * (gaddr)i);
    }
}

static void store(gaddr to, const float from[4]) {
    memcpy(G(to), from, 16);
}

/* ---- The channel data ---- */

/* The stream of rows the orders pick from. The routine keeps the last four rows of each kind, and has
 * read row k + 2 when it makes order k. */
typedef struct Channels {
    gaddr constants, orders, kinds, whole, steps; /* what is read next */
    int count[3];                                 /* rows read, by kind: constant, steps, whole */
    float rows[3][4][8];
    float t;
} Channels;

enum { CONSTANT, STEPS, WHOLE };

static void begin(Channels* c, float t) {
    const uint8_t* head = G(HEAD);

    memset(c, 0, sizeof *c);
    c->constants = HEAD + 0x10u;
    c->orders = c->constants + 16u * head[3];
    c->kinds = c->orders + 8u * head[4];
    c->whole = FRAME;
    c->steps = FRAME + 16u * head[5];
    c->t = openrac_ee_number(t);
}

/* The next row of the stream: eight values, the two frames' blended. */
static void read_row(Channels* c) {
    const int code = GREF(int8_t, c->kinds++);
    const int kind = code == 0x00 ? CONSTANT : code == 0x18 ? WHOLE : STEPS;
    int32_t from[8], to[8];

    for (unsigned i = 0; i < 8; ++i) {
        /* The rows that both have, or start from. */
        if (kind != WHOLE) {
            from[i] = to[i] = GREF(int16_t, c->constants + 2u * i);
        }

        if (kind == STEPS) {
            from[i] = (int16_t)(from[i] + 4 * GREF(int8_t, c->steps + i));
            to[i] = (int16_t)(to[i] + 4 * GREF(int8_t, c->steps + 0x800u + i));
        } else if (kind == WHOLE) {
            from[i] = GREF(int16_t, c->whole + 2u * i);
            to[i] = GREF(int16_t, c->whole + 0x800u + 2u * i);
        }
    }

    c->constants += kind != WHOLE ? 16u : 0u;
    c->steps += kind == STEPS ? 8u : 0u;
    c->whole += kind == WHOLE ? 16u : 0u;

    float* row = c->rows[kind][c->count[kind]++ & 3];

    /* A value is the upper half of a word. */
    for (int i = 0; i < 8; ++i) {
        row[i] = (float)(from[i] * 65536) * (1.0f - c->t) + (float)(to[i] * 65536) * c->t;
    }
}

/* The value a byte of an order names: bits 0-1 the kind, 2-4 the column, 5-6 the row among the last four. */
static float value(const Channels* c, unsigned name) {
    return (name & 3u) == 3u ? 0.0f : c->rows[name & 3u][name >> 5 & 3u][name >> 2 & 7u];
}

/* The next order: two halves of four values, or of three and a joint's number. */
static const uint8_t* next_order(Channels* c, float a[4], float b[4]) {
    read_row(c);
    const uint8_t* order = G(c->orders);

    c->orders += 8u;

    for (int i = 0; i < 4; ++i) {
        a[i] = value(c, order[i]);
        b[i] = value(c, order[4 + i]);
    }

    return order;
}

/* 0x0046DC80, moby_anim_decode: a sequence's joints, t of the way from one frame to the next, as the
 * head in the scratchpad says: rotations for a run of joints, scales and translations for single
 * ones. A joint that comes twice keeps the later. */
void func_0046DC80(float t) {
    const uint8_t* head = G(HEAD);
    const int rotations = head[8], scales = head[9], translations = head[10];
    gaddr joint = SCRATCH(head[6] * JOINT_SIZE);
    Channels c;

    begin(&c, t);
    read_row(&c);
    read_row(&c);

    /* Two joints an order; with an odd count the last half goes to the joint behind. */
    for (int i = 0; i < rotations; ++i, joint += 2u * JOINT_SIZE) {
        float a[4], b[4];

        next_order(&c, a, b);
        store(joint + ROTATION, a);
        store(joint + JOINT_SIZE + ROTATION, b);
    }

    for (int i = 0; i < scales + translations; ++i) {
        const unsigned field = i < scales ? SCALE : TRANSLATION;
        float a[4], b[4];
        const uint8_t* order = next_order(&c, a, b);

        a[3] = b[3] = 0.0f;
        store(SCRATCH(order[3] * JOINT_SIZE) + field, a);
        store(SCRATCH(order[7] * JOINT_SIZE) + field, b);
    }
}

/* A joint's rotation blended over the one in place, the short way round, unless it is left alone. */
static void blend_rotation(gaddr joint, const float to[4], float weight) {
    /* moby_anim_choose_joints (0x0046DB80) marks those that a layer does not reach. */
    if (GREF(uint8_t, joint + SKIPPED) != 0) {
        return;
    }

    float q[4], dot = 0.0f;

    load(q, joint + ROTATION);

    for (int i = 0; i < 4; ++i) {
        dot += q[i] * to[i];
    }

    const float w = dot < 0.0f ? -weight : weight;

    for (int i = 0; i < 4; ++i) {
        q[i] = q[i] * (1.0f - weight) + to[i] * w;
    }

    store(joint + ROTATION, q);
}

/* Blends a sparse list over the scales or translations of the joints from `first` on: a joint the
 * list does not name goes towards a scale of 1, or its rest translation. */
static void blend_field(Channels* c, int orders, int first, int count, unsigned field, float weight) {
    float to[128][4];

    for (int i = first; i < first + count && i < 128; ++i) {
        const gaddr joint = SCRATCH((unsigned)i * JOINT_SIZE);

        load(to[i], joint + REST);

        if (field == SCALE) {
            to[i][0] = to[i][1] = to[i][2] = SCALE_ONE;
        }
    }

    for (int i = 0; i < orders; ++i) {
        float a[4], b[4];
        const uint8_t* order = next_order(c, a, b);

        memcpy(to[order[3] & 127], a, 12);
        memcpy(to[order[7] & 127], b, 12);
    }

    for (int i = first; i < first + count && i < 128; ++i) {
        const gaddr joint = SCRATCH((unsigned)i * JOINT_SIZE);
        float v[4];

        if (GREF(uint8_t, joint + SKIPPED) != 0) {
            continue;
        }

        load(v, joint + field);

        for (int k = 0; k < 3; ++k) {
            v[k] = v[k] * (1.0f - weight) + to[i][k] * weight;
        }

        v[3] *= 1.0f - weight;
        store(joint + field, v);
    }
}

/* 0x0046DEF8, moby_anim_decode_over: the same, blended by `weight` over the joints in place. */
void func_0046DEF8(float t, float weight) {
    const uint8_t* head = G(HEAD);
    const int first = head[6], count = head[7], rotations = head[8];
    Channels c;

    weight = openrac_ee_number(weight);
    begin(&c, t);
    read_row(&c);
    read_row(&c);

    for (int i = 0; i < rotations; ++i) {
        const gaddr joint = SCRATCH((unsigned)(first + 2 * i) * JOINT_SIZE);
        float a[4], b[4];

        next_order(&c, a, b);
        blend_rotation(joint, a, weight);
        blend_rotation(joint + JOINT_SIZE, b, weight);
    }

    blend_field(&c, head[9], first, count, SCALE, weight);
    blend_field(&c, head[10], first, count, TRANSLATION, weight);
}

/* ---- Joints to matrices ---- */

/* One row of three, `r` in terms of the parent's axes. */
static void turned(float out[4], const float parent[4][4], float x, float y, float z) {
    for (int i = 0; i < 4; ++i) {
        out[i] = parent[0][i] * x + parent[1][i] * y + parent[2][i] * z;
    }
}

/* 0x0046E0E0, moby_anim_chain: `count` joints in the scratchpad to matrices, parents first, each on top
 * of its parent's, in place and then to `out`. The rotations are not of unit length: the rows are
 * divided by the squared length. A joint's scale reaches its children when the parent byte's bit 7
 * is set, else only its own matrix has it. */
void func_0046E0E0(gaddr out, int count, gaddr joints) {
    static const float kIdentity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    (void)joints; /* always the scratchpad's start */

    if (count == 0) {
        return;
    }

    memcpy(G(CHAINED + NO_PARENT * JOINT_SIZE), kIdentity, sizeof kIdentity);

    for (int n = 0; n < count; ++n) {
        const gaddr joint = SCRATCH((unsigned)n * JOINT_SIZE);
        const uint8_t link = GREF(uint8_t, joint + PARENT);
        float q[4], scale[4], move[4], parent[4][4], rows[4][4], own[3][4];

        load(q, joint + ROTATION);
        load(scale, joint + SCALE);
        load(move, joint + TRANSLATION);
        memcpy(parent, G(CHAINED + (link & 0x7Fu) * JOINT_SIZE), sizeof parent);

        const float xx = q[0] * q[0], yy = q[1] * q[1], zz = q[2] * q[2], ww = q[3] * q[3];
        const float yz = q[1] * q[2], zx = q[2] * q[0], xy = q[0] * q[1];
        const float xw = q[0] * q[3], yw = q[1] * q[3], zw = q[2] * q[3];
        /* (A rotation of zeros: 1 over 0 is the largest number, and times the zeros it is 0.) */
        const float by =
            openrac_ee_number(openrac_ps2_div(1.0f, 0.5f * xx + 0.5f * yy + 0.5f * zz + 0.5f * ww));

        turned(rows[0], parent, 0.5f * xx - 0.5f * yy - 0.5f * zz + 0.5f * ww, xy - zw, zx + yw);
        turned(rows[1], parent, xy + zw, 0.5f * yy - 0.5f * xx - 0.5f * zz + 0.5f * ww, yz - xw);
        turned(rows[2], parent, zx - yw, yz + xw, 0.5f * zz - 0.5f * xx - 0.5f * yy + 0.5f * ww);
        turned(rows[3], parent, move[0] * 0x1p-16f, move[1] * 0x1p-16f, move[2] * 0x1p-16f);

        for (int i = 0; i < 4; ++i) {
            rows[3][i] += parent[3][i];

            for (int r = 0; r < 3; ++r) {
                rows[r][i] *= by;
                own[r][i] = rows[r][i] * (scale[r] * 0x1p-28f);
            }
        }

        /* The scale goes on to the children. */
        if ((link & 0x80u) != 0) {
            memcpy(rows, own, sizeof own);
        }

        memcpy(G(CHAINED + (unsigned)n * JOINT_SIZE), rows, sizeof rows);
        memcpy(G(joint), own, sizeof own);
        memcpy(G(joint + 0x30u), rows[3], sizeof rows[3]);
    }

    /* Retail sends them with the scratchpad's DMA. */
    if (out != SCRATCH(0)) {
        memcpy(G(out), G(SCRATCH(0)), (size_t)count * JOINT_SIZE);
    }
}

/* 0x0046E2F0, moby_anim_skin_matrices: `count` matrices times the class's inverse bind matrices of
 * three rows, into the scratchpad; the identity for a class with no joints. */
void func_0046E2F0(gaddr matrices, gaddr inverses, int count) {
    static const float kIdentity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    if (count == 0) {
        memcpy(G(SCRATCH(0)), kIdentity, sizeof kIdentity);
        return;
    }

    for (int n = 0; n < count; ++n) {
        float m[4][4], inverse[3][4], out[4][4];

        load_rows(m, matrices + (gaddr)n * JOINT_SIZE, 4);
        load_rows(inverse, inverses + (gaddr)n * 0x30u, 3);

        for (int r = 0; r < 4; ++r) {
            turned(out[r], m, inverse[0][r], inverse[1][r], inverse[2][r]);
        }

        for (int i = 0; i < 4; ++i) {
            out[3][i] += m[3][i];
        }

        memcpy(G(SCRATCH((unsigned)n * JOINT_SIZE)), out, sizeof out);
    }
}

/* ---- Where a moby is ---- */

/* The sine and cosine the program at 0xC60 works out, its angle folded as the console does. */
static const openrac_vu0_sine_program kSine = {
    .half_pi = 0x1.921fb6p+0f,
    .pi = 0x1.921fb6p+1f,
    .minus_pi = -0x1.921fb6p+1f,
    .series = {-0x1.555548p-3f, 0x1.110e7cp-7f, -0x1.9f643ep-13f, 0x1.5d3828p-19f},
    .order = OPENRAC_VU0_SINE_HALVES_EE,
};

/* rows = rows . m, row by row (0xB10). */
static void times(float rows[3][4], const float m[3][4]) {
    for (int r = 0; r < 3; ++r) {
        const float row[3] = {rows[r][0], rows[r][1], rows[r][2]};

        for (int i = 0; i < 4; ++i) {
            rows[r][i] = m[0][i] * row[0] + m[1][i] * row[1] + m[2][i] * row[2];
        }
    }
}

/* The program at 0xB58: the turns about x, y and z in this order, an angle of 0 left out (rac3-pal's
 * host/trig.c, rac3_euler_rows). */
static void euler_rows(float rows[3][4], const float angles[3]) {
    static const float kIdentity[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

    memcpy(rows, kIdentity, sizeof kIdentity);

    for (int axis = 0; axis < 3; ++axis) {
        /* VU0 reads a number with no exponent as 0. */
        if ((openrac_ee_bits(angles[axis]) & 0x7F800000u) == 0) {
            continue;
        }

        const float s = openrac_vu0_sine(&kSine, angles[axis]);
        const float c = openrac_vu0_cosine(&kSine, angles[axis]);
        const float turns[3][3][4] = {
            {{1, 0, 0, 0}, {0, c, s, 0}, {0, 0.0f - s, c, 0}},
            {{c, 0, 0.0f - s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}},
            {{c, s, 0, 0}, {0.0f - s, c, 0, 0}, {0, 0, 1, 0}},
        };

        times(rows, turns[axis]);
    }
}

/* 0x004706F0, moby_place (rac3's func_003C7FF0): a moby's rows (+0xC0) from its angles (+0xF0), mirrored in
 * y when its mode says so, or kept when the mode has 0x100; its sphere (+0x00) from the sequence's
 * and its layers', at its scale; and when that covers other cells of the grid, it moves there. Its
 * joints are then worked out if something waits for them (+0x55). */
void func_004706F0(gaddr moby) {
    /* Gone. */
    if (GREF(int8_t, moby + 0x20u) < 0) {
        return;
    }

    const unsigned mode = GREF(uint16_t, moby + 0x34u);
    float rows[3][4], sphere[4], position[4];

    if ((mode & 0x100u) != 0) {
        load_rows(rows, moby + 0xC0u, 3);
    } else {
        float angles[4];

        load(angles, moby + 0xF0u);
        euler_rows(rows, angles);

        /* The other hand's: y the other way. */
        for (int i = 0; i < 3 && (mode & 0x8000u) != 0; ++i) {
            rows[1][i] = 0.0f - rows[1][i];
        }

        memcpy(G(moby + 0xC0u), rows, sizeof rows);
    }

    /* A new sequence: its sphere is kept at +0x80. */
    if (GREF(int8_t, moby + 0x54u) != GREF(int8_t, moby + 0x56u)) {
        GREF(int8_t, moby + 0x56u) = GREF(int8_t, moby + 0x54u);
        memcpy(G(moby + 0x80u), G(GREF(gaddr, moby + 0x40u)), 16);
    }

    load(sphere, moby + 0x80u);

    /* The layers over it, by their weights. */
    for (gaddr layer = GREF(gaddr, moby + 0x50u); layer != 0; layer = GREF(gaddr, layer + 0x10u)) {
        const float weight = openrac_ee_number(GREF(float, layer + 0x18u));
        float other[4];

        load(other, GREF(gaddr, layer));

        for (int i = 0; i < 4; ++i) {
            sphere[i] = (sphere[i] - sphere[i] * weight) + other[i] * weight;
        }
    }

    const float scale = openrac_ee_number(GREF(float, moby + 0x70u));

    load(position, moby + 0x10u);

    for (int i = 0; i < 4; ++i) {
        sphere[i] *= scale;
    }

    const float offset[3] = {sphere[0], sphere[1], sphere[2]};

    /* Positions are in units 1024 times the sphere's. */
    for (int i = 0; i < 3; ++i) {
        sphere[i] = ((rows[0][i] * offset[0] + rows[1][i] * offset[1]) + rows[2][i] * offset[2]) +
                    position[i] * 1024.0f;
    }

    store(moby, sphere);

    int16_t* moves = (int16_t*)G(moby + 0x94u);

    *moves = (int16_t)(*moves < 0x7FFF ? *moves + 1 : 0x7FFF);

    /* One that lives in the grid. */
    if (GREF(uint32_t, moby + 0x98u) != 0) {
        const float ends[4] = {sphere[0] - sphere[3], sphere[1] - sphere[3], sphere[0] + sphere[3],
                               sphere[1] + sphere[3]};
        uint32_t cells = 0;

        /* The cells it covers, 16384 units each: low x, low y, high x, high y, a byte each. */
        for (int i = 0; i < 4; ++i) {
            cells |= ((uint32_t)openrac_ps2_ftoi(ends[i]) >> 14 & 0xFFu) << (8 * i);
        }

        /* Others than before, and none off the grid. */
        if (cells != GREF(uint32_t, moby + 0xA4u) && (cells & 0xC0C0u) == 0) {
            func_00470410(moby, (int)cells);
        }
    }

    /* Its joints are asked for: every tick, or once. */
    if ((GREF(uint8_t, moby + 0x55u) & 0xA0u) != 0) {
        func_0046EDD8(moby);
    }
}
