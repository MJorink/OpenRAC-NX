# assets/sound

The games' movie container: library `openrac_assets_sound`,
namespace `openrac::assets`. The sound formats that were beside it are Taunter's
([taunter/formats/](../../taunter/README.md)). Converted from [ReRAC](https://github.com/re-rac/rerac)'s
`rc-formats` and its specs (ISC License, Copyright (c) 2026 ReRAC
contributors); the file names its source. It reads the format; showing a movie
is the work of media.

## Interface

| File | |
|---|---|
| `pss.h` | PSS movies split into the video stream and the audio channels (MPEG-2 program stream, a public standard) |

The movies are decoded by [media](../../media/README.md).

## Depends on

`openrac_assets_core` (`assets/bytes.h`, the checked byte reader), in the `assets` layer (section
18 of [CODING_CONVENTIONS.md](../../../docs/CODING_CONVENTIONS.md)), and `openrac_taunter_formats`
(`taunter/formats/adpcm.h`, the sound's decoder). No third-party library.

## State and threads

None: every reader is a function of the bytes it is given, and the views it returns point into
them. Any thread may call any of it.

## Errors

A damaged or unexpected file throws `AssetError` (`assets/bytes.h`), with what was being read and
where. A lookup that may find nothing returns `std::optional` or null instead. Nothing is logged.

## Configuration

None: nothing here reads a setting or an `OPENRAC_*` variable.

## Tests

`tests/sound/`: synthetic data built from the layouts; nothing from a disc.

| ctest | Proves |
|---|---|
| `sound_pss` | the PSS demuxer and the audio channels' header and decode |

## Further reading

[PSS.md](../../../docs/engine/formats/PSS.md) under docs/engine/formats.
