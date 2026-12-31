// SPDX-License-Identifier: GPL-3.0-or-later
// Where the launcher's games and side bar are: on the screen, and apart.
#include "check.h"
#include "platform/switch/launcher_ui.h"

int main() {
    using namespace openrac::platform::launcher_ui;
    for (int selected = 0; selected < 3; ++selected) {
        int right = 0;
        for (int i = 0; i < 3; ++i) {
            const Box b = card_box(i, 3, selected);
            CHECK(b.w == (i == selected ? kCardSelected : kCardSize) && b.w == b.h);
            CHECK(b.x > right && b.y > 60);
            right = b.x + b.w;
            // Its title and status fit above the bottom bar.
            CHECK(b.y + b.h + 100 < kFooterY);
            CHECK(b.holds(b.x, b.y) && !b.holds(b.x + b.w, b.y));
        }
        CHECK(right < kWidth);
    }
    CHECK(card_box(1, 3, 1).x + kCardSelected / 2 == kWidth / 2);
    // Eleven lines in three groups: today's ten and the third game's.
    std::vector<MenuEntry> entries(11);
    entries[0].section = entries[4].section = entries[7].section = "GROUP";
    int bottom = 0;
    for (int i = 0; i < int(entries.size()); ++i) {
        const Box b = menu_box(entries, i);
        CHECK(b.y >= bottom + (entries[i].section ? kMenuHeading - 3 : 0) && b.x + b.w < kMenuW);
        bottom = b.y + b.h;
    }
    CHECK(bottom <= kFooterY);
    CHECK(first_visible_row(8) == 0 && first_visible_row(9) == 1);
    return openrac::test::result();
}
