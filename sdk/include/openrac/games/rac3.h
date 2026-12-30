/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Ratchet & Clank: Up Your Arsenal's hook points (docs/port/MODS.md, section
 * 4), as rac2.h gives Going Commando's: for each, its name, its signature as
 * openrac_api.hook takes it, and the type of a replacement. Each disc's table
 * of them is the `hook` rows of port/game/rac3-<version>/libraries.tsv; every
 * hook point here is on both discs (PAL "pal" and NTSC-U "ntsc"). The addresses
 * in the comments are PAL's (games/rac3's names); a level's function is one
 * hook point in every level that has it. Each also has a permanent id
 * (sdk/bindings/rac3.json, rac3.ids.lock), which openrac_api.hook takes as
 * well; an id reuses Going Commando's <area>.<name> where the job is the same,
 * so a mod for both games reads alike (openrac-mods docs/MULTI_GAME.md).
 *
 * Parameters are as the port translates the game: u32 is a game address or an
 * unsigned word, i32 an int, f32 a float.
 *
 * Each hook point has three names here: OPENRAC_RAC3_HOOK_<name>, the string
 * openrac_api.hook takes; OPENRAC_RAC3_SIG_<name>, its signature string; and
 * openrac_rac3_<name>, the type of a function that can replace it.
 * OPENRAC_RAC3_HOOK takes them together. On a port that lacks one,
 * openrac_api.hook returns OPENRAC_HOOK_UNKNOWN. The first came with
 * SDK 1.27.1.
 */
#ifndef OPENRAC_GAMES_RAC3_H
#define OPENRAC_GAMES_RAC3_H

#include "openrac/openrac_mod.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Hero_TakeDamage (func_L01_004DFEA0, rac3.player.take_damage): Takes a hit's
 * points from the hero's health (the s32 at 0x001A7430, hero +0x2850), scaled
 * by the armour's factor and the help measure's, at least 1 and never below 0
 * (hero_damage); the hero's hit reaction calls it for each hit. Going
 * Commando's rac2.player.take_damage. */
#define OPENRAC_RAC3_HOOK_Hero_TakeDamage "Hero_TakeDamage"
#define OPENRAC_RAC3_SIG_Hero_TakeDamage "void(i32)"
typedef void (*openrac_rac3_Hero_TakeDamage)(int32_t amount);

/* Item_Give (func_L01_00419188, rac3.item.give): Gives the player item id
 * (item_give): its owned and new bytes (0x00142CA0, 0x00142D40, a byte per
 * item), its row's starting ammo to a gun that has none, the vendor's list
 * (Vendor_StockAdd) and the quick select. Givers, purchases and each level's
 * start (Level_GiveItems) go through it. */
#define OPENRAC_RAC3_HOOK_Item_Give "Item_Give"
#define OPENRAC_RAC3_SIG_Item_Give "void(i32)"
typedef void (*openrac_rac3_Item_Give)(int32_t id);

/* Item_Upgrade (func_L01_00419D48, rac3.item.upgrade): The vendor's Mega
 * upgrade of item id (weapon_buy_mega): its level set to 5, its ammo filled,
 * its experience cleared. The vendor calls it after the price is paid; a
 * replacement can carry out its own upgrade. */
#define OPENRAC_RAC3_HOOK_Item_Upgrade "Item_Upgrade"
#define OPENRAC_RAC3_SIG_Item_Upgrade "i32(i32)"
typedef int32_t (*openrac_rac3_Item_Upgrade)(int32_t id);

/* Weapon_LevelUp (func_L01_00418C90, rac3.weapon.level_up): Steps weapon id to
 * its next level (weapon_level_up): its row (the item's byte at 0x001425C0)
 * moves along the row's +0x46, its experience is raised to the old row's step
 * and its ammo filled. A replacement that does not call the original blocks the
 * step. */
#define OPENRAC_RAC3_HOOK_Weapon_LevelUp "Weapon_LevelUp"
#define OPENRAC_RAC3_SIG_Weapon_LevelUp "void(i32)"
typedef void (*openrac_rac3_Weapon_LevelUp)(int32_t id);

/* Weapon_TakeAmmo (func_L01_005118D0, rac3.weapon.take_ammo): Takes rounds of a
 * gun's ammo (ammo_use; item -1: the one in hand): 1 when there were enough, 0
 * otherwise; always 1 for a gun without a maximum. Every gun calls it as it
 * fires. Rac1's TakeAmmo. */
#define OPENRAC_RAC3_HOOK_Weapon_TakeAmmo "Weapon_TakeAmmo"
#define OPENRAC_RAC3_SIG_Weapon_TakeAmmo "i32(i32,i32)"
typedef int32_t (*openrac_rac3_Weapon_TakeAmmo)(int32_t item, int32_t amount);

/* Weapon_AddAmmo (func_L01_00511958, rac3.weapon.add_ammo): Adds rounds to a
 * gun's ammo (ammo_add, the words at 0x001427F0), capped at its row's maximum
 * (+0x8A); returns what did not fit. Ammo pickups and the vendor call it. */
#define OPENRAC_RAC3_HOOK_Weapon_AddAmmo "Weapon_AddAmmo"
#define OPENRAC_RAC3_SIG_Weapon_AddAmmo "i32(i32,i32)"
typedef int32_t (*openrac_rac3_Weapon_AddAmmo)(int32_t item, int32_t amount);

/* Vendor_Price (func_L01_004BA830, rac3.vendor.price): The price in bolts of
 * the vendor's row under the cursor (vendor_price): the gun's (+0x7C of its
 * row), its level-5 row's for a Mega row, 9/10 of it with the discount. The
 * vendor's screen and the purchase both ask it. */
#define OPENRAC_RAC3_HOOK_Vendor_Price "Vendor_Price"
#define OPENRAC_RAC3_SIG_Vendor_Price "i32()"
typedef int32_t (*openrac_rac3_Vendor_Price)(void);

/* Vendor_BuildList (func_L01_004BAA20, rac3.vendor.build_list): Fills the
 * vendor's weapons rows from its stock (vendor_weapon_list): a rounds row for
 * each owned gun that is not full, a special row, a row for each gun for sale
 * (Mega rows in challenge mode), and keeps the cursor on its item. The vendor
 * calls it as it opens and after a purchase. */
#define OPENRAC_RAC3_HOOK_Vendor_BuildList "Vendor_BuildList"
#define OPENRAC_RAC3_SIG_Vendor_BuildList "i32(i32)"
typedef int32_t (*openrac_rac3_Vendor_BuildList)(int32_t mode);

/* Vendor_StockAdd (func_L01_00419248, rac3.vendor.stock_add): Lists item id for
 * the vendor (vendor_stock_add; vendor_stock at 0x001D54D8, a u16 per entry:
 * the item, bit 15 owned, bit 14 not yet for sale). Item_Give calls it. */
#define OPENRAC_RAC3_HOOK_Vendor_StockAdd "Vendor_StockAdd"
#define OPENRAC_RAC3_SIG_Vendor_StockAdd "i32(i32)"
typedef int32_t (*openrac_rac3_Vendor_StockAdd)(int32_t id);

/* Moby_RecordDeath (func_L01_004443E8, rac3.moby.record_death): An enemy's
 * death (moby_killed): its class's experience to the gun that killed it (by its
 * damage record), the hero's experience and its bolt drop (Bolt_SpawnPickups).
 * Enemies call it as they die. Going Commando's rac2.moby.record_death. */
#define OPENRAC_RAC3_HOOK_Moby_RecordDeath "Moby_RecordDeath"
#define OPENRAC_RAC3_SIG_Moby_RecordDeath "void(u32,i32,i32)"
typedef void (*openrac_rac3_Moby_RecordDeath)(uint32_t moby, int32_t hit,
                                              int32_t killer);

/* Moby_PostHit (func_L01_00446978, rac3.combat.post_hit): Queues a damage
 * record (a game address) for moby victim in the hit ring (damage_queue;
 * 0x001EED00, 64 entries): a moby keeps one pending
 * (+0xA8), which a hit at least as strong replaces and a weaker one only adds
 * its flags to. The guns and the shock mod call it. Going Commando's
 * rac2.combat.post_hit. */
#define OPENRAC_RAC3_HOOK_Moby_PostHit "Moby_PostHit"
#define OPENRAC_RAC3_SIG_Moby_PostHit "void(u32,u32)"
typedef void (*openrac_rac3_Moby_PostHit)(uint32_t victim, uint32_t record);

/* Bolt_SpawnPickups (func_L01_0044D360, rac3.bolt.spawn_pickups): Spawns a
 * burst of bolt coins from moby (bolts_drop): an amount from low to high split
 * into the biggest coins that fit, each made by Bolt_SpawnPickup; flag 8 at
 * most maximum coins (the rest banked, 0x0014269C). Enemies' drops
 * (Moby_Killed) and the levels' scripted bursts come here. A replacement can
 * change low and high, or make the coins itself. */
#define OPENRAC_RAC3_HOOK_Bolt_SpawnPickups "Bolt_SpawnPickups"
#define OPENRAC_RAC3_SIG_Bolt_SpawnPickups "void(u32,i32,i32,i32,i32,i32,f32)"
typedef void (*openrac_rac3_Bolt_SpawnPickups)(uint32_t moby, int32_t low,
                                               int32_t high, int32_t flags,
                                               int32_t surface, int32_t maximum,
                                               float height);

/* Bolt_SpawnPickup (func_L01_002F8F20, rac3.bolt.spawn_pickup): Makes one bolt
 * coin worth value at position with velocity (game addresses of four floats
 * each) from source (bolt_coin_spawn): its moby, or 0; 64 units or more from
 * the camera the value is banked instead. */
#define OPENRAC_RAC3_HOOK_Bolt_SpawnPickup "Bolt_SpawnPickup"
#define OPENRAC_RAC3_SIG_Bolt_SpawnPickup "i32(i32,i32,i32,i32,i32,i32)"
typedef int32_t (*openrac_rac3_Bolt_SpawnPickup)(int32_t source,
                                                 int32_t position,
                                                 int32_t velocity,
                                                 int32_t flags, int32_t value,
                                                 int32_t counted);

/* Bolt_Collect (func_L01_002F88E0, rac3.bolt.collect): A bolt coin collected
 * (bolt_pickup_collect): its value added to the player's bolts (0x00142660),
 * the bolt HUD shown for 180 frames and its sparkle. The coin's update calls it
 * as it reaches the hero. A replacement can add more with openrac_api.bolts. */
#define OPENRAC_RAC3_HOOK_Bolt_Collect "Bolt_Collect"
#define OPENRAC_RAC3_SIG_Bolt_Collect "i32(i32)"
typedef int32_t (*openrac_rac3_Bolt_Collect)(int32_t moby);

/* Level_Load (func_L01_004D7658, rac3.level.load): The way to the next level
 * (level_load, each level's copy): picks the transition for the level asked
 * for, sets level_current (0x001D545C) and starts reading its files. Going
 * Commando's rac2.level.load. */
#define OPENRAC_RAC3_HOOK_Level_Load "Level_Load"
#define OPENRAC_RAC3_SIG_Level_Load "i32()"
typedef int32_t (*openrac_rac3_Level_Load)(void);

/* Level_GiveItems (func_L01_004227D8, rac3.level.give_items): A level's start
 * (give_level_items): the standing items (the suit, the camera options, the
 * thruster-pack) through Item_Give, then the level's own. Every level calls it
 * as it starts. */
#define OPENRAC_RAC3_HOOK_Level_GiveItems "Level_GiveItems"
#define OPENRAC_RAC3_SIG_Level_GiveItems "void()"
typedef void (*openrac_rac3_Level_GiveItems)(void);

/* Hero_DeathDone (func_L01_004EDE10, rac3.player.death_done): The hero's death
 * over (hero_death_done: state 57 ended, or a fall out of the level): the death
 * counted in the stats and the respawn asked for (0x001A71D2), which the level
 * carries out at the end of the frame. */
#define OPENRAC_RAC3_HOOK_Hero_DeathDone "Hero_DeathDone"
#define OPENRAC_RAC3_SIG_Hero_DeathDone "void()"
typedef void (*openrac_rac3_Hero_DeathDone)(void);

/* Takes a hook point by its name here, its signature and a replacement of its
 * type; the original is written to `original` (OPENRAC_HOOK_OK, or the reason).
 * Only during openrac_mod_load. */
#define OPENRAC_RAC3_HOOK(api, mod, point, replacement, original)              \
  (api)->hook((mod), OPENRAC_RAC3_HOOK_##point, OPENRAC_RAC3_SIG_##point,      \
              (void *)(replacement), (void **)(original))

/* ---- generated by sdk/tools/gen_binding.py from sdk/bindings/rac3.json: do not edit ---- */
/* Hook points added since this header was last written by hand, from the binding table.
 * As the others: on a port that lacks one, openrac_api.hook returns OPENRAC_HOOK_UNKNOWN. */

/* Hud_QuickSelect_Init: Sets up the quick select's panel (quick_select_ring_init) as it opens,
 * paused or not: the first page's eight slots from the player's quick select (0x001D4C60; the
 * second page's eight are at 0x001D4C80), its size and fades, no slot chosen. Clank's own ring
 * is not covered. */
#define OPENRAC_RAC3_HOOK_Hud_QuickSelect_Init "Hud_QuickSelect_Init"
#define OPENRAC_RAC3_SIG_Hud_QuickSelect_Init "void(u32)"
typedef void (*openrac_rac3_Hud_QuickSelect_Init)(uint32_t panel);

/* Hud_QuickSelect_Update: The quick select each tick (quick_select_ring_update): while R1 is
 * held (R2 in the other button layout) it shows the second page, the stick or the d-pad picks a
 * slot, the gadget's class is loaded, and letting go of Triangle equips it and closes the
 * panel. A short tap of Triangle, which takes the last gun, is not decided here but in the
 * hero's own code (hero_quick_switch_button: let go within 17 ticks), so it stays the game's
 * when this is replaced; a replacement equips nothing while no slot has been chosen, as the
 * game does. */
#define OPENRAC_RAC3_HOOK_Hud_QuickSelect_Update "Hud_QuickSelect_Update"
#define OPENRAC_RAC3_SIG_Hud_QuickSelect_Update "void(u32)"
typedef void (*openrac_rac3_Hud_QuickSelect_Update)(uint32_t selector);

/* Hud_QuickSelect_Draw: Draws the quick select (quick_select_ring_draw): the page's icons, the
 * chosen item's name and ammo. Returns the panel's width. */
#define OPENRAC_RAC3_HOOK_Hud_QuickSelect_Draw "Hud_QuickSelect_Draw"
#define OPENRAC_RAC3_SIG_Hud_QuickSelect_Draw "i32(u32)"
typedef int32_t (*openrac_rac3_Hud_QuickSelect_Draw)(uint32_t panel);

/* Hero_Update: The hero's whole update each tick: his animation, the stick and his state
 * machine (hero_update), his floor, ledges and rails, his state's transitions, his body, camera
 * and moby (hero_tick, in levels 1, 3, 5 to 7, 10 to 14, 16 to 24, 26 and 28 to 36; Florana's
 * own copy, hero_tick_florana; and hero_frame_marcadia in levels 4, 8, 9 and 27: one hook
 * point). Holostar Studios' Giant Clank runs his own update (giant_clank_rider_update) in its
 * place, which this point does not cover. Going Commando's rac2.player.update. A replacement
 * that skips the original moves him by itself. */
#define OPENRAC_RAC3_HOOK_Hero_Update "Hero_Update"
#define OPENRAC_RAC3_SIG_Hero_Update "void()"
typedef void (*openrac_rac3_Hero_Update)(void);

/* Hero_EnterMoveState: Puts the hero into a move state (the s32 at hero +0x25C4, 0x001A71A4):
 * hero_change_state in 20 levels, and the own copies of Florana, Marcadia, Aquatos,
 * Tyhrranosis, the Thran Asteroid Belt, Holostar Studios' Clank level, the Aquatos Base and the
 * vid-comics (levels 30 to 36): one hook point for all of them. It refuses the change and
 * returns 0 when hero_can_change_state says no; else it records the state before, sets up the
 * new state's motion and, when force is non-zero, its animation, and returns 1, or 0 where it
 * passes him on to another state. Every change of his state goes through it: his update, his
 * items, and the mobys and triggers that move him. A replacement can send him to another state
 * by calling the original with that state. Ratchet & Clank's rac1.player.enter_move_state. */
#define OPENRAC_RAC3_HOOK_Hero_EnterMoveState "Hero_EnterMoveState"
#define OPENRAC_RAC3_SIG_Hero_EnterMoveState "i32(i32,i32)"
typedef int32_t (*openrac_rac3_Hero_EnterMoveState)(int32_t state, int32_t force);

/* ---- end of the generated hook points ---- */

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_GAMES_RAC3_H */
