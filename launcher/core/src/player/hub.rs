//! One TLS 1.3 connection per endpoint while a batch of launcher requests is running.
//! The game uses the very same framed ACCOUNT packet over its own TLS connection.

use std::collections::BTreeMap;
use std::io::{self, Read, Write};
use std::net::IpAddr;
use std::sync::{Arc, Mutex, Weak};
use std::time::{Duration, Instant};

use zeroize::Zeroizing;

use super::Result;
use crate::transport::Tls;

/// The hub does not answer.
pub(super) const OFFLINE: &str = "offline";
const INVALID: &str = "failed";
/// What the hub refuses a request with. The words go to the game, which says them in its language.
const REFUSALS: [&str; 16] = [
    "busy", "close", "cooldown", "depth", "expired", "home", "invalid", "linked", "missing", "owner", "password",
    "quorum", "quota", "stale", "taken", "wait",
];
const HELLO: u8 = 0;
const OFFER: u8 = 6;
const ACCOUNT: u8 = 13;
const IDENTITY: u8 = 8;
const REPLY: u8 = 9;
const CLIENT_KEYS: u8 = 8;
const FEATURE_KEYS: u8 = 128;
const FEATURE_SERVERS: u8 = 64;

#[derive(Clone)]
pub(crate) struct Hub<'a> {
    pub host: &'a str,
    pub port: u16,
    link: Option<Arc<Link>>,
}

type Link = Mutex<Option<Tls>>;

// IDENTITY never logs this socket in. Use the smaller pre-login allowance even for signed requests.
fn reserve(now: Instant, next: &mut Instant) -> Duration {
    const INTERVAL: Duration = Duration::from_millis(500);
    const BURST: u32 = 10;
    *next = now.max(*next) + INTERVAL;
    next.saturating_duration_since(now + INTERVAL * BURST)
}

fn pace(tls: &Tls) -> Result<()> {
    static LIMITS: Mutex<BTreeMap<IpAddr, Instant>> = Mutex::new(BTreeMap::new());
    let mut limits = LIMITS.lock().map_err(|_| OFFLINE)?;
    let now = Instant::now();
    limits.retain(|_, next| *next > now);
    let wait = reserve(now, limits.entry(tls.ip).or_insert(now));
    drop(limits);
    if !wait.is_zero() {
        std::thread::sleep(wait);
    }
    Ok(())
}

// Only repeat known reads after losing a reply. Signed reads with one-use nonces, presence leases,
// pairing and web challenges need a new operation. Versioned writes may already have committed.
fn repeatable(request: &str, password: &str) -> bool {
    if !password.is_empty() {
        return false;
    }
    if let Some(body) = request.strip_prefix("home:") {
        return body == "features"
            || matches!(body.split_once(':'), Some(("lookup" | "clan" | "copy", _)))
            || body
                .strip_prefix("openrac-social-v1|")
                .is_some_and(|s| matches!(s.split('|').nth(2), Some("proof" | "visit" | "rank")));
    }
    matches!(request.split_once(':'), Some(("check" | "status" | "owner" | "certificate", _)))
}

#[cfg(test)]
type Reply = Box<dyn FnMut(&str, &str) -> Result<String>>;

/// A reply to a request that sends no password.
#[cfg(test)]
type PlainReply = Box<dyn FnMut(&str) -> Result<String>>;

#[cfg(test)]
std::thread_local! {
    static PEER: std::cell::RefCell<Option<Reply>> = const { std::cell::RefCell::new(None) };
}

#[cfg(test)]
pub(crate) fn with_peer(mut reply: PlainReply, test: impl FnOnce()) {
    with_password_peer(
        Box::new(move |request, password| {
            assert!(password.is_empty());
            reply(request)
        }),
        test,
    );
}

#[cfg(test)]
pub(crate) fn with_password_peer(reply: Reply, test: impl FnOnce()) {
    struct Clear;
    impl Drop for Clear {
        fn drop(&mut self) {
            PEER.set(None);
        }
    }
    let _clear = Clear;
    PEER.set(Some(reply));
    test();
}

/// DirectoryConstants.WORK_PREFIX is six hex digits. Only the in-memory peer asks for less.
pub(super) fn work_bytes() -> usize {
    #[cfg(test)]
    if PEER.with_borrow(Option::is_some) {
        return 1;
    }
    3
}

impl<'a> Hub<'a> {
    pub fn new(host: &'a str, port: u16) -> Self {
        // The protocol specifies no idle lifetime for launcher sockets. Drop the stream with the
        // last user of this endpoint. Only the endpoint lock spans a request and its untagged reply.
        static LINKS: Mutex<BTreeMap<(String, u16), Weak<Link>>> = Mutex::new(BTreeMap::new());
        let key = (host.strip_suffix('.').unwrap_or(host).to_ascii_lowercase(), port);
        let mut links = LINKS.lock().unwrap();
        links.retain(|_, link| link.strong_count() != 0);
        let link = links.get(&key).and_then(Weak::upgrade).or_else(|| {
            if links.len() >= 8 {
                return None;
            }
            let link = Arc::new(Link::default());
            links.insert(key, Arc::downgrade(&link));
            Some(link)
        });
        Self { host, port, link }
    }

    pub fn ask(&self, request: &str, password: &str) -> Result<String> {
        #[cfg(test)]
        if let Some(result) = PEER.with_borrow_mut(|peer| peer.as_mut().map(|ask| ask(request, password))) {
            return result;
        }
        let mut slot = self.link.as_ref().ok_or("busy")?.lock().map_err(|_| OFFLINE)?;
        if let Some(mut tls) = slot.take() {
            pace(&tls)?;
            if tls.ready().map_err(|_| OFFLINE)? {
                match exchange(&mut tls.stream, request, password) {
                    Ok(code) => {
                        *slot = Some(tls);
                        return interpret(request, code);
                    }
                    Err(Failure::Closed) if repeatable(request, password) => {}
                    Err(e) => return Err(e.into()),
                }
            }
        }
        let mut tls =
            crate::transport::connect_tls(self.host, self.port, Duration::from_secs(5)).map_err(|_| OFFLINE)?;
        pace(&tls)?;
        introduce(&mut tls.stream)?;
        pace(&tls)?;
        let code = exchange(&mut tls.stream, request, password)?;
        *slot = Some(tls);
        interpret(request, code)
    }
}

// Only a dropped connection qualifies for reconnection. A timeout or bad frame ends the attempt.
#[derive(Debug)]
enum Failure {
    Closed,
    Message(&'static str),
}

impl From<io::Error> for Failure {
    fn from(error: io::Error) -> Self {
        use io::ErrorKind::*;
        match error.kind() {
            UnexpectedEof | ConnectionAborted | ConnectionReset | NotConnected | BrokenPipe => Self::Closed,
            _ => Self::Message(OFFLINE),
        }
    }
}

impl From<&'static str> for Failure {
    fn from(message: &'static str) -> Self {
        Self::Message(message)
    }
}

impl From<Failure> for String {
    fn from(error: Failure) -> Self {
        match error {
            Failure::Closed => OFFLINE.into(),
            Failure::Message(message) => message.into(),
        }
    }
}

type FrameResult<T> = std::result::Result<T, Failure>;

fn string(data: &mut Vec<u8>, text: &str) -> FrameResult<()> {
    let length = i16::try_from(text.len()).map_err(|_| INVALID)?;
    data.extend(if length == 0 { -1i16 } else { length }.to_be_bytes());
    data.extend(text.as_bytes());
    Ok(())
}

fn send(stream: &mut impl Write, frame: &[u8]) -> FrameResult<()> {
    // One TLS write for both length and payload, even with TCP_NODELAY.
    let mut packet = Zeroizing::new(Vec::with_capacity(4 + frame.len()));
    packet.extend((frame.len() as u32).to_be_bytes());
    packet.extend_from_slice(frame);
    stream.write_all(&packet)?;
    Ok(stream.flush()?)
}

fn receive(stream: &mut impl Read) -> FrameResult<Vec<u8>> {
    receive_bounded(stream, 8192)
}

fn receive_bounded(stream: &mut impl Read, max: usize) -> FrameResult<Vec<u8>> {
    let mut length = [0; 4];
    stream.read_exact(&mut length)?;
    let size = u32::from_be_bytes(length) as usize;
    if !(1..=max).contains(&size) {
        return Err(INVALID.into());
    }
    let mut frame = vec![0; size];
    stream.read_exact(&mut frame)?;
    Ok(frame)
}

fn introduce(stream: &mut (impl Read + Write)) -> FrameResult<()> {
    let mut hello = vec![HELLO];
    string(&mut hello, "launcher-1")?;
    string(&mut hello, "Player")?;
    hello.push(CLIENT_KEYS);
    // The rest of the trailer, so a hub that requires a mod declaration admits the launcher: relay
    // protocol 0 (it relays nothing), no build, unknown disc, no width, and no mods.
    hello.extend_from_slice(&[0, 0]);
    string(&mut hello, "")?;
    hello.extend_from_slice(&[0, 0]);
    string(&mut hello, "none")?;
    send(stream, &hello)?;
    let greeting = receive(stream)?;
    let offer = receive(stream)?;
    if greeting.len() != 5 || greeting[0] != HELLO || offer.len() < 14 || offer[0] != OFFER {
        return Err(INVALID.into());
    }
    if offer[13] & (FEATURE_KEYS | FEATURE_SERVERS) != FEATURE_KEYS | FEATURE_SERVERS {
        return Err(INVALID.into());
    }
    Ok(())
}

fn exchange(stream: &mut (impl Read + Write), request: &str, password: &str) -> FrameResult<String> {
    let mut frame = Zeroizing::new(vec![ACCOUNT, IDENTITY]);
    string(&mut frame, request)?;
    string(&mut frame, password)?;
    send(stream, &frame)?;
    drop(frame);
    // Newer hubs can put a single MOTD between the offer and our answer.
    let limit = if request.starts_with("home:") { 32771 } else { 8192 };
    let mut answer = receive_bounded(stream, limit)?;
    if answer.starts_with(&[10, 3]) {
        answer = receive_bounded(stream, limit)?;
    }
    if answer.len() < 4 || answer[..2] != [ACCOUNT, REPLY] {
        return Err(INVALID.into());
    }
    let length = i16::from_be_bytes([answer[2], answer[3]]);
    if length.max(0) as usize != answer.len() - 4 || length < -1 {
        return Err(INVALID.into());
    }
    Ok(std::str::from_utf8(&answer[4..]).map_err(|_| INVALID)?.to_owned())
}

/// The hub has a newer record than the one a change was made from. Nothing was changed.
pub(crate) const STALE: &str = "stale";

fn interpret(request: &str, code: String) -> Result<String> {
    // Lookups return some refusal words as data. Pass actual errors to the game's own messages.
    let answer = (request.starts_with("check:") && matches!(code.as_str(), "taken" | "close" | "invalid"))
        || (request.starts_with("status:") && code == "missing");
    if !answer && REFUSALS.contains(&code.as_str()) {
        return Err(code);
    }
    Ok(code)
}

#[cfg(test)]
mod loopback;

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    #[test]
    fn identity_stays_within_the_pre_login_rate_even_across_batches() {
        let now = Instant::now();
        let mut next = now;
        for _ in 0..10 {
            assert_eq!(reserve(now, &mut next), Duration::ZERO);
        }
        assert_eq!(reserve(now, &mut next), Duration::from_millis(500));
        assert_eq!(reserve(now + Duration::from_millis(500), &mut next), Duration::from_millis(500));
        assert_eq!(reserve(now + Duration::from_secs(10), &mut next), Duration::ZERO);
    }

    #[test]
    fn a_lost_reply_never_replays_changes_challenges_or_nonces() {
        for request in [
            "apply:event",
            "web:CODE",
            "web:CODE:approval",
            "pair:device",
            "find:code",
            "home:publish:route",
            "home:move:route",
            "home:openrac-recovery-v1|",
            "home:openrac-finish-v1|",
            "other",
        ] {
            assert!(!repeatable(request, ""));
        }
        for op in ["poll", "pulse", "read", "fetch", "details", "receipt", "invite", "blob", "pair", "unknown"] {
            assert!(!repeatable(&format!("home:openrac-social-v1|root|device|{op}|1|x|sig"), ""));
        }
        for request in [
            "check:41",
            "owner:key",
            "status:key",
            "certificate:key",
            "home:features",
            "home:lookup:key",
            "home:clan:name",
            "home:copy:key",
            "home:openrac-social-v1|root|device|proof|1|peer|sig",
        ] {
            assert!(repeatable(request, ""));
            assert!(!repeatable(request, "password"));
        }
    }

    #[derive(Default)]
    struct Peer {
        replies: Cursor<Vec<u8>>,
        sent: Vec<u8>,
    }
    impl Read for Peer {
        fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
            self.replies.read(buf)
        }
    }
    impl Write for Peer {
        fn write(&mut self, buf: &[u8]) -> std::io::Result<usize> {
            self.sent.write(buf)
        }
        fn flush(&mut self) -> std::io::Result<()> {
            Ok(())
        }
    }
    fn replying(code: &str) -> Peer {
        let mut peer = Peer::default();
        send(peer.replies.get_mut(), &[0; 5]).unwrap();
        let mut offer = [0; 22];
        offer[0] = OFFER;
        offer[13] = FEATURE_SERVERS | FEATURE_KEYS;
        send(peer.replies.get_mut(), &offer).unwrap();
        let mut frame = vec![ACCOUNT, REPLY];
        string(&mut frame, code).unwrap();
        send(peer.replies.get_mut(), &frame).unwrap();
        introduce(&mut peer).unwrap();
        peer
    }

    #[test]
    fn only_the_fake_hub_accepts_short_registration_work() {
        assert_eq!(work_bytes(), 3);
        with_peer(Box::new(|_| unreachable!()), || assert_eq!(work_bytes(), 1));
        assert_eq!(work_bytes(), 3);
    }

    #[test]
    fn lookups_pass_on_the_hubs_limits() {
        for (request, refusal) in [("check:41", "quota"), ("status:41", "busy")] {
            let reply = exchange(&mut replying(refusal), request, "").unwrap();
            assert_eq!(interpret(request, reply), Err(refusal.into()));
        }
        for (request, answer) in
            [("check:41", "taken"), ("check:41", "close"), ("check:41", "invalid"), ("status:41", "missing")]
        {
            let reply = exchange(&mut replying(answer), request, "").unwrap();
            assert_eq!(interpret(request, reply).unwrap(), answer);
        }
    }

    #[test]
    fn the_hub_offer_precedes_a_framed_directory_request() {
        let mut peer = replying("free");
        assert_eq!(exchange(&mut peer, "check:41", "").unwrap(), "free");
        let mut sent = Cursor::new(peer.sent);
        let hello = receive(&mut sent).unwrap();
        let mut trailer = vec![CLIENT_KEYS, 0, 0];
        string(&mut trailer, "").unwrap();
        trailer.extend_from_slice(&[0, 0]);
        string(&mut trailer, "none").unwrap();
        assert_eq!(hello.first(), Some(&HELLO));
        assert!(hello.ends_with(&trailer));
        let mut expected = vec![ACCOUNT, IDENTITY];
        string(&mut expected, "check:41").unwrap();
        string(&mut expected, "").unwrap();
        assert_eq!(receive(&mut sent).unwrap(), expected);
    }

    #[test]
    fn no_credentials_to_a_legacy_hub() {
        let mut peer = Peer::default();
        send(peer.replies.get_mut(), &[0; 5]).unwrap();
        send(peer.replies.get_mut(), &[OFFER; 22]).unwrap();
        assert!(introduce(&mut peer).and_then(|_| exchange(&mut peer, "apply:test", "old password")).is_err());
        assert!(!peer.sent.windows(12).any(|s| s == b"old password"));
        assert!(receive(&mut Cursor::new(u32::MAX.to_be_bytes())).is_err());
    }
}
