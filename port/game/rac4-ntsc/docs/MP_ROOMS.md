# Deadlocked online rooms

The host can press START alone in any versus mode, including team games. The room still has its
usual capacity. The host's console counts as ready, so a lone host sees one ready player and
"You may start alone".

## With guests

Each console needs a seat from the server and a player slot in the game. Each guest must be
ready in every occupied slot, including the second slot on a split screen. The host waits for
pending seats too. The room screen and the START action both use `rac4_mp_match_can_start`.

START closes the room to new players and begins the four-second countdown. Deadlocked has no
option to join a match in progress. A guest already in the room can finish loading late. The host
sends that console the running match. See [the map wait](MP_PROTOCOL.md#waiting-for-other-players).

## During play

A solo host plays with the usual objectives, time limit and quit option. The last player or team
can win by departure only if the game counted at least two players or teams earlier. The number of
teams the map supports is separate from the number present. The survivor rule still applies when
nobody is alive (seen in game code: `match_update`, `match_count_players`).

The scoreboard works as usual. A solo start earns no rank or player statistics. The server needs
two starting consoles to track results. The host also checks the player count saved at map load
before reporting scores. Losing a guest during play leaves that count alone.
