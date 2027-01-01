//! Plays a game signed in, without the launcher's window: for tests of friends, clans, records and
//! staff roles against a server on this computer. It is a program in place of the game, and passes
//! its arguments on:
//!
//! ```text
//! SIGNED_HOME=/tmp/clank SIGNED_NAME=Clank SIGNED_HUB=7177 SIGNED_GAME=path/to/game play_signed ARGS...
//! ```
//!
//! `SIGNED_HOME` is the player's own folder, made on the first run with a new profile and the name
//! `SIGNED_NAME`. An empty name makes none: the game asks for the profile itself. The folder is also `HOME` for the key, the pins and the game, so nothing of the
//! person running it is read or changed. `SIGNED_HUB` is the hub's port on 127.0.0.1.
//! docs/port/MULTIPLAYER_UI.md, section 9.

use std::path::{Path, PathBuf};
use std::sync::{mpsc, Arc, Mutex};
use std::time::{Duration, Instant};

use openrac_launcher_core::actions::Plan;
use openrac_launcher_core::jobs::{Event, Jobs};
use openrac_launcher_core::player::{Desk, GameSigner};

const HOST: &str = "127.0.0.1";
/// Includes local registration work and key storage as well as the hub requests.
const PATIENCE: Duration = Duration::from_secs(60);

// The same milestones as profile_walk.py. A repeated page or a diagnostic cannot extend a wait.
const WALK_PAGES: &[&str] = &[
    "new profile",
    "name",
    "create",
    "code",
    "online",
    "profile",
    "log out",
    "confirm",
    "i have a profile",
    "enter code",
    "restore",
    "restored",
];

fn advance(next: &mut usize, line: &str) -> bool {
    let Some(page) = line.strip_prefix("[info] profile walk [").and_then(|s| s.strip_suffix(']')) else {
        return false;
    };
    if WALK_PAGES.get(*next) != Some(&page) {
        return false;
    }
    *next += 1;
    true
}

/// Wait for a page at a time, including startup and the final exit. Only the owner can stop the job.
fn wait_for_walk(ended: &mpsc::Receiver<Option<i32>>, patience: Duration) -> Result<i32, String> {
    for page in WALK_PAGES.iter().copied().chain(["clean exit"]) {
        match ended.recv_timeout(patience) {
            Ok(Some(code)) => return Ok(code),
            Ok(None) => continue,
            Err(mpsc::RecvTimeoutError::Timeout) => return Err(format!("timed out waiting for {page}")),
            Err(mpsc::RecvTimeoutError::Disconnected) => break,
        }
    }
    Err("the game was lost".into())
}

/// Waits for the step that runs, and returns the state's fields (`player/desk.rs`).
fn settled(desk: &Arc<Desk>, step: &str, before: &str) -> Result<Vec<String>, String> {
    eprintln!("play_signed: {step}");
    let start = Instant::now();
    while start.elapsed() < PATIENCE {
        let state = desk.account("state").unwrap_or_default();
        let fields: Vec<String> = state.split(' ').skip(1).map(str::to_owned).collect();
        if fields.len() == 10 && fields[0] != "opening" && fields[1] == "0" && fields[2] != before {
            return Ok(fields);
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    Err(format!("{step} timed out after {} seconds", PATIENCE.as_secs()))
}

/// Opens the folder's profile, or makes one with `name`.
fn open(folder: &Path, hub: u16, name: &str) -> Result<Arc<Desk>, String> {
    let desk = Arc::<Desk>::default();
    desk.open(&folder.join("player.key"), HOST, hub);
    // Opening publishes a view just before starting the first refresh. Wait for its serial.
    let mut state = settled(&desk, "opening the profile", "0")?;
    // A test server starts empty every time: the name is taken again there.
    if !name.is_empty() && matches!(state[0].as_str(), "empty" | "unnamed") {
        if desk.account(&format!("create {}", hex::encode(name))).as_deref() != Some("ok") {
            return Err("could not start profile creation".into());
        }
        state = settled(&desk, "creating the profile", &state[2])?;
        if state[0] != "ready" || state[3] != "ok" {
            return Err(format!("the name {name}: {}", state[3]));
        }
    }
    // The public key a server's SERVER_OWNER_KEY takes.
    println!("play_signed: {name} is {}", desk.root().unwrap_or_default());
    Ok(desk)
}

fn play() -> Result<i32, String> {
    let var = |name: &str| std::env::var(name).map_err(|_| format!("set {name}"));
    let (home, name) = (PathBuf::from(var("SIGNED_HOME")?), var("SIGNED_NAME")?);
    let hub = var("SIGNED_HUB")?.parse().map_err(|_| "SIGNED_HUB is a port".to_owned())?;
    let game = PathBuf::from(var("SIGNED_GAME")?);
    std::fs::create_dir_all(home.join("tmp")).map_err(|e| e.to_string())?;
    std::env::set_var("HOME", &home);
    std::env::set_var("XDG_DATA_HOME", home.join("share"));
    std::env::set_var("LOCALAPPDATA", &home);
    std::env::set_var("TMPDIR", home.join("tmp"));

    let walk = std::env::var_os("SIGNED_WALK").is_some();
    if walk && (!name.is_empty() || home.join("player.key").try_exists().map_err(|e| e.to_string())?) {
        return Err("the profile walk requires a new, empty home and SIGNED_NAME=''".into());
    }
    let desk = open(&home, hub, &name)?;
    let signer = GameSigner::new(desk, &"5a".repeat(16));
    let plan = Plan {
        title: name,
        program: game,
        args: std::env::args().skip(1).collect(),
        cwd: std::env::current_dir().map_err(|e| e.to_string())?,
        detached: false,
        env: Vec::new(),
        output: None,
    };
    let (send, ended) = mpsc::channel();
    let next = Mutex::new(0);
    // A game that is still running on the server is closed for this one.
    let signer = signer.with_prompt(|_, answer| answer(true));
    let jobs = Jobs::default();
    let started = jobs.start_with_signer(&plan, None, Some(signer), move |event| match event {
        Event::Output { line, .. } => {
            println!("{line}");
            if walk && advance(&mut next.lock().unwrap(), &line) {
                let _ = send.send(None);
            }
        }
        Event::Exit { code, .. } => {
            let _ = send.send(Some(code.unwrap_or(1)));
        }
    })?;
    // The game's own readings keep the friends list fresh, as with the launcher's window closed.
    if walk {
        let result = wait_for_walk(&ended, PATIENCE);
        if result.is_err() {
            let _ = jobs.cancel(started.id);
        }
        return result;
    }
    ended.recv().ok().flatten().ok_or_else(|| "the game was lost".into())
}

fn main() {
    match play() {
        Ok(code) => std::process::exit(code),
        Err(e) => {
            eprintln!("play_signed: {e}");
            std::process::exit(2);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_the_next_page_gets_another_timeout() {
        let mut next = 0;
        assert!(!advance(&mut next, "[info] profile walk [code]"));
        assert!(advance(&mut next, "[info] profile walk [new profile]"));
        assert!(!advance(&mut next, "[info] profile walk [new profile]"));
        assert!(!advance(&mut next, "[info] profile view [your profile]"));
        assert!(advance(&mut next, "[info] profile walk [name]"));
        assert_eq!(WALK_PAGES[next], "create");
    }

    #[test]
    fn the_first_four_pages_leave_a_fresh_wait_for_online() {
        let (send, ended) = mpsc::channel();
        for _ in 0..4 {
            send.send(None).unwrap();
        }
        assert_eq!(wait_for_walk(&ended, Duration::ZERO), Err("timed out waiting for online".into()));
    }
}
