// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A level's navigation graph: nodes of each kind, most of them on the volume or path they name, some that have moved
 * to another. The parts' readers are calls: that for the graph itself gives its place, the others say they did well.
 * (When one says it did not, or a node stands nowhere, the disc counts to 70 million some 5 to 46 times, for no one to
 * see; no trial can wait for it.) */
#define GRAPH 0x01810000u
#define NODES 0x01840000u
#define TABLES 0x01814000u
#define VOLUMES 0x01818000u
#define PATHS 0x01830000u

static void vector(uint32_t at) {
    for (int k = 0; k < 4; k++) {
        WF(at + 4 * k, k < 3 ? rndf(0, 1000) : 1.0f);
    }
}

/* Where the thing `i` of a kind is. A path's place is its points' mean: it has one point, or two that agree. */
static uint32_t place(int kind, int i) {
    return kind < 4 ? VOLUMES + 0x8000 * (kind - 1) + 0x80 * i + 0x30 : PATHS + 0x100 * i + 0x10;
}

static void seed_(uint32_t* a) {
    const uint32_t bases[3] = {0x00221478, 0x0022148C, 0x00221494}, counts[3] = {0x0022147C, 0x00221490, 0x00221498};
    const uint32_t tables[4] = {0x3060, 0x3068, 0x3070, 0x3078};
    const int things = 1 + rnd(8), nodes = rnd(9), moved = rnd(2);

    for (int kind = 1; kind < 5; kind++) {
        for (int i = 0; i < things; i++) {
            vector(place(kind, i));
        }
        if (kind < 4) {
            W32(bases[kind - 1], VOLUMES + 0x8000 * (kind - 1));
            W32(counts[kind - 1], things);
        }
    }
    W32(0x0022149C, things);
    for (int i = 0; i < things; i++) {
        W32(PATHS + 0x100 * i, 1 + rnd(2));
        memcpy(mem(PATHS + 0x100 * i + 0x20), mem(PATHS + 0x100 * i + 0x10), 16);
        W32(0x0026F640 + 4 * i, PATHS + 0x100 * i);
    }
    memset(mem(GRAPH), 0, 0x3080);
    W32(GRAPH + 0x3014, nodes);
    W32(GRAPH + 0x3018, NODES);
    for (int t = 0; t < 4; t++) {
        W32(GRAPH + tables[t], TABLES + 0x400 * t);
        for (int i = 0; i < 16; i++) {
            W32(TABLES + 0x400 * t + 4 * i, rnd(things));
        }
    }
    for (int i = 0; i < nodes; i++) {
        const uint32_t n = NODES + 0x20 * i;
        const int kind = rnd(7), named = rnd(16);

        W16(n, kind);
        W32(n + 0xC, named);
        if (kind >= 1 && kind <= 5) {
            const int table = kind > 4 ? 4 : kind;
            const int on = moved && rnd(2) ? rnd(things) : (int)R32(TABLES + 0x400 * (table - 1) + 4 * named);

            memcpy(mem(n + 0x10), mem(place(table, on)), 16);
            if (moved && rnd(8) == 0) { /* a name past the end */
                W32(TABLES + 0x400 * (table - 1) + 4 * named, things + 1);
            }
        }
    }
    a[0] = arena(16);
    a[1] = arena(16) + rnd(16);
}

#define SEED(a) seed_(a)
#define RETURNS(at, n, r) ((at) == 0x0048B818 ? GRAPH : (at) == 0x00453608 ? (r) : 0)
