// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

//! Deadlocked and Gladiator campaign saves. See launcher/docs/RAC4_SAVE_FORMAT.md.
//! func_00468A78 packs one global and 15 level sections with func_00468C78. func_00466310
//! loads them through func_00468E58. func_00468B40 sums the aligned sizes, func_00468C38
//! checks the nonzero CRC from func_00468BE0 / func_00468B78. No padding is expendable.
//! The disc, resume level, co-op mode and Challenge Mode pass count are never changed.

#[cfg(test)]
mod tests;
mod weapons;

use crate::save_sections::{Layout, Section, Slot};
use crate::{save_edit, save_transfer, saves};
use serde::{Deserialize, Serialize};
use std::path::Path;
pub use weapons::{Rac4Inventory, Rac4Weapon, Rac4WeaponInfo};

/// NTSC-U 0x003D80F0 and PAL 0x003D8130, in file order. Only chunk 16 differs.
#[rustfmt::skip]
const fn global(size: usize) -> [(i32,usize);29] {
    [(0,4),(39,60),(3,4),(4,8),(1003,4),(7016,4),(5,12),(7,14),(37,14),(8,60),
     (7008,4784),(16,size),(17,192),(18,240),(38,196),(7015,40),(43,256),(1005,4),
     (1010,4200),(1011,4),(7010,20),(7011,17),(7012,4),(7013,9),(7014,40),
     (7017,1344),(7018,8),(7019,240),(7020,48)]
}

/// The level tables at 0x003D82D0 and 0x003D8310 have just chunk 7009.
fn layout(serial: &str) -> Option<Layout<'static>> {
    const US: [(i32, usize); 29] = global(25044);
    const PAL: [(i32, usize); 29] = global(25056);
    let global = match serial {
        "SCUS_974.65" => &US,
        "SCES_532.85" => &PAL,
        _ => return None,
    };
    Some(Layout { global, level: &[(7009, 0x304)], count: 15 })
}

pub fn edits_serial(serial: &str) -> bool {
    layout(serial).is_some()
}

fn half(data: &[u8], at: usize) -> u16 {
    u16::from_le_bytes(data[at..at + 2].try_into().unwrap())
}
fn word(data: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(data[at..at + 4].try_into().unwrap())
}

/// The checked-in catalogue is shared with the project's mod bindings. Only its rows supply
/// indices into a save. Nothing from the page supplies an offset.
fn rows(text: &str) -> impl Iterator<Item = Vec<&str>> {
    text.lines().filter(|s| !s.starts_with('#') && !s.is_empty()).map(|s| s.split('\t').collect())
}

#[derive(Debug, Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4PlanetInfo {
    pub id: usize,
    pub name: String,
    pub missions: Vec<Rac4MissionInfo>,
    pub skills: Vec<String>,
}

#[derive(Debug, Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4MissionInfo {
    pub number: usize,
    pub name: String,
}

/// func_0054AB08 adds the planet's first mission to a local number. func_0054A998 gives the
/// record (+0x18 unused). func_0054AB40 looks up skill keys, 30 apart per planet. The last
/// planet has only ten keys. Never offer unused missions, cut planets or holes in either list.
fn planets() -> Vec<Rac4PlanetInfo> {
    let missions = include_str!("../../../sdk/catalogue/rac4/missions.tsv");
    let skills = include_str!("../../../sdk/catalogue/rac4/skill_points.tsv");
    saves::RAC4_PLANETS
        .iter()
        .map(|&(id, name)| {
            let level = id.to_string();
            let missions = rows(missions)
                .filter(|r| r[1] == level && r[9] == "0")
                .map(|r| Rac4MissionInfo { number: r[2].parse().unwrap(), name: r[3].into() })
                .collect();
            let mut names = Vec::new();
            for row in rows(skills).filter(|r| r[1] == level) {
                assert_eq!(row[0].parse::<usize>().unwrap(), (id as usize - 1) * 30 + names.len());
                names.push(row[2].into());
            }
            Rac4PlanetInfo { id: id as usize, name: name.into(), missions, skills: names }
        })
        .collect()
}

/// The XP needed for each max nanotech value from 10 up. func_L00_006D1C68 starts at 9,
/// applies the zero row then 39 increments in triples from 0x004C4818, then two linear
/// series. func_L00_005C88C0 is func_0045CB50 (config/us/functions.tsv). At the cap the
/// loop adds one last point. func_L00_006D1EF8 sets progress +0x10 and hero +0x2F24.
fn thresholds(challenge: bool) -> Vec<u32> {
    let mut xp = vec![0];
    let mut total = 0;
    for i in 1..if challenge { 990 } else { 90 } {
        total += match i {
            1..=39 => [200, 250, 313, 391, 488, 610, 763, 954, 1192, 1490, 1863, 2328, 2910][(i - 1) / 3],
            40..=89 => 3000 + (i as u32 - 40) * 40,
            _ => 5000 + (i as u32 - 90) * 100,
        };
        xp.push(total);
    }
    xp
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4Planet {
    pub id: usize,
    pub wins: Vec<u8>,
    pub best: Vec<u8>,
    pub skills: Vec<bool>,
}

/// The audio and video menu, func_004BA958, lists these in the order of the callbacks
/// at 0x003D9528. func_004BA050, 004BA0D0, 004BA338 and 004BA490 toggle the four options.
/// func_004BA148, 004BA240 and 004BA508 clamp music, effects and dialogue to 0..1024.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4Options {
    pub stereo: bool,
    pub subtitles: bool,
    pub widescreen: bool,
    pub help_text: bool,
    pub volumes: [u32; 3],
}

impl Rac4Options {
    fn read(b: &[u8]) -> Self {
        Self {
            stereo: word(b, 8) != 0,
            subtitles: b[6] != 0,
            widescreen: b[0xb3] != 0,
            help_text: b[5] != 0,
            volumes: std::array::from_fn(|i| word(b, 12 + i * 4)),
        }
    }

    fn write(&self, b: &mut [u8]) -> Result<(), String> {
        if self.volumes.iter().any(|&v| v > 1024) {
            return Err("volume is out of range".into());
        }
        b[8..12].copy_from_slice(&(self.stereo as u32).to_le_bytes());
        b[6] = self.subtitles as u8;
        b[0xb3] = self.widescreen as u8;
        b[5] = self.help_text as u8;
        for (i, v) in self.volumes.iter().enumerate() {
            b[12 + i * 4..16 + i * 4].copy_from_slice(&v.to_le_bytes());
        }
        Ok(())
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4SaveFields {
    pub bolts: u32,
    pub xp: u32,
    pub dread_points: u32,
    pub medals: [u8; 5],
    pub skins: [bool; 15],
    pub wearing: [u16; 2],
    pub inventory: Rac4Inventory,
    pub planets: Vec<Rac4Planet>,
    pub options: Rac4Options,
}

#[derive(Debug, Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4SaveView {
    pub serial: String,
    pub slot: usize,
    pub fingerprint: String,
    pub planet_name: Option<String>,
    pub saved_at: Option<String>,
    pub play_seconds: u32,
    pub coop: bool,
    pub challenge: u8,
    pub nanotech: u16,
    pub thresholds: Vec<u32>,
    pub max_bolts: u32,
    pub weapons: Vec<Rac4WeaponInfo>,
    pub planets: Vec<Rac4PlanetInfo>,
    pub fields: Rac4SaveFields,
}

#[derive(Debug, Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub struct Rac4WriteResult {
    pub backup: saves::SaveBackupInfo,
    pub view: Rac4SaveView,
}

/// func_L00_00676090 clamps the bolt counter on screen.
const MAX_BOLTS: u32 = 99_999_999;

struct SaveFile {
    layout: Layout<'static>,
    global: Section,
    levels: Vec<Section>,
}

impl SaveFile {
    fn parse(serial: &str, bytes: &[u8]) -> Result<Self, String> {
        let layout = layout(serial).ok_or("unknown Deadlocked disc")?;
        let (global, levels) = layout.decode(bytes)?;
        let level = word(global.get(0), 0);
        if saves::rac4_planet(level).is_none() {
            return Err("this slot is empty or has an unknown planet".into());
        }
        let options = global.get(38);
        if word(options, 8) > 1
            || [5, 6, 0xb3].iter().any(|&i| options[i] > 1)
            || Rac4Options::read(options).volumes.iter().any(|&v| v > 1024)
        {
            return Err("unrecognized game options".into());
        }
        let inventory = global.get(7008);
        if inventory[0] != 1 {
            return Err("this save has no campaign inventory".into());
        }
        let file = Self { layout, global, levels };
        weapons::check_levels(file.global.get(7008), file.challenge() != 0)?;
        Ok(file)
    }

    fn to_bytes(&self) -> Vec<u8> {
        // A zero CRC fails the subsequent parse. Do not change padding to force a different CRC.
        self.layout.encode(&self.global, &self.levels, Section::encode_raw)
    }

    /// func_L15_004EC300 increments +0x26 and resets campaign state. Switching modes
    /// cannot be done by toggling the pass count.
    fn challenge(&self) -> u8 {
        self.global.get(39)[0x26]
    }

    /// func_L01_0046AE78 adds bolts at +0, func_004729D8 adds XP at +8, and
    /// func_L01_00585828 awards Dread Points at +0xC and medals at +0x21..25.
    /// func_004E7000 (kind 12) unlocks skin 1..15 in +0x18 and equips +0x12 or +0x34.
    fn fields(&self, info: &[Rac4PlanetInfo]) -> Rac4SaveFields {
        let p = self.global.get(39);
        let skills = self.global.get(8);
        let planets = info
            .iter()
            .map(|planet| {
                let data = self.levels[planet.id - 1].get(7009);
                let bits = word(skills, (planet.id - 1) * 4);
                Rac4Planet {
                    id: planet.id,
                    wins: planet.missions.iter().map(|m| data[12 * m.number + 9]).collect(),
                    best: planet.missions.iter().map(|m| data[12 * m.number + 10]).collect(),
                    skills: (0..planet.skills.len()).map(|k| bits & (1 << k) != 0).collect(),
                }
            })
            .collect();
        Rac4SaveFields {
            bolts: word(p, 0),
            xp: word(p, 8),
            dread_points: word(p, 12),
            medals: p[0x21..0x26].try_into().unwrap(),
            skins: std::array::from_fn(|i| word(p, 0x18) & (2 << i) != 0),
            wearing: [half(p, 0x12), half(p, 0x34)],
            inventory: Rac4Inventory::read(self.global.get(7008)),
            planets,
            options: Rac4Options::read(self.global.get(38)),
        }
    }

    /// func_L01_00584568 saturates wins at 255 and records the best difficulty plus one.
    /// func_L15_004EC300 keeps bests even with zero wins. Never take away skin points from
    /// completed missions (func_004FC518). func_L01_0064FAF0 sets the planet's skill bits.
    fn write_planets(&mut self, info: &[Rac4PlanetInfo], want: &[Rac4Planet]) -> Result<(), String> {
        if want.len() != info.len() {
            return Err("the planet list is incomplete".into());
        }
        for (planet, edit) in info.iter().zip(want) {
            if edit.id != planet.id
                || edit.skills.len() != planet.skills.len()
                || edit.wins.len() != planet.missions.len()
                || edit.best.len() != planet.missions.len()
            {
                return Err(format!("check the missions and skill points on {}", planet.name));
            }
            let data = self.levels[planet.id - 1].get_mut(7009);
            for (i, m) in planet.missions.iter().enumerate() {
                let at = m.number * 12 + 9;
                if edit.best[i] != data[at + 1]
                    && (edit.best[i] < data[at + 1] || edit.best[i] > 5 || edit.wins[i] == 0)
                {
                    return Err(format!("check the difficulty for {}", m.name));
                }
                data[at] = edit.wins[i];
                data[at + 1] = edit.best[i];
            }
            let at = (planet.id - 1) * 4;
            let skills = self.global.get_mut(8);
            let mut bits = word(skills, at);
            for (k, &on) in edit.skills.iter().enumerate() {
                bits = (bits & !(1 << k)) | ((on as u32) << k);
            }
            skills[at..at + 4].copy_from_slice(&bits.to_le_bytes());
        }
        Ok(())
    }

    fn apply(&mut self, want: &Rac4SaveFields) -> Result<(), String> {
        let info = planets();
        let old = self.fields(&info);
        let challenge = self.challenge() != 0;
        let coop = word(self.global.get(0), 0) > 20;
        let p = self.global.get_mut(39);
        if (want.bolts != old.bolts && want.bolts > MAX_BOLTS) || want.dread_points > i32::MAX as u32 {
            return Err("check the bolts and Dread Points".into());
        }
        p[..4].copy_from_slice(&want.bolts.to_le_bytes());
        p[12..16].copy_from_slice(&want.dread_points.to_le_bytes());
        if want.xp != old.xp {
            let goals = thresholds(challenge);
            if want.xp > *goals.last().unwrap() {
                return Err("XP exceeds max nanotech".into());
            }
            let health = 9 + goals.partition_point(|&x| x <= want.xp) as u16;
            p[8..12].copy_from_slice(&want.xp.to_le_bytes());
            p[16..18].copy_from_slice(&health.to_le_bytes());
        }
        // First-win medal rewards (+0x24 of the mission table). Kind 2 has no campaign reward.
        for (i, limit) in [2, 0, 4, 2, 2].into_iter().enumerate() {
            if want.medals[i] != old.medals[i] && (limit == 0 || want.medals[i] > limit) {
                return Err("check the medal counts".into());
            }
        }
        p[0x21..0x26].copy_from_slice(&want.medals);
        for (i, at) in [0x12, 0x34].into_iter().enumerate() {
            let id = want.wearing[i] as usize;
            if id > 15 || (i == 1 && !coop && want.wearing[i] != old.wearing[i]) {
                return Err("invalid player or skin".into());
            }
            if id > 0 && !want.skins[id - 1] && (id != old.wearing[i] as usize || old.skins[id - 1]) {
                return Err("unlock the skin before equipping it".into());
            }
            p[at..at + 2].copy_from_slice(&want.wearing[i].to_le_bytes());
        }
        let mut bits = word(p, 0x18);
        for (i, &owned) in want.skins.iter().enumerate() {
            bits = (bits & !(2 << i)) | ((owned as u32) << (i + 1));
        }
        p[0x18..0x1c].copy_from_slice(&bits.to_le_bytes());
        want.options.write(self.global.get_mut(38))?;
        want.inventory.write(self.global.get_mut(7008), challenge)?;
        self.write_planets(&info, &want.planets)
    }

    /// func_004CAA50 shows the level modulo 20, the BCD clock and ticks / 60.
    fn view(&self, serial: &str, slot: usize, bytes: &[u8]) -> Rac4SaveView {
        let planets = planets();
        let level = word(self.global.get(0), 0);
        Rac4SaveView {
            serial: serial.into(),
            slot,
            fingerprint: save_edit::fingerprint(bytes),
            planet_name: saves::get_planet_name(serial, level),
            saved_at: saves::parse_save_clock(self.global.get(4)),
            play_seconds: word(self.global.get(3), 0) / 60,
            coop: level > 20,
            challenge: self.challenge(),
            nanotech: half(self.global.get(39), 16),
            thresholds: thresholds(self.challenge() != 0),
            max_bolts: MAX_BOLTS,
            weapons: weapons::descriptions(self.global.get(7008)),
            fields: self.fields(&planets),
            planets,
        }
    }
}

/// Only the requested disc's own folder or its party folder. A split-screen campaign
/// in a personal slot is distinct from a redirected party slot.
fn open<'a>(card: &'a Path, serial: &str, slot: usize, party: bool) -> Result<(Slot<'a>, SaveFile), String> {
    if !edits_serial(serial) {
        return Err("unknown Deadlocked disc".into());
    }
    let mut name = save_transfer::card_folder_name(serial).ok_or("unknown memory card")?;
    if party {
        name.push_str(saves::COOP_FOLDER_SUFFIX);
    }
    let source = Slot::in_folder(card, card.join(name), slot)?;
    let file = SaveFile::parse(serial, &source.bytes)?;
    Ok((source, file))
}

/// Read a personal or party slot. The page never supplies a file path.
pub fn read_save(card: &Path, serial: &str, slot: usize, party: bool) -> Result<Rac4SaveView, String> {
    let (source, file) = open(card, serial, slot, party)?;
    Ok(file.view(serial, slot, &source.bytes))
}

/// Reparse the result and compare all requested fields before backing up and replacing the slot.
pub fn write_save(
    card: &Path,
    serial: &str,
    slot: usize,
    party: bool,
    seen: &str,
    want: &Rac4SaveFields,
    in_use: impl Fn() -> Result<Option<String>, String>,
) -> Result<Rac4WriteResult, String> {
    let (source, mut file) = open(card, serial, slot, party)?;
    source.check(seen, in_use)?;
    file.apply(want)?;
    let out = file.to_bytes();
    let view = SaveFile::parse(serial, &out)?.view(serial, slot, &out);
    if view.fields != *want {
        return Err("the changes did not read back. Nothing was written.".into());
    }
    let backup = source.commit(&out)?;
    Ok(Rac4WriteResult { backup, view })
}

/// Undo only this slot. A whole-card restore deliberately skips existing party folders.
pub fn undo_save(
    card: &Path,
    serial: &str,
    slot: usize,
    party: bool,
    seen: &str,
    backup: &str,
    in_use: impl Fn() -> Result<Option<String>, String>,
) -> Result<(), String> {
    if !saves::is_backup_name(backup) || card.join(backup).is_symlink() {
        return Err("unknown backup".into());
    }
    let (source, _) = open(card, serial, slot, party)?;
    source.check(seen, in_use)?;
    let before = card.join(backup);
    let (copy, _) = open(&before, serial, slot, party)?;
    source.commit(&copy.bytes)?;
    Ok(())
}
