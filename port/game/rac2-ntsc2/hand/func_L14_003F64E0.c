/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* Aranos Prison's help prompts and its wrench upgrade (level 14, 0x003F4F98): the decompilation's
 * C (src/levels/14_aranos_prison/help_prompt_update.c) with USA v2.00's test of the upgrade
 * (src/us2/levels/14_aranos_prison/help_prompt_update.c; PAL's L14_003F9660.c is the same). USA v1.01
 * counts the wrench upgraded from level 2 on, which challenge mode's wrench (3 from the start, 4
 * after Tabora) always is: the upgrade hides itself at once and never gives level 5, the
 * OmniWrench 12000. v2.00 and PAL test against the level the upgrade gives (2, or 5 in challenge
 * mode), and so does the port ("prison-wrench", port/game/rac2/differences.json).
 *
 * hostgen puts this after the matched file's C (prep.use_overrides), so its types, declarations
 * and helpers are the file's own. */

/* The level's mobys (g_moby_pool_start_l14), under a name every release's file is free for. */
extern Moby *openrac_prison_mobys __asm__("D_L14_001B251C");

/* True once the gadget in slot 10 has been upgraded to LIMIT. */
static inline int prisonWrenchUpgradedTo(int limit)
{
    return g_weapon_table_l14[g_item_slot_to_record[ITEM_WRENCH]].level >= limit;
}

/* Drives the prison's help prompts: links the target moby, plays the hints at the trigger zones
   and records which help messages were already shown. */
void func_L14_003F64E0(Moby *obj)
{
    HelpPromptVars *st = obj->pvars;
    float vel[4] __attribute__((aligned(16)));
    int limit = 2;

    if (is_challenge_mode())
        limit = 5;

    switch (obj->state) {
    case 0:
        obj->state_time = 0;
        obj->update_dist = 0xFF;
        if (st->target >= 0)
            st->moby = &openrac_prison_mobys[st->target];
        else
            st->moby = 0;
        if (!prisonWrenchUpgradedTo(limit)) {
            if (st->moby)
                st->active = 1;
            else
                st->active = 0;
        } else {
            if (st->moby) {
                ((Moby *)st->moby)->flags |= MOBY_HIDDEN;
                st->moby[0x31] = 0;
            }
            st->active = 0;
        }
        moby_set_state(obj, 1, -1);
        break;
    case 1:
        if (moby_enters_state(obj))
            st->count = 0;
        if (IsPointInCuboid(g_hero.motion.pos, st->zone[0])) {
            if (!prisonWrenchUpgradedTo(limit))
                moby_set_state(obj, 2, -1);
        }
        if (st->active) {
            qcopy(vel, &g_zero_vector_l14);
            vel[1] -= 0.1f;
            moby_rotate_about_point(st->moby, vel, 0.05f, 0.0f, 0.0f);
        }
        break;
    case 2:
        if (moby_enters_state(obj))
            st->count = 0;
        if (g_current_game_mode_l14 != 2 && st->count >= 6) {
            if (is_challenge_mode())
                weapon_set_level(ITEM_WRENCH, 5);
            else
                weapon_set_level(ITEM_WRENCH, 2);
            gfx_run_screen_update_steps(2);
            if (st->moby) {
                ((Moby *)st->moby)->flags |= MOBY_HIDDEN;
                st->moby[0x31] = 0;
            }
            st->active = 0;
            moby_set_state(obj, 1, -1);
        }
        break;
    }

    if (IsPointInCuboid(g_hero.motion.pos, st->zone[1]) && !(g_help_prompt_flags & 2))
        prisonHelpTimed(TEXT_DOOR_NEEDS_MICRO_BOTS_HELP, 131);
    if (IsPointInCuboid(g_hero.motion.pos, st->zone[2])) {
        prisonHelp(TEXT_CATAPULT_HELP, 96);
        g_subtitle_history[97].count = 0xFFFF;
    }
    if (IsPointInCuboid(g_hero.motion.pos, st->zone[3]) && g_weapon_wheel_slot_six_l14[2])
        prisonHelp(TEXT_HAMMER_HELP, 97);
    if (IsPointInCuboid(g_hero.motion.pos, st->hint_zone) && !MISSION_IS_DONE(st->row) &&
        g_subtitle_history[94].count < 2)
        prisonHelp(TEXT_FORCEFIELD_HELP, 94);
    st->count++;
}
