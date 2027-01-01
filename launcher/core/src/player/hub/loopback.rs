//! Exercise the real TLS, HELLO and IDENTITY path against a private hub on loopback.
use super::*;
use crate::saves::with_data_home;
use crate::transport::tests::serve;
use std::net::TcpListener;
use std::thread;

const HOST: &str = "127.0.0.1";

/// Each row scripts one connection. None drops the link after reading a request.
fn fake(replies: Vec<Vec<Option<&'static str>>>, delay: Duration) -> (u16, thread::JoinHandle<Vec<Vec<String>>>) {
    let listener = TcpListener::bind((HOST, 0)).unwrap();
    let port = listener.local_addr().unwrap().port();
    let mut scripts = replies.into_iter();
    let server = serve(listener, scripts.len(), move |stream| {
        stream.sock.set_nodelay(true).unwrap();
        assert_eq!(receive(stream).unwrap()[0], HELLO);
        // Simulate the cost of TCP, TLS 1.3 and HELLO before answering the first IDENTITY.
        thread::sleep(delay * 3);
        send(stream, &[0; 5]).unwrap();
        let mut offer = [0; 14];
        offer[0] = OFFER;
        offer[13] = FEATURE_SERVERS | FEATURE_KEYS;
        send(stream, &offer).unwrap();
        send(stream, &[10, 3]).unwrap();
        let mut requests = Vec::new();
        for answer in scripts.next().unwrap() {
            let Ok(frame) = receive(stream) else { break };
            assert_eq!(&frame[..2], &[ACCOUNT, IDENTITY]);
            let size = u16::from_be_bytes([frame[2], frame[3]]) as usize;
            requests.push(std::str::from_utf8(&frame[4..4 + size]).unwrap().to_owned());
            let Some(answer) = answer else { break };
            let mut packet = vec![ACCOUNT, REPLY];
            string(&mut packet, answer).unwrap();
            thread::sleep(delay);
            send(stream, &packet).unwrap();
        }
        requests
    });
    (port, server)
}

#[test]
fn four_requests_over_a_delayed_link_pay_for_setup_once() {
    let home = tempfile::tempdir().unwrap();
    with_data_home(home.path(), || {
        let delay = Duration::from_millis(150);
        let requests = ["status:key", "home:lookup:key", "home:read", "home:details"];
        for (batch, connections) in [(false, 4), (true, 1)] {
            let (port, server) = fake(vec![vec![Some("ok"); 4 / connections]; connections], delay);
            let start = Instant::now();
            let _batch = batch.then(|| Hub::new(HOST, port));
            for request in requests {
                assert_eq!(Hub::new(HOST, port).ask(request, "").unwrap(), "ok");
            }
            let received = server.join().unwrap();
            assert_eq!(received.len(), connections);
            assert_eq!(received.concat(), requests);
            let trips = 3 * received.len() + received.concat().len();
            assert_eq!(trips, if batch { 7 } else { 16 });
            eprintln!("{connections} connections, 4 requests, {trips} simulated round trips in {:?}", start.elapsed());
        }
    });
}

#[test]
fn a_lost_read_reconnects_once_but_a_lost_write_is_never_repeated() {
    let home = tempfile::tempdir().unwrap();
    with_data_home(home.path(), || {
        let (port, server) =
            fake(vec![vec![Some("free"), None], vec![Some("ok"), None], vec![Some("after")]], Duration::ZERO);
        let hub = Hub::new(HOST, port);
        assert_eq!(hub.ask("check:41", "").unwrap(), "free");
        assert_eq!(hub.ask("status:key", "").unwrap(), "ok");
        assert_eq!(hub.ask("apply:event", "old password").unwrap_err(), OFFLINE);
        assert_eq!(hub.ask("status:key", "").unwrap(), "after");
        assert_eq!(
            server.join().unwrap(),
            [vec!["check:41", "status:key"], vec!["status:key", "apply:event"], vec!["status:key"]]
        );
    });
}

#[test]
fn a_closed_socket_is_replaced_before_a_write_and_a_changed_pin_stops_reuse() {
    let home = tempfile::tempdir().unwrap();
    with_data_home(home.path(), || {
        let (port, server) = fake(vec![vec![Some("free")], vec![Some("ok"), Some("unexpected")]], Duration::ZERO);
        let hub = Hub::new(HOST, port);
        assert_eq!(hub.ask("check:41", "").unwrap(), "free");
        // Wait until the peer's close is observable, without consuming its TLS alert.
        let mut slot = hub.link.as_ref().unwrap().lock().unwrap();
        let socket = &slot.as_mut().unwrap().stream.sock;
        assert!(socket.nodelay().unwrap());
        socket.peek(&mut [0]).unwrap();
        drop(slot);
        assert_eq!(hub.ask("apply:event", "").unwrap(), "ok");
        // The second connection is still open. The pin change must stop the next request locally.
        let pin = std::fs::read_dir(home.path().join("tls-pins")).unwrap().next().unwrap().unwrap().path();
        std::fs::write(pin, "changed").unwrap();
        assert!(hub.ask("status:key", "").is_err());
        drop(hub);
        assert_eq!(server.join().unwrap(), [vec!["check:41"], vec!["apply:event"]]);
    });
}
