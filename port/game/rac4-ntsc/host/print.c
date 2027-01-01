/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's sprintf, snprintf and printf, answered by the port, as Up Your Arsenal's
 * (rac3-pal/host/print.c): newlib's save the console's argument registers and walk them, which the
 * translated code cannot fill. The port formats the text (common/lib/guest_format.h); printf's goes
 * to the log.
 */
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

#include "game/common/lib/guest_format.h"
#include "openrac/guest.h"

/* 0x0011D920, sprintf: the text is written into game memory at `buffer`. */
int func_0011D920(gaddr buffer, gaddr format, ...) {
    va_list args;

    va_start(args, format);
    const int n = openrac_guest_vsprintf(buffer, (const char*)G(format), args);
    va_end(args);

    return n;
}

/* 0x0011D878, snprintf: as the game's, a text of `size` bytes or more is cut without its end, and
 * -1 answers one that is longer. */
int func_0011D878(gaddr buffer, unsigned int size, gaddr format, ...) {
    char text[1024];
    va_list args;

    va_start(args, format);
    const int n = openrac_guest_vformat(text, sizeof text, (const char*)G(format), args);
    va_end(args);

    if (n < 0) {
        return n;
    }

    const unsigned int whole = (unsigned int)n < sizeof text ? (unsigned int)n : sizeof text - 1u;

    memcpy(G(buffer), text, whole < size ? whole + 1u : size);
    return (unsigned int)n > size ? -1 : n;
}

/* 0x0011D5D8, printf: the text to the log. */
int func_0011D5D8(gaddr format, ...) {
    va_list args;

    va_start(args, format);
    const int n = openrac_guest_vprint((const char*)G(format), args);
    va_end(args);

    return n;
}
