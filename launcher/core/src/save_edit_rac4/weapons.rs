// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

//! Chunk 7008 (0x001D3F90). func_00527050 gives both campaign players the same inventory.
//! func_0054A8B0 starts 32 item records at +0xA30 with level -1. Only the ten guns are editable.

use super::{half, rows, word};
use serde::{Deserialize, Serialize};

/// func_00547D58, func_00547DC8 and func_00548040 read or write +0, +2 and +4.
/// Level 0 on the page means absent, level 1 means the first version (stored 0).
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4Weapon {
    pub id: usize,
    pub level: u8,
    pub ammo: u16,
    pub alpha: [u8; 10],
    pub omega: u8,
}

/// func_00549D20 and func_00549DC0 give spare alpha mods and unlock omega mods 1 to 8.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4Inventory {
    pub weapons: Vec<Rac4Weapon>,
    pub spares: [u8; 8],
    pub unlocked: [bool; 8],
}

/// The game's item and mod tables, with the XP of the current weapon.
#[derive(Debug, Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4WeaponInfo {
    pub name: String,
    pub xp: u32,
    pub base_ammo: u16,
    pub ammo_per_mod: u16,
    pub alpha: Vec<u8>,
    pub omega: Vec<u8>,
    pub rewards: [u8; 10],
}

/// func_00547BB0 indexes 0x003DDE48, func_00548D68 reads 0x003DE2A8 + 32 * index.
/// XP goals are +4. func_005480A8 uses the coefficient and step at 0x003DE168 + 16 * item
/// beyond V10. func_00547E30 takes the ammo increment from 0x003DDAD8. func_0054A268
/// gives one alpha mod per level through V10 from 0x003DDB28.
struct Gun {
    id: usize,
    ammo: u16,
    goals: [u32; 9],
    coefficient: f32,
    step: u32,
    rewards: [u8; 10],
}

const fn gun(id: usize, ammo: u16, goals: [u32; 9], coefficient: f32, step: u32, rewards: [u8; 10]) -> Gun {
    Gun { id, ammo, goals, coefficient, step, rewards }
}

const VIPERS: [u32; 9] = [200, 500, 900, 1500, 2300, 3300, 4600, 6200, 8200];
#[rustfmt::skip]
const GUNS: &[Gun] = &[
    gun(2, 20, VIPERS, 2.5, 333, [3,1,1,1,2,2,3,2,2,7]),
    gun(3, 5, VIPERS, 2.5, 333, [2,4,1,1,2,4,1,2,1,7]),
    gun(4, 2, [300,900,1900,3400,5400,7900,10900,14400,18400], 2.5, 333, [3,5,2,1,2,3,1,1,5,2]),
    gun(5, 2, [100,300,700,1300,2200,3400,5000,7000,9500], 1.25, 166, [1,2,1,2,1,2,1,2,1,6]),
    gun(6, 2, [100,250,500,900,1450,2150,3150,4650,6650], 1.25, 166, [5,4,2,1,5,2,4,1,2,8]),
    gun(7, 2, [150,400,800,1350,2050,2950,4050,5350,6850], 1.25, 166, [3,4,5,2,4,5,1,3,1,6]),
    gun(8, 2, [50,110,190,290,410,550,720,920,1170], 0.09, 12, [2,1,2,1,2,1,2,1,2,1]),
    gun(9, 2, [150,450,950,1650,2550,3750,5250,7050,9150], 2.5, 333, [2,1,2,1,2,1,2,1,2,1]),
    gun(10, 1, [200,800,1800,3200,5000,7200,10000,13000,16800], 0.625, 83, [2;10]),
    gun(15, 5, [300,800,1500,2400,3600,5100,6900,9000,11500], 2.5, 333, [5,4,2,1,4,2,1,1,5,8]),
];

impl Gun {
    fn at(&self) -> usize {
        0xa30 + self.id * 0x44
    }

    /// func_00547C90 sets XP to the previous level's goal when changing levels.
    fn xp(&self, level: u8) -> u32 {
        match level {
            0 | 1 => 0,
            2..=10 => self.goals[level as usize - 2],
            _ => {
                let extra = u32::from(level - 10);
                let triangle = extra * (extra + 1) / 2;
                self.goals[8] + self.step * extra + (self.coefficient * triangle as f32) as u32
            }
        }
    }
}

/// Use the project's item names, campaign ammo and mod compatibility lists (func_00548D28,
/// func_00549AE8, func_00549B00). Each mod list contains the item numbers it accepts.
pub(super) fn descriptions(data: &[u8]) -> Vec<Rac4WeaponInfo> {
    let items = include_str!("../../../../sdk/catalogue/rac4/weapons.tsv");
    let mods = include_str!("../../../../sdk/catalogue/rac4/mods.tsv");
    GUNS.iter()
        .map(|gun| {
            let id = gun.id.to_string();
            let item = rows(items).find(|row| row[0] == id).unwrap();
            let fits = |kind: &str| {
                rows(mods)
                    .filter(|m| m[0] == kind && m[3].split(',').any(|i| i == id))
                    .map(|m| m[1].parse().unwrap())
                    .collect()
            };
            Rac4WeaponInfo {
                name: item[1].into(),
                xp: word(data, gun.at() + 4),
                base_ammo: item[4].parse().unwrap(),
                ammo_per_mod: gun.ammo,
                alpha: fits("alpha"),
                omega: fits("omega"),
                rewards: gun.rewards,
            }
        })
        .collect()
}

/// func_00547E30 counts all ten slots for ammo mods (kind 2, func_0054A788).
fn capacity(weapon: &Rac4Weapon, info: &Rac4WeaponInfo) -> u16 {
    info.base_ammo + weapon.alpha.iter().filter(|&&m| m == 2).count() as u16 * info.ammo_per_mod
}

impl Rac4Inventory {
    /// func_00549BB8 indexes the spare bytes at +0x21. func_00549BD8 tests the low eight bits
    /// at +0x2A with 0x003DDAB0[1..=8]. Only the low byte of that halfword belongs to these mods.
    pub(super) fn read(data: &[u8]) -> Self {
        let weapons = GUNS
            .iter()
            .map(|g| {
                let at = g.at();
                Rac4Weapon {
                    id: g.id,
                    level: half(data, at).wrapping_add(1) as u8,
                    ammo: half(data, at + 2),
                    alpha: std::array::from_fn(|k| data[at + 20 + k * 4]),
                    omega: data[at + 12],
                }
            })
            .collect();
        Self {
            weapons,
            spares: data[0x21..0x29].try_into().unwrap(),
            unlocked: std::array::from_fn(|k| data[0x2a] & (1 << k) != 0),
        }
    }

    /// func_00547C10 caps a campaign gun at V10 and Challenge Mode at V99. func_0054A290
    /// fits up to one alpha per level. func_0054A370 needs the omega unlocked.
    pub(super) fn write(&self, data: &mut [u8], challenge: bool) -> Result<(), String> {
        let old = Self::read(data);
        if self.weapons.len() != GUNS.len() {
            return Err("the weapon list is incomplete".into());
        }
        let info = descriptions(data);
        for (i, gun) in GUNS.iter().enumerate() {
            let w = &self.weapons[i];
            let was = &old.weapons[i];
            let desc = &info[i];
            if w.id != gun.id || w.level < was.level || w.level > if challenge { 99 } else { 10 } {
                return Err(format!("invalid level for {}", desc.name));
            }
            if w == was && self.unlocked == old.unlocked {
                continue;
            }
            if w.level == 0 && w != was {
                return Err(format!("get {} first", desc.name));
            }
            if w.omega != 0 && (!desc.omega.contains(&w.omega) || !self.unlocked[w.omega as usize - 1]) {
                return Err(format!("choose an unlocked Omega Mod for {}", desc.name));
            }
            for (k, &m) in w.alpha.iter().enumerate() {
                if m != 0 && (k >= w.level as usize || !desc.alpha.contains(&m)) {
                    return Err(format!("that Alpha Mod does not fit {}", desc.name));
                }
            }
            if w.ammo > capacity(w, desc) && (w.ammo != was.ammo || w.alpha != was.alpha) {
                return Err(format!("{} holds at most {} rounds", desc.name, capacity(w, desc)));
            }
            let at = gun.at();
            if w.level != was.level {
                data[at..at + 2].copy_from_slice(&u16::from(w.level - 1).to_le_bytes());
                data[at + 4..at + 8].copy_from_slice(&gun.xp(w.level).to_le_bytes());
            }
            data[at + 2..at + 4].copy_from_slice(&w.ammo.to_le_bytes());
            data[at + 12] = w.omega;
            for (k, &m) in w.alpha.iter().enumerate() {
                data[at + 20 + k * 4] = m;
            }
        }
        data[0x21..0x29].copy_from_slice(&self.spares);
        data[0x2a] = self.unlocked.iter().enumerate().fold(0, |bits, (k, &on)| bits | ((on as u8) << k));
        Ok(())
    }
}

/// Check the signed halfword before narrowing it and the mod IDs before indexing their tables.
pub(super) fn check_levels(data: &[u8], challenge: bool) -> Result<(), String> {
    for g in GUNS {
        let level = half(data, g.at()) as i16;
        if !(-1..=if challenge { 98 } else { 9 }).contains(&level) {
            return Err("unknown weapon level".into());
        }
        if data[g.at() + 12] > 8 || (0..10).any(|k| data[g.at() + 20 + k * 4] > 8) {
            return Err("unknown weapon mod".into());
        }
    }
    Ok(())
}
