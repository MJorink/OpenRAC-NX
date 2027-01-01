/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The parts of a link to an OpenRAC server that every game's online play shares: reading and
 * writing the length-prefixed big-endian frames, what may leave now, the server's clock, the window
 * of a movement stream, an address as the player writes it, and the worker that keeps a link alive
 * while a load blocks the game's thread. Frames come from the network: every reader stops at the
 * frame's end. The stream itself is openrac/transport.h. */
#ifndef OPENRAC_NET_FRAME_H
#define OPENRAC_NET_FRAME_H

#include <stddef.h>
#include <stdint.h>

#ifndef _WIN32
#include <pthread.h>
#endif

#include "openrac/transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host's steady clock, which setting the system's time never moves. */
int64_t openrac_net_ms(void);
int64_t openrac_net_ns(void);

/* What is left of a frame. */
typedef struct {
    const uint8_t* p;
    size_t n;
} openrac_net_reader;

/* Reads a big-endian field; zero once the frame is used up. */
int openrac_net_read_u8(openrac_net_reader* r);
int openrac_net_read_u16(openrac_net_reader* r);
int32_t openrac_net_read_i32(openrac_net_reader* r);
uint64_t openrac_net_read_u64(openrac_net_reader* r);

/* Reads a string whole. Returns 0, with nothing written, for one that is cut short, does not fit or
 * holds a zero. */
int openrac_net_read_field(openrac_net_reader* r, char* out, size_t capacity);

/* Reads a string cut to `size` bytes with its zero. */
void openrac_net_read_text(openrac_net_reader* r, char* out, size_t size);

/* Append to a frame at `out`, whose length is `*length`. The caller reserved the room. */
void openrac_net_put_u8(uint8_t* out, size_t* length, int v);
void openrac_net_put_i32(uint8_t* out, size_t* length, int32_t v);
void openrac_net_put_bytes(uint8_t* out, size_t* length, const void* p, size_t n);
void openrac_net_put_text(uint8_t* out, size_t* length, const char* s);

/* Writes the length of the frame that begins at `frame` and ends at `length`. */
void openrac_net_put_length(uint8_t* out, size_t frame, size_t length);

/* The hub takes 10 frames at once from a player, then 2 a second, and drops what is over (Server
 * HUB_REQUEST_BURST, HUB_REQUEST_PER_SECOND): a paced link keeps under that. */
#define OPENRAC_NET_BURST 8
#define OPENRAC_NET_TOKEN_MS 550

/* Returns the end of the whole frames of `out` that a paced link may send now. `head` bytes of them
 * were counted before. */
size_t openrac_net_paced(
    const uint8_t* out, size_t length, size_t head, int* tokens, int64_t* tokens_ms, int64_t now
);

/* Returns how many bytes past `sent` belong to a frame that went out in part, from `boundary`, the
 * end of the last offer. */
size_t openrac_net_partial(const uint8_t* out, size_t length, size_t boundary, size_t sent);

/* "host", "host:port", "[v6]:port" or a bare IPv6 address. A part left out keeps what is there.
 * Returns 0 for text that names no server. */
int openrac_net_split_address(
    const char* text, char* host, size_t host_size, char* port, size_t port_size
);

/* A sample this slow is still usable: the estimator moves only on samples near the best RTT seen. */
#define OPENRAC_NET_SAMPLE_MS 1500

/* The server's clock less the host's. The best of two first probes establishes it; later low-delay
 * samples correct it gradually, without rewinding the room's clock. */
struct openrac_net_clock {
    int64_t offset, probe, last, best_rtt, rtt;
    unsigned accepted;
    double smoothed; /* the offset before it is rounded to the millisecond */
    int known;
    int64_t late_best; /* the fastest of the last samples, */
    unsigned late;     /* so many of them: the line may have become a longer one for good */
};

/* Takes a PACKET_TIME reply. Returns 0 for a late echo or one that answers no probe. */
int openrac_net_clock_reply(struct openrac_net_clock* clock, openrac_net_reader r, int64_t now);

/* Keeps the best RTT of the whole connection and smooths every correction after the first pair. */
int openrac_net_clock_reply_smooth(
    struct openrac_net_clock* clock, openrac_net_reader r, int64_t now
);

/* The worker that sends PACKET_TIME while the game's thread is in a load. The server gives up on a
 * client that asked to resume after 5 s of silence, so the worker must run before any load of a
 * room. It shares the stream under a lock, and writes only between whole foreground batches.
 * <windows.h> stays out of this header: its names (send, IN, POINTS) are also the game's. pulse.c
 * checks that its HANDLE and SRWLOCK fit the two pointers. */
typedef struct {
    int running, active, stop, busy, failed;
    int64_t last;
    size_t pending;
    openrac_transport* stream;
#ifdef _WIN32
    void* thread; /* a HANDLE */
    void* lock;   /* an SRWLOCK */
#else
    pthread_t thread;
    pthread_mutex_t lock;
#endif
} openrac_net_pulse;

#ifdef _WIN32
#define OPENRAC_NET_PULSE_INIT {.lock = NULL}
#else
#define OPENRAC_NET_PULSE_INIT {.lock = PTHREAD_MUTEX_INITIALIZER}
#endif

void openrac_net_pulse_lock(openrac_net_pulse* pulse);
void openrac_net_pulse_unlock(openrac_net_pulse* pulse);

/* Starts the worker on `stream`, or wakes it. `queued`: the foreground has bytes it did not send.
 * Returns 0 during negotiation or when no thread could be made. */
int openrac_net_pulse_start(openrac_net_pulse* pulse, openrac_transport* stream, int queued);

/* Lets the worker rest. It still finishes a frame it began. */
void openrac_net_pulse_pause(openrac_net_pulse* pulse);

/* Ends the worker. Call before the stream closes. */
void openrac_net_pulse_stop(openrac_net_pulse* pulse);

/* The stream's write and read for the game's thread, as openrac_transport_write and _read, kept
 * apart from the worker's. */
int openrac_net_pulse_write(
    openrac_net_pulse* pulse, openrac_transport* stream, const uint8_t* bytes, size_t length
);
int openrac_net_pulse_read(
    openrac_net_pulse* pulse, openrac_transport* stream, uint8_t* bytes, size_t length
);

#ifdef __cplusplus
}
#endif

#endif
