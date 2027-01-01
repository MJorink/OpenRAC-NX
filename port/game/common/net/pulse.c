/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The keep-alive of a load (openrac/net_frame.h). The game's thread can spend seconds inside a map
 * load without a single poll. The only other writer sends an immutable TIME(0), never touching guest
 * memory, callbacks or the game thread's buffers. Partial writes are serialised in both directions. */
#include "openrac/net_frame.h"
#include "openrac/net_wire.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

/* The worker's frame: a length of 9, PACKET_TIME and a zero time. */
#define PULSE_BYTES 13

#ifdef _WIN32
_Static_assert(sizeof(HANDLE) == sizeof(void*), "openrac_net_pulse keeps a HANDLE as a pointer");
_Static_assert(sizeof(SRWLOCK) == sizeof(void*), "openrac_net_pulse keeps an SRWLOCK as a pointer");
_Static_assert(
    _Alignof(SRWLOCK) == _Alignof(void*), "openrac_net_pulse aligns an SRWLOCK as a pointer"
);
#endif

void openrac_net_pulse_lock(openrac_net_pulse* pulse) {
#ifdef _WIN32
    AcquireSRWLockExclusive((SRWLOCK*)&pulse->lock);
#else
    pthread_mutex_lock(&pulse->lock);
#endif
}

void openrac_net_pulse_unlock(openrac_net_pulse* pulse) {
#ifdef _WIN32
    ReleaseSRWLockExclusive((SRWLOCK*)&pulse->lock);
#else
    pthread_mutex_unlock(&pulse->lock);
#endif
}

/* Finishes a short TIME write before any foreground frame is allowed on the stream. */
static int pulse_flush(openrac_net_pulse* pulse) {
    static const uint8_t time_zero[PULSE_BYTES] = {0, 0, 0, 9, PACKET_TIME};

    if (pulse->failed) {
        return 0;
    }

    while (pulse->pending) {
        const int n = openrac_transport_write(
            pulse->stream, time_zero + sizeof time_zero - pulse->pending, pulse->pending
        );

        if (n <= 0) {
            return n;
        }

        pulse->pending -= (size_t)n;
    }

    return 1;
}

#ifdef _WIN32
static DWORD WINAPI pulse_main(LPVOID argument) {
#else
static void* pulse_main(void* argument) {
#endif
    openrac_net_pulse* pulse = argument;

    for (;;) {
#ifdef _WIN32
        Sleep(100);
#else
        const struct timespec wait = {0, 100000000};
        nanosleep(&wait, NULL);
#endif
        openrac_net_pulse_lock(pulse);

        if (pulse->stop) {
            openrac_net_pulse_unlock(pulse);
            return 0;
        }

        const int64_t now = openrac_net_ms();

        if (pulse->active && !pulse->busy && !pulse->pending && now - pulse->last >= KEEP_ALIVE_MS) {
            pulse->pending = PULSE_BYTES;
            pulse->last = now;
        }

        if (!pulse_flush(pulse)) {
            pulse->failed = 1;
            pulse->active = 0;
        }

        openrac_net_pulse_unlock(pulse);
    }
}

void openrac_net_pulse_pause(openrac_net_pulse* pulse) {
    openrac_net_pulse_lock(pulse);
    pulse->active = 0;
    openrac_net_pulse_unlock(pulse);
}

int openrac_net_pulse_start(openrac_net_pulse* pulse, openrac_transport* stream, int queued) {
    /* Only the stream that started a heartbeat may resume it. */
    if (pulse->running) {
        /* A new connection needs its own worker after the previous one stops. */
        if (stream != pulse->stream) {
            return 0;
        }

        openrac_net_pulse_lock(pulse);
        pulse->active = 1;
        pulse->last = openrac_net_ms();
        openrac_net_pulse_unlock(pulse);
        return 1;
    }

    /* Only the foreground may finish negotiation and check the peer before the first write. */
    if (!stream || !openrac_transport_protocol(stream)) {
        return 0;
    }

    pulse->stream = stream;
    pulse->active = 1;
    pulse->last = openrac_net_ms();
    pulse->busy = queued;
    pulse->pending = 0;
    pulse->failed = 0;
    pulse->stop = 0;
#ifdef _WIN32
    pulse->thread = CreateThread(NULL, 0, pulse_main, pulse, 0, NULL);
    pulse->running = pulse->thread != NULL;
#else
    pulse->running = pthread_create(&pulse->thread, NULL, pulse_main, pulse) == 0;
#endif

    return pulse->running;
}

/* Joined before the socket closes, so descriptor reuse cannot reach another room. */
void openrac_net_pulse_stop(openrac_net_pulse* pulse) {
    if (!pulse->running) {
        return;
    }

    openrac_net_pulse_lock(pulse);
    pulse->stop = 1;
    openrac_net_pulse_unlock(pulse);
#ifdef _WIN32
    WaitForSingleObject(pulse->thread, INFINITE);
    CloseHandle(pulse->thread);
#else
    pthread_join(pulse->thread, NULL);
#endif
    pulse->running = 0;
}

/* Only one writer may have an unfinished frame. The worker waits for a flush of the entire
 * foreground queue, including the tail of a partial frame. */
int openrac_net_pulse_write(
    openrac_net_pulse* pulse, openrac_transport* stream, const uint8_t* bytes, size_t length
) {
    if (!pulse->running) {
        return openrac_transport_write(stream, bytes, length);
    }

    openrac_net_pulse_lock(pulse);
    int n = pulse_flush(pulse);

    if (n > 0) {
        n = openrac_transport_write(stream, bytes, length);
    }

    pulse->busy = n <= 0 || (size_t)n < length;

    if (n > 0) {
        pulse->last = openrac_net_ms();
    }

    openrac_net_pulse_unlock(pulse);

    return n;
}

/* Reads also update the TLS session. The worker never enters the transport while the game thread is
 * advancing a handshake or processing a record. */
int openrac_net_pulse_read(
    openrac_net_pulse* pulse, openrac_transport* stream, uint8_t* bytes, size_t length
) {
    if (!pulse->running) {
        return openrac_transport_read(stream, bytes, length);
    }

    openrac_net_pulse_lock(pulse);
    const int n = pulse->failed ? 0 : openrac_transport_read(stream, bytes, length);
    openrac_net_pulse_unlock(pulse);

    return n;
}
