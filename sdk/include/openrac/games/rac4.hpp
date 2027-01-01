// Generated from sdk/bindings/rac4.json by sdk/tools/gen_binding.py. Do not edit.
// SPDX-License-Identifier: MIT
//
// rac4's hook points as C++ types, for the SDK's C++ layer (openrac/mod.hpp, docs/port/MODS.md):
// each one's permanent id, its name and signature as openrac_api.hook takes them, and the type of a
// function of it. mod.hook<...>() asks for a hook point by its id. The same types by id are in
// openrac::rac4::hooks (rac4.player.turn_to_heading: hooks::player::turn_to_heading).
#pragma once

#include <cstdint>

namespace openrac::rac4 {

// Takes a hit's points from a hero's health (hero_take_damage, f32 at +0x2E20): the amount times the difficulty's factor, rounded, at least 1, and never below 0; nothing for a hero of another machine. The hero's hit reaction, his burns and falls call it. Up Your Arsenal's rac3.player.take_damage.
struct Hero_TakeDamage {
    static constexpr const char* id = "rac4.player.take_damage";
    static constexpr const char* name = "Hero_TakeDamage";
    static constexpr const char* signature = "void(u32,f32)";
    using fn = void (*)(uint32_t, float);
};

// Adds health to a hero, up to his most (hero_heal, f32 at +0x2E20 and +0x2F24), and shows his health bar. Health pickups and the crates' nanotech call it.
struct Hero_Heal {
    static constexpr const char* id = "rac4.player.heal";
    static constexpr const char* name = "Hero_Heal";
    static constexpr const char* signature = "void(u32,f32)";
    using fn = void (*)(uint32_t, float);
};

// Reads the hit waiting on a hero's moby (hero_handle_hit): his damage (Hero_TakeDamage), the push and the reaction state, and the end of the bolt multiplier. A replacement that does not call the original leaves him untouched by hits.
struct Hero_HandleHit {
    static constexpr const char* id = "rac4.player.handle_hit";
    static constexpr const char* name = "Hero_HandleHit";
    static constexpr const char* signature = "i32(u32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t);
};

// Brings a hero back after his death (hero_respawn): full health, a place to stand, his item in hand and the camera behind him.
struct Hero_Respawn {
    static constexpr const char* id = "rac4.player.respawn";
    static constexpr const char* name = "Hero_Respawn";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// A hero's whole update each tick (hero_update): his state's own routine, his turn and matrix, what he holds and his timers. It runs once for each hero of the level, two in split-screen co-op: filter on hero. Going Commando's rac2.player.update.
struct Hero_Update {
    static constexpr const char* id = "rac4.player.update";
    static constexpr const char* name = "Hero_Update";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Eases a hero's speed (+0x1784) toward the speed he wants (+0x1780) each tick, by up when speeding up and by down when slowing (hero_approach_speed). Rac1's and rac2's player.approach_speed.
struct Hero_ApproachSpeed {
    static constexpr const char* id = "rac4.player.approach_speed";
    static constexpr const char* name = "Hero_ApproachSpeed";
    static constexpr const char* signature = "void(u32,f32,f32)";
    using fn = void (*)(uint32_t, float, float);
};

// Eases a hero's facing toward the way he moves (hero_turn_to_heading). Rac1's player.turn_to_heading.
struct Hero_TurnToHeading {
    static constexpr const char* id = "rac4.player.turn_to_heading";
    static constexpr const char* name = "Hero_TurnToHeading";
    static constexpr const char* signature = "void(u32,i32,f32,f32,f32)";
    using fn = void (*)(uint32_t, int32_t, float, float, float);
};

// Gives a hero his inventory record as a level starts, and in a new game his first weapons (hero_init_inventory): 2, 3, 12, 14 and 1 through Item_Give, 7 too in split-screen co-op, and one alpha mod.
struct Hero_InitInventory {
    static constexpr const char* id = "rac4.player.init_inventory";
    static constexpr const char* name = "Hero_InitInventory";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Gives weapon or gadget item at level (weapon_give): nothing when it is owned already; its first alpha mod, and a full load of ammo for a gun that has none (any gun with refill). inventory is the game address of the player's record (hero +0x26E4). Purchases, pickups and a new game go through it.
struct Item_Give {
    static constexpr const char* id = "rac4.item.give";
    static constexpr const char* name = "Item_Give";
    static constexpr const char* signature = "void(i32,i32,i32,i32,i32)";
    using fn = void (*)(int32_t, int32_t, int32_t, int32_t, int32_t);
};

// Takes weapon item away (weapon_remove): its ammo and experience to 0 and its level to -1. inventory is the game address of the player's record (hero +0x26E4).
struct Item_Remove {
    static constexpr const char* id = "rac4.item.remove";
    static constexpr const char* name = "Item_Remove";
    static constexpr const char* signature = "void(i32,i32)";
    using fn = void (*)(int32_t, int32_t);
};

// Steps weapon item to its next level (weapon_level_up): the level and its experience, an alpha mod below level 10, the ammo at least about a third, and the message (screen: the upgrade screen instead). moby is the weapon in his hand, or 0. The vendor's upgrades call it too. A replacement that does not call the original blocks the step.
struct Weapon_LevelUp {
    static constexpr const char* id = "rac4.weapon.level_up";
    static constexpr const char* name = "Weapon_LevelUp";
    static constexpr const char* signature = "void(i32,i32,u32,i32,i32,i32)";
    using fn = void (*)(int32_t, int32_t, uint32_t, int32_t, int32_t, int32_t);
};

// Adds experience to weapon item (weapon_add_experience) and returns 1 when it is enough for the next level: the caller then calls Weapon_LevelUp. Nothing for one not owned, one without ammo, or one at level 10 or 99.
struct Weapon_AddExperience {
    static constexpr const char* id = "rac4.weapon.add_experience";
    static constexpr const char* name = "Weapon_AddExperience";
    static constexpr const char* signature = "i32(u32,i32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t, int32_t);
};

// The experience weapon item needs to leave level (weapon_get_level_experience, levels from 0). A replacement can make weapons level faster or slower; the weapon's bar reads it too.
struct Weapon_LevelExperience {
    static constexpr const char* id = "rac4.weapon.level_experience";
    static constexpr const char* name = "Weapon_LevelExperience";
    static constexpr const char* signature = "i32(i32,i32)";
    using fn = int32_t (*)(int32_t, int32_t);
};

// Adds rounds to weapon item's ammo, up to its max ammo (weapon_add_ammo); a negative amount takes them, which is how Weapon_TakeAmmo does it. Pickups and the vendor call it.
struct Weapon_AddAmmo {
    static constexpr const char* id = "rac4.weapon.add_ammo";
    static constexpr const char* name = "Weapon_AddAmmo";
    static constexpr const char* signature = "i32(i32,i32,i32)";
    using fn = int32_t (*)(int32_t, int32_t, int32_t);
};

// Takes rounds of weapon item's ammo as it fires (weapon_remove_ammo). A replacement that does not call the original gives endless ammo. Rac1's and rac3's take_ammo, with the inventory first.
struct Weapon_TakeAmmo {
    static constexpr const char* id = "rac4.weapon.take_ammo";
    static constexpr const char* name = "Weapon_TakeAmmo";
    static constexpr const char* signature = "void(u32,i32,i32)";
    using fn = void (*)(uint32_t, int32_t, int32_t);
};

// Weapon item's max ammo (weapon_get_max_ammo): its record's (+0x42, +0x44 online) and the ammo mods' share. Pickups, the vendor, the HUD and the weapon select all ask it.
struct Weapon_MaxAmmo {
    static constexpr const char* id = "rac4.weapon.max_ammo";
    static constexpr const char* name = "Weapon_MaxAmmo";
    static constexpr const char* signature = "i16(i32,i32)";
    using fn = int16_t (*)(int32_t, int32_t);
};

// Adds one alpha mod of kind mod (1 to 8) to the spares (alpha_mod_add), fits it to weapon item when that is 2 or more, and shows its message for player popup (-1: none).
struct WeaponMod_GiveAlpha {
    static constexpr const char* id = "rac4.weapon_mod.give_alpha";
    static constexpr const char* name = "WeaponMod_GiveAlpha";
    static constexpr const char* signature = "void(u32,i32,i32,i32)";
    using fn = void (*)(uint32_t, int32_t, int32_t, int32_t);
};

// Fits a spare alpha mod to weapon item's first free slot (alpha_mod_install), one slot a level up to 10: 1 done, 0 no spare or no slot.
struct WeaponMod_FitAlpha {
    static constexpr const char* id = "rac4.weapon_mod.fit_alpha";
    static constexpr const char* name = "WeaponMod_FitAlpha";
    static constexpr const char* signature = "i32(i32,i32,i32)";
    using fn = int32_t (*)(int32_t, int32_t, int32_t);
};

// Unlocks omega mod mod (1 to 8) for every weapon that takes it (omega_mod_unlock) and fits it to weapon item when that is 2 or more.
struct WeaponMod_UnlockOmega {
    static constexpr const char* id = "rac4.weapon_mod.unlock_omega";
    static constexpr const char* name = "WeaponMod_UnlockOmega";
    static constexpr const char* signature = "void(u32,i32,i32,i32)";
    using fn = void (*)(uint32_t, int32_t, int32_t, int32_t);
};

// Fits omega mod mod to weapon item in place of the one it has (omega_mod_equip; 0 takes it off): 1 done, 0 not unlocked.
struct WeaponMod_FitOmega {
    static constexpr const char* id = "rac4.weapon_mod.fit_omega";
    static constexpr const char* name = "WeaponMod_FitOmega";
    static constexpr const char* signature = "i32(u32,i32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t, int32_t);
};

// Fills the vendor's rows (0x24 bytes each: kind, id, price and texts) at rows, at most max, and returns how many: ammo, weapons, mods and armour, or the vehicles' parts, or the skins. The vendor calls it as it opens and after a purchase.
struct Vendor_BuildList {
    static constexpr const char* id = "rac4.vendor.build_list";
    static constexpr const char* name = "Vendor_BuildList";
    static constexpr const char* signature = "i32(u32,i32,i32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t, int32_t, int32_t);
};

// Buys the vendor's row (vendor_buy_item): checks and takes the price (row +8; kind 12, a skin, takes points; the others bolts) and gives what it sells (kind at row +0, number at +4): 1 ammo, 2 a weapon, 3 a level, 4 an alpha mod, 5 an omega mod. 1 bought, 0 not enough.
struct Vendor_Buy {
    static constexpr const char* id = "rac4.vendor.buy";
    static constexpr const char* name = "Vendor_Buy";
    static constexpr const char* signature = "i32(u32,i32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t, int32_t);
};

// Pays for a destroyed enemy or object (moby_destroy_reward): experience for the hero (0x00171B48) and the weapon that did it, bolts times the bolt multiplier (Bolt_SpawnPickups) and the count of its class. The campaign's only. Rac2's and rac3's moby.record_death.
struct Moby_RecordDeath {
    static constexpr const char* id = "rac4.moby.record_death";
    static constexpr const char* name = "Moby_RecordDeath";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Queues a damage record (a game address: +0x10 the attacker, +0x14 its flags, +0x1C the damage, f32) for moby victim in the hit ring (moby_damage_queue; 0x002397C0, 64 entries of 0x40 bytes). A moby keeps one waiting, which a stronger hit replaces. Rac2's and rac3's combat.post_hit; hits given as a place and a push do not come here.
struct Moby_PostHit {
    static constexpr const char* id = "rac4.combat.post_hit";
    static constexpr const char* name = "Moby_PostHit";
    static constexpr const char* signature = "void(u32,u32)";
    using fn = void (*)(uint32_t, uint32_t);
};

// Works out what the hit waiting on a moby does to it (moby_resolve_hit): writes the damage (f32) at damage, a teammate's at friendly, its push and its reaction. Enemies, vehicles and squad bots all call it, so a replacement can call the original and then change the f32 at damage.
struct Moby_ResolveHit {
    static constexpr const char* id = "rac4.combat.resolve_hit";
    static constexpr const char* name = "Moby_ResolveHit";
    static constexpr const char* signature = "void(u32,u32,u32,u32,u32,u32)";
    using fn = void (*)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
};

// Throws a burst of bolts out of moby (bolt_drops_spawn): amount split into at most count pieces of the biggest sizes that fit. Returns what is left over, which the next burst gets. Enemies and crates call it; a replacement can change amount.
struct Bolt_SpawnPickups {
    static constexpr const char* id = "rac4.bolt.spawn_pickups";
    static constexpr const char* name = "Bolt_SpawnPickups";
    static constexpr const char* signature = "i32(u32,i32,i32)";
    using fn = int32_t (*)(uint32_t, int32_t, int32_t);
};

// Collects a bolt: its value added to the player's bolts (0x00171B40) and to the bolt counter. A replacement can add more with openrac_api.bolts. Rac2's and rac3's bolt.collect.
struct Bolt_Collect {
    static constexpr const char* id = "rac4.bolt.collect";
    static constexpr const char* name = "Bolt_Collect";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Counts a kill toward the next step of challenge mode's bolt multiplier (bolt_multiplier_advance; the step at 0x00171B5E, at most 19). Nothing outside challenge mode.
struct Bolt_RaiseMultiplier {
    static constexpr const char* id = "rac4.bolt.raise_multiplier";
    static constexpr const char* name = "Bolt_RaiseMultiplier";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};

// Starts mission number mission of the level, from 0 (challenge_start; sdk/catalogue/rac4/missions.tsv): it becomes the current one (0x0021F198) and the level's own start runs.
struct Mission_Start {
    static constexpr const char* id = "rac4.mission.start";
    static constexpr const char* name = "Mission_Start";
    static constexpr const char* signature = "void(i32)";
    using fn = void (*)(int32_t);
};

// Whether a mission's requirement (a game address) is met (challenge_is_available): the medals, the rank, the Dread Points and the mission before it. A replacement returning 1 opens every mission.
struct Mission_IsAvailable {
    static constexpr const char* id = "rac4.mission.is_available";
    static constexpr const char* name = "Mission_IsAvailable";
    static constexpr const char* signature = "i32(u32)";
    using fn = int32_t (*)(uint32_t);
};

// The bolts a mission pays (challenge_bolt_reward): half as much each time it was done before, none after the third, more in challenge mode. The mission list shows it.
struct Mission_BoltReward {
    static constexpr const char* id = "rac4.mission.bolt_reward";
    static constexpr const char* name = "Mission_BoltReward";
    static constexpr const char* signature = "i32(i32,i32)";
    using fn = int32_t (*)(int32_t, int32_t);
};

// The Dread Points a mission pays (challenge_experience_reward), half as much each time it was done before.
struct Mission_PointsReward {
    static constexpr const char* id = "rac4.mission.points_reward";
    static constexpr const char* name = "Mission_PointsReward";
    static constexpr const char* signature = "i32(i32,i32)";
    using fn = int32_t (*)(int32_t, int32_t);
};

// Earns a skill point of level, once (challenge_complete; key: sdk/catalogue/rac4/skill_points.tsv): its bolts, the level's when all 15 are earned, and the message. A replacement that does not call the original earns none.
struct SkillPoint_Complete {
    static constexpr const char* id = "rac4.skill_point.complete";
    static constexpr const char* name = "SkillPoint_Complete";
    static constexpr const char* signature = "void(i32,i32)";
    using fn = void (*)(int32_t, int32_t);
};

// The current mission won (mission_complete), as its end page opens: counts the win, pays its Dread Points and bolts, opens what it unlocks and saves. rac4.mission.start is where a mission begins.
struct Mission_Complete {
    static constexpr const char* id = "rac4.mission.complete";
    static constexpr const char* name = "Mission_Complete";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};

// The way to the next level (level_change_begin): picks the change for the level asked for (0x002212E0) and starts reading its files. Rac2's and rac3's level.load.
struct Level_Load {
    static constexpr const char* id = "rac4.level.load";
    static constexpr const char* name = "Level_Load";
    static constexpr const char* signature = "i32()";
    using fn = int32_t (*)();
};

// Asks for a level (level_change_request; -1: back to the title screen): the request is carried out at the end of the frame. The star map, the missions' ends and openrac_api.play_travel come here.
struct Level_Request {
    static constexpr const char* id = "rac4.level.request";
    static constexpr const char* name = "Level_Request";
    static constexpr const char* signature = "void(i32,i32,i32)";
    using fn = void (*)(int32_t, int32_t, int32_t);
};

// Puts the players, the fog and the level's part back as the last checkpoint kept them (checkpoint_restore_level), or clears it when there is none.
struct Level_RestoreCheckpoint {
    static constexpr const char* id = "rac4.level.restore_checkpoint";
    static constexpr const char* name = "Level_RestoreCheckpoint";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};

// A combat bot's whole update each tick (squad_bot_update): his order, then his state. It runs for Merc and for Green.
struct Squad_UpdateBot {
    static constexpr const char* id = "rac4.squad.update_bot";
    static constexpr const char* name = "Squad_UpdateBot";
    static constexpr const char* signature = "void(i32)";
    using fn = void (*)(int32_t);
};

// Runs a combat bot's current order (squad_bot_run_order, a byte at moby +0x69): his stance, his target and when he shoots.
struct Squad_RunOrder {
    static constexpr const char* id = "rac4.squad.run_order";
    static constexpr const char* name = "Squad_RunOrder";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Brings a combat bot back on his feet (squad_bot_revive): his health to its most.
struct Squad_Revive {
    static constexpr const char* id = "rac4.squad.revive";
    static constexpr const char* name = "Squad_Revive";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// A hero takes a vehicle's wheel: vehicle +0x2B8 is the driver, hero +0x2EF4 the vehicle; his state becomes 0x31.
struct Vehicle_EnterDriver {
    static constexpr const char* id = "rac4.vehicle.enter_driver";
    static constexpr const char* name = "Vehicle_EnterDriver";
    static constexpr const char* signature = "void(u32,u32)";
    using fn = void (*)(uint32_t, uint32_t);
};

// A hero takes a vehicle's second seat (vehicle_enter_passenger, +0x2BC): the gunner's.
struct Vehicle_EnterPassenger {
    static constexpr const char* id = "rac4.vehicle.enter_passenger";
    static constexpr const char* name = "Vehicle_EnterPassenger";
    static constexpr const char* signature = "void(u32,u32)";
    using fn = void (*)(uint32_t, uint32_t);
};

// The driver leaves a vehicle (vehicle_exit_driver); hero may be 0.
struct Vehicle_ExitDriver {
    static constexpr const char* id = "rac4.vehicle.exit_driver";
    static constexpr const char* name = "Vehicle_ExitDriver";
    static constexpr const char* signature = "void(u32,u32,i32,i32)";
    using fn = void (*)(uint32_t, uint32_t, int32_t, int32_t);
};

// Applies the hit waiting on a vehicle to its health and wrecks it at 0 (vehicle_update_damage). A replacement that does not call the original keeps vehicles whole.
struct Vehicle_UpdateDamage {
    static constexpr const char* id = "rac4.vehicle.update_damage";
    static constexpr const char* name = "Vehicle_UpdateDamage";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

// Builds the quick select (quick_select_build_ui) for the player whose screen it is: the weapon wheel's icons, name and ammo.
struct Hud_QuickSelect_Init {
    static constexpr const char* id = "rac4.hud.quick_select.init";
    static constexpr const char* name = "Hud_QuickSelect_Init";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};

// The quick select's wheel each tick (quick_select_wheel_update): the stick picks a slot, which becomes the weapon to hold. The slots are at 0x00308108, 0xB8 bytes a player.
struct Hud_QuickSelect_Update {
    static constexpr const char* id = "rac4.hud.quick_select.update";
    static constexpr const char* name = "Hud_QuickSelect_Update";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};

// The follow camera's read of the look stick each tick (camera_read_look_stick): the game addresses of the floats it then turns and tilts by. Going Commando's rac2.camera.follow.read_stick.
struct FollowCamera_ReadStick {
    static constexpr const char* id = "rac4.camera.follow.read_stick";
    static constexpr const char* name = "FollowCamera_ReadStick";
    static constexpr const char* signature = "void(u32,u32,u32)";
    using fn = void (*)(uint32_t, uint32_t, uint32_t);
};

// Finds the game's text of an id (text_get): the game address of its string in the language played, which every label, name and message asks. Going Commando's rac2.text.by_id.
struct Text_ById {
    static constexpr const char* id = "rac4.text.by_id";
    static constexpr const char* name = "Text_ById";
    static constexpr const char* signature = "u32(i32)";
    using fn = uint32_t (*)(int32_t);
};

// Writes the game's progress into the save at output (save_pack_game_data): the common part, then the 15 levels'. A mod that stands something of its own in for an item puts it back before calling the original.
struct Save_Serialize {
    static constexpr const char* id = "rac4.save.serialize";
    static constexpr const char* name = "Save_Serialize";
    static constexpr const char* signature = "void(u32)";
    using fn = void (*)(uint32_t);
};

namespace hooks {
    namespace bolt {
        using collect = rac4::Bolt_Collect;
        using raise_multiplier = rac4::Bolt_RaiseMultiplier;
        using spawn_pickups = rac4::Bolt_SpawnPickups;
    }  // namespace bolt
    namespace camera {
        namespace follow {
            using read_stick = rac4::FollowCamera_ReadStick;
        }  // namespace follow
    }  // namespace camera
    namespace combat {
        using post_hit = rac4::Moby_PostHit;
        using resolve_hit = rac4::Moby_ResolveHit;
    }  // namespace combat
    namespace hud {
        namespace quick_select {
            using init = rac4::Hud_QuickSelect_Init;
            using update = rac4::Hud_QuickSelect_Update;
        }  // namespace quick_select
    }  // namespace hud
    namespace item {
        using give = rac4::Item_Give;
        using remove = rac4::Item_Remove;
    }  // namespace item
    namespace level {
        using load = rac4::Level_Load;
        using request = rac4::Level_Request;
        using restore_checkpoint = rac4::Level_RestoreCheckpoint;
    }  // namespace level
    namespace mission {
        using bolt_reward = rac4::Mission_BoltReward;
        using complete = rac4::Mission_Complete;
        using is_available = rac4::Mission_IsAvailable;
        using points_reward = rac4::Mission_PointsReward;
        using start = rac4::Mission_Start;
    }  // namespace mission
    namespace moby {
        using record_death = rac4::Moby_RecordDeath;
    }  // namespace moby
    namespace player {
        using approach_speed = rac4::Hero_ApproachSpeed;
        using handle_hit = rac4::Hero_HandleHit;
        using heal = rac4::Hero_Heal;
        using init_inventory = rac4::Hero_InitInventory;
        using respawn = rac4::Hero_Respawn;
        using take_damage = rac4::Hero_TakeDamage;
        using turn_to_heading = rac4::Hero_TurnToHeading;
        using update = rac4::Hero_Update;
    }  // namespace player
    namespace save {
        using serialize = rac4::Save_Serialize;
    }  // namespace save
    namespace skill_point {
        using complete = rac4::SkillPoint_Complete;
    }  // namespace skill_point
    namespace squad {
        using revive = rac4::Squad_Revive;
        using run_order = rac4::Squad_RunOrder;
        using update_bot = rac4::Squad_UpdateBot;
    }  // namespace squad
    namespace text {
        using by_id = rac4::Text_ById;
    }  // namespace text
    namespace vehicle {
        using enter_driver = rac4::Vehicle_EnterDriver;
        using enter_passenger = rac4::Vehicle_EnterPassenger;
        using exit_driver = rac4::Vehicle_ExitDriver;
        using update_damage = rac4::Vehicle_UpdateDamage;
    }  // namespace vehicle
    namespace vendor {
        using build_list = rac4::Vendor_BuildList;
        using buy = rac4::Vendor_Buy;
    }  // namespace vendor
    namespace weapon {
        using add_ammo = rac4::Weapon_AddAmmo;
        using add_experience = rac4::Weapon_AddExperience;
        using level_experience = rac4::Weapon_LevelExperience;
        using level_up = rac4::Weapon_LevelUp;
        using max_ammo = rac4::Weapon_MaxAmmo;
        using take_ammo = rac4::Weapon_TakeAmmo;
    }  // namespace weapon
    namespace weapon_mod {
        using fit_alpha = rac4::WeaponMod_FitAlpha;
        using fit_omega = rac4::WeaponMod_FitOmega;
        using give_alpha = rac4::WeaponMod_GiveAlpha;
        using unlock_omega = rac4::WeaponMod_UnlockOmega;
    }  // namespace weapon_mod
}  // namespace hooks

}  // namespace openrac::rac4
