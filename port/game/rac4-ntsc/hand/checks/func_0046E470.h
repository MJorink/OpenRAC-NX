/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A moby with up to three playing sequences and up to three layers, each fading in or out. */
static void seed_(uint32_t* a) {
    uint32_t moby = a[0], playing = arena(16), sequence = arena(16), layers = arena(16);
    int n = 1 + rnd(3);

    W8(moby + 0x20, rnd(4) ? 1 : 0x80);
    W8(moby + 0x31, rnd(4) ? 1 : 0);
    for (int k = 0; k < n; k++) {
        uint32_t p = k == 0 ? moby + 0x40 : playing + 0x40 * k, s = sequence + 0x200 * k;
        int frames = 1 + rnd(5), at = rnd(frames), ticks = 1 + rnd(6);

        W8(s + 0x10, frames);
        for (int i = 0; i < frames; i++) {
            W16(s + 0x20 + 4 * i, i == at ? ticks : 1 + rnd(6));
            W16(s + 0x22 + 4 * i, rnd(0x10000));
        }
        W32(p, s);
        WF(p + 4, (float)at + rndf(0, 0.99f));
        WF(p + 8, rnd(6) ? rndf(-9, 9) : 0.0f);
        W16(p + 0xC, ticks);
        W8(p + 0x15, rnd(256));
        W32(p + 0x10, k + 1 < n ? playing + 0x40 * (k + 1) : 0);
    }
    if (rnd(3) == 0) { /* what the first's next names is also the first layer */
        n = rnd(4);
        W32(moby + 0x50, n ? layers : 0);
        for (int k = 0; k < n; k++) {
            uint32_t p = layers + 0x40 * k;

            W32(p, sequence);
            WF(p + 4, 0);
            WF(p + 8, 0);
            W32(p + 0x10, k + 1 < n ? p + 0x40 : 0);
            WF(p + 0x18, rndf(0, 1));
            WF(p + 0x1C, rnd(4) ? rndf(-0.6f, 0.6f) : 0.0f);
        }
    } else {
        for (int k = 1; k < n; k++) {
            WF(playing + 0x40 * k + 0x18, rndf(0, 1));
            WF(playing + 0x40 * k + 0x1C, rnd(4) ? rndf(-0.6f, 0.6f) : 0.0f);
        }
    }
}

#define SEED(a) seed_(a)
