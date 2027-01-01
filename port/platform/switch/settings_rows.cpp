// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/switch/settings_rows.h"

#include <algorithm>

#include "platform/switch/overlay_stats.h"
#include "platform/switch/render_resolution.h"
#include "settings.h"

namespace openrac::platform::settings_rows {
namespace {

using namespace settings;

template <class E>
void cycle(E& value, int by, int count) {
    value = static_cast<E>((static_cast<int>(value) + by + count) % count);
}

std::string on_off(bool on) {
    return on ? "On" : "Off";
}

// The games keep a volume as 0 to 1024.
std::string game_volume(const char* key) {
    return std::to_string((game_option(key, 1024) * 100 + 512) / 1024) + "%";
}

void step_game_volume(const char* key, int by) {
    get().game_options[key] = std::clamp(game_option(key, 1024) + by * 51, 0, 1024);
}

std::string profile_resolution(int preset) {
    return preset < 0 ? "Use render resolution" : switch_video::resolution(preset).label;
}

void step_profile(int& preset, int by) {
    constexpr int count = static_cast<int>(switch_video::kResolutions.size()) + 1;
    preset = (preset + 1 + by + count) % count - 1;
    get().render_scale = 100;
}

}  // namespace

const char* label(Row row) {
    switch (row) {
        case Row::Aspect: return "Picture shape";
        case Row::Hud: return "HUD position";
        case Row::Resolution: return "Render resolution";
        case Row::Msaa: return "Anti-aliasing";
        case Row::TextureFilter: return "Texture filter";
        case Row::Anisotropy: return "Anisotropy";
        case Row::DrawDistance: return "Draw distance";
        case Row::VSync: return "VSync";
        case Row::FrameRate: return "Frame rate";
        case Row::FrameCap: return "Frame cap";
        case Row::SteadyFrames: return "Steady frame timing";
        case Row::FrameCounter: return "Frame counter";
        case Row::HandheldResolution: return "Handheld resolution";
        case Row::DockedResolution: return "Docked resolution";
        case Row::MasterVolume: return "Master volume";
        case Row::MusicVolume: return "Music volume";
        case Row::SoundVolume: return "Sound effects";
        case Row::Playback: return "Playback mode";
        case Row::SkipCutscenes: return "Start skips cutscenes";
        case Row::VerboseLog: return "Detailed logging";
        case Row::Language: return "Language";
        case Row::LockStrafe: return "Lock-strafe camera";
        case Row::FieldOfView: return "Field of view";
    }
    return "";
}

std::string value(Row row) {
    const Settings& s = get();
    switch (row) {
        case Row::Aspect:
            if (const int preset = switch_video::profile_resolution(
                    s.switch_resolution, s.switch_handheld_resolution, s.switch_docked_resolution,
                    overlay_stats::docked()
                );
                preset != 0) {
                const auto& r = switch_video::resolution(preset);
                return r.width == 640 || r.width == 1024 ? "4:3 (resolution)" : "16:9 (resolution)";
            }
            return name(s.aspect);
        case Row::Hud: return name(s.hud);
        case Row::Resolution: return switch_video::resolution(s.switch_resolution).label;
        case Row::Msaa: return s.msaa == 1 ? "Off" : std::to_string(s.msaa) + "x";
        case Row::TextureFilter: return name(s.texture_filter);
        case Row::Anisotropy: return s.anisotropy ? std::to_string(s.anisotropy) + "x" : "Auto";
        case Row::DrawDistance:
            return s.draw_distance == 0     ? std::string("Unlimited")
                   : s.draw_distance == 100 ? std::string("Original")
                                            : std::to_string(s.draw_distance) + "%";
        case Row::VSync: return name(s.vsync);
        case Row::FrameRate: return frame_rate_name(s);
        case Row::FrameCap: return std::to_string(s.frame_cap);
        case Row::SteadyFrames: return on_off(s.switch_steady_frames);
        case Row::FrameCounter: return name(s.show_fps);
        case Row::HandheldResolution: return profile_resolution(s.switch_handheld_resolution);
        case Row::DockedResolution: return profile_resolution(s.switch_docked_resolution);
        case Row::MasterVolume: return std::to_string(s.volume) + "%";
        case Row::MusicVolume: return game_volume("game_music_volume");
        case Row::SoundVolume: return game_volume("game_sound_volume");
        case Row::Playback: return game_option("game_playback", 0) ? "Mono" : "Stereo";
        case Row::SkipCutscenes: return on_off(s.skip_cutscenes);
        case Row::VerboseLog: return on_off(s.verbose_log);
        case Row::Language: {
            constexpr const char* kLanguages[] = {"English", "French", "Spanish", "German", "Italian"};
            return kLanguages[std::clamp(game_option("game_language", 1), 1, 5) - 1];
        }
        case Row::LockStrafe: return on_off(s.switch_lock_strafe);
        case Row::FieldOfView:
            return s.switch_fov == 100 ? "Original (100%)" : std::to_string(s.switch_fov) + "%";
    }
    return {};
}

const char* help(Row row) {
    switch (row) {
        case Row::Aspect:
            return "The shape of the picture. Choosing a shape returns Render resolution to Auto.";
        case Row::Resolution:
            return "The size the game draws at before it is scaled to the screen. Lower is smoother, "
                   "higher is sharper. Auto keeps the picture shape with a 480p minimum.";
        case Row::Msaa: return "Smooths jagged edges. Costs GPU time.";
        case Row::TextureFilter: return "How textures are smoothed when they are scaled.";
        case Row::Anisotropy:
            return "Keeps textures sharp at steep angles, such as floors in the distance.";
        case Row::DrawDistance:
            return "How far scenery and objects are drawn. Original keeps the PS2's draw distances; "
                   "higher values and Unlimited draw more of a level in the distance.";
        case Row::VSync: return "Waits for the display's refresh, so the picture does not tear.";
        case Row::FrameCap: return "The highest frame rate allowed when the frame rate is capped.";
        case Row::SteadyFrames:
            return "Keeps the time between frames even once a scene gets heavy. Off may make "
                   "the controls feel up to one frame quicker.";
        case Row::FrameCounter: return "Shows the frame rate while you play.";
        case Row::HandheldResolution: return "Overrides Render resolution while the console is handheld.";
        case Row::DockedResolution: return "Overrides Render resolution while the console is docked.";
        case Row::MasterVolume: return "The overall volume.";
        case Row::MusicVolume: return "The volume of the music.";
        case Row::SoundVolume: return "The volume of sound effects and voices.";
        case Row::Playback: return "Stereo, or mono for one speaker.";
        case Row::VerboseLog: return "Writes more detail to the log on the SD card, for bug reports.";
        case Row::Language: return "The game's language.";
        case Row::LockStrafe:
            return "Hold ZL to strafe: the left stick moves without turning Ratchet, the right stick "
                   "aims. Off restores the original L2.";
        case Row::FieldOfView:
            return "Experimental. Widens the on-foot camera from 85% to 120%; 100% is the original "
                   "view.";
        case Row::Hud:
        case Row::FrameRate:
        case Row::SkipCutscenes: break;
    }
    return "";
}

void step(Row row, int by) {
    Settings& s = get();
    switch (row) {
        case Row::Aspect:
            s.switch_resolution = 0;
            s.switch_handheld_resolution = s.switch_docked_resolution = -1;
            cycle(s.aspect, by, static_cast<int>(Aspect::Custom));
            break;
        case Row::Hud: cycle(s.hud, by, 2); break;
        case Row::Resolution:
            cycle(s.switch_resolution, by, static_cast<int>(switch_video::kResolutions.size()));
            s.switch_handheld_resolution = s.switch_docked_resolution = -1;
            s.render_scale = 100;
            break;
        case Row::Msaa: s.msaa = step_listed(kSampleCounts, s.msaa, by); break;
        case Row::TextureFilter: cycle(s.texture_filter, by, 2); break;
        case Row::Anisotropy: {
            constexpr int kChoices[] = {0, 1, 2, 4, 8, 16};
            s.anisotropy = step_listed(kChoices, s.anisotropy, by);
            break;
        }
        case Row::DrawDistance: s.draw_distance = step_listed(kDrawDistances, s.draw_distance, by); break;
        case Row::VSync: cycle(s.vsync, by, 2); break;
        case Row::FrameRate: cycle(s.frame_rate, by, static_cast<int>(FrameRate::Count)); break;
        case Row::FrameCap:
            s.frame_cap = std::clamp(s.frame_cap + by * 5, 20, 120);
            s.frame_rate = FrameRate::Capped;
            break;
        case Row::SteadyFrames: s.switch_steady_frames = !s.switch_steady_frames; break;
        case Row::FrameCounter: step_frame_counter(by); break;
        case Row::HandheldResolution: step_profile(s.switch_handheld_resolution, by); break;
        case Row::DockedResolution: step_profile(s.switch_docked_resolution, by); break;
        case Row::MasterVolume: set_volume(s.volume + by * 5); break;
        case Row::MusicVolume: step_game_volume("game_music_volume", by); break;
        case Row::SoundVolume: step_game_volume("game_sound_volume", by); break;
        case Row::Playback: s.game_options["game_playback"] = !game_option("game_playback", 0); break;
        case Row::SkipCutscenes: s.skip_cutscenes = !s.skip_cutscenes; break;
        case Row::VerboseLog: s.verbose_log = !s.verbose_log; break;
        case Row::Language:
            s.game_options["game_language"] = (game_option("game_language", 1) - 1 + by + 5) % 5 + 1;
            break;
        case Row::LockStrafe: s.switch_lock_strafe = !s.switch_lock_strafe; break;
        case Row::FieldOfView: s.switch_fov = std::clamp(s.switch_fov + by * 5, 85, 120); break;
    }
}

}  // namespace openrac::platform::settings_rows
