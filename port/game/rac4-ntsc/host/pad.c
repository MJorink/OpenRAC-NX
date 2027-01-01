/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's libpad API, backed by the host's controller ports.
 * The retail reader at 0x0013BA20 copies the padman's packet; the game's
 * reader at 0x00490400 consumes the status/id prefix, active-low buttons,
 * sticks and pressures. libpad2 uses the same payload without that prefix.
 * Configuration completes synchronously. Motors: SetActAlign maps each SetActDirect byte to motor 0
 * (small, on/off) or 1 (large, speed).
 *
 * The game keeps eight pads: two ports of four slots (0x0048F960), and a local game takes a player
 * from any of them (0x00747638 of the menus). The host's first controller is port 0; its second,
 * third and fourth are port 1's slots 0 to 2, as with a multitap there.
 */
#include <stdint.h>
#include <string.h>

#include "coop.h"
#include "game/common/lib/pad_report.h"
#include "mp_probe.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"
#include "openrac/guest.h"

/* The host's controllers. */
#define PADS 4

/* Each controller's libpad state. `open` is set by PortOpen, `analog` by SetMainMode, `pressure` by
 * SetButtonInfo. */
static struct {
    unsigned char open, analog, pressure;
    unsigned char align[6]; /* each SetActDirect byte's motor, 0xFF none */
} pads[PADS];

/* The motor an alignment byte names: the small (on/off) one, the large (speed) one, or none. */
enum {
    ACT_SMALL = 0,
    ACT_LARGE = 1,
    ACT_COUNT = 2,
    ACT_NONE = 0xFF
};

/* The host's controller at the game's port and slot, -1 for a place that has none. */
static int pad_at(int port, int slot) {
    if (port == 0) {
        return slot == 0 ? 0 : -1;
    }

    return port == 1 && slot >= 0 && slot < PADS - 1 ? 1 + slot : -1;
}

/* The same for a place that was opened. */
static int opened(int port, int slot) {
    const int pad = pad_at(port, slot);

    return pad >= 0 && pads[pad].open ? pad : -1;
}

/* What controller `pad` holds: in a campaign online what all its computers agreed on. 0 for none. */
static int held(int pad, uint16_t* buttons, uint8_t analog[4]) {
    return rac4_coop_on() ? rac4_coop_pad(pad, buttons, analog)
                          : openrac_game_pad(pad, buttons, analog);
}

/* The same place when a controller is connected there. */
static int connected(int port, int slot) {
    const int pad = opened(port, slot);
    uint16_t buttons;
    uint8_t analog[4];

    return pad >= 0 && held(pad, &buttons, analog) ? pad : -1;
}

/* Closes every port. Always 1. */
int func_0013B1D0(int mode) { /* scePadInit */
    (void)mode;
    memset(pads, 0, sizeof pads);
    return 1;
}

/* Closes every port. Always 1. */
int func_0013B460(void) { /* scePadEnd */
    memset(pads, 0, sizeof pads);
    return 1;
}

/* Opens a controller's place in digital mode with no motor aligned. 1 when opened, 0 for a place
 * that has none. */
int func_0013B628(int port, int slot, int work) { /* scePadPortOpen */
    const int pad = pad_at(port, slot);

    (void)work; /* DMA work storage belongs to the console's driver. */

    if (pad < 0) {
        return 0;
    }

    pads[pad].open = 1;
    pads[pad].analog = 0;
    pads[pad].pressure = 0;
    memset(pads[pad].align, ACT_NONE, sizeof pads[pad].align);
    return 1;
}

/* Closes an open port and forgets its modes. 1 when it was open, else 0. */
int func_0013B810(int port, int slot) { /* scePadPortClose */
    const int pad = opened(port, slot);

    /* A port that was never opened has nothing to close. */
    if (pad < 0) {
        return 0;
    }

    memset(&pads[pad], 0, sizeof pads[pad]);
    return 1;
}

/* Writes the controller's 32-byte packet at guest address `data`: byte 1 the mode id, then the
 * buttons, sticks and pressures as the mode has them, the rest zero. Returns 32, or 0 with nothing
 * written when `data` is 0 or no controller is there. */
int func_0013BA20(int port, int slot, int data) { /* scePadRead */
    const int pad = connected(port, slot);

    /* No buffer or no controller: the game keeps the packet it has. */
    if (data == 0 || pad < 0) {
        return 0;
    }

    /* The id: 0x41 digital, 0x73 analog, 0x79 analog with pressures (assumed: libpad's ids). */
    unsigned char* out = G((gaddr)data);
    memset(out, 0, 32);
    out[1] = pads[pad].analog ? (pads[pad].pressure ? 0x79 : 0x73) : 0x41;

    if (rac4_coop_on()) {
        uint16_t buttons = 0xFFFF;
        uint8_t analog[4] = {0x80, 0x80, 0x80, 0x80};

        held(pad, &buttons, analog);
        openrac_pad_report_from_state(pad, buttons, analog, out + 2);
    } else {
        openrac_lib_scePad2Read(pad, (gaddr)data + 2u);
    }

    if (pad == 0) {
        rac4_mp_probe_pad(out);
    }

    /* Digital mode has no sticks or pressures (bytes 4-19); analog without pressure mode has no
     * pressures (bytes 8-19). */
    if (!pads[pad].analog) {
        memset(out + 4, 0, 16);
    } else if (!pads[pad].pressure) {
        memset(out + 8, 0, 12);
    }

    return 32;
}

/* Returns the port's state: 6 stable, 0 disconnected, 99 for a port not opened. */
int func_0013BA98(int port, int slot) { /* scePadGetState */
    /* The game asks this first of each pad (0x00490400), and of this one before the others. */
    if (port == 0 && slot == 0) {
        rac4_coop_pads_read();
    }

    /* An unopened port answers before the controller is looked at. */
    if (opened(port, slot) < 0) {
        return 99; /* same unopened-port result as the retail library */
    }

    return connected(port, slot) >= 0 ? 6 : 0; /* stable / disconnected */
}

/* Returns the last request's state: 0 completed while a controller is there, 1 failed. */
int func_0013BBD0(int port, int slot) {        /* scePadGetReqState */
    return connected(port, slot) >= 0 ? 0 : 1; /* completed / failed */
}

/* Returns the motor count when `actuator` is -1, else 1 for an existing motor and 0 for none.
 * Only an analog controller reports motors. */
int func_0013BC30(int port, int slot, int actuator, int term) { /* scePadInfoAct */
    const int pad = connected(port, slot);

    /* Digital mode reports no motors, as a controller with none. */
    if (pad < 0 || !pads[pad].analog) {
        return 0;
    }

    /* -1 asks for the count instead of one motor's details. */
    if (actuator == -1) {
        return ACT_COUNT; /* how many motors */
    }
    /* Term details are unknown for Deadlocked; an existing motor answers 1. */
    (void)term;
    return actuator >= 0 && actuator < ACT_COUNT;
}

/* Answers the mode queries of `info`: the ids 4 (digital) and 7 (analog), the mode-table index,
 * and the table of two modes, which `index` -1 counts and 0 or 1 reads. 0 for anything else or
 * no controller. */
int func_0013BD50(int port, int slot, int info, int index) { /* scePadInfoMode */
    const int pad = connected(port, slot);

    /* No controller, no modes. */
    if (pad < 0) {
        return 0;
    }

    /* The kind of answer `info` asks for (assumed: libpad's InfoMode terms). */
    switch (info) {
        case 1: /* current id */
        case 2: /* current extended id */
            return pads[pad].analog ? 7 : 4;
        case 3: /* current mode-table index */
            return pads[pad].analog ? 1 : 0;
        case 4: /* mode count, or entry */
            return index == -1 ? 2 : index == 0 ? 4 : index == 1 ? 7 : 0;
        default:
            return 0;
    }
}

/* Sets digital (`mode` 0) or analog (1) mode; digital also ends pressure mode. 1 when set, 0 for
 * another mode or no controller. The lock is not kept. */
int func_0013BE88(int port, int slot, int mode, int lock) { /* scePadSetMainMode */
    const int pad = connected(port, slot);

    (void)lock;

    /* Only the two modes of the table exist. */
    if (pad < 0 || (mode != 0 && mode != 1)) {
        return 0;
    }

    pads[pad].analog = (unsigned char)mode;

    /* Pressures need analog mode. */
    if (!mode) {
        pads[pad].pressure = 0;
    }

    return 1;
}

/* Drives the motors from the six bytes at guest address `values`, through the port's alignment.
 * 1 when sent, 0 when `values` is 0 or no controller is there. */
int func_0013BF40(int port, int slot, int values) { /* scePadSetActDirect */
    const int pad = connected(port, slot);

    /* No values or no controller: the motors stay as they are. */
    if (values == 0 || pad < 0) {
        return 0;
    }

    const unsigned char* data = G((gaddr)values);
    int small = 0, large = 0;

    /* Each of the six bytes goes to the motor its alignment names; a later byte wins. */
    for (int i = 0; i < 6; i++) {
        /* The small motor is on or off; the large one takes the byte as its speed. */
        if (pads[pad].align[i] == ACT_SMALL) {
            small = data[i] != 0;
        } else if (pads[pad].align[i] == ACT_LARGE) {
            large = data[i];
        }
    }

    const int here = rac4_coop_on() ? rac4_coop_motor(pad) : pad;

    if (here >= 0) {
        openrac_game_set_motors(here, small, large);
    }

    return 1;
}

/* Copies the six alignment bytes at guest address `alignment`. 1 when copied, 0 when it is 0 or
 * no controller is there. */
int func_0013C008(int port, int slot, int alignment) { /* scePadSetActAlign */
    const int pad = connected(port, slot);

    /* No table or no controller: the alignment stays as it is. */
    if (alignment == 0 || pad < 0) {
        return 0;
    }

    memcpy(pads[pad].align, G((gaddr)alignment), sizeof pads[pad].align);
    return 1;
}

/* Turns pressure mode on for any nonzero `mask`, off for 0. 1 when set, 0 in digital mode or with
 * no controller. */
int func_0013C0E0(int port, int slot, int mask) { /* scePadSetButtonInfo */
    const int pad = connected(port, slot);

    /* Pressures need analog mode and a controller. */
    if (pad < 0 || !pads[pad].analog) {
        return 0;
    }

    pads[pad].pressure = mask != 0;
    return 1;
}

/* True when the controller is there and analog, so it can send pressures. */
int func_0013C190(int port, int slot) { /* scePadInfoPressMode */
    const int pad = connected(port, slot);

    return pad >= 0 && pads[pad].analog;
}

/* Turns pressure mode on for all twelve pressure buttons (mask 0xFFF). */
int func_0013C210(int port, int slot) { /* scePadEnterPressMode */
    return func_0013C0E0(port, slot, 0xFFF);
}

/* Returns the padman module's version, 0x0400 (assumed: the retail module's). */
int func_0013C280(void) { /* scePadGetModVersion */
    return 0x0400;
}
