# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked campaign accesses in the address view.

The same C runs at different addresses in each level. Pass its own relocated base to a
small host import. This also handles local pvars and computed pointers, which have no
single address in the multiplayer table catalogue. Require every edit to match.
"""
from __future__ import annotations

import re

IMPORTS = {
    "coop_bag": "int coop_bag(void *, int, void *, int)",
    "coop_held": "void * coop_held(void *, int)",
    "coop_pickup": "void * coop_pickup(void *, int)",
    "coop_other": "int coop_other(void *, int, int)",
    "coop_turrets": "void * coop_turrets(void *, int)",
    "coop_clear_turrets": "void coop_clear_turrets(void *)",
    "coop_release": "void coop_release(void *, int)",
    "coop_candidate": "int coop_candidate(void *, int, int)",
    "coop_lost": "int coop_lost(void *)",
    "coop_ratio": "void * coop_ratio(void *, int)",
    "coop_clear_ratios": "void coop_clear_ratios(void *)",
    "coop_vital": "void * coop_vital(void *, int)",
    "coop_sample": "void coop_sample(void *)",
    "coop_damaged": "int coop_damaged(void *)",
    "coop_credit": "void coop_credit(void *, int)",
    "coop_results": "void coop_results(void *)",
    "coop_clear_kills": "void coop_clear_kills(void)",
    "coop_winner": "int coop_winner(void *, int)",
    "coop_kill_text": "int coop_kill_text(void *)",
    "coop_stats": "void * coop_stats(void *, int)",
    "coop_stat_slot": "int coop_stat_slot(int)",
    "coop_compare": "void coop_compare(void)",
    "coop_changed": "int coop_changed(int, int)",
    "coop_sum": "int coop_sum(void *)",
    "coop_backup": "void coop_backup(int)",
    "coop_weapon": "void * coop_weapon(void *, int)",
    "coop_start": "void * coop_start(void *, int)",
    "coop_limit": "int coop_limit(int)",
    "coop_forget": "int coop_forget(void *, void *, int)",
    "coop_progress": "void coop_progress(void)",
    "coop_history": "void *coop_history(void *, int)",
    "coop_prepare": "void coop_prepare(void)",
    "coop_level": "void coop_level(void)",
    "coop_page_hero": "int coop_page_hero(int)",
    "coop_extra_up": "int coop_extra_up(void)",
    "coop_slot_of": "int coop_slot_of(void *)",
    "coop_slot_in": "int coop_slot_in(int, int)",
    "coop_hunted": "int coop_hunted(void)",
    "coop_nearest": "int coop_nearest(void *)",
    "coop_boss": "int coop_boss(void *)",
    "coop_pad_row": "void *coop_pad_row(void *, int)",
    "coop_bolt_row": "void *coop_bolt_row(void *, int)",
}

EDITS = {
    "L01_004AF358": [
        ("        do {", "        if (!coop_bag(vars, i, hero, 0)) do {"),
        ("vars->saved_weapon[i]", "*(s32 *)coop_held(vars, i)"),
        ("vars->loaned_weapon[i]", "*(s32 *)coop_pickup(vars, i)"),
    ],
    "L01_004AF1F0": [
        ("&((Vars *)vars)->unk_88 + i", "coop_pickup(vars, i)"),
    ],
    "L01_004AF530": [
        ("if (d->loaned_weapon[idx] != -1)", "if (coop_pickup(d, idx) && d->loaned_weapon[idx] != -1)"),
        ("d->loaned_weapon[idx]", "*(s32 *)coop_pickup(d, idx)", 3),
        ("if (func_00547EC8(p->inventory, item))",
         "if (!coop_limit(0) || !coop_other(d, idx, item)) { if (func_00547EC8(p->inventory, item))"),
        ("func_00547DC8(p->inventory, item, 0);", "func_00547DC8(p->inventory, item, 0); }"),
    ],
    "L01_004AF620": [
        ("vars = controller->pvar;", "vars = controller->pvar; if (!coop_pickup(vars, player)) return;"),
        ("vars->loaned_weapon[other_player] == weapon", "coop_other(vars, player, weapon)"),
        ("vars->loaned_weapon[other_player] != vars->loaned_weapon[player]", "!coop_other(vars, player, vars->loaned_weapon[player])"),
        ("vars->loaned_weapon[player]", "*(s32 *)coop_pickup(vars, player)", 4),
        ("    s32 other_player;", ""),
        ("    other_player = (player ^ 1) & 1;", ""),
    ],
    "L01_004AF7E0": [
        ("for (j = 0x1F; j >= 0; j--)", "if (!coop_bag(vars, i, hero, 1)) for (j = 0x1F; j >= 0; j--)"),
        ("saved->weapons[i]", "*(s32 *)coop_held(vars, i)"),
    ],
    "L01_00507260": [
        ("vars->turrets_on_hero1 = 0;", "vars->turrets_on_hero1 = 0; coop_clear_turrets(&vars->turrets_on_hero0);"),
    ],
    "L01_0050EA18": [
        # Keep the two frame slots and the scoring loop. Read later candidates directly.
        ("for (i = 0; i < 2; i++) {",
         "for (s32 pass = 0; pass < (coop_limit(0) ? 2 : 1); pass++) "
         "for (i = 0; i < coop_limit(2); i++) {"),
        ("boss_vars->turrets_per_hero[i] < 2", "coop_candidate(boss_vars->turrets_per_hero, i, pass)"),
        ("Hero *hero = players[i];", "Hero *hero = i < 2 ? players[i] : func_00510BE8(i);"),
        ("if (!(hero->health", "if (hero && !(hero->health"),
        ("p2 = players[i];", "p2 = hero;"),
        ("boss_vars->turrets_per_hero[i]++;", "(*(s32 *)coop_turrets(boss_vars->turrets_per_hero, i))++;"),
    ],
    "L01_0050D520": [
        ("if (target == 0) {", "if (coop_limit(0)) { coop_release(&owner->turrets_on_hero0, target); } else if (target == 0) {"),
        ("vars->target_hero != 0 && vars->target_hero != 1", "(u32)vars->target_hero >= (u32)coop_limit(2)"),
        ("if (D_003660F8[vars->target_hero] == NULL) {",
         "if (D_003660F8[vars->target_hero] == NULL || coop_lost(D_003660F8[vars->target_hero])) {"
         " if (coop_limit(0)) { release(moby, vars->target_hero); vars->target_hero = -1; }"),
    ],
    "L15_004D91F0": [
        ("vars->f1BC = 0;", "vars->f1BC = 0; coop_clear_ratios((u8 *)vars + 0x258);"),
    ],
    "L15_004D97B8": [
        ("for (i = 0, p = D_00362C38[0]; i < 10; i++, p = D_00362C38[i]) {",
         "for (i = 0; i < coop_limit(10); i++) { p = D_00362C38[i];"),
        ("if (i >= 3)", "if (i >= coop_limit(3))"),
        ("s->f258[i]", "*(f32 *)coop_ratio(s->f258, i)", 3),
        ("s->f258[1] = 0.0f;", "s->f258[1] = 0.0f; coop_clear_ratios(s->f258);"),
    ],
    "L01_00497790": [
        ("sub->unk_0C = ((Fields2 *)func_006658C0(1))->unk_2E20;",
         "sub->unk_0C = ((Fields2 *)func_006658C0(1))->unk_2E20; coop_sample(&sub->unk_08);"),
    ],
    "L01_00497878": [
        ("vars->start_health_p2 = ((Fields2 *)func_006658C0(1))->unk_2E20;",
         "vars->start_health_p2 = ((Fields2 *)func_006658C0(1))->unk_2E20; coop_sample(&vars->start_health_p1);"),
    ],
    "L01_00497A98": [
        ("func_00510BE8(1)->health < vars->min_health_p2",
         "func_00510BE8(1)->health < vars->min_health_p2 || coop_damaged(&vars->min_health_p1)"),
    ],
    "L01_0049A8F0": [
        ("v->last_health_p2 = func_00510BE8(1)->health;",
         "v->last_health_p2 = func_00510BE8(1)->health; coop_sample(&v->last_health_p1);"),
    ],
    "L01_0049A7E8": [
        ("vars->last_health_p2 = func_006658C0(1)->health;",
         "vars->last_health_p2 = func_006658C0(1)->health; coop_sample(&vars->last_health_p1);"),
    ],
    "L01_0049A9C0": [
        ("for (j = 0, player = D_003660F8[0]; j < 10; player = D_003660F8[++j]) {\n"
         "                if (player != NULL &&\n                    state->last_health[j]",
         "for (j = 0; j < coop_limit(10); ++j) { player = D_003660F8[j];\n"
         "                if (player != NULL &&\n                    *(f32 *)coop_vital(state->last_health, j)"),
    ],
    # The first two heroes' words; the next two are a count and a flag of other code.
    "00427670": [
        ("D_002210C0[hero->player_index] = 0;", "if (!coop_limit(0) || hero->player_index < 2) D_002210C0[hero->player_index] = 0;"),
    ],
    "004FC6F0": [
        ("func_00472560(2) : 0", "func_00472560(coop_limit(2)) : 0"),
        ("D_00329B00.kills[idx]++;", "coop_credit(D_00329B00.kills, idx);"),
    ],
    "L01_0064F6C8": [
        ("func_L00_005BCAE0(&D_359440, 0, 0x74);",
         "func_L00_005BCAE0(&D_359440, 0, 0x74); coop_clear_kills();"),
    ],
    "004FC160": [
        ("results->unk_00 = D_00329B00;", "results->unk_00 = D_00329B00; coop_results(results);"),
    ],
    "004B4348": [
        ("color = func_004989C0(1, 0);", "color = func_004989C0(coop_winner(&D_003096A8.f14, 1), 0);"),
        ("color = func_004989C0(0, 0);", "color = func_004989C0(coop_winner(&D_003096A8.f14, 0), 0);"),
        ("? 0x3474 : 0x1336", "&& !coop_limit(0) ? 0x3474 : 0x1336"),
        ("0x32, 0x3475);", "0x32, coop_limit(0) ? 0x1336 : 0x3475);"),
    ],
    "004B2C28": [
        ("func_0011D920((unsigned char *)row->unk_08,",
         "if (!coop_kill_text(row)) func_0011D920((unsigned char *)row->unk_08,"),
    ],
    "004D64F0": [
        ("total_ += D_0020B480[1].field;",
         "total_ += D_0020B480[1].field + coop_sum(&D_0020B480[0].field);"),
    ],
    "L15_004EC300": [
        ("func_L00_005BCBF0(save7, D_20B480, 0x540);",
         "func_L00_005BCBF0(save7, D_20B480, 0x540); coop_backup(0);"),
        ("func_L00_005BCBF0(D_20B480, save7, 0x540);",
         "func_L00_005BCBF0(D_20B480, save7, 0x540); coop_backup(1);"),
    ],
    "L01_00498D70": [
        ("D_0039DEA8 = *player2_stats;", "D_0039DEA8 = *player2_stats; coop_compare();"),
    ],
    "L01_00497EC0": [
        ("< vars->start_health[1]", "< vars->start_health[1] || coop_damaged(vars->start_health)"),
        # Retain the disc's first pair, object tests, and type vs group distinction.
        ("!= liveTotal(1)", "!= liveTotal(1) || coop_changed(0, 0)"),
        ("!= liveOther(1)", "!= liveOther(1) || coop_changed(16, 16)"),
        ("!= liveType(1, i)", "!= liveType(1, i) || coop_changed(0xB4 + 4*i, 0xB4 + 4*i)"),
        ("!= liveType(1, vars->banned_weapon)",
         "!= liveType(1, vars->banned_weapon) || coop_changed(0xB4 + 4*vars->banned_weapon, 0xB4 + 4*vars->banned_weapon)"),
        ("!= liveGroup(1, i)", "!= liveGroup(1, i) || coop_changed(0x218 + 4*i, 0x218 + 4*i)", 2),
        ("== liveType(1, vars->only_weapon)",
         "== liveType(1, vars->only_weapon) && !coop_changed(0xB4 + 4*vars->only_weapon, 0xB4 + 4*vars->only_weapon)"),
        ("== liveGroup(1, vars->only_group)",
         "== liveGroup(1, vars->only_group) && !coop_changed(0x218 + 4*vars->only_weapon, 0x218 + 4*vars->only_group)"),
    ],
    "L00_006E8DC8": [
        ("D_00220690[hero->net_slot] = hero->weapon_id;",
         "s32 *item = coop_weapon(D_00220690, hero->net_slot); if (item) *item = hero->weapon_id;"),
    ],
    "00511608": [
        ("D_00171B40.f27[hero->player_index]", "*(u8 *)coop_start(D_00171B40.f27, hero->player_index)", 2),
        ("if (D_0021EDD4 != 1 && *(u8 *)coop_start",
         "if (D_0021EDD4 != 1 && coop_start(D_00171B40.f27, hero->player_index) && *(u8 *)coop_start"),
    ],
    "00516C30": [
        ("D_00171B40.chosen_item[hero->player] = hero->chosen_items[0];",
         "u8 *start = coop_start(D_00171B40.chosen_item, hero->player); if (start) *start = hero->chosen_items[0];"),
    ],
    "005271E8": [
        ("if (*recent == entry[2])",
         "if (!coop_forget(&D_00220D70, base + 0x27, entry[2]) && *recent == entry[2])"),
        ("if (entry[0] == entry[2])", "if (coop_limit(0) == 0 && entry[0] == entry[2])"),
    ],
    "L01_00690CF8": [
        ("*r = value;", "*(s32 *)coop_weapon(&D_00220810, i) = value;"),
        ("D_171B67[i] = value;", "*(u8 *)coop_start(D_171B67, i) = value;"),
        ("++r;", "if (i >= coop_limit(10)) break; ++r;"),
        ("while (i < 10);", "while (i < coop_limit(10));"),
    ],
    "00468E58": [
        ("func_00453718(dest, src, n);",
         "func_00453718(dest, src, n); if (table[i].tag == 39) coop_progress();"),
    ],
    "L00_005DC9A8": [
        ('(hero->player_index * 0x110 + D_00247C80)',
         'coop_history(D_00247C80, hero->player_index)'),
        ('Entry *entries = trail->e;', 'if (!trail) return; Entry *entries = trail->e;'),
    ],
    "L00_005DCC30": [
        ('(((hero->player_index * 0x110) + D_L00_00247C80));',
         'coop_history(D_L00_00247C80, hero->player_index); if (!trail) return 0;'),
    ],
    "00464980": [
        ("func_00453608(D_003367B8, 0, sizeof(s32));",
         "func_00453608(D_003367B8, 0, sizeof(s32)); coop_prepare();"),
    ],
    "L00_00664CB8": [
        ('func_005BCAE0(&D_307B30, 0, 0x470);', 'func_005BCAE0(&D_307B30, 0, 0x470); coop_level();'),
    ],
    # The heroes share their weapons: a kill pays no more of them than with two.
    "004729D8": [
        ("for (i = first; !none && i < D_0021DDA4[0]; i++) {",
         "for (i = first; !none && i < D_0021DDA4[0] && (i < first + 2 || (u32)(weapon - 2) >= 18); i++) {"),
    ],
    # More health for all comes with all their health.
    "L00_006D1EF8": [
        ("func_L00_00573220(D_00343E7C[0]);",
         "func_L00_00573220(D_00343E7C[0]);\n"
         "                for (s32 i = 2; i < coop_limit(0); i++) func_L00_00573220(D_00343E7C[i - 1]);"),
    ],
    # The levels' own rules for the second hero (host/coop_rules.c).
    "0046B5B8": [
        ('            table += hero->player_index;', '            table = coop_history(D_00242080, hero->player_index);'),
    ],
    "005185D0": [
        ('            func_00496F10(1, D_00171B40.multiplier_level + 1);', '            for (s32 i = 1; i < coop_limit(2); i++) func_00496F10(i, D_00171B40.multiplier_level + 1);'),
    ],
    "L01_004E0558": [
        ('D_003660F8[1]->health <= 0.0f)', 'D_003660F8[1]->health <= 0.0f && !coop_extra_up())'),
    ],
    "L01_004E2FD8": [
        ('((Hero *)D_003660F8[1])->health <= f20)', '((Hero *)D_003660F8[1])->health <= f20 && !coop_extra_up())'),
    ],
    "L01_00504D48": [
        ('D_003660F8[1]->health <= 0.0f)', 'D_003660F8[1]->health <= 0.0f && !coop_extra_up())'),
    ],
    "L01_00506848": [
        ('((Hero *)D_003660F8[1])->health <= 0.0f)', '((Hero *)D_003660F8[1])->health <= 0.0f && !coop_extra_up())'),
    ],
    "L01_00509890": [
        ('((Hero *)D_003660F8[1])->health <= 0.0f)', '((Hero *)D_003660F8[1])->health <= 0.0f && !coop_extra_up())'),
    ],
    "L01_00509E68": [
        ('((Hero *)D_003660F8[1])->health <= 0.0f)', '((Hero *)D_003660F8[1])->health <= 0.0f && !coop_extra_up())'),
    ],
    "L01_00503A68": [
        ('D_003660F8[1]', 'D_003660F8[coop_slot_of(vars->target)]', 6),
    ],
    "L05_004D21E8": [
        ('target = D_00363038[1]->moby;', 'target = D_00363038[coop_hunted()]->moby;'),
    ],
    "L05_004D6DC0": [
        ('D_00363038[1]->health <= 0.0f)', 'D_00363038[1]->health <= 0.0f && !coop_extra_up())'),
    ],
    "L05_004DA3E0": [
        ('D_00363038[1]->health <= 0.0f)', 'D_00363038[1]->health <= 0.0f && !coop_extra_up())'),
    ],
    "L15_004D74D0": [
        ('D_00362C38[1]->health <= 0.0f)', 'D_00362C38[1]->health <= 0.0f && !coop_extra_up())'),
    ],
    "L15_004DD590": [
        ('(s32)D_0021E6D8 == 1) {', '(s32)D_0021E6D8 == 1) {\n        if (coop_boss(vars)) return;'),
    ],
    "L15_004E3F40": [
        ('                vars->player = to_first < to_second ? first : second;', '                vars->player = to_first < to_second ? first : second;\n                if (coop_limit(0)) {\n                    vars->player = func_00510BE8(coop_nearest(moby));\n                    vars->target = vars->player->moby;\n                }'),
    ],
    "L06_0049AFE8": [
        ('i < 2', 'i < coop_limit(2)'),
        ('inside_mask == 3', 'inside_mask == (1 << coop_limit(2)) - 1'),
        ('        i = inside_mask & 1;\n        inside_mask = 1;', '        i = coop_slot_in(inside_mask, 0);\n        inside_mask = coop_slot_in(inside_mask, 1);'),
        ('func_00510BE8(inside_mask - i)', 'func_00510BE8(inside_mask)'),
    ],
    "L06_004BF208": [
        ('i < PLAYER_COUNT', 'i < coop_limit(PLAYER_COUNT)'),
        ('mask == 3', 'mask == (1 << coop_limit(PLAYER_COUNT)) - 1'),
        ('inside = (mask ^ 1) & 1;', 'inside = coop_slot_in(mask, 1);'),
        ('last = PLAYER_COUNT - 1;', 'last = coop_slot_in(mask, 0);'),
        ('func_00510BE8(last - inside)', 'func_00510BE8(last)'),
    ],
    "L01_0064EEA8": [
        ('(*(u16 *)D_00171DE0 == 0 ||', '((*(u16 *)D_00171DE0 == 0 && (coop_limit(0) < 3 || D_00171DE0[2] == 0) && (coop_limit(0) < 4 || D_00171DE0[3] == 0)) ||'),
        ('func_L01_0064EE58(1) != 0)', 'func_L01_0064EE58(1) != 0\n                    || (coop_limit(0) > 2 && func_L01_0064EE58(2) != 0) || (coop_limit(0) > 3 && func_L01_0064EE58(3) != 0))'),
    ],
    "L01_003FFC88": [
        ('                ((Hero *)D_003660F8[1])->unk_41C = 180;', '                for (s32 slot = 1; slot < coop_limit(2); slot++) ((Hero *)D_003660F8[slot])->unk_41C = 180;'),
    ],
    "L01_00400100": [
        ('            D_003660F8[1]->damage_boost_timer = 1800;\n            D_003660F8[1]->damage_multiplier = 4.0f;', '            for (s32 slot = 1; slot < coop_limit(2); slot++) {\n                D_003660F8[slot]->damage_boost_timer = 1800;\n                D_003660F8[slot]->damage_multiplier = 4.0f;\n            }'),
    ],
    # A mission's end clears every hero's sights and messages.
    "L01_003CB160": [
        ("        func_L00_0061E868(1);\n        func_L00_0061E678(1, 0);",
         "        for (s32 slot = 1; slot < coop_limit(2); slot++) {\n"
         "            func_L00_0061E868(slot);\n            func_L00_0061E678(slot, 0);\n        }"),
    ],
    # The third and fourth view's buffers for drawing the ties, half a megabyte each: a campaign level has no room for
    # them (24 ran over the second skin), and the port draws the ties itself. They get the first view's.
    "L00_005D4570": [
        ("            D_00222E58[0] = heap;\n            heap += 0x80000;",
         "            D_00222E58[0] = coop_limit(0) ? (char *)D_0023FF00.tie_cache : heap;\n"
         "            heap += coop_limit(0) ? 0 : 0x80000;"),
        ("            D_00222E5C[0] = heap;\n            heap += 0x80000;",
         "            D_00222E5C[0] = coop_limit(0) ? (char *)D_0023FF00.tie_cache : heap;\n"
         "            heap += coop_limit(0) ? 0 : 0x80000;"),
    ],
    # An objective's counter and clock: shown to the second hero, they are shown to the rest.
    "L01_005D7518": [
        ("    return func_L01_005E6178",
         "    if (a1 == 1) for (s32 i = 2; i < coop_limit(2); i++) func_L01_005E6178(i, a2, count, goal, -1);\n"
         "    return func_L01_005E6178"),
    ],
    "L01_005D74F0": [
        ("    func_005E6028(a0, a1, frames_left, -1);",
         "    if (a0 == 1) for (s32 i = 2; i < coop_limit(2); i++) func_005E6028(i, a1, frames_left, -1);\n"
         "    func_005E6028(a0, a1, frames_left, -1);"),
    ],
    # The bike comes back while any of the others rides.
    "0053F6B0": [
        ("        other = other_player(hero);",
         "        other = other_player(hero);\n"
         "        for (i = 0; i < coop_limit(0); i++) {\n"
         "            if (&D_00339500[i] != hero && may_call(hero->last_vehicle_frame, D_00220DD0, D_0021DDB8, &D_00339500[i])) {\n"
         "                other = &D_00339500[i];\n                break;\n            }\n        }"),
        ("    Hero *other;\n\n    if (D_0021EDD4", "    Hero *other;\n    s32 i;\n\n    if (D_0021EDD4"),
    ],
    # A page that waits for the partner waits for every hero.
    "0049A438": [
        ("func_0049A3A8(context == 0)",
         "(func_0049A3A8(context == 0) && (!coop_limit(0) || (func_0049A3A8(1) && func_0049A3A8(2)"
         " && (coop_limit(0) < 4 || func_0049A3A8(3)))))"),
    ],
    "0049B2F8": [
        ("func_0049B2B8(context == 0)",
         "(func_0049B2B8(context == 0) && (!coop_limit(0) || (func_0049B2B8(1) && func_0049B2B8(2)"
         " && (coop_limit(0) < 4 || func_0049B2B8(3)))))"),
    ],
    # The controls page: the first hero's, or another's.
    "004B8158": [
        ("(D_0021F840 != 1)", "(coop_page_hero(D_0021F840))"),
    ],
    "004B83C8": [
        ("? D_0021F840 != 1", "? coop_page_hero(D_0021F840)"),
    ],
    "004B84D0": [
        ("(D_0021F840 != 1)", "(coop_page_hero(D_0021F840))"),
    ],
    "004B85D8": [
        ("(D_0021F840 != 1)", "(coop_page_hero(D_0021F840))"),
    ],
    "004B8788": [
        ("(D_0021F840 != 1)", "(coop_page_hero(D_0021F840))"),
    ],
    # The bolts, whose panel with the multiplier only the campaign's HUD has: two rows on the disc.
    "004AD7E0": [
        ("func_00453608(&D_3091A0, 0, 0xA0);", "func_00453608(&D_3091A0, 0, 0xA0);"
         "\n    for (s32 i = 2; i < coop_limit(2); i++) func_00453608(coop_bolt_row(&D_3091A0, i), 0, 0x50);"),
    ],
    "004AD868": [
        ("((HudCounterStates *)D_3091A0)[player].", "((HudCounterStates *)coop_bolt_row(D_3091A0, player))->"),
    ],
    "L00_006356E8": [  # the levels' own C of 004AD868
        ("((HudCounterPlayerRecords *)D_0030EFA0)[index].",
         "((HudCounterPlayerRecords *)coop_bolt_row(D_0030EFA0, index))->"),
    ],
    "004AD888": [
        ("func_00505B20() * 0x50;", "func_00505B20();"),
        ("(char *)D_3091A0 + offset", "coop_bolt_row(D_3091A0, offset)"),
    ],
    "004AD918": [
        ("(u8 *)D_003091A0 + func_00505B20() * 0x50", "coop_bolt_row(D_003091A0, func_00505B20())"),
    ],
    "004ADDE0": [
        ("&D_3091A0[player]", "(MultiplierHud *)coop_bolt_row(D_3091A0, player)"),
        ("extern u8 D_0021F710[];", "extern u8 D_0021F710[];\nextern s32 func_0011D920(s8 *player, s8 *count, ...);"),
    ],
    "004ADA00": [
        ("&D_003091A0[func_00505B20()]", "(State *)coop_bolt_row(D_003091A0, func_00505B20())"),
    ],
    "004ADA88": [
        ("&D_003091A0[func_00505B20()]", "(State *)coop_bolt_row(D_003091A0, func_00505B20())"),
    ],
    "004ADC10": [
        ("&D_003091A0[func_00505B20()]", "(State *)coop_bolt_row(D_003091A0, func_00505B20())"),
    ],
    "004ADE58": [
        ("&D_003091A0[func_00505B20()]", "(State *)coop_bolt_row(D_003091A0, func_00505B20())"),
    ],
    # The four weapons beside the pad's cross, which only the campaign's HUD has: two rows on the disc.
    "004AE190": [
        ("i < 2", "i < coop_limit(2)"),
        ("D_003092A0[i].", "((Group *)coop_pad_row(D_003092A0, i))->", 4),
    ],
    "004AE280": [
        ("((DpadHudStates *)&D_3092A0)[player].", "((DpadHudStates *)coop_pad_row(&D_3092A0, player))->"),
    ],
    "004AE2A0": [
        ("D_003092A0 + player * 0x64", "(u8 *)coop_pad_row(D_003092A0, player)"),
    ],
    "004AE448": [
        ("D_003092A0 + player * 0x64", "(u8 *)coop_pad_row(D_003092A0, player)"),
    ],
    "004AE708": [
        ("address(address((u32)D_003092A0, (u32)player * 0x64), 8)",
         "address((u32)coop_pad_row(D_003092A0, player), 8)"),
    ],
    "004AE778": [
        ("D_003092A0 + func_00505B20() * 0x64", "(u8 *)coop_pad_row(D_003092A0, func_00505B20())"),
    ],
    "004AE910": [
        ("D_003092A0 + func_00505B20() * 0x64", "(u8 *)coop_pad_row(D_003092A0, func_00505B20())"),
    ],
    "004AEBF8": [
        ("D_003092A0 + func_00505B20() * 0x64", "(u8 *)coop_pad_row(D_003092A0, func_00505B20())"),
    ],
    # Of two the one sees the tool that the other holds as taken. More than two may hold the same (coop_menu.c).
    "004AED30": [
        ("if (func_00498120(player == 0) == D_0021F728[direction])",
         "if (coop_limit(2) == 2 && func_00498120(player == 0) == D_0021F728[direction])"),
    ],
    "004AEE80": [
        ("&D_003092A0[player]", "(DpadHud *)coop_pad_row(D_003092A0, player)"),
    ],
    "004AF168": [
        ("    p[29] = b | 1;",
         "    p[29] = b | 1;\n"
         "    for (s32 i = 2; i < coop_limit(2); i++) ((s32 *)coop_pad_row(p, i))[4] |= 1;"),
    ],
    "004AF280": [
        ("&D_003092A0[player]", "(DpadHudState *)coop_pad_row(D_003092A0, player)"),
    ],
    "004AF338": [
        ("&D_003092A0[player]", "(HudRecord *)coop_pad_row(D_003092A0, player)"),
    ],
    "004AF508": [
        ("D_003092A0[player].", "((D_003092A0_t *)coop_pad_row(D_003092A0, player))->", 2),
    ],
}


for unit, totals, hero in (("004FC6F0", "D_00329B00.kills", "hero"), ("L01_004FA678", "D_00359440.fC", "pl")):
    for who, count in ((f"{hero}->player_index", 1), ("other->player_index", 2), ("0", 1)):
        EDITS.setdefault(unit, []).append(
            (f"{totals}[{who}]++;", f"coop_credit({totals}, {who});", count))


# Only the guards paired with writes to these rows. Several units use a different
# name for the same 2A0-byte layout.
for unit, index, kind, guards, writes in (
    ("00415F40", "idx", "Stats", 2, 2),
    ("004FC6F0", "idx", "HeroStats", 4, 6),
    ("005185D0", "hero->player_index", "PlayerStat", 1, 1),
    ("00519958", "hero->hero.player_index", "PlayerStat", 1, 1),
    ("005274A0", "hero->player_index", "PlayerStats", 1, 1),
    ("L00_006E9E28", "hero->player_index", "HeroStats", 2, 2),
    ("L01_003D2D68", "p->player_index", "Stats", 1, 1),
    ("L01_003D7900", "player->index", "HeroStats", 1, 1),
    ("L01_003E85C8", "player", "HeroStats", 2, 2),
    ("L01_003F3928", "index", "Stats", 2, 2),
    ("L01_00406F30", "player", "Stats", 2, 2),
    ("L01_0040E5B8", "index", "Stats", 2, 2),
    ("L01_00415060", "player", "Stats", 2, 2),
    ("L01_00425200", "player->index", "Stats", 1, 1),
    ("L01_0044ECC0", "i", "HeroStats", 4, 4),
    ("L01_004FA678", "idx", "Stats", 4, 6),
):
    EDITS.setdefault(unit, []).extend([
        (f"{index} < 2)", f"coop_stat_slot({index}))", guards),
        (f"D_0020B480[{index}].", f"(({kind} *)coop_stats(D_0020B480, {index}))->", writes),
    ])


def path_for(name: str) -> str:
    folder = "overlays/shared" if name.startswith("L") else "game"
    if name in ("L15_004D91F0", "L15_004D97B8", "L15_004D74D0", "L15_004E3F40"):
        folder = "overlays/l15_control_level"
    if name in ("L05_004D21E8", "L05_004D6DC0", "L05_004DA3E0"):
        folder = "overlays/l05_dark_cathedral"
    if name in ("L01_00507260", "L01_0050EA18", "L01_0050D520", "L01_004E0558", "L01_004E2FD8",
                "L01_00503A68", "L01_00504D48", "L01_00506848", "L01_00509890", "L01_00509E68"):
        folder = "overlays/l01_dreadzone_station"
    return f"src/{folder}/{name}.c"


FILES = {path_for(name): edits for name, edits in EDITS.items()}


def redirect(path: str, text: str) -> str:
    if path not in FILES:
        return text
    for edit in FILES[path]:
        old, new, *count = edit
        if text.count(old) != (count or [1])[0]:
            raise ValueError(f"{path}: campaign access changed: {old!r}")
        text = text.replace(old, new)
    names = sorted(set(re.findall(r"\b(coop_\w+)\(", text)))
    decl = " ".join(f"extern {IMPORTS[name]};" for name in names)
    return text.replace("\n\n", f"\n{decl}\n", 1) if "\n\n" in text else decl + "\n" + text
