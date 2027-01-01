/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pads of a campaign online (coop_step.h): up to four games over a line that is slow, loses packets and
 * lets them overtake each other must all play the same pads at the same ticks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/coop_step.h"

#define CHECK(x) ((x) ? (void)0 : (printf("%s:%d: %s\n", __FILE__, __LINE__, #x), exit(1)))
#define LINE 4096

struct packet {
    int at, to, from; /* arrives in this round; `at` -1: none */
    size_t size;
    uint8_t bytes[COOP_INPUT_MOST];
};

static struct packet line[LINE];
static struct coop_step game[COOP_SEATS];
static unsigned long long sum[COOP_SEATS];
static unsigned seed = 1;

static int chance(int most) {
    seed = seed * 1103515245u + 12345u;
    return (int)(seed >> 16) % most;
}

static struct coop_pad pad_of(int seat, int round) {
    struct coop_pad pad = coop_pad_rest();

    pad.buttons = (uint16_t)(round * 31 + seat);
    pad.analog[2] = (uint8_t)(round + seat * 50);
    pad.look[1] = (int16_t)(-round);
    pad.speed = 1.5f;
    return pad;
}

static void send_all(int from, int players, int round, int slow, int loss) {
    for (int to = 0; to < players; to++) {
        if (to == from || chance(100) < loss) {
            continue;
        }

        for (int i = 0; i < LINE; i++) {
            if (line[i].at < 0) {
                line[i].at = round + slow + chance(4);
                line[i].to = to;
                line[i].from = from;
                line[i].size = coop_step_write(&game[from], line[i].bytes, COOP_INPUT_MOST);
                CHECK(line[i].size >= COOP_HEAD_BYTES);
                break;
            }
        }
    }
}

/* With `tune` the games find the delay themselves; the waits then count from round 2000 on. */
static void run(int players, int delay, int slow, int loss, int tune) {
    int waits = 0;

    memset(sum, 0, sizeof sum);

    for (int i = 0; i < LINE; i++) {
        line[i].at = -1;
    }

    for (int i = 0; i < players; i++) {
        coop_step_start(&game[i], 7, (1u << players) - 1, i, 100, delay);
    }

    for (int round = 0; round < 3000; round++) {
        for (int i = 0; i < LINE; i++) {
            if (line[i].at == round) {
                CHECK(coop_step_read(&game[line[i].to], line[i].from, line[i].bytes, line[i].size));
                line[i].at = -1;
            }
        }

        for (int i = 0; i < players; i++) {
            const struct coop_pad pad = pad_of(i, round);

            coop_step_sample(&game[i], &pad);

            if (coop_step_missing(&game[i]) == 0) {
                struct coop_pad pads[COOP_SEATS];

                if (tune) {
                    coop_step_tune(&game[i]);
                }

                coop_step_take(&game[i], pads);

                /* The sum of the first 800 ticks, the same number in every game. */
                if (game[i].tick <= 900) {
                    for (int k = 0; k < COOP_SEATS; k++) {
                        sum[i] = sum[i] * 1000003u + pads[k].buttons + pads[k].analog[2]
                                 + (unsigned)(pads[k].look[1] + 40000);
                    }
                }
            } else {
                waits += !tune || round >= 2000;
            }

            send_all(i, players, round, slow, loss);
        }
    }

    printf(
        "%d players, delay %d, line %d, loss %d%%: %u ticks in 3000 rounds, %d waits\n",
        players,
        game[0].delay,
        slow,
        loss,
        game[0].tick - 100,
        waits
    );

    /* A line of `slow` to `slow` + 3 rounds: no more delay than that, and what lost packets need. */
    CHECK(!tune || (waits <= 1000 * players * 3 / 100 && game[0].delay <= slow + 8));

    for (int i = 0; i < players; i++) {
        CHECK(game[i].tick >= 900);
        CHECK(sum[i] == sum[0]);
    }
}

static void broken_packets(void) {
    uint8_t bytes[COOP_INPUT_MOST + 1];
    const struct coop_pad pad = coop_pad_rest();

    coop_step_start(&game[0], 7, 3, 0, 0, 2);
    coop_step_start(&game[1], 7, 3, 1, 0, 2);
    coop_step_sample(&game[1], &pad);

    const size_t size = coop_step_write(&game[1], bytes, sizeof bytes);

    CHECK(coop_step_write(&game[1], bytes, size - 1) == 0);
    CHECK(!coop_step_read(&game[0], 1, bytes, size - 1));
    CHECK(!coop_step_read(&game[0], 1, bytes, 3));
    CHECK(!coop_step_read(&game[0], 0, bytes, size));
    CHECK(!coop_step_read(&game[0], 4, bytes, size));
    CHECK(coop_step_missing(&game[0]) == 3);
    CHECK(coop_step_read(&game[0], 1, bytes, size));
    CHECK(coop_step_missing(&game[0]) == 1);
    bytes[0] ^= 1;
    CHECK(!coop_step_read(&game[0], 1, bytes, size));
}

static void leave_and_join(void) {
    const struct coop_pad pad = pad_of(0, 9);
    struct coop_pad pads[COOP_SEATS];

    coop_step_start(&game[0], 1, 3, 0, 10, 0);
    coop_step_sample(&game[0], &pad);
    CHECK(coop_step_missing(&game[0]) == 2);

    /* The other is gone from here on: the game goes on alone, his pad rests. */
    CHECK(coop_step_leave(&game[0], 1, 10));
    CHECK(coop_step_missing(&game[0]) == 0);
    coop_step_take(&game[0], pads);
    CHECK(pads[0].buttons == pad.buttons && pads[1].buttons == 0xFFFF && pads[1].analog[0] == 0x80);

    /* He comes back at tick 12: not before, and not in the past. */
    CHECK(!coop_step_join(&game[0], 1, 10));
    CHECK(coop_step_join(&game[0], 1, 12));
    coop_step_sample(&game[0], &pad);
    CHECK(coop_step_missing(&game[0]) == 0);
    coop_step_take(&game[0], pads);
    coop_step_sample(&game[0], &pad);
    CHECK(coop_step_missing(&game[0]) == 2);
}

/* A longer delay leaves ticks out: the mouse still turns once. With a shorter one it waits. */
static void one_turn(void) {
    struct coop_pad pad = pad_of(0, 9), pads[COOP_SEATS];
    int turned = 0;

    pad.look[0] = 100;
    coop_step_start(&game[0], 1, 1, 0, 0, 0);
    coop_step_delay(&game[0], 3);
    CHECK(coop_step_wants(&game[0]));
    coop_step_sample(&game[0], &pad);
    CHECK(!coop_step_wants(&game[0]));
    coop_step_delay(&game[0], 1);

    for (int i = 0; i < 4; i++) {
        coop_step_take(&game[0], pads);
        CHECK(pads[0].buttons == pad.buttons);
        turned += pads[0].look[0];
        CHECK(coop_step_wants(&game[0]) == (i >= 2));
    }

    CHECK(turned == 100);
}

int main(void) {
    one_turn();
    run(2, 3, 1, 0, 0);
    run(2, 6, 3, 3, 0);
    run(2, 2, 6, 10, 0);
    run(4, 8, 6, 3, 0);
    run(4, 10, 6, 20, 0);
    run(2, 2, 2, 1, 1);
    run(2, 2, 8, 3, 1);
    run(4, 1, 6, 3, 1);
    run(2, 20, 1, 0, 1);
    broken_packets();
    leave_and_join();
    puts("ok");
    return 0;
}
