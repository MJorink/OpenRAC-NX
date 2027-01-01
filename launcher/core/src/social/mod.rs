//! The launcher is the only social writer. The game reads and changes a versioned roster over its
//! inherited pipe, which offers neither raw signing nor raw TLS.
mod bridge;
mod details;
mod friends;
mod history;
mod homes;
mod indexer;
mod presence;
mod profile;
mod relocation;
mod shared;

use std::path::Path;
use std::time::{Duration, Instant};

use serde::{de::DeserializeOwned, Deserialize, Serialize};
use zeroize::Zeroize;

use crate::online::OnlineGame;
use crate::player::{hub::Hub, hub::STALE, key_bytes, random, Device, ProfileVisibility, Result};
use friends::{Person, PublicClan, Roster};
use homes::Local;
use profile::INVALID;

pub(crate) use homes::keep_lists;
pub(crate) use relocation::features;
pub(crate) use shared::{local, Shared};

impl Request {
    pub fn poll() -> Self {
        let mut request = Self::default();
        request.action = "poll".into();
        request
    }
}

pub(crate) fn forget_local(file: &Path, device: &str) -> Result<()> {
    let prefix = format!("player.social-{device}-");
    let dir = match file.parent().ok_or("failed")?.read_dir() {
        Ok(dir) => dir,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(()),
        Err(_) => return Err("failed".into()),
    };
    let mut result = Ok(());
    for entry in dir {
        let Ok(entry) = entry else {
            result = Err("failed".into());
            continue;
        };
        if entry.file_name().to_string_lossy().strip_prefix(prefix.as_str()).is_some_and(|id| key_bytes(id).is_ok()) {
            result = result.and(crate::player::remove_file(entry.path()));
        }
    }
    result
}

#[derive(Default, Deserialize)]
pub struct Request {
    pub(crate) action: String,
    #[serde(default)]
    value: String,
    #[serde(default)]
    extra: String,
    #[serde(default)]
    password: String,
    #[serde(default)]
    pub(crate) passphrase: String,
}

impl Drop for Request {
    fn drop(&mut self) {
        self.value.zeroize();
        self.extra.zeroize();
        self.password.zeroize();
        self.passphrase.zeroize();
    }
}

#[derive(Clone, Default, Serialize)]
pub struct View {
    root: String,
    name: String,
    now: u64,
    pub ready: u64,
    pub blocked: u64,
    pub recovered: u64,
    backup: bool,
    locked: bool,
    favourites: Vec<String>,
    recent: Vec<String>,
    players: Vec<history::Played>,
    voices: Vec<history::Voice>,
    devices: Vec<String>,
    indexer: String,
    roster: Roster,
}

impl View {
    pub fn visible(&self) -> bool {
        self.roster.visible
    }
}

#[derive(Default, Deserialize)]
struct Info {
    root: String,
    name: String,
    id: u32,
    version: u64,
    revision: u64,
    ready: u64,
    blocked: u64,
    recovered: u64,
    backup: String,
    hub: String,
    now: u64,
    profile: String,
    #[serde(default)]
    features: u32,
}

fn decode<T: DeserializeOwned>(text: &str) -> Result<T> {
    serde_json::from_str(text).map_err(|_| INVALID.into())
}

fn lookup(hub: &Hub<'_>, query: &str) -> Result<Info> {
    if query.is_empty() || query.len() > 64 || !query.bytes().all(|b| (32..=126).contains(&b)) {
        return Err("Enter a player name or account key.".into());
    }
    let info: Info = decode(&hub.ask(&format!("home:lookup:{query}"), "")?)?;
    key_bytes(&info.root)?;
    key_bytes(&info.hub)?;
    if info.name.is_empty()
        || info.name.len() > 16
        || info.now > 999_999_999_999
        || (query.len() == 64 && info.root != query)
    {
        return Err(INVALID.into());
    }
    Ok(info)
}

fn write(hub: &Hub<'_>, d: &Device, op: &str, version: u64, value: &str) -> Result<Roster> {
    let record = profile::command(d, op, version, value)?;
    let roster: Roster = decode(&hub.ask(&format!("home:{record}"), "")?)?;
    if !matches!(op, "poll" | "read" | "pulse") && roster.revision != version {
        return Err(INVALID.into());
    }
    Ok(roster)
}

fn read(hub: &Hub<'_>, d: &Device, op: &str, time: u64) -> Result<Roster> {
    write(hub, d, op, time, &hex::encode(random::<16>()?))
}

#[derive(Default)]
struct Session {
    batch: presence::Batch,
    view: Option<View>,
    activity: Option<(Instant, String)>,
    names: std::collections::BTreeMap<String, String>,
    /// Players without a name the hub was already asked about ([`history::find_names`]).
    asked: std::collections::BTreeSet<String>,
    file: std::path::PathBuf,
    pages: Vec<String>,
    generation: u32,
    roster: Option<Roster>,
    address: String,
    last: Option<(Instant, u64)>,
    pending: Option<Target>,
    /// The game that asks now.
    playing: OnlineGame,
}

/// The game server the player asked for last. The game reads it, shows the server's rules and goes
/// there.
#[derive(Clone)]
struct Target {
    /// One more at each opening, so the game follows each once, the same invitation twice too.
    serial: u64,
    address: String,
    code: Option<String>,
    /// The game it is in, when that is known. The other game does not follow it.
    game: Option<OnlineGame>,
    at: Instant,
}

/// How long the game may still follow a [`Target`]: as long as an invitation lasts.
const FOLLOW: Duration = Duration::from_secs(600);

impl Session {
    /// The game's Privacy switch is unavailable until the hub replies and the lists are unlocked.
    fn visibility(&self) -> ProfileVisibility {
        let unlocked = self.view.as_ref().is_some_and(|view| !view.locked);
        match self.roster.as_ref().filter(|_| unlocked) {
            Some(roster) if roster.visible => ProfileVisibility::Visible,
            Some(_) => ProfileVisibility::Invisible,
            None => ProfileVisibility::Unknown,
        }
    }

    /// How long ago the hub's answer was read. None before the first one.
    fn age(&self) -> Option<Duration> {
        self.last.map(|(at, _)| at.elapsed())
    }

    /// A copy to renew from the hub while the game keeps reading this one.
    fn fork(&self) -> Self {
        Self {
            batch: self.batch.clone(),
            view: self.view.clone(),
            activity: self.activity.clone(),
            names: self.names.clone(),
            asked: self.asked.clone(),
            file: self.file.clone(),
            roster: self.roster.clone(),
            address: self.address.clone(),
            last: self.last,
            pending: self.pending.clone(),
            ..Self::default()
        }
    }

    /// Takes what a renewed copy got from the hub. What the game has said meanwhile stays.
    fn adopt(&mut self, renewed: Self) {
        self.batch = renewed.batch;
        self.asked = renewed.asked;
        self.view = renewed.view;
        self.roster = renewed.roster;
        self.last = renewed.last;
        self.pending = renewed.pending;
    }

    /// The first serial is the time, so one a launcher gave before it was started again is not
    /// given twice.
    fn follow(&mut self, address: String, code: Option<String>, game: Option<OnlineGame>) {
        let serial = self.pending.as_ref().map_or_else(crate::index::now, |last| last.serial + 1);
        self.pending = Some(Target { serial, address, code, game, at: Instant::now() });
    }

    fn select(&mut self, hub: &Hub<'_>, file: &Path) {
        let address = crate::multiplayer::address(hub.host, hub.port);
        if self.address != address {
            *self = Self { address, pending: self.pending.take(), playing: self.playing, ..Self::default() };
        }
        self.file = file.to_owned();
    }

    /// A request or an answer from another player can change the record between reading it and
    /// writing to it. Such a change starts again from the new record.
    fn run(&mut self, hub: &Hub<'_>, d: &Device, file: &Path, req: &Request) -> Result<View> {
        const TRIES: usize = 3;
        let mut done = false;
        for _ in 1..TRIES {
            match self.attempt(hub, d, file, req, &mut done) {
                Err(error) if error == STALE && !done => {}
                result => return result,
            }
        }
        self.attempt(hub, d, file, req, &mut done)
    }

    /// `done` tells whether the hub took the change, which must not be sent twice.
    fn attempt(&mut self, hub: &Hub<'_>, d: &Device, file: &Path, req: &Request, done: &mut bool) -> Result<View> {
        let address = self.address.clone();
        let info = lookup(hub, &d.root)?;
        let path = homes::path(file, d, &info.hub);
        let mut local = Local::load(&path, d)?;
        let at = Instant::now();
        let action = req.action.as_str();
        let due = self.batch.due(at);
        let mut roster = if let Some((_, activity)) =
            self.activity.as_ref().filter(|(at, _)| due && info.features & 1 != 0 && at.elapsed().as_secs() < 90)
        {
            write(hub, d, "pulse", info.now, &format!("{},{}", hex::encode(random::<16>()?), activity))?
        } else {
            read(hub, d, if due { "poll" } else { "read" }, info.now)?
        };
        if info.revision < roster.revision {
            return Err(STALE.into());
        }
        if info.revision != roster.revision
            || roster.revision < local.revision
            || roster.blob < local.blob
            || roster.revision >= 1_000_000_000_000_000_000
        {
            return Err(INVALID.into());
        }
        if due {
            self.batch.sent(at);
        }
        self.last = Some((at, info.now));
        let mut homes = vec![address.clone()];
        let mut publish = info.profile.is_empty();
        if !publish {
            let (revision, name, endpoints) = profile::read(&info.profile, &d.root, local.profile)?;
            local.profile = revision;
            homes = endpoints;
            publish = name != info.name;
        } else if local.profile > 0 {
            return Err(INVALID.into());
        }
        if publish {
            let value = format!("{};{}", hex::encode(&info.name), homes.join(","));
            roster = write(hub, d, "profile", roster.revision + 1, &value)?;
            local.profile = roster.revision;
        }

        let mut locked = false;
        if roster.blob > local.blob {
            let blob = homes::fetch(hub, d, &info, &homes, &roster)?;
            let cleared = blob.is_clear();
            if let Err(error) = local.restore(&d.root, blob, roster.blob) {
                if matches!(action, "favourite" | "recent" | "forget" | "forgetRecent" | "voice" | "forgetPlayer") {
                    return Err(error);
                }
                locked = true;
            } else if cleared {
                self.names.clear();
                history::clear(file, d, &mut local.lists, info.now)?;
            }
        }
        let previous = local.lists.clone();
        match action {
            "refresh" | "poll" => {}
            // A friend's game invitation. One without a room code leads to the server's lobby.
            "open" => {
                let note = roster
                    .inbox
                    .iter()
                    .find(|m| m.kind == "join" && m.id == req.value.trim() && m.expires > info.now)
                    .ok_or("This invitation has expired.")?;
                let (address, code, game) = invitation(&note.text).ok_or(INVALID)?;
                let code = code.map(|c| c.to_ascii_uppercase());
                if code.as_ref().is_some_and(|c| !friends::is_room_code(c)) {
                    return Err(INVALID.into());
                }
                self.follow(crate::multiplayer::normalize(&address)?, code, game);
            }
            "voice" => local.lists.set_voice(&req.value, &req.extra)?,
            "forgetPlayer" => local.lists.players.retain(|p| p.root != req.value),
            "favourite" | "recent" | "forget" | "forgetRecent" => local.lists.update(action, &req.value)?,
            _ => {
                let value = friends::payload(hub, action, &req.value, &req.extra, info.now)?;
                roster = write(hub, d, action, roster.revision + 1, &value)?;
                *done = true;
            }
        }
        let devices = details::enrich(hub, d, &info, &mut roster, &mut local)?;
        local.origin = info.hub.clone();
        local.homes = homes;
        relocation::discover(d, &info, &mut local, &mut roster, due)?;
        let mut pending = Vec::new();
        if !locked {
            pending = history::merge(file, d, &mut local.lists, &roster, info.now, &self.names)?;
            history::find_names(hub, &mut local.lists, &mut self.asked);
            local.lists.sync(&roster);
            // Save the list key first. A lost acknowledgement can then be
            // reconciled from the authenticated record on the next read.
            if local.lists != previous {
                let ciphertext = local.encrypted(&d.root, roster.revision + 1)?;
                let updated = std::mem::replace(&mut local.lists, previous);
                local.save(&path, d)?;
                match write(hub, d, "blob", roster.revision + 1, &ciphertext) {
                    Ok(reply) => {
                        local.lists = updated;
                        roster.revision = reply.revision;
                        roster.blob = reply.blob;
                        roster.hash = reply.hash;
                        local.blob = roster.blob;
                    }
                    // The change itself is made. The next read sends the lists.
                    Err(error) if error == STALE && *done => {}
                    Err(error) => return Err(error),
                }
            }
        }
        local.revision = roster.revision;
        local.save(&path, d)?;
        if !locked {
            local.save(&homes::path(file, d, &address), d)?;
        }
        self.roster = Some(roster.clone());
        for item in pending {
            let _ = std::fs::remove_file(item);
        }
        let view = View {
            indexer: local.indexer.clone(),
            devices,
            players: if locked { Vec::new() } else { local.lists.players.clone() },
            voices: if locked { Vec::new() } else { local.lists.voices.clone() },
            root: d.root.clone(),
            name: info.name,
            now: info.now,
            ready: info.ready,
            blocked: info.blocked,
            recovered: info.recovered,
            backup: !info.backup.is_empty(),
            locked,
            favourites: if locked { Vec::new() } else { local.lists.favourites.clone() },
            recent: if locked { Vec::new() } else { local.lists.recent.clone() },
            roster,
        };
        self.view = Some(view.clone());
        Ok(view)
    }

    /// Read only the game's public columns. On a mutation the game supplies
    /// a numeric account, never a signed payload or a recovery operation.
    fn game(&mut self, d: &Device, request: &str) -> Result<String> {
        if request.len() > 1200 || !request.bytes().all(|b| b == b' ' || b.is_ascii_alphanumeric()) {
            return Err(INVALID.into());
        }
        let (host, port) = crate::multiplayer::endpoint(&self.address)?;
        let hub = Hub::new(&host, port);
        let (op, value) = request.split_once(' ').unwrap_or((request, ""));
        if op == "index2" || op == "rank2" {
            // The game chooses its ladder once, sometimes before the first poll has finished.
            let saved;
            let address = if let Some(view) = &self.view {
                &view.indexer
            } else {
                saved = Local::load(&homes::path(&self.file, d, &self.address), d)?;
                &saved.indexer
            };
            if op == "index2" {
                return Ok(format!("ok {}", u8::from(!address.is_empty())));
            }
            return indexer::rank(address, d, value, self.playing).map(|row| format!("ok {row}"));
        }
        if matches!(op, "social2" | "change2" | "activity2" | "met2") {
            return self.bridge(d, &hub, op, value).map(|s| format!("ok {s}"));
        }
        let roster = self.roster.as_ref().ok_or(INVALID)?;
        let live = self.last.is_some_and(|(at, _)| at.elapsed().as_secs() < 120);
        let reply = match op {
            "buddies" => rows(&roster.friends, live, 32),
            "blockKeys" => roster.blocks.iter().take(64).map(|p| p.root.as_str()).collect::<Vec<_>>().join(","),
            "ignored" => rows(&roster.blocks, false, 64),
            "clanSent" => roster.clan.as_ref().map(|c| rows(&c.invited, false, 32)).unwrap_or_default(),
            "bulletin" => roster
                .clan
                .as_ref()
                .filter(|c| !c.message.is_empty())
                .map(|c| format!("{} {}", c.message_id, hex::encode(&c.message)))
                .unwrap_or_default(),
            "post" | "edit" | "erase" => {
                let clan = roster.clan.as_ref().ok_or(INVALID)?;
                let (id, text) = if op == "erase" {
                    (value, "")
                } else if op == "post" {
                    ("", value)
                } else {
                    value.split_once(' ').ok_or(INVALID)?
                };
                if clan.leader != d.root
                    || (op == "post" && !clan.message.is_empty())
                    || (op != "post" && id.parse::<u32>().ok() != Some(clan.message_id))
                    || (op != "erase" && text.is_empty())
                    || text.len() > 398
                    || hex::decode(text).is_err()
                {
                    return Err(INVALID.into());
                }
                self.roster =
                    Some(write(&hub, d, "notice", roster.revision + 1, &format!("{},{text}", clan.message_id))?);
                String::new()
            }
            "clanName" | "clanId" => {
                let query = if op == "clanId" {
                    format!("#{}", value.parse::<u32>().map_err(|_| INVALID)?)
                } else {
                    String::from_utf8(hex::decode(value).map_err(|_| INVALID)?).map_err(|_| INVALID)?
                };
                if query.len() > 16 || !query.bytes().all(|b| (32..=126).contains(&b)) {
                    return Err(INVALID.into());
                }
                let clan: PublicClan = decode(&hub.ask(&format!("home:clan:{query}"), "")?)?;
                clan.row()
            }
            "challenges" if matches!(value, "0" | "1") => {
                let (at, now) = self.last.ok_or(INVALID)?;
                let time = now + at.elapsed().as_secs();
                roster
                    .clan
                    .iter()
                    .flat_map(|clan| &clan.matches)
                    .filter(|item| item.request.expires > time && item.request.accepted == (value == "1"))
                    .map(|item| {
                        format!("{} {} {} {}", item.request.id, item.request.from, item.request.to, item.opponent.row())
                    })
                    .collect::<Vec<_>>()
                    .join(",")
            }
            "challenge" | "agree" | "decline" | "cancelMatch" => {
                let id = value.parse::<u32>().map_err(|_| INVALID)?;
                let clan = roster.clan.as_ref().ok_or(INVALID)?;
                if d.root != clan.leader
                    || id == 0
                    || (op != "challenge" && !clan.matches.iter().any(|m| m.request.id == id))
                {
                    return Err(INVALID.into());
                }
                self.roster = Some(write(&hub, d, op, roster.revision + 1, value)?);
                String::new()
            }
            "members" => {
                let local = value.parse::<u32>().map_err(|_| INVALID)?;
                let mut members = roster.clan.as_ref().map(|c| c.members.clone()).unwrap_or_default();
                for member in &mut members {
                    if member.root == d.root {
                        member.id = local;
                    }
                }
                rows(&members, false, 32)
            }
            // A friend's current game invitation ("address code") names this room on the game
            // server the game is on (hex "host:port", checked before the code): the game joins it
            // by route 2 (invitation). The answer is one bit, never the address.
            "invited" => {
                let (code, server) = value.split_once(' ').unwrap_or((value, ""));
                if code.is_empty() || code.len() > 32 {
                    return Err(INVALID.into());
                }
                let server = if server.is_empty() { None } else { Some(game_endpoint(server)?) };
                let found = roster.inbox.iter().any(|m| {
                    m.kind == "join"
                        && self.last.is_some_and(|(at, now)| m.expires > now + at.elapsed().as_secs())
                        && invitation(&m.text).is_some_and(|(address, room, game)| {
                            game == Some(self.playing)
                                && server.as_ref().is_none_or(|s| same_endpoint(&address, s))
                                && room.is_some_and(|room| room.eq_ignore_ascii_case(code))
                        })
                });
                u8::from(found).to_string()
            }
            // Where the player asked to go: "SERIAL ADDRESS" or "SERIAL ADDRESS CODE".
            "invitation" if request == op => self
                .pending
                .as_ref()
                .filter(|t| t.at.elapsed() <= FOLLOW && t.game.is_none_or(|game| game == self.playing))
                .map(|t| [&t.serial.to_string(), &t.address, t.code.as_deref().unwrap_or_default()].join(" "))
                .unwrap_or_default()
                .trim_end()
                .to_owned(),
            "clanInbox" => roster
                .inbox
                .iter()
                .filter(|m| {
                    m.kind == "clanInvite"
                        && self.last.is_some_and(|(at, now)| m.expires > now + at.elapsed().as_secs())
                })
                .map(|m| format!("{} 0 {}", note_id(&m.id), hex::encode(&m.text)))
                .collect::<Vec<_>>()
                .join(","),
            "acceptClan" | "dismissClan" => {
                let id = value.parse::<u32>().map_err(|_| INVALID)?;
                let mut notes = roster.inbox.iter().filter(|m| m.kind == "clanInvite" && note_id(&m.id) == id);
                let note = notes.next().ok_or(INVALID)?;
                if notes.next().is_some() {
                    return Err(INVALID.into());
                }
                let action = if op == "acceptClan" { "accept" } else { "dismiss" };
                self.roster = Some(write(&hub, d, action, roster.revision + 1, &note.id)?);
                String::new()
            }
            "clanInfo" => roster
                .clan
                .as_ref()
                .and_then(|c| {
                    let leader = c.members.iter().find(|p| p.root == c.leader)?;
                    Some(format!(
                        "{} {} {} {} {}",
                        c.id,
                        leader.id,
                        hex::encode(&c.name),
                        hex::encode(&leader.name),
                        u8::from(c.leader == d.root)
                    ))
                })
                .unwrap_or_default(),
            "lookup" => {
                let name = String::from_utf8(hex::decode(value).map_err(|_| INVALID)?).map_err(|_| INVALID)?;
                let info = lookup(&hub, &name)?;
                format!("{} {}", info.id, hex::encode(info.name))
            }
            "invite" | "revoke" | "block" | "unblock" | "clanInvite" | "withdraw" | "kick" | "leader" | "disband"
            | "clan" => {
                let arg = match op {
                    "clan" => String::from_utf8(hex::decode(value).map_err(|_| INVALID)?).map_err(|_| INVALID)?,
                    "disband" if roster.clan.as_ref().is_some_and(|c| c.id.to_string() == value) => String::new(),
                    "disband" => return Err(INVALID.into()),
                    _ => {
                        let id = value.parse::<u32>().map_err(|_| INVALID)?;
                        if id == 0 {
                            return Err(INVALID.into());
                        }
                        if let Some(found) = roster
                            .friends
                            .iter()
                            .chain(&roster.blocks)
                            .chain(roster.clan.iter().flat_map(|c| c.members.iter().chain(&c.invited)))
                            .find(|p| p.id == id)
                        {
                            found.root.clone()
                        } else {
                            lookup(&hub, &format!("#{id}"))?.root
                        }
                    }
                };
                let (at, now) = self.last.ok_or(INVALID)?;
                let payload = friends::payload(&hub, op, &arg, "", now + at.elapsed().as_secs())?;
                let updated = write(&hub, d, op, roster.revision + 1, &payload)?;
                let id = updated.clan.as_ref().map_or(0, |c| c.id);
                self.roster = Some(updated);
                id.to_string()
            }
            _ => return Err(INVALID.into()),
        };
        if reply.len() > 8000 || reply.contains(['\n', '\r']) {
            return Err(INVALID.into());
        }
        Ok(format!("ok {reply}"))
    }
}

// A native invitation id is signed 32-bit. Resolve it against the current
// inbox and refuse ambiguous matches before signing the full 256-bit hash.
fn note_id(hash: &str) -> u32 {
    hash.get(..7).and_then(|s| u32::from_str_radix(s, 16).ok()).unwrap_or(0) + 1
}

// A game invitation carries "address code game", hex-encoded on the wire. The code and the game are
// optional: a code without a game is from before Deadlocked, so for Up Your Arsenal.
fn invitation(text: &str) -> Option<(String, Option<String>, Option<OnlineGame>)> {
    let plain = hex::decode(text).ok().and_then(|b| String::from_utf8(b).ok()).unwrap_or_else(|| text.to_owned());
    let mut parts = plain.split_whitespace().collect::<Vec<_>>();
    let game = parts.last().and_then(|last| OnlineGame::ALL.into_iter().find(|game| game.id() == *last));
    if game.is_some() {
        parts.pop();
    }
    match parts[..] {
        [address] => Some((address.into(), None, game)),
        [address, code] => Some((address.into(), Some(code.into()), game.or(Some(OnlineGame::Rac3)))),
        _ => None,
    }
}

// The game names its server in lowercase hex ("host:port" or "[v6]:port").
fn game_endpoint(hex_text: &str) -> Result<(String, u16)> {
    let text = String::from_utf8(hex::decode(hex_text).map_err(|_| INVALID)?).map_err(|_| INVALID)?;
    crate::multiplayer::endpoint(&text)
}

// The exact endpoint: the same host (case and IPv6 spelling normalized) and port.
fn same_endpoint(address: &str, server: &(String, u16)) -> bool {
    crate::multiplayer::endpoint(address).is_ok_and(|e| &e == server)
}

// The game holds 32 friends or invitations and 64 blocks.
fn rows(list: &[Person], live: bool, most: usize) -> String {
    list.iter()
        .filter(|p| p.id > 0)
        .take(most)
        .map(|p| format!("{} {} {}", p.id, u8::from(live && p.online), hex::encode(&p.name)))
        .collect::<Vec<_>>()
        .join(",")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn game_pipe_exposes_only_native_rows_and_expires_cached_presence() {
        let d = Device::new("01".repeat(32)).unwrap();
        let mut session = Session {
            address: "localhost:7177".into(),
            last: Some((Instant::now(), 100)),
            roster: Some(Roster {
                blocks: vec![
                    Person {
                        root: "ab".repeat(32),
                        name: "Hidden".into(),
                        id: 8,
                        since: 0,
                        online: true,
                        activity: None,
                        verified: false,
                    };
                    65
                ],
                friends: vec![Person {
                    root: "02".repeat(32),
                    name: "Nick".into(),
                    id: 9,
                    since: 10,
                    online: true,
                    activity: None,
                    verified: false,
                }],
                ..Default::default()
            }),
            ..Default::default()
        };
        assert_eq!(session.game(&d, "blockKeys").unwrap(), format!("ok {}", vec!["ab".repeat(32); 64].join(",")));
        assert_eq!(session.game(&d, "buddies").unwrap(), "ok 9 1 4e69636b");
        session.last = Some((Instant::now() - Duration::from_secs(120), 100));
        assert_eq!(session.game(&d, "buddies").unwrap(), "ok 9 0 4e69636b");
        for denied in
            ["export", "approve", "visible 1", "backup", "cancel", "join 1", "invite 0", "clanInfo arbitrary\nexport"]
        {
            assert!(session.game(&d, denied).is_err(), "{denied}");
        }
    }

    #[test]
    fn game_pipe_answers_only_whether_a_current_invitation_names_the_room() {
        let d = Device::new("01".repeat(32)).unwrap();
        let from = Person {
            root: "02".repeat(32),
            name: "Nick".into(),
            id: 9,
            since: 10,
            online: true,
            activity: None,
            verified: false,
        };
        let note = |text: &str, expires| friends::Note {
            from: from.clone(),
            id: "ab".repeat(32),
            kind: "join".into(),
            text: text.into(),
            expires,
        };
        let mut session = Session {
            address: "localhost:7177".into(),
            last: Some((Instant::now(), 100)),
            roster: Some(Roster {
                inbox: vec![
                    note(&hex::encode("game.example.org:7770 ABCD"), 700),
                    note("other.test:7770", 700),
                    note(&hex::encode("game.example.org:7770 XYZ789 rac4"), 700),
                ],
                ..Default::default()
            }),
            ..Default::default()
        };
        assert_eq!(session.game(&d, "invited ABCD").unwrap(), "ok 1");
        assert_eq!(session.game(&d, "invited abcd").unwrap(), "ok 1");
        assert_eq!(session.game(&d, "invited WXYZ").unwrap(), "ok 0");
        assert!(session.game(&d, "invited").is_err());

        // The game names its server: the invitation must name that exact endpoint.
        let here = hex::encode("GAME.example.org:7770");
        assert_eq!(session.game(&d, &format!("invited ABCD {here}")).unwrap(), "ok 1");
        let elsewhere = hex::encode("game.example.org:7771");
        assert_eq!(session.game(&d, &format!("invited ABCD {elsewhere}")).unwrap(), "ok 0");
        assert!(session.game(&d, "invited ABCD zz").is_err());

        // A room on the same server in the other game cannot select the invitation route.
        assert_eq!(session.game(&d, &format!("invited XYZ789 {here}")).unwrap(), "ok 0");
        session.playing = OnlineGame::Rac4;
        assert_eq!(session.game(&d, &format!("invited ABCD {here}")).unwrap(), "ok 0");
        assert_eq!(session.game(&d, &format!("invited XYZ789 {here}")).unwrap(), "ok 1");
        session.playing = OnlineGame::Rac3;

        session.last = Some((Instant::now() - Duration::from_secs(600), 100));
        assert_eq!(session.game(&d, "invited ABCD").unwrap(), "ok 0");
    }

    #[test]
    fn an_invitation_without_a_code_names_only_its_server() {
        assert_eq!(invitation(&hex::encode("[::1]:7770")), Some(("[::1]:7770".into(), None, None)));
        assert_eq!(
            invitation(&hex::encode("game.test:7770 ABC234")),
            Some(("game.test:7770".into(), Some("ABC234".into()), Some(OnlineGame::Rac3)))
        );
        assert_eq!(invitation(&hex::encode("game.test:7770 ABC234 extra")), None);
        assert_eq!(
            invitation(&hex::encode("game.test:7770 ABC234 rac4")),
            Some(("game.test:7770".into(), Some("ABC234".into()), Some(OnlineGame::Rac4)))
        );
        assert_eq!(
            invitation(&hex::encode("game.test:7770 rac4")),
            Some(("game.test:7770".into(), None, Some(OnlineGame::Rac4)))
        );
        assert_eq!(invitation(&hex::encode("rac4")), None);
        assert!(same_endpoint("[0:0::1]:7770", &("::1".into(), 7770)));
        assert!(!same_endpoint("game.test", &("game.test".into(), 7771)));
    }
}
