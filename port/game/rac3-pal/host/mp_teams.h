/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Team numbers shared by the room, the settings reader and the match. Individual Deathmatch
 * keeps a separate number for every slot, even past the last selectable colour. */
#ifndef OPENRAC_RAC3_MP_TEAMS_H
#define OPENRAC_RAC3_MP_TEAMS_H

/* The disc offers eight colours in Deathmatch (seen in game code: mp_staging_edit_player).
 * Four more fill the picker's third row and give 24 players twelve pairs. */
enum {
    kRac3Deathmatch = 2,
    kRac3DiscTeams = 8,
    kRac3MaxTeams = 12
};

/* Returns the selectable colours for a mode and room capacity. Small rooms keep the disc picker. */
static inline int rac3_team_count(int mode, int width) {
    /* Siege and Capture the Flag have two bases. */
    if (mode != kRac3Deathmatch) {
        return 2;
    }

    /* The original eight choices also apply to a room with fewer seats. */
    if (width <= kRac3DiscTeams) {
        return kRac3DiscTeams;
    }

    /* Offer each extra colour only once the room has a seat for it. */
    return width < kRac3MaxTeams ? width : kRac3MaxTeams;
}

/* Returns the next colour, wrapping the last one back to blue. */
static inline int rac3_next_team(int team, int count) {
    /* An unassigned player starts at the first colour. */
    return team >= 0 && team < count - 1 ? team + 1 : 0;
}

/* Returns a team name's translation key in the order of mp_team_name_get and the wide palette. */
static inline const char* rac3_team_key(int team) {
    static const char* const names[] =
        {"Blue",
         "Red",
         "Green",
         "Orange",
         "Yellow",
         "Purple",
         "Aqua",
         "Pink",
         "Ivory",
         "Ice",
         "Mint",
         "Lilac"};

    /* Unassigned seats and individual scores have no colour name. */
    return (unsigned)team < kRac3MaxTeams ? names[team] : "";
}

#endif /* OPENRAC_RAC3_MP_TEAMS_H */
