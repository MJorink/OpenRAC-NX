// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// When the menu makes its sounds (menu_ui.h, menu_sound; the tones are
// taunter/library/ui_sounds.cpp): a row pressed, the focus moved, the menu opened or shut, another
// tab or page.

#include <imgui.h>
// ImGuiContext::NavJustMovedToId: the focus moved by the arrows this frame.
#include <imgui_internal.h>
#include <string>

#include "debug/menu_ui.h"
#include "debug/overlay.h"
#include "openrac/game_host.h"
#include "program/delay_test.h"
#include "program/program.h"
#include "settings.h"
#include "taunter/api/effects.h"

namespace openrac::frontend::debug_overlay {

namespace {

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): menu_sound's free functions
// carry no state pointer; only the window thread touches these (11.4)

// One sound a frame: a row pressed says so, and the page it opens or the menu it shuts plays no
// second one over it.
bool g_played = false;

// What the menu showed the frame before (menu_sounds_frame).
struct Seen {
    bool open = false;        // The menu was open.
    int tab = 0;              // The tab it showed.
    bool controller = false;  // The controller's settings were out beside the drawer.
    bool quit_asked = false;  // The drawer's quit confirmation was shown.
};

// The menu as the last frame left it, compared with this frame's by menu_sounds_frame.
Seen g_seen{};

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Returns the extra effects the player has on.
taunter::EffectSet chosen_effects() {
    const settings::Settings& set = settings::get();

    return set.sound_effects ? taunter::effects_named(*set.sound_effects)
                             : taunter::usual_effects();
}

// Returns every extra effect there is.
taunter::EffectSet every_effect() {
    taunter::EffectSet all = 0;

    // A bit for each row of the engine's list.
    for (std::size_t n = 0; n < taunter::effect_count(); ++n) {
        all |= taunter::EffectSet{1} << n;
    }

    return all;
}

}  // namespace

void menu_sound(MenuSound sound) {
    // A sound already played this frame wins over this one.
    if (g_played) {
        return;
    }

    audio::ui_sounds::play(sound);
    g_played = true;
}

void menu_sounds_frame() {
    const Seen now{s.menu_open, s.menu_tab, s.drawer_controller, s.quit_asked};

    // At most one sound a frame, the first change in this order: open or shut, the controller page,
    // the quit confirmation gone, another tab, then the focus moving.
    if (now.open != g_seen.open) {
        menu_sound(now.open ? MenuSound::Open : MenuSound::Close);
    } else if (now.open && now.controller != g_seen.controller) {
        menu_sound(now.controller ? MenuSound::Page : MenuSound::Back);
    } else if (now.open && now.quit_asked != g_seen.quit_asked && !now.quit_asked) {
        menu_sound(MenuSound::Back);
    } else if (now.open && now.tab != g_seen.tab) {
        menu_sound(MenuSound::Page);
    } else if (now.open && ImGui::GetCurrentContext()->NavJustMovedToId != 0) {
        // The focus moved to another row: the arrows, the d-pad, a held one repeating.
        menu_sound(MenuSound::Cursor);
    }

    g_seen = now;
    g_played = false;
}

SoundEffectsNow sound_effects_now() {
    const taunter::EffectSet on = chosen_effects();

    // None.
    if (on == 0) {
        return {.value = "Off"};
    }

    const bool all = on == every_effect();

    return {.value = all ? "On" : "Custom", .any = true, .all = all};
}

void set_all_sound_effects(bool on) {
    settings::get().sound_effects = on ? taunter::names_of(every_effect()) : std::string();
}

void sound_effects_panel() {
    settings::Settings& set = settings::get();
    const taunter::EffectSet on = chosen_effects();

    // A row an effect: what it is comes from the engine's own list.
    for (std::size_t n = 0; n < taunter::effect_count(); ++n) {
        const taunter::EffectInfo& effect = taunter::effect_info(n);
        const taunter::EffectSet bit = taunter::EffectSet{1} << n;
        // In a match these are the same for all, whatever is chosen here.
        const bool may = openrac_online.match == 0 || !effect.affects_fairness;

        if (menu_switch(std::string(effect.label).c_str(), may && (on & bit) != 0, may)) {
            set.sound_effects = taunter::names_of(on ^ bit);
            settings::save();
            program::apply_sound_settings();
        }

        note_hover_row(
            static_cast<int>(menu::Id::SoundEffectList),
            "Extra effects",
            std::string(effect.label),
            std::string(effect.help)
                + (may ? "" : " Off in a match, where it would have to be the same for all.")
        );
    }
}

void audio_delay_light() {
    // It ends with the menu.
    s.audio_delay_test = s.audio_delay_test && s.menu_open;
    const bool lit = program::delay_test(s.audio_delay_test);

    // As nearly always.
    if (!s.audio_delay_test) {
        return;
    }

    ImDrawList* const list = ImGui::GetForegroundDrawList();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    // Beside the options, under what says what they do: a ring that fills.
    const float radius = dp(28.0f);
    const ImVec2 middle(size.x * 0.79f, size.y * 0.55f);

    list->AddCircleFilled(middle, radius * 1.25f, ui_colors::rgba(0x10, 0x10, 0x10));
    list->AddCircle(middle, radius, ui().amber, 0, dp(3.0f));

    // The click is heard now.
    if (lit) {
        list->AddCircleFilled(middle, radius, ui_colors::rgba(0xff, 0xff, 0xff));
    }
}

}  // namespace openrac::frontend::debug_overlay
