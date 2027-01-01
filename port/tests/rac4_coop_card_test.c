/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The host's card for a guest (coop_card.h): the copy is the same, what the guest had more is gone, and
 * bytes with names that leave the folder change nothing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "game/rac4-ntsc/host/coop_card.h"

#ifdef _WIN32
#include <direct.h>
#define mkdir(p, m) _mkdir(p)
#endif

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);                                \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static void put(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");

    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

static int has(const char* path, const char* text) {
    char got[64] = "";
    FILE* f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }

    const size_t size = fread(got, 1, sizeof got - 1, f);

    fclose(f);
    return size == strlen(text) && strcmp(got, text) == 0;
}

static int bad(const char* folder, const char* name) {
    uint8_t bytes[128];
    const uint32_t one = 1, size = 3;
    const size_t f = strlen(folder), n = strlen(name);

    memcpy(bytes, &one, 4);
    bytes[4] = (uint8_t)f;
    bytes[5] = (uint8_t)n;
    memcpy(bytes + 6, folder, f);
    memcpy(bytes + 6 + f, name, n);
    memcpy(bytes + 6 + f + n, &size, 4);
    memcpy(bytes + 10 + f + n, "abc", 3);
    return !coop_card_apply("coop_card_b", bytes, 13 + f + n);
}

int main(void) {
    size_t size = 0;

    mkdir("coop_card_a", 0755);
    mkdir("coop_card_b", 0755);
    mkdir("coop_card_a/BASCUS-97465", 0755);
    mkdir("coop_card_b/BASCUS-97465", 0755);
    mkdir("coop_card_b/OLD", 0755);
    put("coop_card_a/BASCUS-97465/save0", "the host's");
    put("coop_card_a/BASCUS-97465/empty", "");
    put("coop_card_b/BASCUS-97465/save0", "another");
    put("coop_card_b/BASCUS-97465/save1", "more");
    put("coop_card_b/OLD/x", "gone");

    uint8_t* bytes = coop_card_pack("coop_card_a", &size);

    CHECK(bytes != NULL && size > 4);
    CHECK(coop_card_apply("coop_card_b", bytes, size));
    CHECK(has("coop_card_b/BASCUS-97465/save0", "the host's"));
    CHECK(has("coop_card_b/BASCUS-97465/empty", ""));
    CHECK(!has("coop_card_b/BASCUS-97465/save1", "more"));
    CHECK(!has("coop_card_b/OLD/x", "gone"));

    /* A directory in place of a file prevents the guest from restoring the card. */
    mkdir("coop_card_c", 0755);
    mkdir("coop_card_c/BASCUS-97465", 0755);
    mkdir("coop_card_c/BASCUS-97465/save0", 0755);
    CHECK(!coop_card_apply("coop_card_c", bytes, size));

    /* Cut short anywhere it is no card. */
    for (size_t i = 0; i < size; i++) {
        CHECK(!coop_card_apply("coop_card_b", bytes, i));
    }

    CHECK(has("coop_card_b/BASCUS-97465/save0", "the host's"));
    CHECK(bad("..", "x"));
    CHECK(bad("A", "../x"));
    CHECK(bad("A/B", "x"));
    CHECK(bad("A", ""));
    CHECK(bad("A\\B", "x"));
    CHECK(bad("C:", "x"));
    free(bytes);
    return 0;
}
