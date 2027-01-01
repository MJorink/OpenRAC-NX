//! One signer per game launch. Desktop uses inherited pipes. Android's :game
//! process connects through a Unix socket under the app's private config folder.

use super::account::now;
use super::Desk;
use crate::online::OnlineGame;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Instant;

type Prompt = Box<dyn Fn(String, Box<dyn FnOnce(bool) + Send>) + Send>;

pub const SIGNER_ENV: &str = "OPENRAC_SIGNER";
pub const REQUEST: &str = "openrac-sign ";

pub struct GameSigner {
    desk: Arc<Desk>,
    game: OnlineGame,
    // A slow key store may finish after this game has chosen guest play.
    guest: bool,
    install: String,
    last_game: Option<String>,
    prompt: Option<Prompt>,
    busy: Arc<AtomicBool>,
    approved: Arc<Mutex<Option<(String, Instant)>>>,
}

impl GameSigner {
    pub fn new(desk: Arc<Desk>, install: &str) -> Self {
        Self {
            desk,
            game: OnlineGame::default(),
            guest: false,
            install: install.to_owned(),
            last_game: None,
            prompt: None,
            busy: Arc::default(),
            approved: Arc::default(),
        }
    }

    /// The game it signs for: Up Your Arsenal unless this says another.
    pub fn with_game(mut self, game: OnlineGame) -> Self {
        self.game = game;
        self
    }

    /// The game can ask the launcher to show a dialog. Only its user can consent.
    pub fn with_prompt(mut self, prompt: impl Fn(String, Box<dyn FnOnce(bool) + Send>) + Send + 'static) -> Self {
        self.prompt = Some(Box::new(prompt));
        self
    }

    /// A timed-out social request can still be at the hub when the game needs a login proof.
    /// Only social replies carry tickets. Keep one remote request in flight and sign locally.
    pub(crate) fn dispatch(&mut self, line: &str, reply: impl FnOnce(String) + Send + 'static) {
        let Some((ticket, command)) = social_request(line) else {
            return reply(self.answer(line));
        };
        if self.guest || command.starts_with("account ") || crate::social::local(command) {
            return reply(self.answer(line));
        }
        if self.busy.swap(true, Ordering::AcqRel) {
            return reply(format!("social {ticket} refused"));
        }
        let answer = self.desk.social(command, self.game);
        let busy = self.busy.clone();
        std::thread::spawn(move || {
            let response = answer.and_then(|run| run()).unwrap_or_else(|| "refused".into());
            busy.store(false, Ordering::Release);
            reply(format!("social {ticket} {response}"));
        });
    }

    pub fn answer(&mut self, line: &str) -> String {
        self.try_answer(line).unwrap_or_else(|| "refused".into())
    }

    fn try_answer(&mut self, line: &str) -> Option<String> {
        let (role, challenge) = line.strip_prefix(REQUEST)?.split_once(' ')?;
        if role == "SOCIAL" {
            let (ticket, command) = social_request(line)?;
            if command == "account guest" {
                self.guest = true;
                return Some(format!("social {ticket} ok"));
            }
            if self.guest {
                return None;
            }
            // A late response on the shared pipe cannot answer the next
            // request, including an unrelated login challenge.
            let response = match command.strip_prefix("account ") {
                Some(command) => self.desk.account(command)?,
                None => {
                    let run = self.desk.social(command, self.game)?;
                    run()?
                }
            };
            return Some(format!("social {ticket} {response}"));
        }
        let Some(device) = self.desk.device().filter(|_| !self.guest) else {
            // Without a profile the game signs in as a guest by itself.
            return matches!(role, "GAME" | "HUB").then(|| "guest".into());
        };
        // Only a fixed-size cosmetic record can cross this pipe. The device never exports the key.
        // Only Up Your Arsenal has one.
        if role == "CAREER" && self.game == OnlineGame::Rac3 {
            let vault = self.desk.file();
            let reply = device.career(&vault, challenge).ok()?;
            if reply == "saved" {
                std::fs::write(device.career_path(&vault).with_extension("pending"), []).ok()?;
            }
            return Some(reply);
        }
        if role == "CONFLICT" && challenge == "GAME" {
            let peer = self.last_game.take()?;
            let approved = self.approved.clone();
            self.prompt.as_ref()?(
                peer[..8].to_uppercase(),
                Box::new(move |yes| {
                    if let Ok(mut slot) = approved.lock() {
                        *slot = yes.then(|| (peer, Instant::now()));
                    }
                }),
            );
            return Some("asked".into());
        }
        let peer = challenge.split(':').nth(2)?;
        let mut approved = self.approved.lock().ok()?;
        let replace =
            role == "GAME" && approved.as_ref().is_some_and(|(key, at)| key == peer && at.elapsed().as_secs() < 60);
        let proof = device.answer(role, challenge, &self.install, replace, now()).ok()?;
        if role == "GAME" {
            self.last_game = Some(peer.to_owned());
            if replace {
                *approved = None;
            }
        }
        Some(proof)
    }

    /// Answers the game on `socket` until the next call.
    #[cfg(any(target_os = "android", all(test, unix)))]
    fn listen(mut self, socket: &std::path::Path) -> super::Result<()> {
        use std::io::{BufRead, BufReader, Read, Write};
        use std::os::unix::net::UnixListener;
        use std::sync::atomic::{AtomicUsize, Ordering};
        use std::time::Duration;

        static GENERATION: AtomicUsize = AtomicUsize::new(0);
        // The name stays the same, so that a game finds a signer that starts again.
        super::remove_file(socket)?;
        let listener = UnixListener::bind(socket).map_err(|_| "Could not start the game signer.")?;
        listener.set_nonblocking(true).map_err(|_| "Could not start the game signer.")?;
        let generation = GENERATION.fetch_add(1, Ordering::SeqCst) + 1;
        std::thread::spawn(move || {
            while GENERATION.load(Ordering::SeqCst) == generation {
                match listener.accept() {
                    Ok((mut stream, _)) => {
                        let timeout = Some(Duration::from_secs(2));
                        if stream.set_read_timeout(timeout).is_err() || stream.set_write_timeout(timeout).is_err() {
                            continue;
                        }
                        let mut line = String::new();
                        let mut reader = BufReader::new((&stream).take(1280));
                        if reader.read_line(&mut line).is_ok() && line.ends_with('\n') {
                            self.dispatch(line.trim_end(), move |answer| {
                                let _ = writeln!(stream, "{answer}");
                            });
                        }
                    }
                    Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                        std::thread::sleep(Duration::from_millis(50))
                    }
                    _ => break,
                }
            }
        });
        Ok(())
    }
}

/// Where a game on Android finds its signer, beside the launcher's settings `file`.
#[cfg(any(target_os = "android", all(test, unix)))]
pub fn socket(file: &std::path::Path, game: OnlineGame) -> std::path::PathBuf {
    file.with_file_name(format!("play-{}.sock", game.id()))
}

/// Opens the profile beside `socket` and answers the game that `socket` names. Android runs this in
/// a process of its own (src-tauri/src/player_service.rs), so it reads the settings by itself.
#[cfg(any(target_os = "android", all(test, unix)))]
pub fn serve(
    desk: &Arc<Desk>,
    path: &std::path::Path,
    prompt: impl Fn(String, Box<dyn FnOnce(bool) + Send>) + Send + 'static,
) -> super::Result<()> {
    let game = OnlineGame::ALL.into_iter().find(|game| socket(path, *game) == path).ok_or("Unknown game.")?;
    let config = crate::config::load(&path.with_file_name("launcher.json"));
    let vault = path.with_file_name("player.key");
    desk.open(&vault, config.multiplayer_server_host.trim(), config.multiplayer_server_port);
    GameSigner::new(desk.clone(), &config.multiplayer_key).with_game(game).with_prompt(prompt).listen(path)
}

fn social_request(line: &str) -> Option<(u32, &str)> {
    let (ticket, command) = line.strip_prefix(REQUEST)?.strip_prefix("SOCIAL ")?.split_once(' ')?;
    if command.len() > 1200 || !command.bytes().all(|b| b == b' ' || b.is_ascii_alphanumeric()) {
        return None;
    }
    Some((ticket.parse().ok()?, command))
}

#[cfg(test)]
mod tests {
    use super::super::{public, random, signed, Device};
    use super::*;
    use ed25519_dalek::SigningKey;

    fn login(server: &SigningKey) -> String {
        let nonce = hex::encode(random::<32>().unwrap());
        let body = format!("openrac-challenge-v1:GAME:{}:{nonce}:{}", public(server), now());
        format!("openrac-sign GAME {body}:{}", signed(server, &body))
    }

    fn signer(device: Option<Device>) -> GameSigner {
        GameSigner::new(Desk::with_device(device, std::path::Path::new("")), &"11".repeat(16))
    }

    #[test]
    fn another_game_is_closed_only_after_a_yes_for_that_server_and_once() {
        let device = Device::new("aa".repeat(32)).unwrap();
        let mut signer = signer(Some(device)).with_prompt(|_, answer| answer(true));
        let [one, other] = [3, 4].map(|byte| SigningKey::from_bytes(&[byte; 32]));
        let conflict = "openrac-sign CONFLICT GAME";
        assert_eq!(signer.answer(conflict), "refused");
        assert_eq!(signer.answer(&login(&one)).split(':').nth(3), Some("0"));
        assert_eq!(signer.answer(conflict), "asked");
        assert_eq!(signer.answer(&login(&other)).split(':').nth(3), Some("0"));
        assert_eq!(signer.answer(&login(&one)).split(':').nth(3), Some("1"));
        assert_eq!(signer.answer(&login(&one)).split(':').nth(3), Some("0"));
        let mut signer = signer.with_prompt(|_, answer| answer(false));
        assert_eq!(signer.answer(conflict), "asked");
        assert_eq!(signer.answer(&login(&one)).split(':').nth(3), Some("0"));
    }

    #[test]
    fn guest_play_keeps_a_late_profile_out_of_this_game() {
        let mut game = signer(Some(Device::new("aa".repeat(32)).unwrap()));
        assert_eq!(game.answer("openrac-sign SOCIAL 1 account guest"), "social 1 ok");
        assert_eq!(game.answer(&login(&SigningKey::from_bytes(&[3; 32]))), "guest");
        assert_eq!(game.answer("openrac-sign SOCIAL 2 account delete"), "refused");
        assert!(game.desk.device().is_some());
    }

    #[test]
    fn a_guest_signs_in_without_a_key_and_still_reaches_the_account() {
        let mut signer = signer(None);
        assert_eq!(signer.answer(&login(&SigningKey::from_bytes(&[3; 32]))), "guest");
        assert_eq!(signer.answer("openrac-sign CAREER read"), "refused");
        assert_eq!(signer.answer("openrac-sign SOCIAL 1 social2 0 0"), "refused");
        assert_eq!(signer.answer("openrac-sign SOCIAL 7 account state"), "social 7 ok ready 0 0 ok 0 0 0 0 0 0");
        for bad in
            ["x".repeat(1201), "account create 00".into(), "account adopt 41 ff".into(), "account state\n".into()]
        {
            assert_eq!(signer.answer(&format!("openrac-sign SOCIAL 8 {bad}")), "refused");
            assert!(signer.answer("openrac-sign SOCIAL 9 account state").starts_with("social 9 ok "));
        }
        for refused in ["code", "become 41", "create 41 41 41", "create zz", "create 0a"] {
            assert_eq!(signer.answer(&format!("openrac-sign SOCIAL 8 account {refused}")), "refused", "{refused}");
        }
    }

    #[cfg(unix)]
    #[test]
    fn a_game_reaches_a_signer_that_started_again() {
        use std::io::{BufRead, BufReader, Write};
        use std::os::unix::net::UnixStream;
        use std::path::Path;
        use std::time::Duration;

        fn ask(path: &Path) -> String {
            let mut game = UnixStream::connect(path).unwrap();
            game.set_read_timeout(Some(Duration::from_secs(5))).unwrap();
            writeln!(game, "openrac-sign SOCIAL 1 account state").unwrap();
            let mut line = String::new();
            BufReader::new(game).read_line(&mut line).unwrap();
            line
        }

        let dir = tempfile::tempdir().unwrap();
        let path = socket(&dir.path().join("launcher.json"), OnlineGame::Rac4);
        assert!(serve(&Arc::default(), &dir.path().join("play-rac9.sock"), |_, _| {}).is_err());
        // The second one stands for a new process: it knows nothing of the first.
        for _ in 0..2 {
            serve(&Arc::default(), &path, |_, _| {}).unwrap();
            // The signer before this one has stopped by now and must not take the socket with it.
            std::thread::sleep(Duration::from_millis(150));
            assert!(ask(&path).starts_with("social 1 ok empty "));
        }
    }

    #[cfg(unix)]
    #[test]
    fn only_the_game_reads_the_pipe_reply() {
        use crate::actions::Plan;
        use crate::jobs::{Event, Jobs};
        use std::sync::mpsc;
        use std::time::Duration;

        let device = Device::new("ab".repeat(32)).unwrap();
        let script = format!(
            r#"test "$OPENRAC_SIGNER" = pipe || exit 1
            echo 'openrac-sign SOCIAL 1 account adopt 41 00' >&2
            read -r response || exit 4
            test "$response" = refused || exit 5
            echo '{}' >&2
            read -r proof || exit 2
            case "$proof" in '{}:{}:'*) exit 0 ;; *) exit 3 ;; esac"#,
            login(&SigningKey::from_bytes(&[6; 32])),
            device.root,
            device.id()
        );
        let plan = Plan {
            title: "game".into(),
            program: "/bin/sh".into(),
            args: vec!["-c".into(), script],
            cwd: std::env::temp_dir(),
            detached: false,
            env: vec![],
            output: None,
        };
        let (tx, rx) = mpsc::channel();
        let jobs = Jobs::default();
        let running = jobs
            .start_with_signer(&plan, None, Some(signer(Some(device))), move |event| {
                let _ = tx.send(event);
            })
            .unwrap();
        // No challenge, signature or key should have appeared in a job log.
        if !matches!(rx.recv_timeout(Duration::from_secs(5)), Ok(Event::Exit { code: Some(0), .. })) {
            let _ = jobs.cancel(running.id);
            panic!("the login pipe failed or leaked a log line");
        }
    }
}
