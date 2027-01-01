//! The games with online play of their own, and what the launcher has to know about each: its name
//! for the server, its maps and modes, its discs and the layout of its signed results. Friends,
//! clans and the player's key are the same in both.
use serde::{Deserialize, Serialize};

#[derive(Debug, Default, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum OnlineGame {
    /// Up Your Arsenal, which every launcher from before Deadlocked means.
    #[default]
    Rac3,
    /// Deadlocked.
    Rac4,
}

/// The maps of Up Your Arsenal from level 40 on, as its staging screen names them; the split-screen
/// copies of the first six follow from level 50 in the same order.
const RAC3_MAPS: [&str; 10] = [
    "Bakisi Isles",
    "Hoven Gorge",
    "Outpost X12",
    "Korgon Outpost",
    "Metropolis",
    "Blackwater City",
    "Command Center",
    "Blackwater Docks",
    "Aquatos Sewers",
    "Marcadia Palace",
];

/// Deadlocked's maps by level number. Their split-screen copies are numbered 20 more.
const RAC4_MAPS: &[(u32, &str)] = &[
    (41, "Battledome Tower"),
    (42, "Catacrom Graveyard"),
    (44, "Sarathos Swamp"),
    (45, "Dark Cathedral"),
    (46, "Temple of Shaar"),
    (47, "Valix Lighthouse"),
    (48, "Mining Facility"),
    (50, "Torval Ruins"),
    (51, "Tempus Station"),
    (53, "Maraxus Prison"),
    (54, "Ghost Station"),
];

impl OnlineGame {
    pub const ALL: [Self; 2] = [Self::Rac3, Self::Rac4];

    /// The game with this id, or of this version (`rac4/pal`).
    pub fn find(name: &str) -> Option<Self> {
        let id = name.split('/').next()?;
        Self::ALL.into_iter().find(|game| game.id() == id)
    }

    /// The game's id in the catalogue, which the server knows it by too.
    pub const fn id(self) -> &'static str {
        match self {
            Self::Rac3 => "rac3",
            Self::Rac4 => "rac4",
        }
    }

    pub const fn title(self) -> &'static str {
        match self {
            Self::Rac3 => "Up Your Arsenal",
            Self::Rac4 => "Deadlocked",
        }
    }

    /// The discs with online play, whose card folders hold the signed results.
    pub const fn serials(self) -> [&'static str; 2] {
        match self {
            Self::Rac3 => ["SCES_524.56", "SCUS_973.53"],
            Self::Rac4 => ["SCES_532.85", "SCUS_974.65"],
        }
    }

    /// The name of the map that is level `level`, its split-screen copy included.
    pub fn map(self, level: u32) -> Option<&'static str> {
        match self {
            Self::Rac3 => {
                let map = usize::try_from(level.checked_sub(40)?).ok()?;
                // Split screen has the first six maps only.
                (map < 16).then(|| RAC3_MAPS[map % RAC3_MAPS.len()])
            }
            Self::Rac4 => {
                let find = |level| RAC4_MAPS.iter().find(|(id, _)| *id == level).map(|&(_, name)| name);
                find(level).or_else(|| find(level.checked_sub(20)?))
            }
        }
    }

    /// Whether level `level` is a map's split-screen copy.
    pub fn is_split_screen(self, level: u32) -> bool {
        self.map(level).is_some() && level >= if self == Self::Rac3 { 50 } else { 61 }
    }

    /// The name of the mode the game's log calls `word`.
    pub fn mode(self, word: &str) -> Option<&'static str> {
        match (self, word) {
            (_, "ctf") => Some("Capture the Flag"),
            (_, "deathmatch") => Some("Deathmatch"),
            (_, "team-deathmatch") => Some("Team Deathmatch"),
            (Self::Rac3, "siege") => Some("Siege"),
            (Self::Rac4, "conquest") => Some("Conquest"),
            (Self::Rac4, "king-of-the-hill") => Some("King of the Hill"),
            (Self::Rac4, "juggernaut") => Some("Juggernaut"),
            (Self::Rac4, "campaign") => Some("Campaign co-op"),
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_version_names_its_game() {
        assert_eq!(OnlineGame::find("rac4/ntsc"), Some(OnlineGame::Rac4));
        assert_eq!(OnlineGame::find("rac3"), Some(OnlineGame::Rac3));
        assert_eq!(OnlineGame::find("rac1/pal"), None);
        assert_eq!(serde_json::to_string(&OnlineGame::Rac4).unwrap(), "\"rac4\"");
    }

    #[test]
    fn each_map_and_its_split_screen_copy_has_its_name() {
        let (rac3, rac4) = (OnlineGame::Rac3, OnlineGame::Rac4);
        assert_eq!(rac3.map(40), Some("Bakisi Isles"));
        assert_eq!(rac3.map(49), Some("Marcadia Palace"));
        assert_eq!(rac3.map(51), Some("Hoven Gorge"));
        assert_eq!((rac3.map(39), rac3.map(56)), (None, None));
        assert_eq!(rac4.map(41), Some("Battledome Tower"));
        assert_eq!(rac4.map(54), Some("Ghost Station"));
        assert_eq!(rac4.map(61), Some("Battledome Tower"));
        assert_eq!((rac4.map(43), rac4.map(14), rac4.map(75)), (None, None, None));
        assert!(rac4.is_split_screen(74) && !rac4.is_split_screen(54) && !rac4.is_split_screen(63));
        assert!(rac3.is_split_screen(50) && !rac3.is_split_screen(49));
    }

    #[test]
    fn a_mode_is_only_named_for_the_game_that_has_it() {
        assert_eq!(OnlineGame::Rac3.mode("siege"), Some("Siege"));
        assert_eq!(OnlineGame::Rac4.mode("siege"), None);
        assert_eq!(OnlineGame::Rac4.mode("king-of-the-hill"), Some("King of the Hill"));
        assert_eq!(OnlineGame::Rac3.mode("juggernaut"), None);
        assert_eq!(OnlineGame::Rac4.mode("campaign"), Some("Campaign co-op"));
    }
}
