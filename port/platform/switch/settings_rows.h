// SPDX-License-Identifier: GPL-3.0-or-later
// The Switch's settings as rows: a name, a value and a step. The launcher's pages and the game's
// own Video page (video_page.cpp) step the same rows, so both menus change a setting alike.
#pragma once

#include <string>

namespace openrac::platform::settings_rows {

enum class Row {
    // Every game's (settings.h, set_shared_file).
    Aspect,
    Hud,
    Resolution,
    Msaa,
    TextureFilter,
    Anisotropy,
    DrawDistance,
    VSync,
    FrameRate,
    FrameCap,
    SteadyFrames,
    FrameCounter,
    HandheldResolution,
    DockedResolution,
    MasterVolume,
    MusicVolume,
    SoundVolume,
    Playback,
    SkipCutscenes,
    VerboseLog,
    // One game's.
    Language,
    LockStrafe,
    FieldOfView,
};

const char* label(Row row);
std::string value(Row row);
// What the row does, for the launcher's side panel; empty when its name says it.
const char* help(Row row);
// A step (by = 1 or -1) of the row's setting; the caller saves.
void step(Row row, int by);

}  // namespace openrac::platform::settings_rows
