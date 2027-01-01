/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_probe.h. OPENRAC_RAC4_MP_SCRIPT is what this console's hero does in the match, "SECONDS COMMAND;...",
 * the seconds on the match's own clock, in order:
 *
 *   goto CLASS N [X Y Z]   beside the Nth moby of a class, by its place in the list, X Y Z units from it
 *   vehicle N              beside the Nth vehicle
 *   near SLOT [DISTANCE]   behind the hero in SLOT, facing him
 *   pair [DISTANCE]        behind the hero of the slot beside his own (0 and 1, 2 and 3, ...), facing him
 *   ring SLOT RADIUS       on a circle about the hero in SLOT, each slot in its own place, facing him
 *   to X Y Z [YAW]         a place of the map
 *   pin MS                 stands where he is for so long, unhurt, whatever pushes him
 *   away CLASS             puts the map's mobys of a class far below it on this console: a node's turrets (9557)
 *                          stop whoever turns its orb, so a script for the orb sends them away on every console
 *   item N                 gives an item with full ammo, as a pickup of the map does (func_L41_0043BB28)
 *   take N                 takes an item he has into the hand
 *   swap N                 the same through the game's own quick select
 *   mod WEAPON MOD         fits an omega mod
 *   health H               this hero's health
 *   press MASK MS [X Y [X Y]]  holds buttons, as OPENRAC_PRESS has them, and the left and right stick
 *   drop                   closes the link to the server
 *   hand                   after the match this console gets ready by PLAY AGAIN on its results, pressed on the
 *                          pad five seconds after they came, not by itself
 *   mobys [CLASS]          prints the map's mobys
 *
 * "SECONDS odd COMMAND" and "SECONDS even COMMAND" are for the heroes of every other slot, so that a full room can
 * have one script: half of it dies at one time, by the hands of the other half.
 *
 * A hero who has died presses Cross once a second, which brings him back.
 *
 * A line "mp-probe score ..." tells the match's scores every second of that clock and as one changes. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_match.h"
#include "mp_net.h"
#include "mp_probe.h"
#include "mp_wide.h"
#include "openrac/host_env.h"
#include "rac4_game.h"

#define MOBY_FIRST 0x002213F4u
#define MOBY_END 0x00221410u
#define MOBY_BYTES 0x100u
#define MOBY_PLACE 0x10u
#define MOBY_MODE 0x20u
#define MOBY_VARS 0xACu
#define MOBY_GONE 0xFD /* and past it: not alive */
#define FAR_BELOW 400.0f
#define NODE_CLASS 0x2075
#define NODE_TEAM 0x2E4u
#define NODE_ORB 0x0Cu
#define ROOM_CLOCK 0x00172378u
#define MATCH_BEGAN (MATCH_STATE + 0x04u)
#define MATCH_ENDED (MATCH_STATE + 0x64u)
#define JUGGERNAUT 0x00220BD8u
#define HERO_TEAM 0x2F14u
#define VEHICLES 0x00345CC0u
#define VEHICLE_COUNT 0x00220DA0u
#define VEHICLE_BYTES 0x340u
#define VEHICLE_MOBY 0x2B0u
#define VEHICLE_PHASE 0x67u /* of its moby: nobody gets in from 7 to 11 */
#define VEHICLE_DRIVER 0x2B8u
#define VEHICLE_PASSENGER 0x2BCu
#define ITEM_NAME 0x04u
#define LIFT 0.5f

void func_0051FDC0(gaddr hero, gaddr place, gaddr rotation, int, int, int, int, int);
void func_00522AF8(gaddr hero, int item, int level, int slot);
void func_00547DC8(gaddr inventory, int item, int rounds);
int func_00547E00(gaddr inventory, int item);
int func_00547E30(gaddr inventory, int item);
gaddr func_00548D28(int item, int);
gaddr func_0045E038(int text);
int func_0054A370(gaddr inventory, int item, int mod);
int func_00439D28(int);
int func_004981F8(int player, int item);
int func_005112C8(int moby);
int func_0053EF90(gaddr vehicle, gaddr hero);
int openrac_rac4_equip(int32_t item);

static struct {
    const char* next; /* the script's next command, NULL without one */
    int began;        /* the match's start it was read for */
    int told;         /* the last second whose score was printed */
    int points;       /* the sum of what was scored when it was printed */
    int hand;         /* PLAY AGAIN is pressed on the pad */
    int64_t again;    /* when: 0 without results, -1 once it was */
} script;

#define PRESSES 8
#define STICK_REST 128
#define PRESSURES 8 /* where the packet has them */

static struct press {
    int64_t until;
    unsigned mask;
    int stick[4]; /* left x and y, right x and y */
} presses[PRESSES];

static void add_press(const char* words) {
    struct press p = {.stick = {STICK_REST, STICK_REST, STICK_REST, STICK_REST}};
    int ms = 0;

    if (sscanf(
            words,
            "%x %d %d %d %d %d",
            &p.mask,
            &ms,
            &p.stick[0],
            &p.stick[1],
            &p.stick[2],
            &p.stick[3]
        )
        < 2) {
        return;
    }

    p.until = openrac_net_ms() + ms;

    for (int i = 0; i < PRESSES; i++) {
        if (openrac_net_ms() >= presses[i].until) {
            presses[i] = p;
            return;
        }
    }
}

void rac4_mp_probe_pad(uint8_t packet[32]) {
    /* The buttons whose pressures follow each other in the packet, as bits of the mask. */
    static const uint8_t order[] = {5, 7, 4, 6, 12, 13, 14, 15, 10, 11, 8, 9};

    for (int i = 0; i < PRESSES; i++) {
        const struct press* p = &presses[i];

        if (openrac_net_ms() >= p->until) {
            continue;
        }

        packet[2] &= (uint8_t)~p->mask;
        packet[3] &= (uint8_t)~(p->mask >> 8);

        /* The packet has the right stick first. */
        for (int axis = 0; axis < 4; axis++) {
            if (p->stick[axis] != STICK_REST) {
                packet[4 + (axis ^ 2)] = (uint8_t)p->stick[axis];
            }
        }

        for (size_t n = 0; n < sizeof order; n++) {
            if (p->mask >> order[n] & 1) {
                packet[PRESSURES + n] = 0xFF;
            }
        }
    }
}

static struct {
    int64_t until;
    float place[3];
} pin;

static void hold_pin(gaddr hero) {
    if (openrac_net_ms() < pin.until && GREF(float, hero + HERO_HEALTH) > 0.0f) {
        memcpy(G(hero + HERO_POSITION), pin.place, sizeof pin.place);
        memcpy(G(GREF(gaddr, hero + HERO_MOBY) + MOBY_PLACE), pin.place, sizeof pin.place);
        GREF(float, hero + HERO_HEALTH) = 50.0f;
    }
}

static void put_hero(gaddr hero, const float place[3], float yaw) {
    static gaddr words;

    words = words ? words : openrac_guest_static(32);
    memcpy(G(words), place, 12);
    GREF(float, words + 12) = 1.0f;
    memcpy(G(words + 16), G(hero + HERO_ROTATION), 16);
    GREF(float, words + 24) = yaw;
    func_0051FDC0(hero, words, words + 16, 0, 1, 1, 0, 0); /* what he carries stays with him */
}

static gaddr find_moby(int oclass, int number) {
    const gaddr end = RAC4_HERE(gaddr, MOBY_END);

    for (gaddr m = RAC4_HERE(gaddr, MOBY_FIRST); m && m < end; m += MOBY_BYTES) {
        if (GREF(uint8_t, m + MOBY_MODE) < MOBY_GONE && GREF(int16_t, m + MOBY_OCLASS) == oclass
            && number-- == 0) {
            return m;
        }
    }

    return 0;
}

static void print_mobys(int oclass) {
    const gaddr first = RAC4_HERE(gaddr, MOBY_FIRST), end = RAC4_HERE(gaddr, MOBY_END);

    for (gaddr m = first; m && m < end; m += MOBY_BYTES) {
        const gaddr vars = GREF(gaddr, m + MOBY_VARS);

        if (GREF(uint8_t, m + MOBY_MODE) >= MOBY_GONE
            || (oclass && GREF(int16_t, m + MOBY_OCLASS) != oclass)) {
            continue;
        }

        fprintf(
            stderr,
            "mp-probe moby %u class=%d mode=%d at %.1f %.1f %.1f",
            (m - first) / MOBY_BYTES,
            GREF(int16_t, m + MOBY_OCLASS),
            GREF(uint8_t, m + MOBY_MODE),
            GREF(float, m + MOBY_PLACE),
            GREF(float, m + MOBY_PLACE + 4),
            GREF(float, m + MOBY_PLACE + 8)
        );

        for (gaddr i = 0; oclass && vars && i < 0x60; i += 4) {
            fprintf(stderr, " %x", GREF(uint32_t, vars + i));
        }

        fputc('\n', stderr);
    }
}

static void go_to_moby(gaddr hero, const char* words) {
    int oclass = 0, number = 0;
    float off[3] = {0.0f, 0.0f, LIFT};

    if (sscanf(words, "%d %d %f %f %f", &oclass, &number, &off[0], &off[1], &off[2]) < 2) {
        return;
    }

    const gaddr m = find_moby(oclass, number);

    if (!m) {
        fprintf(stderr, "mp-probe no moby %d %d\n", oclass, number);
        return;
    }

    const float place[3] =
        {GREF(float, m + MOBY_PLACE) + off[0],
         GREF(float, m + MOBY_PLACE + 4) + off[1],
         GREF(float, m + MOBY_PLACE + 8) + off[2]};

    put_hero(hero, place, off[0] || off[1] ? atan2f(-off[1], -off[0]) : 0.0f);
}

static gaddr vehicle_at(int number) {
    return number >= 0 && number < RAC4_HERE(int32_t, VEHICLE_COUNT)
               ? OPENRAC_DATA(VEHICLES) + (gaddr)number * VEHICLE_BYTES
               : 0;
}

static void go_to_vehicle(gaddr hero, int number) {
    const gaddr vehicle = vehicle_at(number);
    const gaddr m = vehicle ? GREF(gaddr, vehicle + VEHICLE_MOBY) : 0;

    if (!m) {
        fprintf(stderr, "mp-probe no vehicle %d\n", number);
        return;
    }

    const float place[3] =
        {GREF(float, m + MOBY_PLACE) + 2.0f,
         GREF(float, m + MOBY_PLACE + 4),
         GREF(float, m + MOBY_PLACE + 8) + 1.0f};

    put_hero(hero, place, 3.1416f);
    fprintf(
        stderr,
        "mp-probe vehicle %d class=%d mode=%d,%d at %.1f %.1f %.1f open to him %d\n",
        number,
        GREF(int16_t, m + MOBY_OCLASS),
        GREF(uint8_t, m + MOBY_MODE),
        GREF(uint8_t, m + VEHICLE_PHASE),
        GREF(float, m + MOBY_PLACE),
        GREF(float, m + MOBY_PLACE + 4),
        GREF(float, m + MOBY_PLACE + 8),
        func_0053EF90(vehicle, hero)
    );
}

static int slot_of(gaddr hero) {
    for (int i = 0; hero && i < mp_wide_slots(); i++) {
        if (mp_hero(i) == hero) {
            return i;
        }
    }

    return -1;
}

static void tell_vehicles(void) {
    for (int i = 0; vehicle_at(i); i++) {
        const gaddr v = vehicle_at(i), m = GREF(gaddr, v + VEHICLE_MOBY);

        if (m) {
            fprintf(
                stderr,
                " v%d:o%d,d%d,r%d",
                i,
                GREF(int16_t, m + MOBY_OCLASS),
                slot_of(GREF(gaddr, v + VEHICLE_DRIVER)),
                slot_of(GREF(gaddr, v + VEHICLE_PASSENGER))
            );
        }
    }
}

static void go_to_hero(gaddr hero, const char* words) {
    int slot = -1;
    float distance = 3.0f;

    sscanf(words, "%d %f", &slot, &distance);

    const gaddr his = mp_hero(slot);

    if (!his || his == hero) {
        return;
    }

    const float yaw = GREF(float, his + HERO_ROTATION + 8);
    const float place[3] =
        {GREF(float, his + HERO_POSITION) - distance * cosf(yaw),
         GREF(float, his + HERO_POSITION + 4) - distance * sinf(yaw),
         GREF(float, his + HERO_POSITION + 8) + LIFT};

    put_hero(hero, place, yaw);
}

/* Where a full room comes together: all about one hero, out of each other's way. */
static void go_to_ring(gaddr hero, const char* words) {
    const int own = slot_of(hero);
    int slot = 0;
    float radius = 4.0f;

    sscanf(words, "%d %f", &slot, &radius);

    const gaddr his = mp_hero(slot);

    if (!his || his == hero || own < 0) {
        return;
    }

    const float turn = 6.2832f * (float)own / (float)mp_wide_slots();
    const float place[3] =
        {GREF(float, his + HERO_POSITION) + radius * cosf(turn),
         GREF(float, his + HERO_POSITION + 4) + radius * sinf(turn),
         GREF(float, his + HERO_POSITION + 8) + LIFT};

    put_hero(hero, place, atan2f(-sinf(turn), -cosf(turn)));
}

static void go_to_partner(gaddr hero, const char* words) {
    char near[40];

    snprintf(near, sizeof near, "%d %.*s", slot_of(hero) ^ 1, (int)strcspn(words, ";"), words);
    go_to_hero(hero, near);
}

static void give_item(gaddr hero, int item) {
    const gaddr inventory = GREF(gaddr, hero + HERO_INVENTORY), about = func_00548D28(item, 0);

    func_00522AF8(hero, item, 0, -1);
    func_00547DC8(inventory, item, func_00547E30(inventory, item));
    fprintf(
        stderr,
        "mp-probe item %d ammo %d of %d %s\n",
        item,
        func_00547E00(inventory, item),
        func_00547E30(inventory, item),
        about ? (const char*)G(func_0045E038(GREF(int16_t, about + ITEM_NAME))) : ""
    );
}

static void send_away(int oclass) {
    gaddr m;

    for (int i = 0; (m = find_moby(oclass, i)) != 0; i++) {
        GREF(float, m + MOBY_PLACE + 8) -= FAR_BELOW;
    }
}

static void run_command(const char* name, const char* words) {
    const gaddr hero = rac4_hero();
    float place[3], yaw = 0.0f;
    int item = 0, mod = 0;

    fprintf(stderr, "mp-probe do %s %.*s\n", name, (int)strcspn(words, ";"), words);

    if (strcmp(name, "drop") == 0) {
        rac4_mp_close();
    } else if (strcmp(name, "hand") == 0) {
        script.hand = 1;
    } else if (strcmp(name, "mobys") == 0) {
        print_mobys(atoi(words));
    } else if (strcmp(name, "away") == 0) {
        send_away(atoi(words));
    } else if (strcmp(name, "press") == 0) {
        add_press(words);
    } else if (!hero || GREF(float, hero + HERO_HEALTH) <= 0.0f) {
        fprintf(stderr, "mp-probe dead\n");
    } else if (strcmp(name, "goto") == 0) {
        go_to_moby(hero, words);
    } else if (strcmp(name, "vehicle") == 0) {
        go_to_vehicle(hero, atoi(words));
    } else if (strcmp(name, "near") == 0) {
        go_to_hero(hero, words);
    } else if (strcmp(name, "pair") == 0) {
        go_to_partner(hero, words);
    } else if (strcmp(name, "ring") == 0) {
        go_to_ring(hero, words);
    } else if (
        strcmp(name, "to") == 0
        && sscanf(words, "%f %f %f %f", &place[0], &place[1], &place[2], &yaw) >= 3
    ) {
        put_hero(hero, place, yaw);
    } else if (strcmp(name, "item") == 0 && sscanf(words, "%d", &item) == 1) {
        give_item(hero, item);
    } else if (strcmp(name, "take") == 0) {
        fprintf(stderr, "mp-probe take %d\n", openrac_rac4_equip(atoi(words)));
    } else if (strcmp(name, "swap") == 0) {
        fprintf(stderr, "mp-probe swap %d\n", func_004981F8(0, atoi(words)));
    } else if (strcmp(name, "mod") == 0 && sscanf(words, "%d %d", &item, &mod) == 2) {
        func_0054A370(GREF(gaddr, hero + HERO_INVENTORY), item, mod);
    } else if (strcmp(name, "pin") == 0) {
        memcpy(pin.place, G(hero + HERO_POSITION), sizeof pin.place);
        pin.until = openrac_net_ms() + atoi(words);
    } else if (strcmp(name, "health") == 0) {
        GREF(float, hero + HERO_HEALTH) = strtof(words, NULL);
    }
}

/* Whose the nodes are, 10 for nobody's. */
static void tell_nodes(void) {
    gaddr m;

    for (int i = 0; (m = find_moby(NODE_CLASS, i)) != 0; i++) {
        fprintf(
            stderr,
            "%s%d",
            i ? "," : " nodes ",
            GREF(uint8_t, GREF(gaddr, m + MOBY_VARS) + NODE_TEAM)
        );

        /* How far its orb is turned, to whom it goes, and which console has it. */
        const gaddr orb = GREF(gaddr, GREF(gaddr, m + MOBY_VARS) + NODE_ORB);

        if (orb && GREF(float, GREF(gaddr, orb + MOBY_VARS)) != 0.0f) {
            const gaddr object = (gaddr)func_005112C8((int)orb);

            fprintf(
                stderr,
                "(%.3f>%d by %d)",
                GREF(float, GREF(gaddr, orb + MOBY_VARS)),
                GREF(int32_t, GREF(gaddr, orb + MOBY_VARS) + 8),
                object ? GREF(int32_t, object + 4) : -2
            );
        }
    }
}

/* The rows of the match's own tables, each as its players or teams have it. */
static void tell_score(int second) {
    const gaddr mine = rac4_hero();

    fprintf(
        stderr,
        "mp-probe score s=%d jug=%d held=%d state=%x",
        second,
        RAC4_HERE(int32_t, JUGGERNAUT),
        mine ? GREF(int32_t, mine + HERO_HELD) : -1,
        mine ? GREF(int32_t, mine + HERO_STATE) : -1
    );

    for (int i = 0; i < mp_wide_slots(); i++) {
        const gaddr hero = mp_hero(i);

        if (hero) {
            fprintf(
                stderr,
                " p%d:t%d,k%d,d%d,c%d,h%.0f",
                i,
                GREF(int32_t, hero + HERO_TEAM),
                GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, i)),
                GREF(int16_t, mp_wide_at(WIDE_SCORE_DEATHS, i)),
                GREF(uint8_t, mp_wide_at(WIDE_SCORE_CAPTURES, i)),
                GREF(float, mp_wide_at(WIDE_SCORE_HILL, i))
            );
        }
    }

    for (int i = 0; i < mp_wide_slots(); i++) {
        const int points = GREF(int16_t, mp_wide_at(WIDE_SCORE_TEAM_POINTS, i));
        const int nodes = GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_NODES, i));
        const int flags = GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, i));

        if (points || nodes || flags) {
            fprintf(stderr, " team%d:p%d,n%d,f%d", i, points, nodes, flags);
        }
    }

    tell_nodes();
    tell_vehicles();
    fputc('\n', stderr);
}

/* Changes with every point anybody makes. */
static int points_made(void) {
    int sum = 0;

    for (int i = 0; i < mp_wide_slots(); i++) {
        sum += GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, i))
               + GREF(uint8_t, mp_wide_at(WIDE_SCORE_CAPTURES, i))
               + GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, i))
               + GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_NODES, i));
    }

    return sum;
}

void rac4_mp_probe_script(void) {
    const char* text = openrac_env_string("OPENRAC_RAC4_MP_SCRIPT");
    const int32_t began = RAC4_HERE(int32_t, MATCH_BEGAN);

    if (!text || !rac4_in_level() || began == -1 || began == 0 || RAC4_HERE(int32_t, MATCH_ENDED)) {
        return;
    }

    if (began != script.began) {
        script.began = began;
        script.next = text;
        script.told = -1;
    }

    const int32_t ms = GREF(int32_t, ROOM_CLOCK) - began;
    if (rac4_hero()) {
        hold_pin(rac4_hero());
    }

    if (points_made() != script.points) {
        script.points = points_made();
        fprintf(stderr, "mp-probe points at %d ms\n", ms);
        tell_score(ms / 1000);
    }

    if (ms / 1000 > script.told) {
        script.told = ms / 1000;

        const gaddr hero = rac4_hero();

        if (hero && GREF(float, hero + HERO_HEALTH) <= 0.0f) {
            add_press("4000 100");
        }

        tell_score(script.told);
    }

    /* One command a frame: two moves in one frame would be one. */
    while (script.next && *script.next) {
        char name[12] = "";
        float at = 0.0f;
        int used = 0;

        if (sscanf(script.next, " %f %11[a-z]%n", &at, name, &used) != 2) {
            script.next = NULL;
            return;
        }

        if ((float)ms < at * 1000.0f) {
            return;
        }

        const char* words = script.next + used;
        const char* end = strchr(words, ';');

        script.next = end ? end + 1 : NULL;

        const int odd = strcmp(name, "odd") == 0;

        if (odd || strcmp(name, "even") == 0) {
            const int own = slot_of(rac4_hero());

            if (own < 0 || (own & 1) != odd || sscanf(words, " %11[a-z]%n", name, &used) != 1) {
                continue;
            }

            words += used;
        }

        run_command(name, words);
        return;
    }
}

int rac4_mp_probe_by_hand(int results) {
    const int64_t now = openrac_net_ms();

    if (!script.hand) {
        return 0;
    }

    if (!results) {
        script.again = 0;
    } else if (script.again == 0) {
        script.again = now + 5000;
    } else if (script.again > 0 && now >= script.again) {
        script.again = -1;
        fprintf(stderr, "mp-probe presses PLAY AGAIN\n");
        add_press("2000 100");
    }

    return 1;
}

void rac4_mp_probe_rules(uint8_t rules[PROBE_RULES]) {
    const char* text = openrac_env_string("OPENRAC_RAC4_MP_RULES");
    unsigned at = 0;
    int value = 0, used = 0;

    while (text && sscanf(text, "%x=%d%n", &at, &value, &used) == 2 && at < PROBE_RULES) {
        rules[at] = (uint8_t)value;
        text += used;
        text += *text == ',';
    }
}

int rac4_mp_probe_first_slot(int slots) {
    const char* text = openrac_env_string("OPENRAC_RAC4_MP_RULES");
    const char* at = text ? strstr(text, "slot=") : NULL;
    const int first = at ? atoi(at + 5) : 0;

    return first > 0 && first < slots ? first : 0;
}
