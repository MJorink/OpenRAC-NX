// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "mpui/front/look.h"

#include "mpui/front/chrome.h"

namespace openrac::mpui::front {
namespace {

constinit const Look* g_look = &kUpYourArsenal;

}  // namespace

const Look& look() {
    return *g_look;
}

void use_look(const Look& look) {
    g_look = &look;
    g_colours = look.colours;
}

Frame frame_places(float width) {
    return g_look->places(width);
}

Frame draw_frame(Ui& ui, std::string_view title) {
    return g_look->frame(ui, title);
}

Area draw_popup_frame(Ui& ui, const Area& box, std::string_view title) {
    return g_look->popup(ui, box, title);
}

}  // namespace openrac::mpui::front
