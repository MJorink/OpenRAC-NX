//! Signs the player in to the website, which shows a code of eight letters. The hub's exact
//! challenge stays here until the player says yes in the game.
use super::{find, now, Device, Hub, Player, Result, FAILED};

const INVALID: &str = "invalid";
const EXPIRED: &str = "expired";

/// Who asks to be signed in.
#[derive(Clone, Debug)]
pub(in crate::player) struct Question {
    pub site: String,
    /// "near" for a browser on this player's own network, "far" or "unknown".
    pub network: &'static str,
}

pub(super) struct Approval {
    text: String,
    code: String,
    until: u64,
    name: String,
}

fn trusted(site: &str) -> bool {
    site == "https://openrac.dev" || (cfg!(debug_assertions) && site == "http://localhost:3000")
}

fn valid_code(code: &str) -> bool {
    code.len() == 8 && code.bytes().all(|b| b.is_ascii_uppercase() || matches!(b, b'2'..=b'7'))
}

fn lower_hex(text: &str) -> bool {
    text.bytes().all(|b| b.is_ascii_digit() || matches!(b, b'a'..=b'f'))
}

fn challenge(text: &str, key: &str, code: &str, time: u64) -> Result<(Question, u64)> {
    let fields = text.split(':').collect::<Vec<_>>();
    let ["openrac-web-v1", hub, shown, site, nonce, tail @ ..] = fields.as_slice() else {
        return Err(INVALID.into());
    };
    let (network, deadline) = match tail {
        ["near", end] => ("near", end),
        ["far", end] => ("far", end),
        [end] => ("unknown", end),
        _ => return Err(INVALID.into()),
    };
    let until = deadline.parse::<u64>().map_err(|_| INVALID)?;
    if until.to_string() != *deadline || until <= time || until > time + 120 {
        return Err(EXPIRED.into());
    }
    let decoded = String::from_utf8(hex::decode(site).map_err(|_| INVALID)?).map_err(|_| INVALID)?;
    if *hub != key
        || hub.len() != 64
        || !lower_hex(hub)
        || *shown != code
        || !valid_code(code)
        || nonce.len() != 64
        || !lower_hex(nonce)
        || !lower_hex(site)
        || !trusted(&decoded)
    {
        return Err(INVALID.into());
    }
    Ok((Question { site: decoded, network }, until))
}

/// Returns the name the website will know this device by. Only a profile that is in order signs in.
fn current(hub: &Hub, device: &Device) -> Result<String> {
    let record = find(hub, &device.root)?.ok_or(FAILED)?;
    if !record.has(&device.id()) || record.name.is_empty() {
        return Err(FAILED.into());
    }
    Ok(record.name)
}

impl Player {
    /// Reads what the website's code asks for. Nothing is signed before `approve`.
    pub fn website(&mut self, code: &str) -> Result<()> {
        self.decline();
        let code = code.trim().to_ascii_uppercase();
        if !valid_code(&code) {
            return Err(INVALID.into());
        }
        let device = self.device()?;
        let hub = self.hub();
        let name = current(&hub, &device)?;
        let (key, _) = crate::social::features(&hub)?;
        let text = hub.ask(&format!("web:{code}"), "")?;
        let (question, until) = challenge(&text, &key, &code, now())?;
        self.approval = Some(Approval { text, code, until, name });
        self.view.question = Some(question);
        Ok(())
    }

    pub fn decline(&mut self) {
        self.approval = None;
        self.view.question = None;
    }

    /// Signs in the browser that `website` showed.
    pub fn approve(&mut self) -> Result<()> {
        self.view.question = None;
        let pending = self.approval.take().ok_or(EXPIRED)?;
        let device = self.device()?;
        let hub = self.hub();
        if pending.until <= now() {
            return Err(EXPIRED.into());
        }
        if current(&hub, &device)? != pending.name || pending.until <= now() {
            return Err(INVALID.into());
        }
        let signature = device.social_sign(&format!("{}:{}:{}", pending.text, device.root, device.id()));
        if hub.ask(&format!("web:{}:{}:{}:{signature}", pending.code, device.root, device.id()), "")? != "ok" {
            return Err(INVALID.into());
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::player::{checked, hub::with_peer};

    #[test]
    fn exact_origin_key_nonce_code_network_and_time() {
        let key = "ab".repeat(32);
        let site = "https://openrac.dev";
        let code = "ABCD2345";
        let text = format!("openrac-web-v1:{key}:{code}:{}:{}:far:1120", hex::encode(site), "01".repeat(32));
        let read = |input: &str| challenge(input, &key, code, 1000);
        assert_eq!(read(&text).unwrap().0.network, "far");
        assert_eq!(read(&text.replace(":far", ":near")).unwrap().0.network, "near");
        assert_eq!(read(&text.replace(":far", "")).unwrap().0.network, "unknown");
        for invalid in [
            text.replace("far", "same"),
            text.replace("1120", "1000"),
            text.replace("1120", "1121"),
            text.replace("1120", "01120"),
            text.replace("1120", "1120:x"),
            text.replace(&key, &"ef".repeat(32)),
            text.replace("ABCD", "ABCE"),
            text.replace(&"01".repeat(32), "00"),
            text.replace(&"01".repeat(32), &"AB".repeat(32)),
            text.replace(&hex::encode(site), "ff"),
            text.replace(&hex::encode(site), &hex::encode(format!("{site}\n"))),
            text.replace(&hex::encode(site), &hex::encode("a".repeat(1024))),
            text.replace(&hex::encode(site), &hex::encode("https://openrac.dev.example")),
        ] {
            assert!(read(&invalid).is_err());
        }
        assert_eq!(trusted("http://localhost:3000"), cfg!(debug_assertions));
        assert!(!trusted("http://localhost:3001"));
        assert!(!valid_code("abcd1234"));
    }

    #[test]
    fn only_yes_can_sign_the_exact_reply_once() {
        let device = Device::new("ab".repeat(32)).unwrap();
        let id = device.id();
        let key = "ef".repeat(32);
        let text = format!(
            "openrac-web-v1:{key}:ABCD2345:{}:{}:near:{}",
            hex::encode("https://openrac.dev"),
            "01".repeat(32),
            now() + 120
        );
        let mut player = Player::default();
        player.activate(device);
        let calls = std::rc::Rc::new(std::cell::Cell::new(0));
        let signed = calls.clone();
        with_peer(
            Box::new(move |request| {
                if request.starts_with("status:") {
                    return Ok(format!("ok:2:4e69636b:{id}:0:0:0"));
                }
                if request == "home:features" {
                    return Ok(format!("4,{key},{}", now()));
                }
                if request == "web:ABCD2345" {
                    return Ok(text.clone());
                }
                let root = "ab".repeat(32);
                let signature = request.strip_prefix(&format!("web:ABCD2345:{root}:{id}:")).unwrap();
                assert!(checked(&id, &format!("{text}:{root}:{id}"), signature));
                signed.set(signed.get() + 1);
                Ok("ok".into())
            }),
            || {
                assert!(player.website("ABCD234").is_err());
                player.website("abcd2345").unwrap();
                assert_eq!(player.view.question.as_ref().unwrap().network, "near");
                assert_eq!(calls.get(), 0);
                player.decline();
                assert!(player.approve().is_err());
                player.website("ABCD2345").unwrap();
                player.approval.as_mut().unwrap().until = 0;
                assert_eq!(player.approve(), Err(EXPIRED.into()));
                assert_eq!(calls.get(), 0);
                player.website("ABCD2345").unwrap();
                player.approve().unwrap();
                assert_eq!(calls.get(), 1);
                assert!(player.approve().is_err());
            },
        );
    }
}
