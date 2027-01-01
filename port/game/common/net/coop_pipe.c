/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_pipe.h. */
#include "openrac/coop_pipe.h"

#include <stdlib.h>
#include <string.h>

/* Under the server's 256 KB a second and 512 KB at once, and its 128 KB unanswered. */
#define SHARE_A_MS 230.0
#define SHARE_MOST 400000.0
#define WINDOW 98304u
/* Without an answer for so long the pieces after the last one count as dropped. */
#define AGAIN_MS 1500
/* No message is longer: a size from the network asks for memory. */
#define MESSAGE_MOST (48u << 20)

static void put(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static uint32_t get(const uint8_t* p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void coop_pipe_send(
    struct coop_pipe_out* out, uint32_t id, uint8_t* bytes, size_t size, int64_t now
) {
    free(out->bytes);

    /* The share goes on from the message before. */
    if (out->counted == 0) {
        out->counted = now;
        out->share = SHARE_MOST;
    }

    out->bytes = bytes;
    out->id = id;
    out->size = (uint32_t)size;
    out->sent = out->answered = 0;
    out->moved = now;
}

size_t coop_pipe_piece(struct coop_pipe_out* out, uint8_t piece[COOP_PIECE_MOST], int64_t now) {
    if (out->bytes == NULL) {
        return 0;
    }

    out->share += (double)(now - out->counted) * SHARE_A_MS;
    out->share = out->share > SHARE_MOST ? SHARE_MOST : out->share;
    out->counted = now;

    if (out->sent > out->answered && now - out->moved > AGAIN_MS) {
        out->sent = out->answered;
        out->moved = now;
    }

    const uint32_t left = out->size - out->sent;
    const uint32_t bytes =
        left < COOP_PIECE_MOST - COOP_PIECE_HEAD ? left : COOP_PIECE_MOST - COOP_PIECE_HEAD;

    if (left == 0 || out->sent - out->answered + bytes > WINDOW || out->share < COOP_PIECE_MOST) {
        return 0;
    }

    put(piece, out->id);
    put(piece + 4, out->size);
    put(piece + 8, out->sent);
    memcpy(piece + COOP_PIECE_HEAD, out->bytes + out->sent, bytes);

    if (out->sent == out->answered) {
        out->moved = now;
    }

    out->sent += bytes;
    out->share -= COOP_PIECE_HEAD + bytes;
    return COOP_PIECE_HEAD + bytes;
}

int coop_pipe_answered(struct coop_pipe_out* out, uint32_t id, uint32_t have, int64_t now) {
    if (out->bytes == NULL || id != out->id || have > out->size || have <= out->answered) {
        return 0;
    }

    out->answered = have;
    out->sent = out->sent < have ? have : out->sent;
    out->moved = now;

    if (have < out->size) {
        return 0;
    }

    free(out->bytes);
    out->bytes = NULL;
    return 1;
}

int coop_pipe_take(struct coop_pipe_in* in, const uint8_t* piece, size_t size) {
    if (size <= COOP_PIECE_HEAD || size > COOP_PIECE_MOST) {
        return -1;
    }

    const uint32_t id = get(piece), all = get(piece + 4), at = get(piece + 8);
    const uint32_t bytes = (uint32_t)size - COOP_PIECE_HEAD;

    if (all == 0 || all > MESSAGE_MOST || at > all || bytes > all - at) {
        return -1;
    }

    if (in->id != id || in->size != all) {
        free(in->bytes);
        *in = (struct coop_pipe_in){.bytes = malloc(all), .id = id, .size = all};
    }

    /* In order: what came after a dropped piece comes again. A whole message's last piece may
     * too. */
    if (at != in->have || in->bytes == NULL) {
        return 0;
    }

    memcpy(in->bytes + at, piece + COOP_PIECE_HEAD, bytes);
    in->have += bytes;
    return in->have == all;
}
