// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/switch/video_page.h"

#include <format>
#include <string>
#include <string_view>

#include "platform/switch/launcher.h"
#include "platform/switch/overlay_stats.h"
#include "platform/switch/render_resolution.h"
#include "platform/switch/video_preset.h"
#include "settings.h"

namespace openrac::platform::switch_video_page {

namespace {

using settings::FrameRate;

enum Row {
    kPreset,
    kResolution,
    kMsaa,
    kAnisotropy,
    kDrawDistance,
    kFrameRate,
    kFrameCap,
    kFrameCounter,
    kFov,
    kLockStrafe,
#ifdef OPENRAC_SWITCH_LOCK_STRAFE
    kRows
#else
    kRows = kFov  // both are hooks into the first game's camera (cmake/SwitchStrafe.cmake)
#endif
};

// The launcher's rows these step (launcher.cpp, change): Display's, then Gameplay's.
constexpr int kLauncherMsaa = 3, kLauncherAnisotropy = 5, kLauncherDrawDistance = 6,
              kLauncherFrameRate = 8, kLauncherFrameCap = 9, kLauncherFrameCounter = 10;
constexpr int kLauncherLockStrafe = 3, kLauncherFov = 4;

// A percentage as a factor: the game's font draws a pad button for the percent sign.
std::string factor(int percent) {
    return percent % 100 == 0 ? std::format("{}x", percent / 100)
           : percent % 10 == 0 ? std::format("{:.1f}x", percent / 100.0)
                               : std::format("{:.2f}x", percent / 100.0);
}

// The resolution preset in use now (the console's mode's override, or the common one).
int active_resolution(const settings::Settings& s) {
    return switch_video::profile_resolution(s.switch_resolution, s.switch_handheld_resolution,
                                            s.switch_docked_resolution, overlay_stats::docked());
}

// A preset's name without the launcher's note: "1280x720 (16:9)" as "1280x720".
std::string short_resolution(int index) {
    const std::string_view label = switch_video::resolution(index).label;
    return std::string(label.substr(0, label.find(' ')));
}

int current_preset(const settings::Settings& s) {
    return openrac_switch_preset_of(s.switch_resolution, s.switch_handheld_resolution,
                                    s.switch_docked_resolution, s.msaa, s.anisotropy,
                                    s.draw_distance);
}

void apply_preset(settings::Settings& s, int preset) {
    const openrac_switch_preset& p = openrac_switch_presets[preset];
    s.switch_resolution = p.resolution;
    s.switch_handheld_resolution = s.switch_docked_resolution = -1;
    s.render_scale = 100;
    s.msaa = p.msaa;
    s.anisotropy = p.anisotropy;
    s.draw_distance = p.draw_distance;
}

}  // namespace

int rows() {
    return kRows;
}

std::string label(int row) {
    switch (row) {
        case kPreset:
            return "Preset";
        case kResolution:
            // The row changes the mode the console is in now: docked and handheld keep their own.
            return overlay_stats::docked() ? "Docked resolution" : "Handheld resolution";
        case kMsaa:
            return "Anti-aliasing";
        case kAnisotropy:
            return "Anisotropic filtering";
        case kDrawDistance:
            return "Draw distance";
        case kFrameRate:
            return "Frame rate";
        case kFrameCap:
            return "Frame cap";
        case kFrameCounter:
            return "Frame counter";
        case kFov:
            return "Field of view";
        case kLockStrafe:
            return "Lock-strafe camera";
        default:
            return {};
    }
}

std::string value(int row) {
    const settings::Settings& s = settings::get();
    switch (row) {
        case kPreset:
            return openrac_switch_preset_names[current_preset(s)];
        case kResolution:
            return short_resolution(active_resolution(s));
        case kMsaa:
            return s.msaa <= 1 ? "Off" : std::format("{}x", s.msaa);
        case kAnisotropy:
            return s.anisotropy == 0 ? "Auto" : s.anisotropy == 1 ? "Off" : std::format("{}x", s.anisotropy);
        case kDrawDistance:
            return s.draw_distance == 0     ? std::string("Unlimited")
                   : s.draw_distance == 100 ? std::string("Original")
                                            : factor(s.draw_distance);
        case kFrameRate:
            return s.frame_rate == FrameRate::Capped ? std::string("Capped")
                                                     : settings::frame_rate_name(s);
        case kFrameCap:
            return std::to_string(s.frame_cap);
        case kFrameCounter:
            return settings::name(s.show_fps);
        case kFov:
            return s.switch_fov == 100 ? std::string("Original") : factor(s.switch_fov);
        case kLockStrafe:
            return s.switch_lock_strafe ? "On" : "Off";
        default:
            return {};
    }
}

void step(int row, int by) {
    settings::Settings& s = settings::get();
    switch (row) {
        case kPreset:
            apply_preset(s, openrac_switch_preset_step(current_preset(s), by));
            break;
        case kResolution: {
            // Only this mode's override, from what it shows now (an inherited common preset).
            constexpr int count = static_cast<int>(switch_video::kResolutions.size());
            int& own = overlay_stats::docked() ? s.switch_docked_resolution
                                               : s.switch_handheld_resolution;
            own = (active_resolution(s) + (by >= 0 ? 1 : -1) + count) % count;
            s.render_scale = 100;
            break;
        }
        case kMsaa:
            switch_launcher_change(kLauncherDisplayTab, kLauncherMsaa, by);
            break;
        case kAnisotropy:
            switch_launcher_change(kLauncherDisplayTab, kLauncherAnisotropy, by);
            break;
        case kDrawDistance:
            switch_launcher_change(kLauncherDisplayTab, kLauncherDrawDistance, by);
            break;
        case kFrameRate:
            switch_launcher_change(kLauncherDisplayTab, kLauncherFrameRate, by);
            break;
        case kFrameCap:
            switch_launcher_change(kLauncherDisplayTab, kLauncherFrameCap, by);
            break;
        case kFrameCounter:
            switch_launcher_change(kLauncherDisplayTab, kLauncherFrameCounter, by);
            break;
        case kFov:
            switch_launcher_change(kLauncherGameplayTab, kLauncherFov, by);
            break;
        case kLockStrafe:
            switch_launcher_change(kLauncherGameplayTab, kLauncherLockStrafe, by);
            break;
        default:
            break;
    }
}

}  // namespace openrac::platform::switch_video_page
