/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
#include "load_exec.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The kernel hands on at most 15 arguments; the games give two or three. */
#define ARGUMENTS 8

static jmp_buf exec_jump;
static int exec_armed;
static char exec_path[128];
static int exec_argc;
static char exec_argv[ARGUMENTS][128];

jmp_buf* openrac_load_exec_jump(void) {
    exec_armed = 1;
    return &exec_jump;
}

/* The argument block a crt0 reads (its argc, then argv): the path the program was started by,
 * then the arguments LoadExecPS2 was given, the strings after the pointers. */
void openrac_load_exec_write_arguments(gaddr block) {
    const int argc = exec_path[0] != '\0' ? exec_argc + 1 : 0;
    gaddr strings = block + 4u + 4u * (gaddr)argc;

    memcpy(G(block), &argc, sizeof argc);

    /* Each argv entry points at its string, which is copied after the pointers on a 4-byte
     * boundary. */
    for (int k = 0; k < argc; ++k) {
        const char* s = k == 0 ? exec_path : exec_argv[k - 1];
        const size_t n = strlen(s) + 1;

        memcpy(G(block + 4u + 4u * (gaddr)k), &strings, sizeof strings);
        memcpy(G(strings), s, n);
        strings = (gaddr)((strings + n + 3u) & ~3u);
    }
}

/* Copies the game's string at `at` into `out`, cut to `size` and always ended; an address outside
 * memory gives "". */
static void copy_string(char* out, size_t size, gaddr at) {
    size_t k = 0;
    gaddr end = 0;

    /* The console's memory, or the port's own: an argument the game writes in a function's frame is on
     * the game stack, above main memory. */
    if (at < GUEST_RAM_SIZE) {
        end = GUEST_RAM_SIZE;
    } else if (at - GUEST_PORT < GUEST_PORT_SIZE) {
        end = GUEST_PORT + GUEST_PORT_SIZE;
    }

    /* A null or out-of-memory pointer gives an empty string rather than a read outside the game's
     * memory. */
    if (at != 0 && end != 0) {
        const char* s = (const char*)G(at);

        /* The copy stops at the end of `out`, the end of that memory or the string's end. */
        while (k + 1 < size && k < end - at && s[k] != '\0') {
            out[k] = s[k];
            ++k;
        }
    }

    out[k] = '\0';
}

const char* openrac_load_exec_keep(const char* game, gaddr path, int argc, gaddr argv) {
    copy_string(exec_path, sizeof exec_path, path);
    exec_argc = argc < 0 ? 0 : argc > ARGUMENTS ? ARGUMENTS : argc;

    for (int k = 0; k < exec_argc; ++k) {
        gaddr arg;

        memcpy(&arg, G(argv + 4u * (gaddr)k), sizeof arg);
        copy_string(exec_argv[k], sizeof exec_argv[k], arg);
    }

    const char* name = exec_path;

    /* The program's name is what follows the last device, folder or drive separator in its path. */
    for (const char* p = exec_path; *p != '\0'; ++p) {
        /* Each separator moves the name's start past it. */
        if (*p == '\\' || *p == '/' || *p == ':') {
            name = p + 1;
        }
    }

    fprintf(
        stderr,
        "[info] %s: LoadExecPS2(\"%s\", %d)%s%s%s\n",
        game,
        exec_path,
        exec_argc,
        exec_argc > 0 ? ": \"" : "",
        exec_argc > 0 ? exec_argv[exec_argc - 1] : "",
        exec_argc > 0 ? "\"" : ""
    );

    return name;
}

void openrac_load_exec_go(void) {
    if (exec_armed) {
        longjmp(exec_jump, 1);
    }
}
