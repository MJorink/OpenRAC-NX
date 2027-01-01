/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' pad library (NTSC-U): the older libpad, which only the level modules call. The
 * console's second processor reads the controllers and libpad copies its packet; here the packet
 * is made from the host's pad (common/lib/pad_report.h). Every request is done at once. Multitaps
 * are absent.
 *
 * The modules read from the packet: byte 1, the kind of controller; bytes 2 and 3, the buttons, a
 * clear bit for a held one; bytes 4 to 7, the sticks (FRONTEND + 0x4EC8).
 *
 * Once a frame a module asks for each port's state and reads its packet, and a level asks for the
 * state again before it sends the motors (LEVEL_01 + 0x0876B8, + 0x09FE90). Only the read looks
 * at the buttons: the mods and the port's menus see each report once.
 *
 * In a game over a network (coop.h) both players' pads come from there, the same on both
 * computers, and both are always plugged in. */
#include <stdint.h>
#include <string.h>

#include "coop.h"
#include "game/common/lib/pad_report.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

#define PORTS 2

/* The modules for two players: four levels and the menu before them. */
#define LEVEL_TWO_PLAYERS 16
#define LEVEL_TWO_PLAYERS_LAST 20

/* What scePadGetState answers. */
enum {
    PAD_ABSENT = 0,
    PAD_STABLE = 6,
    PAD_CLOSED = 99
};

/* The packet's size, and the kinds of controller in its second byte. */
#define PACKET_BYTES 32
#define KIND_DIGITAL 0x41
#define KIND_ANALOG 0x73

/* The motor an alignment byte names. */
enum {
    MOTOR_SMALL = 0,
    MOTOR_LARGE = 1,
    MOTOR_NONE = 0xFF
};

/* How many answers say that a controller pulled out is gone, where the keyboard takes over: a
 * level asks twice a frame, and one of the two is the question that its message comes from. */
#define ANSWERS_WITHOUT 2

/* A controller port. */
static struct {
    int open;
    int analog;       /* set by scePadSetMainMode */
    int plugged;      /* its player had a controller when the game last asked */
    int without;      /* answers left that say it is gone (ANSWERS_WITHOUT) */
    uint8_t motor[6]; /* the motor of each byte of scePadSetActDirect */
} ports[PORTS];

/* Whether the port was opened. */
static int opened(int port, int slot) {
    return port >= 0 && port < PORTS && slot == 0 && ports[port].open;
}

/* Whether the port was opened and its player has something to play with. The first player always
 * has: the keyboard or the screen, where no controller is. */
static int connected(int port, int slot) {
    return opened(port, slot)
           && (port == 0 || rac5_coop_on() || openrac_game_player_input(port, NULL, 0) != 0);
}

/* Whether the port's controller was pulled out a moment ago. */
static int pulled_out(int port) {
    const int plugged = openrac_game_controller(port);

    /* It was there at the last question. */
    if (ports[port].plugged && !plugged) {
        ports[port].without = ANSWERS_WITHOUT;
    }

    ports[port].plugged = plugged;

    /* Nothing was pulled out, or the game has heard of it. */
    if (ports[port].without == 0) {
        return 0;
    }

    ports[port].without--;

    return 1;
}

/* scePadInit: always works. Every module starts with it, so here the window hears how many players
 * share the screen in it. */
int game_scePadInit(int mode) {
    const int module = openrac_game_loaded_overlay();
    const int two = module >= LEVEL_TWO_PLAYERS && module <= LEVEL_TWO_PLAYERS_LAST;

    (void)mode;
    memset(ports, 0, sizeof ports);
    /* Over a network each player has a screen of his own. */
    openrac_game_local_players(two && !rac5_coop_on() ? 2 : 1);

    return 1;
}

/* scePadEnd */
int game_scePadEnd(void) {
    memset(ports, 0, sizeof ports);

    return 1;
}

/* scePadPortOpen: 1 for the first place of the two ports. `work` is the console's packet memory. */
int game_scePadPortOpen(int port, int slot, gaddr work) {
    (void)work;

    /* No multitap, and no port twice. */
    if (port < 0 || port >= PORTS || slot != 0 || ports[port].open) {
        return 0;
    }

    ports[port].open = 1;
    ports[port].analog = 0;
    ports[port].plugged = openrac_game_controller(port);
    ports[port].without = 0;
    memset(ports[port].motor, MOTOR_NONE, sizeof ports[port].motor);

    return 1;
}

/* scePadPortClose */
int game_scePadPortClose(int port, int slot) {
    /* Only an open one. */
    if (!opened(port, slot)) {
        return 0;
    }

    ports[port].open = 0;

    return 1;
}

/* scePadGetState. A controller pulled out is gone for a frame also where the keyboard takes over,
 * so that the game shows its message about it. */
int game_scePadGetState(int port, int slot) {
    /* A closed port answers before the controller is looked at. */
    if (!opened(port, slot)) {
        return PAD_CLOSED;
    }

    /* Over a network none is ever pulled out. */
    if (rac5_coop_on()) {
        return PAD_STABLE;
    }

    return !pulled_out(port) && connected(port, slot) ? PAD_STABLE : PAD_ABSENT;
}

/* scePadRead: the packet into `data`. Its size, or 0 with nothing written. */
int game_scePadRead(int port, int slot, gaddr data) {
    uint8_t report[OPENRAC_PAD_REPORT];
    uint8_t packet[PACKET_BYTES] = {0};

    /* Nobody plays on the port. */
    if (!connected(port, slot)) {
        return 0;
    }

    /* A room for two computers gets on with the first read of a frame, and in their match that read
     * waits for both players' pads. The question for the state does not: the motors ask it too, at
     * another time of the frame. */
    rac5_coop_pads_read();

    /* No window to read a pad from. */
    if (!(rac5_coop_on() ? rac5_coop_report(port, report) : openrac_pad_report(port, report))) {
        return 0;
    }

    packet[1] = ports[port].analog ? KIND_ANALOG : KIND_DIGITAL;
    /* The two bytes of buttons, and in the analog mode the four of the sticks. */
    memcpy(packet + 2, report, ports[port].analog ? 6 : 2);
    memcpy(G(data), packet, sizeof packet);

    return PACKET_BYTES;
}

/* scePadSetMainMode: digital (0) or analog (1). `lock` keeps the player from changing it. */
int game_scePadSetMainMode(int port, int slot, int mode, int lock) {
    (void)lock;

    /* No controller to ask. */
    if (!connected(port, slot)) {
        return 0;
    }

    ports[port].analog = mode == 1;

    return 1;
}

/* scePadSetActAlign: six bytes at `data` name the motor of each byte that scePadSetActDirect
 * sends. A level asks once, at its start, so it holds for a controller that comes later too. */
int game_scePadSetActAlign(int port, int slot, gaddr data) {
    /* No port to set up. */
    if (!opened(port, slot)) {
        return 0;
    }

    memcpy(ports[port].motor, G(data), sizeof ports[port].motor);

    return 1;
}

/* scePadSetActDirect: six bytes at `data` for the motors. */
int game_scePadSetActDirect(int port, int slot, gaddr data) {
    /* No controller to shake. */
    if (!connected(port, slot)) {
        return 0;
    }

    const uint8_t* bytes = (const uint8_t*)G(data);
    int small = 0, large = 0;

    /* What each of the bytes is for (scePadSetActAlign). */
    for (int i = 0; i < 6; i++) {
        /* The small motor is on or off; the large one has a speed. */
        if (ports[port].motor[i] == MOTOR_SMALL) {
            small = bytes[i] != 0;
        } else if (ports[port].motor[i] == MOTOR_LARGE) {
            large = bytes[i];
        }
    }

    const int device = rac5_coop_on() ? rac5_coop_motor(port) : port;

    /* The other player's shakes at his computer. */
    if (device >= 0) {
        openrac_game_set_motors(device, small, large);
    }

    return 1;
}
