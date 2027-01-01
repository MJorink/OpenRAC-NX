// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A moby at rest or animated, its sequence's triggers near its time; func_0046E470 moves the time on. */
static uint32_t the_moby;

static void moby(uint32_t* a) {
    const uint32_t m = the_moby = a[0] = arena(256), sequence = arena(), triggers = arena();
    const uint32_t frame = rnd(8);
    WF(m + 0x44, frame + rndf(0, 1));
    W32(m + 0x40, sequence);
    W32(sequence + 0x14, triggers);
    W32(m + 0x48, rnd(4) ? fbits(rndf(0.1f, 2)) : rnd(2) ? 0 : fbits(-1.0f));
    W8(m + 0x57, rnd(4) != 0);
    W8(m + 0x6C, rnd(5));
    W16(m + 0x6E, rnd(2) ? 0xFFFF : rnd(20));
    for (uint32_t k = 0; k < 5; k++) {
        W16(triggers + 4 * k + 2, 16 * (frame + rnd(5)) - rnd(8));
    }
}

/** The step inside: the time goes on by up to two frames. */
static void step(uint32_t at, uint8_t* ram) {
    if (at == 0x0046E470u) {
        float t;
        memcpy(&t, ram + the_moby + 0x44, 4);
        t += static_cast<float>(trial_seed % 32) / 16.0f;
        memcpy(ram + the_moby + 0x44, &t, 4);
    }
}

#define SEED(a) moby(a)
#define WRITES(at, n, args, ram) step(at, ram)
