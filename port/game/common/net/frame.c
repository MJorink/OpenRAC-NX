/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The frames, budget, clock and movement window of a server link (openrac/net_frame.h). */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "openrac/net_frame.h"

int64_t openrac_net_ms(void) {
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#endif
}

int64_t openrac_net_ns(void) {
#ifdef _WIN32
    LARGE_INTEGER ticks, hz;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&ticks);
    return ticks.QuadPart / hz.QuadPart * 1000000000
           + ticks.QuadPart % hz.QuadPart * 1000000000 / hz.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
#endif
}

/* ---- Reading ---- */

int openrac_net_read_u8(openrac_net_reader* r) {
    if (r->n < 1) {
        return 0;
    }

    r->n--;

    return *r->p++;
}

/* A short frame reads as zero and is marked used up, so later fields read as zero too. */
int32_t openrac_net_read_i32(openrac_net_reader* r) {
    if (r->n < 4) {
        r->n = 0;
        return 0;
    }

    const int32_t v = (int32_t)((uint32_t)r->p[0] << 24 | (uint32_t)r->p[1] << 16
                                | (uint32_t)r->p[2] << 8 | r->p[3]);
    r->p += 4;
    r->n -= 4;

    return v;
}

int openrac_net_read_u16(openrac_net_reader* r) {
    const int hi = openrac_net_read_u8(r);

    return hi << 8 | openrac_net_read_u8(r);
}

/* High then low: C does not order the two operands of a bitwise OR. */
uint64_t openrac_net_read_u64(openrac_net_reader* r) {
    const uint32_t high = (uint32_t)openrac_net_read_i32(r);
    const uint32_t low = (uint32_t)openrac_net_read_i32(r);

    return (uint64_t)high << 32 | low;
}

int openrac_net_read_field(openrac_net_reader* r, char* out, size_t capacity) {
    if (r->n < 2) {
        return 0;
    }

    const int size = openrac_net_read_u16(r);
    const size_t n = size == 65535 ? 0 : (size_t)size;

    if (n >= capacity || n > r->n || memchr(r->p, 0, n)) {
        return 0;
    }

    memcpy(out, r->p, n);
    out[n] = 0;
    r->n -= n;
    r->p += n;

    return 1;
}

void openrac_net_read_text(openrac_net_reader* r, char* out, size_t size) {
    const int16_t len = (int16_t)openrac_net_read_u16(r);
    size_t n = len < 1 ? 0 : (size_t)len;

    /* A length past the frame's end is cut to what the frame holds. */
    if (n > r->n) {
        n = r->n;
    }

    const size_t copied = n < size - 1 ? n : size - 1;

    memcpy(out, r->p, copied);
    out[copied] = 0;
    r->p += n;
    r->n -= n;
}

/* ---- Writing ---- */

void openrac_net_put_u8(uint8_t* out, size_t* length, int v) {
    out[(*length)++] = (uint8_t)v;
}

void openrac_net_put_i32(uint8_t* out, size_t* length, int32_t v) {
    out[(*length)++] = (uint8_t)(v >> 24);
    out[(*length)++] = (uint8_t)(v >> 16);
    out[(*length)++] = (uint8_t)(v >> 8);
    out[(*length)++] = (uint8_t)v;
}

void openrac_net_put_bytes(uint8_t* out, size_t* length, const void* p, size_t n) {
    memcpy(out + *length, p, n);
    *length += n;
}

/* A string: its length as a big-endian short (-1 for an empty one), then its bytes. */
void openrac_net_put_text(uint8_t* out, size_t* length, const char* s) {
    const size_t n = strlen(s);
    const uint16_t len = n == 0 ? 0xFFFFu : (uint16_t)n;

    openrac_net_put_u8(out, length, len >> 8);
    openrac_net_put_u8(out, length, len);
    openrac_net_put_bytes(out, length, s, n);
}

void openrac_net_put_length(uint8_t* out, size_t frame, size_t length) {
    openrac_net_put_i32(out, &frame, (int32_t)(length - frame - 4));
}

size_t openrac_net_paced(
    const uint8_t* out, size_t length, size_t head, int* tokens, int64_t* tokens_ms, int64_t now
) {
    size_t end = head;

    /* A new connection starts with a full budget. */
    if (*tokens_ms == 0) {
        *tokens = OPENRAC_NET_BURST;
        *tokens_ms = now;
    }

    /* One token comes back every OPENRAC_NET_TOKEN_MS since the last, up to the burst. */
    while (*tokens < OPENRAC_NET_BURST && now - *tokens_ms >= OPENRAC_NET_TOKEN_MS) {
        ++*tokens;
        *tokens_ms += OPENRAC_NET_TOKEN_MS;
    }

    /* A full budget restarts its clock, so the idle time is not saved up. */
    if (*tokens == OPENRAC_NET_BURST) {
        *tokens_ms = now;
    }

    /* Whole frames go out while tokens are left. */
    while (*tokens > 0 && length - end >= 4) {
        openrac_net_reader r = {out + end, 4};

        end += 4 + (size_t)(uint32_t)openrac_net_read_i32(&r);
        --*tokens;
    }

    return end;
}

size_t openrac_net_partial(const uint8_t* out, size_t length, size_t boundary, size_t sent) {
    while (boundary < sent) {
        openrac_net_reader r = {out + boundary, length - boundary};

        boundary += 4 + (size_t)(uint32_t)openrac_net_read_i32(&r);
    }

    return boundary - sent;
}

int openrac_net_split_address(
    const char* text, char* host, size_t host_size, char* port, size_t port_size
) {
    const char* colon = strchr(text, ':');
    const char* end = text + strlen(text);
    const char* service = NULL;

    if (*text == '[') {
        end = strchr(++text, ']');

        if (!end || (end[1] && end[1] != ':')) {
            return 0;
        }

        if (end[1]) {
            service = end + 2;
        }
    } else if (colon && !strchr(colon + 1, ':')) {
        end = colon;
        service = colon + 1;
    }

    /* Reject excess input before copying. A truncated prefix can name a different peer. */
    const size_t length = (size_t)(end - text);

    if (!length || length >= host_size || (length > 253 && text[253] != '.')) {
        return 0;
    }

    if (service) {
        const size_t n = strlen(service);

        if (!n || n > 5 || n >= port_size || strspn(service, "0123456789") != n || atoi(service) < 1
            || atoi(service) > 65535) {
            return 0;
        }

        memcpy(port, service, n + 1);
    }

    memcpy(host, text, length);
    host[length] = 0;

    return 1;
}

/* ---- The server's clock ---- */

#define CLOCK_SMOOTHING 20
#define CLOCK_FIRST 10  /* Of so many samples the fastest is right at once. */
#define CLOCK_AGE 30    /* After so many the fastest of them counts, a minute. */
#define CLOCK_STEP 1000 /* So far off, this console slept or the server is another one. */

/* Low-delay samples correct the clock. Late echoes are refused, TIME(0) of the loading worker
 * included. Adaptive clocks also follow a change of route or a sleeping host. */
static int clock_reply(
    struct openrac_net_clock* clock, openrac_net_reader r, int64_t now, int adaptive
) {
    if (r.n != 16) {
        return 0;
    }

    const uint64_t sent = openrac_net_read_u64(&r);
    const uint64_t server = openrac_net_read_u64(&r);

    if (!sent || sent != (uint64_t)clock->probe || sent > (uint64_t)now
        || server > INT64_MAX - OPENRAC_NET_SAMPLE_MS) {
        return 0;
    }

    clock->probe = 0;
    const int64_t rtt = now - (int64_t)sent;

    if (rtt > OPENRAC_NET_SAMPLE_MS) {
        return 0;
    }

    const int64_t sample = (int64_t)server + rtt / 2 - now;
    /* A sample is off by half its round trip at most, so more than that is no matter of the line. */
    const int stepped =
        adaptive && clock->known && fabs((double)sample - clock->smoothed) > CLOCK_STEP;

    /* All begins again, but for `known`. */
    if (stepped) {
        clock->accepted = clock->late = 0;
        clock->last = 0;
    }

    const int best = !clock->accepted || rtt < clock->best_rtt;

    if (best) {
        clock->best_rtt = rtt;
    }

    if (adaptive) {
        if (!clock->late || rtt < clock->late_best) {
            clock->late_best = rtt;
        }

        if (++clock->late >= CLOCK_AGE) {
            clock->best_rtt = clock->late_best;
            clock->late = 0;
        }
    }

    if (best && (!clock->known || (adaptive && clock->accepted < CLOCK_FIRST))) {
        clock->smoothed = (double)sample;
    } else if (clock->known && rtt <= clock->best_rtt + 60) {
        const double delta = ((double)sample - clock->smoothed) / CLOCK_SMOOTHING;

        clock->smoothed += delta > 2 ? 2 : delta < -2 ? -2 : delta;
    }

    clock->offset = (int64_t)floor(clock->smoothed + 0.5);
    clock->rtt = rtt;
    clock->accepted++;

    if (!clock->known && clock->accepted >= 2) {
        clock->known = 1;
        clock->last = 0;
    }

    return 1;
}

int openrac_net_clock_reply(struct openrac_net_clock* clock, openrac_net_reader r, int64_t now) {
    return clock_reply(clock, r, now, 1);
}

int openrac_net_clock_reply_smooth(
    struct openrac_net_clock* clock, openrac_net_reader r, int64_t now
) {
    return clock_reply(clock, r, now, 0);
}
