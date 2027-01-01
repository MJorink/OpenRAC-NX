# Friends, clans and private lists

The game shows friends, clans, players and servers in its online menus. The
launcher keeps the lists, signs the changes and talks to the hub
(`core/src/social/`).

## Rules

- 32 friends, 64 blocked keys, 16 players in a clan, 32 favourite and 32 recent
  servers, 32 recent players, 64 voice settings.
- Invisible is the default. It clears last seen and pauses Discord.
- An invitation lasts ten minutes. It names a server and may name a room:
  `game.example.org:7770 ABC234`. ` rac4` at the end is Deadlocked, no game is
  Up Your Arsenal, so older hubs keep working.
- A friend in the other game is shown as `Deadlocked: Lobby` and can't be
  followed. Invitations to the other game are left out.
- The list of a running game is renewed when it is older than 8 seconds.
- Friends who moved to another hub are found by the address their own key
  signed (`relocation.rs`).

## Discord

**Settings > General > Show in Discord** is off by default. Switching it on
leaves your profile's privacy alone. Guests can share right away. With a
profile, sharing waits until the hub confirms you are visible to friends.
The launcher explains when your profile is locked, its privacy is unknown
or you are invisible.

**Appear online** sends the same signed change (`change2 visible 31 0`) as
turning off **Invisible** in **Multiplayer > Settings > Privacy**. Friends
can see you as soon as the hub accepts it. If you switched on **Show in
Discord** here, click **Save** to start sharing in Discord too.

`launcher.log` says why sharing is paused or why the launcher could not set
the status. These lines contain no player names, keys or Discord replies.

## Private lists

Friends, blocks, servers, player history, voice settings and the career are
sealed with XChaCha20-Poly1305 before they go to the hub. The account and the
revision are authenticated with every copy. The key comes from the profile's
code ([PLAYER_KEYS.md](PLAYER_KEYS.md)), so the code brings the lists back.

The hub keeps what it needs to deliver requests and check blocks on its own.

Signed match records are under `results/` in the card folder, for both games
(`history.rs`). They are public scoreboards.

## For the game

Use [openrac/social.h](../../port/game/common/include/openrac/social.h) on the
game thread. `openrac_social_read()` never waits for the hub: an old snapshot is
renewed on another thread, for the next call to find. A null pointer means there
is no profile. Copy any text needed across calls. A setter returns one once the
hub has taken it.

On the pipe, `social2 0 0` starts a snapshot. Replies carry a generation, a page
count and a hex payload. A page has up to 3,800 bytes, the whole image up to
65,536. `change2` takes an action and two hex texts, `0` for an empty one.
`activity2` sets the game card. `met2` names the players of a signed match.
`index2` and `rank2` read rankings.

`invitation` answers which invitation the player accepted last: `SERIAL ADDRESS`
or `SERIAL ADDRESS CODE`. It is empty after ten minutes or when it is for the
other game. The serial grows by one each time, and the first one is the time in
seconds.
