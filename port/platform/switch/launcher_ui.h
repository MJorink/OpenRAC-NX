// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's screens as data, and where things are on them: what is drawn (launcher_canvas.cpp)
// and what a touch hits (launcher.cpp) come from the same numbers.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "platform/switch/launcher_artwork.h"
#include "platform/switch/launcher_appearance.h"

namespace openrac::platform::launcher_ui {
constexpr int kWidth = 1280, kHeight = 720;

// Home is the row of games; the others are reached from the side bar (Y).
enum class Page { Home, Display, Audio, Gameplay, Controller, Game, Artwork, Appearance, Saves, About };

// A line of the side bar. Page::Game has one for each game, `game` its place on the home screen.
struct MenuEntry {
    Page page = Page::Home;
    int game = -1;
    std::string label;
    const char* section = nullptr;  // the heading above it, for the first line of a group
};

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    constexpr bool holds(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

constexpr int kFooterY = 662;
// The games: squares in a row, the selected one larger.
constexpr int kCardY = 310, kCardStep = 380, kCardSize = 240, kCardSelected = 330;
constexpr Box card_box(int index, int count, int selected) {
    const int size = index == selected ? kCardSelected : kCardSize;
    const int centre = kWidth / 2 + (2 * index - (count - 1)) * kCardStep / 2;
    return {centre - size / 2, kCardY - size / 2, size, size};
}
// The side bar.
constexpr int kMenuW = 380, kMenuTop = 74, kMenuStep = 43, kMenuHeading = 32;
inline Box menu_box(std::span<const MenuEntry> entries, int index) {
    int y = kMenuTop;
    for (int i = 0; i <= index; ++i) {
        if (entries[i].section) y += kMenuHeading;
        if (i < index) y += kMenuStep;
    }
    return {20, y, kMenuW - 40, kMenuStep - 3};
}
// A page's rows, and the panel about the selected one.
constexpr int kRowsX = 40, kRowsY = 98, kRowsW = 800, kRowsH = 534;
constexpr int kRowX = 52, kRowY = 110, kRowW = 776, kRowStep = 56, kRowH = 52, kVisibleRows = 9;
constexpr int kRowValueX = 440;  // a touch right of this on a row changes it (A)
constexpr int kHelpX = 860, kHelpW = 380;
constexpr Box kCancel{258, 470, 260, 56};
constexpr int first_visible_row(int selected) {
    return selected > kVisibleRows - 1 ? selected - (kVisibleRows - 1) : 0;
}

struct Row {
    std::string label, value, help;
    // A group's heading; not selectable.
    bool heading = false;
    // Done with A; Left / Right does nothing.
    bool action = false;
};

enum class Status { Ready, Unprepared, NoDisc, NoProgram, ComingSoon };
struct GameCard {
    std::string title, detail;
    Status status = Status::Ready;
    std::shared_ptr<const artwork::Image> art;
};
struct SaveCard {
    std::string title, folder;
    int files = 0;
    bool writable = false;
};

struct View {
    Page page = Page::Home;
    std::vector<GameCard> games;
    int game = 0;  // the selected one
    bool menu = false;  // the side bar is open over the page, and has the buttons
    std::vector<MenuEntry> entries;
    int entry = 0;
    std::string title, scope;  // a page's name, and whose settings it holds
    std::vector<Row> rows;
    int selected = 0;
    std::vector<SaveCard> saves;
    std::string notice;
    appearance::Settings appearance;
    std::shared_ptr<const artwork::Image> background;  // behind the games
    std::shared_ptr<const artwork::Image> preview;     // Artwork: what is applied now
};

// A button hint in the bottom bar.
enum class Key { A, B, X, Y, LR, LeftRight, UpDown, Plus };

class Canvas {
public:
    Canvas();
    ~Canvas();
    bool font(std::span<const std::uint8_t> bytes);
    // The display face for titles (optional; the interface font is used without it).
    bool heading_font(std::span<const std::uint8_t> bytes);
    void menu(const View& view);
    void progress(const std::string& game, const std::string& stage, unsigned done, unsigned total);
    void binding(const std::string& action, const std::string& prompt);
    // The hint at a point of the picture last drawn.
    std::optional<Key> hint_at(int x, int y) const;
    const std::vector<std::uint32_t>& pixels() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p;
};

class Graphics {
public:
    Graphics();
    ~Graphics();
    bool open(std::string& error);
    bool show(const View& view, std::string& error);
    bool progress(const std::string& game, const std::string& stage, unsigned done, unsigned total,
                  std::string& error);
    bool binding(const std::string& action, const std::string& prompt, std::string& error);
    std::optional<Key> hint_at(int x, int y) const;

private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
}  // namespace openrac::platform::launcher_ui
