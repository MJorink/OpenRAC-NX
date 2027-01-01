# OpenRAC-NX

A native Nintendo Switch port of **Ratchet & Clank (2002)** and, early, **Ratchet & Clank: Going Commando**, based on [OpenRAC](https://github.com/OpenRAC/OpenRAC).

**Full application mode is required.** Veldin and Novalis average 60 FPS at stock clocks (CPU 1020 MHz, GPU 307 MHz, memory 1331 MHz), measured handheld at 720p on two recorded routes. The app does not apply an overclock automatically. Other planets have not been measured, and a complete playthrough has not been verified.

[Download releases](https://github.com/MJorink/OpenRAC-NX/releases) · [Build guide](port/platform/switch/README.md) · [Credits](CREDITS.md)

## Requirements

- A homebrew-capable Nintendo Switch.
- Your own **Ratchet & Clank PAL Europe/Australia v2.00 ISO (`SCES_509.16`)**.
- At least **2 GiB of free SD space** in addition to the ISO.

Other disc revisions are currently unsupported. No game files are included.

### Going Commando (early)

The port also plays **Ratchet & Clank: Going Commando** from your own NTSC-U v1.01 disc (`SCUS_972.68`). It is in the releases since v0.5.0; the [build guide](port/platform/switch/README.md#going-commando) describes it further. On a Switch, only setup and the first level have been tested, where a recorded route runs at 59 FPS at stock clocks. It needs another 2 GiB of free space. **Up Your Arsenal** is shown in the launcher as coming soon.

## Installation

1. Download `OpenRAC-NX-v0.5.1.zip` from the [releases](https://github.com/MJorink/OpenRAC-NX/releases) and copy its `switch` folder to the root of the SD card. It holds the launcher, `OpenRAC-NX.nro`, and the games' programs in `games/`.
2. Put your supported ISOs in `SD:/switch/openrac/`, under any name.
3. Open OpenRAC-NX in **full application mode**, choose a game and press **A**. The first time, this prepares the game; then **A** plays it.

```text
SD:/switch/openrac/
  OpenRAC-NX.nro
  Ratchet.iso
  games/
    openrac-rac1-pal.nro
    openrac-rac2-ntsc.nro
```

**Keep the ISO in place after preparing.** If preparing is interrupted, press **A** on the game again to go on. To check or repair a prepared game, open the menu (**Y**), the game's page, **Prepare again**.

## Features

- On-console ISO setup with resumable preparation.
- One launcher for every game, with controller and touch.
- Saved video, audio, gameplay and controller settings, shared by the games; what only one game has is on its own page.
- Button rebinding, stick deadzones and camera sensitivity options.
- Third-person lock-strafe: hold **ZL** to strafe while aiming with the right stick.
- Memory-card saves stored on the SD card.
- Native deko3d renderer (the Switch's own GPU API).
- In-game Video page with Performance, Balanced and Quality presets.

### Next version (not released)

- OpenRAC launcher v1.3.0: its new renderer, sound output and the games' fixes since v1.2.0.
- Not tested on a Switch yet. The speedups of v0.4.0 to v0.5.1 that were in the old renderer are not in it, so expect a lower frame rate for now.
- Setup prepares the level data again on the first launch.
- The **Steady frame timing** setting and the OpenGL build are gone.

### v0.5.1

- Smoother at stock clocks: Going Commando's Aranos route went from 58.1 to 59.0 FPS with far fewer late frames, and Veldin and Novalis now average 60 FPS.
- New **Steady frame timing** setting, on by default: even frame times in heavy scenes, for up to one frame more input delay.
- Fewer hitches when text first appears.
- Prepared data is kept: Setup does not run again.

### v0.5.0

- Going Commando (NTSC-U v1.01), early: only the first level has been tested on a Switch.
- `OpenRAC-NX.nro` is now a launcher for every game; each game is a program of its own in `games/`. Updating needs all the files, not only the old NRO replaced.
- Settings are shared by the games, and artwork is chosen per game.
- Fewer draw calls for terrain and cheaper sound mixing in both games.
- Prepared data from v0.3.0 and later is kept.
- The OpenGL build is no longer part of the releases; it can still be built from source.

### v0.4.0

- Close to 60 FPS without an overclock: at stock clocks the Veldin route went from 44.5 to 59.6 FPS and the Novalis route from 37.5 to 59.5.
- Steadier frame pacing, and fewer hitches from logging, shader loading and HUD text.
- The frame counter's new Graph mode plots the last 240 frame times.
- Prepared data from v0.3.0 is kept: Setup does not run again.

### v0.3.0

- Rebased onto [OpenRAC launcher v1.2.0](https://github.com/OpenRAC/OpenRAC/releases/tag/launcher-v1.2.0), bringing upstream's Ratchet & Clank fixes since October.
- deko3d is now the default renderer: Veldin and Novalis (including the enemy-group fight) hold 60 FPS at raised clocks, where OpenGL managed about 44 on Veldin.
- The in-game Video page lists the display and gameplay settings, with Performance, Balanced and Quality presets.
- Cheaper moby animation, no per-tick save routine, and fewer stalls on the memory allocator.
- Fixed: a crash on the first launch after a played session, garbled models after loading a Novalis save from the title, noisy rings on the Gadgetron vendor hologram, and level caches that stored pointers.
- Setup prepares the level data again on the first launch after updating.

### v0.2.0

- Native deko3d rendering, redesigned launcher, custom artwork and menu colours.
- Resolution presets from 480p, handheld/docked profiles, optional Status Monitor FPS/RES reporting, lock-strafe toggle and experimental FOV controls.
- Correct PAL 50/60 Hz game speed, reused animation memory and fixes for vendor lettering, weapon previews and fade edges.
- Revised frame-cap handling to avoid holding back or skipping a tick's picture after slow updates. This pacing change still needs hardware verification.
- Optional raised clock profile, off by default, with restore requests on HOME, sleep and exit. External clock managers may override requests.
- Diagnostic counters correctly turn off at `0`; the game log now sits beside the other logs.

Performance still varies by scene. Cutscene timing and a full playthrough need further testing.

## Controls

In the launcher, **L/R**, the **left stick** or **Left/Right** choose a game and **A** plays it. **Y** opens the menu with the other pages, **B** goes back and **+** exits. On a page, **Up/Down** select and **A** or **Left/Right** adjust. Touch works too.

| Switch input | In-game action / PS2 equivalent |
| --- | --- |
| Left / right stick | Movement / camera |
| B / A / X / Y | Cross / Circle / Triangle / Square |
| L / R / ZR | L1 / R1 / R2 |
| Hold ZL | Lock-strafe |
| + / − | Start / Select |
| Stick clicks | L3 / R3 |
| Hold L + R + Minus | Exit the game |

Customize gameplay bindings on the **Controller** page.

## Updating and saves

Back up your saves, then **replace only the NROs**. Keep your ISO, prepared data and settings. When an update changes the prepared data's format, the launcher prepares the game again.

- **Saves:** `SD:/switch/openrac/memcard/SCES_509.16/` (Going Commando: `SCUS_972.68`)
- **Settings:** `SD:/switch/openrac/settings/`: `shared.ini` for every game, `rac1-pal.ini` and `rac2-ntsc.ini` for what is one game's

Save through the game's menu and wait for it to finish before exiting.

## Troubleshooting

- **Missing files or interrupted setup:** press **A** on the game, or open its page in the menu and select **Prepare again**.
- **Low performance:** check that you launched in full application mode. In heavy scenes, raised clocks help.
- **Reporting a bug:** [open an issue](https://github.com/MJorink/OpenRAC-NX/issues/new) with the build version, planet/scene and steps to reproduce it.
- **Game log:** `SD:/switch/openrac/openrac-rac1-pal.log` (Going Commando: `openrac-rac2-ntsc.log`)
- **Setup log:** `SD:/switch/openrac/data/setup.log`

## Building from source

Use the `main` branch. See the [Switch build guide](port/platform/switch/README.md) for devkitPro dependencies and build commands.

## Credits and license

Built on [OpenRAC](https://github.com/OpenRAC/OpenRAC) and its contributing decompilation projects. The Switch port was started by [BIGGZ22](https://github.com/BIGGZ22/OpenRAC-NX), whose v0.2.0 this fork continues. Lock-strafe is adapted from [OpenRAC/rac1-mods](https://github.com/OpenRAC/rac1-mods). Thanks to the devkitPro/libnx, SDL and Mesa contributors.

See [CREDITS.md](CREDITS.md), [LICENSE.md](LICENSE.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

An unofficial fan project, independently maintained and not endorsed by Sony Interactive Entertainment, Insomniac Games, Nintendo or the OpenRAC maintainers.
