# OpenRAC TCP transport

The hub and game server use the same nonblocking TLS 1.3 client. The game owns the login
and the outgoing queue. No login bytes leave until the connection is trusted.

## Interface

- [transport.h](../include/openrac/transport.h) opens, reads, writes and closes a stream.
- [net_wire.h](../include/openrac/net_wire.h) names the server's packets, opcodes, refusals and
  capability bits. They are the same for every game.
- [net_frame.h](../include/openrac/net_frame.h) reads and writes frames, paces a hub link, keeps the
  server's clock, and runs the worker that keeps a link alive during a load.
- [net_state.h](../include/openrac/net_state.h) holds movement over secure UDP: the bundles that
  repeat it, what came of each member, copies of events, and what a broken link lost. `compact.c` is the
  short form of those datagrams and `wanted.c` says whose movement matters, both for rooms of 24.
- [net_playback.h](../include/openrac/net_playback.h) plays a remote player's movement at the pace of
  its connection ([net_timeline.h](../include/openrac/net_timeline.h)), in any game whose player and
  packet queue it knows the offsets of.
- [net_hits.h](../include/openrac/net_hits.h) lets the shooter's console decide about direct hits.
- [pins.h](../include/openrac/pins.h) connects the C client to the application's data folder.
- [net_frame.h](../include/openrac/net_frame.h) reads and writes frames, paces a hub link, keeps the
  server's clock, and runs the worker that keeps a link alive during a load.

A game that several computers play in step, each running the whole game from everybody's pads:

- [coop_step.h](../include/openrac/coop_step.h) is the step: this player's pad goes out some ticks ahead,
  and a tick runs once everybody's pad for it is here. The delay follows the line.
- [coop_state.h](../include/openrac/coop_state.h) has checksums of the game's memory by pages, to find out
  when two games have gone different ways, and a copy of the pages that differ, to put that right. The
  game names what may differ (`coop_state_leave_out`) and what else belongs to its state
  (`coop_state_add`). [coop_pack.h](../include/openrac/coop_pack.h) makes the copy small.
- [coop_pipe.h](../include/openrac/coop_pipe.h) sends such a copy in pieces, at a pace the line takes.
- [coop_link.h](../include/openrac/coop_link.h) is what carries all of it, as six functions.
  `coop_link_test.c` is a link between programs of one machine, for tests, which can be slow and lose
  packets.
- [match_servers.h](../include/openrac/match_servers.h) finds the game servers behind an address, a hub's
  or a server's own, for a game with no online play of its own.
  [coop_link_party.h](../include/openrac/coop_link_party.h) opens or enters a party there on a thread of
  its own and is the link over it; [match_room.h](../include/openrac/match_room.h) is what the menu's page
  for it asks of the game.
- [in_step.h](../include/openrac/in_step.h) is the program's part: sound that moves with the game's ticks,
  and a wait for another player that leaves no trace in the game.

## Depends on

The client uses platform sockets, Mbed TLS and the Mozilla CA bundle embedded by
[Transport.cmake](../../../cmake/Transport.cmake). Update the archive URLs and SHA-256 digests
together when refreshing the dependencies. The launcher uses rustls with Mozilla roots.

## State and threads

The game thread owns a stream per connection. TCP connect waits up to the caller's limit per
address. Reads and writes advance the TLS handshake for up to five seconds. TCP_NODELAY is on.
Submit a tick's frames together for one TLS record. A larger batch takes multiple records.
Keep unsent bytes at the front of the queue until accepted, even when appending another tick.
Each link can keep one single-use session ticket in memory for the same host and port. A resumed
session must still pass the saved pin and certificate date checks before sending any game data.

## Errors

Connect returns a null pointer on failure. Read and write return a byte count, -1 to retry or
zero to close. The game reports the transport error to the player. TLS failures end the attempt.

## Configuration

`openrac.dev` and its subdomains require a public certificate for the requested host. A private
server can also present a self-signed certificate. The first connection trusts that certificate,
so verify its fingerprint with the operator over a trusted channel if the network is untrusted.

The game and launcher share `tls-pins/` in the OpenRAC data folder. A file's name is the lowercase
SHA-256 hex digest of `host:port` followed by `.sha256`. The host is lowercase without a final
dot, IPv6 is bracketed and the port is decimal. The file contains the lowercase SHA-256 hex digest
of the leaf certificate's DER bytes and a newline. If a pin changes, verify the operator's new
fingerprint independently before removing only that endpoint's file and reconnecting.

Only [`OPENRAC_PLAIN_SERVER`](../../../../docs/port/DEBUGGING.md) enables clear text, for
one exact private endpoint. Legacy logins expose credentials to anyone on the network.

## Tests

`ctest -R '^coop_'` plays two and more computers over bad lines in one program, packs memory and
sends it in pieces. `ctest -R '^transport$'` runs an isolated loopback server. It checks fragmented reads, writes
larger than a record, an unknown CA, first use, session resumption, a changed pin, downgrade
refusal and explicit legacy TCP. `net_playback` plays an hour of bad lines on the packet queues of
two games, and `rac4_mp` runs the bundles and resumes between consoles.

## Copies in rac3

Up Your Arsenal still has its own mp_repeat, mp_replay, mp_timeline and mp_playback, from which these
were written. It moves to these in a step of its own. Until then a fix of one belongs in both.

## Further reading

[Online play](../../rac3-pal/README.md) describes the two links and the game's packet handlers.
