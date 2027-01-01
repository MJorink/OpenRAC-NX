/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A long message in pieces (coop_pipe.h) over a line that drops some: it arrives whole, within the
 * server's share, and broken pieces are refused. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac4-ntsc/host/coop_pipe.h"

#define CHECK(x) ((x) ? (void)0 : (printf("%s:%d: %s\n", __FILE__, __LINE__, #x), exit(1)))

static void carry(size_t size, int lost_of) {
    struct coop_pipe_out out = {0};
    struct coop_pipe_in in = {0};
    uint8_t piece[COOP_PIECE_MOST];
    uint8_t* bytes = malloc(size);
    int64_t now = 1000;
    size_t sent = 0, got;
    int whole = 0, count = 0;

    for (size_t i = 0; i < size; i++) {
        bytes[i] = (uint8_t)(i * 7 + (i >> 9));
    }

    coop_pipe_send(&out, 5, bytes, size, now);

    while (out.bytes != NULL) {
        CHECK(now < 600000);

        while ((got = coop_pipe_piece(&out, piece, now)) > 0) {
            sent += got;

            if (lost_of && ++count % lost_of == 0) {
                continue;
            }

            const int took = coop_pipe_take(&in, piece, got);

            CHECK(took >= 0);
            whole += took;

            if (took) {
                CHECK(in.have == size);

                for (size_t i = 0; i < size; i++) {
                    CHECK(in.bytes[i] == (uint8_t)(i * 7 + (i >> 9)));
                }

                free(in.bytes);
                in.bytes = NULL;
            }

            coop_pipe_answered(&out, in.id, in.have, now);
        }

        now += 16;
    }

    CHECK(whole == 1);
    /* 512 KB at once and 256 KB a second are the server's. */
    CHECK((double)sent <= 524288.0 + (double)(now - 1000) * 262.0);
}

int main(void) {
    struct coop_pipe_in in = {0};
    uint8_t piece[COOP_PIECE_MOST] = {1, 0, 0, 0, 100, 0, 0, 0, 90, 0, 0, 0};

    carry(1, 0);
    carry(33000, 0);
    carry(1500000, 0);
    carry(700000, 9);

    CHECK(coop_pipe_take(&in, piece, 12) == -1); /* nothing in it */
    CHECK(coop_pipe_take(&in, piece, 30) == -1); /* past the message's end */
    piece[8] = 0;
    memset(piece + 4, 0xFF, 4);
    CHECK(coop_pipe_take(&in, piece, 30) == -1); /* a size nobody sends */
    printf("ok\n");
    return 0;
}
