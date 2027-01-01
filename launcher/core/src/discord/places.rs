//! The places a game's levels are, as the presence names them: the planet and the place on it.
//!
//! The names are the games' own. Each game keeps a table by level number of two text ids, the place
//! and the planet, which its planet screen prints, and the tables here are those with the English
//! texts filled in: Going Commando's at 0x00258D70 (NTSC-U v1.01; PAL has the same texts), Up Your
//! Arsenal's at 0x0037FA58 (PAL; NTSC-U has the same). Deadlocked's are its English texts' two runs
//! in the levels' order: the planets' list and the maps'. Ratchet & Clank's are in [`crate::saves`].
//! Size Matters keeps its texts apart from its levels, in HUD/LOCALDAT.BIN: which level is which place
//! was seen in the port.

use crate::saves::{RAC1_LOCATIONS, RAC1_PLANETS};

/// Where the player is in a game's story.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Place {
    /// A planet, and the place on it when that has a name of its own.
    Planet { planet: &'static str, location: Option<&'static str> },
    /// One of Up Your Arsenal's side-scrolling Qwark levels, and its episode's title when it has one.
    VidComic { title: Option<&'static str> },
}

impl Place {
    /// What the player does there: "Exploring Kerwan · Metropolis".
    pub fn doing(&self) -> String {
        match self {
            Place::Planet { planet, location: Some(location) } => format!("Exploring {planet} · {location}"),
            Place::Planet { planet, location: None } => format!("Exploring {planet}"),
            Place::VidComic { title: Some(title) } => format!("Qwark Vid-Comic · {title}"),
            Place::VidComic { title: None } => "Playing a Qwark Vid-Comic".into(),
        }
    }
}

/// Going Commando's planets and places by level number. The port gives the Insomniac Museum its
/// program's number, 30; to the game it is level 21 (port/game/rac2/host/level.c).
const RAC2: &[(u32, &str, &str)] = &[
    (0, "Aranos", "Flying Lab"),
    (1, "Oozla", "Megacorp Outlet"),
    (2, "Maktar Nebula", "Maktar Resort"),
    (3, "Endako", "Megapolis"),
    (4, "Barlow", "Vukovar Canyon"),
    (5, "Feltzin System", "Thug Rendezvous"),
    (6, "Notak", "Canal City"),
    (7, "Siberius", "Frozen Base"),
    (8, "Tabora", "Mining Area"),
    (9, "Dobbo", "Testing Facility"),
    (10, "Hrugis Cloud", "Deep Space Disposal"),
    (11, "Joba", "Megacorp Games"),
    (12, "Todano", "Megacorp Armory"),
    (13, "Boldan", "Silver City"),
    (14, "Aranos", "Flying Lab"),
    (15, "Gorn", "Thugs-4-Less Fleet"),
    (16, "Snivelak", "Thug HQ"),
    (17, "Smolg", "Distribution Facility"),
    (18, "Damosel", "Allgon City"),
    (19, "Grelbin", "Tundor Wastes"),
    (20, "Yeedil", "Protopet Factory"),
    (21, "Dantopia", "Insomniac Museum"),
    (22, "Dobbo Orbit", "Testing Facility Moon"),
    (23, "Damosel Orbit", "Testing Facility Moon"),
    (24, "Ship Shack", "Slim Cognito's"),
    (25, "Wupash Nebula", ""),
    (26, "Maktar Nebula", "Jamming Array"),
    (30, "Dantopia", "Insomniac Museum"),
];

/// Up Your Arsenal's planets and places by level number. The Starship Phoenix (3, 6) is in "Outer
/// Space" to the game, which names no planet, so the ship stands alone.
const RAC3: &[(u32, &str, &str)] = &[
    (1, "Veldin", "Kyzil Plateau"),
    (2, "Florana", "Nabla Forest"),
    (3, "Starship Phoenix", ""),
    (4, "Marcadia", "Capital City"),
    (5, "Daxx", "Research Facility"),
    (6, "Starship Phoenix", ""),
    (7, "Station Q9", "Annihilation Nation"),
    (8, "Aquatos", "Deep Sea Hideout"),
    (9, "Tyhrranosis", "Korgon Base"),
    (10, "Zeldrin Starport", "Joraal Nebula"),
    (11, "The Zygan System", "Obani Gemini"),
    (12, "Rilgar", "Blackwater City"),
    (13, "Holostar Studios", "Lot 42"),
    (14, "Koros", "Nefarious BFG"),
    (16, "Kerwan", "Metropolis"),
    (17, "Zeldrin", "Crash Site"),
    (18, "Aridia", "Outpost X12"),
    (19, "Thran Asteroid Belt", "Qwark's Hideout"),
    (20, "Mylon", "Launch Site"),
    (21, "The Zygan System", "Obani Draco"),
    (22, "Mylon", "Command Center"),
    (23, "Holostar Studios", "Lot 43"),
    (24, "Burbank", "Insomniac Museum"),
    (26, "Kerwan", "Metropolis Battle"),
    (27, "Aquatos", "Deep Sea Hideout"),
    (28, "Aquatos", "Sewers"),
    (29, "Tyhrranosis", "Island Battle"),
];

/// Up Your Arsenal's Qwark levels: 30 and 36 (the unnamed one and the special edition) have no
/// title in the game's table.
const RAC3_VID_COMICS: &[(u32, Option<&str>)] = &[
    (30, None),
    (31, Some("Booty is in the Eye of the Beholder")),
    (32, Some("Deja Q All Over Again")),
    (33, Some("Arriba Amoeba!")),
    (34, Some("Shadow of the Robot")),
    (35, Some("The Shaming of the Q")),
    (36, None),
];

/// Deadlocked's places by level number, beside its planets ([`crate::saves::RAC4_PLANETS`]): the
/// station has none, and the Ghost Station's is its own name.
const RAC4_LOCATIONS: &[(u32, &str)] = &[
    (2, "Catacrom Graveyard"),
    (4, "Sarathos Swamp"),
    (5, "Dark Cathedral"),
    (6, "Temple of Shaar"),
    (7, "Valix Lighthouse"),
    (8, "Mining Facility"),
    (10, "Torval Ruins"),
    (11, "Tempus Station"),
    (13, "Maraxus Prison"),
];

/// Size Matters' planets and places by level number (its LEVEL_NN.REL). Its menu is level 0, and its maps
/// for two players (16 to 20) have no name on a planet.
const RAC5: &[(u32, &str, &str)] = &[
    (1, "Pokitaru", "Jowai Resort"),
    (2, "Ryllus", "Vetega Jungle"),
    (3, "Kalidon", "Mechanoid Factory"),
    (4, "Metalis", "Junkyard LXIV"),
    (5, "Medical Outpost Omega", "Surgical Facility"),
    (6, "Challax", "Technomite City"),
    (7, "Dreamtime", ""),
    (8, "Dayni Moon", "Farming Cooperative"),
    (9, "Inside Clank", ""),
    (10, "Quodrona", "Clone Factory"),
    (15, "Metalis", "Giant Clank"),
    (21, "Challax", "Giant Clank"),
    (22, "Kalidon", "Skyboard race"),
    (23, "Challax", "Skyboard race"),
    (24, "HIG Treehouse", "California"),
];

/// Whether level `level` of `game` is its title menu. Size Matters' is a level program like the
/// others, so the port logs it as one; the other games' are in the executable and log no level.
pub fn is_title_menu(game: &str, level: u32) -> bool {
    game == "rac5" && level == 0
}

/// The place of level `level` of `game` (`rac1`); none for a level or a game whose names are not
/// known.
pub fn place(game: &str, level: u32) -> Option<Place> {
    let planets = match game {
        "rac1" => {
            let level = usize::try_from(level).ok()?;
            return Some(Place::Planet {
                planet: RAC1_PLANETS.get(level)?,
                location: RAC1_LOCATIONS.get(level).copied(),
            });
        }
        "rac2" => RAC2,
        "rac3" => RAC3,
        "rac4" => {
            // Two players on one screen play copies of the levels, numbered 20 more.
            let planet = crate::saves::rac4_planet(level)?;
            let story = if level > 20 { level - 20 } else { level };
            let location = RAC4_LOCATIONS.iter().find(|(id, _)| *id == story).map(|&(_, name)| name);
            return Some(Place::Planet { planet, location });
        }
        "rac5" => RAC5,
        _ => return None,
    };

    if let Some(&(_, planet, location)) = planets.iter().find(|(id, ..)| *id == level) {
        return Some(Place::Planet { planet, location: (!location.is_empty()).then_some(location) });
    }
    if game != "rac3" {
        return None;
    }
    RAC3_VID_COMICS.iter().find(|(id, _)| *id == level).map(|&(_, title)| Place::VidComic { title })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn doing(game: &str, level: u32) -> Option<String> {
        place(game, level).map(|place| place.doing())
    }

    #[test]
    fn names_the_planet_and_the_place_on_it() {
        assert_eq!(doing("rac1", 3).as_deref(), Some("Exploring Kerwan · Metropolis"));
        assert_eq!(doing("rac2", 2).as_deref(), Some("Exploring Maktar Nebula · Maktar Resort"));
        assert_eq!(doing("rac3", 9).as_deref(), Some("Exploring Tyhrranosis · Korgon Base"));
        // A place the game gives no second name.
        assert_eq!(doing("rac2", 25).as_deref(), Some("Exploring Wupash Nebula"));
        assert_eq!(doing("rac3", 3).as_deref(), Some("Exploring Starship Phoenix"));
        assert_eq!(doing("rac4", 5).as_deref(), Some("Exploring Kronos · Dark Cathedral"));
        assert_eq!(doing("rac4", 25), doing("rac4", 5), "for two players on one screen too");
        assert_eq!(doing("rac4", 1).as_deref(), Some("Exploring DreadZone Station"));
        assert_eq!(doing("rac5", 1).as_deref(), Some("Exploring Pokitaru · Jowai Resort"));
        assert_eq!(doing("rac5", 7).as_deref(), Some("Exploring Dreamtime"));
    }

    #[test]
    fn names_the_vid_comics() {
        assert_eq!(doing("rac3", 33).as_deref(), Some("Qwark Vid-Comic · Arriba Amoeba!"));
        assert_eq!(doing("rac3", 36).as_deref(), Some("Playing a Qwark Vid-Comic"));
    }

    /// Every level the launcher's other lists know (the saves') has a place here too.
    #[test]
    fn every_story_level_has_a_place() {
        for level in 0..RAC1_PLANETS.len() as u32 {
            assert!(place("rac1", level).is_some(), "rac1 level {level}");
        }
        for (level, name) in crate::saves::RAC2_PLANETS {
            assert!(place("rac2", *level).is_some(), "rac2 level {level}, {name}");
        }
        for (level, name) in crate::saves::RAC3_PLANETS {
            assert!(place("rac3", *level).is_some(), "rac3 level {level}, {name}");
        }
        for (level, name) in crate::saves::RAC4_PLANETS {
            assert!(place("rac4", *level).is_some(), "rac4 level {level}, {name}");
        }
    }

    #[test]
    fn an_unknown_level_has_no_place() {
        assert_eq!(place("rac1", 19), None);
        assert_eq!(place("rac2", 27), None);
        // The numbers the game's table has no texts for.
        assert_eq!(place("rac3", 15), None);
        assert_eq!(place("rac3", 25), None);
        // Cut from the game, the online menu and an online map.
        for level in [0, 3, 41] {
            assert_eq!(place("rac4", level), None, "rac4 level {level}");
        }
        // Size Matters' menu, and its first map for two players.
        assert_eq!(place("rac5", 0), None);
        assert_eq!(place("rac5", 16), None);
    }
}
