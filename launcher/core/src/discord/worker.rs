//! The thread that keeps Discord's presence up to date.
//!
//! Discord can take seconds to answer and takes few updates, so nothing that changes the presence
//! waits for it or counts them: each change goes to one thread, in order, and the thread sends the
//! newest presence when the limit allows. What was overtaken while it waited is never sent.

use std::collections::VecDeque;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender};
use std::time::{Duration, Instant};

use super::{now_sec, DiscordIpc, DiscordStatus, GameLog, DEFAULT_CLIENT_ID};
use crate::config::Config;
use crate::launcher_log;
use crate::player::ProfileVisibility;

/// Discord takes five updates of a status in twenty seconds (its gateway's limit, which its own
/// client keeps for the programs on the socket) and drops the rest.
const UPDATES: usize = 5;
const WINDOW: Duration = Duration::from_secs(20);

/// When the last updates were sent, to keep inside the limit.
#[derive(Default)]
struct Limit {
    sent: VecDeque<Instant>,
}

impl Limit {
    /// How long from `now` until another update may be sent; zero when it may.
    fn wait(&self, now: Instant) -> Duration {
        if self.sent.len() < UPDATES {
            return Duration::ZERO;
        }
        (self.sent[0] + WINDOW).saturating_duration_since(now)
    }

    /// Notes an update sent at `now`.
    fn note(&mut self, now: Instant) {
        if self.sent.len() == UPDATES {
            self.sent.pop_front();
        }
        self.sent.push_back(now);
    }
}

/// A change of what the presence shows.
enum Change {
    /// The settings: whether it is shown at all, and the Discord application it is shown as.
    Settings { enabled: bool, client_id: String, paused: Option<&'static str> },
    /// What the launcher does now.
    Status(DiscordStatus),
    /// What the running game logged.
    Log(GameLog),
    /// The game ended.
    EndPlay,
}

/// The presence, as the launcher's commands change it. Each call returns at once.
#[derive(Clone)]
pub struct Presence {
    changes: Sender<Change>,
}

impl Presence {
    /// Starts the thread, showing the launcher idle since now when sharing is allowed.
    pub fn start(config: &Config, visibility: ProfileVisibility) -> Self {
        let (changes, received) = std::sync::mpsc::channel();
        let app_start = now_sec();
        let presence = Self { changes };

        presence.settings(config, visibility);
        presence.status(DiscordStatus::Idle);
        let started = std::thread::Builder::new()
            .name("discord".into())
            .spawn(move || run(DiscordIpc::new(DEFAULT_CLIENT_ID), app_start, &received));
        if started.is_err() {
            launcher_log::line("cannot start the Discord worker");
        }
        presence
    }

    /// The settings as saved: switched off, the presence is cleared at once; switched on, what
    /// there is to show is shown.
    pub fn settings(&self, config: &Config, visibility: ProfileVisibility) {
        let enabled = config.share_activity(visibility);
        let client_id = config.discord_client_id.clone().unwrap_or_else(|| DEFAULT_CLIENT_ID.to_owned());
        let paused = match visibility {
            _ if !config.discord_rpc => None,
            ProfileVisibility::Invisible => Some("Discord sharing paused because the profile is invisible to friends"),
            ProfileVisibility::Locked => Some("Discord sharing paused because the profile is locked"),
            ProfileVisibility::Unknown => Some("Discord sharing paused because profile visibility is unknown"),
            ProfileVisibility::Checking | ProfileVisibility::Guest | ProfileVisibility::Visible => None,
        };
        self.change(Change::Settings { enabled, client_id, paused });
    }

    pub fn status(&self, status: DiscordStatus) {
        self.change(Change::Status(status));
    }

    /// What a line of the running game's log said ([`super::read_game_log`]).
    pub fn game_log(&self, log: GameLog) {
        self.change(Change::Log(log));
    }

    /// A play job ended: what its game logged is forgotten and the launcher is shown again.
    pub fn end_play(&self) {
        self.change(Change::EndPlay);
    }

    /// A thread that is gone shows nothing, so there is nobody to tell.
    fn change(&self, change: Change) {
        let _ = self.changes.send(change);
    }
}

/// Logs the first failure until Discord answers again, even if more updates arrive during backoff.
fn report(result: Result<(), &'static str>, failed: &mut bool) {
    if let Err(reason) = result {
        if !*failed {
            launcher_log::line(reason);
        }
    }
    *failed = result.is_err();
}

/// Takes the changes until the launcher lets go of the presence.
fn run(mut ipc: DiscordIpc, app_start: u64, changes: &Receiver<Change>) {
    let mut limit = Limit::default();
    let mut enabled = false;
    let mut paused = None;
    let mut failed = false;
    // Whether what Discord shows is older than what there is to show.
    let mut waiting = false;

    loop {
        let next = if waiting && enabled {
            changes.recv_timeout(limit.wait(Instant::now()))
        } else {
            changes.recv().map_err(|_| RecvTimeoutError::Disconnected)
        };

        match next {
            Ok(Change::Settings { enabled: on, client_id, paused: reason }) => {
                // Saving unrelated settings must not repeat the same explanation.
                if let Some(line) = reason.filter(|_| reason != paused) {
                    launcher_log::line(line);
                }
                paused = reason;
                // Switched off, it goes away whatever the limit says.
                if enabled && !on {
                    report(ipc.clear(), &mut failed);
                    limit.note(Instant::now());
                }
                waiting |= (on && !enabled) | ipc.set_client_id(client_id);
                enabled = on;
            }
            Ok(Change::Status(status)) => {
                ipc.set_status(status, app_start);
                waiting = true;
            }
            Ok(Change::Log(log)) => waiting |= ipc.on_game_log(log),
            Ok(Change::EndPlay) => {
                ipc.end_play(app_start);
                waiting = true;
            }
            Err(RecvTimeoutError::Timeout) => {
                waiting = false;
                // Nothing is sent while no Discord answers, and the limit is for what is.
                let result = ipc.show();
                report(result, &mut failed);
                if result.is_ok() {
                    limit.note(Instant::now());
                }
            }
            Err(RecvTimeoutError::Disconnected) => return,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn five_updates_go_at_once_and_the_sixth_waits_for_the_first() {
        let mut limit = Limit::default();
        let start = Instant::now();

        for second in 0..5 {
            let now = start + Duration::from_secs(second);
            assert_eq!(limit.wait(now), Duration::ZERO);
            limit.note(now);
        }
        // The first was sent at 0 seconds, so the window is free again at 20.
        assert_eq!(limit.wait(start + Duration::from_secs(5)), Duration::from_secs(15));
        assert_eq!(limit.wait(start + Duration::from_secs(20)), Duration::ZERO);
        limit.note(start + Duration::from_secs(20));
        // The second was sent at 1 second.
        assert_eq!(limit.wait(start + Duration::from_secs(20)), Duration::from_secs(1));
    }
}
