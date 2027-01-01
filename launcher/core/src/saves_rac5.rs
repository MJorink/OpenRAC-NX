// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

//! Size Matters' saves: one file with all four slots, named as its folder is
//! (`BASCUS-97615RC-SM/BASCUS-97615RC-SM`), where the other games have a file a slot. What the game shows of a slot in
//! its own list stands in the file's header, which is all the launcher reads of it.
//!
//! ```text
//! 0x00000  u32 version (1), u32 size of a slot (0x13F60), u16 the slot written last, u16 and u32 of the part at the end
//! 0x00014  u8 status[4]      0 empty, 1 saved, 0xFF damaged
//! 0x00018  u32 signature[4]  CRC-32 of each slot
//! 0x0002C  4 of { u32 bolts, u8 mode, u32 steps played, u32 level, u8 day, month, year (BCD), u8 flags }
//! 0x00080  the 4 slots
//! 0x4FE00  what the levels for two players keep
//! ```
//!
//! Seen in game code: `MEMCARD_Update__Fv`, `func_01E62F28`, `MEMCARD_SetHeaderDetail__FUiUiUiUiUi`,
//! `MEMCARD_SetHeaderCreationDateDetail__FUi` and `SIG_CalcSignature__FPCci` (games/rac5/decomp).

use crate::saves::SaveSummary;

pub const SLOTS: usize = 4;

const VERSION: u32 = 1;
const SLOT_SIZE: usize = 0x13F60;
const LAST_AT: usize = 0x08;
const STATUS_AT: usize = 0x14;
const SIGNATURE_AT: usize = 0x18;
const DETAIL_AT: usize = 0x2C;
const DETAIL_SIZE: usize = 20;
const SLOTS_AT: usize = 0x80;
const SAVED: u8 = 1;

/// Whether the game on `serial` is Size Matters, of either disc.
pub fn is_rac5(serial: &str) -> bool {
    serial.contains("976.15") || serial.contains("550.19")
}

fn u32_at(bytes: &[u8], at: usize) -> u32 {
    u32::from_le_bytes([bytes[at], bytes[at + 1], bytes[at + 2], bytes[at + 3]])
}

/// Whether `bytes` are a whole save file of the kind the game reads.
pub fn is_save(bytes: &[u8]) -> bool {
    bytes.len() >= SLOTS_AT + SLOTS * SLOT_SIZE && u32_at(bytes, 0) == VERSION && u32_at(bytes, 4) as usize == SLOT_SIZE
}

/// The day of a slot, `2026-12-27`: the game keeps no hour.
fn day_of(detail: &[u8]) -> Option<String> {
    let [day, month, year] = [detail[16], detail[17], detail[18]].map(crate::saves::decode_bcd);
    let (day, month, year) = (day?, month?, year?);
    ((1..=31).contains(&day) && (1..=12).contains(&month)).then(|| format!("{}-{month:02}-{day:02}", 2000 + year))
}

/// The planet of level `level`, as the game's own list names it.
pub fn planet(level: u32) -> Option<&'static str> {
    match crate::discord::places::place("rac5", level)? {
        crate::discord::places::Place::Planet { planet, .. } => Some(planet),
        crate::discord::places::Place::VidComic { .. } => None,
    }
}

/// The four slots of a save file as the game lists them; none when `bytes` are not one.
pub fn slots(bytes: &[u8]) -> Option<[SaveSummary; SLOTS]> {
    is_save(bytes).then(|| {
        std::array::from_fn(|slot| {
            if bytes[STATUS_AT + slot] != SAVED {
                return SaveSummary { empty: true, ..SaveSummary::default() };
            }
            let detail = &bytes[DETAIL_AT + slot * DETAIL_SIZE..][..DETAIL_SIZE];
            let level = u32_at(detail, 12);
            SaveSummary {
                empty: false,
                bolts: Some(u32_at(detail, 0)),
                planet_id: Some(level),
                planet_name: Some(planet(level).map_or_else(|| format!("Planet #{level}"), str::to_string)),
                timestamp: day_of(detail),
            }
        })
    })
}

/// The slot that the game wrote last.
pub fn last_slot(bytes: &[u8]) -> Option<usize> {
    let slot = is_save(bytes).then(|| usize::from(bytes[LAST_AT]) | usize::from(bytes[LAST_AT + 1]) << 8)?;
    (slot < SLOTS && bytes[STATUS_AT + slot] == SAVED).then_some(slot)
}

/// Puts slot `slot` of the save file `from` in the place of that slot in `into`: its status, signature and details in
/// the header, and the slot itself. Everything else of `into` stays. Both are whole save files.
pub fn put_slot(into: &mut [u8], from: &[u8], slot: usize) -> Result<(), String> {
    if slot >= SLOTS || !is_save(into) || !is_save(from) {
        return Err("not a Size Matters save".into());
    }
    let parts = [
        (STATUS_AT + slot, 1),
        (SIGNATURE_AT + 4 * slot, 4),
        (DETAIL_AT + slot * DETAIL_SIZE, DETAIL_SIZE),
        (SLOTS_AT + slot * SLOT_SIZE, SLOT_SIZE),
    ];
    for (at, size) in parts {
        into[at..at + size].copy_from_slice(&from[at..at + size]);
    }
    Ok(())
}

/// The save file `bytes` with the slots that `keep` refuses made empty, as a new file has them.
pub fn with_slots(bytes: &[u8], keep: impl Fn(usize) -> bool) -> Result<Vec<u8>, String> {
    if !is_save(bytes) {
        return Err("not a Size Matters save".into());
    }
    let mut out = bytes.to_vec();
    for slot in (0..SLOTS).filter(|&slot| !keep(slot)) {
        out[STATUS_AT + slot] = 0;
        out[SIGNATURE_AT + 4 * slot..][..4].fill(0);
        out[DETAIL_AT + slot * DETAIL_SIZE..][..DETAIL_SIZE].fill(0);
        out[SLOTS_AT + slot * SLOT_SIZE..][..SLOT_SIZE].fill(0);
    }
    Ok(out)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// A save file made up here: (slot, bolts, level) of each used slot, whose bytes are all the slot's number + 1.
    pub(crate) fn made_up(used: &[(usize, u32, u32)]) -> Vec<u8> {
        let mut out = vec![0u8; SLOTS_AT + SLOTS * SLOT_SIZE + 0xC0];
        out[..4].copy_from_slice(&VERSION.to_le_bytes());
        out[4..8].copy_from_slice(&(SLOT_SIZE as u32).to_le_bytes());
        for &(slot, bolts, level) in used {
            let body = SLOTS_AT + slot * SLOT_SIZE;
            out[body..body + SLOT_SIZE].fill(slot as u8 + 1);
            let mut crc = flate2::Crc::new();
            crc.update(&out[body..body + SLOT_SIZE]);
            out[STATUS_AT + slot] = SAVED;
            out[SIGNATURE_AT + 4 * slot..][..4].copy_from_slice(&crc.sum().to_le_bytes());
            let detail = &mut out[DETAIL_AT + slot * DETAIL_SIZE..][..DETAIL_SIZE];
            detail[..4].copy_from_slice(&bolts.to_le_bytes());
            detail[12..16].copy_from_slice(&level.to_le_bytes());
            detail[16..19].copy_from_slice(&[0x27, 0x12, 0x26]);
        }
        out
    }

    /// Whether the game would take slot `slot`: its signature is that of its bytes.
    fn is_sound(bytes: &[u8], slot: usize) -> bool {
        let mut crc = flate2::Crc::new();
        crc.update(&bytes[SLOTS_AT + slot * SLOT_SIZE..][..SLOT_SIZE]);
        crc.sum() == u32_at(bytes, SIGNATURE_AT + 4 * slot)
    }

    #[test]
    fn lists_what_the_game_lists() {
        let slots = slots(&made_up(&[(0, 1198, 10), (1, 88, 3)])).unwrap();
        assert_eq!((slots[0].bolts, slots[0].planet_name.as_deref()), (Some(1198), Some("Quodrona")));
        assert_eq!((slots[1].bolts, slots[1].planet_name.as_deref()), (Some(88), Some("Kalidon")));
        assert_eq!(slots[0].timestamp.as_deref(), Some("2026-12-27"));
        assert!(slots[2].empty && slots[3].empty);
        let mut file = made_up(&[(0, 1198, 10), (1, 88, 3)]);
        assert_eq!(last_slot(&file), Some(0));
        file[LAST_AT] = 1;
        assert_eq!(last_slot(&file), Some(1));
        file[LAST_AT] = 2;
        assert_eq!(last_slot(&file), None, "an empty one");
    }

    #[test]
    fn is_no_save_of_another_kind_or_cut_short() {
        let whole = made_up(&[(0, 1, 1)]);
        assert!(slots(&whole[..whole.len() / 2]).is_none() && slots(&[]).is_none());
        let mut newer = whole;
        newer[0] = 2;
        assert!(slots(&newer).is_none() && with_slots(&newer, |_| true).is_err());
    }

    #[test]
    fn a_slot_goes_from_one_file_to_another_alone() {
        let from = made_up(&[(0, 500, 2), (1, 600, 4)]);
        let mut into = made_up(&[(0, 10, 1), (2, 30, 5)]);
        put_slot(&mut into, &from, 1).unwrap();
        let now = slots(&into).unwrap();
        assert_eq!(now.each_ref().map(|s| s.bolts), [Some(10), Some(600), Some(30), None]);
        assert!([0, 1, 2].into_iter().all(|slot| is_sound(&into, slot)));
        assert!(put_slot(&mut into, &from, 4).is_err() && put_slot(&mut into, &from[..100], 0).is_err());
    }

    #[test]
    fn keeps_the_wanted_slots() {
        let one = with_slots(&made_up(&[(0, 500, 2), (1, 600, 4)]), |slot| slot == 1).unwrap();
        assert_eq!(one, made_up(&[(1, 600, 4)]));
    }

    #[test]
    fn knows_both_discs() {
        assert!(is_rac5("SCUS_976.15") && is_rac5("SCES_550.19") && !is_rac5("SCUS_974.65"));
    }
}
