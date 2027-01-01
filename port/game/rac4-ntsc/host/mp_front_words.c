/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the online screens call Deadlocked's maps, modes, skins, teams and rules: the disc's own
 * texts, by the numbers its lobby asks for them (level 0: 0x00764250, 0x00764B20, 0x00764530,
 * 0x0072A948), and what a room's rules say. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "mp_front.h"
#include "mpui/words.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

enum { NAME_BYTES = 48, TEAMS = 10 };

static const int MODE_TEXTS[MP_MODES] = {0x2EA1, 0x10E2, 0x2EA2, 0x2EC7, 0x2EC8};
static const int MAP_TEXTS[MP_MAPS] = {
    0x2EB5, 0x2EB6, 0x2EB7, 0x2EB8, 0x2EB9, 0x2EBA, 0x2EBB, 0x2EBC, 0x2EBD, 0x2EBE, 0x2EBF
};
static const int SKIN_TEXTS[MP_SKINS] = {0x2CF4, 0x2CF5, 0x2CF6, 0x2CF7, 0x2CF8, 0x2CF9, 0x30DE,
                                         0x30DF, 0x30E0, 0x30E1, 0x30E2, 0x30E3, 0x30E4, 0x30E5,
                                         0x30E6, 0x30E7, 0x30E8, 0x30E9, 0x30EA, 0x30EB, 0x3523,
                                         0x3524};

/* The names in the language they were read in. */
static struct {
    int language;
    char modes[MP_MODES][NAME_BYTES], maps[MP_MAPS][NAME_BYTES], skins[MP_SKINS][NAME_BYTES];
} g_names = {.language = -1};

void rac4_front_copy(char* out, size_t size, const char* text) {
    size_t length = strlen(text);

    if (length >= size) {
        length = size - 1;

        while (length > 0 && ((unsigned char)text[length] & 0xC0u) == 0x80u) {
            length--;
        }
    }

    memmove(out, text, length);
    out[length] = 0;
}

void rac4_front_label(char* out, size_t size, int id) {
    int inside = 0;

    rac4_front_text(out, size, id);

    /* The capitals of Latin 1 are 0xC3 and 0x80 to 0x9E in UTF-8, their small letters 0x20 on. */
    for (size_t n = 0; out[n] != 0; n++) {
        const unsigned char c = (unsigned char)out[n];

        if (c == 0xC3u) {
            unsigned char* next = (unsigned char*)&out[n + 1];

            *next = inside && *next >= 0x80u && *next <= 0x9Eu ? *next + 0x20u : *next;
            inside = 1;
            n += *next != 0;
        } else {
            out[n] = (char)(inside ? tolower(c) : c);
            inside = isalpha(c) || c == '\'';
        }
    }
}

static void read_names(void) {
    if (g_names.language == openrac_said_in()) {
        return;
    }

    g_names.language = openrac_said_in();

    for (int n = 0; n < MP_MODES; n++) {
        rac4_front_text(g_names.modes[n], NAME_BYTES, MODE_TEXTS[n]);
    }
    for (int n = 0; n < MP_MAPS; n++) {
        rac4_front_text(g_names.maps[n], NAME_BYTES, MAP_TEXTS[n]);
    }
    for (int n = 0; n < MP_SKINS; n++) {
        rac4_front_text(g_names.skins[n], NAME_BYTES, SKIN_TEXTS[n]);
    }
}

const char* rac4_front_map_name(int map) {
    read_names();

    return map >= 0 && map < MP_MAPS ? g_names.maps[map] : "";
}

const char* rac4_front_mode_name(int mode, int teams) {
    read_names();

    if (mode == MODE_DEATHMATCH && teams) {
        return openrac_say("Team Deathmatch");
    }

    return mode >= 0 && mode < MP_MODES ? g_names.modes[mode] : "";
}

const openrac_front_mode* rac4_front_modes(int* count) {
    /* The create screen's order (0x00764B20). */
    static const openrac_front_mode MODES[MP_MODES] = {
        {MODE_CONQUEST, "CONQUEST"},
        {MODE_KING_OF_THE_HILL, "KING OF THE HILL"},
        {MODE_JUGGERNAUT, "JUGGERNAUT"},
        {MODE_CAPTURE_THE_FLAG, "CTF"},
        {MODE_DEATHMATCH, "DEATHMATCH"},
    };

    *count = MP_MODES;

    return MODES;
}

const char* rac4_front_skin_name(int skin) {
    read_names();

    return skin >= 0 && skin < MP_SKINS ? g_names.skins[skin] : "";
}

const char* rac4_front_team_name(int team) {
    static const char* const NAMES[TEAMS] = {
        "Blue", "Red", "Green", "Orange", "Yellow", "Purple", "Aqua", "Pink", "Olive", "Maroon"
    };

    return team >= 0 && team < TEAMS ? openrac_say(NAMES[team]) : "";
}

int rac4_front_map_of(int level) {
    static const int LEVELS[MP_MAPS] = {41, 42, 44, 45, 46, 47, 48, 50, 51, 53, 54};

    for (int n = 0; n < MP_MAPS; n++) {
        if (LEVELS[n] == level) {
            return n;
        }
    }

    return -1;
}

int rac4_front_teams(int mode, const uint8_t rules[RULE_BYTES]) {
    return mode == MODE_CONQUEST || mode == MODE_CAPTURE_THE_FLAG
           || (mode != MODE_JUGGERNAUT && rules[RULE_TEAMS] != 0);
}

const char* rac4_front_goal(int mode) {
    static const char* const GOALS[MP_MODES] = {
        "Turn the nodes on the map to your team's side. Each one you hold earns bolts.",
        "Take the other team's flag and bring it to your own base.",
        "Defeat the other players.",
        "Stay in the hill longer than the others.",
        "Defeat the Juggernaut to become the Juggernaut. Only the Juggernaut's kills count.",
    };

    return mode >= 0 && mode < MP_MODES ? GOALS[mode] : "";
}

/* What a match goes to: a label of the disc's and a number, 0 for no end. */
static int target(int mode, const uint8_t* rules, int* text) {
    switch (mode) {
        case MODE_CONQUEST:
            *text = 0x2EE2;
            return rules[RULE_BOLTS] * 10;
        case MODE_CAPTURE_THE_FLAG:
            *text = 0x2EC1;
            return rules[RULE_CAPTURES];
        case MODE_KING_OF_THE_HILL:
            *text = 0x2EC9;
            return rules[RULE_HILL_TIME] * 30;
        default:
            *text = 0x2EC4;
            return rules[RULE_SURVIVOR] ? 0 : rules[RULE_KILLS];
    }
}

static unsigned weapon_bits(const uint8_t* rules) {
    return rules[RULE_WEAPONS] | (unsigned)rules[RULE_WEAPONS + 1] << 8;
}

/* The eight weapons' bits: 2 to 8 and 15. */
#define ALL_WEAPONS 0x81FCu

void rac4_front_say_rules(char* out, size_t size, int mode, const uint8_t rules[RULE_BYTES]) {
    const unsigned weapons = weapon_bits(rules) & ALL_WEAPONS;
    /* Ignore the starting gear when counting the eight choices. */
    const char* gear = weapons == ALL_WEAPONS ? "All weapons" : "Some weapons";
    int text;
    const int most = target(mode, rules, &text);
    char label[64];
    size_t used;

    /* The gear everyone starts with has no switch. */
    rac4_front_copy(out, size, openrac_say(weapons == 0 ? "Default gear only" : gear));
    used = strlen(out);
    rac4_front_copy(
        out + used,
        size - used,
        openrac_say(rules[RULE_ANY_VEHICLE] ? ", vehicles" : ", no vehicles")
    );

    if (most > 0) {
        used = strlen(out);
        rac4_front_label(label, sizeof label, text);
        snprintf(out + used, size - used, ", %s %d", label, most);
    }
}

/* Adds a line to a list with room for `most`. */
static openrac_front_fact* add_term(openrac_front_fact* out, int most, int* count, int text) {
    static openrac_front_fact spare;
    openrac_front_fact* fact = *count < most ? &out[(*count)++] : &spare;

    memset(fact, 0, sizeof *fact);
    rac4_front_label(fact->label, sizeof fact->label, text);

    return fact;
}

static void add_number(
    openrac_front_fact* out, int most, int* count, int text, int value, int none
) {
    openrac_front_fact* fact = add_term(out, most, count, text);

    if (value == 0 && none) {
        rac4_front_text(fact->value, sizeof fact->value, 0x1328);
    } else {
        snprintf(fact->value, sizeof fact->value, "%d", value);
    }
}

static void add_switch(openrac_front_fact* out, int most, int* count, int text, int on) {
    openrac_front_fact* fact = add_term(out, most, count, text);

    rac4_front_text(fact->value, sizeof fact->value, on ? 0xF3E : 0xF3F);
}

int rac4_front_terms(openrac_front_fact* out, int most, int mode, const uint8_t rules[RULE_BYTES]) {
    int count = 0;
    int text;
    const int end = target(mode, rules, &text);

    add_number(out, most, &count, text, end, 1);

    if (mode != MODE_CONQUEST) {
        add_number(out, most, &count, 0x3516, rules[RULE_MINUTES], 1);
    } else {
        add_number(out, most, &count, 0x2EA5, rules[RULE_RESPAWN], 0);
        add_number(out, most, &count, 0x2EA4, rules[RULE_UPGRADE], 0);
    }

    add_switch(out, most, &count, 0xF41, rules[RULE_ANY_VEHICLE]);
    add_switch(out, most, &count, 0x2EC5, rules[RULE_PICKUPS]);
    add_switch(out, most, &count, 0x351A, rules[RULE_RADAR]);
    add_switch(out, most, &count, 0x3420, rules[RULE_AMMO]);
    add_switch(out, most, &count, 0x341F, rules[RULE_AUTOSPAWN]);

    return count;
}
