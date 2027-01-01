// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// CREATE GAME after the disc's page: the options at the left, under them a button for each further
// page and the one that creates the game, and at the right the plan of the map. A wide frame shows
// the map itself between them, with what its mode is about.

#include <algorithm>
#include <cmath>
#include <string>

#include "mpui/front/deadlocked/kit.h"
#include "mpui/front/deadlocked/screens.h"
#include "mpui/front/screens/parts.h"

namespace openrac::mpui::front::deadlocked {
namespace {

constexpr float kButton = 27.0f;       // A button's height,
constexpr float kButtonPitch = 32.0f;  // and from one to the next.
constexpr float kListTop = 70.5f;
constexpr float kPlanWide = 173.0f;

// What the selected option does, over the foot of a picture.
void draw_note(Front& front, Area area, std::string_view text, float most) {
    Painter& paint = front.paint();

    if (text.empty()) {
        return;
    }

    const auto lines = paint.wrap(text, kSmallText, area.w - 14.0f);
    const float high = std::min(static_cast<float>(lines.size()) * 16.0f + 8.0f, most);
    const Area box = area.cut_bottom(high);
    paint.fill(box, {0, 0, 0, 0.55f});
    paint.wrapped(box.inset(7.0f, 4.0f), text, kSmallText, theme::kGold, 16.0f);
}

}  // namespace

Frame draw_create_page(Front& front, std::string_view title) {
    const openrac_front_state& state = front.state();
    Memory& memory = front.memory();
    Ui& ui = front.ui();
    Painter& paint = front.paint();
    const bool wide = front.wide();
    const float right = inner_right(paint);
    const int pages = std::max(state.create_page_count, 1);
    const int page = std::clamp(memory.create_page, 0, pages - 1);
    const Frame frame = draw_page(ui, page == 0 ? title : state.create_pages[page]);
    const float list_right = wide ? 330.0f : 307.5f;

    draw_shown(
        paint, map_strip(state.map_plan), px(kLeft, kTop, right, 60.5f), 16.0f * kAcross / kDown
    );
    band(paint, px(kLeft, 64.0f, right, 70.0f));

    // ---- The options and the buttons under them ----

    const int buttons = page == 0 ? pages : 1;
    const float list_bottom = kBottom + 5.0f - static_cast<float>(buttons) * kButtonPitch;
    const Area panel = px(kLeft, kListTop, list_right, list_bottom - 3.0f);
    recess(paint, {panel.x, panel.y, panel.w - look().bar - 5.0f, panel.h});

    // The disc's column for the scroll bar is there for a list that fits too.
    const auto rows = std::count_if(
        state.create,
        state.create + state.create_count,
        [page](const openrac_front_option& option) { return option.page == page; }
    );

    if (std::lround(panel.h / theme::kRow) >= rows) {
        const Area track{panel.right() - look().bar, panel.y, look().bar, panel.h};
        look().scroll_bar(paint, track, track, false);
    }

    const OptionsResult result = draw_options(
        front,
        {panel.x - 2.6f * kAcross, panel.y, panel.w + 2.6f * kAcross, panel.h},
        page == 0 ? "create" : state.create_pages[page],
        state.create,
        state.create_count,
        page,
        {},
        OPENRAC_FRONT_DO_CREATE_STEP,
        OPENRAC_FRONT_DO_CREATE_TEXT
    );
    bool create = false;

    for (int n = 0; n < buttons; ++n) {
        const float top = list_bottom + static_cast<float>(n) * kButtonPitch;
        const Area place = px(kLeft, top, list_right, top + kButton);

        if (n + 1 == buttons) {
            create = draw_button(front, place, say("CREATE GAME"));
        } else if (draw_button(front, place, state.create_pages[n + 1])) {
            memory.create_page = n + 1;
        }
    }

    // ---- The map ----

    const Area plan = px(right - kPlanWide, kListTop, right, kBottom);
    draw_shown(paint, state.map_plan, plan, 1.0f, true);
    const std::string_view help = result.selected != nullptr ? result.selected->help : "";

    if (wide) {
        Area middle = px(list_right + 3.0f, kListTop, right - kPlanWide - 3.0f, kBottom);
        const Area photo = middle.cut_top(middle.w * 0.8f);
        draw_shown(paint, state.map_picture, photo, 4.0f / 3.0f);
        middle.cut_top(3.0f * kDown);
        const Area names = middle.cut_top(40.0f * kDown);
        band(paint, names);
        Area lines = names.inset(6.0f, 1.0f);
        paint.text(lines.cut_top(lines.h * 0.5f), state.create_map, kBodyText, theme::kGold);
        paint.text(lines, state.create_mode, kBodyText, theme::kMuted);
        middle.cut_top(3.0f * kDown);
        recess(paint, middle);
        Area words = middle.inset(7.0f, 5.0f);

        if (state.map_about[0] != 0) {
            words.cut_top(
                paint.wrapped(words, state.map_about, kSmallText, theme::kGold, 16.0f) + 8.0f
            );
        }
        if (!help.empty() && words.h > 24.0f) {
            paint.wrapped(words, help, kSmallText, theme::kMuted, 16.0f);
        }
    } else {
        draw_note(front, plan, help.empty() ? std::string_view(state.map_about) : help, 100.0f);
    }

    // ---- The presses ----

    if (page != 0 && ui.take(PRESS_BACK)) {
        ui.sound(SOUND_BACK);
        memory.create_page = 0;
    }
    if (create || ui.take(PRESS_CIRCLE) || ui.take(PRESS_START)) {
        ui.sound(SOUND_SELECT);
        front.send(OPENRAC_FRONT_DO_CREATE_GAME);
    }

    ui.hints(
        {{PRESS_CIRCLE, say("CREATE GAME")},
         {PRESS_ACCEPT, say("SELECT")},
         {PRESS_BACK, say("BACK")}}
    );

    return frame;
}

}  // namespace openrac::mpui::front::deadlocked
