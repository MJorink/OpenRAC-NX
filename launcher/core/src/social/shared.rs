//! One session for the launcher's page and the game it started.
//!
//! The game reads the launcher's copy of the friends list on its own thread, so a reading must
//! never wait for the hub. What changes the copy takes turns; a renewal works on a copy of its
//! own and puts the finished result in the session.
use super::{Device, Hub, Request, Result, Session, View};
use crate::online::OnlineGame;
use crate::player::ProfileVisibility;
use std::sync::{Arc, Mutex, OnceLock, Weak};
use std::time::{Duration, Instant};

/// How old the copy may get before a game's reading renews it from the hub. The game reads every
/// ten seconds in its online screens, and twice a minute in play.
const RENEW: Duration = Duration::from_secs(8);

#[derive(Default)]
pub(crate) struct Shared {
    /// Held by whoever changes the copy. It says when a game last had it renewed.
    turn: Mutex<Option<Instant>>,
    session: Mutex<Session>,
    /// The last setting the hub confirmed. Unknown before the first one.
    visibility: Mutex<ProfileVisibility>,
    on_visibility: OnceLock<Box<dyn Fn() + Send + Sync>>,
}

/// These commands only use the current copy, including its frozen pages and queued game activity.
pub(crate) fn local(command: &str) -> bool {
    matches!(
        command.split(' ').next().unwrap_or_default(),
        "social2"
            | "met2"
            | "activity2"
            | "index2"
            | "buddies"
            | "blockKeys"
            | "ignored"
            | "clanSent"
            | "bulletin"
            | "clanInbox"
            | "clanInfo"
            | "challenges"
            | "members"
            | "invited"
            | "invitation"
    )
}

impl Shared {
    /// Tells the desk when a writer or a background poll learns a new privacy setting.
    pub(crate) fn on_visibility(&self, tell: impl Fn() + Send + Sync + 'static) {
        self.on_visibility.get_or_init(|| Box::new(tell));
    }

    /// Returns the last confirmation even while a writer is waiting for the hub.
    pub(crate) fn visibility(&self) -> ProfileVisibility {
        self.visibility.lock().map_or(ProfileVisibility::Unknown, |value| *value)
    }

    /// The desk reads the current setting in the callback, after the writer lets go of the lock.
    fn set_visibility(&self, visibility: ProfileVisibility) {
        let Ok(mut previous) = self.visibility.lock() else { return };
        if *previous == visibility {
            return;
        }
        *previous = visibility;
        drop(previous);
        if let Some(tell) = self.on_visibility.get() {
            tell();
        }
    }

    /// A failed poll keeps a player who was confirmed visible shown through a short outage.
    fn poll_failed(&self) {
        if self.visibility() != ProfileVisibility::Visible {
            self.set_visibility(ProfileVisibility::Unknown);
        }
    }

    /// The game can ask for the saved ranking hub as soon as the account is ready.
    pub(crate) fn prepare(&self, address: &str, file: &std::path::Path) {
        if let Ok(mut session) = self.session.lock() {
            if session.address.is_empty() {
                session.address = address.to_owned();
                session.file = file.to_owned();
            }
        }
    }

    /// The writer has the turn. Keep serving the last complete copy until the new one is ready.
    fn update<T>(&self, mut copy: Session, change: impl FnOnce(&mut Session) -> Result<T>) -> Result<T> {
        let previous = copy.names.clone();
        let result = change(&mut copy)?;
        let mut session = self.session.lock().map_err(|_| "Restart the launcher.")?;
        if !previous.is_empty() && copy.names.is_empty() {
            // Clearing history must leave names reported by the game during the update alone.
            session.names.retain(|key, name| previous.get(key) != Some(name));
        }
        session.adopt(copy);
        let visibility = session.visibility();
        drop(session);
        self.set_visibility(visibility);
        Ok(result)
    }

    /// The launcher's own page: it waits for the hub.
    pub(crate) fn run(&self, hub: &Hub<'_>, d: &Device, file: &std::path::Path, request: &Request) -> Result<View> {
        const POISONED: &str = "Restart the launcher.";
        let _turn = self.turn.lock().map_err(|_| POISONED)?;
        let copy = {
            let mut session = self.session.lock().map_err(|_| POISONED)?;
            // Remember where to retry even if the first lookup fails.
            session.select(hub, file);
            session.fork()
        };
        self.update(copy, |copy| copy.run(hub, d, file, request)).inspect_err(|_| self.poll_failed())
    }

    /// Answers the game. None refuses the request without a reason.
    pub(crate) fn game(self: &Arc<Self>, device: &Weak<Device>, command: &str, game: OnlineGame) -> Option<String> {
        let response = if local(command) {
            let d = device.upgrade()?;
            let mut session = self.session.lock().ok()?;
            session.playing = game;
            session.game(&d, command)
        } else {
            let read = matches!(command.split(' ').next()?, "rank2" | "clanName" | "clanId" | "lookup");
            let _turn = if read { None } else { Some(self.turn.lock().ok()?) };
            // Do not keep the signer's weak reference usable after a lock or a revocation.
            let d = device.upgrade()?.as_ref().clone();
            let mut copy = self.session.lock().ok()?.fork();
            copy.playing = game;
            if read {
                copy.game(&d, command)
            } else {
                self.update(copy, |copy| copy.game(&d, command)).inspect_err(|_| {
                    // A lost reply to Invisible must never leave a visible status behind.
                    if command.starts_with("change2 visible ") && self.visibility() == ProfileVisibility::Visible {
                        self.set_visibility(ProfileVisibility::Unknown);
                    }
                })
            }
        }
        .unwrap_or_else(|_| "refused".into());
        if command == "social2 0 0" && self.stale() {
            let (shared, device) = (self.clone(), device.clone());
            std::thread::spawn(move || {
                if let Some(d) = device.upgrade().map(|key| key.as_ref().clone()) {
                    shared.renew(&d);
                }
            });
        }
        Some(response)
    }

    /// Whether it is time for a renewal and nobody is changing the copy already.
    fn stale(&self) -> bool {
        self.turn.try_lock().is_ok_and(|turn| turn.is_none_or(|at| at.elapsed() >= RENEW))
            && self.session.lock().is_ok_and(|session| {
                // Without a file the launcher has not asked for this player yet.
                !session.file.as_os_str().is_empty() && session.age().is_none_or(|age| age >= RENEW)
            })
    }

    /// Renews the copy from the hub. A failure leaves it as it is, for the next reading to try.
    fn renew(&self, d: &Device) {
        let Ok(mut turn) = self.turn.try_lock() else { return };
        if turn.is_some_and(|at| at.elapsed() < RENEW) {
            return;
        }
        let Ok(copy) = self.session.lock().map(|session| session.fork()) else { return };
        let Ok((host, port)) = crate::multiplayer::endpoint(&copy.address) else { return };
        *turn = Some(Instant::now());
        let file = copy.file.clone();
        if self.update(copy, |copy| copy.run(&Hub::new(&host, port), d, &file, &Request::poll())).is_err() {
            self.poll_failed();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::player::hub::{with_peer, STALE};
    use crate::social::{profile, Roster, FOLLOW};

    /// A session whose copy was read from the hub `age` seconds ago.
    fn shared(age: u64) -> Arc<Shared> {
        let session = Session {
            address: "hub:7177".into(),
            file: "player.key".into(),
            view: Some(View { name: "Nick".into(), ..Default::default() }),
            roster: Some(Roster::default()),
            last: Instant::now().checked_sub(Duration::from_secs(age)).map(|at| (at, 100)),
            ..Default::default()
        };
        Arc::new(Shared { session: Mutex::new(session), ..Default::default() })
    }

    /// The hub's answers to a new player, with a clan invitation and five game invitations in the inbox.
    fn hub(d: &Device) -> impl FnMut(&str) -> Result<String> {
        let root = d.root.clone();
        move |request: &str| {
            if request == format!("home:lookup:{root}") {
                return Ok(serde_json::json!({"root":root,"name":"Nick","id":3,"version":1,"revision":0,"policy":0,
                    "candidate":"","ready":0,"blocked":0,"recovered":0,"backup":"","hub":"04".repeat(32),"now":100,
                    "profile":"","features":0})
                .to_string());
            }
            let (op, version, _) = profile::verify(request.strip_prefix("home:").unwrap(), &root)?;
            let mut roster = serde_json::to_value(Roster::default()).unwrap();
            roster["revision"] = if op == "poll" || op == "read" { 0.into() } else { version.into() };
            roster["inbox"] = serde_json::json!([{"from":{"root":"02".repeat(32),"name":"Sam","id":9,"since":0,
                "online":true},"id":"ab".repeat(32),"kind":"clanInvite","text":"Rangers","expires":700},
                join("cd", "Game.example.org abc234", 700), join("ef", "[0::1]:7780", 700),
                join("12", "game.example.org ABC234", 100), join("34", "game.example.org ABC10", 700),
                join("78", "game.example.org ABC234 rac4", 700)]);
            Ok(roster.to_string())
        }
    }

    /// A friend's game invitation in the inbox.
    fn join(id: &str, place: &str, expires: u64) -> serde_json::Value {
        serde_json::json!({"from":{"root":"02".repeat(32),"name":"Sam","id":9,"since":0,"online":true},
            "id":id.repeat(32),"kind":"join","text":hex::encode(place),"expires":expires})
    }

    #[test]
    fn the_game_gets_each_opening_once_and_where_it_leads() {
        let dir = tempfile::tempdir().unwrap();
        let d = Arc::new(Device::new("01".repeat(32)).unwrap());
        let shared = Arc::new(Shared::default());
        // The hub above answers as to a new player, so each request starts from an empty folder.
        let folders = std::cell::Cell::new(0);
        let file = || {
            folders.set(folders.get() + 1);
            let folder = dir.path().join(folders.get().to_string());
            std::fs::create_dir(&folder).unwrap();
            folder.join("player.key")
        };
        with_peer(Box::new(hub(&d)), || {
            let run = |host: &str, action: &str, value: &str| {
                let mut request = Request::poll();
                request.action = action.into();
                request.value = value.into();
                shared.run(&Hub::new(host, 7177), &d, &file(), &request).map(drop)
            };
            let asks = |command: &str| shared.game(&Arc::downgrade(&d), command, OnlineGame::Rac3).unwrap();
            let target = || {
                let answer = asks("invitation");
                let (serial, place) = answer.strip_prefix("ok ").unwrap().split_once(' ').unwrap();
                (serial.parse::<u64>().unwrap(), place.to_owned())
            };
            run("hub", "poll", "").unwrap();
            assert_eq!(asks("invitation"), "ok ");

            run("hub", "open", &"cd".repeat(32)).unwrap();
            let (first, place) = target();
            assert_eq!(place, "game.example.org:7770 ABC234");
            run("hub", "open", &"cd".repeat(32)).unwrap();
            assert_eq!(target(), (first + 1, place), "the same invitation again is another opening");
            run("hub", "open", &"ef".repeat(32)).unwrap();
            assert_eq!(target(), (first + 2, "[::1]:7780".into()));
            run("hub", "open", &"ef".repeat(32)).unwrap();
            let chosen = (first + 3, "[::1]:7780".to_owned());
            assert_eq!(target(), chosen);

            // An expired, unknown, misspelt or other kind of note leads nowhere.
            for (action, value) in [
                ("open", "12".repeat(32)),
                ("open", "56".repeat(32)),
                ("open", "34".repeat(32)),
                ("open", "ab".repeat(32)),
            ] {
                assert!(run("hub", action, &value).is_err(), "{action} {value}");
            }
            assert_eq!(target(), chosen);

            // Only the game an invitation names follows it.
            let deadlocked = || shared.game(&Arc::downgrade(&d), "invitation", OnlineGame::Rac4).unwrap();
            assert_eq!(deadlocked(), format!("ok {} {}", chosen.0, chosen.1), "a server alone is for either game");
            run("hub", "open", &"78".repeat(32)).unwrap();
            assert_eq!(asks("invitation"), "ok ");
            assert_eq!(deadlocked(), format!("ok {} game.example.org:7770 ABC234", first + 4));
            run("hub", "open", &"ef".repeat(32)).unwrap();
            let chosen = (first + 5, chosen.1);

            shared.session.lock().unwrap().file = file();
            let before = shared.session.lock().unwrap().last;
            shared.renew(&d);
            assert_ne!(shared.session.lock().unwrap().last, before);
            assert_eq!(target(), chosen, "a renewal keeps it");
            run("other-hub", "poll", "").unwrap();
            assert_eq!(target(), chosen, "so does another hub");
            for bad in ["invitation 1", "invitation ", "invitation 686f7374"] {
                assert_eq!(asks(bad), "refused", "{bad}");
            }
            let old = Instant::now().checked_sub(FOLLOW + Duration::from_secs(1)).unwrap();
            shared.session.lock().unwrap().pending.as_mut().unwrap().at = old;
            assert_eq!(asks("invitation"), "ok ");
            run("other-hub", "open", &"ef".repeat(32)).unwrap();
            assert_eq!(target(), (first + 6, "[::1]:7780".into()));
        });
    }

    #[test]
    fn an_old_copy_is_renewed_and_a_young_one_kept() {
        let dir = tempfile::tempdir().unwrap();
        let d = Device::new("01".repeat(32)).unwrap();
        let old = shared(9);
        old.session.lock().unwrap().file = dir.path().join("player.key");
        assert!(old.stale());
        assert!(!shared(1).stale());
        assert_eq!(old.session.lock().unwrap().game(&d, "clanInbox").unwrap(), "ok ");
        with_peer(Box::new(hub(&d)), || old.renew(&d));
        assert!(old.session.lock().unwrap().game(&d, "clanInbox").unwrap().ends_with(&hex::encode("Rangers")));
        assert!(!old.stale());
    }

    /// Accepts a request at a hub whose record moves on by itself. `moves` are the numbers of the
    /// asks before which it does. Returns the result and the changes the hub took.
    fn accept_while_it_moves(moves: &[u32]) -> (Result<View>, Vec<String>) {
        let dir = tempfile::tempdir().unwrap();
        let d = Device::new("01".repeat(32)).unwrap();
        let (root, moves) = (d.root.clone(), moves.to_vec());
        let mut answer = hub(&d);
        let (mut asks, mut revision) = (0, 0);
        let taken = std::rc::Rc::new(std::cell::RefCell::new(Vec::new()));
        let log = taken.clone();
        let peer = move |request: &str| {
            asks += 1;
            revision += u64::from(moves.contains(&asks));
            let mut reply: serde_json::Value = serde_json::from_str(&answer(request)?).unwrap();
            if let Some(record) = request.strip_prefix("home:").filter(|r| !r.starts_with("lookup")) {
                let (op, version, _) = profile::verify(record, &root)?;
                if op != "poll" && op != "read" {
                    if version != revision + 1 {
                        return Err(STALE.into());
                    }
                    revision = version;
                    log.borrow_mut().push(op.to_owned());
                }
            }
            reply["revision"] = revision.into();
            Ok(reply.to_string())
        };
        let mut request = Request::poll();
        request.action = "accept".into();
        request.value = "ab".repeat(32);
        let file = dir.path().join("player.key");
        let mut result = Err(String::new());
        crate::saves::with_data_home(dir.path(), || {
            with_peer(Box::new(peer), || {
                result = Shared::default().run(&Hub::new("hub", 7177), &d, &file, &request);
            });
        });
        (result, taken.take())
    }

    #[test]
    fn an_accept_survives_a_change_by_somebody_else() {
        // Asks: lookup, poll, profile, accept. Then the lists.
        for moves in [&[][..], &[2], &[3], &[4], &[2, 5]] {
            let (result, taken) = accept_while_it_moves(moves);
            assert!(result.is_ok(), "{moves:?}: {:?}", result.err());
            assert_eq!(taken.iter().filter(|op| *op == "accept").count(), 1, "{moves:?}: {taken:?}");
        }
    }

    #[test]
    fn an_accept_gives_up_on_a_record_that_never_rests() {
        let (result, taken) = accept_while_it_moves(&(1..60).collect::<Vec<_>>());
        assert_eq!(result.err().as_deref(), Some(STALE));
        assert!(!taken.contains(&"accept".to_owned()));
    }

    #[test]
    fn a_renewal_that_fails_leaves_the_copy_and_waits() {
        let d = Device::new("01".repeat(32)).unwrap();
        let old = shared(9);
        with_peer(Box::new(|_| Err("The hub is offline.".into())), || old.renew(&d));
        assert!(old.session.lock().unwrap().roster.is_some());
        assert!(!old.stale(), "the next attempt waits its time");
    }

    #[test]
    fn a_hub_that_was_down_at_the_start_is_asked_again() {
        let dir = tempfile::tempdir().unwrap();
        let (d, file) = (Device::new("01".repeat(32)).unwrap(), dir.path().join("player.key"));
        let shared = Shared::default();
        assert!(!shared.stale(), "the launcher has not asked yet");
        let first = Hub::new("hub", 7177);
        with_peer(Box::new(|_| Err("The hub is offline.".into())), || {
            assert!(shared.run(&first, &d, &file, &Request::poll()).is_err());
        });
        assert_eq!(shared.visibility(), ProfileVisibility::Unknown);
        shared.set_visibility(ProfileVisibility::Visible);
        shared.poll_failed();
        assert_eq!(shared.visibility(), ProfileVisibility::Visible);
        assert!(shared.stale());
        crate::saves::with_data_home(dir.path(), || {
            with_peer(Box::new(hub(&d)), || shared.renew(&d));
        });
        assert_eq!(shared.visibility(), ProfileVisibility::Invisible);
        assert!(shared.session.lock().unwrap().roster.is_some());
    }

    #[test]
    fn the_first_index_read_uses_the_devices_saved_choice_for_this_home() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("player.key");
        let device = Arc::new(Device::new("ab".repeat(32)).unwrap());
        let path = crate::social::homes::path(&file, &device, "hub:7177");
        let mut local = crate::social::Local::load(&path, &device).unwrap();
        local.indexer = "rank:7177".into();
        local.save(&path, &device).unwrap();
        for (address, result) in [("hub:7177", "ok 1"), ("other:7177", "ok 0")] {
            let shared = Arc::new(Shared::default());
            shared.prepare(address, &file);
            assert_eq!(shared.game(&Arc::downgrade(&device), "index2", OnlineGame::Rac3).unwrap(), result);
        }
    }

    #[test]
    fn foreground_refresh_serves_the_cached_index_and_preserves_new_activity() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("player.key");
        let device = Arc::new(Device::new("ab".repeat(32)).unwrap());
        let session = shared(9);
        session.session.lock().unwrap().view.as_mut().unwrap().indexer = "hub:7177".into();
        let reader = session.clone();
        let weak = Arc::downgrade(&device);
        let mut answer = hub(&device);
        let peer = move |request: &str| {
            assert!(reader.session.try_lock().is_ok());
            let ask = |text| reader.game(&weak, text, OnlineGame::Rac3).unwrap();
            assert_eq!(ask("index2"), "ok 1");
            assert_eq!(ask("activity2 4c6f626279 0 0 0 0 0"), "ok ");
            answer(request)
        };
        crate::saves::with_data_home(dir.path(), || {
            with_peer(Box::new(peer), || {
                session.run(&Hub::new("hub", 7177), &device, &file, &Request::poll()).unwrap();
            });
        });
        assert!(session.session.lock().unwrap().activity.is_some());
        assert_eq!(session.game(&Arc::downgrade(&device), "index2", OnlineGame::Rac3).unwrap(), "ok 0");
    }

    #[test]
    fn a_game_reads_while_the_copy_is_being_changed() {
        let d = Arc::new(Device::new("ab".repeat(32)).unwrap());
        let shared = shared(9);
        let _changing = shared.turn.lock().unwrap();
        let answer = shared.game(&Arc::downgrade(&d), "buddies", OnlineGame::Rac3).unwrap();
        assert_eq!(answer, "ok ");
        assert!(!local("change2 invite 426f62 0") && !local("disband 3") && local("social2 0 0"));
    }
}
