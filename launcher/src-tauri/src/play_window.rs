//! The launcher's window while a game plays (core session.rs): minimised once the game's window
//! shows frames, back when the player quits or the game ends. Never hidden: the player can open it
//! during the game for its logs and settings. On Wayland it stays open, because Wayland does not
//! let a program bring back a window it minimised itself.
//!
//! An online game asks the launcher about the player's profile until it ends. Closing the window
//! meanwhile only hides it, and the launcher quits with the last online game.

#[cfg(desktop)]
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};

use tauri::{AppHandle, Runtime};

/// The plays that minimised the window now; it comes back when the last one is over.
static MINIMISING: Mutex<usize> = Mutex::new(0);
/// The online games that need the launcher.
#[cfg(desktop)]
static ONLINE: Mutex<usize> = Mutex::new(0);
/// The player closed the window during an online game: it is hidden, and no game brings it back.
#[cfg(desktop)]
static CLOSED: AtomicBool = AtomicBool::new(false);

/// Keeps the launcher running for one online game, until it is dropped.
#[cfg(desktop)]
pub struct Online<R: Runtime>(AppHandle<R>);

#[cfg(desktop)]
impl<R: Runtime> Online<R> {
    pub fn new(app: &AppHandle<R>) -> Self {
        *ONLINE.lock().unwrap() += 1;
        Self(app.clone())
    }
}

#[cfg(desktop)]
impl<R: Runtime> Drop for Online<R> {
    fn drop(&mut self) {
        let mut online = ONLINE.lock().unwrap();
        *online -= 1;
        // The player closed the launcher earlier, and nothing needs it any more.
        if *online == 0 && CLOSED.load(Ordering::SeqCst) {
            self.0.exit(0);
        }
    }
}

/// The player closes the main window. True when an online game still needs the launcher: the
/// window is hidden then and must not close.
#[cfg(desktop)]
pub fn closing<R: Runtime>(window: &tauri::Window<R>) -> bool {
    let online = ONLINE.lock().unwrap();
    if window.label() != "main" || *online == 0 {
        return false;
    }
    CLOSED.store(true, Ordering::SeqCst);
    let _ = window.hide();
    true
}

/// Quits the launcher that a shortcut started, once no online game needs it.
#[cfg(desktop)]
pub fn quit<R: Runtime>(app: &AppHandle<R>) {
    use tauri::Manager;
    let online = ONLINE.lock().unwrap();
    if *online == 0 {
        app.exit(0);
        return;
    }
    // Another game started from its window still runs: that one's end quits the launcher.
    CLOSED.store(true, Ordering::SeqCst);
    if let Some(window) = app.get_webview_window("main") {
        let _ = window.hide();
    }
}

/// Opens the launcher's window in front, wherever it was.
#[cfg(desktop)]
pub fn open<R: Runtime>(app: &AppHandle<R>) {
    use tauri::Manager;
    CLOSED.store(false, Ordering::SeqCst);
    let Some(window) = app.get_webview_window("main") else { return };
    let _ = window.unminimize();
    let _ = window.show();
    let _ = window.set_focus();
}

/// Where one play is.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
enum Phase {
    /// The game is starting: its window shows nothing yet.
    #[default]
    Starting,
    /// The game's window shows frames and the launcher is minimised for it.
    Minimised,
    /// The player quit or the game ended: nothing minimises the launcher for this play again.
    Over,
}

/// One play's part in minimising the window.
#[derive(Clone, Default)]
pub struct Play {
    phase: Arc<Mutex<Phase>>,
}

impl Play {
    /// The game's window shows frames: the launcher's window is minimised. A line read after the
    /// game quit or ended (its output is read on threads of its own) changes nothing.
    pub fn step_aside<R: Runtime>(&self, app: &AppHandle<R>) {
        if self.shown(&MINIMISING) {
            minimise(app);
        }
    }

    /// The player quit or the game ended: the window comes back if this play minimised it.
    pub fn come_back<R: Runtime>(&self, app: &AppHandle<R>) {
        if self.over(&MINIMISING) {
            restore(app);
        }
    }

    /// Counts this play's "shown" in `minimising`; true when the window is to be minimised now.
    fn shown(&self, minimising: &Mutex<usize>) -> bool {
        let mut phase = self.phase.lock().unwrap();
        if *phase != Phase::Starting {
            return false;
        }
        *phase = Phase::Minimised;
        let mut minimising = minimising.lock().unwrap();
        *minimising += 1;
        // Only the first play minimises it; the others are counted.
        *minimising == 1
    }

    /// Ends this play in `minimising`; true when the window is to come back now.
    fn over(&self, minimising: &Mutex<usize>) -> bool {
        let mut phase = self.phase.lock().unwrap();
        if std::mem::replace(&mut *phase, Phase::Over) != Phase::Minimised {
            return false;
        }
        let mut minimising = minimising.lock().unwrap();
        *minimising = minimising.saturating_sub(1);
        // Another play still shows its game.
        *minimising == 0
    }
}

/// macOS: a click on the Dock's icon while the window is away for a game brings it back.
#[cfg(target_os = "macos")]
pub fn reopen<R: Runtime>(app: &AppHandle<R>) {
    if CLOSED.load(Ordering::SeqCst) || *MINIMISING.lock().unwrap() > 0 {
        open(app);
    }
}

/// Minimises the launcher's window.
#[cfg(desktop)]
fn minimise<R: Runtime>(app: &AppHandle<R>) {
    use tauri::Manager;
    // A hidden window would show up in the task bar.
    if CLOSED.load(Ordering::SeqCst) {
        return;
    }
    // Wayland: the window would stay minimised after the game.
    #[cfg(target_os = "linux")]
    if std::env::var_os("WAYLAND_DISPLAY").is_some() {
        return;
    }
    if let Some(window) = app.get_webview_window("main") {
        let _ = window.minimize();
    }
}

/// Brings the launcher's window back, in front, unless the player closed it.
#[cfg(desktop)]
fn restore<R: Runtime>(app: &AppHandle<R>) {
    use tauri::Manager;
    if CLOSED.load(Ordering::SeqCst) {
        return;
    }
    let Some(window) = app.get_webview_window("main") else { return };
    let _ = window.unminimize();
    let _ = window.set_focus();
}

// On Android the game is an activity in a task of its own: the launcher's window stays as it is.
#[cfg(mobile)]
fn minimise<R: Runtime>(_app: &AppHandle<R>) {}

#[cfg(mobile)]
fn restore<R: Runtime>(_app: &AppHandle<R>) {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn minimises_once_and_comes_back_once() {
        let minimising = Mutex::new(0);
        let play = Play::default();
        assert!(play.shown(&minimising));
        assert!(!play.shown(&minimising));
        // "leaving", then the end of the job.
        assert!(play.over(&minimising));
        assert!(!play.over(&minimising));
        assert_eq!(*minimising.lock().unwrap(), 0);
    }

    #[test]
    fn a_late_shown_line_does_not_minimise() {
        let minimising = Mutex::new(0);
        let play = Play::default();
        // A game that crashed before it showed anything: its end shows nothing either.
        assert!(!play.over(&minimising));
        assert!(!play.shown(&minimising));
        assert_eq!(*minimising.lock().unwrap(), 0);
    }

    #[test]
    fn the_last_of_two_plays_brings_it_back() {
        let minimising = Mutex::new(0);
        let (first, second) = (Play::default(), Play::default());
        assert!(first.shown(&minimising));
        assert!(!second.shown(&minimising));
        assert!(!first.over(&minimising));
        assert!(second.over(&minimising));
    }
}
