//! TLS 1.3 for the game server, hub and mod-set store. The port and launcher share one pin per
//! normalized host and port. Nothing from the caller can be written before authentication.

use std::fs::{self, OpenOptions};
use std::io::{self, Read, Write};
use std::net::{IpAddr, SocketAddr, TcpStream, ToSocketAddrs};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{mpsc, Arc, OnceLock};
use std::time::{Duration, Instant};

use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
use rustls::client::{verify_server_cert_signed_by_trust_anchor, WebPkiServerVerifier};
use rustls::crypto::{ring, CryptoProvider};
use rustls::pki_types::{CertificateDer, ServerName, UnixTime};
use rustls::server::ParsedCertificate;
use rustls::{
    CertificateError, ClientConfig, ClientConnection, DigitallySignedStruct, Error, RootCertStore, SignatureScheme,
};

use crate::multiplayer::address;
use crate::sha256_hex;

/// The cryptography of every TLS connection. rustls marks ring's as deprecated because it has no
/// post-quantum key exchange. Its other one, aws-lc-rs, is a C library to build for every platform.
#[expect(deprecated, reason = "ring builds on every platform the launcher ships on")]
pub(crate) fn crypto() -> CryptoProvider {
    ring::default_provider()
}

/// A verified TLS connection or an explicitly configured legacy stream.
pub(crate) trait Connection: Read + Write {}
impl<T: Read + Write> Connection for T {}

/// The public verifier handles all signature proofs. Only private, self-signed leaves can use TOFU.
#[derive(Debug)]
struct Verifier {
    public: Arc<WebPkiServerVerifier>,
    private: bool,
    self_signed: AtomicBool,
}

impl ServerCertVerifier for Verifier {
    fn verify_server_cert(
        &self,
        leaf: &CertificateDer<'_>,
        chain: &[CertificateDer<'_>],
        name: &ServerName<'_>,
        ocsp: &[u8],
        now: UnixTime,
    ) -> Result<ServerCertVerified, Error> {
        match self.public.verify_server_cert(leaf, chain, name, ocsp, now) {
            Err(Error::InvalidCertificate(CertificateError::UnknownIssuer)) if self.private => {
                // Trust only this leaf as its own issuer. WebPKI checks its self-signature,
                // validity and server usage. The endpoint pin substitutes for a public DNS name.
                let mut roots = RootCertStore::empty();
                roots.add(leaf.clone())?;
                verify_server_cert_signed_by_trust_anchor(
                    &ParsedCertificate::try_from(leaf)?,
                    &roots,
                    &[],
                    now,
                    crypto().signature_verification_algorithms.all,
                )?;
                self.self_signed.store(true, Ordering::Relaxed);
                Ok(ServerCertVerified::assertion())
            }
            result => result,
        }
    }

    fn verify_tls12_signature(
        &self,
        message: &[u8],
        cert: &CertificateDer<'_>,
        signature: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, Error> {
        self.public.verify_tls12_signature(message, cert, signature)
    }

    fn verify_tls13_signature(
        &self,
        message: &[u8],
        cert: &CertificateDer<'_>,
        signature: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, Error> {
        self.public.verify_tls13_signature(message, cert, signature)
    }

    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> {
        self.public.supported_verify_schemes()
    }
}

fn invalid(message: impl ToString) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, message.to_string())
}

/// Pins are committed only after CertificateVerify and Finished succeed. A first pin is written to
/// a file of its own and published only once complete, so a simultaneous first visit in the game
/// never reads one half written.
fn check_pin(endpoint: &str, leaf: &[u8], self_signed: bool) -> io::Result<()> {
    let dir = crate::saves::data_home().join("tls-pins");
    let name = format!("{}.sha256", sha256_hex(endpoint.as_bytes()));
    let path = dir.join(&name);
    let line = format!("{}\n", sha256_hex(leaf));
    let storage =
        |e: io::Error| invalid(format!("Cannot read or save the server certificate at {}: {e}", path.display()));
    if self_signed && !path.exists() {
        fs::create_dir_all(&dir).map_err(storage)?;
        let mut nonce = [0u8; 8];
        getrandom::fill(&mut nonce).map_err(|e| storage(io::Error::other(e)))?;
        let temp = dir.join(format!("{name}.{}-{}.tmp", std::process::id(), u64::from_le_bytes(nonce)));
        let written = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&temp)
            .and_then(|mut file| file.write_all(line.as_bytes()).and_then(|()| file.sync_all()));
        // Publish without replacing a concurrent first pin. Every caller checks the winner below.
        let committed = written.and_then(|()| fs::hard_link(&temp, &path));
        let _ = fs::remove_file(&temp);
        if let Err(e) = committed {
            if !path.exists() {
                return Err(storage(e));
            }
        }
    }

    match fs::read(&path) {
        Ok(saved) if saved == line.as_bytes() => Ok(()),
        Ok(_) => Err(invalid(format!(
            "Server certificate changed for {endpoint}. Verify the fingerprint {} with the operator before removing {}.",
            line.trim(), path.display()
        ))),
        Err(e) if !self_signed && e.kind() == io::ErrorKind::NotFound => Ok(()),
        Err(e) => Err(storage(e)),
    }
}

/// Returns the first connected address. A TLS error ends the attempt without any clear-text retry.
pub(crate) fn connect(host: &str, port: u16, timeout: Duration) -> io::Result<Box<dyn Connection>> {
    let plain = std::env::var("OPENRAC_PLAIN_SERVER").ok();
    authenticate(dial(host, port, timeout)?, host, port, plain.as_deref())
}

type Addresses = io::Result<Vec<SocketAddr>>;

/// The system resolver has no timeout. Bound both the wait and the work left behind by a slow lookup.
fn resolve(host: &str, port: u16, timeout: Duration) -> Addresses {
    if let Ok(ip) = host.parse::<IpAddr>() {
        return Ok(vec![SocketAddr::new(ip, port)]);
    }
    type Query = (String, u16, Instant, mpsc::Sender<Addresses>);
    static RESOLVER: OnceLock<mpsc::SyncSender<Query>> = OnceLock::new();
    let resolver = RESOLVER.get_or_init(|| {
        let (tx, rx) = mpsc::sync_channel::<Query>(1);
        std::thread::spawn(move || {
            for (host, port, until, reply) in rx {
                if Instant::now() < until {
                    let _ = reply.send((host.as_str(), port).to_socket_addrs().map(Iterator::collect));
                }
            }
        });
        tx
    });
    let (tx, rx) = mpsc::channel();
    let wait = timeout.min(Duration::from_secs(1));
    resolver.try_send((host.to_owned(), port, Instant::now() + wait, tx)).map_err(|_| io::ErrorKind::TimedOut)?;
    rx.recv_timeout(wait).map_err(|_| io::ErrorKind::TimedOut)?
}

fn dial(host: &str, port: u16, timeout: Duration) -> io::Result<TcpStream> {
    let start = Instant::now();
    let addresses = resolve(host, port, timeout)?;
    let socket = try_addresses(addresses, start, timeout, TcpStream::connect_timeout)?;
    socket.set_nodelay(true)?;
    socket.set_read_timeout(Some(timeout))?;
    socket.set_write_timeout(Some(timeout))?;
    Ok(socket)
}

fn try_addresses(
    mut addresses: Vec<SocketAddr>,
    start: Instant,
    timeout: Duration,
    mut connect: impl FnMut(&SocketAddr, Duration) -> io::Result<TcpStream>,
) -> io::Result<TcpStream> {
    let mut budget = timeout;
    if addresses.len() > 1 {
        // Try the other address family next. A broken IPv6 route must not cost a timeout per address.
        if let Some(other) = addresses.iter().position(|a| a.is_ipv4() != addresses[0].is_ipv4()) {
            addresses.swap(1, other);
        }
        budget = budget.min(Duration::from_millis(1500));
    }
    let mut last = io::Error::new(io::ErrorKind::NotFound, "no server address");
    let mut addresses = addresses.into_iter();
    while let Some(addr) = addresses.next() {
        let remaining = budget.checked_sub(start.elapsed()).ok_or(io::ErrorKind::TimedOut)?;
        let attempt = if addresses.len() == 0 { remaining } else { remaining.min(Duration::from_millis(350)) };
        match connect(&addr, attempt) {
            Ok(socket) => return Ok(socket),
            Err(e) => last = e,
        }
    }
    Err(last)
}

fn endpoint(host: &str, port: u16) -> (String, String, bool) {
    let host = host.strip_suffix('.').unwrap_or(host).to_ascii_lowercase();
    let endpoint = address(&host, port);
    let private = host != "openrac.dev" && !host.ends_with(".openrac.dev");
    (host, endpoint, private)
}

/// Completes TLS even for a reachability check that has no application bytes to send.
fn authenticate(socket: TcpStream, host: &str, port: u16, plain: Option<&str>) -> io::Result<Box<dyn Connection>> {
    let (host, endpoint, private) = endpoint(host, port);
    if private && plain == Some(&endpoint) {
        return Ok(Box::new(socket));
    }

    Ok(Box::new(handshake(socket, host, endpoint, private)?.stream))
}

pub(crate) struct Tls {
    pub stream: rustls::StreamOwned<ClientConnection, TcpStream>,
    pub ip: IpAddr,
    endpoint: String,
    self_signed: bool,
}

impl Tls {
    fn check_pin(&self) -> io::Result<()> {
        let leaf = self
            .stream
            .conn
            .peer_certificates()
            .and_then(|chain| chain.first())
            .ok_or_else(|| invalid("No TLS certificate"))?;
        check_pin(&self.endpoint, leaf.as_ref(), self.self_signed)
    }

    /// Read pending TLS tickets and close alerts before risking a write. No application reply is due.
    pub fn ready(&mut self) -> io::Result<bool> {
        self.check_pin()?;
        self.stream.sock.set_nonblocking(true)?;
        let read = self.stream.read(&mut [0]);
        self.stream.sock.set_nonblocking(false)?;
        match read {
            Err(e) if e.kind() == io::ErrorKind::WouldBlock => Ok(true),
            Err(e) if e.kind() == io::ErrorKind::InvalidData => Err(e),
            Ok(0) | Err(_) => Ok(false),
            Ok(_) => Err(invalid("Unexpected hub data")),
        }
    }
}

/// Player account operations always use TLS, even for a legacy play endpoint.
pub(crate) fn connect_tls(host: &str, port: u16, timeout: Duration) -> io::Result<Tls> {
    let socket = dial(host, port, timeout)?;
    let (host, endpoint, private) = endpoint(host, port);
    handshake(socket, host, endpoint, private)
}

// A resumed handshake can skip the certificate verifier. Keep its trust decision and self-signed
// flag local to this handshake, including on a reconnect.
fn handshake(mut socket: TcpStream, host: String, endpoint: String, private: bool) -> io::Result<Tls> {
    // A reset socket may no longer report its peer when the next request checks the rate limit.
    let ip = socket.peer_addr()?.ip();
    let name = ServerName::try_from(host).map_err(invalid)?;
    let provider = Arc::new(crypto());
    let roots = RootCertStore::from_iter(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
    let verifier = Arc::new(Verifier {
        public: WebPkiServerVerifier::builder_with_provider(Arc::new(roots), provider.clone())
            .build()
            .map_err(invalid)?,
        private,
        self_signed: AtomicBool::new(false),
    });
    let config = ClientConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .map_err(invalid)?
        .dangerous()
        .with_custom_certificate_verifier(verifier.clone())
        .with_no_client_auth();
    let mut client = ClientConnection::new(Arc::new(config), name).map_err(invalid)?;
    while client.is_handshaking() {
        client.complete_io(&mut socket)?;
    }
    let tls = Tls {
        stream: rustls::StreamOwned::new(client, socket),
        ip,
        endpoint,
        self_signed: verifier.self_signed.load(Ordering::Relaxed),
    };
    tls.check_pin()?;
    Ok(tls)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;
    use rustls::pki_types::PrivatePkcs8KeyDer;
    use rustls::{ServerConfig, ServerConnection, StreamOwned};
    use std::net::TcpListener;
    use std::thread::{self, JoinHandle};

    #[test]
    fn addresses_share_the_lookup_budget_and_try_both_families_first() {
        let v6 = "[::1]:7177".parse().unwrap();
        let v4 = "127.0.0.1:7177".parse().unwrap();
        let mut tried = Vec::new();
        let timeout = Duration::from_secs(5);
        let result = try_addresses(vec![v6, v6, v4], Instant::now(), timeout, |address, budget| {
            tried.push(*address);
            assert!(budget <= Duration::from_millis(if tried.len() < 3 { 350 } else { 1500 }));
            Err(io::ErrorKind::ConnectionRefused.into())
        });
        assert_eq!(result.unwrap_err().kind(), io::ErrorKind::ConnectionRefused);
        assert_eq!(tried, [v6, v4, v6]);
        let start = Instant::now() - Duration::from_secs(2);
        let expired = try_addresses(vec![v6, v4], start, timeout, |_, _| panic!("lookup took the whole budget"));
        assert_eq!(expired.unwrap_err().kind(), io::ErrorKind::TimedOut);
    }

    /// Each invocation creates a different self-signed leaf, as on a fresh private server.
    fn server_config(host: &str) -> Arc<ServerConfig> {
        let pair = rcgen::generate_simple_self_signed(vec![host.into()]).unwrap();
        let key = PrivatePkcs8KeyDer::from(pair.signing_key.serialize_der());
        Arc::new(
            ServerConfig::builder_with_provider(Arc::new(crypto()))
                .with_protocol_versions(&[&rustls::version::TLS13])
                .unwrap()
                .with_no_client_auth()
                .with_single_cert(vec![pair.cert.der().clone()], key.into())
                .unwrap(),
        )
    }

    /// Handles a fixed number of authenticated connections on loopback.
    pub(crate) fn serve<T: Send + 'static>(
        listener: TcpListener,
        count: usize,
        mut reply: impl FnMut(&mut StreamOwned<ServerConnection, TcpStream>) -> T + Send + 'static,
    ) -> JoinHandle<Vec<T>> {
        let config = server_config("private.test");
        thread::spawn(move || {
            let mut results = Vec::new();
            for _ in 0..count {
                let (mut tcp, _) = listener.accept().unwrap();
                // Only against a client that never speaks: a busy build machine may hold one for seconds.
                tcp.set_read_timeout(Some(Duration::from_secs(60))).unwrap();
                let mut tls = ServerConnection::new(config.clone()).unwrap();
                tls.complete_io(&mut tcp).unwrap();
                let mut stream = StreamOwned::new(tls, tcp);
                results.push(reply(&mut stream));
                stream.conn.send_close_notify();
                let _ = stream.flush();
            }
            results
        })
    }

    #[test]
    fn official_host_requires_public_trust_even_when_listed_as_plain() {
        let home = tempfile::tempdir().unwrap();
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let peer = thread::spawn(move || {
            let (mut tcp, _) = listener.accept().unwrap();
            tcp.set_read_timeout(Some(Duration::from_secs(3))).unwrap();
            let mut tls = ServerConnection::new(server_config("hub.openrac.dev")).unwrap();
            assert!(tls.complete_io(&mut tcp).is_err());
        });
        crate::saves::with_data_home(home.path(), || {
            let socket = TcpStream::connect(addr).unwrap();
            let plain = address("hub.openrac.dev", addr.port());
            let result = authenticate(socket, "Hub.OpenRAC.dev.", addr.port(), Some(&plain));
            assert_eq!(result.err().unwrap().kind(), io::ErrorKind::InvalidData);
            assert!(!home.path().join("tls-pins").exists());
        });
        peer.join().unwrap();
    }

    #[test]
    fn private_pin_is_shared_across_connections_and_cannot_be_replaced() {
        let home = tempfile::tempdir().unwrap();
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let open = || connect("127.0.0.1", addr.port(), Duration::from_secs(2));
        crate::saves::with_data_home(home.path(), || {
            let original = serve(listener.try_clone().unwrap(), 2, |_| {});
            drop(open().unwrap());
            drop(open().unwrap());
            original.join().unwrap();
            let file = home.path().join("tls-pins").join(format!("{}.sha256", sha256_hex(addr.to_string().as_bytes())));
            let saved = fs::read(&file).unwrap();
            assert_eq!(saved.len(), 65);
            let replacement = serve(listener, 1, |_| {});
            assert!(open().err().unwrap().to_string().contains("certificate changed"));
            replacement.join().unwrap();
            assert_eq!(fs::read(file).unwrap(), saved);
        });
    }

    #[test]
    fn simultaneous_first_pins_each_read_a_whole_pin() {
        let home = tempfile::tempdir().unwrap();
        for round in 0..100 {
            let endpoint = format!("127.0.0.1:{}", 20_000 + round);
            let start = Arc::new(std::sync::Barrier::new(8));
            let attempts: Vec<_> = (0..8)
                .map(|_| {
                    let (home, endpoint, start) = (home.path().to_path_buf(), endpoint.clone(), start.clone());
                    thread::spawn(move || {
                        crate::saves::with_data_home(&home, || {
                            start.wait();
                            check_pin(&endpoint, b"leaf", true)
                        })
                    })
                })
                .collect();
            for attempt in attempts {
                attempt.join().unwrap().unwrap();
            }
        }
        crate::saves::with_data_home(home.path(), || {
            let changed = check_pin("127.0.0.1:20000", b"other", true).unwrap_err();
            assert!(changed.to_string().contains("certificate changed"));
        });
        for entry in fs::read_dir(home.path().join("tls-pins")).unwrap() {
            assert_eq!(entry.unwrap().path().extension().unwrap(), "sha256");
        }
    }

    #[test]
    fn a_clear_text_server_cannot_trigger_a_retry() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let peer = thread::spawn(move || {
            let (mut socket, _) = listener.accept().unwrap();
            let mut prefix = [0; 2];
            socket.read_exact(&mut prefix).unwrap();
            assert_eq!(prefix, [0x16, 0x03]);
            socket.write_all(b"plain server").unwrap();
        });
        assert!(connect("127.0.0.1", addr.port(), Duration::from_secs(2)).is_err());
        peer.join().unwrap();
    }

    #[test]
    fn legacy_exception_is_scoped_to_one_private_endpoint() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let tcp = TcpStream::connect(addr).unwrap();
        let (mut peer, _) = listener.accept().unwrap();
        let mut client = authenticate(tcp, "127.0.0.1", addr.port(), Some(&addr.to_string())).unwrap();
        client.write_all(b"hello").unwrap();
        let mut data = [0; 5];
        peer.read_exact(&mut data).unwrap();
        assert_eq!(&data, b"hello");
    }
}
