# The player's profile

Up Your Arsenal and Deadlocked share one online profile. The player makes it,
restores it and changes it in the game's own online menus. The launcher only
keeps the keys and signs for the game that it started.

## What the player sees

- **New profile**: pick a name. The game shows a code, `XXXX-XXXX-XXXX-XXXX`.
  That is all.
- **I have a profile**: type the code. A profile made before codes takes its 24
  recovery words here, with the extra passphrase after them if it had one.
- **Only an account on openrac.dev**: use its name and password. The name and
  stats become the profile, and the game shows its code.
- **Play as guest**: no friends, no rankings.

The profile's settings in the game show the code again, change the name, confirm
a sign-in on the website, sign out the other devices, sign out here and delete
the profile. The hub has 16 device slots per profile, including the helper.
When the list is full, LOG OUT OTHER DEVICES frees space.

A new name takes 3 to 16 letters A-Z or a-z, digits or underscores. The hub keeps
the capitals the player chose. Changing just the capitals counts as a rename.
During the 30-day wait the player can undo the change once by entering the
exact previous spelling. A website password can use up to 72 UTF-8 bytes.
For letters missing from the game's keys, a physical keyboard or paste can supply
them in the same field.
A game started without the launcher goes online as a guest and hides PROFILE.

After 15 seconds on a submitted change the game offers BACK and keeps checking
for the result. A command still waiting for a launcher refresh expires unsent.
Leaving the page never acknowledges a missing code. A later visit can show it.

Whoever has the code has the profile. Nobody else can restore it.

## The code

16 signs of `23456789ABCDEFGHJKLMNPQRSTUVWXYZ`, 80 random bits. Argon2id v1.3
(64 MiB, three passes, one lane, salt `openrac-profile-code-v1`) stretches it to
a 32-byte seed (`core/src/player/code.rs`):

- The seed is the Ed25519 root key. Its public key is the account's identity.
- HMAC-SHA256 with `openrac-code-device-v1` gives a helper device. The hub
  accepts it at the start, and it approves every real device that restores.
  So a new device never signs out the others.
- HMAC-SHA256 with `openrac-code-lists-v1` gives the key of the private lists.
  The code brings back friends' settings and the career too.

These values must never change: a test holds them.

The 24 words are English BIP-39 with a checksum. Their first use here replaces
the account's devices once, which adds the helper. Later uses only add a device.

## Files

`player.key`, beside `launcher.json`, holds the device's own signing seed, the
account root and the chain of approvals. It starts with `ORACKEY1`, a 16-byte
salt and a 24-byte nonce, and is sealed with XChaCha20-Poly1305. The key is
random and kept in the system's store: Keychain, DPAPI, Android Keystore, Secret
Service or the Flatpak portal. Without a store it is in a file beside it that
only this user can read.

`player.code` is the code, sealed with a key of the device. `player.lists` keeps
the list key sealed for the same device. A first sync can then retry after a
restart, even for a profile restored with words. The launcher saves `player.key`
last, once the other files are in place.

A vault from before codes asks for its passphrase once. Restoring a code over a
locked file keeps the old file and its companions in a separate `player-backup-*`
folder.

Before claiming a name, the launcher saves the device and code. The public
device id in `player.unseen` marks a first display still due. A restart can
look up the same device if the claim's reply was lost. The reminder lasts
until the game acknowledges the displayed code.

## Between the game and the launcher

The launcher sets `OPENRAC_SIGNER` for both games: `pipe` on a desktop, the path
of a private Unix socket on Android. The game writes a line that starts with
`openrac-sign ` and reads one line back. On Android a process of its
own answers (`LauncherLink.java`, `player_service.rs`). The game binds it,
because Android can end or freeze the launcher behind a game. The launcher
itself does not open the profile there. On a desktop the launcher keeps running
behind the game, even with its window closed
([LAUNCHER_SESSION.md](../../docs/port/LAUNCHER_SESSION.md)).

- `GAME` and `HUB` carry a server's signed challenge. The answer is the login's
  proof, or `guest` without a profile. The game then sends its install id.
- `SOCIAL n account COMMAND` is about the profile (`core/src/player/desk.rs`):
  - `state` answers `PHASE BUSY SERIAL RESULT NAME TAG CODED OTHERS SITE NETWORK`.
    The phase is `opening`, `empty`, `locked`, `unnamed` or `ready`.
    CODED is 0 without a code, 1 with a code and 2 while the first display is due.
  - `code` supplies the code. The game retries while the launcher holds the
    profile. `seen` clears the reminder after the player continues.
  - After ten seconds in `opening`, the game offers guest play. Choosing it
    sends `guest` to keep this game unsigned even if the device unlocks later.
    A launcher that says nothing at all is not asked again until the game ends.
  - `create`, `adopt`, `restore`, `unlock`, `rename`, `website`, `approve`,
    `decline`, `others`, `leave`, `delete` and `refresh` start a step. SERIAL
    grows when it ends, and RESULT is `ok` or the word for what went wrong.
  - An accepted step answers `social n ok` without a payload. A competing
    refresh can return `social n ok busy`. The game holds one command until
    BUSY clears and tracks the serial from the time the step was accepted.
  - Texts are hex-encoded UTF-8, `0` for an empty one. A field takes up to 255
    bytes without control characters. Individual fields can have lower limits.
- `SOCIAL n COMMAND` is about friends, clans and servers ([SOCIAL.md](SOCIAL.md)).
- `CAREER read` or `CAREER` and 512 hex digits read and write the 256 cosmetic
  career bytes of Up Your Arsenal. They answer `empty`, the digits, `saved` or
  `refused`.
- `CONFLICT GAME` asks the player whether to close their other game on a server.

The game never gets a private key. It gets the code only to show it. The
launcher checks the challenge's Ed25519 signature, role and age before it signs.
It writes none of these lines to a log.

## Website sign-in

The site shows eight letters or digits. The player types them under the
profile's settings in the game, then checks the site and the network and
confirms. The launcher accepts only `https://openrac.dev`, and
`http://localhost:3000` in a development build.
