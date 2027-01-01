// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

//! Up Your Arsenal and Deadlocked save sections, and the card transaction shared by their editors.
//! The games use the same CRC and chunk format (port/game/common/lib/save_sections.h).
//! A Layout checks both section sizes against the game's tables before reading any chunks.

use crate::{save_edit, saves};
use std::fs;
use std::path::Path;

/// The checksum of a section body, including chunk padding and the end marker.
/// Up Your Arsenal func_0039EAC0 and Deadlocked func_00468B78.
pub(crate) fn crc16(data: &[u8]) -> u16 {
    let mut crc: u32 = 0xEDB8_8320;
    for &b in data {
        crc ^= (b as u32) << 8;
        for _ in 0..8 {
            crc = if crc & 0x8000 != 0 { (crc << 1) ^ 0x1F45 } else { crc << 1 };
        }
    }
    (crc & 0xFFFF) as u16
}

fn align4(n: usize) -> usize {
    (n + 3) & !3
}

fn u32_at(b: &[u8], at: usize) -> Option<u32> {
    b.get(at..at + 4).map(|w| u32::from_le_bytes(w.try_into().unwrap()))
}

/// One `{id, size, bytes}` chunk; `pad` is the bytes up to the next multiple of 4, kept as read.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Chunk {
    pub id: i32,
    pub data: Vec<u8>,
    pub pad: Vec<u8>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Section {
    pub chunks: Vec<Chunk>,
}

impl Section {
    /// Reads a section at the start of `bytes`; fails on a bad checksum, as the game's load does.
    pub fn decode(bytes: &[u8]) -> Result<Section, String> {
        let size = u32_at(bytes, 0).ok_or("a section is cut short")? as usize;
        let stored = u32_at(bytes, 4).ok_or("a section is cut short")?;
        let data = &bytes[8..];
        if size != data.len() || !size.is_multiple_of(4) {
            return Err("the section size does not match the save table".into());
        }
        if stored == 0 || crc16(data) as u32 != stored {
            return Err("a section's checksum does not match: the game would not load this save".into());
        }
        let mut chunks = Vec::new();
        let mut at = 0;
        loop {
            let id = u32_at(data, at).ok_or("a section has no end marker")? as i32;
            let len = u32_at(data, at + 4).ok_or("a section has no end marker")? as usize;
            if id == -1 {
                if len != 0 || at + 8 != size {
                    return Err("the end marker does not close the section".into());
                }
                break;
            }
            if len > size - at - 8 {
                return Err("a chunk runs past its section".into());
            }
            let body = &data[at + 8..at + 8 + align4(len)];
            chunks.push(Chunk { id, data: body[..len].to_vec(), pad: body[len..].to_vec() });
            at += 8 + align4(len);
        }
        Ok(Section { chunks })
    }

    /// `func_0039EBA8`: `{size, crc16}`, the chunks, `{-1, 0}`. A checksum of 0 would make the game
    /// refuse the section, so then one padding byte (never read) is changed.
    pub fn encode(&self) -> Vec<u8> {
        let mut out = self.encode_raw();
        if u32_at(&out, 4) == Some(0) {
            let mut fixed = self.clone();
            if let Some(at) = fixed.chunks.iter().position(|c| !c.pad.is_empty()) {
                for v in 1..=255u8 {
                    fixed.chunks[at].pad[0] = v;
                    out = fixed.encode_raw();
                    if u32_at(&out, 4) != Some(0) {
                        break;
                    }
                }
            }
        }
        out
    }

    pub(crate) fn encode_raw(&self) -> Vec<u8> {
        let mut v = vec![0u8; 8];
        for c in &self.chunks {
            v.extend_from_slice(&c.id.to_le_bytes());
            v.extend_from_slice(&(c.data.len() as u32).to_le_bytes());
            v.extend_from_slice(&c.data);
            let n = align4(c.data.len()) - c.data.len();
            v.extend((0..n).map(|k| c.pad.get(k).copied().unwrap_or(0)));
        }
        v.extend_from_slice(&(-1i32).to_le_bytes());
        v.extend_from_slice(&0u32.to_le_bytes());
        let size = (v.len() - 8) as u32;
        let crc = crc16(&v[8..]) as u32;
        v[0..4].copy_from_slice(&size.to_le_bytes());
        v[4..8].copy_from_slice(&crc.to_le_bytes());
        v
    }

    pub(crate) fn get(&self, id: i32) -> &[u8] {
        &self.chunks.iter().find(|c| c.id == id).expect("the layout check guarantees every chunk").data
    }

    pub(crate) fn get_mut(&mut self, id: i32) -> &mut Vec<u8> {
        &mut self.chunks.iter_mut().find(|c| c.id == id).expect("the layout check guarantees every chunk").data
    }

    fn layout(&self) -> Vec<(i32, usize)> {
        self.chunks.iter().map(|c| (c.id, c.data.len())).collect()
    }
}

pub(crate) fn section_size(layout: &[(i32, usize)]) -> usize {
    8 + layout.iter().map(|&(_, n)| 8 + align4(n)).sum::<usize>() + 8
}

/// Chunk ids and sizes, in the order the game writes them.
pub(crate) struct Layout<'a> {
    pub global: &'a [(i32, usize)],
    pub level: &'a [(i32, usize)],
    pub count: usize,
}

impl Layout<'_> {
    /// Only accept a complete file with exactly these chunks in every section.
    pub fn decode(&self, bytes: &[u8]) -> Result<(Section, Vec<Section>), String> {
        let gs = section_size(self.global);
        let ls = section_size(self.level);
        if u32_at(bytes, 0) != Some(gs as u32) || u32_at(bytes, 4) != Some(ls as u32) {
            return Err("this save was not written by a version of the game the editor knows".into());
        }
        let size = 8 + gs + self.count * ls;
        if bytes.len() != size {
            return Err(format!("the file is {} bytes, expected {size}", bytes.len()));
        }
        let global = Section::decode(&bytes[8..8 + gs])?;
        let levels = bytes[8 + gs..].chunks_exact(ls).map(Section::decode).collect::<Result<Vec<_>, _>>()?;
        if global.layout() != self.global || levels.iter().any(|l| l.layout() != self.level) {
            return Err("this save holds data the editor does not know. Nothing was changed.".into());
        }
        Ok((global, levels))
    }

    /// SavePack writes both sizes, then each section with a fresh checksum.
    pub fn encode(&self, global: &Section, levels: &[Section], pack: fn(&Section) -> Vec<u8>) -> Vec<u8> {
        let mut bytes = Vec::new();
        bytes.extend_from_slice(&(section_size(self.global) as u32).to_le_bytes());
        bytes.extend_from_slice(&(section_size(self.level) as u32).to_le_bytes());
        for section in std::iter::once(global).chain(levels) {
            bytes.extend_from_slice(&pack(section));
        }
        bytes
    }
}

/// Both games offer save0.bin through save3.bin.
pub const SLOTS: usize = 4;

/// The slot the editor opened. The caller checks the serial and the game's layout.
pub(crate) struct Slot<'a> {
    card: &'a Path,
    number: usize,
    path: std::path::PathBuf,
    pub bytes: Vec<u8>,
}

impl<'a> Slot<'a> {
    pub fn open(card: &'a Path, number: usize) -> Result<Self, String> {
        let folder = saves::find_game_folder(card).ok_or("there are no saves on this card yet")?;
        Self::in_folder(card, folder, number)
    }

    /// A known game folder directly under this card.
    pub fn in_folder(card: &'a Path, folder: std::path::PathBuf, number: usize) -> Result<Self, String> {
        if number >= SLOTS {
            return Err("there are only four save slots".into());
        }
        let path = folder.join(format!("save{number}.bin"));
        if folder.parent() != Some(card) || folder.is_symlink() || path.is_symlink() {
            return Err("cannot edit a linked save".into());
        }
        let bytes = fs::read(&path).map_err(|e| format!("slot {} cannot be read: {e}", number + 1))?;
        Ok(Self { card, number, path, bytes })
    }

    /// Check the live card and the page's snapshot before making an edit.
    pub fn check(&self, seen: &str, in_use: impl Fn() -> Result<Option<String>, String>) -> Result<(), String> {
        if let Some(game) = in_use()? {
            return Err(format!(
                "{game} is running with this memory card: close it first, so the save is not overwritten"
            ));
        }
        if save_edit::fingerprint(&self.bytes) != seen {
            return Err("the save changed since it was opened. Open it again.".into());
        }
        Ok(())
    }

    /// Back up the whole card, check the copy and the live slot, then replace the file by rename.
    pub fn commit(self, out: &[u8]) -> Result<saves::SaveBackupInfo, String> {
        let backup = saves::backup_card(self.card, Some(&format!("before_edit_slot{}", self.number + 1)))?;
        let copy = self.card.join(&backup.name).join(self.path.strip_prefix(self.card).unwrap());
        for path in [&copy, &self.path] {
            if fs::read(path).map_err(|e| e.to_string())? != self.bytes {
                return Err("the save changed during backup. Open it again.".into());
            }
        }
        save_edit::replace_save(&self.path, out)?;
        Ok(backup)
    }
}
