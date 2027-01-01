-- Generated from sdk/bindings/rac4.json by sdk/tools/gen_binding.py. Do not edit.
-- SPDX-License-Identifier: MIT
--
-- The `openrac` global as a script mod for rac4 sees it (docs/port/MODS.md, section 11): put this
-- file where your editor's Luau language server reads definitions (luau-lsp: --definitions).
-- A hook point is named by its permanent id (rac4.player.turn_to_heading) or one of its aliases.

type HookPoint =
      "rac4.player.take_damage"
    | "rac4.player.heal"
    | "rac4.player.handle_hit"
    | "rac4.player.respawn"
    | "rac4.player.update"
    | "rac4.player.approach_speed"
    | "rac4.player.turn_to_heading"
    | "rac4.player.init_inventory"
    | "rac4.item.give"
    | "rac4.item.remove"
    | "rac4.weapon.level_up"
    | "rac4.weapon.add_experience"
    | "rac4.weapon.level_experience"
    | "rac4.weapon.add_ammo"
    | "rac4.weapon.take_ammo"
    | "rac4.weapon.max_ammo"
    | "rac4.weapon_mod.give_alpha"
    | "rac4.weapon_mod.fit_alpha"
    | "rac4.weapon_mod.unlock_omega"
    | "rac4.weapon_mod.fit_omega"
    | "rac4.vendor.build_list"
    | "rac4.vendor.buy"
    | "rac4.moby.record_death"
    | "rac4.combat.post_hit"
    | "rac4.combat.resolve_hit"
    | "rac4.bolt.spawn_pickups"
    | "rac4.bolt.collect"
    | "rac4.bolt.raise_multiplier"
    | "rac4.mission.start"
    | "rac4.mission.is_available"
    | "rac4.mission.bolt_reward"
    | "rac4.mission.points_reward"
    | "rac4.skill_point.complete"
    | "rac4.mission.complete"
    | "rac4.level.load"
    | "rac4.level.request"
    | "rac4.level.restore_checkpoint"
    | "rac4.squad.update_bot"
    | "rac4.squad.run_order"
    | "rac4.squad.revive"
    | "rac4.vehicle.enter_driver"
    | "rac4.vehicle.enter_passenger"
    | "rac4.vehicle.exit_driver"
    | "rac4.vehicle.update_damage"
    | "rac4.hud.quick_select.init"
    | "rac4.hud.quick_select.update"
    | "rac4.camera.follow.read_stick"
    | "rac4.text.by_id"
    | "rac4.save.serialize"
    | "Bolt_Collect"
    | "Bolt_RaiseMultiplier"
    | "Bolt_SpawnPickups"
    | "FollowCamera_ReadStick"
    | "Hero_ApproachSpeed"
    | "Hero_HandleHit"
    | "Hero_Heal"
    | "Hero_InitInventory"
    | "Hero_Respawn"
    | "Hero_TakeDamage"
    | "Hero_TurnToHeading"
    | "Hero_Update"
    | "Hud_QuickSelect_Init"
    | "Hud_QuickSelect_Update"
    | "Item_Give"
    | "Item_Remove"
    | "Level_Load"
    | "Level_Request"
    | "Level_RestoreCheckpoint"
    | "Mission_BoltReward"
    | "Mission_Complete"
    | "Mission_IsAvailable"
    | "Mission_PointsReward"
    | "Mission_Start"
    | "Moby_PostHit"
    | "Moby_RecordDeath"
    | "Moby_ResolveHit"
    | "Save_Serialize"
    | "SkillPoint_Complete"
    | "Squad_Revive"
    | "Squad_RunOrder"
    | "Squad_UpdateBot"
    | "Text_ById"
    | "Vehicle_EnterDriver"
    | "Vehicle_EnterPassenger"
    | "Vehicle_ExitDriver"
    | "Vehicle_UpdateDamage"
    | "Vendor_BuildList"
    | "Vendor_Buy"
    | "WeaponMod_FitAlpha"
    | "WeaponMod_FitOmega"
    | "WeaponMod_GiveAlpha"
    | "WeaponMod_UnlockOmega"
    | "Weapon_AddAmmo"
    | "Weapon_AddExperience"
    | "Weapon_LevelExperience"
    | "Weapon_LevelUp"
    | "Weapon_MaxAmmo"
    | "Weapon_TakeAmmo"
type MemoryType = "u8" | "i8" | "u16" | "i16" | "u32" | "i32" | "f32"

type Fields = {
    progress: {
        bolts: number, -- The player's bolts, at most 99,999,999.
        experience: number, -- The hero's experience.
        dread_points: number, -- The Dread Points earned.
        level: number, -- read-only; The hero's level.
        skin_points_spent: number, -- The points spent on skins, of those the missions earned.
        bolt_multiplier: number, -- Steps of the bolt multiplier in challenge mode: enemies pay this and one more times their bolts.
        challenge_mode: number, -- Not 0 in challenge mode.
    },
    game: {
        level: number, -- read-only; The level played or loading.
        mode: number, -- read-only; What runs: 0 play, 1 a movie, 2 a scene, 3 the pause menu, 4 another menu, 6 loading.
        difficulty: number, -- The difficulty, from 0 for the easiest.
        frame: number, -- read-only; Frames since the start.
    },
}

-- rac4.player.take_damage (Hero_TakeDamage) void(u32,f32): Takes a hit's points from a hero's health (hero_take_damage, f32 at +0x2E20): the amount times the difficulty's factor, rounded, at least 1, and never below 0; nothing for a hero of another machine. The hero's hit reaction, his burns and falls call it. Up Your Arsenal's rac3.player.take_damage.
type Hero_TakeDamageFn = (hero: number, amount: number) -> ()
-- rac4.player.heal (Hero_Heal) void(u32,f32): Adds health to a hero, up to his most (hero_heal, f32 at +0x2E20 and +0x2F24), and shows his health bar. Health pickups and the crates' nanotech call it.
type Hero_HealFn = (hero: number, amount: number) -> ()
-- rac4.player.handle_hit (Hero_HandleHit) i32(u32,i32): Reads the hit waiting on a hero's moby (hero_handle_hit): his damage (Hero_TakeDamage), the push and the reaction state, and the end of the bolt multiplier. A replacement that does not call the original leaves him untouched by hits.
type Hero_HandleHitFn = (hero: number, mode: number) -> number
-- rac4.player.respawn (Hero_Respawn) void(u32): Brings a hero back after his death (hero_respawn): full health, a place to stand, his item in hand and the camera behind him.
type Hero_RespawnFn = (hero: number) -> ()
-- rac4.player.update (Hero_Update) void(u32): A hero's whole update each tick (hero_update): his state's own routine, his turn and matrix, what he holds and his timers. It runs once for each hero of the level, two in split-screen co-op: filter on hero. Going Commando's rac2.player.update.
type Hero_UpdateFn = (hero: number) -> ()
-- rac4.player.approach_speed (Hero_ApproachSpeed) void(u32,f32,f32): Eases a hero's speed (+0x1784) toward the speed he wants (+0x1780) each tick, by up when speeding up and by down when slowing (hero_approach_speed). Rac1's and rac2's player.approach_speed.
type Hero_ApproachSpeedFn = (hero: number, up: number, down: number) -> ()
-- rac4.player.turn_to_heading (Hero_TurnToHeading) void(u32,i32,f32,f32,f32): Eases a hero's facing toward the way he moves (hero_turn_to_heading). Rac1's player.turn_to_heading.
type Hero_TurnToHeadingFn = (hero: number, mode: number, accel: number, damping: number, limit: number) -> ()
-- rac4.player.init_inventory (Hero_InitInventory) void(u32): Gives a hero his inventory record as a level starts, and in a new game his first weapons (hero_init_inventory): 2, 3, 12, 14 and 1 through Item_Give, 7 too in split-screen co-op, and one alpha mod.
type Hero_InitInventoryFn = (hero: number) -> ()
-- rac4.item.give (Item_Give) void(i32,i32,i32,i32,i32): Gives weapon or gadget item at level (weapon_give): nothing when it is owned already; its first alpha mod, and a full load of ammo for a gun that has none (any gun with refill). inventory is the game address of the player's record (hero +0x26E4). Purchases, pickups and a new game go through it.
type Item_GiveFn = (inventory: number, item: number, level: number, refill: number, new_mod: number) -> ()
-- rac4.item.remove (Item_Remove) void(i32,i32): Takes weapon item away (weapon_remove): its ammo and experience to 0 and its level to -1. inventory is the game address of the player's record (hero +0x26E4).
type Item_RemoveFn = (inventory: number, item: number) -> ()
-- rac4.weapon.level_up (Weapon_LevelUp) void(i32,i32,u32,i32,i32,i32): Steps weapon item to its next level (weapon_level_up): the level and its experience, an alpha mod below level 10, the ammo at least about a third, and the message (screen: the upgrade screen instead). moby is the weapon in his hand, or 0. The vendor's upgrades call it too. A replacement that does not call the original blocks the step.
type Weapon_LevelUpFn = (inventory: number, item: number, moby: number, effect: number, player: number, screen: number) -> ()
-- rac4.weapon.add_experience (Weapon_AddExperience) i32(u32,i32,i32): Adds experience to weapon item (weapon_add_experience) and returns 1 when it is enough for the next level: the caller then calls Weapon_LevelUp. Nothing for one not owned, one without ammo, or one at level 10 or 99.
type Weapon_AddExperienceFn = (inventory: number, item: number, amount: number) -> number
-- rac4.weapon.level_experience (Weapon_LevelExperience) i32(i32,i32): The experience weapon item needs to leave level (weapon_get_level_experience, levels from 0). A replacement can make weapons level faster or slower; the weapon's bar reads it too.
type Weapon_LevelExperienceFn = (item: number, level: number) -> number
-- rac4.weapon.add_ammo (Weapon_AddAmmo) i32(i32,i32,i32): Adds rounds to weapon item's ammo, up to its max ammo (weapon_add_ammo); a negative amount takes them, which is how Weapon_TakeAmmo does it. Pickups and the vendor call it.
type Weapon_AddAmmoFn = (inventory: number, item: number, amount: number) -> number
-- rac4.weapon.take_ammo (Weapon_TakeAmmo) void(u32,i32,i32): Takes rounds of weapon item's ammo as it fires (weapon_remove_ammo). A replacement that does not call the original gives endless ammo. Rac1's and rac3's take_ammo, with the inventory first.
type Weapon_TakeAmmoFn = (inventory: number, item: number, amount: number) -> ()
-- rac4.weapon.max_ammo (Weapon_MaxAmmo) i16(i32,i32): Weapon item's max ammo (weapon_get_max_ammo): its record's (+0x42, +0x44 online) and the ammo mods' share. Pickups, the vendor, the HUD and the weapon select all ask it.
type Weapon_MaxAmmoFn = (inventory: number, item: number) -> number
-- rac4.weapon_mod.give_alpha (WeaponMod_GiveAlpha) void(u32,i32,i32,i32): Adds one alpha mod of kind mod (1 to 8) to the spares (alpha_mod_add), fits it to weapon item when that is 2 or more, and shows its message for player popup (-1: none).
type WeaponMod_GiveAlphaFn = (inventory: number, mod: number, popup: number, item: number) -> ()
-- rac4.weapon_mod.fit_alpha (WeaponMod_FitAlpha) i32(i32,i32,i32): Fits a spare alpha mod to weapon item's first free slot (alpha_mod_install), one slot a level up to 10: 1 done, 0 no spare or no slot.
type WeaponMod_FitAlphaFn = (inventory: number, item: number, mod: number) -> number
-- rac4.weapon_mod.unlock_omega (WeaponMod_UnlockOmega) void(u32,i32,i32,i32): Unlocks omega mod mod (1 to 8) for every weapon that takes it (omega_mod_unlock) and fits it to weapon item when that is 2 or more.
type WeaponMod_UnlockOmegaFn = (inventory: number, mod: number, popup: number, item: number) -> ()
-- rac4.weapon_mod.fit_omega (WeaponMod_FitOmega) i32(u32,i32,i32): Fits omega mod mod to weapon item in place of the one it has (omega_mod_equip; 0 takes it off): 1 done, 0 not unlocked.
type WeaponMod_FitOmegaFn = (inventory: number, item: number, mod: number) -> number
-- rac4.vendor.build_list (Vendor_BuildList) i32(u32,i32,i32,i32): Fills the vendor's rows (0x24 bytes each: kind, id, price and texts) at rows, at most max, and returns how many: ammo, weapons, mods and armour, or the vehicles' parts, or the skins. The vendor calls it as it opens and after a purchase.
type Vendor_BuildListFn = (rows: number, max: number, vehicles: number, missions: number) -> number
-- rac4.vendor.buy (Vendor_Buy) i32(u32,i32,i32): Buys the vendor's row (vendor_buy_item): checks and takes the price (row +8; kind 12, a skin, takes points; the others bolts) and gives what it sells (kind at row +0, number at +4): 1 ammo, 2 a weapon, 3 a level, 4 an alpha mod, 5 an omega mod. 1 bought, 0 not enough.
type Vendor_BuyFn = (row: number, player: number, variant: number) -> number
-- rac4.moby.record_death (Moby_RecordDeath) void(u32): Pays for a destroyed enemy or object (moby_destroy_reward): experience for the hero (0x00171B48) and the weapon that did it, bolts times the bolt multiplier (Bolt_SpawnPickups) and the count of its class. The campaign's only. Rac2's and rac3's moby.record_death.
type Moby_RecordDeathFn = (moby: number) -> ()
-- rac4.combat.post_hit (Moby_PostHit) void(u32,u32): Queues a damage record (a game address: +0x10 the attacker, +0x14 its flags, +0x1C the damage, f32) for moby victim in the hit ring (moby_damage_queue; 0x002397C0, 64 entries of 0x40 bytes). A moby keeps one waiting, which a stronger hit replaces. Rac2's and rac3's combat.post_hit; hits given as a place and a push do not come here.
type Moby_PostHitFn = (victim: number, record: number) -> ()
-- rac4.combat.resolve_hit (Moby_ResolveHit) void(u32,u32,u32,u32,u32,u32): Works out what the hit waiting on a moby does to it (moby_resolve_hit): writes the damage (f32) at damage, a teammate's at friendly, its push and its reaction. Enemies, vehicles and squad bots all call it, so a replacement can call the original and then change the f32 at damage.
type Moby_ResolveHitFn = (moby: number, damage: number, friendly: number, push: number, reaction: number, hit: number) -> ()
-- rac4.bolt.spawn_pickups (Bolt_SpawnPickups) i32(u32,i32,i32): Throws a burst of bolts out of moby (bolt_drops_spawn): amount split into at most count pieces of the biggest sizes that fit. Returns what is left over, which the next burst gets. Enemies and crates call it; a replacement can change amount.
type Bolt_SpawnPickupsFn = (moby: number, amount: number, count: number) -> number
-- rac4.bolt.collect (Bolt_Collect) void(u32): Collects a bolt: its value added to the player's bolts (0x00171B40) and to the bolt counter. A replacement can add more with openrac_api.bolts. Rac2's and rac3's bolt.collect.
type Bolt_CollectFn = (moby: number) -> ()
-- rac4.bolt.raise_multiplier (Bolt_RaiseMultiplier) void(): Counts a kill toward the next step of challenge mode's bolt multiplier (bolt_multiplier_advance; the step at 0x00171B5E, at most 19). Nothing outside challenge mode.
type Bolt_RaiseMultiplierFn = () -> ()
-- rac4.mission.start (Mission_Start) void(i32): Starts mission number mission of the level, from 0 (challenge_start; sdk/catalogue/rac4/missions.tsv): it becomes the current one (0x0021F198) and the level's own start runs.
type Mission_StartFn = (mission: number) -> ()
-- rac4.mission.is_available (Mission_IsAvailable) i32(u32): Whether a mission's requirement (a game address) is met (challenge_is_available): the medals, the rank, the Dread Points and the mission before it. A replacement returning 1 opens every mission.
type Mission_IsAvailableFn = (requirement: number) -> number
-- rac4.mission.bolt_reward (Mission_BoltReward) i32(i32,i32): The bolts a mission pays (challenge_bolt_reward): half as much each time it was done before, none after the third, more in challenge mode. The mission list shows it.
type Mission_BoltRewardFn = (level: number, mission: number) -> number
-- rac4.mission.points_reward (Mission_PointsReward) i32(i32,i32): The Dread Points a mission pays (challenge_experience_reward), half as much each time it was done before.
type Mission_PointsRewardFn = (level: number, mission: number) -> number
-- rac4.skill_point.complete (SkillPoint_Complete) void(i32,i32): Earns a skill point of level, once (challenge_complete; key: sdk/catalogue/rac4/skill_points.tsv): its bolts, the level's when all 15 are earned, and the message. A replacement that does not call the original earns none.
type SkillPoint_CompleteFn = (level: number, key: number) -> ()
-- rac4.mission.complete (Mission_Complete) void(): The current mission won (mission_complete), as its end page opens: counts the win, pays its Dread Points and bolts, opens what it unlocks and saves. rac4.mission.start is where a mission begins.
type Mission_CompleteFn = () -> ()
-- rac4.level.load (Level_Load) i32(): The way to the next level (level_change_begin): picks the change for the level asked for (0x002212E0) and starts reading its files. Rac2's and rac3's level.load.
type Level_LoadFn = () -> number
-- rac4.level.request (Level_Request) void(i32,i32,i32): Asks for a level (level_change_request; -1: back to the title screen): the request is carried out at the end of the frame. The star map, the missions' ends and openrac_api.play_travel come here.
type Level_RequestFn = (level: number, prepare: number, param: number) -> ()
-- rac4.level.restore_checkpoint (Level_RestoreCheckpoint) void(): Puts the players, the fog and the level's part back as the last checkpoint kept them (checkpoint_restore_level), or clears it when there is none.
type Level_RestoreCheckpointFn = () -> ()
-- rac4.squad.update_bot (Squad_UpdateBot) void(i32): A combat bot's whole update each tick (squad_bot_update): his order, then his state. It runs for Merc and for Green.
type Squad_UpdateBotFn = (moby: number) -> ()
-- rac4.squad.run_order (Squad_RunOrder) void(u32): Runs a combat bot's current order (squad_bot_run_order, a byte at moby +0x69): his stance, his target and when he shoots.
type Squad_RunOrderFn = (moby: number) -> ()
-- rac4.squad.revive (Squad_Revive) void(u32): Brings a combat bot back on his feet (squad_bot_revive): his health to its most.
type Squad_ReviveFn = (moby: number) -> ()
-- rac4.vehicle.enter_driver (Vehicle_EnterDriver) void(u32,u32): A hero takes a vehicle's wheel: vehicle +0x2B8 is the driver, hero +0x2EF4 the vehicle; his state becomes 0x31.
type Vehicle_EnterDriverFn = (vehicle: number, hero: number) -> ()
-- rac4.vehicle.enter_passenger (Vehicle_EnterPassenger) void(u32,u32): A hero takes a vehicle's second seat (vehicle_enter_passenger, +0x2BC): the gunner's.
type Vehicle_EnterPassengerFn = (vehicle: number, hero: number) -> ()
-- rac4.vehicle.exit_driver (Vehicle_ExitDriver) void(u32,u32,i32,i32): The driver leaves a vehicle (vehicle_exit_driver); hero may be 0.
type Vehicle_ExitDriverFn = (vehicle: number, hero: number, keep: number, swap: number) -> ()
-- rac4.vehicle.update_damage (Vehicle_UpdateDamage) void(u32): Applies the hit waiting on a vehicle to its health and wrecks it at 0 (vehicle_update_damage). A replacement that does not call the original keeps vehicles whole.
type Vehicle_UpdateDamageFn = (vehicle: number) -> ()
-- rac4.hud.quick_select.init (Hud_QuickSelect_Init) void(): Builds the quick select (quick_select_build_ui) for the player whose screen it is: the weapon wheel's icons, name and ammo.
type Hud_QuickSelect_InitFn = () -> ()
-- rac4.hud.quick_select.update (Hud_QuickSelect_Update) void(): The quick select's wheel each tick (quick_select_wheel_update): the stick picks a slot, which becomes the weapon to hold. The slots are at 0x00308108, 0xB8 bytes a player.
type Hud_QuickSelect_UpdateFn = () -> ()
-- rac4.camera.follow.read_stick (FollowCamera_ReadStick) void(u32,u32,u32): The follow camera's read of the look stick each tick (camera_read_look_stick): the game addresses of the floats it then turns and tilts by. Going Commando's rac2.camera.follow.read_stick.
type FollowCamera_ReadStickFn = (camera: number, turn: number, tilt: number) -> ()
-- rac4.text.by_id (Text_ById) u32(i32): Finds the game's text of an id (text_get): the game address of its string in the language played, which every label, name and message asks. Going Commando's rac2.text.by_id.
type Text_ByIdFn = (id: number) -> number
-- rac4.save.serialize (Save_Serialize) void(u32): Writes the game's progress into the save at output (save_pack_game_data): the common part, then the 15 levels'. A mod that stands something of its own in for an item puts it back before calling the original.
type Save_SerializeFn = (output: number) -> ()

declare openrac: {
    game: string,
    version: "ntsc",
    platform: string,
    api: string,
    log: (...any) -> (),
    warn: (...any) -> (),
    setting: (key: string) -> any,
    hook: (name: HookPoint, fn: (original: (...number) -> ...number, ...number) -> ...number) -> (),
    before: (name: HookPoint, fn: (...number) -> ()) -> (),
    after: (name: HookPoint, fn: (...number) -> ()) -> (),
    on_frame: (fn: () -> ()) -> (),
    on_pad: (fn: (port: number, report: buffer) -> ()) -> (),
    read: (kind: MemoryType, address: number) -> number,
    write: (kind: MemoryType, address: number, value: number) -> (),
    fields: Fields,
    -- interface 1.2: the keyboard and mouse; a bind is a name of openrac/keys.h ("KeyW", "MouseLeft", "WheelUp")
    key: (bind: string) -> boolean,
    pressed: (bind: string) -> boolean,
    mouse: () -> (number, number, number, number),
    window: () -> (boolean, boolean, boolean),
    -- interface 1.3: the cursor over the game's picture, 0..1 each way (x * 512, y * 416 the game's 2D pixel), and whether it is over it
    pointer: () -> (number, number, boolean),
    take_input: (...("keyboard" | "mouse")) -> (),
    capture_mouse: (capture: boolean) -> (),
    -- interface 1.13: the on-screen pad's action buttons (MODS.md, "Touch controls")
    touch_define: (json: string) -> boolean,
    touch_icon: (name: string, svg: string) -> boolean,
    touch_push: (context: string?) -> (),
    touch_hint: (hint: string, on: boolean) -> (),
    -- interface 1.15: the mod's own settings set (for the run and in the launcher's list), and its changes heard
    set_setting: (key: string, value: any) -> boolean,
    on_settings: (fn: () -> ()) -> (),
    -- interface 1.31: a pad button's label (an OPENRAC_PAD_* bit: 0x8000 Square) for the device in use, and its kind
    button_label: (button: number) -> (string?, ("playstation" | "letters" | "keys")?),
    -- interface 1.37: the pads' motors as the game's vibration drives them (small on or off, large 0 to 255)
    set_motors: (port: number, small_motor: boolean, large_motor: number) -> boolean,
    -- interface 1.37: an option of the port's menu greyed out or made usable, by its name (menu-options.md)
    menu_option_set: (option: string, state: "on" | "off" | "default") -> boolean,
    -- interface 1.42: the version of another mod when it is loaded, else nil
    mod_loaded: (id: string) -> string?,
}
