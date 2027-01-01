//! One player's profile: made with a name, brought to another device with its code, and changed in
//! the game's own menus. `desk.rs` runs this for the game, one step at a time.
//!
//! What fails is named by one word, the hub's own where it has one (`hub.rs`), which the game says
//! in the player's language.

#[cfg(test)]
mod tests;
mod website;

use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::time::{SystemTime, UNIX_EPOCH};

use ed25519_dalek::SigningKey;

use super::code::{self, Secret};
use super::hub::Hub;
use super::{event, key_bytes, public, remove_file, signed, system, Device, Result};
pub(super) use website::Question;

/// How many devices the hub keeps for one profile.
const DEVICES: usize = 16;
/// Files saved before the device key.
const COMPANIONS: [&str; 4] = ["code", "lists", "unseen", "vault"];
const FAILED: &str = "failed";
/// Nobody has this profile any more: it was deleted.
const DELETED: &str = "deleted";
/// Another device signed this one out.
const REMOVED: &str = "removed";

pub(super) fn now() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs()
}

/// How far this device is with a profile.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub(super) enum Phase {
    /// The launcher still looks.
    #[default]
    Opening,
    /// There is none here: the player is a guest.
    Empty,
    /// One from an earlier launcher, which needs its passphrase once more.
    Locked,
    /// Its name was taken away, or it never had one.
    Unnamed,
    Ready,
}

impl Phase {
    pub fn word(self) -> &'static str {
        match self {
            Self::Opening => "opening",
            Self::Empty => "empty",
            Self::Locked => "locked",
            Self::Unnamed => "unnamed",
            Self::Ready => "ready",
        }
    }
}

/// What the game shows of the profile.
#[derive(Clone, Debug, Default)]
pub(super) struct View {
    pub phase: Phase,
    /// Empty also while the hub does not answer.
    pub name: String,
    pub tag: String,
    /// The code can be read again on this device.
    pub coded: bool,
    /// The first display of this code is still due.
    pub unseen: bool,
    /// Other devices signed in to the profile.
    pub others: usize,
    pub question: Option<Question>,
}

/// The hub's public record of a profile.
struct Record {
    version: u64,
    name: String,
    devices: Vec<String>,
}

impl Record {
    /// Reads "ok:VERSION:NAME:DEVICES:RECOVERED:READY:BLOCKED".
    fn read(text: &str) -> Result<Self> {
        if text == DELETED {
            return Err(DELETED.into());
        }
        let fields = text.split(':').collect::<Vec<_>>();
        let ["ok", version, name, devices, _, _, _] = fields.as_slice() else {
            return Err(FAILED.into());
        };
        let name = String::from_utf8(hex::decode(name).map_err(|_| FAILED)?).map_err(|_| FAILED)?;
        if !name.is_empty() {
            name_hex(&name)?;
        }
        let devices = devices.split(',').map(str::to_owned).collect::<Vec<_>>();
        if devices.len() > DEVICES || devices.iter().any(|device| key_bytes(device).is_err()) {
            return Err(FAILED.into());
        }
        let version = version.parse::<u64>().map_err(|_| FAILED)?;
        if !(1..u64::MAX).contains(&version) {
            return Err(FAILED.into());
        }
        Ok(Self { version, name, devices })
    }

    fn has(&self, device: &str) -> bool {
        self.devices.iter().any(|known| known == device)
    }
}

/// Returns a name as it is sent, or refuses one no profile can have.
fn name_hex(name: &str) -> Result<String> {
    if !(1..=16).contains(&name.len()) || name.trim() != name || !name.bytes().all(|b| (32..=126).contains(&b)) {
        return Err("name".into());
    }
    Ok(hex::encode(name))
}

/// New names follow the game's rule. Older profile records can have other names.
fn new_name(name: &str) -> Result<String> {
    if !(3..=16).contains(&name.len()) || !name.bytes().all(|byte| byte.is_ascii_alphanumeric() || byte == b'_') {
        return Err("name".into());
    }
    name_hex(name)
}

/// Returns the hub's record of `root`, None when it has never heard of it.
fn find(hub: &Hub, root: &str) -> Result<Option<Record>> {
    let reply = hub.ask(&format!("status:{root}"), "")?;
    if reply == "missing" {
        return Ok(None);
    }
    Record::read(&reply).map(Some)
}

/// Signs the next change of `record` and sends it. Returns the record after it.
fn change(
    hub: &Hub,
    key: &SigningKey,
    root: &str,
    record: &Record,
    kind: &str,
    value: &str,
    password: &str,
) -> Result<Record> {
    let signed = event(key, root, record.version + 1, kind, value);
    Record::read(&hub.ask(&format!("apply:{signed}"), password)?)
}

/// Tells the hub that `device` waits to be let in. It takes a link only for a device that asked.
fn announce(hub: &Hub, device: &Device) -> Result<()> {
    let body = format!("{}:{}", device.id(), now());
    let signature = signed(&device.key, &format!("openrac-pair-v1:{body}"));
    hub.ask(&format!("pair:{body}:{signature}"), "").map(|_| ())
}

/// Lets a new device into the profile of `secret`, which `record` describes, or registers it.
fn enter(hub: &Hub, secret: &Secret, record: Option<Record>) -> Result<Device> {
    let (root_key, helper) = (secret.root(), secret.helper());
    let (root, helper_id) = (public(&root_key), public(&helper));
    let mut record = match record {
        Some(record) => record,
        None => {
            let start = event(&root_key, &root, 1, "start", &helper_id);
            Record::read(&hub.ask(&format!("apply:{start}"), "")?)?
        }
    };
    // A profile from recovery words has no helper yet. This signs its other devices out, once.
    if !record.has(&helper_id) {
        record = change(hub, &root_key, &root, &record, "recover", &helper_id, "")?;
    }
    if record.devices.len() >= DEVICES {
        return Err("full".into());
    }
    let mut device = Device::new(root.clone())?;
    announce(hub, &device)?;
    if !change(hub, &helper, &root, &record, "link", &device.id(), "")?.has(&device.id()) {
        return Err(FAILED.into());
    }
    device.set_certificate(hub.ask(&format!("certificate:{}", device.id()), "")?)?;
    Ok(device)
}

/// A new profile until it has its name. A name or password that is refused is asked for again, and
/// the same profile goes on.
struct Draft {
    secret: Secret,
    device: Option<Device>,
}

#[derive(Default)]
pub(super) struct Player {
    pub file: PathBuf,
    pub host: String,
    pub port: u16,
    pub view: View,
    pub active: Option<Arc<Device>>,
    pub social: Arc<crate::social::Shared>,
    draft: Option<Draft>,
    approval: Option<website::Approval>,
}

impl Player {
    fn hub(&self) -> Hub<'_> {
        Hub::new(&self.host, self.port)
    }

    fn device(&self) -> Result<Arc<Device>> {
        self.active.clone().ok_or_else(|| FAILED.into())
    }

    /// Looks for a profile on this device. Asks no hub.
    pub fn open(&mut self) {
        self.view = View::default();
        self.draft = None;
        self.active = None;
        self.social = Arc::default();
        if !self.file.is_file() {
            self.view.phase = Phase::Empty;
            return;
        }
        match Device::resume(&self.file) {
            Ok(device) => self.activate(device),
            Err(_) => self.view.phase = Phase::Locked,
        }
    }

    fn activate(&mut self, device: Device) {
        self.view = View {
            phase: Phase::Ready,
            tag: device.root[..4].to_uppercase(),
            unseen: std::fs::read(self.file.with_extension("unseen")).is_ok_and(|id| id == device.id().as_bytes()),
            coded: device.code(&self.file).is_some_and(|code| !code.is_empty()),
            ..View::default()
        };
        self.social = Arc::default();
        self.active = Some(Arc::new(device));
        self.approval = None;
        self.draft = None;
    }

    /// Reads the profile's record again. Without the hub what is known stays.
    pub fn refresh(&mut self) -> Result<()> {
        let device = self.device()?;
        let record = match find(&self.hub(), &device.root) {
            Ok(Some(record)) => record,
            // Another hub than the one it was made on.
            Ok(None) => self.introduce(&device)?,
            Err(error) if error == DELETED => {
                self.forget()?;
                return Err(DELETED.into());
            }
            Err(error) => return Err(error),
        };
        if !record.has(&device.id()) {
            self.forget()?;
            return Err(REMOVED.into());
        }
        self.show(&record);
        Ok(())
    }

    fn show(&mut self, record: &Record) {
        self.view.phase = if record.name.is_empty() { Phase::Unnamed } else { Phase::Ready };
        self.view.name.clone_from(&record.name);
        self.view.others = self.others(record).len();
    }

    /// The profile's other devices. The code's own helper is none.
    fn others(&self, record: &Record) -> Vec<String> {
        let Some(device) = &self.active else { return Vec::new() };
        // Only a profile entered with its code or words has one, and it let this device in.
        let helper = device.code(&self.file).and(device.approver()).unwrap_or_default();
        record.devices.iter().filter(|id| **id != device.id() && *id != helper).cloned().collect()
    }

    /// Registers a profile at a hub that does not know it, with the approvals it already has.
    fn introduce(&self, device: &Device) -> Result<Record> {
        let hub = self.hub();
        let mut record = None;
        for approval in device.certificate.split('~') {
            // The hub takes them only from the first one on, with none left out.
            if approval.split(':').nth(3) == Some("link") {
                announce(&hub, device)?;
            }
            record = Some(Record::read(&hub.ask(&format!("apply:{approval}"), "")?)?);
        }
        record.ok_or_else(|| FAILED.into())
    }

    /// Makes a profile called `name`, or names the one that is here.
    pub fn create(&mut self, name: &str) -> Result<()> {
        let value = new_name(name)?;
        // A lost reply can make the draft's own claim look taken. Read the draft's record first.
        if let Some(device) = self.draft.as_ref().and_then(|draft| draft.device.as_ref()) {
            if let Some(record) = find(&self.hub(), &device.root)? {
                if !record.name.is_empty() {
                    let draft = self.draft.take().ok_or(FAILED)?;
                    return self.settle(draft, &record, true);
                }
            }
        }
        match self.hub().ask(&format!("check:{value}"), "")?.as_str() {
            "free" => {}
            word @ ("taken" | "close") => return Err(word.into()),
            _ => return Err("name".into()),
        }
        self.take_name("claim", &value, "")
    }

    /// Makes a profile of an account that so far is only on the website.
    pub fn adopt(&mut self, name: &str, password: &str) -> Result<()> {
        // AuthConstants and DirectoryConstants both limit the encoded password to 72 bytes.
        if password.len() > 72 {
            return Err("length".into());
        }
        if password.is_empty() {
            return Err("password".into());
        }
        self.take_name("migrate", &name_hex(name)?, password)
    }

    fn take_name(&mut self, kind: &str, value: &str, password: &str) -> Result<()> {
        if let Some(device) = self.active.clone().filter(|_| self.view.phase == Phase::Unnamed) {
            return self.rename_as(&device, kind, value, password);
        }
        if self.active.is_some() || self.view.phase != Phase::Empty {
            return Err(FAILED.into());
        }
        let mut draft = match self.draft.take() {
            Some(draft) => draft,
            None => Draft { secret: Secret::read(&code::make()?)?, device: None },
        };
        let result = self.name_draft(&mut draft, kind, value, password);
        match result {
            Ok(record) => self.settle(draft, &record, true),
            Err(error) => {
                self.draft = Some(draft);
                Err(error)
            }
        }
    }

    fn name_draft(&self, draft: &mut Draft, kind: &str, value: &str, password: &str) -> Result<Record> {
        let hub = self.hub();
        let root = public(&draft.secret.root());
        if draft.device.is_none() {
            // The answer to an earlier try may have been lost on the way.
            draft.device = Some(enter(&hub, &draft.secret, find(&hub, &root)?)?);
        }
        let device = draft.device.as_ref().ok_or(FAILED)?;
        let record = find(&hub, &root)?.ok_or(FAILED)?;
        if hex::encode(&record.name) == value {
            return Ok(record);
        }
        // Keep the device and code before taking the name. A lost reply or a killed app can
        // then recover the same profile with a normal refresh.
        if self.file.try_exists().map_err(|_| FAILED)? {
            // Never claim a name against another game's saved profile.
            if Device::resume(&self.file)?.id() != device.id() {
                return Err(FAILED.into());
            }
        } else {
            self.save(device, &draft.secret, true)?;
        }
        let result = change(&hub, &device.key, &root, &record, kind, value, password);
        // A definite refusal leaves an empty device. Keep uncertain outcomes for recovery.
        if matches!(result.as_ref().map_err(String::as_str), Err("password" | "taken" | "close" | "name")) {
            forget_files(&self.file, device)?;
        }
        result
    }

    /// The key file is what open() looks for. Publish it last, with all its companions in place.
    fn save(&self, device: &Device, secret: &Secret, unseen: bool) -> Result<()> {
        let backup = (self.view.phase == Phase::Locked).then(|| backup_locked(&self.file)).transpose()?;
        let save = || {
            device.save_code(&self.file, secret.code.as_ref().map_or("", |code| code.as_str()))?;
            crate::social::keep_lists(&self.file, device, &secret.lists()).map_err(|_| FAILED)?;
            if unseen {
                super::vault::write(&self.file.with_extension("unseen"), &[device.id().as_bytes()])?;
            }
            device.save(&self.file)
        };
        if let Err(error) = save() {
            rollback(&self.file, backup.as_deref())?;
            return Err(error);
        }
        Ok(())
    }

    /// Keeps a finished profile on this device.
    fn settle(&mut self, draft: Draft, record: &Record, saved: bool) -> Result<()> {
        let device = draft.device.ok_or(FAILED)?;
        if !saved {
            if let Err(error) = self.save(&device, &draft.secret, false) {
                // Free the slot for another try while the hub is still reachable.
                let helper = draft.secret.helper();
                let _ = change(&self.hub(), &helper, &device.root, record, "revoke", &device.id(), "");
                return Err(error);
            }
        }
        self.activate(device);
        self.show(record);
        self.meet(crate::social::Request::poll());
        Ok(())
    }

    /// Brings back the profile of a code, or of recovery words. Its other devices stay signed in.
    pub fn restore(&mut self, text: &str) -> Result<()> {
        // Only an explicitly locked profile can be replaced, with a backup.
        if self.active.is_some() || (self.view.phase != Phase::Locked && self.file.try_exists().map_err(|_| FAILED)?) {
            return Err(FAILED.into());
        }
        let secret = Secret::read(text)?;
        let root = public(&secret.root());
        let record = find(&self.hub(), &root)?.ok_or(code::WRONG)?;
        let device = enter(&self.hub(), &secret, Some(record))?;
        let record = find(&self.hub(), &root)?.ok_or(FAILED)?;
        self.settle(Draft { secret, device: Some(device) }, &record, false)
    }

    /// Opens a profile from an earlier launcher.
    pub fn unlock(&mut self, passphrase: &str) -> Result<()> {
        let device = Device::unlock(&self.file, passphrase).map_err(|_| "password".to_owned())?;
        self.activate(device);
        // It is open even while the hub is away.
        self.refresh().or_else(|error| if error == super::hub::OFFLINE { Ok(()) } else { Err(error) })
    }

    pub fn rename(&mut self, name: &str) -> Result<()> {
        let device = self.device()?;
        if self.view.name == name {
            return Err("same".into());
        }
        self.rename_as(&device, "claim", &new_name(name)?, "")
    }

    fn rename_as(&mut self, device: &Device, kind: &str, value: &str, password: &str) -> Result<()> {
        let hub = self.hub();
        let record = find(&hub, &device.root)?.ok_or(FAILED)?;
        let record = match change(&hub, &device.key, &device.root, &record, kind, value, password) {
            Err(error) if error == "stale" => {
                let latest = find(&hub, &device.root)?.ok_or(FAILED)?;
                change(&hub, &device.key, &device.root, &latest, kind, value, password)?
            }
            result => result?,
        };
        self.show(&record);
        self.meet(crate::social::Request::poll());
        Ok(())
    }

    /// Clears the reminder only after the game showed the code and the player continued.
    pub fn seen(&mut self) -> Result<()> {
        if self.view.unseen {
            std::fs::remove_file(self.file.with_extension("unseen")).map_err(|_| FAILED)?;
            self.view.unseen = false;
        }
        Ok(())
    }

    /// Returns the code, for the player to write down.
    pub fn code(&self) -> Option<zeroize::Zeroizing<String>> {
        self.active.as_ref()?.code(&self.file).filter(|code| !code.is_empty())
    }

    /// Signs every other device out.
    pub fn sign_out_others(&mut self) -> Result<()> {
        let device = self.device()?;
        let mut record = find(&self.hub(), &device.root)?.ok_or(FAILED)?;
        for other in self.others(&record) {
            record = change(&self.hub(), &device.key, &device.root, &record, "revoke", &other, "")?;
        }
        self.show(&record);
        Ok(())
    }

    /// Takes the profile off this device. Its code brings it back.
    pub fn leave(&mut self) -> Result<()> {
        let device = self.device()?;
        // A device cannot sign itself out, but the code's helper can. Without the hub it stays on
        // the list, which its key's end here makes harmless.
        if let Some(secret) = self.code().and_then(|code| Secret::read(&code).ok()) {
            if let Ok(Some(record)) = find(&self.hub(), &device.root) {
                let _ = change(&self.hub(), &secret.helper(), &device.root, &record, "revoke", &device.id(), "");
            }
        }
        self.forget()
    }

    /// Deletes the profile everywhere.
    pub fn delete(&mut self) -> Result<()> {
        let device = self.device()?;
        let record = find(&self.hub(), &device.root)?.ok_or(FAILED)?;
        match change(&self.hub(), &device.key, &device.root, &record, "delete", "", "") {
            Err(word) if word == DELETED => self.forget(),
            Err(error) => Err(error),
            Ok(_) => Err(FAILED.into()),
        }
    }

    /// Removes everything this device has of the profile.
    fn forget(&mut self) -> Result<()> {
        let device = self.active.take().ok_or(FAILED)?;
        self.social = Arc::default();
        self.approval = None;
        self.view = View { phase: Phase::Empty, ..View::default() };
        forget_files(&self.file, &device)
    }

    /// Brings friends, clan and lists up to date. A hub without them stops nobody from playing.
    pub fn meet(&mut self, request: crate::social::Request) {
        let Ok(device) = self.device() else { return };
        let _ = self.social.run(&self.hub(), &device, &self.file, &request);
    }
}

/// Keeps a locked profile and its key store entry together when the player restores a code.
fn backup_locked(file: &Path) -> Result<PathBuf> {
    let folder = tempfile::Builder::new()
        .prefix("player-backup-")
        .tempdir_in(file.parent().ok_or(FAILED)?)
        .map_err(|_| FAILED)?;
    let backup = folder.path().join(file.file_name().ok_or(FAILED)?);
    for extension in COMPANIONS {
        let path = file.with_extension(extension);
        if path.try_exists().map_err(|_| FAILED)? {
            std::fs::copy(path, backup.with_extension(extension)).map_err(|_| FAILED)?;
        }
    }
    // Leave the locked key in place until the replacement is complete.
    std::fs::copy(file, &backup).map_err(|_| FAILED)?;
    let _ = folder.keep();
    Ok(backup)
}

/// A failed save never published a key. Put a locked profile back if there was one.
fn rollback(file: &Path, backup: Option<&Path>) -> Result<()> {
    let mut result = Ok(());
    for extension in COMPANIONS {
        let path = file.with_extension(extension);
        if let Some(old) = backup.map(|file| file.with_extension(extension)) {
            if old.try_exists().map_err(|_| FAILED)? {
                std::fs::rename(old, path).map_err(|_| FAILED)?;
                continue;
            }
        }
        result = result.and(remove_file(path));
    }
    if let Some(old) = backup {
        std::fs::remove_file(old).map_err(|_| FAILED)?;
        std::fs::remove_dir(old.parent().ok_or(FAILED)?).map_err(|_| FAILED)?;
    }
    result
}

fn forget_files(file: &Path, device: &Device) -> Result<()> {
    // Try every file even if one removal fails. The system store needs the key file's id.
    let mut result = system::forget(file).and(remove_file(file));
    // The last two are an earlier launcher's.
    for extension in ["code", "lists", "unseen", "watch", "claim"] {
        result = result.and(remove_file(file.with_extension(extension)));
    }
    let career = device.career_path(file);
    result
        .and(remove_file(career.with_extension("pending")))
        .and(remove_file(career))
        .and(crate::social::forget_local(file, &device.id()))
}
