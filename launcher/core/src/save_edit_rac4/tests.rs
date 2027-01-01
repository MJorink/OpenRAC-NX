// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

//! Synthetic slots from the two descriptor tables. No game files are needed.

use super::*;
use crate::save_sections::{crc16, Chunk};
use std::fs;

const US: &str = "SCUS_974.65";
const PAL: &str = "SCES_532.85";

/// Give unknown data, alignment bytes and spare flag bits distinctive values.
fn sample(serial: &str, level: u8) -> SaveFile {
    fn section(table: &[(i32, usize)]) -> Section {
        Section {
            chunks: table
                .iter()
                .map(|&(id, n)| Chunk { id, data: vec![0; n], pad: vec![0x7e; (4 - n % 4) % 4] })
                .collect(),
        }
    }
    let layout = layout(serial).unwrap();
    let mut global = section(layout.global);
    global.get_mut(0)[0] = level;
    global.get_mut(3).copy_from_slice(&3720u32.to_le_bytes());
    global.get_mut(4).copy_from_slice(&[0, 0x30, 0x15, 0x14, 0, 0x25, 0x12, 0x26]);
    global.get_mut(16).fill(0x55);
    global.get_mut(8)[3] = 0xa5;
    global.get_mut(39)[0x10] = 10;
    global.get_mut(39)[0x1b] = 0xd0;
    let inv = global.get_mut(7008);
    inv[0] = 1;
    inv[0x2b] = 0x77;
    for i in 3..32 {
        let at = 0xa30 + i * 0x44;
        inv[at..at + 2].fill(0xff);
    }
    inv[0xa44 + 2 * 0x44 + 1] = 0x82;
    let levels = vec![section(layout.level); 15];
    SaveFile { layout, global, levels }
}

#[test]
fn both_discs_round_trip_every_byte() {
    assert_eq!(crc16(b"123456789"), 0xd989);
    for (serial, size) in [(US, 49080), (PAL, 49092)] {
        let bytes = sample(serial, 25).to_bytes();
        assert_eq!(bytes.len(), size);
        assert_eq!(word(&bytes, 4), 796);
        let mut file = SaveFile::parse(serial, &bytes).unwrap();
        let view = file.view(serial, 0, &bytes);
        assert!(view.coop);
        assert_eq!(view.planet_name.as_deref(), Some("Kronos"));
        assert_eq!(view.play_seconds, 62);
        assert_eq!(view.saved_at.as_deref(), Some("2026-12-25 14:15:30"));
        assert_eq!(view.fields.planets.iter().map(|p| p.skills.len()).sum::<usize>(), 175);
        assert_eq!(view.fields.planets.last().unwrap().skills.len(), 10);
        assert_eq!(view.fields.planets.iter().map(|p| p.wins.len()).sum::<usize>(), 96);
        file.apply(&view.fields).unwrap();
        assert_eq!(file.to_bytes(), bytes);
    }
}

#[test]
fn bad_crc_in_either_section_or_an_unknown_layout_is_refused() {
    let bytes = sample(US, 1).to_bytes();
    assert!(SaveFile::parse(PAL, &bytes).is_err());
    assert!(SaveFile::parse("SCUS_973.53", &bytes).is_err());
    assert!(SaveFile::parse(US, &bytes[0..bytes.len() - 4]).is_err());
    for i in [12, 40, bytes.len() - 10] {
        let mut broken = bytes.clone();
        broken[i] ^= 1;
        assert!(SaveFile::parse(US, &broken).err().unwrap().contains("checksum"));
    }
    let mut broken = bytes.clone();
    broken[12..16].fill(0);
    assert!(SaveFile::parse(US, &broken).is_err());
    // Even with a correct CRC the end marker must close the section.
    let end = 8 + 37132;
    broken[end - 4] = 1;
    let crc = crc16(&broken[16..end]) as u32;
    broken[12..16].copy_from_slice(&crc.to_le_bytes());
    assert!(SaveFile::parse(US, &broken).is_err());
    let mut bad = sample(US, 1);
    bad.global.chunks[1].id = 0;
    assert!(SaveFile::parse(US, &bad.to_bytes()).is_err());
    let mut bad = sample(US, 1);
    bad.global.get_mut(7008)[0xa44 + 2 * 0x44] = 9;
    assert!(SaveFile::parse(US, &bad.to_bytes()).is_err());
    let mut bad = sample(US, 1);
    bad.global.get_mut(38)[8] = 2;
    assert!(SaveFile::parse(US, &bad.to_bytes()).is_err());
    for id in [0, 3, 23, 41] {
        assert!(SaveFile::parse(US, &sample(US, id).to_bytes()).is_err());
    }
}

#[test]
fn changing_bolts_leaves_even_nonstandard_medals_alone() {
    let mut file = sample(US, 1);
    file.global.get_mut(39)[0x21..0x26].copy_from_slice(&[60, 31, 17, 9, 3]);
    let before = file.to_bytes();
    let mut want = file.fields(&planets());
    want.bolts = 500;
    file.apply(&want).unwrap();
    let after = file.to_bytes();
    assert_eq!(&before[..12], &after[..12]);
    assert_eq!(&before[14..36], &after[14..36]);
    assert_eq!(&before[38..], &after[38..]);
    want.medals[1] = 0;
    assert!(file.apply(&want).is_err());
}

#[test]
fn every_gun_accepts_its_campaign_rewards_and_challenge_cap() {
    let mut file = sample(PAL, 2);
    let mut want = file.fields(&planets());
    let descriptions = weapons::descriptions(file.global.get(7008));
    for (gun, info) in want.inventory.weapons.iter_mut().zip(descriptions) {
        gun.level = 10;
        gun.alpha = info.rewards;
    }
    file.apply(&want).unwrap();
    assert_eq!(file.fields(&planets()), want);
    file.global.get_mut(39)[0x26] = 1;
    for gun in &mut want.inventory.weapons {
        gun.level = 99;
    }
    file.apply(&want).unwrap();
    let loaded = SaveFile::parse(PAL, &file.to_bytes()).unwrap();
    assert_eq!(loaded.fields(&planets()), want);
    assert_eq!(word(loaded.global.get(7008), 0xa34 + 2 * 0x44), 8200 + 333 * 89 + 10012);
}

#[test]
fn campaign_edits_preserve_hidden_bits_and_unused_missions() {
    let mut file = sample(PAL, 21);
    let mut want = file.fields(&planets());
    want.bolts = 12345;
    want.xp = 400;
    want.dread_points = 100000;
    want.medals[2] = 1;
    want.skins[14] = true;
    want.wearing[1] = 15;
    want.options.volumes = [512, 768, 1024];
    want.options.subtitles = true;
    want.planets[0].wins[7] = 3;
    want.planets[0].best[7] = 2;
    want.planets[0].skills[14] = true;
    want.planets[11].skills[9] = true;
    file.apply(&want).unwrap();
    let back = SaveFile::parse(PAL, &file.to_bytes()).unwrap();
    assert_eq!(back.fields(&planets()), want);
    let p = back.global.get(39);
    assert_eq!(half(p, 16), 12);
    assert_eq!(word(p, 24), 0xd0008000);
    assert_eq!(p[0x23], 1);
    assert_eq!(half(p, 0x34), 15);
    assert_eq!(word(back.global.get(8), 0), 0xa5004000);
    assert_eq!(word(back.global.get(8), 14 * 4), 1 << 9);
    let level = back.levels[0].get(7009);
    assert_eq!(level[7 * 12 + 9], 0);
    assert_eq!(&level[9 * 12 + 9..9 * 12 + 11], &[3, 2]);
    assert_eq!(back.global.get(16), vec![0x55; 25056]);
    assert_eq!(back.global.get(38)[6], 1);
    assert_eq!(word(back.global.get(38), 20), 1024);
}

#[test]
fn leveling_sets_weapon_xp_and_mods_change_capacity() {
    let mut file = sample(US, 2);
    let mut want = file.fields(&planets());
    let gun = &mut want.inventory.weapons[0];
    gun.level = 3;
    gun.alpha[1] = 2;
    gun.ammo = 220;
    gun.omega = 3;
    want.inventory.unlocked[2] = true;
    want.inventory.spares[7] = 6;
    file.apply(&want).unwrap();
    let back = SaveFile::parse(US, &file.to_bytes()).unwrap();
    assert_eq!(back.fields(&planets()), want);
    let inv = back.global.get(7008);
    let gun = 0xa30 + 2 * 0x44;
    assert_eq!(half(inv, gun), 2);
    assert_eq!(half(inv, gun + 2), 220);
    assert_eq!(word(inv, gun + 4), 500);
    assert_eq!(inv[gun + 12], 3);
    assert_eq!(inv[gun + 21], 0x82);
    assert_eq!(inv[gun + 24], 2);
    assert_eq!(inv[0x28], 6);
    assert_eq!(half(inv, 0x2a), 0x7704);
}

#[test]
fn challenge_mode_uses_the_extended_tables() {
    let mut file = sample(US, 2);
    let mut want = file.fields(&planets());
    want.inventory.weapons[0].level = 11;
    assert!(file.apply(&want).is_err());
    file.global.get_mut(39)[0x26] = 2;
    want.xp = *thresholds(true).last().unwrap();
    file.apply(&want).unwrap();
    assert_eq!(word(file.global.get(7008), 0xa34 + 2 * 0x44), 8200 + 333 + 2);
    assert_eq!(half(file.global.get(39), 16), 999);
    assert_eq!(file.challenge(), 2);
    assert_eq!(thresholds(false).len(), 90);
}

#[test]
fn invalid_requests_never_reach_the_card() {
    let invalid: &[fn(&mut Rac4SaveFields)] = &[
        |f| f.bolts = MAX_BOLTS + 1,
        |f| f.wearing[0] = 16,
        |f| f.wearing[1] = 1,
        |f| f.options.volumes[0] = 1025,
        |f| f.planets[0].skills.push(true),
        |f| f.planets[0].best[0] = 6,
        |f| f.inventory.weapons[0].ammo = 201,
        |f| f.inventory.weapons[0].alpha[1] = 1,
        |f| f.inventory.weapons[0].alpha[0] = 5,
        |f| f.inventory.weapons[0].omega = 3,
        |f| f.inventory.weapons[0].id = 7,
        |f| f.inventory.weapons[1].ammo = 1,
    ];
    for invalid_edit in invalid {
        let mut file = sample(US, 1);
        let mut want = file.fields(&planets());
        invalid_edit(&mut want);
        assert!(file.apply(&want).is_err());
    }
}

#[test]
fn a_failed_replacement_keeps_the_original_and_its_backup() {
    let dir = tempfile::tempdir().unwrap();
    let card = dir.path();
    let folder = "BESCES-53285RATCHET";
    fs::create_dir(card.join(folder)).unwrap();
    let bytes = sample(PAL, 1).to_bytes();
    let path = card.join(folder).join("save0.bin");
    fs::write(&path, &bytes).unwrap();
    let v = read_save(card, PAL, 0, false).unwrap();
    let mut want = v.fields;
    want.bolts = 123;
    let busy = card.join(format!(".editing_{folder}_save0.bin"));
    fs::write(&busy, b"in progress").unwrap();
    assert!(write_save(card, PAL, 0, false, &v.fingerprint, &want, || Ok(None)).is_err());
    assert_eq!(fs::read(busy).unwrap(), b"in progress");
    assert_eq!(fs::read(path).unwrap(), bytes);
    let backup = fs::read_dir(card)
        .unwrap()
        .flatten()
        .find(|e| saves::is_backup_name(&e.file_name().to_string_lossy()))
        .unwrap();
    assert_eq!(fs::read(backup.path().join(folder).join("save0.bin")).unwrap(), bytes);
}

#[test]
fn backup_write_and_undo_keep_personal_and_party_slots_apart() {
    let dir = tempfile::tempdir().unwrap();
    let root = dir.path();
    let bytes = sample(US, 21).to_bytes();
    for suffix in ["", "-coop"] {
        let folder = root.join(format!("BASCUS-97465RATCHET{suffix}"));
        fs::create_dir(&folder).unwrap();
        fs::write(folder.join("save0.bin"), &bytes).unwrap();
        fs::write(folder.join("save0.bin.party"), "metadata").unwrap();
    }
    assert!(read_save(root, US, 4, false).is_err());
    for party in [false, true] {
        let v = read_save(root, US, 0, party).unwrap();
        let mut want = v.fields;
        want.bolts = 500;
        assert!(write_save(root, US, 0, party, "stale", &want, || Ok(None)).is_err());
        assert!(write_save(root, US, 0, party, &v.fingerprint, &want, || Ok(Some("game".into()))).is_err());
        let done = write_save(root, US, 0, party, &v.fingerprint, &want, || Ok(None)).unwrap();
        let backup = &done.backup.name;
        let folder = if party { "BASCUS-97465RATCHET-coop" } else { "BASCUS-97465RATCHET" };
        assert_eq!(fs::read(root.join(backup).join(folder).join("save0.bin")).unwrap(), bytes);
        assert_eq!(read_save(root, US, 0, party).unwrap().fields, want);
        assert_eq!(read_save(root, US, 0, !party).unwrap().fields.bolts, 0);
        assert!(undo_save(root, US, 0, party, "stale", backup, || Ok(None)).is_err());
        undo_save(root, US, 0, party, &done.view.fingerprint, backup, || Ok(None)).unwrap();
        assert_eq!(fs::read(root.join(folder).join("save0.bin")).unwrap(), bytes);
        assert_eq!(fs::read(root.join(folder).join("save0.bin.party")).unwrap(), b"metadata");
    }
}
