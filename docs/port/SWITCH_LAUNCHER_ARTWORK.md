# Switch launcher artwork

The home screen shows each game's icon. The Artwork page gives a game a picture behind the games
while it is selected: your own PNG/JPEG, or an optional SteamGridDB download. L/R changes the game
the page is about. Artwork is launcher-only.

The [Appearance page](SWITCH_LAUNCHER_APPEARANCE.md) sets how much the picture is dimmed, and the colours.

## SteamGridDB

1. Obtain your personal key at https://www.steamgriddb.com/profile/preferences/api.
2. Open **Artwork > SteamGridDB API key** (one key for every game) and enter it with the Switch keyboard.
   Input is masked. Entering an empty key removes it.
3. Select **Search game**, then on **Game** choose the correct game with Left / Right.
4. Select **Find artwork**, pick a **Choice**, and **Download and apply**.
   It appears in the preview and behind the games. Repeat to compare choices.

The launcher uses SteamGridDB API v2's `search/autocomplete` and `heroes/game`
endpoints. It requests static PNG/JPEG art, caches the chosen image for offline
use and records its SteamGridDB ID, author and image URL in `banner-credit.txt`.
It does not sign into Steam or automatically download anything at startup.
The API key is sent only to SteamGridDB, never to image-download hosts. HTTPS
verification stays enabled. Redirects, oversized downloads and invalid images
are rejected. B cancels a pending request; network timeouts are bounded.

Live authenticated requests need console testing with a user's own key. No API
key is bundled, checked into source or printed in application logs.

## Local art and files

Put `custom.png` or `custom.jpg` in `/switch/openrac/artwork/` (Going Commando:
`artwork/rac2-ntsc/`), then select **Load local artwork**. Wide images work best; they are
center-cropped without stretching. The maximum file size is 8 MiB, maximum side
4096 pixels and maximum decoded area 12 million pixels. Decoded images are
reduced to fit 1280×720 in memory.

Files in these directories (`steamgriddb.key` in the first only):

- `steamgriddb.key`: personal key, stored locally as plain text; do not share it.
- `banner.img`: validated downloaded PNG/JPEG, kept across NRO updates.
- `banner-credit.txt`: downloaded artwork attribution.
- `selection.txt`: included/local/downloaded artwork preference.
- `custom.png` / `custom.jpg`: optional user-supplied artwork, never deleted by Reset.

**No artwork** goes back to a plain background and saves that preference.
The art directory is separate from game settings and saves. Download failures
leave the current displayed artwork in place.

## Validation

`port/tests/switch_artwork_test.cpp` checks API parsing, rejected image hosts,
malformed images, the included icon, one key for two games, key validation/removal and persistence
of the included/local selection. Desktop previews exercise both launcher pages.
The OpenGL test NRO requires console checks for the software keyboard, HTTPS,
download cancellation, offline restart and launcher-to-game handoff.
