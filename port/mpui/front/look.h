// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How a game's online menus look: its colours, the frame of its screens, the panel of its popups and
// what marks the selected row. The screens draw through theme.h and chrome.h and name no game; the
// binding chooses the look once (use_look), before its first frame. Game thread only.

#pragma once

#include <string_view>

#include "mpui/front/contract.h"
#include "mpui/front/geometry.h"

namespace openrac::mpui::front {

class Front;
class Painter;
class Ui;
struct Frame;
struct ListRow;

// The gold and amber names are Up Your Arsenal's; each game puts its own colours in their places.
struct Colours {
    Colour gold;                        // The menus' text.
    Colour bright;                      // The selected row's.
    Colour muted;                       // Secondary text and counts.
    Colour disabled;                    // What cannot be chosen now.
    Colour ally;                        // Friends, your own name, "ready".
    Colour danger;                      // A failed ping, an error's sign.
    Colour whisper;                     // Private messages.
    Colour warning;                     // A middling ping, a warning notice.
    Colour shadow;                      // Under every text, as the game prints it.
    Colour line;                        // Panels' edges, the lines between rows.
    Colour line_hot;                    // The frame's lit traces.
    Colour panel;                       // The frame's plates and the main panel.
    Colour popup;                       // A popup: the amber over black.
    Colour field;                       // A text field, a slider's track.
    Colour scrim;                       // Over the screen under a popup.
    Colour bar;                         // The bar behind the selected row.
    Colour bar_hover;                   // Behind the row under the pointer.
    Colour teams[OPENRAC_FRONT_TEAMS];  // In the game's order.
};

// The colours in use (theme.h names them).
extern constinit Colours g_colours;

struct Look {
    Colours colours;
    float widest;  // The widest layout, in units: a wider window keeps it in its middle.
    Frame (*places)(float width);
    Frame (*frame)(Ui& ui, std::string_view title);
    Area (*popup)(Ui& ui, const Area& box, std::string_view title);
    // Marks `row`, the selected one, as strongly as `strength` says.
    void (*mark)(Painter& paint, const Area& row, float strength);

    // The rest may be left out, which is Up Your Arsenal's way.

    // How large a text prints against the size a screen names, a row's and one of the small ones,
    // and how far its shadow falls to the right, in its height.
    float text_size = 1.0f;
    float small_size = 1.0f;
    float shadow_across = 0.25f;
    float slide = 1.0f;       // How much of the way up a screen comes in from below.
    float row_side = 0.5f;    // Beside an invited friend's row, in pads.
    float row_mark = 0.0f;    // What a chosen row's own mark takes at its right end.
    float bar = 3.0f;         // The width of a list's scroll bar.
    bool columns = false;     // Up and down stay in the selection's column while it has more.
    bool even_names = false;  // The names of the results print at one size, the longest one's.
    bool clear_keys = false;  // A popup moves up while the on-screen keys are out.
    bool rules = true;        // A line under every row, a colon after the name of an option.
    float touch_result_pitch = 19.0f;    // Least height of a score row under a finger.
    bool split_loading_players = false;  // Allow a second column for a crowded room.
    // Draws a box's panel, a heading's band and a scroll bar in the place of the plain ones.
    void (*box)(Painter& paint, const Area& area) = nullptr;
    void (*heading)(Painter& paint, const Area& line) = nullptr;
    void (*scroll_bar)(Painter& paint, const Area& track, const Area& thumb, bool lit) = nullptr;
    // Draws the server over a page, in the place its frame gives (Frame::status).
    void (*status)(Front& front, const Area& area) = nullptr;
    // Draws the picture of `screen` at the top of a page's side, leaves `keep` of its height for the
    // rest and takes what it used off `side`. Returns where it is; nothing where none fits.
    Area (*side_art)(Front& front, Area& side, int screen, float keep) = nullptr;
    // Shows a player in 3D over a page's side, with the name and `about` at the foot.
    void (*side_player)(
        Front& front, const Area& side, const openrac_front_person& person, std::string_view about
    ) = nullptr;
    // An open game's row in FIND GAME and its height, in the place of one line of columns.
    void (*game_row)(Front& front, const ListRow& row, const openrac_front_game& game) = nullptr;
    float game_pitch = 0.0f;
    // Screens of the game's own, which draw their frame themselves and return its places.
    Frame (*online)(Front& front, std::string_view title) = nullptr;
    Frame (*create)(Front& front, std::string_view title) = nullptr;
    Frame (*staging)(Front& front, std::string_view title) = nullptr;
    // The campaign with others; a game without it has none of these.
    Frame (*coop)(Front& front, std::string_view title) = nullptr;
    Frame (*coop_host)(Front& front, std::string_view title) = nullptr;
    Frame (*coop_staging)(Front& front, std::string_view title) = nullptr;
};

extern const Look kUpYourArsenal;
extern const Look kDeadlocked;

// Returns the look in use, Up Your Arsenal's until another is chosen.
const Look& look();
void use_look(const Look& look);

}  // namespace openrac::mpui::front
