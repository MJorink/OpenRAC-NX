//! The profile's steps against a small hub with the real one's rules.
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::rc::Rc;

use super::*;
use crate::player::{checked, hub::with_password_peer};

#[derive(Clone, Default)]
struct Account {
    version: u64,
    name: String,
    devices: Vec<String>,
    deleted: bool,
}

/// OpenRAC/Server's IdentityChanges, ProfileRevision, Certificates and DevicePairings, in short.
#[derive(Default)]
struct Directory {
    accounts: BTreeMap<String, Account>,
    paths: BTreeMap<String, String>,
    waiting: Vec<String>,
    /// Accounts of the website that no key has yet, with their passwords.
    website: BTreeMap<String, String>,
    /// The hub is away.
    away: bool,
    /// Lose a successful claim after applying it.
    lose_claim: bool,
    /// Another device wins one revision before a change reaches the directory.
    stale: bool,
    /// Another player takes the name between checking it and claiming it.
    take_after_check: bool,
    cooldown: bool,
}

impl Directory {
    fn describe(&self, root: &str) -> String {
        match self.accounts.get(root) {
            None => "missing".into(),
            Some(account) if account.deleted => "deleted".into(),
            Some(account) => {
                let name = hex::encode(&account.name);
                format!("ok:{}:{name}:{}:0:0:0", account.version, account.devices.join(","))
            }
        }
    }

    fn taken(&self, name: &str) -> bool {
        self.website.contains_key(name) || self.accounts.values().any(|account| account.name.eq_ignore_ascii_case(name))
    }

    fn apply(&mut self, record: &str, password: &str) -> Result<String> {
        let refuse = |word: &str| Err(word.to_owned());
        let (body, signature) = record.rsplit_once(':').unwrap();
        let fields = body.split(':').collect::<Vec<_>>();
        let ["openrac-id-v1", root, version, kind, author, value, _] = fields[..] else { return refuse("invalid") };
        assert!(checked(author, body, signature));
        let text = || String::from_utf8(hex::decode(value).unwrap()).unwrap();
        let version = version.parse::<u64>().unwrap();
        let mut account = self.accounts.get(root).cloned().unwrap_or_default();
        if kind == "claim" && std::mem::take(&mut self.stale) {
            return refuse("stale");
        }
        if kind == "claim" && self.cooldown {
            return refuse("cooldown");
        }
        if version != account.version + 1 || account.deleted {
            return refuse("stale");
        }
        let owner = if matches!(kind, "start" | "recover") {
            author == root
        } else {
            account.devices.iter().any(|d| d == author)
        };
        if !owner {
            return refuse("owner");
        }
        account.version = version;
        match kind {
            "start" => {
                account.devices = vec![value.into()];
                self.paths.insert(value.into(), record.into());
            }
            "recover" => {
                let start = self.paths[&account.devices[0]].split('~').next().unwrap().to_owned();
                account.devices = vec![value.into()];
                self.paths.insert(value.into(), format!("{start}~{record}"));
            }
            "link" => {
                if !self.waiting.iter().any(|device| device == value) {
                    return refuse("expired");
                }
                self.waiting.retain(|device| device != value);
                account.devices.push(value.into());
                self.paths.insert(value.into(), format!("{}~{record}", self.paths[author]));
            }
            "revoke" if author != value => account.devices.retain(|device| device != value),
            "claim" if account.name.eq_ignore_ascii_case(&text()) || !self.taken(&text()) => account.name = text(),
            "claim" => return refuse("taken"),
            "migrate" => {
                if self.website.get(&text()).is_none_or(|known| known != password) {
                    return refuse("password");
                }
                self.website.remove(&text());
                account.name = text();
            }
            "delete" => account.deleted = true,
            _ => return refuse("invalid"),
        }
        self.accounts.insert(root.into(), account);
        if kind == "claim" && std::mem::take(&mut self.lose_claim) {
            return refuse("offline");
        }
        Ok(self.describe(root))
    }

    fn ask(&mut self, request: &str, password: &str) -> Result<String> {
        if self.away {
            return Err("offline".into());
        }
        let (kind, value) = request.split_once(':').unwrap();
        assert!(password.is_empty() || value.contains(":migrate:"));
        match kind {
            "status" => Ok(self.describe(value)),
            "check" => {
                let name = String::from_utf8(hex::decode(value).unwrap()).unwrap();
                if std::mem::take(&mut self.take_after_check) {
                    self.website.insert(name, "other".into());
                    return Ok("free".into());
                }
                Ok(if self.taken(&name) { "taken" } else { "free" }.into())
            }
            "pair" => {
                self.waiting.push(value.split(':').next().unwrap().into());
                Ok("a code".into())
            }
            "certificate" => Ok(self.paths.get(value).cloned().unwrap_or_default()),
            "apply" => self.apply(value, password),
            // No friends here: the profile must work without them.
            _ => Err("missing".into()),
        }
    }
}

/// A device of a player, with a launcher of its own.
struct Launcher {
    _folder: tempfile::TempDir,
    player: Player,
}

impl Launcher {
    fn new() -> Self {
        let folder = tempfile::tempdir().unwrap();
        let mut player =
            Player { file: folder.path().join("player.key"), host: "hub".into(), port: 1, ..Player::default() };
        player.open();
        assert_eq!(player.view.phase, Phase::Empty);
        Self { _folder: folder, player }
    }

    /// Starts the launcher again.
    fn restart(&mut self) -> Result<()> {
        self.player.open();
        self.player.refresh()
    }
}

fn with_hub(test: impl FnOnce(&Rc<RefCell<Directory>>)) {
    let hub = Rc::new(RefCell::new(Directory::default()));
    let peer = hub.clone();
    with_password_peer(Box::new(move |request, password| peer.borrow_mut().ask(request, password)), || test(&hub));
}

#[test]
fn a_name_is_all_a_new_profile_needs() {
    with_hub(|_| {
        let mut one = Launcher::new();
        one.player.create("Ratchet").unwrap();
        assert_eq!((one.player.view.phase, one.player.view.name.as_str()), (Phase::Ready, "Ratchet"));
        assert_eq!((one.player.view.coded, one.player.view.others), (true, 0));
        let code = one.player.code().unwrap();
        one.restart().unwrap();
        assert_eq!(one.player.view.name, "Ratchet");
        assert_eq!(one.player.code().unwrap(), code);
        assert_eq!(one.player.create("Clank"), Err("failed".into()));
    });
}

#[test]
fn the_code_brings_the_profile_to_another_device_and_the_first_stays() {
    with_hub(|_| {
        let (mut phone, mut computer) = (Launcher::new(), Launcher::new());
        phone.player.create("Ratchet").unwrap();
        let code = phone.player.code().unwrap();
        assert_eq!(computer.player.restore("ABCD-EFGH-JKLM-NPQR"), Err("code".into()));
        assert_eq!(computer.player.restore("nonsense"), Err("code".into()));
        computer.player.restore(&code).unwrap();
        assert_eq!((computer.player.view.name.as_str(), computer.player.view.others), ("Ratchet", 1));
        phone.restart().unwrap();
        assert_eq!((phone.player.view.phase, phone.player.view.others), (Phase::Ready, 1));

        computer.player.sign_out_others().unwrap();
        assert_eq!(computer.player.view.others, 0);
        assert_eq!(phone.restart(), Err("removed".into()));
        assert_eq!(phone.player.view.phase, Phase::Empty);
        assert!(!phone.player.file.exists());

        // The code still works after that, and leaving frees the device's place.
        phone.player.restore(&code).unwrap();
        phone.player.leave().unwrap();
        assert_eq!(phone.player.view.phase, Phase::Empty);
        computer.restart().unwrap();
        assert_eq!(computer.player.view.others, 0);
    });
}

#[test]
fn a_website_account_becomes_the_profile() {
    with_hub(|hub| {
        hub.borrow_mut().website.insert("Ratchet".into(), "a password".into());
        let mut one = Launcher::new();
        assert_eq!(one.player.create("Ratchet"), Err("taken".into()));
        assert_eq!(one.player.adopt("Ratchet", ""), Err("password".into()));
        assert_eq!(one.player.adopt("Ratchet", "wrong"), Err("password".into()));
        // A refused password leaves this device without a profile, and the next try goes on.
        assert_eq!(one.player.view.phase, Phase::Empty);
        one.player.adopt("Ratchet", "a password").unwrap();
        let mut other = Launcher::new();
        assert_eq!(other.player.adopt("Ratchet", "a password"), Err("password".into()));
        assert!(!other.player.file.exists());
        assert_eq!((one.player.view.name.as_str(), one.player.view.coded), ("Ratchet", true));
        assert_eq!(hub.borrow().accounts.values().filter(|account| !account.name.is_empty()).count(), 1);
    });
}

#[test]
fn recovery_words_sign_the_old_devices_out_only_once() {
    with_hub(|hub| {
        let words = "abandon ".repeat(23) + "art";
        let secret = Secret::read(&words).unwrap();
        let root = public(&secret.root());
        let old = SigningKey::from_bytes(&[5; 32]);
        let start = event(&secret.root(), &root, 1, "start", &public(&old));
        hub.borrow_mut().apply(&start, "").unwrap();
        let claim = event(&old, &root, 2, "claim", &hex::encode("Clank"));
        hub.borrow_mut().apply(&claim, "").unwrap();

        let (mut phone, mut computer) = (Launcher::new(), Launcher::new());
        phone.player.restore(&words).unwrap();
        assert_eq!((phone.player.view.name.as_str(), phone.player.view.others), ("Clank", 0));
        assert!(!phone.player.view.coded && phone.player.code().is_none());
        computer.player.restore(&words).unwrap();
        phone.restart().unwrap();
        assert_eq!((phone.player.view.phase, phone.player.view.others), (Phase::Ready, 1));
    });
}

#[test]
fn an_interrupted_restore_keeps_the_list_key_for_the_first_game_change() {
    let (mut phone, mut computer) = (Launcher::new(), Launcher::new());
    let words = "abandon ".repeat(23) + "art";
    let secret = Secret::read(&words).unwrap();
    let root = public(&secret.root());
    // The directory works but the first requests for lists fail on both devices.
    with_hub(|hub| {
        let start = event(&secret.root(), &root, 1, "start", &public(&secret.helper()));
        hub.borrow_mut().apply(&start, "").unwrap();
        phone.player.restore(&words).unwrap();
        computer.player.restore(&words).unwrap();
        phone.restart().unwrap();
    });

    // Keep the first signed list exactly as the game wrote it for the other device to read.
    let mut signed = String::new();
    let home = move |request: &str| {
        let value = request.strip_prefix("home:").unwrap();
        let mut revision = if signed.is_empty() { 0 } else { 2 };
        if value.starts_with("lookup:") {
            return Ok(serde_json::json!({"root":root,"name":"Nova","id":1,"version":3,"revision":revision,
                "ready":0,"blocked":0,"recovered":0,"backup":"","hub":"04".repeat(32),"now":100,"profile":""})
            .to_string());
        }
        match value.split('|').nth(3).unwrap() {
            "poll" | "read" => {}
            "profile" => revision += 1,
            "blob" => {
                assert!(signed.is_empty());
                signed = value.to_owned();
                revision = 2;
            }
            "fetch" => return Ok(serde_json::json!({"version":2,"signed":signed}).to_string()),
            _ => unreachable!(),
        }
        Ok(serde_json::json!({"revision":revision,"blob":if signed.is_empty() { 0 } else { 2 },
            "hash":crate::sha256_hex(signed.as_bytes()),"visible":false,"friends":[],"blocks":[],"inbox":[],
            "trusted":[],"clan":null,"unsynced":0})
        .to_string())
    };
    crate::saves::with_data_home(phone._folder.path(), || {
        crate::player::hub::with_peer(Box::new(home), || {
            let device = Arc::downgrade(phone.player.active.as_ref().unwrap());
            phone.player.social.prepare("hub:1", &phone.player.file);
            let command = format!("change2 favourite {} 0", hex::encode("example.org:7177"));
            let reply = phone.player.social.game(&device, &command, crate::online::OnlineGame::Rac3);
            assert_eq!(reply.as_deref(), Some("ok "));
            let other = &computer.player;
            let request = crate::social::Request::poll();
            let view = other.social.run(&other.hub(), &other.device().unwrap(), &other.file, &request).unwrap();
            assert_eq!(serde_json::to_value(view).unwrap()["favourites"][0], "example.org:7177");
        });
    });
}

#[test]
fn a_profile_opens_without_the_hub_and_moves_to_a_new_one() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        hub.borrow_mut().away = true;
        assert_eq!(one.player.create("Ratchet"), Err("offline".into()));
        hub.borrow_mut().away = false;
        one.player.create("Ratchet").unwrap();
        hub.borrow_mut().away = true;
        assert_eq!(one.restart(), Err("offline".into()));
        assert_eq!(one.player.view.phase, Phase::Ready);
        // A hub that never heard of it learns its approvals, and asks for a name.
        *hub.borrow_mut() = Directory::default();
        one.restart().unwrap();
        assert_eq!(one.player.view.phase, Phase::Unnamed);
        one.player.create("Clank").unwrap();
        assert_eq!((one.player.view.phase, one.player.view.name.as_str()), (Phase::Ready, "Clank"));
    });
}

#[test]
fn a_deleted_profile_is_gone_on_every_device() {
    with_hub(|_| {
        let (mut phone, mut computer) = (Launcher::new(), Launcher::new());
        phone.player.create("Ratchet").unwrap();
        let code = phone.player.code().unwrap();
        computer.player.restore(&code).unwrap();
        phone.player.rename("Clank").unwrap();
        assert_eq!(phone.player.view.name, "Clank");
        phone.player.delete().unwrap();
        assert_eq!(phone.player.view.phase, Phase::Empty);
        assert_eq!(std::fs::read_dir(phone.player.file.parent().unwrap()).unwrap().count(), 0);
        assert_eq!(computer.restart(), Err("deleted".into()));
        assert_eq!(phone.player.restore(&code), Err("deleted".into()));
    });
}

#[test]
fn hub_records_are_checked() {
    let id = "ab".repeat(32);
    let record = Record::read(&format!("ok:4::{id}:0:0:0")).unwrap();
    assert!(record.name.is_empty() && record.version == 4 && record.has(&id));
    for text in [
        "missing".to_owned(),
        format!("ok:0::{id}:0:0:0"),
        format!("ok:4:zz:{id}:0:0:0"),
        format!("ok:4:0a:{id}:0:0:0"),
        "ok:4::ab:0:0:0".into(),
        format!("ok:4::{}:0:0:0", vec![id.as_str(); 17].join(",")),
    ] {
        assert!(Record::read(&text).is_err(), "{text}");
    }
}

#[test]
fn a_lost_claim_reuses_the_same_device() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        hub.borrow_mut().lose_claim = true;
        assert_eq!(one.player.create("Nova"), Err("offline".into()));
        one.player.create("Nova").unwrap();
        let code = one.player.code().unwrap();
        one.restart().unwrap();
        assert_eq!(one.player.code().unwrap(), code);
        assert!(one.player.view.unseen);
        one.player.seen().unwrap();
        one.restart().unwrap();
        assert!(!one.player.view.unseen);
        assert_eq!(hub.borrow().accounts.len(), 1);
    });
}

#[test]
fn a_restart_after_a_lost_claim_keeps_the_code() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        hub.borrow_mut().lose_claim = true;
        assert_eq!(one.player.create("Nova"), Err("offline".into()));
        one.restart().unwrap();
        assert_eq!(one.player.view.name, "Nova");
        assert!(one.player.view.unseen && one.player.code().is_some());
    });
}

#[test]
fn an_unwritable_vault_does_not_take_a_name() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        std::fs::write(&one.player.file, "not a directory").unwrap();
        one.player.file.push("player.key");
        assert!(one.player.create("Nova").is_err());
        assert!(!hub.borrow().taken("Nova"));
    });
}

#[test]
fn a_failed_restore_leaves_no_device_and_can_be_retried() {
    with_hub(|_| {
        let (mut first, mut other) = (Launcher::new(), Launcher::new());
        first.player.create("Nova").unwrap();
        let code = first.player.code().unwrap();
        let file = other.player.file.clone();
        for extension in ["code", "lists", "vault"] {
            let blocked = file.with_extension(extension);
            std::fs::create_dir(&blocked).unwrap();
            assert!(other.player.restore(&code).is_err());
            assert!(!file.exists());
            assert!(other.player.active.is_none());
            other.player.open();
            assert_eq!(other.player.view.phase, Phase::Empty);
            std::fs::remove_dir(blocked).unwrap();
            assert_eq!(std::fs::read_dir(file.parent().unwrap()).unwrap().count(), 0);
            first.restart().unwrap();
            assert_eq!(first.player.view.others, 0);
        }
        other.player.restore(&code).unwrap();
        other.restart().unwrap();
        assert_eq!(other.player.code().unwrap(), code);
    });
}

#[test]
fn the_owner_can_change_capitals() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        one.player.create("abc").unwrap();
        one.player.rename("AbC").unwrap();
        one.restart().unwrap();
        assert_eq!(one.player.view.name, "AbC");
        assert_eq!(one.player.rename("AbC"), Err("same".into()));
        assert_eq!(Launcher::new().player.create("abc"), Err("taken".into()));
        hub.borrow_mut().cooldown = true;
        assert_eq!(one.player.rename("ABC"), Err("cooldown".into()));
        assert_eq!(one.player.view.name, "AbC");
    });
}

#[test]
fn names_and_stale_changes() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        for name in ["ab", "abcdefghijklmnopq", "a b", "🌊", "éee", "<script>", "%s", "../"] {
            assert_eq!(one.player.create(name), Err("name".into()));
        }
        one.player.create("abc").unwrap();
        assert_eq!(Launcher::new().player.create("ABC"), Err("taken".into()));
        assert_eq!(one.player.rename("abc"), Err("same".into()));
        hub.borrow_mut().stale = true;
        one.player.rename("abcdefghijklmnop").unwrap();
        assert_eq!(one.player.view.name, "abcdefghijklmnop");
    });
}

#[test]
fn offline_delete_keeps_the_vault_and_logout_is_local() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        one.player.create("Nova").unwrap();
        let code = one.player.code().unwrap();
        assert!(one.player.restore(&code).is_err());
        hub.borrow_mut().away = true;
        assert_eq!(one.player.delete(), Err("offline".into()));
        assert_eq!(one.player.code().unwrap(), code);
        one.player.leave().unwrap();
        assert!(!one.player.file.exists());
        assert_eq!(one.player.restore(&code), Err("offline".into()));
        hub.borrow_mut().away = false;
        one.player.restore(&code).unwrap();
        assert_eq!(one.player.view.name, "Nova");
    });
}

#[test]
fn logout_and_delete_report_files_they_cannot_remove() {
    with_hub(|hub| {
        for delete in [false, true] {
            let mut one = Launcher::new();
            one.player.create(if delete { "Nova" } else { "Pilot" }).unwrap();
            let file = one.player.file.clone();
            let blocked = if delete { file.with_extension("code") } else { file.clone() };
            std::fs::remove_file(&blocked).unwrap();
            std::fs::create_dir(&blocked).unwrap();
            let result = if delete { one.player.delete() } else { one.player.leave() };
            assert_eq!(result, Err("failed".into()));
            assert!(one.player.active.is_none());
            assert!(!file.is_file() && !file.with_extension("vault").exists());
            assert!(!file.with_extension("unseen").exists() && !file.with_extension("lists").exists());
        }
        assert!(hub.borrow().accounts.values().any(|account| account.deleted));
    });
}

#[test]
fn website_password_reaches_the_hub_in_utf8() {
    with_hub(|hub| {
        let password = "ą ü🙂".to_owned() + &"x".repeat(63);
        assert_eq!(password.len(), 72);
        hub.borrow_mut().website.insert("Nova".into(), password.clone());
        let mut one = Launcher::new();
        assert_eq!(one.player.adopt("Nova", &format!("{password}x")), Err("length".into()));
        let command = format!("adopt 4e6f7661 {}", hex::encode(&password));
        crate::player::desk::run_for_test(&command, &mut one.player).unwrap();
        assert!(one.player.view.unseen && one.player.code().is_some());
    });
}

#[test]
fn only_one_player_takes_a_name() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        hub.borrow_mut().take_after_check = true;
        assert_eq!(one.player.create("Nova"), Err("taken".into()));
        assert!(!one.player.file.exists());
        one.player.create("Pilot").unwrap();
        one.player.rename("Comet").unwrap();
        hub.borrow_mut().cooldown = true;
        assert_eq!(one.player.rename("Orion"), Err("cooldown".into()));
        assert_eq!(one.player.view.name, "Comet");
    });
}

#[test]
fn a_full_profile_keeps_the_devices_it_has() {
    with_hub(|hub| {
        let mut one = Launcher::new();
        one.player.create("Nova").unwrap();
        let code = one.player.code().unwrap();
        let root = one.player.device().unwrap().root.clone();
        {
            let mut hub = hub.borrow_mut();
            let account = hub.accounts.get_mut(&root).unwrap();
            for n in account.devices.len()..DEVICES {
                account.devices.push(format!("{n:064x}"));
            }
        }
        let mut other = Launcher::new();
        assert_eq!(other.player.restore(&code), Err("full".into()));
        assert!(!other.player.file.exists());
        one.player.sign_out_others().unwrap();
        other.player.restore(&code).unwrap();
    });
}

#[test]
fn a_failed_replacement_keeps_the_locked_profile_together() {
    let mut one = Launcher::new();
    let file = one.player.file.clone();
    for extension in ["key", "code", "vault"] {
        std::fs::write(file.with_extension(extension), extension).unwrap();
    }
    one.player.open();
    assert_eq!(one.player.view.phase, Phase::Locked);
    // The invalid root stops the device write after the code and list key have been saved.
    let device = Device::new("invalid".into()).unwrap();
    let secret = Secret::read(&("abandon ".repeat(23) + "art")).unwrap();
    assert!(one.player.save(&device, &secret, false).is_err());
    for extension in ["key", "code", "vault"] {
        assert_eq!(std::fs::read_to_string(file.with_extension(extension)).unwrap(), extension);
    }
    assert!(!file.with_extension("lists").exists());
    assert_eq!(std::fs::read_dir(one._folder.path()).unwrap().count(), 3);
}

#[test]
fn a_locked_file_survives_restore() {
    with_hub(|_| {
        let mut one = Launcher::new();
        one.player.create("Nova").unwrap();
        let code = one.player.code().unwrap();
        for bytes in ["", "ORACKEY1"] {
            let mut other = Launcher::new();
            let file = other.player.file.clone();
            std::fs::write(&file, bytes).unwrap();
            std::fs::write(file.with_extension("vault"), "old").unwrap();
            other.player.open();
            assert_eq!(other.player.view.phase, Phase::Locked);
            assert!(other.player.create("Clank").is_err());
            assert_eq!(std::fs::read(&file).unwrap(), bytes.as_bytes());
            other.player.restore(&code).unwrap();
            let backup = std::fs::read_dir(file.parent().unwrap())
                .unwrap()
                .map(|entry| entry.unwrap().path())
                .find(|path| path.join("player.key").is_file())
                .unwrap()
                .join("player.key");
            assert_eq!(std::fs::read(&backup).unwrap(), bytes.as_bytes());
            assert_eq!(std::fs::read(backup.with_extension("vault")).unwrap(), b"old");
            other.restart().unwrap();
            assert_eq!(other.player.view.name, "Nova");
        }
    });
}

/// Run only with a disposable local TLS hub and an isolated launcher home.
#[test]
#[ignore = "requires a local test hub on 127.0.0.1 and SIGNED_HUB"]
fn two_profiles_on_a_local_hub() {
    let port = std::env::var("SIGNED_HUB").unwrap().parse::<u16>().unwrap();
    let (mut first, mut second) = (Launcher::new(), Launcher::new());
    for launcher in [&mut first, &mut second] {
        launcher.player.host = "127.0.0.1".into();
        launcher.player.port = port;
    }
    let suffix = hex::encode(crate::player::random::<4>().unwrap());
    let first_name = format!("Pilot{suffix}");
    let second_name = format!("Comet{suffix}");
    let renamed = format!("Orion{suffix}");
    first.player.create(&first_name).unwrap();
    second.player.create(&second_name).unwrap();
    let code = first.player.code().unwrap();
    first.player.leave().unwrap();
    first.player.restore(&code).unwrap();
    assert_eq!(first.player.view.name, first_name);
    first.player.rename(&renamed).unwrap();
    first.restart().unwrap();
    assert_eq!(first.player.view.name, renamed);
    let capitals = format!("COMET{suffix}");
    second.player.rename(&capitals).unwrap();
    second.restart().unwrap();
    assert_eq!(second.player.view.name, capitals);
    first.player.delete().unwrap();
    second.player.delete().unwrap();
    assert_eq!(first.player.restore(&code), Err("deleted".into()));
}
