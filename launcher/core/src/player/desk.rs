//! The desk where a game asks about the player's profile. It answers at once from what it knows, and
//! whatever needs the hub runs beside it: the game waits for no network.
//!
//! One line answers `state`, its fields apart by spaces, texts in hex and "0" for an empty one:
//! PHASE BUSY SERIAL RESULT NAME TAG CODED OTHERS SITE NETWORK. SERIAL grows with every finished
//! step, and RESULT is "ok" or the word for what went wrong with the last (`account.rs`).
use std::path::Path;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, TryLockError, Weak};

use zeroize::Zeroizing;

use super::account::{Phase, Player, View};
use super::{Device, Result};
use crate::online::OnlineGame;
use crate::social::{Request, Shared};

/// The longest text a step takes: 24 recovery words and a passphrase of their own.
const TEXT: usize = 255;

/// What the launcher knows about the profile's privacy, without identifying the player.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, serde::Serialize, ts_rs::TS)]
#[serde(rename_all = "camelCase")]
pub enum ProfileVisibility {
    Guest,
    Visible,
    Invisible,
    Locked,
    /// The launcher is opening a saved profile.
    #[default]
    Checking,
    /// The hub did not confirm the setting.
    Unknown,
}

type Visibility = Box<dyn Fn(ProfileVisibility) + Send + Sync>;

/// What the game reads, whatever a step is doing.
#[derive(Default)]
struct Shown {
    view: View,
    device: Option<Arc<Device>>,
    social: Arc<Shared>,
    file: std::path::PathBuf,
    busy: bool,
    serial: u32,
    result: String,
}

impl Shown {
    /// Keeps each queued change with the device and the friends list that the player saw.
    fn social(&self) -> Option<(Arc<Shared>, Weak<Device>)> {
        Some((self.social.clone(), Arc::downgrade(self.device.as_ref()?)))
    }

    /// Only a guest can share activity without a reply from the hub.
    fn visibility(&self) -> ProfileVisibility {
        match self.view.phase {
            Phase::Empty => ProfileVisibility::Guest,
            Phase::Locked => ProfileVisibility::Locked,
            Phase::Opening => ProfileVisibility::Checking,
            Phase::Ready | Phase::Unnamed => self.social.visibility(),
        }
    }
}

#[derive(Default)]
pub struct Desk {
    player: Mutex<Player>,
    shown: Mutex<Shown>,
    visibility: Mutex<Option<Visibility>>,
}

/// A step the game asked for.
struct Step {
    name: String,
    first: Zeroizing<String>,
    second: Zeroizing<String>,
}

fn hexed(text: &str) -> String {
    if text.is_empty() {
        "0".into()
    } else {
        hex::encode(text)
    }
}

fn plain(field: Option<&str>) -> Option<Zeroizing<String>> {
    let Some(field) = field.filter(|field| *field != "0") else { return Some(Zeroizing::default()) };
    let bytes = Zeroizing::new(hex::decode(field).ok()?);
    let text = std::str::from_utf8(&bytes).ok()?;
    if bytes.len() > TEXT || text.chars().any(char::is_control) {
        return None;
    }
    Some(Zeroizing::new(text.to_owned()))
}

impl Step {
    /// Reads "NAME", "NAME HEX" or "NAME HEX HEX".
    fn read(command: &str) -> Option<Self> {
        let mut fields = command.split(' ');
        let name = fields.next()?.to_owned();
        let step = Self { name, first: plain(fields.next())?, second: plain(fields.next())? };
        fields.next().is_none().then_some(step)
    }

    fn known(&self) -> bool {
        matches!(
            self.name.as_str(),
            "refresh"
                | "create"
                | "adopt"
                | "restore"
                | "unlock"
                | "rename"
                | "website"
                | "approve"
                | "decline"
                | "others"
                | "leave"
                | "delete"
        )
    }

    fn run(&self, player: &mut Player) -> Result<()> {
        match self.name.as_str() {
            "refresh" => player.refresh(),
            "create" => player.create(&self.first),
            "adopt" => player.adopt(&self.first, &self.second),
            "restore" => player.restore(&self.first),
            "unlock" => player.unlock(&self.first),
            "rename" => player.rename(&self.first),
            "website" => player.website(&self.first),
            "approve" => player.approve(),
            "decline" => {
                player.decline();
                Ok(())
            }
            "others" => player.sign_out_others(),
            "leave" => player.leave(),
            "delete" => player.delete(),
            _ => Err("failed".into()),
        }
    }
}

/// A step that panicked leaves the desk usable: the next step can still take the lock.
fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

/// Reads without waiting for a step, including after a previous step panicked.
fn available<T>(mutex: &Mutex<T>) -> Option<MutexGuard<'_, T>> {
    match mutex.try_lock() {
        Ok(guard) => Some(guard),
        Err(TryLockError::Poisoned(error)) => Some(error.into_inner()),
        Err(TryLockError::WouldBlock) => None,
    }
}

impl Desk {
    /// Says from now on whether friends may see this player. The chat integrations follow it.
    pub fn on_visibility(&self, tell: impl Fn(ProfileVisibility) + Send + Sync + 'static) {
        *lock(&self.visibility) = Some(Box::new(tell));
    }

    /// Reads the current profile even when a previous one's friends poll finished late.
    fn tell_visibility(&self) {
        if let Some(tell) = &*lock(&self.visibility) {
            let visibility = lock(&self.shown).visibility();
            tell(visibility);
        }
    }

    /// Turns off Invisible through the same signed change as the game's Privacy page.
    pub fn appear_online(&self) -> Result<()> {
        const REFUSED: &str = "Could not appear online. Try again.";
        let (social, device) = {
            let shown = lock(&self.shown);
            // A click is only for a profile the hub has confirmed is invisible.
            if shown.visibility() != ProfileVisibility::Invisible {
                return Err(REFUSED.into());
            }
            shown.social().ok_or(REFUSED)?
        };
        // change2 carries the text "1" in hex and an empty second field.
        let reply = social.game(&device, "change2 visible 31 0", OnlineGame::default());
        if reply.as_deref() != Some("ok ") || social.visibility() != ProfileVisibility::Visible {
            return Err(REFUSED.into());
        }
        Ok(())
    }

    /// Opens the profile in `file` for the hub at `host` and `port`, and reads its record there.
    pub fn open(self: &Arc<Self>, file: &Path, host: &str, port: u16) {
        let (file, host) = (file.to_owned(), host.to_owned());
        let desk = self.clone();
        std::thread::spawn(move || {
            let mut player = lock(&desk.player);
            let same = player.file == file && player.host == host && player.port == port;
            if !same || player.view.phase == Phase::Opening {
                (player.file, player.host, player.port) = (file, host, port);
                player.open();
                desk.publish(&player);
            }
            drop(player);
            desk.start(Step { name: "refresh".into(), first: Zeroizing::default(), second: Zeroizing::default() });
        });
    }

    /// A new profile or hub must stop sharing before its first friends poll.
    fn publish(self: &Arc<Self>, player: &Player) {
        if player.active.is_some() {
            player.social.prepare(&crate::multiplayer::address(&player.host, player.port), &player.file);
            // The game's background renewals can learn of changes made on another device.
            let desk = Arc::downgrade(self);
            player.social.on_visibility(move || {
                if let Some(desk) = desk.upgrade() {
                    desk.tell_visibility();
                }
            });
        }
        let mut shown = lock(&self.shown);
        shown.view = player.view.clone();
        shown.device.clone_from(&player.active);
        shown.social = player.social.clone();
        shown.file.clone_from(&player.file);
        drop(shown);
        self.tell_visibility();
    }

    /// Starts a step beside the game. Refuses one while another runs.
    fn start(self: &Arc<Self>, step: Step) -> bool {
        {
            let mut shown = lock(&self.shown);
            if shown.busy || shown.view.phase == Phase::Opening || !step.known() {
                return false;
            }
            shown.busy = true;
        }
        let desk = self.clone();
        std::thread::spawn(move || desk.carry_out(&step));
        true
    }

    fn carry_out(self: &Arc<Self>, step: &Step) {
        /// Ends the step also when it panics, or the game would wait for ever.
        struct End<'a>(&'a Desk, String);
        impl Drop for End<'_> {
            fn drop(&mut self) {
                let mut shown = lock(&self.0.shown);
                shown.busy = false;
                shown.serial = shown.serial.wrapping_add(1);
                shown.result = std::mem::take(&mut self.1);
            }
        }
        let mut end = End(self, "failed".into());
        let mut player = lock(&self.player);
        // Keep the shared connection alive across the whole step and the friends poll.
        let host = player.host.clone();
        let _batch = super::hub::Hub::new(&host, player.port);
        // A guest has nothing to refresh.
        let result = if step.name == "refresh" && player.active.is_none() { Ok(()) } else { step.run(&mut player) };
        self.publish(&player);
        end.1 = result.err().unwrap_or_else(|| "ok".into());
        drop(end);
        // Friends may take longer, and nobody waits for them.
        if step.name == "refresh" || step.name == "unlock" {
            player.meet(Request::poll());
        }
    }

    /// The device the game signs in with. None for a guest.
    pub(super) fn device(&self) -> Option<Arc<Device>> {
        lock(&self.shown).device.clone()
    }

    /// The account's public key. None for a guest.
    pub fn root(&self) -> Option<String> {
        self.device().map(|device| device.root.clone())
    }

    /// A queued request belongs to the device that asked, even after a change of profile.
    pub(super) fn social(
        &self,
        command: &str,
        game: OnlineGame,
    ) -> Option<impl FnOnce() -> Option<String> + Send + 'static> {
        let (social, device) = lock(&self.shown).social()?;
        let command = command.to_owned();
        Some(move || social.game(&device, &command, game))
    }

    /// Answers a command about the profile itself.
    pub fn account(self: &Arc<Self>, command: &str) -> Option<String> {
        match command {
            "state" => Some(format!("ok {}", self.state())),
            // Not while a step runs: it holds the profile.
            "code" => {
                let code = available(&self.player)?.code()?;
                Some(format!("ok {}", hexed(&code)))
            }
            "seen" => {
                let mut player = available(&self.player)?;
                player.seen().ok()?;
                self.publish(&player);
                Some("ok".into())
            }
            _ => {
                let step = Step::read(command)?;
                if !step.known() {
                    return None;
                }
                Some(if self.start(step) { "ok" } else { "ok busy" }.into())
            }
        }
    }

    fn state(&self) -> String {
        let shown = lock(&self.shown);
        let view = &shown.view;
        let (site, network) = view.question.as_ref().map_or(("", "0"), |asked| (asked.site.as_str(), asked.network));
        [
            view.phase.word().to_owned(),
            u8::from(shown.busy).to_string(),
            shown.serial.to_string(),
            if shown.result.is_empty() { "ok".into() } else { shown.result.clone() },
            hexed(&view.name),
            hexed(&view.tag),
            // A new profile keeps asking to show its code until the game acknowledges it.
            if view.coded && view.unseen && view.phase == Phase::Ready {
                "2".into()
            } else {
                u8::from(view.coded).to_string()
            },
            view.others.to_string(),
            hexed(site),
            network.to_owned(),
        ]
        .join(" ")
    }

    #[cfg(test)]
    pub(super) fn with_device(device: Option<Device>, file: &Path) -> Arc<Self> {
        let desk = Self::default();
        lock(&desk.shown).file = file.to_owned();
        lock(&desk.shown).device = device.map(Arc::new);
        lock(&desk.shown).view.phase = Phase::Ready;
        Arc::new(desk)
    }

    /// Where the profile's own files are.
    pub(super) fn file(&self) -> std::path::PathBuf {
        lock(&self.shown).file.clone()
    }
}

/// Runs on the test thread so the fake hub sees the decoded fields.
#[cfg(test)]
pub(super) fn run_for_test(command: &str, player: &mut Player) -> Result<()> {
    Step::read(command).unwrap().run(player)
}

/// Guests, locked profiles and missing hub replies never offer a privacy change.
#[cfg(test)]
#[test]
fn test_only_a_confirmed_invisible_profile_can_appear_online() {
    let desk = Desk::default();
    for (phase, expected) in [
        (Phase::Opening, ProfileVisibility::Checking),
        (Phase::Empty, ProfileVisibility::Guest),
        (Phase::Locked, ProfileVisibility::Locked),
        (Phase::Ready, ProfileVisibility::Checking),
    ] {
        lock(&desk.shown).view.phase = phase;
        assert_eq!(lock(&desk.shown).visibility(), expected);
        assert!(desk.appear_online().is_err());
    }
}

/// The in-memory hub accepts signed changes to one profile, initially invisible.
#[cfg(test)]
fn privacy_hub(device: &Device) -> impl FnMut(&str) -> Result<String> {
    let (root, author) = (device.root.clone(), device.id());
    let (mut profile, mut revision, mut visible) = (String::new(), 0, false);
    move |request| {
        let record = request.strip_prefix("home:").unwrap();
        if record == format!("lookup:{root}") {
            return Ok(serde_json::json!({"root":root,"name":"Nova","id":1,"version":1,"revision":revision,
                "ready":0,"blocked":0,"recovered":0,"backup":"","hub":"04".repeat(32),"now":100,"profile":profile})
            .to_string());
        }
        let (body, signature) = record.rsplit_once('|').unwrap();
        assert!(super::checked(&author, body, signature));
        let fields = body.split('|').collect::<Vec<_>>();
        assert_eq!(fields[1], root);
        match fields[3] {
            "read" | "poll" => {}
            "profile" => profile = record.to_owned(),
            "visible" => visible = fields[5] == "1",
            _ => panic!("unexpected social command"),
        }
        if matches!(fields[3], "profile" | "visible") {
            revision += 1;
            assert_eq!(fields[4], revision.to_string());
        }
        Ok(serde_json::json!({"revision":revision,"blob":0,"hash":"","visible":visible,"friends":[],
            "blocks":[],"inbox":[],"trusted":[],"clan":null,"unsynced":0})
        .to_string())
    }
}

/// Settings and the game both update the desk only after a signed change succeeds.
#[cfg(test)]
#[test]
fn test_appear_online_follows_the_hub_reply_and_the_game_can_hide_again() {
    use super::hub;
    let dir = tempfile::tempdir().unwrap();
    let desk = Arc::<Desk>::default();
    let device = Device::new("aa".repeat(32)).unwrap();
    let peer = privacy_hub(&device);
    let (send, events) = std::sync::mpsc::channel();
    desk.on_visibility(move |visibility| send.send(visibility).unwrap());
    {
        let mut player = lock(&desk.player);
        player.file = dir.path().join("player.key");
        player.host = "hub".into();
        player.port = 7177;
        player.view.phase = Phase::Ready;
        player.active = Some(Arc::new(device));
        desk.publish(&player);
        assert_eq!(events.try_recv().unwrap(), ProfileVisibility::Checking);
    }
    crate::saves::with_data_home(dir.path(), || {
        hub::with_peer(Box::new(peer), || {
            lock(&desk.player).meet(Request::poll());
            assert_eq!(events.try_recv().unwrap(), ProfileVisibility::Invisible);
            desk.appear_online().unwrap();
            assert_eq!(events.try_recv().unwrap(), ProfileVisibility::Visible);
            assert!(desk.appear_online().is_err());
            let hide = desk.social("change2 visible 30 0", OnlineGame::default()).unwrap();
            assert_eq!(hide().as_deref(), Some("ok "));
            assert_eq!(events.try_recv().unwrap(), ProfileVisibility::Invisible);
        });
        hub::with_peer(Box::new(|_| Err(hub::OFFLINE.into())), || {
            assert!(desk.appear_online().is_err());
            assert!(events.try_recv().is_err());
            lock(&desk.player).meet(Request::poll());
            assert_eq!(events.try_recv().unwrap(), ProfileVisibility::Unknown);
            assert!(desk.appear_online().is_err());
        });
    });
}

#[cfg(test)]
#[test]
fn the_account_and_game_login_are_ready_while_the_home_is_still_answering() {
    use super::{account::now, hub, public, signed, GameSigner};
    use ed25519_dalek::SigningKey;
    use std::sync::mpsc;
    use std::time::Duration;

    let device = Device::new("aa".repeat(32)).unwrap();
    let status = format!("ok:1:4e69636b:{}:0:0:0", device.id());
    let desk = Arc::<Desk>::default();
    {
        let mut player = lock(&desk.player);
        player.host = "hub".into();
        player.port = 7177;
        player.active = Some(Arc::new(device));
    }
    let game = desk.clone();
    let (tx, rx) = mpsc::channel();
    let peer = move |request: &str| {
        if request.starts_with("status:") {
            return Ok(status.clone());
        }
        assert!(request.starts_with("home:lookup:"));
        let mut signer = GameSigner::new(game.clone(), &"11".repeat(16));
        // The friends poll holds the writer's turn. Only the remote command must wait.
        let reply = tx.clone();
        signer.dispatch("openrac-sign SOCIAL 7 change2 invalid", move |s| reply.send(s).unwrap());
        signer.dispatch("openrac-sign SOCIAL 8 account state", |s| {
            assert!(s.starts_with("social 8 ok ready 0 1 ok 4e69636b "));
        });
        let server = SigningKey::from_bytes(&[3; 32]);
        let body = format!("openrac-challenge-v1:GAME:{}:{}:{}", public(&server), "12".repeat(32), now());
        let challenge = format!("openrac-sign GAME {body}:{}", signed(&server, &body));
        assert_eq!(signer.answer(&challenge).split(':').nth(3), Some("0"));
        Err(hub::OFFLINE.into())
    };
    hub::with_peer(Box::new(peer), || {
        desk.carry_out(&Step::read("refresh").unwrap());
        assert_eq!(rx.recv_timeout(Duration::from_secs(2)).unwrap(), "social 7 refused");
    });
}

#[cfg(test)]
#[test]
fn a_panicking_step_releases_the_desk() {
    let desk = Arc::<Desk>::default();
    lock(&desk.shown).busy = true;
    super::hub::with_peer(Box::new(|_| panic!("test hub stopped")), || {
        let step = Step::read("create 4e6f7661").unwrap();
        assert!(std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| desk.carry_out(&step))).is_err());
    });
    assert!(desk.state().starts_with("opening 0 1 failed "));
    desk.carry_out(&Step::read("decline").unwrap());
    assert!(desk.state().starts_with("opening 0 2 ok "));
    assert!(available(&desk.player).is_some());
}
