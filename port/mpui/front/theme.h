// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The online front end's colours and measures, in one place so every screen agrees. The colours are
// the running game's (look.h): Up Your Arsenal's gold on amber, Deadlocked's grey on red. The
// measures are every game's.

#pragma once

#include "mpui/front/geometry.h"
#include "mpui/front/look.h"

namespace openrac::mpui::front::theme {

inline constexpr const Colour& kGold = g_colours.gold;
inline constexpr const Colour& kBright = g_colours.bright;
inline constexpr const Colour& kMuted = g_colours.muted;
inline constexpr const Colour& kDisabled = g_colours.disabled;
inline constexpr const Colour& kFriend = g_colours.ally;
inline constexpr const Colour& kDanger = g_colours.danger;
inline constexpr const Colour& kWhisper = g_colours.whisper;
inline constexpr const Colour& kWarning = g_colours.warning;
inline constexpr const Colour& kShadow = g_colours.shadow;
inline constexpr const Colour& kLine = g_colours.line;
inline constexpr const Colour& kLineHot = g_colours.line_hot;
inline constexpr const Colour& kPanel = g_colours.panel;
inline constexpr const Colour& kPopup = g_colours.popup;
inline constexpr const Colour& kField = g_colours.field;
inline constexpr const Colour& kScrim = g_colours.scrim;
inline constexpr const Colour& kBar = g_colours.bar;
inline constexpr const Colour& kBarHover = g_colours.bar_hover;
// The team colours in the game's order.
inline constexpr const auto& kTeams = g_colours.teams;

// Measures, in units.
inline constexpr float kRow = 22.5f;           // A row's pitch, the game's.
inline constexpr float kKeysTop = 188.0f;      // The top of the on-screen keys.
inline constexpr float kAnswer = 28.0f;        // An answer of a message box.
inline constexpr float kRowSmall = 18.0f;      // A row of chat or of a dense list.
inline constexpr float kPad = 8.0f;            // Between a panel's edge and what it holds.
inline constexpr float kGap = 6.0f;            // Between two panels.
inline constexpr float kStroke = 2.3f;         // A panel's edge.
inline constexpr float kRule = 1.8f;           // The line under a row.
inline constexpr float kShadowDown = 0.145f;   // How far a text's shadow falls, in its height.
inline constexpr float kIcon = 13.0f;  // An icon beside a row's text.

// Text heights (capital letters and descenders, the font's own cell).
inline constexpr float kTitle = 17.5f;    // A screen's title.
inline constexpr float kHeading = 14.0f;  // A panel's heading, a menu's command.
inline constexpr float kBody = 14.0f;     // A row's text.
inline constexpr float kSmall = 12.4f;    // A description, a count, a hint.

// Motion, in seconds to cover most of the way.
inline constexpr float kQuick = 0.07f;  // The bar's move, a hover.
inline constexpr float kEase = 0.14f;   // A popup, a screen, a list's scroll.

}  // namespace openrac::mpui::front::theme
