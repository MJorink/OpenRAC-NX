/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A long message in pieces, for a copy of the game between two players of a campaign online (coop.c). The
 * server lets 256 KB a second through from each player, with 512 KB at once, and drops what is over, so the
 * pieces are paced, at most a window of them is under way, and one that was dropped is sent again.
 *
 * No network here: the caller carries the pieces and the answers. */
#ifndef OPENRAC_RAC4_COOP_PIPE_H
#define OPENRAC_RAC4_COOP_PIPE_H

#include <stddef.h>
#include <stdint.h>

/* A piece's head: the message's number, its size and the piece's place, 4 bytes each. */
#define COOP_PIECE_HEAD 12u
#define COOP_PIECE_MOST 4096u

struct coop_pipe_out {
    uint8_t* bytes; /* the pipe's own from coop_pipe_send on; NULL when nothing is under way */
    uint32_t id, size, sent, answered;
    int64_t moved;   /* when an answer last came */
    int64_t counted; /* the share: bytes that may leave at this time */
    double share;
};

struct coop_pipe_in {
    uint8_t* bytes;
    uint32_t id, size, have;
};

/* Sends `bytes`, which the pipe frees. What was under way is dropped. */
void coop_pipe_send(
    struct coop_pipe_out* out, uint32_t id, uint8_t* bytes, size_t size, int64_t now
);
/* The next piece that may leave now, its size; 0 for none. */
size_t coop_pipe_piece(struct coop_pipe_out* out, uint8_t piece[COOP_PIECE_MOST], int64_t now);
/* The other has the message `id` up to `have`. Returns 1 when that is all of it. */
int coop_pipe_answered(struct coop_pipe_out* out, uint32_t id, uint32_t have, int64_t now);

/* Takes a piece. Returns 1 when the message is whole, with `have` its size: the caller then takes `bytes`
 * and frees them; -1 for a broken piece. After either 0 or 1 the answer is `id` and `have`. */
int coop_pipe_take(struct coop_pipe_in* in, const uint8_t* piece, size_t size);

#endif
