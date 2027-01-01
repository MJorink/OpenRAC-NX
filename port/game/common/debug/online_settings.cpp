// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Builds the window's part of the online settings from menu_catalog.h. A row keeps its catalog
// id when a change reveals other rows, such as the HDR sliders.

#include "game/common/debug/online_settings.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

#include "mpui/front/common.h"
#include "mpui/front/words.h"
#include "mpui/words.h"
#include "openrac/mp_front_settings.h"

namespace openrac::frontend::debug_overlay {
namespace {

using menu::Id;
using menu::Kind;
using menu::Tab;

// Selects the visible catalog tab for a screenshot, whatever its translated caption.
void select_demo_tab(openrac_front_state& state, Tab tab, int page) {
    // Only the opening frame of a settings demo requests a particular tab.
    if (!state.setting_demo) {
        return;
    }

    const std::string_view screen = state.setting_demo;

    // Hidden tabs leave no gap in the list of pages.
    if ((tab == Tab::Graphics && screen == "settings-graphics")
        || (tab == Tab::Game && screen == "settings-game")
        || (tab == Tab::Controls && screen == "settings-controls")) {
        state.setting_start = page;
    }
}

// Leaves tools that need a window, a capture or confirmation in the window's menu.
bool supported(const menu::Entry& entry) {
    const Id id = entry.id;

    // The two stick panels expose individual switches and sliders.
    if (id == Id::LeftStick || id == Id::RightStick) {
        return true;
    }

    // Only normal player settings have native editors.
    if (entry.tab > Tab::Controls || entry.kind > Kind::Slider) {
        return false;
    }

    return id != Id::MenuSize && id != Id::GpuBreadcrumbs && id != Id::AudioDelayTest
           && id != Id::EnhancedAdvanced && id != Id::EnhancedMaterials;
}

// Translates a choice without treating the display's numbers or a game name as a translation key.
std::string translated(const std::string& value) {
    using mpui::front::say;

    // Keep the mod's own name when it has locked the setting.
    constexpr std::string_view kSetBy = " (set by ";

    if (const auto at = value.find(kSetBy); at != std::string::npos && value.ends_with(')')) {
        const auto name = at + kSetBy.size();

        return say(
            "{0} (set by {1})",
            translated(value.substr(0, at)),
            value.substr(name, value.size() - name - 1)
        );
    }

    // A sound device can fall back to stereo for any requested output.
    constexpr std::string_view kStereo = " (now stereo)";

    if (value.ends_with(kStereo)) {
        return say("{0} (now stereo)", say(value.substr(0, value.size() - kStereo.size()).c_str()));
    }

    // These choices include a name, a player number or a factor supplied by the window.
    for (const char* pattern :
         {"Player {0}",
          "This game ({0})",
          "Custom {0}",
          "Anisotropic {0}",
          "Upscaling ({0})",
          "{0} (not connected)"}) {
        const std::string_view format = pattern;
        const std::size_t start = format.find("{0}");
        constexpr std::size_t kMark = 3;
        const std::string_view end = format.substr(start + kMark);

        // Keep the part between the translated words.
        if (value.starts_with(format.substr(0, start)) && value.ends_with(end)
            && value.size() > start + end.size()) {
            return say(pattern, value.substr(start, value.size() - start - end.size()));
        }
    }

    return say(value.c_str());
}

// Formats a slider as a fraction of the range the window allows.
void slider(openrac_front_option& row, const OnlineValue& value) {
    const float range = static_cast<float>(value.maximum - value.minimum);

    row.kind = OPENRAC_FRONT_OPTION_SLIDER;
    row.share = static_cast<float>(value.current - value.minimum) / range;
    row.step = static_cast<float>(value.step) / range;
    const std::string percent = std::format("{}%", value.current);

    mpui::front::copy_text(row.value, sizeof row.value, percent);
}

// Adds a single editable option. A panel's switches have no step.
void describe(openrac_front_option& row, const menu::Entry& entry, const OnlineValue& value) {
    // The upscaler and a mod that controls a setting are named in the window's label.
    const char* label = value.label.empty() ? entry.label : value.label.c_str();

    mpui::front::copy_text(row.label, sizeof row.label, translated(label));
    openrac_to_capitals(row.label);
    openrac_say_with(row.help, sizeof row.help, entry.help, nullptr);
    row.enabled = value.enabled;

    // The window gives choices their formatted value and sliders their exact bounds.
    if (entry.kind == Kind::Choice) {
        row.kind = OPENRAC_FRONT_OPTION_CHOICE;
        const std::string text = translated(value.value);

        mpui::front::copy_text(row.value, sizeof row.value, text);
    } else if (value.step > 0 && value.maximum > value.minimum) {
        slider(row, value);
    } else {
        row.kind = OPENRAC_FRONT_OPTION_TOGGLE;
        row.on = value.on;
    }
}

// The final row opens the window, outside the catalog's range of ids.
void add_more(std::vector<openrac_front_option>& rows, int page) {
    auto& more = rows.emplace_back();

    more.kind = OPENRAC_FRONT_OPTION_ACTION;
    more.id = OPENRAC_FRONT_WINDOW_SETTING + menu::kIds * kStickRows;
    more.enabled = 1;
    more.page = page;
    openrac_say_with(more.label, sizeof more.label, "MORE SETTINGS", nullptr);
    openrac_say_with(
        more.help,
        sizeof more.help,
        "Open the OpenRAC menu for button bindings, mods and files.",
        nullptr
    );
}

}  // namespace

void OnlineSettings::fill(openrac_front_state& state, std::uint8_t where, ReadOnline read) {
    // A standalone page may start with no online preferences.
    m_rows.clear();
    m_tabs.clear();

    if (state.setting_count > 0) {
        m_rows.assign(state.settings, state.settings + state.setting_count);
    }

    if (state.setting_page_count > 0) {
        m_tabs.assign(state.setting_pages, state.setting_pages + state.setting_page_count);
    }

    Tab tab = Tab::Count;
    std::string_view section;

    // Sections with no visible settings leave no heading or tab.
    for (const menu::Entry& entry : menu::entries()) {
        // The same device restrictions apply as in the window.
        if (!supported(entry) || !menu::offered(entry, where)) {
            continue;
        }

        // Stick tuning is the only panel with ordinary controls.
        const int parts = entry.kind == Kind::Panel ? kStickRows : 1;
        const int first = OPENRAC_FRONT_WINDOW_SETTING + static_cast<int>(entry.id) * kStickRows;

        for (int part = 0; part < parts; ++part) {
            const OnlineValue value = read(entry.id, part);

            // Availability can depend on another setting, a device or the running game.
            if (!value.shown) {
                continue;
            }

            // Catalog order keeps every tab and section together.
            if (tab != entry.tab) {
                tab = entry.tab;
                auto& name = m_names[static_cast<std::size_t>(tab)];

                openrac_say_with(name.data(), name.size(), menu::tab_name(tab), nullptr);
                openrac_to_capitals(name.data());
                m_tabs.push_back(name.data());
                select_demo_tab(state, tab, static_cast<int>(m_tabs.size()));
                section = {};
            }

            const int page = static_cast<int>(m_tabs.size()) - 1;

            // A heading belongs to the following row but never takes its focus.
            if (section != entry.section) {
                section = entry.section;
                auto& heading = m_rows.emplace_back();

                heading.kind = OPENRAC_FRONT_OPTION_HEADING;
                heading.page = page;
                openrac_say_with(heading.label, sizeof heading.label, entry.section, nullptr);
                openrac_to_capitals(heading.label);
            }

            auto& row = m_rows.emplace_back();

            row.page = page;
            row.id = first + part;
            describe(row, entry, value);
        }
    }

    add_more(m_rows, static_cast<int>(m_tabs.size()) - 1);
    state.settings = m_rows.data();
    state.setting_count = static_cast<int>(m_rows.size());
    state.setting_pages = m_tabs.data();
    state.setting_page_count = static_cast<int>(m_tabs.size());
}

bool OnlineSettings::accepts(int id) const {
    return std::ranges::any_of(m_rows, [id](const openrac_front_option& row) {
        return row.id == id && row.enabled != 0 && id >= OPENRAC_FRONT_WINDOW_SETTING;
    });
}

int online_percent(const OnlineValue& value, float share) {
    const float range = static_cast<float>(value.maximum - value.minimum);
    const float steps = range / static_cast<float>(value.step);
    const int position = static_cast<int>(std::round(std::clamp(share, 0.0f, 1.0f) * steps));

    return value.minimum + position * value.step;
}

}  // namespace openrac::frontend::debug_overlay
