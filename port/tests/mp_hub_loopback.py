#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Run rac4_mp_front_live_test against a loopback hub using the transport test's TLS fixture.

mp_hub_loopback.py PROGRAM MBEDTLS_DATA
Packets follow openrac/net_wire.h and the server's docs/protocol.md.
"""
from pathlib import Path
import socket
import ssl
import struct
import sys
import tempfile

from rac4_mp_front_live import Console, N


def field(value):
    """Encode a short wire string, including the empty host that means the hub's own host."""
    return struct.pack(">h", len(value) or -1) + value


def frame(body):
    """Put the length before a packet."""
    return struct.pack(">i", len(body)) + body


def read_packet(peer):
    """Read a whole request even if it arrives in several records."""
    def take(n):
        data = bytearray()
        while len(data) < n:
            part = peer.recv(n - len(data))
            assert part, "client closed during a request"
            data.extend(part)
        return bytes(data)

    return take(struct.unpack(">I", take(4))[0])


def sign_in(peer):
    """Offer SERVERS and KEYS, accept a guest and check the directory watch."""
    assert read_packet(peer).startswith(b"\x00" + field(b"rac4-online-1"))
    peer.sendall(frame(b"\x00" + struct.pack(">i", 1)) +
                 frame(b"\x06" + struct.pack(">qiBq", 0, 0, 64 | 128, 0)))
    assert read_packet(peer) == b"\x0d\x04"  # ACCOUNT BEGIN
    peer.sendall(frame(b"\x0d\x05" + field(b"challenge")))
    assert read_packet(peer).startswith(b"\x0d\x07" + field(b"Guest"))
    peer.sendall(frame(b"\x0d\x01" + struct.pack(">ii", 0, 0) + field(b"Guest")))
    assert read_packet(peer) == b"\x0c\x00" + field(b"rac4-60-1") + b"\x02"


def expect_error(console, text):
    """Dismiss the message so the next attempt must produce its own."""
    state = console.until(text, lambda s: s["notice_kind"] == N["NOTICE_ERROR"] and s["notice_id"])
    assert state["notice"] == text, state["notice"]
    console.do("ANSWER_NOTICE", state["notice_id"], 1)


def test_refusals(console, listener, accept):
    """Distinguish a close after a HELLO or WATCH refusal from one without an answer."""
    console.tell("online")
    with accept(listener) as peer:
        assert read_packet(peer).startswith(b"\x00" + field(b"rac4-online-1"))
        peer.sendall(frame(b"\x04\x0f" + field(b"private reply")))  # INCOMPATIBLE
    expect_error(console, "The hub does not accept this version of the game.")

    console.do("ADD_SERVER", text="%s:%d" % listener.getsockname())
    with accept(listener) as peer:
        sign_in(peer)
        peer.sendall(frame(b"\x04\x06"))  # OTHER_GAME in reply to WATCH
    expect_error(console, "The hub does not accept this version of the game.")

    console.do("ADD_SERVER", text="%s:%d" % listener.getsockname())
    with accept(listener) as peer:
        assert read_packet(peer).startswith(b"\x00" + field(b"rac4-online-1"))
    expect_error(console, "Cannot reach the hub.")


def test_hub(program, context):
    """Choose a late listing from a typed hub after the configured one refused the game."""
    with tempfile.TemporaryDirectory() as home, socket.socket() as first, socket.socket() as other:
        for listener in (first, other):
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(5)

        def accept(listener):
            sock, _ = listener.accept()
            sock.settimeout(5)
            return context.wrap_socket(sock, server_side=True)

        console = Console(program, Path(home) / "player", "Guest", "%s:%d" % first.getsockname(), 1)
        try:
            test_refusals(console, first, accept)
            console.do("ADD_SERVER", text="%s:%d" % other.getsockname())
            with accept(other) as peer:
                sign_in(peer)
                expect_error(console, "The hub lists no available server for this game.")

                # A new listing after the initial wait still belongs on the servers page.
                port = first.getsockname()[1]
                peer.sendall(frame(b"\x0c\x01" + struct.pack(">i", 1) + field(b"Local") +
                                   field(b"Arena") + field(b"") + struct.pack(">ii", port, 0)))
                state = console.until("typed hub's list", lambda s: s["servers"])
                assert state["stage"] == N["STAGE_SERVERS"] and not state["notice_id"]
                assert [s["name"] for s in state["servers"]] == ["Arena"]

                # The browser checks status separately from the chosen game's login.
                with accept(first) as status:
                    assert read_packet(status) == b"\x10\x02"  # STATUS_BROWSER
                console.do("CONNECT", key=state["servers"][0]["key"])
                with accept(first) as game:
                    assert read_packet(game).startswith(b"\x00" + field(b"rac4-online-1"))
                    console.do("LEAVE_ONLINE")
                    console.show()
        finally:
            console.close()

        log = [line for line in console.said.read_text().splitlines() if "online: hub " in line]
        states = [line.split("online: hub ")[1].split(",")[0] for line in log]
        assert states == ["connecting", "signing in", "refused", "off",
                          "connecting", "signing in", "ready", "refused", "off",
                          "connecting", "signing in", "lost", "off",
                          "connecting", "signing in", "ready", "off"], log
        assert "reason 15" in log[2] and "reason 6" in log[7]
        assert all("private reply" not in line and "Guest" not in line for line in log)


if __name__ == "__main__":
    fixtures = Path(sys.argv[2])
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.minimum_version = ssl.TLSVersion.TLSv1_3
    tls.load_cert_chain(fixtures / "server5-selfsigned.crt", fixtures / "server5.key")
    test_hub(Path(sys.argv[1]).resolve(), tls)
