/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Tests the extension bits of HELLO (openrac/net_wire.h): one bit each, and no two names for one.
 * The header itself is read, so a name added there is checked without a row here. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openrac/net_wire.h"

/* What Up Your Arsenal and Deadlocked send, as the servers in use read them. */
_Static_assert(EXT_LATE_JOIN == 0x20000 && EXT_BOTS == 0x40000, "Up Your Arsenal's bits");
_Static_assert(EXT_STATE_COMPACT == 0x80000 && EXT_CAMPAIGN == 0x100000, "Deadlocked's bits");

int main(void) {
    char line[512], names[32][64] = {{0}};
    int count = 0, failed = 0, continued = 0;
    char name[64] = "";
    FILE* header = fopen(NET_WIRE_HEADER, "r");

    assert(header != NULL);

    while (fgets(line, sizeof line, header)) {
        int value = 0, read = 0;

        if (sscanf(line, "#define EXT_%63[A-Z0-9_]%n", name, &read) == 1) {
            continued = strchr(line, '\\') != NULL;
        } else if (continued) {
            continued = 0;
        } else {
            continue;
        }

        /* A long comment puts the value on the next line. */
        if (sscanf(line + read, "%i", &value) != 1) {
            assert(continued);
            continue;
        }

        continued = 0;

        if (value <= 0 || (value & (value - 1)) != 0) {
            printf("EXT_%s is not one bit: 0x%x\n", name, (unsigned)value);
            failed = 1;
            continue;
        }

        const int bit = __builtin_ctz((unsigned)value);

        if (names[bit][0] != 0) {
            printf("EXT_%s and EXT_%s share 0x%x\n", names[bit], name, (unsigned)value);
            failed = 1;
        }

        snprintf(names[bit], sizeof names[bit], "%s", name);
        count++;
    }

    fclose(header);
    assert(count >= 21);
    assert(!failed);
    printf("%d extension bits, each its own\n", count);

    return 0;
}
